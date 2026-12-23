#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <memory>
#include <thread>

#include "core/WebmClip.h"

class QTimer;

namespace pet {

/// 动画片段播放器：后台线程解码 webm（保留 alpha），GUI 线程按素材 fps
/// 从有界队列取帧发 ``frameReady``；支持循环（待机/拖拽）与一次性播放
/// （点击回应，末帧放完后发 ``clipFinished``）。
///
/// 线程模型（沿用 Python 版 4.4.x 的结论）：解码全在 worker 线程，GUI 只
/// 消费已解码帧；FFmpeg 上下文生命周期完全归 worker 线程，``stop()`` 用
/// 中止标志 + 条件变量唤醒并 join（单帧解码毫秒级，不阻塞 GUI）。
class ClipPlayer : public QObject {
    Q_OBJECT

public:
    explicit ClipPlayer(QObject *parent = nullptr);
    ~ClipPlayer() override;

    /// 开始播放 ``path``。``loop`` 循环；``frameLimit`` > 0 时只播这么多帧就
    /// 以 ``clipFinished`` 收尾（测试/预览用，0 = 不限）。
    /// 返回 false 表示片段无法打开（原因写 error，不启动线程）。
    bool playFile(const QString &path, bool loop, int frameLimit = 0,
                  QString *error = nullptr);

    /// 播放速率倍率（M4-T23，旧版 playback_speed 口径：0.1–8.0，非有限/越界归一）。
    /// 运行时改变立即生效（正在播放的帧间隔重算，素材本身不变）。
    void setSpeed(double speed);
    double speed() const { return m_speed; }

    /// 停止当前片段（幂等）。
    void stop();

    bool isPlaying() const;
    bool isLooping() const { return m_loop; }
    QString currentPath() const { return m_path; }
    media::ClipInfo clipInfo() const { return m_info; }

    /// 同步探测：打开片段读元信息，可选解码首帧（自检/单测/缩略图用）。
    static bool probe(const QString &path, media::ClipInfo *info,
                      QImage *firstFrame = nullptr, QString *error = nullptr);

signals:
    void frameReady(const QImage &frame);
    void clipFinished();
    void failed(const QString &error);

private slots:
    void onTick();

private:
    struct Shared;

    void finishWorker();
    int intervalMs() const;

    std::shared_ptr<Shared> m_state;
    std::thread m_worker;
    QTimer *m_timer = nullptr;
    bool m_loop = false;
    double m_fps = 24.0;
    double m_speed = 1.0;
    QString m_path;
    media::ClipInfo m_info;
};

}  // namespace pet
