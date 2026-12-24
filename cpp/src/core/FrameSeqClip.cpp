#include "core/FrameSeqClip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

namespace pet::media {

namespace {

bool readMeta(const QString &dir, QJsonObject *out, QString *error) {
    QFile file(QDir(dir).filePath(QStringLiteral("meta.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("帧序列缺 meta.json：%1").arg(dir);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("meta.json 不是合法 JSON 对象：%1").arg(dir);
        return false;
    }
    *out = doc.object();
    return true;
}

}  // namespace

bool FrameSeqClip::open(const QString &clipDir, QString *error) {
    close();
    if (clipDir.isEmpty() || !QDir(clipDir).exists()) {
        if (error)
            *error = QStringLiteral("帧序列目录不存在：%1").arg(clipDir);
        return false;
    }
    QJsonObject meta;
    if (!readMeta(clipDir, &meta, error))
        return false;
    const QJsonValue framesVal = meta.value(QStringLiteral("frames"));
    if (!framesVal.isDouble() || framesVal.toDouble() < 1.0
        || std::floor(framesVal.toDouble()) != framesVal.toDouble()) {
        if (error)
            *error = QStringLiteral("meta.json 的 frames 非法");
        return false;
    }
    const QJsonValue fpsVal = meta.value(QStringLiteral("fps"));
    if (!fpsVal.isDouble() || !std::isfinite(fpsVal.toDouble()) || fpsVal.toDouble() <= 0.0) {
        if (error)
            *error = QStringLiteral("meta.json 的 fps 非法");
        return false;
    }
    const int declared = static_cast<int>(framesVal.toDouble());
    m_framePaths.clear();
    m_framePaths.reserve(declared);
    // 逐帧按编号现推并核对文件存在（连续帧闸门；缺失即失败关闭）。
    for (int i = 1; i <= declared; ++i) {
        const QString path = QDir(clipDir).filePath(
            QStringLiteral("f_%1.webp").arg(i, 4, 10, QLatin1Char('0')));
        if (!QFileInfo::exists(path)) {
            if (error)
                *error = QStringLiteral("帧序列缺帧：%1").arg(path);
            close();
            return false;
        }
        m_framePaths.append(path);
    }
    m_dir = clipDir;
    m_frameCount = declared;
    m_index = 0;
    m_info = ClipInfo();
    m_info.fps = fpsVal.toDouble();
    m_info.durationSeconds = declared / m_info.fps;
    m_info.hasAlpha = true;
    m_info.codec = QStringLiteral("lossless-webp");
    // 画布优先取 meta.canvas；缺失时从首帧读。
    const QJsonValue canvas = meta.value(QStringLiteral("canvas"));
    if (canvas.isArray() && canvas.toArray().size() == 2) {
        m_info.width = canvas.toArray().at(0).toInt();
        m_info.height = canvas.toArray().at(1).toInt();
    }
    QImage first;
    if (decodeNext(&first)) {
        m_info.width = first.width();
        m_info.height = first.height();
        m_info.hasAlpha = first.hasAlphaChannel();
    }
    m_index = 0;
    return true;
}

void FrameSeqClip::close() {
    m_dir.clear();
    m_framePaths.clear();
    m_frameCount = 0;
    m_index = 0;
    m_info = ClipInfo();
}

bool FrameSeqClip::decodeNext(QImage *out) {
    if (out == nullptr || m_index >= m_frameCount)
        return false;
    QImageReader reader(m_framePaths.at(m_index));
    reader.setAutoTransform(false);
    QImage frame = reader.read();
    if (frame.isNull())
        return false;
    if (frame.format() != QImage::Format_RGBA8888)
        frame = frame.convertToFormat(QImage::Format_RGBA8888);
    ++m_index;
    *out = frame;
    return true;
}

bool FrameSeqClip::rewind() {
    if (m_frameCount <= 0)
        return false;
    m_index = 0;
    return true;
}

}  // namespace pet::media
