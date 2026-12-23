#include "ui/ClickTalkBindingsDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace pet {

ClickTalkBindingsDialog::ClickTalkBindingsDialog(const QString &characterId,
                                                 const QJsonObject &profiles,
                                                 const QString &assetsDir, QWidget *parent)
    : QDialog(parent), m_characterId(clicktalk::canonicalCharacterId(characterId)),
      m_profiles(profiles), m_bindings(clicktalk::bindingsFor(profiles, m_characterId)) {
    m_clickNames = clicktalk::discoverClickNames(assetsDir, m_characterId);
    setWindowTitle(QStringLiteral("点击动画台词绑定"));
    resize(560, 420);
    setMinimumSize(480, 360);

    auto *layout = new QVBoxLayout(this);
    auto *hint = new QLabel(
        QStringLiteral("每个点击动画可绑定多条专属自言自语台词，每行一条。\n"
                       "点击桌宠时会优先播放当前动画绑定的台词；未绑定时回退全局随机自言自语。"),
        this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *body = new QHBoxLayout();
    m_list = new QListWidget(this);
    m_list->addItems(m_clickNames);
    m_list->setFixedWidth(200);
    body->addWidget(m_list);
    auto *right = new QVBoxLayout();
    right->addWidget(new QLabel(QStringLiteral("绑定台词（每行一条）："), this));
    m_textEdit = new QPlainTextEdit(this);
    right->addWidget(m_textEdit, 1);
    body->addLayout(right, 1);
    layout->addLayout(body, 1);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto *save = new QPushButton(QStringLiteral("保存"), this);
    auto *cancel = new QPushButton(QStringLiteral("取消"), this);
    connect(save, &QPushButton::clicked, this, &ClickTalkBindingsDialog::save);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    connect(m_list, &QListWidget::currentRowChanged, this,
            &ClickTalkBindingsDialog::loadSelected);
    if (!m_clickNames.isEmpty())
        m_list->setCurrentRow(0);
}

void ClickTalkBindingsDialog::loadSelected(int row) {
    if (row < 0 || row >= m_clickNames.size()) {
        m_textEdit->clear();
        return;
    }
    m_textEdit->setPlainText(m_bindings.value(m_clickNames.at(row)).join(QLatin1Char('\n')));
}

void ClickTalkBindingsDialog::save() {
    const int row = m_list->currentRow();
    if (row >= 0 && row < m_clickNames.size()) {
        QStringList texts;
        for (const QString &raw : m_textEdit->toPlainText().split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed();
            if (!line.isEmpty() && !texts.contains(line))
                texts.append(line.left(120));
            if (texts.size() >= 50)
                break;
        }
        const QString actionId = m_clickNames.at(row);
        if (texts.isEmpty())
            m_bindings.remove(actionId);
        else
            m_bindings.insert(actionId, texts);
    }
    m_updatedProfiles = clicktalk::setBindings(m_profiles, m_characterId, m_bindings);
    accept();
}

}  // namespace pet
