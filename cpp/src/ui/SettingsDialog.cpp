#include "ui/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <functional>

#include "core/CharacterLibrary.h"
#include "core/DshProtocol.h"
#include "core/EdgeTts.h"
#include "core/HotkeySpec.h"
#include "core/Physics.h"

namespace pet {

namespace {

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

}  // namespace

SettingsDialog::SettingsDialog(const QString &assetsDir, const Config &current,
                               QWidget *parent)
    : QDialog(parent), m_base(current) {
    setWindowTitle(QStringLiteral("鲸鱼娘 · 设置"));
    setMinimumWidth(480);

    auto *root = new QVBoxLayout(this);

    // ---- 角色 ----
    auto *characterBox = new QGroupBox(QStringLiteral("角色"), this);
    auto *characterForm = new QFormLayout(characterBox);
    m_character = new QComboBox(characterBox);
    collectCharacters(assetsDir, current.character);
    characterForm->addRow(QStringLiteral("角色"), m_character);
    root->addWidget(characterBox);

    // ---- 点击与音效 ----
    auto *clickBox = new QGroupBox(QStringLiteral("点击与音效"), this);
    auto *clickForm = new QFormLayout(clickBox);
    auto *soundRow = new QWidget(clickBox);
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

    m_clickShowSelfTalk = new QCheckBox(QStringLiteral("点击回应时弹一句自言自语"), clickBox);
    m_clickShowSelfTalk->setChecked(current.clickShowSelfTalk);
    clickForm->addRow(m_clickShowSelfTalk);
    root->addWidget(clickBox);

    // ---- 自动自言自语 ----
    auto *talkBox = new QGroupBox(QStringLiteral("自动自言自语"), this);
    auto *talkForm = new QFormLayout(talkBox);
    m_selfTalkEnabled = new QCheckBox(QStringLiteral("启用自动自言自语"), talkBox);
    m_selfTalkEnabled->setChecked(current.selfTalkEnabled);
    talkForm->addRow(m_selfTalkEnabled);

    auto *intervalRow = new QWidget(talkBox);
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

    m_selfTalkDuration = new QDoubleSpinBox(talkBox);
    m_selfTalkDuration->setRange(1.0, 300.0);
    m_selfTalkDuration->setDecimals(1);
    m_selfTalkDuration->setSingleStep(0.5);
    m_selfTalkDuration->setSuffix(QStringLiteral(" 秒"));
    m_selfTalkDuration->setValue(qBound(1.0, current.selfTalkDurationSeconds, 300.0));
    talkForm->addRow(QStringLiteral("气泡停留"), m_selfTalkDuration);

    m_selfTalkTexts = new QPlainTextEdit(talkBox);
    m_selfTalkTexts->setPlaceholderText(
        QStringLiteral("每行一句台词（留空使用默认五句，单句最长 120 字）"));
    m_selfTalkTexts->setPlainText(current.selfTalkTexts.join(QLatin1Char('\n')));
    m_selfTalkTexts->setMinimumHeight(96);
    talkForm->addRow(QStringLiteral("台词"), m_selfTalkTexts);
    root->addWidget(talkBox);

    // ---- 行为 ----
    auto *behaviorBox = new QGroupBox(QStringLiteral("行为"), this);
    auto *behaviorForm = new QFormLayout(behaviorBox);
    m_dragPhysics = new QCheckBox(QStringLiteral("拖拽物理（弹簧跟随鼠标，松手按速度甩出）"),
                                  behaviorBox);
    m_dragPhysics->setChecked(current.dragPhysics);
    behaviorForm->addRow(m_dragPhysics);

    m_throwStrength = new QComboBox(behaviorBox);
    m_throwStrength->addItem(QStringLiteral("轻"), QStringLiteral("gentle"));
    m_throwStrength->addItem(QStringLiteral("标准"), QStringLiteral("standard"));
    m_throwStrength->addItem(QStringLiteral("强"), QStringLiteral("strong"));
    m_throwStrength->addItem(QStringLiteral("疯狂"), QStringLiteral("crazy"));
    const int strengthIndex =
        m_throwStrength->findData(physics::normalizeThrowStrength(current.throwStrength));
    m_throwStrength->setCurrentIndex(strengthIndex >= 0 ? strengthIndex : 1);
    behaviorForm->addRow(QStringLiteral("甩出力度"), m_throwStrength);
    connect(m_dragPhysics, &QCheckBox::toggled, m_throwStrength, &QWidget::setEnabled);
    m_throwStrength->setEnabled(current.dragPhysics);

    m_noMove = new QCheckBox(QStringLiteral("禁止自动走动（转向与随机动作仍会播放）"),
                             behaviorBox);
    m_noMove->setChecked(current.noMove);
    behaviorForm->addRow(m_noMove);
    root->addWidget(behaviorBox);

    // ---- DSH 连接（M2b）----
    auto *dshBox = new QGroupBox(QStringLiteral("DSH 连接（对话 / AI 能力）"), this);
    auto *dshForm = new QFormLayout(dshBox);
    auto *dshHint = new QLabel(
        QStringLiteral("所有 AI 能力由 DSH 提供（无本地模型回退）；未启用时对话等入口会显式提示未连接。"),
        dshBox);
    dshHint->setWordWrap(true);
    dshHint->setStyleSheet(QStringLiteral("color: #6e7781;"));
    dshForm->addRow(dshHint);

    m_dshEnabled = new QCheckBox(QStringLiteral("启用 DSH 原生后端"), dshBox);
    m_dshEnabled->setChecked(current.dshEnabled);
    dshForm->addRow(m_dshEnabled);

    m_dshBaseUrl = new QLineEdit(dshBox);
    m_dshBaseUrl->setPlaceholderText(QStringLiteral("http://127.0.0.1:3001"));
    m_dshBaseUrl->setText(current.dshBaseUrl);
    dshForm->addRow(QStringLiteral("DSH 地址"), m_dshBaseUrl);

    m_dshToken = new QLineEdit(dshBox);
    m_dshToken->setEchoMode(QLineEdit::Password);
    m_dshToken->setPlaceholderText(QStringLiteral("连接口令（可留空）"));
    m_dshToken->setText(current.dshToken);
    dshForm->addRow(QStringLiteral("口令"), m_dshToken);

    m_dshEntry = new QLineEdit(dshBox);
    m_dshEntry->setPlaceholderText(QStringLiteral("pet-ai"));
    m_dshEntry->setText(current.dshEntry);
    dshForm->addRow(QStringLiteral("对话入口"), m_dshEntry);

    m_fileInterpret = new QCheckBox(QStringLiteral("拖入文本文件时自动解读（pet-files 入口）"), dshBox);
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
    root->addWidget(dshBox);

    // ---- 语音（M3a）----
    auto *voiceBox = new QGroupBox(QStringLiteral("语音（TTS）"), this);
    auto *voiceForm = new QFormLayout(voiceBox);
    auto *voiceHint = new QLabel(
        QStringLiteral("朗读优先走 DSH 插件语音合成（供应商 / 音色在 DSH 设置里配）；"
                       "DSH 未启用或合成失败时自动改用本地 edge 语音兜底（免 Key，需联网）；"
                       "语音期间点击音效自动压低。"),
        voiceBox);
    voiceHint->setWordWrap(true);
    voiceHint->setStyleSheet(QStringLiteral("color: #6e7781;"));
    voiceForm->addRow(voiceHint);
    auto *voiceRow = new QWidget(voiceBox);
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
    voiceForm->addRow(voiceRow);

    m_edgeVoice = new QComboBox(voiceBox);
    for (const auto &option : EdgeTts::voiceOptions())
        m_edgeVoice->addItem(option.second, option.first);
    const QString edgeVoice = EdgeTts::normalizeVoice(current.edgeTtsVoice);
    int edgeVoiceIndex = m_edgeVoice->findData(edgeVoice);
    if (edgeVoiceIndex < 0) {
        m_edgeVoice->addItem(edgeVoice, edgeVoice);
        edgeVoiceIndex = m_edgeVoice->count() - 1;
    }
    m_edgeVoice->setCurrentIndex(edgeVoiceIndex);
    voiceForm->addRow(QStringLiteral("本地兜底音色"), m_edgeVoice);
    auto *edgeParamsRow = new QWidget(voiceBox);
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
    voiceForm->addRow(QStringLiteral("兜底语速 / 音调"), edgeParamsRow);
    root->addWidget(voiceBox);

    // ---- 全局快捷键（M3b）----
    auto *hotkeyBox = new QGroupBox(QStringLiteral("全局快捷键"), this);
    auto *hotkeyForm = new QFormLayout(hotkeyBox);
    auto *hotkeyHint = new QLabel(
        QStringLiteral("留空 = 不绑定；需至少一个修饰键（Ctrl/Alt/Shift/Win），F1–F24 可单键。"
                       "Raw Input 主通道（管理员权限全屏游戏也生效），不可用时自动回退旧通道。"),
        hotkeyBox);
    hotkeyHint->setWordWrap(true);
    hotkeyHint->setStyleSheet(QStringLiteral("color: #6e7781;"));
    hotkeyForm->addRow(hotkeyHint);
    auto addHotkeyRow = [&](const QString &action, const QString &initial) -> QLineEdit * {
        auto *row = new QWidget(hotkeyBox);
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
    root->addWidget(hotkeyBox);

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
    const QDir charsDir(QDir(assetsDir).filePath(QStringLiteral("characters")));
    const QFileInfoList dirs =
        charsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &dirInfo : dirs) {
        const QString id = dirInfo.fileName();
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
        m_character->addItem(QStringLiteral("%1（%2）").arg(display, id), id);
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

    emit settingsApplied(out);
    QDialog::accept();
}

}  // namespace pet
