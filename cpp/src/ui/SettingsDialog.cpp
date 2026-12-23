#include "ui/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <functional>

#include "core/Chime.h"
#include "core/CharacterLibrary.h"
#include "core/DshProtocol.h"
#include "core/EdgeTts.h"
#include "core/Festival.h"
#include "core/HotkeySpec.h"
#include "core/Physics.h"
#include "platform/AutoStart.h"

#ifndef PET_CPP_VERSION
#define PET_CPP_VERSION "unknown"
#endif

namespace pet {

namespace {

/// 递归拷贝目录（角色包导入；返回 false 时调用方清理半成品）。
bool copyDir(const QString &src, const QString &dst) {
    const QDir sourceDir(src);
    if (!QDir().mkpath(dst))
        return false;
    for (const QFileInfo &entry :
         sourceDir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString target = QDir(dst).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDir(entry.absoluteFilePath(), target))
                return false;
        } else {
            if (!QFile::copy(entry.absoluteFilePath(), target))
                return false;
        }
    }
    return true;
}

/// 热键录制输入框：只读显示当前规范组合键；点「录制」后按下一个组合键即捕获。
class HotkeyEdit : public QLineEdit {
public:
    explicit HotkeyEdit(QWidget *parent = nullptr) : QLineEdit(parent) {
        setReadOnly(true);
        setPlaceholderText(QStringLiteral("未设置"));
        setMinimumWidth(170);
    }

    void beginCapture() {
        m_recording = true;
        m_previous = text();
        setPlaceholderText(QStringLiteral("请按下组合键…（Esc 取消）"));
        clear();
        setFocus();
    }

    bool isCapturing() const { return m_recording; }

    std::function<void(const QString &)> captured;

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (!m_recording) {
            QLineEdit::keyPressEvent(event);
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            cancelCapture();
            event->accept();
            return;
        }
        const QString text = hotkey::fromKeyEvent(event->key(), event->modifiers());
        if (text.isEmpty()) {
            // 纯修饰键或未收录按键：继续等（提示保持）。
            event->accept();
            return;
        }
        m_recording = false;
        setText(text);
        setPlaceholderText(QStringLiteral("未设置"));
        if (captured)
            captured(text);
        event->accept();
    }

    void focusOutEvent(QFocusEvent *event) override {
        if (m_recording)
            cancelCapture();
        QLineEdit::focusOutEvent(event);
    }

private:
    void cancelCapture() {
        m_recording = false;
        setText(m_previous);
        setPlaceholderText(QStringLiteral("未设置"));
    }

    bool m_recording = false;
    QString m_previous;
};

/// 空表单容器：QFormLayout 由调用方直接安装到该 widget（一个 widget 只能有一个
/// layout，这里不能再预设 QVBoxLayout，否则表单布局安装失败、控件全部失控）。
QWidget *formHost(QWidget *parent) {
    return new QWidget(parent);
}

}  // namespace

// ── 分类分页骨架（M4-T11 修订）────────────────────────────────────────────

QWidget *SettingsDialog::makePage(const QString &title, const QList<QWidget *> &cards) {
    auto *page = new QWidget(m_pages);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 8, 8);
    layout->setSpacing(12);
    auto *pageTitle = new QLabel(title, page);
    pageTitle->setObjectName(QStringLiteral("settingsPageTitle"));
    layout->addWidget(pageTitle);
    for (QWidget *card : cards) {
        card->setParent(page);
        layout->addWidget(card);
    }
    layout->addStretch(1);
    auto *scroll = new QScrollArea(m_pages);
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(page);
    return scroll;
}

QFrame *SettingsDialog::makeCard(const QString &sectionTitle, QWidget *formWidget) {
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("settingsCard"));
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);
    if (!sectionTitle.isEmpty()) {
        auto *label = new QLabel(sectionTitle, card);
        label->setObjectName(QStringLiteral("settingsSectionTitle"));
        layout->addWidget(label);
    }
    formWidget->setParent(card);
    layout->addWidget(formWidget);
    return card;
}

QWidget *SettingsDialog::makeHint(const QString &text) {
    auto *label = new QLabel(text, this);
    label->setObjectName(QStringLiteral("settingHint"));
    label->setWordWrap(true);
    return label;
}

SettingsDialog::SettingsDialog(const uitheme::Theme &theme, const QString &assetsDir,
                               const Config &current, const QString &userDataDir,
                               QWidget *parent)
    : QDialog(parent), m_base(current), m_assetsDir(assetsDir),
      m_userDataDir(userDataDir), m_theme(theme) {
    setWindowTitle(QStringLiteral("鲸鱼娘 · 设置"));
    resize(760, 640);
    setMinimumSize(680, 540);
    // 二次元样式（M4-T11 修订）：底座 + 侧栏导航/白卡片（对齐重构前的分类视觉）
    setStyleSheet(uitheme::dialogStyleSheet(theme) + uitheme::settingsStyleSheet(theme));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(10);
    auto *body = new QHBoxLayout;
    body->setSpacing(10);
    root->addLayout(body, 1);

    // ---- 左侧分类导航（像重构前：灰白侧栏 + 圆角选中行 + 品牌位）----
    auto *sidebarPane = new QWidget(this);
    sidebarPane->setObjectName(QStringLiteral("sidebarPane"));
    sidebarPane->setFixedWidth(172);
    auto *sideLayout = new QVBoxLayout(sidebarPane);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(0);
    auto *brand = new QLabel(QStringLiteral("鲸鱼娘"), sidebarPane);
    brand->setObjectName(QStringLiteral("sidebarBrand"));
    sideLayout->addWidget(brand);
    auto *version = new QLabel(QStringLiteral("C++ 桌宠 v" PET_CPP_VERSION), sidebarPane);
    version->setObjectName(QStringLiteral("sidebarVersion"));
    sideLayout->addWidget(version);
    m_sidebar = new QListWidget(sidebarPane);
    m_sidebar->setObjectName(QStringLiteral("settingsSidebar"));
    for (const QString &label : {QStringLiteral("常规"), QStringLiteral("桌宠行为"),
                                 QStringLiteral("自言自语"), QStringLiteral("DSH 连接"),
                                 QStringLiteral("语音"), QStringLiteral("快捷键"),
                                 QStringLiteral("主动播报")})
        m_sidebar->addItem(label);
    sideLayout->addWidget(m_sidebar, 1);  // 列表吃满剩余高度（7 个分类全部可见）
    body->addWidget(sidebarPane);

    m_pages = new QStackedWidget(this);
    body->addWidget(m_pages, 1);

    // ════ 常规：应用（自启/更新）+ 角色 ════
    {
        QWidget *appHost = formHost(this);
        auto *appForm = new QFormLayout(appHost);
        // 系统自启配置是唯一真相（不进 config.json），勾选状态直接查注册表；
        // 保存时即时生效并回读验证。
        m_autostart = new QCheckBox(QStringLiteral("开机自动启动鲸鱼娘"), appHost);
        m_autostart->setChecked(AutoStart::isEnabled());
        appForm->addRow(m_autostart);
        m_autoUpdate = new QCheckBox(QStringLiteral("启动后自动检查更新（手动「检查更新」不受影响）"), appHost);
        m_autoUpdate->setChecked(current.autoUpdateEnabled);
        appForm->addRow(m_autoUpdate);

        QWidget *characterHost = formHost(this);
        auto *characterForm = new QFormLayout(characterHost);
        m_character = new QComboBox(characterHost);
        collectCharacters(assetsDir, current.character);
        characterForm->addRow(QStringLiteral("角色"), m_character);
        // 导入角色包（M4-T10-7）：选目录 → 校验 videos/manifest.json → 拷到
        // <userDataDir>/characters/<id> → 重载下拉；角色素材重启加载，保存后提示。
        if (!userDataDir.isEmpty()) {
            auto *importRow = new QHBoxLayout();
            auto *importBtn = new QPushButton(QStringLiteral("导入角色包…"), characterHost);
            m_importStatus = new QLabel(characterHost);
            m_importStatus->setWordWrap(true);
            m_importStatus->setObjectName(QStringLiteral("settingHint"));
            importRow->addWidget(importBtn);
            importRow->addWidget(m_importStatus, 1);
            characterForm->addRow(importRow);
            connect(importBtn, &QPushButton::clicked, this, [this]() {
                const QString source = QFileDialog::getExistingDirectory(
                    this, QStringLiteral("选择角色包目录（含 videos/manifest.json）"),
                    m_userDataDir);
                if (source.isEmpty())
                    return;
                const QString manifest =
                    QDir(source).filePath(QStringLiteral("videos/manifest.json"));
                if (!QFileInfo::exists(manifest)) {
                    m_importStatus->setText(QStringLiteral("所选目录没有 videos/manifest.json，不是角色包。"));
                    return;
                }
                // 包名：根 character.json 的 name → manifest.json 的 name → 目录名。
                QString packName = QFileInfo(source).fileName();
                const QString packIndex = QDir(source).filePath(QStringLiteral("character.json"));
                for (const QString &probe : {packIndex, manifest}) {
                    QFile file(probe);
                    if (!file.open(QIODevice::ReadOnly))
                        continue;
                    const QJsonObject obj =
                        QJsonDocument::fromJson(file.readAll()).object();
                    const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
                    if (!name.isEmpty()) {
                        packName = name;
                        break;
                    }
                }
                QString dirId = packName;
                dirId.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9\\u4e00-\\u9fa5_-]")));
                if (dirId.isEmpty())
                    dirId = QStringLiteral("pack_%1").arg(QDateTime::currentSecsSinceEpoch());
                const QString target =
                    QDir(m_userDataDir).filePath(QStringLiteral("characters/%1").arg(dirId));
                if (QDir(target).exists()) {
                    m_importStatus->setText(
                        QStringLiteral("已存在同名角色包：%1（请先移除 %2 再导入）。")
                            .arg(dirId, target));
                    return;
                }
                if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
                    m_importStatus->setText(QStringLiteral("创建目标目录失败。"));
                    return;
                }
                if (!copyDir(source, target)) {
                    QDir(target).removeRecursively();
                    m_importStatus->setText(QStringLiteral("拷贝角色包失败，已清理半成品。"));
                    return;
                }
                qInfo().noquote() << "角色包已导入：" << source << "→" << target;
                m_character->clear();
                collectCharacters(m_assetsDir, m_base.character);
                int index = m_character->findData(dirId);
                if (index >= 0)
                    m_character->setCurrentIndex(index);
                m_importStatus->setText(
                    QStringLiteral("已导入角色包「%1」。选中后点「保存」，重启鲸鱼娘生效。").arg(packName));
            });
        }
        m_pages->addWidget(makePage(
            QStringLiteral("常规"),
            {makeCard(QStringLiteral("应用"), appHost),
             makeCard(QStringLiteral("角色"), characterHost)}));
    }

    // ════ 桌宠行为：互动 + 点击与音效 ════
    {
        QWidget *interactHost = formHost(this);
        auto *interactForm = new QFormLayout(interactHost);
        m_dragPhysics = new QCheckBox(QStringLiteral("拖拽物理（弹簧跟随鼠标，松手按速度甩出）"),
                                      interactHost);
        m_dragPhysics->setChecked(current.dragPhysics);
        interactForm->addRow(m_dragPhysics);

        m_throwStrength = new QComboBox(interactHost);
        m_throwStrength->addItem(QStringLiteral("轻"), QStringLiteral("gentle"));
        m_throwStrength->addItem(QStringLiteral("标准"), QStringLiteral("standard"));
        m_throwStrength->addItem(QStringLiteral("强"), QStringLiteral("strong"));
        m_throwStrength->addItem(QStringLiteral("疯狂"), QStringLiteral("crazy"));
        const int strengthIndex =
            m_throwStrength->findData(physics::normalizeThrowStrength(current.throwStrength));
        m_throwStrength->setCurrentIndex(strengthIndex >= 0 ? strengthIndex : 1);
        interactForm->addRow(QStringLiteral("甩出力度"), m_throwStrength);
        connect(m_dragPhysics, &QCheckBox::toggled, m_throwStrength, &QWidget::setEnabled);
        m_throwStrength->setEnabled(current.dragPhysics);

        m_noMove = new QCheckBox(QStringLiteral("禁止自动走动（转向与随机动作仍会播放）"),
                                 interactHost);
        m_noMove->setChecked(current.noMove);
        interactForm->addRow(m_noMove);

        QWidget *clickHost = formHost(this);
        auto *clickForm = new QFormLayout(clickHost);
        auto *soundRow = new QWidget(clickHost);
        auto *soundLayout = new QHBoxLayout(soundRow);
        soundLayout->setContentsMargins(0, 0, 0, 0);
        m_clickSoundEnabled = new QCheckBox(QStringLiteral("点击音效"), soundRow);
        m_clickSoundEnabled->setChecked(current.clickSoundEnabled);
        m_clickSoundVolume = new QSpinBox(soundRow);
        m_clickSoundVolume->setRange(0, 100);
        m_clickSoundVolume->setSingleStep(5);
        m_clickSoundVolume->setSuffix(QStringLiteral(" %"));
        m_clickSoundVolume->setValue(qBound(0, current.clickSoundVolume, 100));
        soundLayout->addWidget(m_clickSoundEnabled);
        soundLayout->addSpacing(16);
        soundLayout->addWidget(new QLabel(QStringLiteral("音量"), soundRow));
        soundLayout->addWidget(m_clickSoundVolume);
        soundLayout->addStretch(1);
        connect(m_clickSoundEnabled, &QCheckBox::toggled, m_clickSoundVolume,
                &QSpinBox::setEnabled);
        m_clickSoundVolume->setEnabled(current.clickSoundEnabled);
        clickForm->addRow(soundRow);

        m_clickShowSelfTalk = new QCheckBox(QStringLiteral("点击回应时弹一句自言自语"), clickHost);
        m_clickShowSelfTalk->setChecked(current.clickShowSelfTalk);
        clickForm->addRow(m_clickShowSelfTalk);

        m_pages->addWidget(makePage(
            QStringLiteral("桌宠行为"),
            {makeCard(QStringLiteral("互动"), interactHost),
             makeCard(QStringLiteral("点击与音效"), clickHost)}));
    }

    // ════ 自言自语 ════
    {
        QWidget *talkHost = formHost(this);
        auto *talkForm = new QFormLayout(talkHost);
        m_selfTalkEnabled = new QCheckBox(QStringLiteral("启用自动自言自语"), talkHost);
        m_selfTalkEnabled->setChecked(current.selfTalkEnabled);
        talkForm->addRow(m_selfTalkEnabled);

        auto *intervalRow = new QWidget(talkHost);
        auto *intervalLayout = new QHBoxLayout(intervalRow);
        intervalLayout->setContentsMargins(0, 0, 0, 0);
        m_selfTalkMin = new QDoubleSpinBox(intervalRow);
        m_selfTalkMin->setRange(5.0, 3600.0);
        m_selfTalkMin->setDecimals(0);
        m_selfTalkMin->setSingleStep(5.0);
        m_selfTalkMin->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkMin->setValue(qBound(5.0, current.selfTalkMinInterval, 3600.0));
        m_selfTalkMax = new QDoubleSpinBox(intervalRow);
        m_selfTalkMax->setRange(5.0, 3600.0);
        m_selfTalkMax->setDecimals(0);
        m_selfTalkMax->setSingleStep(5.0);
        m_selfTalkMax->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkMax->setValue(qBound(5.0, current.selfTalkMaxInterval, 3600.0));
        intervalLayout->addWidget(new QLabel(QStringLiteral("最小间隔"), intervalRow));
        intervalLayout->addWidget(m_selfTalkMin);
        intervalLayout->addSpacing(12);
        intervalLayout->addWidget(new QLabel(QStringLiteral("最大间隔"), intervalRow));
        intervalLayout->addWidget(m_selfTalkMax);
        intervalLayout->addStretch(1);
        talkForm->addRow(QStringLiteral("随机间隔"), intervalRow);

        m_selfTalkDuration = new QDoubleSpinBox(talkHost);
        m_selfTalkDuration->setRange(1.0, 300.0);
        m_selfTalkDuration->setDecimals(1);
        m_selfTalkDuration->setSingleStep(0.5);
        m_selfTalkDuration->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkDuration->setValue(qBound(1.0, current.selfTalkDurationSeconds, 300.0));
        talkForm->addRow(QStringLiteral("气泡停留"), m_selfTalkDuration);

        m_selfTalkTexts = new QPlainTextEdit(talkHost);
        m_selfTalkTexts->setPlaceholderText(
            QStringLiteral("每行一句台词（留空使用默认五句，单句最长 120 字）"));
        m_selfTalkTexts->setPlainText(current.selfTalkTexts.join(QLatin1Char('\n')));
        m_selfTalkTexts->setMinimumHeight(96);
        talkForm->addRow(QStringLiteral("台词"), m_selfTalkTexts);

        m_pages->addWidget(makePage(
            QStringLiteral("自言自语"),
            {makeCard(QStringLiteral("自动自言自语"), talkHost)}));
    }

    // ════ DSH 连接 ════
    {
        QWidget *dshHost = formHost(this);
        auto *dshForm = new QFormLayout(dshHost);
        dshForm->addRow(makeHint(
            QStringLiteral("所有 AI 能力由 DSH 提供（无本地模型回退）；未启用时对话等入口会显式提示未连接。")));

        m_dshEnabled = new QCheckBox(QStringLiteral("启用 DSH 原生后端"), dshHost);
        m_dshEnabled->setChecked(current.dshEnabled);
        dshForm->addRow(m_dshEnabled);

        m_dshBaseUrl = new QLineEdit(dshHost);
        m_dshBaseUrl->setPlaceholderText(QStringLiteral("http://127.0.0.1:3001"));
        m_dshBaseUrl->setText(current.dshBaseUrl);
        dshForm->addRow(QStringLiteral("DSH 地址"), m_dshBaseUrl);

        m_dshToken = new QLineEdit(dshHost);
        m_dshToken->setEchoMode(QLineEdit::Password);
        m_dshToken->setPlaceholderText(QStringLiteral("连接口令（可留空）"));
        m_dshToken->setText(current.dshToken);
        dshForm->addRow(QStringLiteral("口令"), m_dshToken);

        m_dshEntry = new QLineEdit(dshHost);
        m_dshEntry->setPlaceholderText(QStringLiteral("pet-ai"));
        m_dshEntry->setText(current.dshEntry);
        dshForm->addRow(QStringLiteral("对话入口"), m_dshEntry);

        m_fileInterpret = new QCheckBox(QStringLiteral("拖入文本文件时自动解读（pet-files 入口）"), dshHost);
        m_fileInterpret->setChecked(current.fileInterpretEnabled);
        dshForm->addRow(m_fileInterpret);
        connect(m_dshEnabled, &QCheckBox::toggled, m_fileInterpret, &QWidget::setEnabled);
        m_fileInterpret->setEnabled(current.dshEnabled);

        connect(m_dshEnabled, &QCheckBox::toggled, m_dshBaseUrl, &QWidget::setEnabled);
        connect(m_dshEnabled, &QCheckBox::toggled, m_dshToken, &QWidget::setEnabled);
        connect(m_dshEnabled, &QCheckBox::toggled, m_dshEntry, &QWidget::setEnabled);
        m_dshBaseUrl->setEnabled(current.dshEnabled);
        m_dshToken->setEnabled(current.dshEnabled);
        m_dshEntry->setEnabled(current.dshEnabled);
        m_pages->addWidget(makePage(
            QStringLiteral("DSH 连接"),
            {makeCard(QStringLiteral("AI 能力（对话 / 文件解读）"), dshHost)}));
    }

    // ════ 语音 ════
    {
        QWidget *readHost = formHost(this);
        auto *readForm = new QFormLayout(readHost);
        readForm->addRow(makeHint(
            QStringLiteral("朗读优先走 DSH 插件语音合成（供应商 / 音色在 DSH 设置里配）；"
                           "DSH 未启用或合成失败时自动改用本地 edge 语音兜底（免 Key，需联网）；"
                           "语音期间点击音效自动压低。")));
        auto *voiceRow = new QWidget(readHost);
        auto *voiceLayout = new QHBoxLayout(voiceRow);
        voiceLayout->setContentsMargins(0, 0, 0, 0);
        m_replyRead = new QCheckBox(QStringLiteral("念出回复（自动朗读 AI 回复）"), voiceRow);
        m_replyRead->setChecked(current.chatReplyVoiceEnabled);
        m_voiceVolume = new QSpinBox(voiceRow);
        m_voiceVolume->setRange(0, 100);
        m_voiceVolume->setSingleStep(5);
        m_voiceVolume->setSuffix(QStringLiteral(" %"));
        m_voiceVolume->setValue(qBound(0, current.chatReplyVoiceVolume, 100));
        voiceLayout->addWidget(m_replyRead);
        voiceLayout->addSpacing(16);
        voiceLayout->addWidget(new QLabel(QStringLiteral("朗读音量"), voiceRow));
        voiceLayout->addWidget(m_voiceVolume);
        voiceLayout->addStretch(1);
        readForm->addRow(voiceRow);

        QWidget *edgeHost = formHost(this);
        auto *edgeForm = new QFormLayout(edgeHost);
        m_edgeVoice = new QComboBox(edgeHost);
        for (const auto &option : EdgeTts::voiceOptions())
            m_edgeVoice->addItem(option.second, option.first);
        const QString edgeVoice = EdgeTts::normalizeVoice(current.edgeTtsVoice);
        int edgeVoiceIndex = m_edgeVoice->findData(edgeVoice);
        if (edgeVoiceIndex < 0) {
            m_edgeVoice->addItem(edgeVoice, edgeVoice);
            edgeVoiceIndex = m_edgeVoice->count() - 1;
        }
        m_edgeVoice->setCurrentIndex(edgeVoiceIndex);
        edgeForm->addRow(QStringLiteral("本地兜底音色"), m_edgeVoice);
        auto *edgeParamsRow = new QWidget(edgeHost);
        auto *edgeParamsLayout = new QHBoxLayout(edgeParamsRow);
        edgeParamsLayout->setContentsMargins(0, 0, 0, 0);
        m_edgeRate = new QSpinBox(edgeParamsRow);
        m_edgeRate->setRange(-100, 100);
        m_edgeRate->setSingleStep(5);
        m_edgeRate->setSuffix(QStringLiteral(" %"));
        m_edgeRate->setValue(qBound(-100, current.edgeTtsRate, 100));
        m_edgePitch = new QSpinBox(edgeParamsRow);
        m_edgePitch->setRange(-50, 50);
        m_edgePitch->setSingleStep(5);
        m_edgePitch->setSuffix(QStringLiteral(" Hz"));
        m_edgePitch->setValue(qBound(-50, current.edgeTtsPitch, 50));
        edgeParamsLayout->addWidget(new QLabel(QStringLiteral("语速"), edgeParamsRow));
        edgeParamsLayout->addWidget(m_edgeRate);
        edgeParamsLayout->addSpacing(12);
        edgeParamsLayout->addWidget(new QLabel(QStringLiteral("音调"), edgeParamsRow));
        edgeParamsLayout->addWidget(m_edgePitch);
        edgeParamsLayout->addStretch(1);
        edgeForm->addRow(QStringLiteral("兜底语速 / 音调"), edgeParamsRow);

        m_pages->addWidget(makePage(
            QStringLiteral("语音"),
            {makeCard(QStringLiteral("回复朗读（TTS）"), readHost),
             makeCard(QStringLiteral("本地兜底音色"), edgeHost)}));
    }

    // ════ 快捷键 ════
    {
        QWidget *hotkeyHost = formHost(this);
        auto *hotkeyForm = new QFormLayout(hotkeyHost);
        hotkeyForm->addRow(makeHint(
            QStringLiteral("留空 = 不绑定；需至少一个修饰键（Ctrl/Alt/Shift/Win），F1–F24 可单键。"
                           "Raw Input 主通道（管理员权限全屏游戏也生效），不可用时自动回退旧通道。")));
        auto addHotkeyRow = [&](const QString &action, const QString &initial) -> QLineEdit * {
            auto *row = new QWidget(hotkeyHost);
            auto *lay = new QHBoxLayout(row);
            lay->setContentsMargins(0, 0, 0, 0);
            auto *edit = new HotkeyEdit(row);
            edit->setText(hotkey::normalize(initial));
            auto *record = new QPushButton(QStringLiteral("录制"), row);
            auto *clear = new QPushButton(QStringLiteral("清除"), row);
            lay->addWidget(edit, 1);
            lay->addWidget(record);
            lay->addWidget(clear);
            QObject::connect(record, &QPushButton::clicked, edit, [edit, record]() {
                edit->beginCapture();
                record->setText(QStringLiteral("按下组合键…"));
            });
            QObject::connect(edit, &QLineEdit::textChanged, record, [record, edit](const QString &) {
                if (!edit->isCapturing())
                    record->setText(QStringLiteral("录制"));
            });
            QObject::connect(clear, &QPushButton::clicked, edit, [edit]() {
                edit->setText(QString());
            });
            hotkeyForm->addRow(hotkey::actionLabel(action), row);
            return edit;
        };
        m_hotkeyLookScreen = addHotkeyRow(QStringLiteral("look_screen"), current.hotkeyLookScreen);
        m_hotkeyScreenCapture =
            addHotkeyRow(QStringLiteral("screen_capture"), current.hotkeyScreenCapture);
        m_hotkeyVoiceRecord = addHotkeyRow(QStringLiteral("voice_record"), current.hotkeyVoiceRecord);
        m_hotkeyVoiceSend = addHotkeyRow(QStringLiteral("voice_send"), current.hotkeyVoiceSend);
        m_hotkeyVoiceCapture =
            addHotkeyRow(QStringLiteral("voice_capture_send"), current.hotkeyVoiceCapture);
        m_pages->addWidget(makePage(
            QStringLiteral("快捷键"),
            {makeCard(QStringLiteral("全局快捷键"), hotkeyHost)}));
    }

    // ════ 主动播报：报时 / 节日 / 每日一签 ════
    {
        QWidget *chimeHost = formHost(this);
        auto *chimeForm = new QFormLayout(chimeHost);
        chimeForm->addRow(makeHint(
            QStringLiteral("报时、节日提醒与每日一签共用语音通道（音色/语速/音调同「语音」页）；"
                           "报时与节日到点自动播报，抽签与「今日节日」可从托盘/右键菜单手动触发。")));

        // 语音报时
        auto *chimeRow = new QWidget(chimeHost);
        auto *chimeLayout = new QHBoxLayout(chimeRow);
        chimeLayout->setContentsMargins(0, 0, 0, 0);
        m_chimeEnabled = new QCheckBox(QStringLiteral("语音报时"), chimeRow);
        m_chimeEnabled->setChecked(current.chimeEnabled);
        m_chimeSchedule = new QComboBox(chimeRow);
        for (const QString &key : chimeScheduleKeys())
            m_chimeSchedule->addItem(chimeScheduleLabel(key), key);
        const int scheduleIndex = m_chimeSchedule->findData(cleanChimeSchedule(current.chimeSchedule));
        m_chimeSchedule->setCurrentIndex(scheduleIndex >= 0 ? scheduleIndex : 0);
        chimeLayout->addWidget(m_chimeEnabled);
        chimeLayout->addSpacing(12);
        chimeLayout->addWidget(m_chimeSchedule);
        chimeLayout->addStretch(1);
        chimeForm->addRow(QStringLiteral("报时节奏"), chimeRow);

        m_chimeCustomTimes = new QLineEdit(chimeHost);
        m_chimeCustomTimes->setPlaceholderText(QStringLiteral("自定义时间点（HH:MM，逗号分隔，如 09:00,12:30）"));
        m_chimeCustomTimes->setText(current.chimeCustomTimes);
        chimeForm->addRow(QStringLiteral("自定义时间点"), m_chimeCustomTimes);

        auto *chimeFlagsRow = new QWidget(chimeHost);
        auto *chimeFlagsLayout = new QHBoxLayout(chimeFlagsRow);
        chimeFlagsLayout->setContentsMargins(0, 0, 0, 0);
        m_chimeShowBubble = new QCheckBox(QStringLiteral("弹气泡"), chimeFlagsRow);
        m_chimeShowBubble->setChecked(current.chimeShowBubble);
        m_chimeShowQuote = new QCheckBox(QStringLiteral("附台词/歌词"), chimeFlagsRow);
        m_chimeShowQuote->setChecked(current.chimeShowQuote);
        chimeFlagsLayout->addWidget(m_chimeShowBubble);
        chimeFlagsLayout->addWidget(m_chimeShowQuote);
        chimeFlagsLayout->addStretch(1);
        chimeForm->addRow(chimeFlagsRow);

        // 节日提醒
        QWidget *festivalHost = formHost(this);
        auto *festivalForm = new QFormLayout(festivalHost);
        auto *festivalRow = new QWidget(festivalHost);
        auto *festivalLayout = new QHBoxLayout(festivalRow);
        festivalLayout->setContentsMargins(0, 0, 0, 0);
        m_festivalEnabled = new QCheckBox(QStringLiteral("节日提醒"), festivalRow);
        m_festivalEnabled->setChecked(current.festivalReminderEnabled);
        m_festivalSpeak = new QCheckBox(QStringLiteral("语音播报"), festivalRow);
        m_festivalSpeak->setChecked(current.festivalReminderSpeak);
        festivalLayout->addWidget(m_festivalEnabled);
        festivalLayout->addSpacing(12);
        festivalLayout->addWidget(m_festivalSpeak);
        festivalLayout->addStretch(1);
        festivalForm->addRow(festivalRow);

        auto *festivalCatsRow = new QWidget(festivalHost);
        auto *festivalCatsLayout = new QHBoxLayout(festivalCatsRow);
        festivalCatsLayout->setContentsMargins(0, 0, 0, 0);
        m_festivalCn = new QCheckBox(QStringLiteral("中国节日"), festivalCatsRow);
        m_festivalCn->setChecked(current.festivalReminderCn);
        m_festivalSolarTerms = new QCheckBox(QStringLiteral("24 节气"), festivalCatsRow);
        m_festivalSolarTerms->setChecked(current.festivalReminderSolarTerms);
        m_festivalWest = new QCheckBox(QStringLiteral("西方节日"), festivalCatsRow);
        m_festivalWest->setChecked(current.festivalReminderWest);
        m_festivalShowQuote = new QCheckBox(QStringLiteral("附文案"), festivalCatsRow);
        m_festivalShowQuote->setChecked(current.festivalReminderShowQuote);
        festivalCatsLayout->addWidget(m_festivalCn);
        festivalCatsLayout->addWidget(m_festivalSolarTerms);
        festivalCatsLayout->addWidget(m_festivalWest);
        festivalCatsLayout->addWidget(m_festivalShowQuote);
        festivalCatsLayout->addStretch(1);
        festivalForm->addRow(QStringLiteral("提醒范围"), festivalCatsRow);

        auto *festivalModeRow = new QWidget(festivalHost);
        auto *festivalModeLayout = new QHBoxLayout(festivalModeRow);
        festivalModeLayout->setContentsMargins(0, 0, 0, 0);
        m_festivalMode = new QComboBox(festivalModeRow);
        m_festivalMode->addItem(QStringLiteral("按提醒次数"), QStringLiteral("times"));
        m_festivalMode->addItem(QStringLiteral("自定义时间点"), QStringLiteral("custom"));
        m_festivalMode->setCurrentIndex(cleanFestivalMode(current.festivalReminderMode) == QLatin1String("custom") ? 1 : 0);
        m_festivalCount = new QSpinBox(festivalModeRow);
        m_festivalCount->setRange(kFestivalMinCount, kFestivalMaxCount);
        m_festivalCount->setValue(qBound(kFestivalMinCount, current.festivalReminderCount, kFestivalMaxCount));
        m_festivalCount->setSuffix(QStringLiteral(" 次（09:00–21:00 均分）"));
        m_festivalTimes = new QLineEdit(festivalModeRow);
        m_festivalTimes->setPlaceholderText(QStringLiteral("HH:MM，逗号分隔，如 09:00,20:00"));
        m_festivalTimes->setText(current.festivalReminderTimes);
        festivalModeLayout->addWidget(m_festivalMode);
        festivalModeLayout->addSpacing(8);
        festivalModeLayout->addWidget(m_festivalCount);
        festivalModeLayout->addSpacing(8);
        festivalModeLayout->addWidget(m_festivalTimes, 1);
        festivalForm->addRow(QStringLiteral("提醒时间"), festivalModeRow);
        const bool festivalTimesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
        m_festivalCount->setEnabled(current.festivalReminderEnabled && festivalTimesMode);
        m_festivalTimes->setEnabled(current.festivalReminderEnabled && !festivalTimesMode);
        connect(m_festivalMode, &QComboBox::currentIndexChanged, this, [this](int) {
            const bool timesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
            m_festivalCount->setEnabled(m_festivalEnabled->isChecked() && timesMode);
            m_festivalTimes->setEnabled(m_festivalEnabled->isChecked() && !timesMode);
        });
        auto syncFestivalEnabled = [this](bool enabled) {
            const bool timesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
            m_festivalCount->setEnabled(enabled && timesMode);
            m_festivalTimes->setEnabled(enabled && !timesMode);
            m_festivalCn->setEnabled(enabled);
            m_festivalSolarTerms->setEnabled(enabled);
            m_festivalWest->setEnabled(enabled);
            m_festivalShowQuote->setEnabled(enabled);
            m_festivalSpeak->setEnabled(enabled);
        };
        connect(m_festivalEnabled, &QCheckBox::toggled, this, syncFestivalEnabled);
        syncFestivalEnabled(current.festivalReminderEnabled);

        // 每日一签
        QWidget *divinationHost = formHost(this);
        auto *divinationForm = new QFormLayout(divinationHost);
        auto *divinationRow = new QWidget(divinationHost);
        auto *divinationLayout = new QHBoxLayout(divinationRow);
        divinationLayout->setContentsMargins(0, 0, 0, 0);
        m_divinationEnabled = new QCheckBox(QStringLiteral("每日一签"), divinationRow);
        m_divinationEnabled->setChecked(current.divinationEnabled);
        m_divinationHint = new QCheckBox(QStringLiteral("当天没看时点击提示"), divinationRow);
        m_divinationHint->setChecked(current.divinationHint);
        m_divinationSpeak = new QCheckBox(QStringLiteral("抽签时朗读"), divinationRow);
        m_divinationSpeak->setChecked(current.divinationSpeak);
        divinationLayout->addWidget(m_divinationEnabled);
        divinationLayout->addSpacing(12);
        divinationLayout->addWidget(m_divinationHint);
        divinationLayout->addWidget(m_divinationSpeak);
        divinationLayout->addStretch(1);
        divinationForm->addRow(divinationRow);
        connect(m_divinationEnabled, &QCheckBox::toggled, this, [this](bool on) {
            m_divinationHint->setEnabled(on);
            m_divinationSpeak->setEnabled(on);
        });
        m_divinationHint->setEnabled(current.divinationEnabled);
        m_divinationSpeak->setEnabled(current.divinationEnabled);

        m_pages->addWidget(makePage(
            QStringLiteral("主动播报"),
            {makeCard(QStringLiteral("语音报时"), chimeHost),
             makeCard(QStringLiteral("节日提醒"), festivalHost),
             makeCard(QStringLiteral("每日一签"), divinationHost)}));
    }

    // ---- 侧栏切换分页 + 底部按钮 ----
    connect(m_sidebar, &QListWidget::currentRowChanged, m_pages,
            &QStackedWidget::setCurrentIndex);
    m_sidebar->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    if (QPushButton *okButton = buttons->button(QDialogButtonBox::Ok))
        okButton->setText(QStringLiteral("保存"));
    if (QPushButton *cancelButton = buttons->button(QDialogButtonBox::Cancel))
        cancelButton->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

void SettingsDialog::collectCharacters(const QString &assetsDir, const QString &currentId) {
    // 内置素材库在前（同 id 内置优先）；用户导入的角色包根在后（M4-T10-7）。
    QStringList roots;
    if (!assetsDir.isEmpty())
        roots.append(QDir(assetsDir).filePath(QStringLiteral("characters")));
    if (!m_userDataDir.isEmpty())
        roots.append(QDir(m_userDataDir).filePath(QStringLiteral("characters")));
    QSet<QString> seen;
    for (const QString &rootPath : roots) {
        const QDir charsDir(rootPath);
        const QFileInfoList dirs =
            charsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &dirInfo : dirs) {
            const QString id = dirInfo.fileName();
            if (seen.contains(id))
                continue;
            seen.insert(id);
            QString display = id;
            QFile manifest(
                QDir(dirInfo.absoluteFilePath()).filePath(QStringLiteral("videos/manifest.json")));
            if (manifest.open(QIODevice::ReadOnly)) {
                const QJsonDocument doc = QJsonDocument::fromJson(manifest.readAll());
                if (doc.isObject()) {
                    const QString name = doc.object().value(QStringLiteral("name")).toString().trimmed();
                    if (!name.isEmpty())
                        display = name;
                }
            }
            const bool imported = rootPath == roots.last() && roots.size() > 1;
            m_character->addItem(QStringLiteral("%1（%2）%3")
                                     .arg(display, id,
                                          imported ? QStringLiteral("[导入]") : QString()),
                                 id);
        }
    }
    const QString canonical = CharacterLibrary::canonicalId(currentId);
    int index = m_character->findData(canonical);
    if (index < 0) {
        m_character->addItem(canonical, canonical);
        index = m_character->count() - 1;
    }
    m_character->setCurrentIndex(index);
}

void SettingsDialog::accept() {
    const double minInterval = m_selfTalkMin->value();
    const double maxInterval = m_selfTalkMax->value();
    if (minInterval > maxInterval) {
        QMessageBox::warning(this, QStringLiteral("鲸鱼娘 · 设置"),
                             QStringLiteral("自动自言自语的最小间隔不能大于最大间隔。"));
        m_selfTalkMin->setFocus();
        return;
    }

    Config out = m_base;
    out.autoUpdateEnabled = m_autoUpdate->isChecked();
    out.character = m_character->currentData().toString();
    out.clickSoundEnabled = m_clickSoundEnabled->isChecked();
    out.clickSoundVolume = m_clickSoundVolume->value();
    out.clickShowSelfTalk = m_clickShowSelfTalk->isChecked();
    out.selfTalkEnabled = m_selfTalkEnabled->isChecked();
    out.selfTalkMinInterval = minInterval;
    out.selfTalkMaxInterval = maxInterval;
    out.selfTalkDurationSeconds = m_selfTalkDuration->value();

    QStringList texts;
    const QStringList lines = m_selfTalkTexts->toPlainText().split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.size() > 120)
            line = line.left(120);
        if (!texts.contains(line))
            texts.append(line);
    }
    if (texts.isEmpty())
        texts = Config::defaultSelfTalkTexts();  // 留空回退默认台词（与旧版口径一致）
    out.selfTalkTexts = texts;
    out.dragPhysics = m_dragPhysics->isChecked();
    out.throwStrength = m_throwStrength->currentData().toString();
    out.noMove = m_noMove->isChecked();
    out.dshEnabled = m_dshEnabled->isChecked();
    out.dshBaseUrl = dsh::normalizeBaseUrl(m_dshBaseUrl->text());
    out.dshToken = m_dshToken->text().trimmed();
    out.dshEntry = dsh::normalizeEntry(m_dshEntry->text());
    out.fileInterpretEnabled = m_fileInterpret->isChecked();
    out.chatReplyVoiceEnabled = m_replyRead->isChecked();
    out.chatReplyVoiceVolume = m_voiceVolume->value();
    out.edgeTtsVoice = EdgeTts::normalizeVoice(m_edgeVoice->currentData().toString());
    out.edgeTtsRate = m_edgeRate->value();
    out.edgeTtsPitch = m_edgePitch->value();
    out.hotkeyLookScreen = hotkey::normalize(m_hotkeyLookScreen->text());
    out.hotkeyScreenCapture = hotkey::normalize(m_hotkeyScreenCapture->text());
    out.hotkeyVoiceRecord = hotkey::normalize(m_hotkeyVoiceRecord->text());
    out.hotkeyVoiceSend = hotkey::normalize(m_hotkeyVoiceSend->text());
    out.hotkeyVoiceCapture = hotkey::normalize(m_hotkeyVoiceCapture->text());
    out.chimeEnabled = m_chimeEnabled->isChecked();
    out.chimeSchedule = cleanChimeSchedule(m_chimeSchedule->currentData().toString());
    out.chimeCustomTimes = m_chimeCustomTimes->text().trimmed();
    out.chimeShowBubble = m_chimeShowBubble->isChecked();
    out.chimeShowQuote = m_chimeShowQuote->isChecked();
    out.festivalReminderEnabled = m_festivalEnabled->isChecked();
    out.festivalReminderCn = m_festivalCn->isChecked();
    out.festivalReminderSolarTerms = m_festivalSolarTerms->isChecked();
    out.festivalReminderWest = m_festivalWest->isChecked();
    out.festivalReminderMode = cleanFestivalMode(m_festivalMode->currentData().toString());
    out.festivalReminderCount = m_festivalCount->value();
    out.festivalReminderTimes = m_festivalTimes->text().trimmed();
    out.festivalReminderShowQuote = m_festivalShowQuote->isChecked();
    out.festivalReminderSpeak = m_festivalSpeak->isChecked();
    out.divinationEnabled = m_divinationEnabled->isChecked();
    out.divinationHint = m_divinationHint->isChecked();
    out.divinationSpeak = m_divinationSpeak->isChecked();

    // 开机自启（M4-T10-1）：即时写系统（注册表），不走 Config。失败显式提示。
    const bool wantAutostart = m_autostart->isChecked();
    if (wantAutostart != AutoStart::isEnabled()) {
        const bool ok = wantAutostart ? AutoStart::enable() : AutoStart::disable();
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("鲸鱼娘 · 设置"),
                                 QStringLiteral("开机自启设置未生效（可能被安全软件或组策略拦截），"
                                                "请检查权限后重试。"));
            m_autostart->setChecked(AutoStart::isEnabled());
            return;
        }
    }

    emit settingsApplied(out);
    QDialog::accept();
}

}  // namespace pet
