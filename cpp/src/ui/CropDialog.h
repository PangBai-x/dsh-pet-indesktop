#pragma once

#include <QDialog>
#include <QPixmap>
#include <QRectF>

namespace pet {

class CropCanvas;

/// 对话背景裁切取景编辑器（M4-T32，移植自旧版 pet/chat/crop_dialog.py）：
/// 画布 contain 显示原图、选区外压暗 + 三分线；拖拽移动选区、滚轮缩放（按窗口
/// 纵横比保比并夹回画面）；「重置为主题默认」表示清掉自定义取景
/// （chat_bg_crops 中该背景的条目）。选区以归一化 (x, y, w, h) 返回。
class CropDialog : public QDialog {
    Q_OBJECT

public:
    CropDialog(const QPixmap &pixmap, const QRectF &initialBox, qreal viewAspect,
               QWidget *parent = nullptr);

    /// 用户点了「重置为主题默认」：调用方应从 chat_bg_crops 删除该背景条目。
    bool resetRequested() const { return m_resetRequested; }
    /// 当前选区（归一化 x/y/w/h）；重置时无意义。
    QRectF cropBox() const;

private:
    CropCanvas *m_canvas = nullptr;
    bool m_resetRequested = false;
};

}  // namespace pet
