#include "core/ScreenAskSession.h"

#include <QBuffer>

namespace pet::screenask {

QString defaultQuestion() {
    return QStringLiteral(
        "主人从自己的屏幕上框选了一块区域发给你。请看看这块区域里是什么，"
        "用你的人设口吻回答主人：说清你看到的内容，能给出判断或建议时就直接给。"
        "不要罗列画面元素，也不要评价截图这件事本身。");
}

QByteArray encodeJpeg(const QImage &image, int maxEdge, int quality) {
    if (image.isNull())
        return {};
    QImage scaled = image;
    const int longest = qMax(image.width(), image.height());
    if (maxEdge > 0 && longest > maxEdge) {
        scaled = image.scaled(maxEdge, maxEdge, Qt::KeepAspectRatio,
                              Qt::SmoothTransformation);
        if (scaled.isNull())
            return {};
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly))
        return {};
    if (!scaled.save(&buffer, "JPEG", quality))
        return {};
    buffer.close();
    return bytes;
}

QString composeFirstTurnText(const QString &question, const QString &contextText) {
    const QString trimmed = contextText.trimmed().left(kMaxContextChars);
    if (trimmed.isEmpty())
        return question;
    return question + QStringLiteral("\n\n（附图的文字识别参考：") + trimmed
           + QStringLiteral("）");
}

void Session::start(const QImage &image, const QString &contextText) {
    m_jpeg = encodeJpeg(image);
    m_contextText = contextText.trimmed().left(kMaxContextChars);
    m_firstTurn = true;
    ++m_generation;
}

void Session::clear() {
    m_jpeg.clear();
    m_contextText.clear();
    m_firstTurn = true;
}

bool Session::buildRequest(const QString &question, QString *outText,
                           QList<dsh::ImageAttachment> *outImages) {
    if (m_jpeg.isEmpty() || outText == nullptr || outImages == nullptr)
        return false;
    const QString q = question.trimmed().isEmpty() ? defaultQuestion() : question.trimmed();
    *outText = m_firstTurn ? composeFirstTurnText(q, m_contextText) : q;
    outImages->clear();
    if (m_firstTurn) {
        dsh::ImageAttachment image;
        image.name = QStringLiteral("screenshot.jpg");
        image.data = m_jpeg;
        outImages->append(image);
    }
    m_firstTurn = false;
    return true;
}

}  // namespace pet::screenask
