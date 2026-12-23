#pragma once

#include <QDialog>
#include <QJsonObject>

#include "core/ClickTalk.h"
#include <QString>
#include <QStringList>

class QListWidget;
class QPlainTextEdit;

namespace pet {

/// 点击动画台词绑定编辑对话框（M4-T33，移植旧版 pet/click_talk_dialog.py）：
/// 左侧当前角色点击动画名，右侧每行一条专属自言自语台词；保存返回整份角色档案
/// （保留其它角色与档案字段），点击桌宠时优先播放当前动画绑定的台词。
class ClickTalkBindingsDialog : public QDialog {
    Q_OBJECT

public:
    ClickTalkBindingsDialog(const QString &characterId, const QJsonObject &profiles,
                            const QString &assetsDir, QWidget *parent = nullptr);

    /// 保存后的整份角色档案（含本次编辑）；仅在 accept() 后有效。
    QJsonObject updatedProfiles() const { return m_updatedProfiles; }
    const QStringList &clickNames() const { return m_clickNames; }

private slots:
    void loadSelected(int row);
    void save();

private:
    QString m_characterId;
    QStringList m_clickNames;
    QJsonObject m_profiles;
    QJsonObject m_updatedProfiles;
    clicktalk::Bindings m_bindings;
    QListWidget *m_list = nullptr;
    QPlainTextEdit *m_textEdit = nullptr;
};

}  // namespace pet
