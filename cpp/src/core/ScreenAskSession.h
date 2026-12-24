#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>

#include "core/DshProtocol.h"

namespace pet::screenask {

/// 选区图最长边与 JPEG 质量（与旧版 `pet/vision.py` 一致：768px / 70）。
constexpr int kMaxEdge = 768;
constexpr int kJpegQuality = 70;
constexpr int kMaxContextChars = 4000;

/// 框选问答的默认问法（旧版 `vision_bridge.SELECTION_PROMPT`）。
QString defaultQuestion();

/// 选区图 → 内存 JPEG（缩放后编码，全程不落盘）；空图返回空数组。
QByteArray encodeJpeg(const QImage &image, int maxEdge = kMaxEdge,
                      int quality = kJpegQuality);

/// 首轮附带 OCR 参考文字时追加到问题末尾（后续轮次不带）。
QString composeFirstTurnText(const QString &question, const QString &contextText);

/// 一次截图问答会话：首轮带图 + 参考文字，后续轮次纯文本（DSH 会话自带历史）。
/// 图像只以内存 JPEG 保存，不写磁盘；换图即 start() 开新会话。
class Session {
public:
    void start(const QImage &image, const QString &contextText = QString());
    void clear();

    bool ready() const { return !m_jpeg.isEmpty(); }
    bool firstTurn() const { return m_firstTurn; }
    QString contextText() const { return m_contextText; }
    int generation() const { return m_generation; }

    /// 组一轮请求：首轮带图且带参考文字，之后只发本轮文字。
    /// 返回是否允许发送（未 start / 编码为空返回 false）。
    bool buildRequest(const QString &question, QString *outText,
                      QList<dsh::ImageAttachment> *outImages);

    /// 首轮发出后由调用方推进（buildRequest 内部也会在首轮成功后推进）。
    void markFirstTurnSent() { m_firstTurn = false; }

private:
    QByteArray m_jpeg;
    QString m_contextText;
    bool m_firstTurn = true;
    int m_generation = 0;
};

}  // namespace pet::screenask
