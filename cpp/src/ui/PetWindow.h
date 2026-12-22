#pragma once

#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QWidget>

#include "core/CharacterLibrary.h"
#include "core/Config.h"

class QMouseEvent;
class QPaintEvent;

namespace pet {

class ClipPlayer;
class SpeechBubble;

/// 桌宠主窗（M1）：
/// 无边框 / 透明背景 / 置顶 / 不进任务栏 / 不抢前台焦点；显示角色 webm 动画
/// （保留 alpha，按 640×360 画布 × 0.72 缩放绘制）。
///
/// 交互（与 Python 版口径对齐）：
/// - 左键按在角色不透明像素上才开始拖动/点击（透明区不响应）；
/// - 位移超过阈值 = 拖动：播放拖拽悬空动画（循环），松开回待机并落盘位置；
/// - 未拖动 = 点击：随机播一条点击回应（一次性）+ 点击音效；若开启
///   ``click_show_self_talk`` 再弹气泡。一次点击回应未结束（动画没播完或
///   气泡还在屏上）时再次点击直接忽略（点击互动门禁）。
/// - 右键菜单：隐藏到托盘 / 回到右下角 / 退出。
class PetWindow : public QWidget {
    Q_OBJECT

public:
    explicit PetWindow(QString assetsDir, QWidget *parent = nullptr);
    ~PetWindow() override;

    /// 收口：停动画解码线程、收起气泡（退出/关闭时调用，幂等）。
    void shutdown();

    /// 应用配置（点击音效/点击自言自语开关与台词/气泡时长）。
    void applyConfig(const Config &cfg);

    /// 恢复窗口位置：合法（落在某个屏幕可见区域内）就照记录恢复，否则回默认右下角。
    void restorePosition(const QPoint &saved);
    /// 回到主屏右下角（保留边距）。
    void resetToDefaultCorner();
    /// 托盘/窗口图标（assets/icon.ico；缺失时走回退图标）。
    QIcon trayIcon() const;
    QPoint suggestedPosition() const { return m_suggestedPos; }
    QString assetsDir() const { return m_assetsDir; }
    const CharacterLibrary &library() const { return m_library; }
    bool animationReady() const { return !m_frame.isNull(); }

    /// 点击互动门禁是否生效（点击回应动画未播完 或 气泡还在屏上）。
    bool clickGateActive() const { return m_clickReactionActive; }
    /// 触发一次点击回应（门禁生效/无点击素材时返回 false）。
    bool triggerClickReaction();

    /// 当前头顶气泡控件（首次访问时创建）。
    SpeechBubble *bubble();

signals:
    /// 拖动结束（或「回到右下角」）后位置有变，由控制器落盘。
    void positionCommitted(QPoint pos);
    void hideRequested();
    void quitRequested();
    void clickReactionStarted(const QString &clipName);
    void animationError(const QString &message);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onClipFrame(const QImage &frame);
    void onClipFinished();
    void onClipFailed(const QString &error);
    void onBubbleHidden();

private:
    enum class Mode { Idle, Click, Drag };

    QPoint defaultCornerPos() const;
    bool isOnSomeScreen(const QPoint &topLeft) const;
    void showContextMenu(const QPoint &globalPos);
    bool alphaHit(const QPoint &widgetPos) const;
    bool playClip(const QString &path, bool loop, Mode mode);
    void playIdle();
    void updateModeForDrag();
    QPoint bubbleAnchorGlobal() const;
    SpeechBubble *ensureBubble();
    void dismissBubble();

    QString m_assetsDir;
    QPixmap m_icon;
    Config m_cfg;
    CharacterLibrary m_library;
    ClipPlayer *m_player = nullptr;
    SpeechBubble *m_bubble = nullptr;
    QImage m_frame;
    QPoint m_suggestedPos{-1, -1};
    bool m_dragging = false;
    bool m_dragMoved = false;
    QPoint m_dragOffset;
    QPoint m_pressGlobal;

    Mode m_mode = Mode::Idle;
    bool m_started = false;
    bool m_clickReactionActive = false;
    bool m_clickBubbleActive = false;
    int m_lastClickIndex = -1;
    QString m_clickSoundPath;
};

}  // namespace pet
