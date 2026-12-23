#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>

class QThreadPool;

namespace pet {

/// 一块被识别出来的文字（与旧 Python `ocr.TextBlock` 同口径）。
///
/// `box` 是四个角点，顺序为左上 → 右上 → 右下 → 左下（检测模型给出的四边形）。
/// 保留四边形而不是只留外接矩形，是因为倾斜的一块文字用外接矩形圈出来会盖住旁边
/// 的内容。
struct OcrTextBlock {
    QString text;
    double score = 0.0;
    QVector<QPointF> box;

    /// 外接矩形 `(left, top, width, height)`，与 QImage 像素坐标同口径。
    QRectF bounds() const;
    QPointF center() const;
};

/// 一次识别结果：成功时 `text` 为按阅读顺序按行拼好的纯文本（同视觉行内的块接成
/// 一句：CJK 相邻不插空格，其余用单个空格；行间用换行），`blocks` 保留原始块
/// （检测顺序，未重排）。失败时 `ok=false`，`error` 是可直接展示给用户的中文说明。
struct OcrResult {
    bool ok = false;
    QString text;
    QList<OcrTextBlock> blocks;
    QString error;
};

/// 本地 OCR 的纯逻辑部分（模型事实 / 阅读顺序 / 提示词构造），不依赖 ONNXRuntime。
namespace ocr {

/// 模型目录覆盖开关（与旧 Python `ocr_models.OCR_MODEL_DIR_ENV` 同名）。
QString modelDirEnvVar();
/// 三个模型文件名（Det / Cls / Rec，顺序固定）。
QStringList modelFiles();
/// 实际使用的模型目录：显式指定 > 环境变量 `DSH_PET_OCR_MODEL_DIR` > 可执行文件旁
/// `resources/rapidocr_models` > 从可执行文件目录向上逐级找 `resources/rapidocr_models`
/// > 当前目录 `resources/rapidocr_models`。都不可用时返回可执行文件旁的路径
/// （报错要报用户机器上的那一个）。
QString resolveModelDir(const QString &explicitDir = QString());
/// 模型目录不可用的人话原因；可用返回空串（只判存在性，内容对不对由加载阶段判）。
QString modelProblem(const QString &directory);

/// 按阅读顺序分行：行自上而下，行内自左而右。分行判据是竖向重叠比
/// （重叠高度 > 较短一方高度的一半），与旧 Python `reading_lines` 逐点一致。
QList<QList<OcrTextBlock>> readingLines(const QList<OcrTextBlock> &blocks);
/// 按阅读顺序重排文本块（扁平视图）。
QList<OcrTextBlock> readingOrder(const QList<OcrTextBlock> &blocks);
/// 是否中日韩文字/全角标点（决定行内接续要不要插空格）。
bool isCjk(QChar ch);
/// 同一视觉行里的多个块接成一句：CJK 相邻不插空格，其余用单个空格。
QString joinInline(const QList<OcrTextBlock> &blocks);
/// 行列表 → 纯文本（每行 `joinInline`，空行丢弃，行间换行）。
QString renderText(const QList<QList<OcrTextBlock>> &lines);

/// 「看看屏幕」默认用户文本（对齐旧 Python `vision.build_look_user_text`；有 OCR
/// 文本时在元数据与身份提示之间附一段仅供参考的文字；``memoryContext`` = 主动
/// 识屏的短期陪伴记忆上下文（旧版同名参数，「（陪伴记忆：…）」行））。
QString buildLookUserText(const QString &appInfo, const QString &petName = QString(),
                          const QString &ocrText = QString(),
                          const QString &memoryContext = QString());
/// 「截图提问」用户文本（同口径，面向截屏问答）。
QString buildScreenCaptureUserText(const QString &appInfo, const QString &ocrText,
                                   const QString &petName = QString());
/// 气泡里的错误摘要：把原因压成一行并截断（旧 Python `text[:60]`）。
QString truncateForBubble(const QString &text, int limit = 60);

}  // namespace ocr

/// 本地 OCR 服务（onnxruntime C++ + `resources/rapidocr_models` 的 PP-OCRv6 det/rec
/// 与方向分类 cls）。
///
/// 与旧 Python 版的差异：旧版每次识别起一个子进程（"用完就丢"），C++ 版在**进程内**
/// 惰性加载三个 session、一次识别结束后立刻释放（`Engine` 为栈上局部对象）——
/// ONNXRuntime 关了 CPU arena（`enable_cpu_mem_arena=false`）并把线程限定 1~2 个、
/// 关闭自旋，内存尽力归还；无法像进程退出那样保证归零，这是本里程碑的已知取舍。
///
/// 识别是同步函数（后台线程 / 自检 / 单测直接调）；`recognizeAsync` 把同步识别放进
/// 内部单线程池，结果经 `recognized` 信号回到对象线程。
class OcrService : public QObject {
    Q_OBJECT

public:
    explicit OcrService(QObject *parent = nullptr);
    ~OcrService() override;

    bool isBusy() const { return m_busy.load(); }
    /// 最近一次成功加载的识别模型字符表大小（含 blank 与末尾空格，正常 18710）。
    int lastCharacterCount() const { return m_characterCount.load(); }
    /// 探测模型可用性（加载三个模型并读字符表，不做推理；自检/诊断用）。
    static bool probe(const QString &modelDir, int *characterCount, QString *error);

    /// 同步识别：加载模型 → det → cls → rec → 释放引擎。失败时 `ok=false` 且 `error`
    /// 是中文人话（模型缺失 / 加载失败 / 识别失败）。
    OcrResult recognize(const QImage &image, int cpuThreads = 2);
    /// 异步识别：正忙或空图返回 false（不产生信号）；结果经 `recognized` 回传。
    bool recognizeAsync(const QImage &image);
    /// 释放已加载的引擎（当前实现每次识别后即释放，本入口幂等保留）。
    void release();
    /// 退出收口：等待在飞识别结束（最多 `timeoutMs` 毫秒）。
    void shutdown(int timeoutMs = 15000);

signals:
    void recognized(const pet::OcrResult &result);

private:
    QThreadPool *m_pool = nullptr;
    std::atomic<bool> m_busy{false};
    std::atomic<bool> m_shuttingDown{false};
    std::atomic<int> m_characterCount{0};
};

}  // namespace pet

Q_DECLARE_METATYPE(pet::OcrTextBlock)
Q_DECLARE_METATYPE(pet::OcrResult)
