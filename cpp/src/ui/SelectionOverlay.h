#pragma once

#include <QImage>
#include <QRect>
#include <QSize>
#include <QWidget>

class QPushButton;

namespace pet {

/// 截图提问的框选覆盖层（M4-T17，对齐旧版 `pet/screen_capture/overlay.py`）：
/// 冻结帧全屏铺底 + 非选区压暗（DIM_ALPHA=80，选区内外一眼可分）+ 白色虚线选区
/// 框 + 左上角尺寸标签；松手且选区可用后选区钉住、下方浮出动作条
/// （提取文字 / 翻译 / 问问肥鱼 / 复制图像 / 取消；M4-T20 补上「翻译」——
/// 翻译服务引擎见 core/TranslateService.h）。
///
/// - Enter = 默认动作（提取文字，旧版口径）；Esc 全程取消（cancelled("esc")）；
/// - **没有框住任何东西时动作条不出现、Enter 无效**：两个方向都小于
///   MIN_SELECTION_SIDE=8px 的拖拽等于没框——空选区进下游纯属浪费，交互层就挡
///   （旧版同口径）；
/// - 空白处重新按下 = 丢弃旧选区重框，动作条收起；
/// - 能力闸门（旧版盲审 m10）：没法用的动作留位置、置灰、写明原因——点了才报错
///   的旧行为不如不让点；
/// - 选区用组件逻辑坐标（= 主屏逻辑坐标），裁剪换算由持有冻结帧的调用方做。
class SelectionOverlay : public QWidget {
    Q_OBJECT

public:
    enum class Action { Ocr, Translate, Ask, Copy };
    Q_ENUM(Action)

    explicit SelectionOverlay(const QImage &freezeFrame, QWidget *parent = nullptr);

    /// 能力闸门：false 的动作置灰并写原因 tooltip（缺省都可用）。
    /// `translateAvailable` = 翻译服务已配齐（至少一家供应商有编号与密钥）。
    void setCapabilities(bool ocrAvailable, bool askAvailable, bool translateAvailable = true);

    /// 当前选区（组件逻辑坐标；未框选时为空矩形）。
    QRect selection() const { return m_selection; }
    /// 选区能否进下游：非空且两方向都不小于 MIN_SELECTION_SIDE=8（旧版 _usable）。
    bool selectionUsable() const;

    static constexpr int kMinSelectionSide = 8;  // 旧版 MIN_SELECTION_SIDE
    static constexpr int kDimAlpha = 80;         // 旧版 DIM_ALPHA

    /// 清空进程内「上次选区记忆」（按屏幕逻辑尺寸分槽；测试/重置用）。
    static void clearSelectionMemory();

signals:
    /// 动作条点击 / Enter（默认提取文字）。`selection` 为组件逻辑坐标。
    void actionTriggered(pet::SelectionOverlay::Action action, const QRect &selection);
    /// Esc 取消（reason="esc"，旧版 selection_cancelled 口径）。
    void cancelled(const QString &reason);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void buildActionBar();
    void positionActionBar();
    void confirmAction(Action action);
    QRectF selectionPhysicalRect() const;

    QImage m_frame;        // 冻结帧（物理像素，dpr 随图携带）
    QRect m_selection;     // 当前选区（逻辑坐标）
    QPoint m_startPoint;   // 本次拖拽起点
    bool m_selecting = false;
    QWidget *m_actionBar = nullptr;
    QPushButton *m_ocrButton = nullptr;
    QPushButton *m_translateButton = nullptr;
    QPushButton *m_askButton = nullptr;
    QPushButton *m_copyButton = nullptr;
};

}  // namespace pet
