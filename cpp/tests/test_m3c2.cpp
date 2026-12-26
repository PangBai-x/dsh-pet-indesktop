#include <QtTest>
#include <QDir>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <functional>
#include <memory>

#include "core/DshClient.h"
#include "core/OcrService.h"

namespace {

struct ScopedEnv {
    QByteArray name;
    QByteArray old;
    bool had = false;
    ScopedEnv(const char *n, const QByteArray &value) : name(n) {
        had = qEnvironmentVariableIsSet(n);
        if (had)
            old = qgetenv(n);
        qputenv(n, value);
    }
    ~ScopedEnv() {
        if (had)
            qputenv(name.constData(), old);
        else
            qunsetenv(name.constData());
    }
};

struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;
    QList<QByteArray> bodies;

    bool listen() {
        if (!server.listen(QHostAddress::LocalHost, 0))
            return false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buffer]() {
                    buffer->append(sock->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray head = buffer->left(headerEnd);
                    int contentLength = 0;
                    for (const QByteArray &line : head.split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                    if (buffer->size() < headerEnd + 4 + contentLength)
                        return;
                    const QByteArray body = buffer->mid(headerEnd + 4, contentLength);
                    const QList<QByteArray> firstLine =
                        head.split('\n').first().trimmed().split(' ');
                    const QString method = firstLine.value(0).toUpper();
                    const QString path = QString::fromUtf8(firstLine.value(1));
                    requests.append({method, path});
                    bodies.append(body);
                    const QByteArray response =
                        handler ? handler(method, path, body) : QByteArrayLiteral("{\"ok\":true}");
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }
    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    }
};

QByteArray httpResponse(int status, const QByteArray &contentType, const QByteArray &body) {
    return "HTTP/1.1 " + QByteArray::number(status) + " X\r\n"
           "Content-Type: " + contentType + "\r\n"
           "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
           "Connection: close\r\n\r\n" + body;
}

pet::OcrTextBlock makeBlock(const QString &text, double x, double y, double w, double h) {
    pet::OcrTextBlock block;
    block.text = text;
    block.score = 0.99;
    block.box = {QPointF(x, y), QPointF(x + w, y), QPointF(x + w, y + h), QPointF(x, y + h)};
    return block;
}

QString sampleImagePath() {
    return QStringLiteral(PET_CPP_TEST_DATA_DIR "/ocr_sample.png");
}

}  // namespace

class TestM3c2 : public QObject {
    Q_OBJECT

private slots:
    void readingOrderAndLines();
    void modelResolutionAndProblem();
    void promptBuilders();
    void ocrErrorPaths();
    void modelProbe();
    void realOcrRecognizesChinese();
    void realOcrNoText();
    void asyncOcrEmitsSignal();
    void dshVisionRequestUsesEntryAndAttachment();
};

void TestM3c2::readingOrderAndLines() {
    QList<pet::OcrTextBlock> blocks;
    // 视觉行 1：右块先给、左块后给、上沿略错开（重叠比 > 0.5 应归同一行）。
    blocks << makeBlock(QStringLiteral("world"), 200, 12, 80, 20)
           << makeBlock(QStringLiteral("你好"), 10, 10, 60, 20)
           // 视觉行 2：下方，中英混排。
           << makeBlock(QStringLiteral("第二行"), 10, 60, 80, 20)
           << makeBlock(QStringLiteral("Hello"), 100, 61, 70, 20);

    const QList<QList<pet::OcrTextBlock>> lines = pet::ocr::readingLines(blocks);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines.at(0).size(), 2);
    QCOMPARE(lines.at(0).at(0).text, QStringLiteral("你好"));
    QCOMPARE(lines.at(0).at(1).text, QStringLiteral("world"));
    QCOMPARE(pet::ocr::joinInline(lines.at(0)), QStringLiteral("你好 world"));
    QCOMPARE(lines.at(1).at(0).text, QStringLiteral("第二行"));
    QCOMPARE(lines.at(1).at(1).text, QStringLiteral("Hello"));
    QCOMPARE(pet::ocr::joinInline(lines.at(1)), QStringLiteral("第二行 Hello"));
    QCOMPARE(pet::ocr::renderText(lines), QStringLiteral("你好 world\n第二行 Hello"));

    const QList<pet::OcrTextBlock> flat = pet::ocr::readingOrder(blocks);
    QCOMPARE(flat.size(), 4);
    QCOMPARE(flat.at(0).text, QStringLiteral("你好"));
    QCOMPARE(flat.at(1).text, QStringLiteral("world"));
    QCOMPARE(flat.at(2).text, QStringLiteral("第二行"));
    QCOMPARE(flat.at(3).text, QStringLiteral("Hello"));

    // CJK 相邻不插空格；标点按全角类处理。
    QList<pet::OcrTextBlock> cjk;
    cjk << makeBlock(QStringLiteral("鲸鱼"), 0, 0, 40, 20)
        << makeBlock(QStringLiteral("娘"), 45, 0, 20, 20);
    QCOMPARE(pet::ocr::joinInline(cjk), QStringLiteral("鲸鱼娘"));
    QVERIFY(pet::ocr::isCjk(QChar(0x4e2d)));
    QVERIFY(pet::ocr::isCjk(QChar(0x3002)));
    QVERIFY(!pet::ocr::isCjk(QLatin1Char('a')));

    // bounds / center 与旧 Python 同口径。
    QCOMPARE(blocks.at(0).bounds(), QRectF(200, 12, 80, 20));
    QCOMPARE(blocks.at(0).center(), QPointF(240, 22));

    // 竖向重叠不足半行高 → 分成两行。
    QList<pet::OcrTextBlock> stacked;
    stacked << makeBlock(QStringLiteral("上"), 0, 0, 30, 20)
            << makeBlock(QStringLiteral("下"), 0, 25, 30, 20);
    QCOMPARE(pet::ocr::readingLines(stacked).size(), 2);
}

void TestM3c2::modelResolutionAndProblem() {
    const QStringList files = pet::ocr::modelFiles();
    QCOMPARE(files.size(), 3);
    QVERIFY(files.contains(QStringLiteral("PP-OCRv6_det_small.onnx")));
    QVERIFY(files.contains(QStringLiteral("ch_ppocr_mobile_v2.0_cls_mobile.onnx")));
    QVERIFY(files.contains(QStringLiteral("PP-OCRv6_rec_small.onnx")));
    QCOMPARE(pet::ocr::modelDirEnvVar(), QStringLiteral("DSH_PET_OCR_MODEL_DIR"));

    const QString repoModels =
        QDir::cleanPath(QStringLiteral(PET_CPP_TEST_DATA_DIR "/../../../resources/rapidocr_models"));
    QVERIFY2(pet::ocr::modelProblem(repoModels).isEmpty(), qPrintable(repoModels));

    // 自动探测（源码树：cpp/build/Release 向上找 resources/rapidocr_models）。
    const QString resolved = pet::ocr::resolveModelDir();
    QVERIFY2(pet::ocr::modelProblem(resolved).isEmpty(), qPrintable(resolved));
    QVERIFY(resolved.endsWith(QStringLiteral("rapidocr_models")));

    // 显式目录优先于一切。
    QCOMPARE(pet::ocr::resolveModelDir(QStringLiteral("F:/some/dir")),
             QStringLiteral("F:/some/dir"));

    // 环境变量覆盖 + 缺文件人话（列出缺的每个文件名）。
    QTemporaryDir emptyDir;
    QVERIFY(emptyDir.isValid());
    {
        ScopedEnv env("DSH_PET_OCR_MODEL_DIR", emptyDir.path().toUtf8());
        QCOMPARE(pet::ocr::resolveModelDir(), QDir::cleanPath(emptyDir.path()));
        const QString problem = pet::ocr::modelProblem(emptyDir.path());
        QVERIFY(problem.contains(QStringLiteral("缺少本地 OCR 模型文件")));
        QVERIFY(problem.contains(QStringLiteral("PP-OCRv6_det_small.onnx")));
        QVERIFY(problem.contains(QStringLiteral("ch_ppocr_mobile_v2.0_cls_mobile.onnx")));
        QVERIFY(problem.contains(QStringLiteral("PP-OCRv6_rec_small.onnx")));
        QVERIFY(problem.contains(QStringLiteral("请重新安装")));
    }
    // 还原后仍能自动探测到随仓模型。
    QVERIFY(pet::ocr::modelProblem(pet::ocr::resolveModelDir()).isEmpty());
}

void TestM3c2::promptBuilders() {
    const QString look = pet::ocr::buildLookUserText(QString(), QString());
    QVERIFY(look.contains(QStringLiteral("（拿不到前台窗口信息）")));
    QVERIFY(!look.contains(QStringLiteral("OCR")));
    QVERIFY(look.contains(QStringLiteral("身份提示")));

    // M4-T97：纯视觉口径，不再附本地 OCR 文字；第三参是主动识屏的陪伴记忆。
    const QString lookFull = pet::ocr::buildLookUserText(
        QStringLiteral("notepad.exe | 记事本"), QStringLiteral("鲸鱼娘"),
        QStringLiteral("最近在写代码"));
    QVERIFY(lookFull.contains(QStringLiteral("notepad.exe | 记事本")));
    QVERIFY(lookFull.contains(QStringLiteral("（陪伴记忆：最近在写代码）")));
    QVERIFY(!lookFull.contains(QStringLiteral("本地 OCR 识别出的文字")));
    QVERIFY(lookFull.contains(QStringLiteral("「鲸鱼娘」")));

    const QString shot = pet::ocr::buildScreenCaptureUserText(
        QStringLiteral("code.exe | main.cpp"), QStringLiteral("int main()"), QStringLiteral("肥鱼"));
    QVERIFY(shot.contains(QStringLiteral("code.exe | main.cpp")));
    QVERIFY(shot.contains(QStringLiteral("int main()")));
    QVERIFY(shot.contains(QStringLiteral("「肥鱼」")));
    QVERIFY(shot.contains(QStringLiteral("本地 OCR 识别出的文字")));

    QCOMPARE(pet::ocr::truncateForBubble(QStringLiteral("一二三四五\n六七八九十"), 5),
             QStringLiteral("一二三四五…"));
    QCOMPARE(pet::ocr::truncateForBubble(QStringLiteral("短句"), 10), QStringLiteral("短句"));
}

void TestM3c2::ocrErrorPaths() {
    QTemporaryDir emptyDir;
    QVERIFY(emptyDir.isValid());
    ScopedEnv env("DSH_PET_OCR_MODEL_DIR", emptyDir.path().toUtf8());

    pet::OcrService service;
    QImage image(120, 60, QImage::Format_RGB888);
    image.fill(Qt::white);
    const pet::OcrResult result = service.recognize(image);
    QVERIFY(!result.ok);
    QVERIFY(result.text.isEmpty());
    QVERIFY(result.error.contains(QStringLiteral("缺少本地 OCR 模型文件")));
    QVERIFY(result.error.contains(QStringLiteral("PP-OCRv6_det_small.onnx")));

    // 空图在查模型之前就被拒掉。
    const pet::OcrResult empty = service.recognize(QImage());
    QVERIFY(!empty.ok);
    QVERIFY(empty.error.contains(QStringLiteral("图像为空")));
    QVERIFY(!service.recognizeAsync(QImage()));
}

void TestM3c2::modelProbe() {
    int chars = 0;
    QString error;
    QVERIFY2(pet::OcrService::probe(QString(), &chars, &error), qPrintable(error));
    QCOMPARE(chars, 18710);  // 18708 字符 + blank + 末尾空格

    // 模型目录不可用时 probe 给出同一句人话。
    QTemporaryDir emptyDir;
    QVERIFY(emptyDir.isValid());
    int badChars = 0;
    QString badError;
    QVERIFY(!pet::OcrService::probe(emptyDir.path(), &badChars, &badError));
    QVERIFY(badError.contains(QStringLiteral("缺少本地 OCR 模型文件")));
}

void TestM3c2::realOcrRecognizesChinese() {
    QImage image(sampleImagePath());
    QVERIFY2(!image.isNull(), qPrintable(sampleImagePath()));

    pet::OcrService service;
    const pet::OcrResult result = service.recognize(image);
    QVERIFY2(result.ok, qPrintable(result.error));
    QVERIFY2(result.text.contains(QStringLiteral("你好世界")), qPrintable(result.text));
    QVERIFY2(result.text.contains(QStringLiteral("鲸鱼娘")), qPrintable(result.text));
    QVERIFY2(result.text.contains(QStringLiteral("今天天气不错")), qPrintable(result.text));
    QVERIFY2(result.text.contains(QStringLiteral("Hello")), qPrintable(result.text));
    QVERIFY2(result.text.contains(QStringLiteral("OCR")), qPrintable(result.text));
    QVERIFY(result.blocks.size() >= 2);
    for (const pet::OcrTextBlock &block : result.blocks) {
        QVERIFY(block.score >= 0.5);
        QCOMPARE(block.box.size(), 4);
        QVERIFY(block.bounds().width() > 0);
        QVERIFY(block.bounds().height() > 0);
    }
    QCOMPARE(service.lastCharacterCount(), 18710);
}

void TestM3c2::realOcrNoText() {
    QImage blank(640, 320, QImage::Format_RGB888);
    blank.fill(Qt::white);
    pet::OcrService service;
    const pet::OcrResult result = service.recognize(blank);
    QVERIFY2(result.ok, qPrintable(result.error));
    QVERIFY(result.blocks.isEmpty());
    QVERIFY(result.text.isEmpty());
}

void TestM3c2::asyncOcrEmitsSignal() {
    QImage image(sampleImagePath());
    QVERIFY(!image.isNull());
    pet::OcrService service;
    QSignalSpy spy(&service, &pet::OcrService::recognized);
    QVERIFY(spy.isValid());
    QVERIFY(service.recognizeAsync(image));
    QVERIFY(!service.recognizeAsync(image));  // 正在识别：拒绝并发
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 30000);
    const pet::OcrResult result = spy.at(0).at(0).value<pet::OcrResult>();
    QVERIFY2(result.ok, qPrintable(result.error));
    QVERIFY2(result.text.contains(QStringLiteral("鲸鱼娘")), qPrintable(result.text));
    QVERIFY(!service.isBusy());
    // 释放后可再次识别。
    QVERIFY(service.recognizeAsync(image));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 30000);
}

void TestM3c2::dshVisionRequestUsesEntryAndAttachment() {
    FakeHttpServer srv;
    const QByteArray sse =
        "event: token\ndata: {\"text\":\"我看到屏幕上写着你好世界\"}\n\n"
        "event: done\ndata: {\"reason\":\"completed\"}\n\n";
    srv.handler = [sse](const QString &method, const QString &path, const QByteArray &) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions")) {
            return httpResponse(
                200, "application/json",
                QByteArray(R"({"ok":true,"sessionId":"s-screen","title":"识屏","slot":{"name":"主档"}})"));
        }
        if (method == QLatin1String("POST") &&
            path == QLatin1String("/pet/v1/sessions/s-screen/attachments")) {
            return httpResponse(
                201, "application/json",
                QByteArray(R"({"ok":true,"kind":"image","attachment":{"attachmentId":"att-screen","mediaType":"image/jpeg"}})"));
        }
        if (method == QLatin1String("POST") &&
            path == QLatin1String("/pet/v1/sessions/s-screen/messages"))
            return httpResponse(200, "text/event-stream", sse);
        return httpResponse(404, "application/json", QByteArray("{}"));
    };
    QVERIFY(srv.listen());

    pet::DshClient client;
    client.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QSignalSpy tokens(&client, &pet::DshClient::tokenReceived);
    QSignalSpy finished(&client, &pet::DshClient::streamFinished);
    QSignalSpy failed(&client, &pet::DshClient::streamFailed);

    const QString prompt = pet::ocr::buildLookUserText(
        QStringLiteral("notepad.exe | 记事本"), QStringLiteral("鲸鱼娘"));
    QVERIFY(client.sendMessage(
        prompt, QStringLiteral("pet-screen"),
        {pet::dsh::ImageAttachment{QStringLiteral("screenshot.jpg"), QByteArray("JPEGDATA")}}));

    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("completed"));
    QCOMPARE(tokens.count(), 1);
    QCOMPARE(tokens.at(0).at(0).toString(), QStringLiteral("我看到屏幕上写着你好世界"));

    // 入口 pet-screen 走独立会话；附件走 /sessions/{id}/attachments；文本为纯视觉话术（不附 OCR）。
    QCOMPARE(srv.requests.size(), 3);
    QCOMPARE(srv.requests.at(0).second, QStringLiteral("/pet/v1/sessions"));
    QCOMPARE(srv.requests.at(1).second, QStringLiteral("/pet/v1/sessions/s-screen/attachments"));
    QCOMPARE(srv.requests.at(2).second, QStringLiteral("/pet/v1/sessions/s-screen/messages"));

    const QJsonObject resolveBody = QJsonDocument::fromJson(srv.bodies.at(0)).object();
    QCOMPARE(resolveBody.value(QStringLiteral("channel")).toString(), QStringLiteral("pet-screen"));

    const QJsonObject uploadBody = QJsonDocument::fromJson(srv.bodies.at(1)).object();
    QCOMPARE(uploadBody.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(uploadBody.value(QStringLiteral("name")).toString(), QStringLiteral("screenshot.jpg"));
    QCOMPARE(uploadBody.value(QStringLiteral("data")).toString(),
             QString::fromLatin1(QByteArray("JPEGDATA").toBase64()));

    const QJsonObject messageBody = QJsonDocument::fromJson(srv.bodies.at(2)).object();
    QCOMPARE(messageBody.value(QStringLiteral("text")).toString(), prompt);
    QVERIFY(messageBody.value(QStringLiteral("text")).toString().contains(QStringLiteral("身份提示")));
    QVERIFY(!messageBody.value(QStringLiteral("text")).toString().contains(QStringLiteral("本地 OCR")));
    QCOMPARE(messageBody.value(QStringLiteral("attachments")).toArray().size(), 1);
}

QTEST_MAIN(TestM3c2)
#include "test_m3c2.moc"
