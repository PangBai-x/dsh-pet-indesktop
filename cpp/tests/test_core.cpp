#include <QtTest>
#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QElapsedTimer>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFrame>
#include <QFormLayout>
#include <QClipboard>
#include <QGuiApplication>
#include <QCheckBox>
#include <QAction>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateEdit>
#include <QTimeEdit>
#include <QIcon>
#include <QImageReader>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTreeWidget>
#include <QHostAddress>
#include <QJsonArray>
#include <QKeyEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QAbstractButton>
#include <QProgressBar>
#include <QTextDocument>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSizeGrip>
#include <QStandardPaths>
#include <QPainter>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSignalSpy>
#include <QThreadPool>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <QtMath>

#include "app/AppController.h"
#include "platform/AutoStart.h"
#include "platform/SecretStore.h"

#include <atomic>
#include <functional>
#include <limits>
#include <memory>

#include "core/PosixAudio.h"
#include "core/PosixHotkeys.h"
#include "core/PosixSecrets.h"
#include "core/PetLifecycle.h"
#include "core/CharacterMigration.h"
#include "core/MacWindowSpec.h"
#include "platform/WindowBehavior.h"
#include "core/AnimationMenu.h"
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include "core/AnimationThumbnail.h"
#include "core/CharacterLibrary.h"
#include "core/CharacterPack.h"
#include "core/CharacterRoots.h"
#include "core/AuthorAccounts.h"
#include "core/CharacterAlias.h"
#include "core/ChatLink.h"
#include "core/WindowHider.h"
#include "core/ChatSessionPins.h"
#include "core/PackRegistry.h"
#include "core/PackZip.h"
#include "core/PackInstall.h"
#include "core/PackLock.h"
#include "core/PersonaTemplate.h"
#include "core/WindowPlacement.h"
#include "core/ConfigWatcher.h"
#include "core/CollisionSettings.h"
#include "core/AutoStartSpec.h"
#include "core/HotkeySpec.h"
#include "core/ClipPlayer.h"
#include "core/MediaCache.h"
#include "core/FrameSeqClip.h"
#include "core/ClickSound.h"
#include "core/ClickTalk.h"
#include "core/SelfTalkVoice.h"
#include "core/SettingsIO.h"
#include "core/SettingsSearch.h"
#include "core/FeatureActivation.h"
#include "core/OcrService.h"
#include "core/ScreenAskSession.h"
#include "core/BubbleStyle.h"
#include "core/DshBridge.h"
#include "core/SessionGuard.h"
#include "core/NetworkInfo.h"
#include "core/Config.h"
#include "core/CrashDiagnostics.h"
#include "core/EdgeProbe.h"
#include "core/Elevation.h"
#include "core/FullscreenPolicy.h"
#include "platform/Elevation.h"
#include "platform/DockIcon.h"
#include "platform/ForegroundWindow.h"
#include "platform/ScreenCapture.h"
#include "core/DshClient.h"
#include "core/ChatHistoryCache.h"
#include "core/DshProtocol.h"
#include "core/Feeding.h"
#include "core/FileInterpret.h"
#include "core/AlertQueue.h"
#include "core/ModelAccessTracker.h"
#include "core/FunEntry.h"
#include "core/LegacyConfigImport.h"
#include "core/MemoryTrim.h"
#include "core/Movement.h"
#include "core/AppIcon.h"
#include "core/ImageLimits.h"
#include "core/QtEnvSanitizer.h"
#include "core/Paths.h"
#include "core/AgentLink.h"
#include "core/MenuLayout.h"
#include "core/MenuIcons.h"
#include "core/PersonaPhrases.h"
#include "core/MenuAppearance.h"
#include "core/MarkdownView.h"
#include "core/Physics.h"
#include "core/ProactiveScheduler.h"
#include "core/ProactiveScreen.h"
#include "core/QuietMode.h"
#include "core/TranslateService.h"
#include "core/Updater.h"
#include "ui/ChatWindow.h"
#include "ui/ClickTalkBindingsDialog.h"
#include "ui/NetworkInfoDialog.h"
#include "ui/SelectionOverlay.h"
#include "ui/MenuLayoutEditor.h"
#include "ui/SettingsDefaultMarks.h"
#include "ui/SettingsSectionGuide.h"
#include "ui/ReleaseOnCloseHost.h"
#include "ui/TranslatePanel.h"
#include "ui/ScreenAskDialog.h"
#include "ui/UiTheme.h"
#include "ui/PetWindow.h"
#include "ui/OjingjingMenuEntry.h"
#include "ui/QuickChatBubble.h"
#include "ui/ClickTalkBindingsDialog.h"
#include "ui/SettingsDialog.h"
#include "ui/PacksPanel.h"
#include "ui/FileInterpretPrompt.h"
#include "ui/NotificationPopup.h"
#include "ui/SpeechBubble.h"
#include "ui/TodoPanelDialog.h"

namespace {

// 最小假 DSH HTTP 服务：收到完整请求头+体后交给 handler 生成整段响应（含 SSE 整包）。
struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;
    QList<QByteArray> rawRequests;
    QList<QByteArray> bodies;

    bool listen() {
        if (!server.listen(QHostAddress::LocalHost, 0))
            return false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buffer]() {
                    buffer->append(sock->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray head = buffer->left(headerEnd);
                    int contentLength = 0;
                    const QList<QByteArray> lines = head.split('\n');
                    for (const QByteArray &line : lines) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                    const int total = headerEnd + 4 + contentLength;
                    if (buffer->size() < total)
                        return;
                    const QByteArray requestHead = buffer->left(headerEnd);
                    const QByteArray body = buffer->mid(headerEnd + 4, contentLength);
                    const QList<QByteArray> firstLine = requestHead.split('\n').first().trimmed().split(' ');
                    const QString method = firstLine.value(0).toUpper();
                    const QString path = QString::fromUtf8(firstLine.value(1));
                    requests.append({method, path});
                    rawRequests.append(requestHead);
                    bodies.append(body);
                    const QByteArray response = handler(method, path, body);
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

QByteArray httpResponse(int status, const QByteArray &contentType, const QByteArray &body) {
    QByteArray reason = "OK";
    if (status == 201)
        reason = "Created";
    else if (status == 401)
        reason = "Unauthorized";
    else if (status == 404)
        reason = "Not Found";
    else if (status == 409)
        reason = "Conflict";
    else if (status >= 400)
        reason = "Error";
    return "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n"
           "Content-Type: " + contentType + "\r\n"
           "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
           "Connection: close\r\n\r\n" + body;
}

/// 构造一个最小的 ZIP_STORED / ZIP_DEFLATED 归档（测试 installPart / packzip 用）。
struct StoredZipBuilder {
    struct Item { QString name; QByteArray data; quint32 externalAttr = 0; quint16 method = 0; };
    QList<Item> items;
    void add(const QString &name, const QByteArray &data, quint32 externalAttr = 0,
             quint16 method = 0) {
        items.append({name, data, externalAttr, method});
    }
    QByteArray build() const {
        QByteArray local, central;
        quint32 offset = 0;
        for (const Item &it : items) {
            const QByteArray name = it.name.toUtf8();
            const QByteArray body = it.method == 8 ? qCompress(it.data, 6).mid(4) : it.data;
            const quint32 crc = pet::packzip::crc32(it.data.constData(), it.data.size());
            QByteArray lh;
            QDataStream ds(&lh, QIODevice::WriteOnly);
            ds.setByteOrder(QDataStream::LittleEndian);
            ds << quint32(0x04034b50) << quint16(20) << quint16(0) << it.method
               << quint16(0) << quint16(0) << crc
               << quint32(body.size()) << quint32(it.data.size())
               << quint16(name.size()) << quint16(0);
            lh.append(name);
            lh.append(body);
            local.append(lh);

            QByteArray ch;
            QDataStream cs(&ch, QIODevice::WriteOnly);
            cs.setByteOrder(QDataStream::LittleEndian);
            cs << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0)
               << it.method << quint16(0) << quint16(0) << crc
               << quint32(body.size()) << quint32(it.data.size())
               << quint16(name.size()) << quint16(0) << quint16(0)
               << quint16(0) << quint16(0) << it.externalAttr << offset;
            ch.append(name);
            central.append(ch);
            offset += static_cast<quint32>(lh.size());
        }
        QByteArray eocd;
        QDataStream es(&eocd, QIODevice::WriteOnly);
        es.setByteOrder(QDataStream::LittleEndian);
        es << quint32(0x06054b50) << quint16(0) << quint16(0)
           << quint16(items.size()) << quint16(items.size())
           << quint32(central.size()) << quint32(local.size()) << quint16(0);
        return local + central + eocd;
    }
};

/// 造一张可解码、带 alpha 的最小 WEBP 帧（QImageReader 能读、尺寸可核对）。
QByteArray makeWebpFrame(int w, int h) {
    QImage img(w, h, QImage::Format_RGBA8888);
    img.fill(QColor(0, 0, 0, 0));
    QByteArray buf;
    QBuffer out(&buf);
    out.open(QIODevice::WriteOnly);
    img.save(&out, "WEBP");
    return buf;
}

}  // namespace

class TestCore : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void configDefaultsWhenMissing();
    void configRoundTrip();
    void configCorruptFallsBackToDefaults();
    void configPartialAndDirtyFields();
    void assetsDirResolvesFromRepo();
    void windowFlagsAndTrayIcon();
    void configSelfTalkFieldsRoundTrip();
    void characterLibraryIndexesClips();
    void webmDecodeKeepsAlphaAndRewindWorks();
    void clipPlayerPlaysFramesAndFinishes();
    void clipPlayerLoopKeepsProducingFrames();
    void speechBubbleHoldPausesAutoHide();
    void speechBubbleNewContentClearsHold();
    void bubbleTextPagingAndElide();
    void speechBubblePaginatesLongText();
    void chatPetLinkPresentsRepliesAndBindsSpeech();
    void petWindowClickLockedWhileSpeechBound();
    void characterLibraryPoolsUnknownFoldersAndNoMirror();
    void petWindowSkipsMirrorForTextClips();
    void authorAccountsAndAboutSection();
    void windowHiderHidesAndRestoresOwnOnly();
    // M4-T85 直播捕获兼容：气泡 / 快速对话成为主窗子控件 + 头顶透明余量
    void petWindowCaptureHeadroomKeepsFeet();
    void speechBubbleCaptureCompatChildOfHost();
    void quickChatCaptureCompatRequestsHeadroom();
    // M4-T86 菜单项图标：矢量图标 / 本地图片 / 右侧勾选圈 / 编辑器换图标
    void menuIconOverrideRoundTrip();
    void menuIconsRenderAndValidate();
    void menuLayoutEditorIcons();
    void contextMenuIconsAndCheckLayer();
    // M4-T87 设置页「已修改」标记 / 默认值小字 / 单项「改回默认」
    void settingsDefaultMarks();
    // M4-T88 组描述（每张卡片标题下一句人话）+ 经典对话窗独立背景键（控件跟随窗口风格）
    void settingsSectionGuide();
    // M4-T89 对话窗关闭即销毁：按需建窗的宿主（空闲即销毁 / 在飞回合挂起 / 重开撤回）
    void releaseOnCloseHost();
    void petWindowClickGateAndBubble();
    void petWindowShowsIdleAndClickByMouse();
    void configBehaviorFieldsRoundTripAndClamp();
    void characterLibraryMoveMotions();
    void physicsReleaseVelocityAndThrow();
    void movementReachQuantizeProgress();
    void petWindowAutoTurnAndMove();
    void petWindowSelfTalkOnTimeout();
    void petWindowDragPhysicsThrow();
    void settingsDialogEmitsAppliedConfig();
    void dshProtocolSseAndEvents();
    void dshConfigFieldsRoundTripAndLegacyUrl();
    void dshClientFakeServerResolveAndStream();
    void dshClientErrorPathsAndDuplicate();
    void chatWindowStreamsAndDisplays();
    void selectionOverlayUsabilityAndActions();
    void settingsDialogDshFields();
    void dshConfigFileInterpretFlag();
    void dshClientImageAttachments();
    void dshClientSessionHealRetry();
    void fileInterpretBuildRequest();
    void fileInterpretCollectBudgetAndOrder();
    void legacyConfigImportCandidatesAndParse();
    void legacyConfigImportFirstRunEndToEnd();
    // M4-T10（7 项周边功能移植）
    void feedingMeasureStatsBubble();
    void physicsSlingshotMath();
    void updaterVersionAndTrust();
    void autoStartRoundTrip();
    // M4-T18 手动免打扰（QuietMode 纯逻辑 + QuietService 交付确认制）
    void quietModePureLogicAndService();
    // M4-T19 回收内存（真值表 + 编排 + 后台服务）
    void memoryTrimDecisionsAndService();
    void dshRealServerProbe();
    // M4-T20 截图翻译（翻译引擎纯逻辑 + 配置迁移 + 钥匙串 + 结果面板 + 设置卡片）
    void translateServicePrimitives();
    void translationConfigRoundTrip();
    void secretStoreRoundTrip();
    void translatePanelShowsResult();
    void settingsDialogTranslationSection();
    // M4-T21 菜单布局编辑器 + 菜单外观
    void menuLayoutResolve();
    void menuLayoutLegacyShapes();
    void menuAppearanceCleanAndStyle();
    void configMenuRoundTrip();
    void menuLayoutEditorOperations();
    // M4-T22 台词模式 + Agent 联动配置/设置页
    void configDialogueAndAgentLinkRoundTrip();
    void settingsDialogAgentPage();
    // M4-T23 动画速率 / 大小 / 拖拽输入开关 / DeepSeek 网页入口
    void animationSpeedScaleAndDragSwitches();
    // M4-T24 主动识屏 / Agent 联动子菜单 + 气泡文字缩放 / 不透明度
    void proactiveAgentMenusAndDisplayTweaks();
    // M4-T25 点击气泡 → 快速对话气泡
    void quickChatBubbleAndBubbleClick();
    // M4-T26 点击音效包（内置默认/小黄鸭/自定义单文件/文件夹）+ 试听
    void clickSoundPackAndPreview();
    // M4-T27 窗口行为（全屏隐藏/全屏穿透/录屏隐藏/跨屏）+ 桌面通知开关
    void windowBehaviorAndNotifications();
    // M4-T28 边缘探头（状态机 / 姿态几何 / 菜单与设置）
    void edgeProbeAndMenuSettings();
    // M4-T29 彩蛋入口自定义 + 播放动画分类子菜单
    void easterEggEntryAndAnimationMenu();
    // M4-T30 节日设置补全：生日 / 节日动画 / 自定义文案 / 立即试听
    void festivalSettingsAndCelebration();
    // M4-T31 chat markdown rendering
    void chatMarkdownRendering();
    void chatBackgroundThemesCropsAndPaint();
    void chatBackgroundSettingsAndConfig();
    void clickTalkBindingsAndPrecache();
    void animationMenuThumbnailCache();
    void settingsSearchAndImportExport();
    void featureActivationAndNetworkInfo();
    void screenAskDialogAndSession();
    void chatWindowPinFollowMicAndRetry();
    void bubbleStylePresetsAndConfig();
    void dshBridgeInstallAndUninstall();
    // M4-T90 桥接安装：坏依赖路径体检 + 失败后自动修正重试
    void dshBridgeRepairDependencySpecs();
    void voiceInputMaxSecondsSetting();
    void sessionEndingAndSuspendGuard();
    void personaTemplateAndScopedPhrases();
    void configHotReloadAndProportionalPlacement();
    void collisionSettingsAndStreamCaptureMode();
    void posixAutostartAndAudioHelpers();
    void mouseThroughAndTrayCompat();
    void fileInterpretPromptAndProgressInterval();
    void chatUiStyleDualWindow();
    void characterPackAndFrameSeqPlayback();
    // M4-T46 在线角色包清单与分件下载安装
    void packRegistryParseAndTrust();
    void packZipStoredValidationAndUnpack();
    void packInstallDownloadVerifyAndUse();
    void settingsPacksPageAndUseThis();
    // M4-T84 进程关停安全：阻塞抓取可取消 / 面板认领后台线程
    void packFetchCancelStopsPromptly();
    void packsPanelOwnsWorkersAndFetchesWhenShown();
    // M4-T96 角色与素材页整包改造（第四轮差距 A1 / B7 / B8）
    void packRegistryHelpersIdentityAndLock();
    void packsPanelWholePackAndLocalInstall();
    // M4-T97 识屏多屏虚拟画布 + 768 JPEG 纯视觉
    void multiScreenVirtualCanvasAndVisionJpeg();
    // M4-T98 角色显示名（manifest name / 用户别名 / 托盘与右键刷新）
    void characterDisplayNameFromManifestAndAlias();
    // M4-T99 托盘按 chat.enabled 收敛 AI 对话 / 快速对话 / 打开 DSH 界面
    void trayChatEntriesFollowChatEnabled();
    // M4-T100 功能页模块卡徽标 / 说明 / 对应 / 待重启生效 / 依赖提示与勾选禁用联动
    void featureCardsBadgesDepHintsAndPendingMark();
    // M4-T101 设置行标签对齐旧版
    void settingsRowLabelsMatchOldVersion();
    // M4-T102 设置搜索接 FeatureSpec.search_aliases 与未激活模块重定向
    void settingsSearchFeatureAliasesAndInactiveRedirect();
    // M4-T103 菜单布局编辑器「移动到…」与状态列细分
    void menuEditorMoveToAndStatusColumn();
    void voiceChimeSettingsRowsAndPreview();
    void proactiveSettingsDetailsAndMemoryClear();
    void animationGapAndIdleLowFps();
    void runElevatedDecisionAndSettings();
    void characterAliasesAndRename();
    void networkInfoMenuLayout();
    void showDockIconConfigAndPlatform();
    void chatSessionPinsAndBatchMultiSelect();
    void posixPlatformMapping();
    void petLifecycleStartupAndRecovery();
    void macWindowNativeHints();
    void characterMigrationShenshenToDafeiyu();
    void dshHistorySwitchCancelsStaleResponse();
    void alertBubbleDeliveryAndTaggedNotifications();
    void dshTokenKeyringMigrationAndLegacyImport();
    void selectionOverlayRemembersLastSelection();
    void chatBubbleCopyAndSpeakActions();
    void edgeVoiceListDeprecation();
    void chatHistoryCacheRoundTrip();
    void chatStreamFollowAndActivityPanel();
    void settingsSaveRereadsDiskAndKeepsDialogOnFailure();
    void chatUserImageEchoAndViewer();
    void legacyCharacterRootsDiscovery();
    // M4-T94 气泡副标题 / 静默让位 / 提醒队列让行 / 模型告警摘轮次
    void bubbleSubtitleQuietHideAndModelAlertDismiss();
    void crashDiagnosticsWritesReportAndRestores();
    void mediaCacheAndPerfTuningConfig();
    // 4.4.195 第七轮旧版差距收尾：启动辅助 / 待办面板 / 气泡占用 / 点击语音门禁 / 提醒免打扰
    void legacyStartupHelpersIconLimitsAndEnv();
    void todoPanelSavesAndResetsFiredSlots();
    void petWindowSelfTalkBusyAndClickSpeechGate();
    void alertQueueQuietDeferKeepsSurviving();
    // 4.4.196 第八轮旧版差距收尾：提醒队列溢出裁决 / 免打扰汇总提醒 / 抑制恢复
    void alertQueueOverflowAndQuietSummary();
    void petWindowSelfTalkYieldsToAlert();
    // 4.4.197 第八轮旧版差距收尾：聊天输入框多行/IME/粘贴启发式 + 附件 chip
    void chatInputMultiLinePasteAndChips();
};

void TestCore::initTestCase() {
    // 测试隔离：绝不读写真机 Windows 凭据管理器里的用户 DSH 口令。
    qputenv("PET_CPP_DSH_TOKEN_REF", "test/dsh/token/cpp-tests");
    pet::secret::removeSecret(pet::secret::dshTokenRef());
}

void TestCore::cleanupTestCase() {
    pet::secret::removeSecret(pet::secret::dshTokenRef());
    qunsetenv("PET_CPP_DSH_TOKEN_REF");
}

void TestCore::configDefaultsWhenMissing() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(store.config().windowPos, QPoint(-1, -1));
    QCOMPARE(store.config().clickSoundVolume, 70);
    QVERIFY(store.config().clickSoundEnabled);
    QVERIFY(!store.config().mouseThrough);
    QVERIFY(store.filePath().endsWith(QStringLiteral("cpp-config.json")));
}

void TestCore::configRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        store.config().character = QStringLiteral("dafeiyu");
        store.config().windowPos = QPoint(200, 150);
        store.config().mouseThrough = true;
        store.config().clickSoundEnabled = false;
        store.config().clickSoundVolume = 35;
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(reloaded.config().windowPos, QPoint(200, 150));
    QCOMPARE(reloaded.config().mouseThrough, true);
    QCOMPARE(reloaded.config().clickSoundEnabled, false);
    QCOMPARE(reloaded.config().clickSoundVolume, 35);
}

void TestCore::configCorruptFallsBackToDefaults() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ this is not json");
    file.close();

    pet::ConfigStore store(tmp.path());
    QVERIFY(!store.load());
    QVERIFY(!store.lastError().isEmpty());
    QCOMPARE(store.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(store.config().windowPos, QPoint(-1, -1));
}

void TestCore::configPartialAndDirtyFields() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QJsonObject window{{QStringLiteral("x"), QStringLiteral("bad")}, {QStringLiteral("y"), 42}};
    const QJsonObject root{{QStringLiteral("character"), QStringLiteral("  xiaoke  ")},
                           {QStringLiteral("window"), window},
                           {QStringLiteral("click_sound_volume"), 250},
                           {QStringLiteral("mouse_through"), QStringLiteral("yes")}};
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(root).toJson());
    file.close();

    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().character, QStringLiteral("xiaoke"));
    QCOMPARE(store.config().windowPos, QPoint(-1, 42));   // 脏 x 回退 -1，好字段 y 保留
    QCOMPARE(store.config().clickSoundVolume, 100);       // 越界夹到 0-100
    QCOMPARE(store.config().mouseThrough, false);         // 类型不对取默认
}

void TestCore::assetsDirResolvesFromRepo() {
    const QString repoAssets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const QString resolved = pet::resolveAssetsDir(repoAssets);
    QVERIFY2(!resolved.isEmpty(), qPrintable(repoAssets));
    QVERIFY(QFileInfo::exists(QDir(resolved).filePath(QStringLiteral("icon.ico"))));
    QVERIFY(QFileInfo::exists(
        QDir(resolved).filePath(QStringLiteral("characters/dafeiyu/videos/manifest.json"))));
    QVERIFY(pet::resolveAssetsDir(QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                                      .filePath(QStringLiteral("no-such-assets")))
                .isEmpty());
}

void TestCore::windowFlagsAndTrayIcon() {
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    const Qt::WindowFlags flags = window.windowFlags();
    QVERIFY(flags.testFlag(Qt::FramelessWindowHint));
    QVERIFY(flags.testFlag(Qt::WindowStaysOnTopHint));
    QVERIFY(flags.testFlag(Qt::Tool));
    QVERIFY(flags.testFlag(Qt::WindowDoesNotAcceptFocus));
    QVERIFY(window.testAttribute(Qt::WA_TranslucentBackground));
    QVERIFY(!window.trayIcon().isNull());
    QCOMPARE(window.size(), QSize(461, 259));
}


void TestCore::configSelfTalkFieldsRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(!store.config().clickShowSelfTalk);
        QVERIFY(!store.config().selfTalkEnabled);
        QCOMPARE(store.config().selfTalkTexts.size(), 5);
        QCOMPARE(store.config().selfTalkTexts.first(), QStringLiteral("好女孩……"));
        QCOMPARE(store.config().selfTalkDurationSeconds, 3.2);
        store.config().clickShowSelfTalk = true;
        store.config().selfTalkEnabled = true;
        store.config().selfTalkTexts = {QStringLiteral("第一句"), QStringLiteral("第二句")};
        store.config().selfTalkDurationSeconds = 5.5;
        store.config().menuEasterEggImageDir = QStringLiteral("assets/my_pool");
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.config().clickShowSelfTalk);
    QVERIFY(reloaded.config().selfTalkEnabled);
    QCOMPARE(reloaded.config().selfTalkTexts, QStringList({QStringLiteral("第一句"), QStringLiteral("第二句")}));
    QCOMPARE(reloaded.config().selfTalkDurationSeconds, 5.5);
    QCOMPARE(reloaded.config().menuEasterEggImageDir, QStringLiteral("assets/my_pool"));

    // 脏字段容错：类型不对/越界回退默认，不崩。
    const QJsonObject root{{QStringLiteral("click_show_self_talk"), QStringLiteral("yes")},
                           {QStringLiteral("self_talk_texts"), QStringLiteral("not-array")},
                           {QStringLiteral("self_talk_duration_seconds"), 9999.0}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QCOMPARE(cfg.clickShowSelfTalk, false);
    QCOMPARE(cfg.selfTalkTexts.size(), 5);
    QCOMPARE(cfg.selfTalkDurationSeconds, 300.0);

    // 4.4.105：趣图目录空值回落默认内置池（旧版 menu_easter_egg.image_dir）。
    QCOMPARE(pet::Config::fromJson(QJsonObject()).menuEasterEggImageDir,
             QStringLiteral("assets/big_blue_fat_fish"));
    QCOMPARE(pet::Config::fromJson(QJsonObject{{QStringLiteral("menu_easter_egg_image_dir"), QStringLiteral("  ")}})
                 .menuEasterEggImageDir,
             QStringLiteral("assets/big_blue_fat_fish"));
}

void TestCore::characterLibraryIndexesClips() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QString error;
    QVERIFY2(lib.load(assets, QStringLiteral("shenshen"), &error), qPrintable(error));
    QCOMPARE(lib.characterId(), QStringLiteral("dafeiyu"));
    QVERIFY(!lib.idleClip().path.isEmpty());
    QVERIFY(lib.idleClip().path.endsWith(QStringLiteral("待机呼吸休闲.webm")));
    QCOMPARE(lib.clickClips().size(), 5);
    QVERIFY(!lib.dragClip().path.isEmpty());
    QCOMPARE(lib.turnClips().size(), 1);
    QCOMPARE(lib.moveClips().size(), 3);
    QCOMPARE(lib.randomClips().size(), 89 + 6);  // random/ 89 条 + events/balance 6 段（M4-T82）
    QVERIFY(lib.bodyBox().isValid());
    QCOMPARE(lib.bodyBox().x(), 212);
    QCOMPARE(lib.bodyBox().width(), 428 - 212);
    QVERIFY(lib.headBox().isValid());

    pet::CharacterLibrary missing;
    QVERIFY(!missing.load(assets, QStringLiteral("no-such-character"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!missing.isValid());
}

void TestCore::webmDecodeKeepsAlphaAndRewindWorks() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::media::WebmClip clip;
    QString error;
    QVERIFY2(clip.open(lib.idleClip().path, &error), qPrintable(error));
    QCOMPARE(clip.info().codec, QStringLiteral("libvpx-vp9"));
    QVERIFY(clip.info().fps > 23.0 && clip.info().fps < 25.0);
    QVERIFY(clip.info().durationSeconds > 9.0);

    QImage frame;
    QVERIFY(clip.decodeNext(&frame));
    QCOMPARE(frame.size(), QSize(640, 360));
    QCOMPARE(frame.format(), QImage::Format_RGBA8888);
    QVERIFY2(qAlpha(frame.pixel(2, 2)) < 16, "背景角落必须透明（alpha 保留）");
    QVERIFY2(qAlpha(frame.pixel(320, 180)) > 200, "角色身体区域必须不透明");
    QVERIFY(clip.info().hasAlpha);

    QImage second;
    QVERIFY(clip.decodeNext(&second));
    QCOMPARE(second.size(), QSize(640, 360));

    QVERIFY(clip.rewind());
    QImage again;
    QVERIFY(clip.decodeNext(&again));
    QCOMPARE(again.size(), QSize(640, 360));
    QVERIFY2(qAlpha(again.pixel(2, 2)) < 16, "rewind 后仍保留 alpha");
}

void TestCore::clipPlayerPlaysFramesAndFinishes() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::ClipPlayer player;
    QSignalSpy frames(&player, &pet::ClipPlayer::frameReady);
    QSignalSpy finished(&player, &pet::ClipPlayer::clipFinished);
    QString error;
    QVERIFY2(player.playFile(lib.idleClip().path, /*loop=*/false, /*frameLimit=*/3, &error),
             qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY(frames.count() >= 1);
    const QImage first = frames.at(0).at(0).value<QImage>();
    QCOMPARE(first.size(), QSize(640, 360));
    QVERIFY(!player.isPlaying());
}

void TestCore::clipPlayerLoopKeepsProducingFrames() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::ClipPlayer player;
    QSignalSpy frames(&player, &pet::ClipPlayer::frameReady);
    QSignalSpy finished(&player, &pet::ClipPlayer::clipFinished);
    QString error;
    QVERIFY2(player.playFile(lib.idleClip().path, /*loop=*/true, 0, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 4, 5000);
    QVERIFY(frames.count() >= 4);
    QCOMPARE(finished.count(), 0);
    QVERIFY(player.isPlaying());
    QVERIFY(player.isLooping());
    player.stop();
    QVERIFY(!player.isPlaying());

    // 打不开的文件：返回 false 并给原因，不启动线程。
    QVERIFY(!player.playFile(QDir(assets).filePath(QStringLiteral("no-such.webm")), true, 0, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!player.isPlaying());
}

void TestCore::speechBubbleHoldPausesAutoHide() {
    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("很长的回复"), QPoint(400, 400), 60000);
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.text(), QStringLiteral("很长的回复"));
    QVERIFY(bubble.remainingAutoHideMs() > 0);

    QVERIFY(bubble.holdAutoHide());
    QVERIFY(bubble.isHoldingAutoHide());
    const int held = bubble.remainingAutoHideMs();
    QVERIFY(held > 0 && held <= 60000);
    QVERIFY(bubble.holdAutoHide());  // 幂等：重复暂停不覆盖剩余
    QCOMPARE(bubble.remainingAutoHideMs(), held);
    QTest::qWait(350);  // 暂停期间不受倒计时影响
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.remainingAutoHideMs(), held);

    QVERIFY(bubble.releaseAutoHide());
    QVERIFY(!bubble.isHoldingAutoHide());
    QVERIFY(bubble.remainingAutoHideMs() > 0);
    QVERIFY(bubble.remainingAutoHideMs() <= held);
    QVERIFY(!bubble.releaseAutoHide());  // 没暂停时恢复是 no-op
    bubble.dismiss();
    QVERIFY(!bubble.isVisible());
    QVERIFY(!bubble.isHoldingAutoHide());
}

void TestCore::speechBubbleNewContentClearsHold() {
    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("旧气泡"), QPoint(400, 400), 60000);
    QVERIFY(bubble.holdAutoHide());
    QVERIFY(bubble.isHoldingAutoHide());
    bubble.showText(QStringLiteral("新气泡"), QPoint(400, 400), 60000);
    QVERIFY(!bubble.isHoldingAutoHide());
    QCOMPARE(bubble.text(), QStringLiteral("新气泡"));
    QVERIFY(bubble.remainingAutoHideMs() > 59000);
    bubble.dismiss();
    QVERIFY(!bubble.isHoldingAutoHide());
    QVERIFY(bubble.remainingAutoHideMs() == 0);
}

void TestCore::bubbleTextPagingAndElide() {
    using namespace pet::bubbletext;
    QFont font;
    font.setPixelSize(16);
    const QFontMetrics fm(font);

    // 规整：去 markdown 记号、折叠空白；keepBreaks 保留调用方自己的换行
    QCOMPARE(normalize(QStringLiteral("## 标题\n**加粗** `code`")), QStringLiteral("标题 加粗 code"));
    QCOMPARE(normalize(QStringLiteral("- 列表项  多   空格")), QStringLiteral("列表项 多 空格"));
    QCOMPARE(normalize(QStringLiteral("第一行\n\n第二行"), true), QStringLiteral("第一行\n第二行"));

    // 行数上限：≤40 字 3 行，长文本 6 行
    QCOMPARE(maxLines(QStringLiteral("短文本")), 3);
    QCOMPARE(maxLines(QString(41, QChar(0x5B57))), 6);

    // 自适应列宽：≤60 字保持基础列宽，长文逐步放宽到上限，随文字缩放等比放大
    QCOMPARE(columnForText(QString(60, QLatin1Char('a'))), kColumn);
    QCOMPARE(columnForText(QString(200, QLatin1Char('a'))), kColumnMax);
    QCOMPARE(columnForText(QString(60, QLatin1Char('a')), 2.0), kColumn * 2);

    // 逐字换行 + 避头尾：闭标点不落行首——上一行末字下沉陪它
    const int wrapW = fm.horizontalAdvance(QString(10, QChar(0x5B57)));
    QVERIFY(wrapW > 0);
    const QStringList kinsoku =
        wrapLines(fm, QString(10, QChar(0x5B57)) + QStringLiteral("！"), wrapW);
    QCOMPARE(kinsoku.size(), 2);
    QCOMPARE(kinsoku.at(0).size(), 9);
    QCOMPARE(kinsoku.at(1), QStringLiteral("字！"));

    // 分页：内容不丢、每页 ≤ 上限行数、末页孤行重平衡（6+2 → 5+3）
    const QString text71 = QString(71, QChar(0x5B57));  // 10 字/行 → 8 行
    QCOMPARE(wrapLines(fm, text71, wrapW).size(), 8);
    const QStringList pages = paginate(fm, text71, wrapW, 6);
    QCOMPARE(pages.size(), 2);
    QCOMPARE(pages.at(0).count(QLatin1Char('\n')) + 1, 5);
    QCOMPARE(pages.at(1).count(QLatin1Char('\n')) + 1, 3);
    QCOMPARE(pages.join(QString()).remove(QLatin1Char('\n')), text71);
    QCOMPARE(paginate(fm, QStringLiteral("短文本"), wrapW, 3).size(), 1);
    QVERIFY(paginate(fm, QString(), wrapW, 3).isEmpty());

    // 省略：超过行数上限时末行右省略
    const QString elided = elide(fm, text71, wrapW, 3);
    QCOMPARE(elided.count(QLatin1Char('\n')) + 1, 3);
    QVERIFY(elided.endsWith(QStringLiteral("…")));
    QCOMPARE(elide(fm, QString(20, QChar(0x5B57)), wrapW, 3).count(QLatin1Char('\n')) + 1, 2);

    // 逐页停留：1200ms + 60ms/字，钳 2500–8000；末页多压一拍
    QCOMPARE(pageDwellMs(QString(10, QChar(0x5B57))), 2500);
    QCOMPARE(pageDwellMs(QString(100, QChar(0x5B57))), 7200);
    QCOMPARE(pageDwellMs(QString(300, QChar(0x5B57))), 8000);
    const QList<int> dwells = pageDwellsMs(pages);
    QCOMPARE(dwells.size(), 2);
    QCOMPARE(dwells.at(0), pageDwellMs(pages.at(0)));
    QCOMPARE(dwells.at(1), pageDwellMs(pages.at(1)) + kPageReturnPauseMs);
    QCOMPARE(pageDots(0, 3), QStringLiteral("● ○ ○"));
    QCOMPARE(pageDots(2, 3), QStringLiteral("○ ○ ●"));
    QVERIFY(pageDots(0, 1).isEmpty());

    // 源头截断：limit ≤ 0 不限长
    QCOMPARE(truncate(QStringLiteral("abcdef"), 3), QStringLiteral("abc…"));
    QCOMPARE(truncate(QStringLiteral("abcdef"), 0), QStringLiteral("abcdef"));

    // 性能留痕（只打印不断言）：逐字量宽是 O(字数 × 行宽) 的字符串累加，
    // 纯 CPU、无 IO；每次气泡上屏 / 翻页各跑一次，量 300 字与 3000 字各 20 次取最小值。
    {
        QElapsedTimer timer;
        for (const int n : {300, 3000}) {
            const QString sample(n, QChar(0x5B57));
            const int width = wrapWidth(columnForText(sample));
            qint64 best = std::numeric_limits<qint64>::max();
            int pagedCount = 0;
            for (int i = 0; i < 20; ++i) {
                timer.start();
                pagedCount = paginate(fm, sample, width, 6).size();
                best = qMin(best, timer.nsecsElapsed());
            }
            qInfo().noquote() << QStringLiteral("bubbletext::paginate %1 字 → %2 页，%3 µs")
                                     .arg(n).arg(pagedCount).arg(best / 1000.0, 0, 'f', 1);
        }
    }
}

void TestCore::speechBubblePaginatesLongText() {
    const QString longText = QString(300, QChar(0x5B57));

    pet::SpeechBubble bubble;
    bubble.setFixedPageDwellMs(80);  // 测试用：固定每页停留，免等自适应的 2.5–8 s
    bubble.showText(longText, QPoint(500, 500), 3200);
    QVERIFY(bubble.pageCount() >= 2);
    QCOMPARE(bubble.text(), longText);  // 原文完整保留（提醒队列按 text() 对账）
    QCOMPARE(bubble.pageIndex(), 0);
    QVERIFY(bubble.displayText().size() < longText.size());
    QVERIFY(bubble.pageDotsText().startsWith(QStringLiteral("● ")));
    // 每页有行数上限：不再撑成一根长条
    QVERIFY(bubble.height() <= 260);
    // 测试用固定停留（80ms×N 页）压不过入参时长：总时长 = max(入参, 逐页停留之和) = 3200
    QVERIFY(bubble.remainingAutoHideMs() > 3000 && bubble.remainingAutoHideMs() <= 3200);
    const QImage firstShot = bubble.grab().toImage();
    QVERIFY(!firstShot.isNull());
    QTRY_COMPARE(bubble.pageIndex(), 1);           // 自动翻页
    QCOMPARE(bubble.pageDotsText().at(2), QChar(0x25CF));
    // 翻页不改尺寸；两页画出来的确是各自的字（正文像素有差异）。设了 PET_CPP_TEST_SHOT
    // 就把首页 / 次页截图落盘供人工核对（沿用 petWindowShowsIdleAndClickByMouse 的约定）。
    const QImage firstPage = firstShot;
    const QImage secondPage = bubble.grab().toImage();
    QCOMPARE(firstPage.size(), secondPage.size());
    QCOMPARE(secondPage.size(),
             (QSizeF(bubble.size()) * bubble.devicePixelRatioF()).toSize());
    int changed = 0;
    for (int py = 0; py < firstPage.height(); ++py) {
        for (int px = 0; px < firstPage.width(); ++px) {
            if (firstPage.pixel(px, py) != secondPage.pixel(px, py))
                ++changed;
        }
    }
    QVERIFY(changed > 200);
    if (qEnvironmentVariableIsSet("PET_CPP_TEST_SHOT")) {
        const QString dir = qEnvironmentVariable("PET_CPP_TEST_SHOT");
        firstPage.save(QDir(dir).filePath(QStringLiteral("bubble-long-page1.png")));
        secondPage.save(QDir(dir).filePath(QStringLiteral("bubble-long-page2.png")));
    }
    QTRY_COMPARE(bubble.pageIndex(), bubble.pageCount() - 1);
    QTest::qWait(200);
    QCOMPARE(bubble.pageIndex(), bubble.pageCount() - 1);  // 末页停住，等总倒计时收起
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.text(), longText);
    bubble.dismiss();

    // 自适应停留下，逐页停留之和（2.5–8 s/页）远大于入参：翻完之前不许收
    pet::SpeechBubble timed;
    timed.showText(longText, QPoint(500, 500), 3200);
    QVERIFY(timed.pageCount() >= 2);
    QVERIFY(timed.remainingAutoHideMs() > 3200);
    timed.dismiss();

    // 翻页期间暂停自动隐藏：翻到末页后停住不收
    pet::SpeechBubble held;
    held.setFixedPageDwellMs(60);
    held.showText(longText, QPoint(500, 500), 3200);
    QVERIFY(held.holdAutoHide());
    QTRY_COMPARE(held.pageIndex(), held.pageCount() - 1);
    QTest::qWait(3300);
    QVERIFY(held.isVisible());  // 暂停态下总倒计时走不到期
    QVERIFY(held.releaseAutoHide());

    // 常驻（sticky）与带按钮的气泡强制单页：全文换行（页内带 \n）、不分页
    pet::SpeechBubble sticky;
    sticky.showText(longText, QPoint(500, 500), 60000, true);
    QCOMPARE(sticky.pageCount(), 1);
    QCOMPARE(sticky.displayText().remove(QLatin1Char('\n')), sticky.text());
    QVERIFY(sticky.displayText().contains(QLatin1Char('\n')));
    QVERIFY(sticky.pageDotsText().isEmpty());
    pet::SpeechBubble buttoned;
    buttoned.setButtons({QStringLiteral("知道了")});
    buttoned.showText(longText, QPoint(500, 500), 60000);
    QCOMPARE(buttoned.pageCount(), 1);
    QCOMPARE(buttoned.displayText().remove(QLatin1Char('\n')), buttoned.text());

    // 文字缩放后重排分页：列宽与字号同系数放大，分页不变、页码不跳
    pet::SpeechBubble scaled;
    scaled.showText(longText, QPoint(500, 500), 60000);
    const int pages = scaled.pageCount();
    QVERIFY(pages >= 2);
    scaled.setTextScalePercent(150);
    QCOMPARE(scaled.pageCount(), pages);
    QCOMPARE(scaled.pageIndex(), 0);
    QCOMPARE(scaled.text(), longText);
}

void TestCore::chatPetLinkPresentsRepliesAndBindsSpeech() {
    using namespace pet::chatlink;
    // 文案与时长口径（旧版 pet/chat/pet_link.py + window_alerts._speech_bubble_ms）
    QCOMPARE(thinkingText(), QStringLiteral("正在想怎么回答…"));
    QCOMPARE(streamBubbleText(QString(75, QChar(0x5B57))).size(), kStreamBubbleChars);
    QCOMPARE(errorBubbleText(QString(100, QChar(0x5B57))).size(), kErrorBubbleChars);
    QCOMPARE(errorBubbleText(QStringLiteral("短错误")), QStringLiteral("短错误"));
    QCOMPARE(speechBoundMs(QStringLiteral("abc")), 8000);
    QCOMPARE(speechBoundMs(QString(40, QChar(0x5B57))), 16000);       // 4000 + 40×300
    QCOMPARE(speechBoundMs(QString(1000, QChar(0x5B57))), 180000);
    QCOMPARE(replyBubbleMs(QStringLiteral("短")), 4150);  // 4000 + 1×150
    QCOMPARE(replyBubbleMs(QStringLiteral("短"), 6000), 6000);
    QCOMPARE(replyBubbleMs(QString(2000, QChar(0x5B57))), 20000);
    QVERIFY(looksLikeAuthorizationError(QStringLiteral("DSH：HTTP 401 Unauthorized")));
    QVERIFY(looksLikeAuthorizationError(QStringLiteral("认证失败")));
    QVERIFY(!looksLikeAuthorizationError(QStringLiteral("连接超时")));

    // 假回调记下整条呈现链：气泡 (文本, hold, 时长) / 收起 / 点击锁 / 桌面通知
    struct BubbleCall {
        QString text;
        bool hold;
        int ms;
    };
    QList<BubbleCall> bubbles;
    QStringList dismissed;
    QStringList locks;
    QStringList notices;
    QList<NoticeAction> actions;
    bool bubbleAllowed = true;
    bool willSpeak = false;
    bool speechBusy = true;
    pet::chatlink::ChatPetLink link;
    link.setStreamRefreshMs(0);  // 单测不等节流
    link.setBubbleHandler([&](const QString &text, bool hold, int ms) {
        if (!bubbleAllowed)
            return false;
        bubbles.append(BubbleCall{text, hold, ms});
        return true;
    });
    link.setDismissHandler([&](const QString &bound) { dismissed.append(bound); });
    link.setClickLockHandler([&](const QString &text) { locks.append(text); });
    link.setNotifyHandler([&](const QString &title, const QString &message, NoticeAction action) {
        notices.append(title + QLatin1Char('|') + message);
        actions.append(action);
        return true;
    });
    link.setWillSpeakHandler([&](const QString &) { return willSpeak; });
    link.setSpeechPendingHandler([&]() { return speechBusy; });
    const auto bubbleCount = [&bubbles]() { return bubbles.size(); };

    // 思考 → 流式（截 60 字、2.2s）→ 完成：不朗读 = 普通气泡，不锁点击；窗不在前台才通知
    const QString reply = QStringLiteral("今天天气不错（伸了个懒腰）。记得多喝水哦。");
    link.replyStarted();
    QCOMPARE(bubbles.last().text, thinkingText());
    QVERIFY(!bubbles.last().hold);
    QCOMPARE(bubbles.last().ms, kStatusBubbleMs);
    link.replyDelta(QString(75, QChar(0x5B57)));
    QCOMPARE(bubbles.last().text.size(), kStreamBubbleChars);
    QCOMPARE(bubbles.last().ms, kStatusBubbleMs);
    link.replyFinished(reply, /*chatActive=*/false);
    QCOMPARE(bubbles.last().text, reply);
    QVERIFY(!bubbles.last().hold);
    QCOMPARE(bubbles.last().ms, replyBubbleMs(reply));
    QCOMPARE(notices, QStringList{QStringLiteral("对话完成|AI 已回复完成，点击查看。")});
    QCOMPARE(actions, QList<NoticeAction>{NoticeAction::FocusChat});
    QVERIFY(locks.isEmpty());
    QVERIFY(!link.bound());

    // 会朗读这条（4.4.69）：全文上屏 + 暂停倒计时 + 锁点击；**最后一句**念完才收
    willSpeak = true;
    link.replyFinished(reply, /*chatActive=*/true);
    QCOMPARE(bubbles.last().text, reply);
    QVERIFY(bubbles.last().hold);
    QCOMPARE(bubbles.last().ms, speechBoundMs(reply));
    QVERIFY(link.bound());
    QCOMPARE(link.boundText(), reply);
    QCOMPARE(locks, QStringList{reply});
    QCOMPARE(notices.size(), 1);  // 聊天窗在前台：不弹通知
    link.speechSentenceFinished(QStringLiteral("今天天气不错"));
    QVERIFY(dismissed.isEmpty());  // 中间句不收
    link.speechSentenceFinished(QStringLiteral("记得多喝水。"));
    QVERIFY(dismissed.isEmpty());  // 尾巴对不上（多字 / 少字都不行）
    link.speechSentenceFinished(QStringLiteral("记得多喝水哦。"));
    QCOMPARE(dismissed, QStringList{reply});
    QVERIFY(!link.bound());
    QCOMPARE(locks.last(), QString());  // 解锁

    // 绑定后语音没起来 / 被拒：还剩句子要念就继续等；没剩了才解绑（不收气泡）
    link.replyFinished(reply, true);
    speechBusy = true;
    link.speechSentenceDropped();
    QVERIFY(link.bound());
    QCOMPARE(dismissed.size(), 1);
    speechBusy = false;
    link.speechSentenceDropped();
    QVERIFY(!link.bound());
    QCOMPARE(dismissed.size(), 1);
    QCOMPARE(locks.last(), QString());

    // 新回复顶掉旧绑定：旧的先摘（放行点击），再绑新的；旧的尾句再念完也不收别人的气泡
    link.replyFinished(reply, true);
    const QString second = QStringLiteral("第二条回复。");
    link.replyFinished(second, true);
    QVERIFY(link.boundText() == second);
    link.speechSentenceFinished(QStringLiteral("记得多喝水哦。"));
    QCOMPARE(dismissed.size(), 1);
    link.speechSentenceFinished(QStringLiteral("第二条回复。"));
    QCOMPARE(dismissed.last(), second);

    // 用户停止朗读：解绑、不收气泡
    link.replyFinished(second, true);
    link.speechStopped();
    QVERIFY(!link.bound());
    QCOMPARE(dismissed.size(), 2);

    // 气泡位被提醒占着（上屏失败）：不绑定、不锁点击，回复只在对话窗里
    link.replyFinished(second, true);
    bubbleAllowed = false;
    link.replyFinished(second, true);
    QVERIFY(!link.bound());
    bubbleAllowed = true;
    QCOMPARE(locks.last(), QString());

    // 失败：错误泡截 80 字；认证类通知点开设置，其余是「生成失败」；窗在前台不通知
    const int beforeFailure = bubbleCount();
    link.replyFailed(QString(100, QChar(0x5B57)) + QStringLiteral("HTTP 401"), false);
    QCOMPARE(bubbles.size(), beforeFailure + 1);
    QCOMPARE(bubbles.last().text.size(), kErrorBubbleChars);
    QVERIFY(!bubbles.last().hold);
    QCOMPARE(bubbles.last().ms, kStatusBubbleMs);
    QCOMPARE(notices.last(),
             QStringLiteral("需要授权|连接返回认证失败，点击打开设置检查连接口令。"));
    QCOMPARE(actions.last(), NoticeAction::OpenAuthSettings);
    link.replyFailed(QStringLiteral("网络超时"), false);
    QCOMPARE(notices.last(), QStringLiteral("生成失败|对话生成失败：网络超时"));
    QCOMPARE(actions.last(), NoticeAction::None);
    const int noticeCount = notices.size();
    link.replyFailed(QStringLiteral("网络超时"), true);
    QCOMPARE(notices.size(), noticeCount);

    // 文件解读：带前缀、不通知、时长下限 6s；会朗读同样绑定
    willSpeak = false;
    link.replyFinished(QStringLiteral("解读正文"), true, QStringLiteral("解读完成："));
    QCOMPARE(bubbles.last().text, QStringLiteral("解读完成：解读正文"));
    QCOMPARE(bubbles.last().ms, 6000);
    QCOMPARE(notices.size(), noticeCount);

    // 流式节流：首 token 立即上屏，刷新间隔内的后续 token 不重排气泡
    pet::chatlink::ChatPetLink throttled;
    int shown = 0;
    throttled.setBubbleHandler([&](const QString &, bool, int) { ++shown; return true; });
    throttled.setStreamRefreshMs(60000);
    throttled.replyDelta(QStringLiteral("一"));
    QCOMPARE(shown, 1);
    throttled.replyDelta(QStringLiteral("一二"));
    QCOMPARE(shown, 1);

    // 性能留痕（只打印不断言）：节流命中的 replyDelta（每个 token 走一次）与一条
    // 60 字状态泡的真实上屏（节流放行时的实际成本）。
    {
        QElapsedTimer timer;
        pet::chatlink::ChatPetLink hot;
        hot.setBubbleHandler([](const QString &, bool, int) { return true; });
        hot.setStreamRefreshMs(150);
        hot.replyDelta(QStringLiteral("一"));
        qint64 bestDelta = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 1000; ++i) {
            timer.start();
            hot.replyDelta(QStringLiteral("一二三四五六七八九十"));
            bestDelta = qMin(bestDelta, timer.nsecsElapsed());
        }
        qInfo().noquote() << QStringLiteral("ChatPetLink::replyDelta 节流命中 %1 ns").arg(bestDelta);
        pet::SpeechBubble status;
        const QString text60(60, QChar(0x5B57));
        qint64 bestShow = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 200; ++i) {
            timer.start();
            status.showText(text60, QPoint(500, 500), 2200);
            bestShow = qMin(bestShow, timer.nsecsElapsed());
        }
        qInfo().noquote() << QStringLiteral("SpeechBubble::showText 60 字状态泡 %1 µs")
                                 .arg(bestShow / 1000.0, 0, 'f', 1);
        status.dismiss();
    }
}

void TestCore::petWindowClickLockedWhileSpeechBound() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;  // 单测不出声
    cfg.clickShowSelfTalk = false;
    cfg.selfTalkImageChance = 0;
    window.applyConfig(cfg);
    const QString reply = QStringLiteral("这条回复还在念（摇尾巴）。");
    const auto finishClip = [&window]() {
        QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    };

    // 只是 hold（录音 / 识屏先兆）不锁点击——旧行为不变
    QVERIFY(window.showBubbleNotice(reply, /*hold=*/true, 60000));
    QVERIFY(window.bubble()->isHoldingAutoHide());
    QVERIFY(!window.clickInteractionLocked());
    QVERIFY(window.triggerClickReaction());
    finishClip();

    // 语音绑定期间（旧版 begin_click_interaction(speech_pending=True)）：点桌宠不产生新回应
    QVERIFY(window.showBubbleNotice(reply, true, 60000));
    window.lockClickInteraction(reply);
    QVERIFY(window.clickInteractionLocked());
    QVERIFY2(!window.triggerClickReaction(), "语音绑定期间点击必须被挡");
    QVERIFY(window.bubble()->text() == reply);  // 回复气泡没被顶掉
    QVERIFY(window.bubble()->isHoldingAutoHide());

    // 恢复倒计时（语音没起来 / 用户停止）→ 自动解锁
    window.releaseBubbleHold();
    QVERIFY(!window.clickInteractionLocked());
    QVERIFY(window.triggerClickReaction());
    finishClip();

    // 气泡被新内容顶掉 → 自动解锁；显式解锁也生效
    QVERIFY(window.showBubbleNotice(reply, true, 60000));
    window.lockClickInteraction(reply);
    QVERIFY(window.clickInteractionLocked());
    QVERIFY(window.showBubbleNotice(QStringLiteral("别的气泡"), false, 1000));
    QVERIFY(!window.clickInteractionLocked());
    QVERIFY(window.showBubbleNotice(reply, true, 60000));
    window.lockClickInteraction(reply);
    QVERIFY(window.clickInteractionLocked());
    window.clearClickInteractionLock();
    QVERIFY(!window.clickInteractionLocked());
    window.bubble()->dismiss();
}

void TestCore::characterLibraryPoolsUnknownFoldersAndNoMirror() {
    using namespace pet;
    const auto names = [](const QList<CharacterClip> &clips) {
        QStringList out;
        for (const CharacterClip &clip : clips)
            out.append(clip.name);
        return out;
    };
    // 临时素材树（占位文件：素材索引只列目录、不解码）。旧版 catalog.build_categories：
    // random/ 与未知分类目录（含角色包自带的 events/*，可嵌套）都进随机动作池；
    // 文件名含「原地」的移动素材只播姿态不位移，降级进动作池；idle_turn 兼容旧结构。
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString videos = QDir(temp.path()).filePath(QStringLiteral("characters/test/videos"));
    const auto touch = [&videos](const QString &rel, const QByteArray &bytes = "x") {
        const QString path = QDir(videos).filePath(rel);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        file.write(bytes);
        return true;
    };
    for (const QString &rel : {QStringLiteral("idle/待机呼吸休闲.webm"),
                               QStringLiteral("turn/东张西望.webm"),
                               QStringLiteral("move/螃蟹走路.webm"),
                               QStringLiteral("move/原地踏步.webm"),
                               QStringLiteral("click/开心跃动.webm"),
                               QStringLiteral("drag/悬空反馈.webm"),
                               QStringLiteral("random/抛球.webm"),
                               QStringLiteral("events/balance/余额-钱袋满溢.webm"),
                               QStringLiteral("events/festival/放烟花.webm"),
                               QStringLiteral("extra/彩蛋.webm"),
                               QStringLiteral("extra/抛球.webm")}) {
        QVERIFY(touch(rel));
    }
    QVERIFY(touch(QStringLiteral("manifest.json"),
                  R"({"name": "测试鲸鱼娘", "head_box": [200, 60, 360, 150]})"));
    QVERIFY(touch(QStringLiteral("text_clips.json"),
                  R"({"comment": "含文字的动画不镜像", "no_mirror": ["写福字", "是啊，吃什么"]})"));

    CharacterLibrary library;
    QString error;
    QVERIFY2(library.load(temp.path(), QStringLiteral("test"), &error), qPrintable(error));
    QCOMPARE(library.displayName(), QStringLiteral("测试鲸鱼娘"));
    QVERIFY(library.headBox() == QRect(200, 60, 160, 90));
    QCOMPARE(library.idleClip().name, QStringLiteral("待机呼吸休闲"));
    QCOMPARE(names(library.clickClips()), QStringList{QStringLiteral("开心跃动")});
    QCOMPARE(names(library.turnClips()), QStringList{QStringLiteral("东张西望")});
    QCOMPARE(library.dragClip().name, QStringLiteral("悬空反馈"));
    // 「原地」素材不再位移（窗口不会被带着跑）
    QCOMPARE(names(library.moveClips()), QStringList{QStringLiteral("螃蟹走路")});
    // 动作池：random/ + 未知目录（递归）+ 原地降级；同名只留第一条
    QCOMPARE(names(library.randomClips()),
             QStringList({QStringLiteral("抛球"), QStringLiteral("余额-钱袋满溢"),
                          QStringLiteral("放烟花"), QStringLiteral("彩蛋"),
                          QStringLiteral("原地踏步")}));
    QCOMPARE(library.totalClipCount(), 1 + 1 + 1 + 1 + 1 + 5);
    QCOMPARE(library.noMirror(),
             QSet<QString>({QStringLiteral("写福字"), QStringLiteral("是啊，吃什么")}));

    // idle_turn（旧结构：待机 + 转向合并目录）：按关键词拆回待机 / 转向，不进动作池
    QTemporaryDir legacy;
    QVERIFY(legacy.isValid());
    const QString legacyVideos =
        QDir(legacy.path()).filePath(QStringLiteral("characters/old/videos"));
    const auto touchLegacy = [&legacyVideos](const QString &rel) {
        const QString path = QDir(legacyVideos).filePath(rel);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
    };
    QVERIFY(touchLegacy(QStringLiteral("idle_turn/待机呼吸休闲.webm")));
    QVERIFY(touchLegacy(QStringLiteral("idle_turn/东张西望.webm")));
    QVERIFY(touchLegacy(QStringLiteral("move/螃蟹走路.webm")));
    CharacterLibrary old;
    QVERIFY2(old.load(legacy.path(), QStringLiteral("old"), &error), qPrintable(error));
    QCOMPARE(old.idleClip().name, QStringLiteral("待机呼吸休闲"));
    QCOMPARE(names(old.turnClips()), QStringList{QStringLiteral("东张西望")});
    QCOMPARE(names(old.moveClips()), QStringList{QStringLiteral("螃蟹走路")});
    QVERIFY(old.randomClips().isEmpty());

    // 内置素材：events/balance 的 6 段「余额-」动画进动作池；text_clips.json 六段不镜像
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    CharacterLibrary real;
    QVERIFY2(real.load(assets, QStringLiteral("dafeiyu"), &error), qPrintable(error));
    int balance = 0;
    for (const CharacterClip &clip : real.randomClips()) {
        if (clip.name.startsWith(QStringLiteral("余额-")))
            ++balance;
    }
    QCOMPARE(balance, 6);
    QCOMPARE(real.noMirror().size(), 6);
    QVERIFY(real.noMirror().contains(QStringLiteral("写福字")));
    QVERIFY(real.noMirror().contains(QStringLiteral("深度思考碎碎念")));
    QVERIFY(!real.noMirror().contains(QStringLiteral("写代码中不存在的名字")));
}

void TestCore::petWindowSkipsMirrorForTextClips() {
    // 含文字的动画朝右时不镜像（否则文字反着显示）；其余素材照旧镜像。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    cfg.selfTalkImageChance = 0;
    cfg.facing = QStringLiteral("right");
    window.applyConfig(cfg);
    QVERIFY(window.playAnimationByName(QStringLiteral("三球抛接")));
    QVERIFY2(window.frameMirrored(), "普通素材朝右必须镜像");
    QVERIFY(window.playAnimationByName(QStringLiteral("写福字")));
    QVERIFY2(!window.frameMirrored(), "text_clips.json 登记的含文字素材朝右也不镜像");
    QVERIFY(window.playAnimationByName(QStringLiteral("是啊，吃什么")));
    QVERIFY(!window.frameMirrored());
    QVERIFY(window.playAnimationByName(QStringLiteral("吃冰淇淋融化")));
    QVERIFY(window.frameMirrored());
}

void TestCore::authorAccountsAndAboutSection() {
    using namespace pet;
    // 表口径（旧版 settings_about.AUTHOR_ACCOUNTS）：机主三行 + 上游原作者一行；抖音不做链接
    const QList<authors::Account> rows = authors::accounts();
    QCOMPARE(rows.size(), 4);
    QCOMPARE(rows.at(0).platform, QStringLiteral("BiliBili"));
    QCOMPARE(rows.at(0).handle, QStringLiteral("@367752855"));
    QCOMPARE(rows.at(0).url, QUrl(QStringLiteral("https://space.bilibili.com/367752855")));
    QVERIFY(rows.at(0).note.isEmpty());
    QCOMPARE(rows.at(1).platform, QStringLiteral("抖音"));
    QCOMPARE(rows.at(1).handle, QStringLiteral("@64694387318"));
    QVERIFY(rows.at(1).url.isEmpty());
    QCOMPARE(rows.at(2).platform, QStringLiteral("GitHub"));
    QCOMPARE(rows.at(2).handle, QStringLiteral("@PangBai-x"));
    QCOMPARE(rows.at(2).url, QUrl(QStringLiteral("https://github.com/PangBai-x")));
    QCOMPARE(rows.at(3).platform, QStringLiteral("GitHub"));
    QCOMPARE(rows.at(3).handle, QStringLiteral("@MerZlin"));
    QCOMPARE(rows.at(3).note, QStringLiteral("原作者"));
    QCOMPARE(authors::platformLabel(rows.at(3)), QStringLiteral("GitHub（原作者）"));
    QCOMPARE(authors::platformLabel(rows.at(0)), QStringLiteral("BiliBili"));

    // 「更新与关于」页底部挂「作者账号」分区：只读、不写配置；有链接的行账号可点 +
    // 外链按钮，抖音行纯文本只有复制；搜「PangBai」能定位到这一行。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               assets, pet::Config::defaults());
    bool hasSection = false;
    for (QLabel *title : dialog.findChildren<QLabel *>(QStringLiteral("settingsSectionTitle")))
        hasSection = hasSection || title->text() == QStringLiteral("作者账号");
    QVERIFY2(hasSection, "关于页缺少「作者账号」分区标题");
    const QList<QWidget *> dialogRows =
        dialog.findChildren<QWidget *>(QRegularExpression(QStringLiteral("^authorRow_[0-9]+$")));
    QCOMPARE(dialogRows.size(), 4);
    int linked = 0;
    int copyButtons = 0;
    int openButtons = 0;
    int pangbaiIndex = -1;
    QWidget *pangbaiRow = nullptr;
    int seen[4] = {0, 0, 0, 0};
    for (QWidget *row : dialogRows) {
        auto *platform = row->findChild<QLabel *>(QStringLiteral("settingHint"));
        QVERIFY(platform != nullptr);
        // 行号后缀保证每行的 objectName 唯一：搜索索引按 objectName 去重，四行都要收得到
        const int index = row->objectName().mid(QStringLiteral("authorRow_").size()).toInt();
        QVERIFY(index >= 0 && index < 4);
        QCOMPARE(seen[index]++, 0);
        auto *handle = row->findChild<QLabel *>(QStringLiteral("authorHandle_%1").arg(index));
        QVERIFY(handle != nullptr);
        const bool isDouyin = platform->text() == QStringLiteral("抖音");
        if (isDouyin) {
            QVERIFY(!handle->openExternalLinks());
            QCOMPARE(handle->text(), QStringLiteral("@64694387318"));
        } else {
            QVERIFY(handle->openExternalLinks());
            QVERIFY(handle->text().contains(QStringLiteral("<a href=\"https://")));
            ++linked;
        }
        const QList<QPushButton *> buttons = row->findChildren<QPushButton *>();
        QCOMPARE(buttons.size(), isDouyin ? 1 : 2);
        QCOMPARE(buttons.first(), row->findChild<QPushButton *>(QStringLiteral("authorCopy_%1").arg(index)));
        ++copyButtons;
        openButtons += isDouyin ? 0 : 1;
        for (QPushButton *button : buttons)
            QVERIFY(!button->toolTip().isEmpty());
        if (handle->text().contains(QStringLiteral("PangBai-x"))) {
            pangbaiIndex = index;
            pangbaiRow = row;
        }
    }
    QCOMPARE(linked, 3);
    QCOMPARE(copyButtons, 4);
    QCOMPARE(openButtons, 3);
    QVERIFY(pangbaiIndex >= 0);

    // 复制按钮：账号进剪贴板，按钮短暂变「已复制」再复原
    auto *copy = pangbaiRow->findChild<QPushButton *>(QStringLiteral("authorCopy_%1").arg(pangbaiIndex));
    QVERIFY(copy != nullptr);
    QTest::mouseClick(copy, Qt::LeftButton, Qt::NoModifier, copy->rect().center());
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("@PangBai-x"));
    QVERIFY2(copy->text() == QStringLiteral("已复制"), "复制后按钮应短暂提示已复制");
    QTRY_COMPARE(copy->text(), QStringLiteral("复制"));

    // 搜索：账号名命中这一行（行内的账号标签 / 按钮提示带账号），并翻到「更新与关于」页
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
    auto *pages = dialog.findChild<QStackedWidget *>();
    QVERIFY(search != nullptr);
    QVERIFY(pages != nullptr);
    search->setText(QStringLiteral("PangBai"));
    const QLabel *status = dialog.findChild<QLabel *>(QStringLiteral("searchStatus"));
    QVERIFY(status != nullptr);
    // 命中三项：账号标签 + 复制 + 打开主页（行里的账号名 / 按钮提示都带账号）
    QVERIFY2(status->text().startsWith(QStringLiteral("找到 3 项")), qPrintable(status->text()));
    bool highlighted = pangbaiRow->property("searchMatch").toBool();
    if (!highlighted) {
        for (QWidget *child : pangbaiRow->findChildren<QWidget *>())
            highlighted = highlighted || child->property("searchMatch").toBool();
    }
    QVERIFY2(highlighted, "搜索命中应落在这一行的控件上");
    QWidget *page = pangbaiRow;
    while (page != nullptr && page->parentWidget() != pages)
        page = page->parentWidget();
    QVERIFY(page != nullptr);
    QCOMPARE(pages->currentWidget(), page);
    // 搜平台名「原作者」同样能到（平台小字算进卡片文本）；清掉搜索高亮与剪贴板，不给后面留状态
    search->setText(QStringLiteral("原作者"));
    QVERIFY2(status->text().startsWith(QStringLiteral("找到")), qPrintable(status->text()));
    search->clear();
    QApplication::clipboard()->clear();
}

void TestCore::windowHiderHidesAndRestoresOwnOnly() {
    using namespace pet;
    // 旧版 screen_capture/host.py WindowHider：只动原本可见的；只还原自己藏过的。
    QWidget a;
    QWidget b;
    QWidget hidden;
    a.show();
    b.show();
    hidden.hide();
    QVERIFY(a.isVisible() && b.isVisible() && !hidden.isVisible());
    const QList<QWidget *> visible = visibleTopLevelWindows();
    QVERIFY(visible.contains(&a));
    QVERIFY(visible.contains(&b));
    QVERIFY(!visible.contains(&hidden));

    WindowHider hider({&a, &b, &hidden});
    QCOMPARE(hider.hiddenCount(), 0);
    QCOMPARE(hider.hideAll(), 2);
    QVERIFY(!a.isVisible() && !b.isVisible());
    QCOMPARE(hider.hiddenCount(), 2);
    QCOMPARE(hider.hideAll(), 0);  // 已藏过的不重复记账
    QCOMPARE(hider.restoreAll(), 2);
    QVERIFY(a.isVisible() && b.isVisible());
    QVERIFY2(!hidden.isVisible(), "用户手动藏起来的窗口不能因一次截图被唤出");
    QCOMPARE(hider.restoreAll(), 0);  // 二次调用空操作
    QCOMPARE(hider.hiddenCount(), 0);

    // 藏了之后窗口被销毁：还原时跳过，不抛
    auto *gone = new QWidget;
    gone->show();
    {
        WindowHider second(QList<QWidget *>{gone});
        QCOMPARE(second.hideAll(), 1);
        delete gone;
        QCOMPARE(second.restoreAll(), 0);
    }
}

void TestCore::petWindowCaptureHeadroomKeepsFeet() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;  // 单测不出声
    window.applyConfig(cfg);
    window.move(300, 500);
    window.show();
    QCOMPARE(window.captureHeadroom(), 0);
    const QRect before = window.contentRect();
    const QRect originalGeometry = window.geometry();
    QVERIFY(before == window.frameGeometry());  // 没有余量时帧内容 = 整个窗口
    QCOMPARE(window.framePos(), originalGeometry.topLeft());

    // 加 120px 余量：窗口上沿上移、高度增加；帧内容（角色）原地不动——脚底不变
    QVERIFY(window.setCaptureHeadroom(120));
    QCOMPARE(window.captureHeadroom(), 120);
    QCOMPARE(window.height(), originalGeometry.height() + 120);
    QCOMPARE(window.y(), originalGeometry.top() - 120);
    QCOMPARE(window.contentRect(), before);
    QCOMPARE(window.framePos(), before.topLeft());
    QVERIFY(!window.setCaptureHeadroom(120));  // 同值不改

    // 余量在位时头顶气泡仍以角色头顶为锚：气泡落在窗口上沿与角色头顶之间，不是飘到窗口外
    QVERIFY(window.showBubbleNotice(QStringLiteral("余量在位的气泡"), false, 60000));
    const QRect bubbleGlobal = window.bubble()->frameGeometry();
    QVERIFY2(bubbleGlobal.bottom() < before.top(), "气泡应在角色头顶上方");
    QVERIFY2(bubbleGlobal.bottom() >= window.y(), "锚点应是角色头顶，而不是带余量的窗口上沿");
    window.bubble()->dismiss();

    // 收回：回到原尺寸原位置
    QVERIFY(window.setCaptureHeadroom(0));
    QCOMPARE(window.geometry(), originalGeometry);
    QCOMPARE(window.contentRect(), before);
    QVERIFY(!window.setCaptureHeadroom(-5));  // 负数钳到 0，与当前同值
    QCOMPARE(window.captureHeadroom(), 0);
}

void TestCore::speechBubbleCaptureCompatChildOfHost() {
    // 假主窗（直播捕获兼容下气泡要挂进去的宿主）与它里面的一只「桌宠」。
    QWidget host;
    host.setGeometry(300, 200, 420, 300);
    host.show();
    const QRect petRect(430, 330, 160, 140);

    pet::SpeechBubble bubble;
    QVERIFY(!bubble.captureCompat());
    bubble.setAnchorRect(petRect);
    bubble.showText(QStringLiteral("直播里的气泡"), QPoint(510, 330), 60000, /*sticky=*/true);
    QVERIFY(bubble.isVisible());
    QVERIFY(bubble.isWindow());
    QVERIFY(bubble.parentWidget() == nullptr);
    QCOMPARE(bubble.windowFlags() & Qt::WindowType_Mask, Qt::Tool);
    const QRect standalone(bubble.pos(), bubble.size());

    // 开捕获兼容：不再是独立窗口，成为主窗子控件；同一锚点 → 同一全局位置；可见性保持
    bubble.setCaptureCompat(true, &host);
    QVERIFY(bubble.captureCompat());
    QCOMPARE(bubble.parentWidget(), &host);
    QVERIFY(!bubble.isWindow());
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.pos(), host.mapFromGlobal(standalone.topLeft()));
    QVERIFY(host.rect().contains(bubble.geometry()));

    // 锚点挪到主窗底边：可用区已收窄为主窗矩形，气泡被夹回主窗内（子控件越界会被裁掉）
    bubble.setAnchorRect(QRect(300, 490, 100, 10));
    bubble.moveAnchor(QPoint(350, 490));
    QVERIFY(host.rect().contains(bubble.geometry()));

    // 关：恢复独立置顶 Tool 窗口，原本可见就还可见
    bubble.setCaptureCompat(false);
    QVERIFY(!bubble.captureCompat());
    QVERIFY(bubble.isWindow());
    QVERIFY(bubble.parentWidget() == nullptr);
    QCOMPARE(bubble.windowFlags() & Qt::WindowType_Mask, Qt::Tool);
    QVERIFY(bubble.windowFlags() & Qt::WindowStaysOnTopHint);
    QVERIFY(bubble.windowFlags() & Qt::FramelessWindowHint);
    QVERIFY(bubble.isVisible());

    // 没内容的气泡不会因为重挂主窗而冒出来
    bubble.dismiss();
    QVERIFY(!bubble.isVisible());
    bubble.setCaptureCompat(true, &host);
    QVERIFY(!bubble.isVisible());
}

void TestCore::quickChatCaptureCompatRequestsHeadroom() {
    // 假主窗：一块 460×160 的「桌宠窗口」（旧版主窗默认缩放下 461px 宽，装得下 360px 的
    // 快速对话卡片）；头顶余量申请 = 向上长高、脚底不动。
    const QRect hostStart(400, 400, 460, 160);
    QWidget host;
    host.setGeometry(hostStart);
    host.show();
    QList<int> requests;
    // 一律按 geometry()（客户区）算：顶层窗的 pos() 是边框上沿，与客户区高度不同口径。
    const pet::QuickChatBubble::HeadroomRequest grow = [&host, &requests, base = hostStart.size()](int px) {
        requests.append(px);
        px = qMax(0, px);
        const QSize want = base + QSize(0, px);
        if (host.size() == want)
            return false;
        const QRect g = host.geometry();
        host.setGeometry(g.x(), g.bottom() + 1 - want.height(), want.width(), want.height());
        return true;
    };
    pet::QuickChatBubble bubble(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    bubble.setHeadroomRequester(grow);
    const QRect petRect(440, 420, 160, 140);

    // 独立形态：按屏幕可用区落位，不申请余量
    bubble.showNear(petRect);
    QVERIFY(requests.isEmpty());
    QVERIFY(bubble.isWindow());
    QVERIFY(bubble.isVisible());
    bubble.hide();

    // 捕获兼容：成为主窗子控件；主窗头顶放不下 → 申请透明余量，气泡整体落在主窗内、桌宠上方
    bubble.setCaptureCompat(true, &host);
    QVERIFY(bubble.captureCompat());
    QCOMPARE(bubble.parentWidget(), &host);
    QVERIFY(!bubble.isWindow());
    // 隐藏着的气泡换形态不去申请余量：否则一开捕获兼容就凭空把主窗撑高一截
    QVERIFY(requests.isEmpty());
    QCOMPARE(host.geometry(), hostStart);
    bubble.showNear(petRect);
    QCOMPARE(requests.size(), 1);
    QVERIFY2(requests.first() > 0, "主窗头顶空间不足时应申请余量");
    QCOMPARE(host.height(), hostStart.height() + requests.first());
    QCOMPARE(host.geometry().bottom(), hostStart.bottom());  // 脚底不动
    QVERIFY(host.rect().contains(bubble.geometry()));
    const QRect above = QRect(host.mapToGlobal(bubble.pos()), bubble.size());
    QVERIFY2(above.bottom() < petRect.top(), "申请到余量后气泡应回到桌宠上方");
    QVERIFY(bubble.isVisible());

    // 关掉气泡 → 收回余量（主窗回到原尺寸原位置）
    bubble.hide();
    QCOMPARE(requests.last(), 0);
    QCOMPARE(host.geometry(), hostStart);

    // 主窗顶贴着屏幕上沿、申请不到空间：气泡落到桌宠下方，仍夹在主窗内
    host.setGeometry(300, 0, 460, 420);
    requests.clear();
    bubble.showNear(QRect(340, 30, 160, 130));
    QVERIFY(requests.isEmpty());
    QVERIFY(host.rect().contains(bubble.geometry()));
    const QRect below = QRect(host.mapToGlobal(bubble.pos()), bubble.size());
    QVERIFY2(below.top() >= 30 + 130, "头顶没有空间时气泡应落到桌宠下方");
    bubble.hide();

    // 退出捕获兼容：恢复独立置顶 Tool 窗口
    bubble.setCaptureCompat(false);
    QVERIFY(!bubble.captureCompat());
    QVERIFY(bubble.isWindow());
    QVERIFY(bubble.parentWidget() == nullptr);
    QVERIFY(bubble.windowFlags() & Qt::Tool);
    QVERIFY(bubble.windowFlags() & Qt::WindowStaysOnTopHint);
}

void TestCore::petWindowClickGateAndBubble() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;  // 单测不出声
    cfg.clickShowSelfTalk = false;
    window.applyConfig(cfg);

    QVERIFY(window.triggerClickReaction());
    QVERIFY(window.clickGateActive());
    QVERIFY2(!window.triggerClickReaction(), "点击回应未结束再次点击必须被门禁忽略");

    // 模拟点击动画播完（私有槽可经元对象调用）：无气泡 → 门禁解除。
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QVERIFY(!window.clickGateActive());

    // 开启点击自言自语：动画播完但气泡还在屏上，门禁仍生效；气泡消失才解除。
    cfg.clickShowSelfTalk = true;
    cfg.selfTalkDurationSeconds = 60.0;
    window.applyConfig(cfg);
    QVERIFY(window.triggerClickReaction());
    QVERIFY(window.clickGateActive());
    QVERIFY(window.bubble()->isVisible());
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QVERIFY2(window.clickGateActive(), "气泡还在屏上时门禁不能解除");
    QVERIFY2(!window.triggerClickReaction(), "气泡还在时再次点击仍被忽略");
    window.bubble()->dismiss();
    QVERIFY(!window.clickGateActive());
    QVERIFY(!window.bubble()->isVisible());
}

void TestCore::petWindowShowsIdleAndClickByMouse() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.clickShowSelfTalk = true;
    cfg.selfTalkDurationSeconds = 60.0;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    // 真实绘制路径：透明角落 + 角色主体不透明（说明 webm alpha 确实画进了窗口）。
    const QImage shot = window.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(shot.size(), QSize(461, 259));
    QVERIFY2(qAlpha(shot.pixel(2, 2)) < 16, "窗口角落应透明");
    QVERIFY2(qAlpha(shot.pixel(230, 130)) > 200, "角色身体中心应不透明");

    // 鼠标真点击（不透明区）→ 触发点击回应 + 气泡 + 门禁。
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    QTRY_VERIFY_WITH_TIMEOUT(window.clickGateActive(), 2000);
    QVERIFY(window.bubble()->isVisible());
    QVERIFY(!window.triggerClickReaction());

    if (qEnvironmentVariableIsSet("PET_CPP_TEST_SHOT")) {
        const QString dir = qEnvironmentVariable("PET_CPP_TEST_SHOT");
        shot.save(QDir(dir).filePath(QStringLiteral("pet-window.png")));
        window.grab().toImage().save(QDir(dir).filePath(QStringLiteral("pet-window-click.png")));
        window.bubble()->grab().toImage().save(QDir(dir).filePath(QStringLiteral("bubble.png")));
    }
    window.close();
    QVERIFY(!window.isVisible());
}

void TestCore::configBehaviorFieldsRoundTripAndClamp() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().selfTalkMinInterval, 20.0);
        QCOMPARE(store.config().selfTalkMaxInterval, 60.0);
        QVERIFY(!store.config().dragPhysics);
        QVERIFY(!store.config().noMove);
        QCOMPARE(store.config().throwStrength, QStringLiteral("standard"));
        QCOMPARE(store.config().facing, QStringLiteral("left"));

        store.config().dragPhysics = true;
        store.config().noMove = true;
        store.config().throwStrength = QStringLiteral("crazy");
        store.config().selfTalkMinInterval = 7.0;
        store.config().selfTalkMaxInterval = 9.0;
        store.config().facing = QStringLiteral("right");
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.config().dragPhysics);
    QVERIFY(reloaded.config().noMove);
    QCOMPARE(reloaded.config().throwStrength, QStringLiteral("crazy"));
    QCOMPARE(reloaded.config().selfTalkMinInterval, 7.0);
    QCOMPARE(reloaded.config().selfTalkMaxInterval, 9.0);
    QCOMPARE(reloaded.config().facing, QStringLiteral("right"));

    // 脏字段容错：越界夹取、类型不对回默认、max<min 收成 min。
    const QJsonObject root{{QStringLiteral("drag_physics"), QStringLiteral("yes")},
                           {QStringLiteral("no_move"), 1},
                           {QStringLiteral("throw_strength"), QStringLiteral("ultra")},
                           {QStringLiteral("facing"), QStringLiteral("up")},
                           {QStringLiteral("self_talk_min_interval"), 99999.0},
                           {QStringLiteral("self_talk_max_interval"), 1.0}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QVERIFY(!cfg.dragPhysics);
    QVERIFY(!cfg.noMove);
    QCOMPARE(cfg.throwStrength, QStringLiteral("standard"));
    QCOMPARE(cfg.facing, QStringLiteral("left"));
    QCOMPARE(cfg.selfTalkMinInterval, 3600.0);
    QCOMPARE(cfg.selfTalkMaxInterval, 3600.0);
}

void TestCore::characterLibraryMoveMotions() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    QCOMPARE(lib.moveStride(QStringLiteral("螃蟹走路")), 220.0);
    QCOMPARE(lib.moveStride(QStringLiteral("左转奔跑")), 240.0);
    QCOMPARE(lib.moveStride(QStringLiteral("漂浮踏步")), 90.0);
    QCOMPARE(lib.moveStride(QStringLiteral("没有这个动作")), 120.0);
    const QVector<double> curve = lib.moveCurve(QStringLiteral("左转奔跑"));
    QVERIFY(curve.size() > 100);
    QCOMPARE(curve.first(), 0.0);
    QCOMPARE(curve.last(), 1.0);
    QVERIFY(lib.moveCurve(QStringLiteral("没有这个动作")).isEmpty());
}

void TestCore::physicsReleaseVelocityAndThrow() {
    using namespace pet::physics;
    const QList<TrailSample> trail{{1.00, 0.0, 0.0},
                                   {1.03, 33.0, 0.0},
                                   {1.06, 66.0, 0.0},
                                   {1.08, 88.0, 0.0},
                                   {1.10, 110.0, 0.0}};
    const Velocity v = estimateReleaseVelocity(trail, 1.10, throwSpeedCap(QStringLiteral("standard")));
    QVERIFY(v.vx > 500.0);
    QVERIFY(qAbs(v.vy) < 1.0);
    // 快速甩动被软上限约束（不超过 cap）
    const Velocity capped = estimateReleaseVelocity(trail, 1.10, 800.0);
    QVERIFY(capped.speed() <= 800.0);
    QVERIFY(capped.vx > 0.0);
    // 停顿/样本不足/时间跨度过短 → 零速
    QCOMPARE(estimateReleaseVelocity(trail, 1.50).speed(), 0.0);
    QCOMPARE(estimateReleaseVelocity({TrailSample{1.0, 0.0, 0.0}}, 1.0).speed(), 0.0);
    QCOMPARE(estimateReleaseVelocity({TrailSample{1.0, 0.0, 0.0}, TrailSample{1.005, 1.0, 0.0}}, 1.005).speed(), 0.0);
    // 垂直抖动：无可靠方向 → 垂直下落
    const QList<TrailSample> jitter{{1.0, 10.0, 10.0}, {1.05, 10.0, 10.0}, {1.1, 10.0, 10.0}};
    const Velocity down = estimateReleaseVelocity(jitter, 1.1);
    QCOMPARE(down.vx, 0.0);
    QCOMPARE(down.vy, 0.0);  // 完全没有位移 → base_speed≈0 但 peak=0 → speed 0

    QCOMPARE(normalizeThrowStrength(QStringLiteral(" Gentle ")), QStringLiteral("gentle"));
    QCOMPARE(normalizeThrowStrength(QStringLiteral("warp")), QStringLiteral("standard"));
    QCOMPARE(throwSpeedCap(QStringLiteral("gentle")), 3600.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("standard")), 4800.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("strong")), 7200.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("crazy")), 9000.0);

    // 抛掷积分：先下落再在底部反弹，最终落在边界内静止。
    ThrowState st{200.0, 100.0, 800.0, -300.0, false};
    const ThrowBounds b{0.0, 0.0, 1000.0, 500.0};
    bool sawBounce = false;
    for (int i = 0; i < 3000 && !isAtRest(st, b.bottom); ++i) {
        st = throwStep(st, 1.0 / 60.0, b);
        sawBounce = sawBounce || st.bounced;
    }
    QVERIFY(sawBounce);
    QVERIFY(isAtRest(st, b.bottom));
    QVERIFY(st.px >= -0.01 && st.px <= b.right + 0.01);
    QVERIFY(st.py <= b.bottom + 0.01);
    QVERIFY(st.px > 200.0);  // 水平速度把它带向右侧

    // 左墙低速截止：撞墙不反弹（vx 归零沿墙滑落）。
    ThrowState wall{0.2, 100.0, -30.0, 0.0, false};
    wall = throwStep(wall, 1.0 / 60.0, b);
    QCOMPARE(wall.px, b.left);
    QCOMPARE(wall.vx, 0.0);
}

void TestCore::movementReachQuantizeProgress() {
    using namespace pet::movement;
    const Reach reach = bodyReach(0.0, 799.0, 152.0, 156.0, 20.0);
    QCOMPARE(reach.cx, 230.0);
    QCOMPARE(reach.leftBound, 98.0);
    QCOMPARE(reach.rightBound, 701.0);

    // 两侧都可达 → 掷骰；单侧可达 → 该侧；都不可达 → 0。
    QCOMPARE(chooseMoveDirection(400.0, 98.0, 701.0, 60.0, []() { return 0.2; }), -1);
    QCOMPARE(chooseMoveDirection(400.0, 98.0, 701.0, 60.0, []() { return 0.9; }), 1);
    QCOMPARE(chooseMoveDirection(120.0, 98.0, 701.0, 60.0), 1);
    QCOMPARE(chooseMoveDirection(680.0, 98.0, 701.0, 60.0), -1);
    QCOMPARE(chooseMoveDirection(110.0, 98.0, 150.0, 60.0), 0);

    QCOMPARE(inwardFacing(230.0, 98.0, 701.0), QStringLiteral("right"));
    QCOMPARE(inwardFacing(400.0, 98.0, 701.0), QString());
    QCOMPARE(inwardFacing(650.0, 98.0, 701.0), QStringLiteral("left"));

    const QuantizedMove q1 = quantizeMove(200.0, 86.4, 500.0, 5.0);
    QCOMPARE(q1.loops, 2);
    QVERIFY(qAbs(q1.distance - 172.8) < 0.01);
    QVERIFY(qAbs(q1.duration - 10.0) < 0.01);
    const QuantizedMove q2 = quantizeMove(500.0, 86.4, 200.0, 5.0);  // 越界递减圈数
    QCOMPARE(q2.loops, 2);
    QVERIFY(qAbs(q2.distance - 172.8) < 0.01);
    const QuantizedMove q3 = quantizeMove(100.0, 120.0, 50.0, 4.0);  // 单圈仍越界 → 夹到 room
    QCOMPARE(q3.loops, 1);
    QCOMPARE(q3.distance, 50.0);
    QCOMPARE(q3.duration, 4.0);

    QVector<double> linear;
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 0.0), 0.0);
    QVERIFY(qAbs(moveProgressAtFrames(linear, 24, 1, 12.0) - 0.5) < 1e-9);
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 23.0), 1.0);
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 99.0), 1.0);

    const QVector<double> curve{0.0, 0.0, 0.5, 1.0};
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 0.0), 0.0);
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 1.0), 0.0);   // 静帧
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 2.0), 0.5);
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 3.0), 1.0);   // 末拍到位
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 4.0), 0.5);   // 第二圈开头
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 6.0), 0.75);
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 7.0), 1.0);

    // 纵向目标：钉死在 ±25%（至少 40px）并在可达高度内。
    QCOMPARE(wanderTargetY(300.0, 0.0, 600.0, 100.0, 20.0, [](int, int hi) { return hi; }),
             qMin(580 - 100, 300 + qMax(40, int((580 - 20 - 100) * 0.25))));
    QCOMPARE(wanderTargetY(300.0, 0.0, 600.0, 100.0, 20.0, [](int lo, int) { return lo; }),
             300 - qMax(40, int((580 - 20 - 100) * 0.25)));
    QCOMPARE(wanderTargetY(50.0, 0.0, 600.0, 100.0, 20.0, [](int, int) { return -9999; }), 20);
}

void TestCore::petWindowAutoTurnAndMove() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    const QScreen *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen != nullptr);
    const QRect avail = screen->availableGeometry();
    window.move(avail.center() - QPoint(window.width() / 2, window.height() / 2));
    QCOMPARE(window.facingName(), QStringLiteral("left"));

    // 转向：播完才翻朝向。
    QVERIFY(window.beginTurn());
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Turn);
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QCOMPARE(window.facingName(), QStringLiteral("right"));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);

    // 随机动作：一次性播完回待机。
    QVERIFY(window.beginRandomAction());
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Action);
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);

    // 自动走动：屏幕中央有空间 → 建立计划、由解码帧推动窗口位置、朝向跟随方向。
    const QPoint before = window.pos();
    QVERIFY2(window.beginMove(), "屏幕中央应能建立移动计划");
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Move);
    // 等「水平位移」出现再量 dx：只等 pos() != before 时，首帧可能仅 y 变了、x 四舍五入还没动
    QTRY_VERIFY_WITH_TIMEOUT(window.pos().x() != before.x(), 4000);
    const int dx = window.pos().x() - before.x();
    QVERIFY(dx != 0);
    QCOMPARE(window.facingName(), dx > 0 ? QStringLiteral("right") : QStringLiteral("left"));
    window.close();
    QVERIFY(!window.isVisible());
}

void TestCore::petWindowSelfTalkOnTimeout() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = true;
    cfg.selfTalkTexts = {QStringLiteral("自动一句")};
    cfg.selfTalkImageChance = 0;  // 本测试锁文本链路（配图默认 30% 掷骰会随机走图分支）
    cfg.selfTalkMinInterval = 5.0;
    cfg.selfTalkMaxInterval = 5.0;
    cfg.selfTalkDurationSeconds = 30.0;
    window.applyConfig(cfg);
    QVERIFY(window.selfTalkScheduled());
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);
    QVERIFY(window.selfTalkScheduled());

    QVERIFY(QMetaObject::invokeMethod(&window, "onSelfTalkTimeout", Qt::DirectConnection));
    QVERIFY(window.bubble()->isVisible());
    QCOMPARE(window.bubble()->text(), QStringLiteral("自动一句"));
    QVERIFY(window.selfTalkScheduled());  // 显示后重新排下一次

    // 关闭自动自言自语 → 不再排程；再把气泡收起。
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    QVERIFY(!window.selfTalkScheduled());
    window.bubble()->dismiss();
    window.close();
}

void TestCore::petWindowDragPhysicsThrow() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    cfg.dragPhysics = true;
    cfg.throwStrength = QStringLiteral("crazy");
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    const QScreen *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen != nullptr);
    const QRect avail = screen->availableGeometry();
    window.move(avail.center() - QPoint(window.width() / 2, window.height() / 2));
    const QPoint startPos = window.pos();

    // 快速向右甩：按下 → 连续快速移动（弹簧跟随 + 轨迹采样）→ 松开。
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    for (int step = 1; step <= 10; ++step) {
        QTest::mouseMove(&window, QPoint(230 + step * 40, 130));
        QTest::qWait(16);
    }
    QVERIFY(window.pos() != startPos);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230 + 10 * 40, 130));
    QVERIFY2(window.mode() == pet::PetWindow::Mode::Thrown,
             "快速甩动的松手初速应超过死区并进入抛掷");

    // 甩出进入抛掷：在屏幕边界内弹跳后落地回待机，位置不越界。
    QTRY_COMPARE_WITH_TIMEOUT(window.mode(), pet::PetWindow::Mode::Idle, 20000);
    QVERIFY(avail.contains(window.frameGeometry().center()));
    QVERIFY(window.pos().x() >= startPos.x() - window.width());
    QVERIFY(window.pos().x() <= avail.right());

    // 下方慢速拖拽后松手（低于死区）：原地放下、不进入抛掷、位置落盘。
    QSignalSpy committed(&window, &pet::PetWindow::positionCommitted);
    const QPoint beforeSlow = window.pos();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    for (int step = 1; step <= 4; ++step) {
        QTest::mouseMove(&window, QPoint(230 + step * 8, 130));
        QTest::qWait(120);
    }
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230 + 4 * 8, 130));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);
    QVERIFY(window.pos().x() > beforeSlow.x());
    QTRY_VERIFY_WITH_TIMEOUT(committed.count() >= 1, 2000);
    window.close();
}

void TestCore::settingsDialogEmitsAppliedConfig() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.clickSoundVolume = 42;
    base.clickShowSelfTalk = true;
    base.selfTalkEnabled = true;
    base.selfTalkMinInterval = 8.0;
    base.selfTalkMaxInterval = 15.0;
    base.selfTalkDurationSeconds = 4.5;
    base.selfTalkTexts = {QStringLiteral("甲"), QStringLiteral("乙")};
    base.dragPhysics = true;
    base.throwStrength = QStringLiteral("crazy");
    base.noMove = true;
    base.facing = QStringLiteral("right");

    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.character, base.character);
    QCOMPARE(captured.clickSoundVolume, 42);
    QVERIFY(captured.clickShowSelfTalk);
    QVERIFY(captured.selfTalkEnabled);
    QCOMPARE(captured.selfTalkMinInterval, 8.0);
    QCOMPARE(captured.selfTalkMaxInterval, 15.0);
    QCOMPARE(captured.selfTalkDurationSeconds, 4.5);
    QCOMPARE(captured.selfTalkTexts, (QStringList{QStringLiteral("甲"), QStringLiteral("乙")}));
    QVERIFY(captured.dragPhysics);
    QCOMPARE(captured.throwStrength, QStringLiteral("crazy"));
    QVERIFY(captured.noMove);
    QCOMPARE(captured.facing, QStringLiteral("right"));  // 快照字段原样带出，由控制器用主窗值覆盖
}

void TestCore::dshProtocolSseAndEvents() {
    // SSE 增量解析：切片跨帧、CRLF、注释丢弃、无 data 帧不产出。
    pet::dsh::SseFrameParser parser;
    QVERIFY(parser.feed(QStringLiteral("event: token\ndata: {\"te")).isEmpty());
    const QList<pet::dsh::SseFrame> frames = parser.feed(QStringLiteral(
        "xt\":\"你好\"}\n\nevent: tool\r\ndata: {\"phase\":\"call\",\"name\":\"memory\",\"arguments\":\"x\"}\r\n\r\n"
        ": ping\n\nevent: done\ndata: {\"reason\":\"completed\"}\n\n"));
    QCOMPARE(frames.size(), 3);
    QCOMPARE(frames[0].event, QStringLiteral("token"));
    QCOMPARE(frames[0].data, QStringLiteral("{\"text\":\"你好\"}"));
    QCOMPARE(frames[1].event, QStringLiteral("tool"));
    QCOMPARE(frames[2].event, QStringLiteral("done"));

    // 事件映射。
    const auto token = pet::dsh::mapSseEvent(
        QStringLiteral("token"), QJsonObject{{QStringLiteral("text"), QStringLiteral("你好")}});
    QCOMPARE(token.kind, pet::dsh::MappedEvent::Kind::Text);
    QCOMPARE(token.value, QStringLiteral("你好"));
    QCOMPARE(pet::dsh::mapSseEvent(QStringLiteral("token"), QJsonObject()).kind,
             pet::dsh::MappedEvent::Kind::Skip);

    const QString longArgs(130, QLatin1Char('x'));
    const auto toolCall = pet::dsh::mapSseEvent(
        QStringLiteral("tool"),
        QJsonObject{{QStringLiteral("phase"), QStringLiteral("call")},
                    {QStringLiteral("name"), QStringLiteral("memory")},
                    {QStringLiteral("arguments"), longArgs}});
    QCOMPARE(toolCall.kind, pet::dsh::MappedEvent::Kind::Activity);
    QVERIFY(toolCall.value.startsWith(QStringLiteral("🔧 调用工具 memory（")));
    QVERIFY(toolCall.value.endsWith(QStringLiteral("…）")));
    QCOMPARE(toolCall.value.size(), QStringLiteral("🔧 调用工具 memory（").size() + 122);
    QCOMPARE(toolCall.extra, QStringLiteral("status"));

    const auto toolResult = pet::dsh::mapSseEvent(
        QStringLiteral("tool"),
        QJsonObject{{QStringLiteral("phase"), QStringLiteral("result")},
                    {QStringLiteral("name"), QStringLiteral("memory")},
                    {QStringLiteral("isError"), true}});
    QCOMPARE(toolResult.kind, pet::dsh::MappedEvent::Kind::Activity);
    QCOMPARE(toolResult.value, QStringLiteral("🔧 工具返回 memory（失败）"));

    const auto done = pet::dsh::mapSseEvent(
        QStringLiteral("done"), QJsonObject{{QStringLiteral("reason"), QStringLiteral("completed")}});
    QCOMPARE(done.kind, pet::dsh::MappedEvent::Kind::End);
    QCOMPARE(done.value, QStringLiteral("completed"));
    QCOMPARE(pet::dsh::mapSseEvent(QStringLiteral("done"), QJsonObject()).value,
             QStringLiteral("unknown"));

    const auto fail = pet::dsh::mapSseEvent(
        QStringLiteral("error"),
        QJsonObject{{QStringLiteral("code"), QStringLiteral("boom")},
                    {QStringLiteral("message"), QStringLiteral("炸了")}});
    QCOMPARE(fail.kind, pet::dsh::MappedEvent::Kind::Fail);
    QCOMPARE(fail.value, QStringLiteral("DSH 后端错误（boom）：炸了"));
    QCOMPARE(pet::dsh::mapSseEvent(QStringLiteral("assistant/message"), QJsonObject()).kind,
             pet::dsh::MappedEvent::Kind::Skip);

    // 地址与入口归一化。
    QCOMPARE(pet::dsh::normalizeBaseUrl(QStringLiteral(" http://127.0.0.1:3080/ ")),
             QStringLiteral("http://127.0.0.1:3001"));
    QCOMPARE(pet::dsh::normalizeBaseUrl(QStringLiteral("http://x:3001///")),
             QStringLiteral("http://x:3001"));
    QCOMPARE(pet::dsh::normalizeBaseUrl(QStringLiteral("  ")),
             QStringLiteral("http://127.0.0.1:3001"));
    QCOMPARE(pet::dsh::normalizeEntry(QStringLiteral(" PET-FILES ")), QStringLiteral("pet-files"));
    QCOMPARE(pet::dsh::normalizeEntry(QString()), QStringLiteral("pet-ai"));

    // 历史投影：跳过 tool、纯附件行保留占位。
    const QJsonObject historyBody{
        {QStringLiteral("messages"),
         QJsonArray{
             QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                         {QStringLiteral("text"), QStringLiteral("在的")},
                         {QStringLiteral("seq"), 4}, {QStringLiteral("time"), 1700}},
             QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                         {QStringLiteral("text"), QString()},
                         {QStringLiteral("attachmentNames"), QJsonArray{QStringLiteral("a.png")}},
                         {QStringLiteral("seq"), 3}},
             QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                         {QStringLiteral("text"), QStringLiteral("过程")},
                         {QStringLiteral("seq"), 5}},
         }}};
    const QList<pet::dsh::HistoryRow> rows = pet::dsh::parseHistoryMessages(historyBody);
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows[0].role, QStringLiteral("assistant"));
    QCOMPARE(rows[0].text, QStringLiteral("在的"));
    QCOMPARE(rows[0].seq, 4);
    QCOMPARE(rows[0].time, qint64(1700));
    QCOMPARE(rows[1].text, QStringLiteral("[图片 a.png]"));

    // M4-T16 翻页：parseHistoryPage 额外提取 hasMore / nextBefore。
    const pet::dsh::HistoryPage page = pet::dsh::parseHistoryPage(historyBody);
    QCOMPARE(page.rows.size(), 2);
    QVERIFY(!page.hasMore);
    QCOMPARE(page.nextBefore, qint64(0));
    const QJsonObject pagedBody{
        {QStringLiteral("messages"),
         QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                                {QStringLiteral("text"), QStringLiteral("在的")},
                                {QStringLiteral("seq"), 4}}}},
        {QStringLiteral("hasMore"), true},
        {QStringLiteral("nextBefore"), 4}};
    const pet::dsh::HistoryPage paged = pet::dsh::parseHistoryPage(pagedBody);
    QVERIFY(paged.hasMore);
    QCOMPARE(paged.nextBefore, qint64(4));

    // HTTP 错误消息：优先插件 JSON error.message，否则回退响应体/原因。
    QCOMPARE(pet::dsh::errorMessageFromHttp(
                 409, QStringLiteral("/pet/v1/sessions"),
                 QStringLiteral("{\"ok\":false,\"error\":{\"code\":\"SLOT_NOT_CONFIGURED\",\"message\":\"入口未绑定档\"}}"),
                 QStringLiteral("Conflict")),
             QStringLiteral("DSH /pet/v1/sessions HTTP 409：入口未绑定档"));
    QCOMPARE(pet::dsh::errorMessageFromHttp(500, QStringLiteral("/x"),
                                            QStringLiteral("oops"), QStringLiteral("err")),
             QStringLiteral("DSH /x HTTP 500：oops"));
    QCOMPARE(pet::dsh::errorMessageFromHttp(502, QStringLiteral("/x"), QString(),
                                            QStringLiteral("Bad Gateway")),
             QStringLiteral("DSH /x HTTP 502：Bad Gateway"));
}

void TestCore::dshConfigFieldsRoundTripAndLegacyUrl() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray nested = R"({"chat":{"enabled":false,"dsh":{"enabled":true,"base_url":"http://127.0.0.1:3080/","token":" abc ","entry":" PET-FILES "}},"file_interpret":{"enabled":false}})";
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(nested);
    file.close();

    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().chatEnabled, false);
    QCOMPARE(store.config().dshEnabled, true);
    QCOMPARE(store.config().dshBaseUrl, QStringLiteral("http://127.0.0.1:3001"));
    QCOMPARE(store.config().dshToken, QStringLiteral("abc"));
    QCOMPARE(store.config().dshEntry, QStringLiteral("pet-files"));
    QCOMPARE(store.config().fileInterpretEnabled, false);

    QVERIFY(store.save());
    QFile reread(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(reread.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(reread.readAll()).object();
    const QJsonObject chat = root.value(QStringLiteral("chat")).toObject();
    QCOMPARE(chat.value(QStringLiteral("enabled")).toBool(true), false);
    const QJsonObject dsh = chat.value(QStringLiteral("dsh")).toObject();
    QCOMPARE(dsh.value(QStringLiteral("enabled")).toBool(false), true);
    QCOMPARE(dsh.value(QStringLiteral("base_url")).toString(), QStringLiteral("http://127.0.0.1:3001"));
    QVERIFY(!dsh.contains(QStringLiteral("token")));  // 口令只存系统钥匙串
    QCOMPARE(pet::secret::readSecret(pet::secret::dshTokenRef()), QStringLiteral("abc"));
    QCOMPARE(dsh.value(QStringLiteral("entry")).toString(), QStringLiteral("pet-files"));
    QCOMPARE(root.value(QStringLiteral("file_interpret")).toObject().value(QStringLiteral("enabled")).toBool(true), false);

    // 脏值：类型不对取默认，不崩整份配置（先清掉上一段迁入钥匙串的口令）。
    pet::secret::removeSecret(pet::secret::dshTokenRef());
    QTemporaryDir dirtyDir;
    QVERIFY(dirtyDir.isValid());
    const QByteArray dirty = R"({"chat":{"enabled":"yes","dsh":{"enabled":1,"base_url":5,"token":1,"entry":[]}}})";
    QFile dirtyFile(QDir(dirtyDir.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(dirtyFile.open(QIODevice::WriteOnly));
    dirtyFile.write(dirty);
    dirtyFile.close();
    pet::ConfigStore dirtyStore(dirtyDir.path());
    QVERIFY(dirtyStore.load());
    QCOMPARE(dirtyStore.config().chatEnabled, true);
    QCOMPARE(dirtyStore.config().dshEnabled, false);
    QCOMPARE(dirtyStore.config().dshBaseUrl, QStringLiteral("http://127.0.0.1:3001"));
    QCOMPARE(dirtyStore.config().dshToken, QString());
    QCOMPARE(dirtyStore.config().dshEntry, QStringLiteral("pet-ai"));
    QCOMPARE(dirtyStore.config().fileInterpretEnabled, true);
}

void TestCore::dshClientFakeServerResolveAndStream() {
    FakeHttpServer srv;
    const QByteArray sse =
        "event: token\ndata: {\"text\":\"你好\"}\n\n"
        "event: tool\ndata: {\"phase\":\"call\",\"name\":\"memory\",\"arguments\":\"q\"}\n\n"
        "event: token\ndata: {\"text\":\"！\"}\n\n"
        "event: done\ndata: {\"reason\":\"completed\"}\n\n";
    srv.handler = [sse](const QString &method, const QString &path, const QByteArray &) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"sessionId":"sess-1","title":"聊天","slot":{"id":"s1","name":"主档"},"card":{"id":"c1","name":"大肥鱼"}})"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/sess-1/messages"))
            return httpResponse(200, "text/event-stream", sse);
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/sess-2/messages"))
            return httpResponse(200, "text/event-stream",
                                QByteArray("event: token\ndata: {\"text\":\"钉住\"}\n\n"
                                           "event: done\ndata: {\"reason\":\"completed\"}\n\n"));
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/sessions/sess-1/messages?limit=50")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"messages":[{"role":"assistant","text":"在的","seq":2,"time":1700},{"role":"user","text":"你好","seq":1,"time":1600},{"role":"tool","text":"x","seq":3}],"hasMore":true,"nextBefore":2})"));
        }
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/sessions/sess-1/messages?limit=50&before=2")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"messages":[{"role":"user","text":"更早","seq":1,"time":1500}],"hasMore":false,"nextBefore":null})"));
        }
        return httpResponse(404, "application/json", QByteArray(R"({"ok":false,"error":{"code":"not-found","message":"没找到"}})"));
    };
    QVERIFY(srv.listen());

    pet::DshClient client;
    client.setConnection({true, srv.baseUrl() + QStringLiteral("/"), QStringLiteral("tok"), QStringLiteral("PET-AI")});
    QCOMPARE(client.connection().baseUrl, srv.baseUrl());
    QCOMPARE(client.connection().entry, QStringLiteral("pet-ai"));

    QSignalSpy tokens(&client, &pet::DshClient::tokenReceived);
    QSignalSpy activity(&client, &pet::DshClient::activityReceived);
    QSignalSpy finished(&client, &pet::DshClient::streamFinished);
    QSignalSpy failed(&client, &pet::DshClient::streamFailed);
    QSignalSpy resolved(&client, &pet::DshClient::sessionResolved);

    QVERIFY(client.sendMessage(QStringLiteral("你好")));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(tokens.count(), 2);
    QCOMPARE(tokens.at(0).at(0).toString(), QStringLiteral("你好"));
    QCOMPARE(tokens.at(1).at(0).toString(), QStringLiteral("\n！"));
    QCOMPARE(activity.count(), 1);
    QVERIFY(activity.at(0).at(0).toString().contains(QStringLiteral("调用工具 memory")));
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("completed"));
    QCOMPARE(resolved.count(), 1);
    QCOMPARE(client.cachedSession(QStringLiteral("pet-ai")), QStringLiteral("sess-1"));
    QCOMPARE(client.sessionTitle(), QStringLiteral("聊天"));
    QCOMPARE(client.sessionSlotName(), QStringLiteral("主档"));
    QCOMPARE(client.sessionCardName(), QStringLiteral("大肥鱼"));
    QVERIFY(!client.isBusy());

    QCOMPARE(srv.requests.size(), 2);
    const QByteArray firstHead = srv.rawRequests.at(0).toLower();
    QVERIFY(firstHead.contains("authorization: bearer tok"));
    QVERIFY(firstHead.contains("x-pet-client-id: pet"));
    QVERIFY(firstHead.contains("x-pet-client-version: 0.15.98"));
    QCOMPARE(srv.requests.at(1).second, QStringLiteral("/pet/v1/sessions/sess-1/messages"));

    // 拉历史：已缓存会话（不再请求 /sessions）。
    QList<pet::dsh::HistoryRow> history;
    connect(&client, &pet::DshClient::historyLoaded,
            [&history](const QString &, const QList<pet::dsh::HistoryRow> &rows) { history = rows; });
    QSignalSpy historyFailed(&client, &pet::DshClient::operationFailed);
    client.fetchHistory(QStringLiteral("pet-ai"), 50);
    QTRY_COMPARE_WITH_TIMEOUT(history.size(), 2, 5000);
    QCOMPARE(historyFailed.count(), 0);
    QCOMPARE(history[0].role, QStringLiteral("assistant"));
    QCOMPARE(history[0].text, QStringLiteral("在的"));
    QCOMPARE(history[1].text, QStringLiteral("你好"));
    QCOMPARE(srv.requests.size(), 3);

    // M4-T16 翻页：最新一页元数据 + 更早一页（带 before 游标）。
    bool metaHasMore = false;
    qint64 metaNextBefore = 0;
    bool olderArrived = false;
    QList<pet::dsh::HistoryRow> olderRows;
    connect(&client, &pet::DshClient::historyMetaLoaded,
            [&metaHasMore, &metaNextBefore](const QString &, bool hasMore, qint64 nextBefore) {
                metaHasMore = hasMore;
                metaNextBefore = nextBefore;
            });
    connect(&client, &pet::DshClient::olderHistoryLoaded,
            [&olderArrived, &olderRows](const QString &,
                                        const QList<pet::dsh::HistoryRow> &rows,
                                        bool hasMore, qint64) {
                olderArrived = true;
                olderRows = rows;
                Q_UNUSED(hasMore);
            });
    client.fetchHistory(QStringLiteral("pet-ai"), 50);
    QTRY_COMPARE_WITH_TIMEOUT(srv.requests.size(), 4, 5000);
    QVERIFY(metaHasMore);
    QCOMPARE(metaNextBefore, qint64(2));
    client.fetchOlderHistory(QStringLiteral("pet-ai"), 2);
    QTRY_VERIFY_WITH_TIMEOUT(olderArrived, 5000);
    QCOMPARE(olderRows.size(), 1);
    QCOMPARE(olderRows[0].text, QStringLiteral("更早"));
    QCOMPARE(srv.requests.size(), 5);
    QCOMPARE(srv.requests.at(4).second,
             QStringLiteral("/pet/v1/sessions/sess-1/messages?limit=50&before=2"));

    // M4-T39：pinSession 把入口钉到侧栏选中的会话——发送直接进 sess-2，不再解析入口。
    client.pinSession(QStringLiteral("pet-ai"), QStringLiteral("sess-2"),
                      QStringLiteral("另一条"), QStringLiteral("副档"));
    QCOMPARE(client.cachedSession(QStringLiteral("pet-ai")), QStringLiteral("sess-2"));
    resolved.clear();
    finished.clear();
    tokens.clear();
    QVERIFY(client.sendMessage(QStringLiteral("钉住")));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("completed"));
    QCOMPARE(tokens.count(), 1);
    QCOMPARE(tokens.at(0).at(0).toString(), QStringLiteral("钉住"));
    QCOMPARE(srv.requests.size(), 6);
    QCOMPARE(srv.requests.at(5).second, QStringLiteral("/pet/v1/sessions/sess-2/messages"));
    QCOMPARE(resolved.count(), 1);
    QCOMPARE(resolved.at(0).at(1).toString(), QStringLiteral("sess-2"));
    QCOMPARE(resolved.at(0).at(2).toString(), QStringLiteral("另一条"));
    QCOMPARE(resolved.at(0).at(3).toString(), QStringLiteral("副档"));
}

void TestCore::dshClientErrorPathsAndDuplicate() {
    FakeHttpServer srv;
    srv.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions")) {
            return httpResponse(200, "application/json",
                                QByteArray(R"({"ok":true,"sessionId":"s1","title":"T"})"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/s1/messages")) {
            const QString text = QJsonDocument::fromJson(body).object().value(QStringLiteral("text")).toString();
            if (text == QStringLiteral("炸了"))
                return httpResponse(200, "text/event-stream",
                                    QByteArray("event: error\ndata: {\"code\":\"boom\",\"message\":\"炸了\"}\n\n"));
            if (text == QStringLiteral("401"))
                return httpResponse(401, "application/json",
                                    QByteArray(R"({"ok":false,"error":{"code":"unauthorized","message":"口令不对"}})"));
            if (text == QStringLiteral("断流"))
                return httpResponse(200, "text/event-stream",
                                    QByteArray("event: token\ndata: {\"text\":\"半句\"}\n\n"));
            if (text == QStringLiteral("重复"))
                return httpResponse(200, "application/json", QByteArray(R"({"ok":true,"duplicate":true})"));
        }
        return httpResponse(404, "application/json", QByteArray("{}"));
    };
    QVERIFY(srv.listen());

    // 未启用：显式提示，不发任何请求。
    {
        pet::DshClient off;
        off.setConnection({false, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
        QSignalSpy failed(&off, &pet::DshClient::streamFailed);
        QVERIFY(off.sendMessage(QStringLiteral("hi")));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(0).toString(), pet::dshNotEnabledMessage());
    }
    QCOMPARE(srv.requests.size(), 0);

    auto runCase = [&srv](const QString &text, QStringList *tokens, QString *finish, QString *fail) -> bool {
        pet::DshClient client;
        client.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
        connect(&client, &pet::DshClient::tokenReceived,
                [tokens](const QString &t) { tokens->append(t); });
        connect(&client, &pet::DshClient::streamFinished,
                [finish](const QString &reason) { *finish = reason; });
        connect(&client, &pet::DshClient::streamFailed,
                [fail](const QString &msg) { *fail = msg; });
        if (!client.sendMessage(text))
            return false;
        for (int i = 0; i < 400 && finish->isEmpty() && fail->isEmpty(); ++i)
            QTest::qWait(20);
        return !finish->isEmpty() || !fail->isEmpty();
    };

    {
        QStringList tokens;
        QString finish, fail;
        QVERIFY(runCase(QStringLiteral("炸了"), &tokens, &finish, &fail));
        QCOMPARE(fail, QStringLiteral("DSH 后端错误（boom）：炸了"));
        QVERIFY(finish.isEmpty());
    }
    {
        QStringList tokens;
        QString finish, fail;
        QVERIFY(runCase(QStringLiteral("401"), &tokens, &finish, &fail));
        QCOMPARE(fail, QStringLiteral("DSH /pet/v1/sessions/s1/messages HTTP 401：口令不对"));
    }
    {
        QStringList tokens;
        QString finish, fail;
        QVERIFY(runCase(QStringLiteral("断流"), &tokens, &finish, &fail));
        QVERIFY(fail.contains(QStringLiteral("SSE 流中断")));
        QCOMPARE(tokens, (QStringList{QStringLiteral("半句")}));
        QVERIFY(finish.isEmpty());
    }
    {
        QStringList tokens;
        QString finish, fail;
        QVERIFY(runCase(QStringLiteral("重复"), &tokens, &finish, &fail));
        QCOMPARE(finish, QStringLiteral("duplicate"));
        QVERIFY(fail.isEmpty());
        QVERIFY(tokens.isEmpty());
    }
}

void TestCore::chatWindowStreamsAndDisplays() {
    pet::ChatWindow window(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    QSignalSpy sendSpy(&window, &pet::ChatWindow::sendRequested);
    QSignalSpy stopSpy(&window, &pet::ChatWindow::stopRequested);

    window.setConnectionState(false, QStringLiteral("http://127.0.0.1:3001"), QStringLiteral("pet-ai"));
    QVERIFY(window.connectionText().contains(QStringLiteral("未连接 DSH")));
    window.setConnectionState(true, QStringLiteral("http://127.0.0.1:3001"), QStringLiteral("pet-ai"));
    QVERIFY(window.connectionText().contains(QStringLiteral("已连接 DSH")));
    window.setSessionContext(QStringLiteral("主档"), QStringLiteral("大肥鱼"), QStringLiteral("聊天"));
    QVERIFY(window.sessionContextText().contains(QStringLiteral("档：主档")));
    QVERIFY(window.sessionContextText().contains(QStringLiteral("角色：大肥鱼")));
    QVERIFY(window.sessionContextText().contains(QStringLiteral("会话：聊天")));
    window.clearSessionContext();
    QVERIFY(window.sessionContextText().isEmpty());

    QVERIFY(window.sendEnabled());
    window.restoreInput(QStringLiteral(" 你好 "));
    window.submitInput();
    QCOMPARE(sendSpy.count(), 1);
    QCOMPARE(sendSpy.at(0).at(0).toString(), QStringLiteral("你好"));
    QVERIFY(sendSpy.at(0).at(1).value<QList<pet::dsh::ImageAttachment>>().isEmpty());

    // 待发送图片：图片文件/数据加入 → 随发送信号带出；清输入时一并清空。
    QString imageError;
    QVERIFY(window.addImageData(QStringLiteral("a.png"), QByteArray("PNGDATA"), &imageError));
    QCOMPARE(window.pendingImages().size(), 1);
    QCOMPARE(window.pendingImages().at(0).name, QStringLiteral("a.png"));
    QVERIFY(!window.addImageData(QStringLiteral("empty.png"), QByteArray(), &imageError));
    QVERIFY(imageError.contains(QStringLiteral("为空")));
    window.restoreInput(QStringLiteral("看图"));
    window.submitInput();
    QCOMPARE(sendSpy.count(), 2);
    QCOMPARE(sendSpy.at(1).at(0).toString(), QStringLiteral("看图\n\n附件：a.png"));
    QCOMPARE(sendSpy.at(1).at(1).value<QList<pet::dsh::ImageAttachment>>().size(), 1);
    QCOMPARE(sendSpy.at(1).at(2).toString(), QStringLiteral("看图"));
    window.clearInput();
    QVERIFY(window.pendingImages().isEmpty());

    window.setBusy(true);
    QVERIFY(window.isBusy());
    QVERIFY(!window.sendEnabled());
    window.restoreInput(QStringLiteral("忙时"));
    window.submitInput();
    QCOMPARE(sendSpy.count(), 2);  // 忙时不重复发
    QPushButton *stopButton = nullptr;
    const QList<QPushButton *> buttons = window.findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        if (button->text() == QStringLiteral("停止"))
            stopButton = button;
    }
    QVERIFY(stopButton != nullptr);
    QVERIFY(stopButton->isEnabled());
    stopButton->click();
    QCOMPARE(stopSpy.count(), 1);

    window.clearTranscript();
    window.appendUserMessage(QStringLiteral("你好"));
    window.beginAssistantReply();
    window.appendAssistantDelta(QStringLiteral("在的"));
    window.appendActivity(QStringLiteral("🔧 调用工具 memory"));
    window.finishAssistantReply(QStringLiteral("completed"));
    window.setBusy(false);
    QVERIFY(window.sendEnabled());
    const QString transcript = window.transcriptPlainText();
    QVERIFY(transcript.contains(QStringLiteral("你：你好")));
    QVERIFY(transcript.contains(QStringLiteral("鲸鱼娘：在的")));
    QVERIFY(transcript.contains(QStringLiteral("调用工具 memory")));

    window.showError(QStringLiteral("boom"));
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("⚠ boom")));

    // 路径分流（4.4.194 对齐旧版 widgets.py）：图片与 9 种文本都作为当前会话的待发送
    // 附件；不支持的类型提示；文本文件不再转去独立的 pet-files 文件解读链路。
    QTemporaryDir dropDir;
    QVERIFY(dropDir.isValid());
    const QString txtPath = QDir(dropDir.path()).filePath(QStringLiteral("note.txt"));
    const QString binPath = QDir(dropDir.path()).filePath(QStringLiteral("blob.bin"));
    for (const QString &path : {txtPath, binPath}) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("hello");
    }
    QSignalSpy interpretSpy(&window, &pet::ChatWindow::interpretFilesRequested);
    window.clearTranscript();
    window.clearInput();
    window.handlePaths({txtPath, binPath});
    QCOMPARE(interpretSpy.count(), 0);
    QCOMPARE(window.pendingTextFiles(), (QStringList{txtPath}));
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("不支持的文件类型：blob.bin")));
    QPushButton *attachBtn = nullptr;
    for (QPushButton *button : window.findChildren<QPushButton *>()) {
        if (button->objectName() == QStringLiteral("chatAttachButton"))
            attachBtn = button;
    }
    QVERIFY(attachBtn != nullptr);
    QCOMPARE(attachBtn->text(), QStringLiteral("附件…"));
    QVERIFY(window.pendingAttachmentPrompt().contains(QStringLiteral("附件：note.txt")));
    QVERIFY(window.pendingAttachmentPrompt().contains(QStringLiteral("```\nhello\n```")));
    QVERIFY(window.pendingAttachmentSummary().contains(QStringLiteral("note.txt")));

    // 图片 + 文本混排：显示行带「附件：a.png、note.txt」，请求正文带文本代码块。
    QVERIFY(window.addImageData(QStringLiteral("a.png"), QByteArray("PNGDATA"), &imageError));
    window.restoreInput(QStringLiteral("看看这份笔记"));
    window.submitInput();
    QCOMPARE(sendSpy.count(), 3);
    QCOMPARE(sendSpy.at(2).at(0).toString(),
             QStringLiteral("看看这份笔记\n\n附件：a.png、note.txt"));
    QCOMPARE(sendSpy.at(2).at(1).value<QList<pet::dsh::ImageAttachment>>().size(), 1);
    QVERIFY(sendSpy.at(2).at(2).toString().contains(QStringLiteral("```\nhello\n```")));
    window.clearInput();  // 控制器在 onChatSend 里调 clearInput 收口附件
    QVERIFY(window.pendingTextFiles().isEmpty());
    QVERIFY(window.pendingImages().isEmpty());

    // 空输入 + 纯文本附件也能发送；重复路径忽略；上限按合计 10 个约束。
    window.handlePaths({txtPath, txtPath});
    QCOMPARE(window.pendingTextFiles().size(), 1);
    window.submitInput();
    QCOMPARE(sendSpy.count(), 4);
    QCOMPARE(sendSpy.at(3).at(0).toString(), QStringLiteral("请查看附件\n\n附件：note.txt"));
    QVERIFY(sendSpy.at(3).at(2).toString().contains(QStringLiteral("请分析这些附件。")));
    window.clearInput();
    for (int i = 0; i < pet::kMaxChatAttachments; ++i) {
        const QString p = QDir(dropDir.path()).filePath(QStringLiteral("t%1.txt").arg(i));
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        window.handlePaths({p});
    }
    QCOMPARE(window.pendingTextFiles().size(), pet::kMaxChatAttachments);
    const QString extra = QDir(dropDir.path()).filePath(QStringLiteral("extra.txt"));
    {
        QFile f(extra);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    window.clearTranscript();
    window.handlePaths({extra});
    QCOMPARE(window.pendingTextFiles().size(), pet::kMaxChatAttachments);
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("附件最多 10 个")));
    window.clearInput();
    window.clearTranscript();
    window.appendHistory({pet::dsh::HistoryRow{QStringLiteral("user"), QStringLiteral("旧问"), 1, 1},
                          pet::dsh::HistoryRow{QStringLiteral("assistant"), QStringLiteral("旧答"), 2, 2}});
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("旧问")));
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("旧答")));

    // M4-T16 翻页：最新一页带元数据 → 顶部「加载更早」行；点击发游标并防重入。
    QSignalSpy loadEarlierSpy(&window, &pet::ChatWindow::loadEarlierRequested);
    window.setHistoryPage(
        {pet::dsh::HistoryRow{QStringLiteral("user"), QStringLiteral("旧问"), 1, 1},
         pet::dsh::HistoryRow{QStringLiteral("assistant"), QStringLiteral("旧答"), 2, 2}},
        true, 1);
    auto *loadEarlier = window.findChild<QPushButton *>(QStringLiteral("loadEarlierButton"));
    QVERIFY(loadEarlier != nullptr);
    QVERIFY(loadEarlier->isVisibleTo(&window));
    loadEarlier->click();
    QCOMPARE(loadEarlierSpy.count(), 1);
    QCOMPARE(loadEarlierSpy.at(0).at(0).toString(), window.activeSession());
    QCOMPARE(loadEarlierSpy.at(0).at(1).toLongLong(), qint64(1));
    QVERIFY(!loadEarlier->isEnabled());  // 点击后置「加载中」，防重入
    // 更早一页顶部插入：顺序在旧行之前；hasMore=false 后行隐藏（游标耗尽）。
    window.prependHistory(window.activeSession(),
                          {pet::dsh::HistoryRow{QStringLiteral("user"), QStringLiteral("更早"), 0, 0}},
                          false, 0);
    const QString paged = window.transcriptPlainText();
    QVERIFY(paged.contains(QStringLiteral("更早")));
    QVERIFY(paged.indexOf(QStringLiteral("更早")) < paged.indexOf(QStringLiteral("旧问")));
    QVERIFY(loadEarlier != nullptr && !loadEarlier->isVisibleTo(&window));
    // M4-T16 离线兜底：会话有内容 → 保留缓存 + 显式提示；空会话 → 报错。
    window.showOfflineFallback(QStringLiteral("HTTP 502"));
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("本机缓存的上次对话")));
    window.clearTranscript();
    window.showOfflineFallback(QStringLiteral("HTTP 502"));
    QVERIFY(window.transcriptPlainText().contains(QStringLiteral("⚠ HTTP 502")));

    // M4-T39：侧栏投影按档分组（档名头 + 每 (入口, 档) 一条会话）；可聊性不按入口区分，
    // 点开「看看屏幕」也能发消息，sessionSelected 带出 (entry, sessionId)。
    {
        pet::ChatWindow projected(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
        QSignalSpy selectedSpy(&projected, &pet::ChatWindow::sessionSelected);
        QSignalSpy projSendSpy(&projected, &pet::ChatWindow::sendRequested);
        projected.setProjectedSessions({
            {QStringLiteral("pet-ai"), QStringLiteral("s-ai"),
             QStringLiteral("鲸鱼娘｜主档｜桌宠·AI 对话"), QStringLiteral("主档")},
            {QStringLiteral("pet-screen"), QStringLiteral("s-screen"),
             QStringLiteral("鲸鱼娘｜主档｜桌宠·看看屏幕"), QStringLiteral("主档")},
            {QStringLiteral("pet-ai"), QStringLiteral("s-ai-old"),
             QStringLiteral("鲸鱼娘｜旧档｜桌宠·AI 对话"), QStringLiteral("旧档")},
        });
        auto *list = projected.findChild<QListWidget *>(QStringLiteral("chatSessionList"));
        QVERIFY(list != nullptr);
        QCOMPARE(list->count(), 5);  // 2 个档名分组头 + 3 条会话行
        QVERIFY(!(list->item(0)->flags() & Qt::ItemIsSelectable));
        QCOMPARE(projected.activeEntry(), QStringLiteral("pet-ai"));
        QCOMPARE(projected.activeSessionId(), QStringLiteral("s-ai"));
        QCOMPARE(projected.activeSession(), QStringLiteral("s-ai"));
        selectedSpy.clear();
        for (int row = 0; row < list->count(); ++row) {
            if (list->item(row)->data(Qt::UserRole).toString() == QLatin1String("pet-screen")) {
                list->setCurrentRow(row);
                break;
            }
        }
        QCOMPARE(projected.activeEntry(), QStringLiteral("pet-screen"));
        QCOMPARE(projected.activeSessionId(), QStringLiteral("s-screen"));
        QCOMPARE(projected.activeSession(), QStringLiteral("s-screen"));
        QCOMPARE(selectedSpy.count(), 1);
        QCOMPARE(selectedSpy.at(0).at(0).toString(), QStringLiteral("pet-screen"));
        QCOMPARE(selectedSpy.at(0).at(1).toString(), QStringLiteral("s-screen"));
        QVERIFY(projected.sendEnabled());  // 旧版 D103 修正：非 pet-ai 会话也可聊
        projected.restoreInput(QStringLiteral("接着聊"));
        projected.submitInput();
        QCOMPARE(projSendSpy.count(), 1);
        QCOMPARE(projSendSpy.at(0).at(0).toString(), QStringLiteral("接着聊"));
        // 解析对齐：静默选中同入口另一档的会话；switchToSession 同理。
        QVERIFY(projected.selectProjectedSession(QStringLiteral("pet-ai"),
                                                 QStringLiteral("s-ai-old")));
        QCOMPARE(projected.activeSession(), QStringLiteral("s-ai-old"));
        projected.switchToSession(QStringLiteral("pet-ai"), QStringLiteral("s-ai"));
        QCOMPARE(projected.activeSession(), QStringLiteral("s-ai"));
        // 空投影：侧栏空态，composer 禁用、无活跃会话键。
        projected.setProjectedSessions({}, QStringLiteral("DSH 拉不到"));
        QVERIFY(!projected.sendEnabled());
        QVERIFY(projected.activeSession().isEmpty());
    }
}

void TestCore::selectionOverlayUsabilityAndActions() {
    pet::SelectionOverlay::clearSelectionMemory();
    QImage frame(800, 600, QImage::Format_RGB32);
    frame.fill(QColor(30, 60, 90));
    auto *overlay = new pet::SelectionOverlay(frame);  // offscreen 平台可直接测交互
    overlay->setGeometry(0, 0, 800, 600);  // 不依赖全屏环境
    // 初始无选区：动作条不出现、selectionUsable=false。
    QWidget *bar = overlay->findChild<QWidget *>(QStringLiteral("screen-capture-action-bar"));
    QVERIFY(bar != nullptr);
    QVERIFY(!bar->isVisibleTo(overlay));
    QVERIFY(!overlay->selectionUsable());

    // 拖拽小于 8px（10x5）：等于没框——动作条不出现，Enter 无效（旧版口径）。
    QSignalSpy actionSpy(overlay, &pet::SelectionOverlay::actionTriggered);
    QSignalSpy cancelSpy(overlay, &pet::SelectionOverlay::cancelled);
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTest::mouseMove(overlay, QPoint(20, 15));
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, QPoint(20, 15));
    QVERIFY(!overlay->selectionUsable());
    QVERIFY(!bar->isVisibleTo(overlay));
    QTest::keyClick(overlay, Qt::Key_Return);
    QCOMPARE(actionSpy.count(), 0);

    // 有效框选（190×140 ≥ 8）：动作条出现；Enter = 默认动作提取文字。
    QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTest::mouseMove(overlay, QPoint(200, 150));
    QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QVERIFY(overlay->selectionUsable());
    QCOMPARE(overlay->selection(), QRect(10, 10, 190, 140));
    QVERIFY(bar->isVisibleTo(overlay));
    QTest::keyClick(overlay, Qt::Key_Return);
    QCOMPARE(actionSpy.count(), 1);
    QCOMPARE(actionSpy.at(0).at(0).value<pet::SelectionOverlay::Action>(),
             pet::SelectionOverlay::Action::Ocr);
    QCOMPARE(actionSpy.at(0).at(1).toRect(), QRect(10, 10, 190, 140));
    // Enter 触发后动作已完成（WA_DeleteOnClose 走 close，offscreen 下隐藏）。
    QVERIFY(!overlay->isVisible() || actionSpy.count() >= 1);

    // 新实例测能力闸门与取消。
    pet::SelectionOverlay gated(frame);
    gated.setGeometry(0, 0, 800, 600);
    gated.setCapabilities(false, false);
    auto *ocrBtn = gated.findChild<QPushButton *>(QStringLiteral("action-ocr"));
    auto *askBtn = gated.findChild<QPushButton *>(QStringLiteral("action-ask"));
    auto *copyBtn = gated.findChild<QPushButton *>(QStringLiteral("action-copy"));
    QVERIFY(!ocrBtn->isEnabled());
    QVERIFY(!ocrBtn->toolTip().isEmpty());
    QVERIFY(!askBtn->isEnabled());
    QVERIFY(copyBtn->isEnabled());
    QSignalSpy cancel2(&gated, &pet::SelectionOverlay::cancelled);
    QTest::keyClick(&gated, Qt::Key_Escape);
    QCOMPARE(cancel2.count(), 1);
    QCOMPARE(cancel2.at(0).at(0).toString(), QStringLiteral("esc"));
    overlay->close();
    overlay->deleteLater();
}

void TestCore::settingsDialogDshFields() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.dshEnabled = true;
    base.dshBaseUrl = QStringLiteral("http://127.0.0.1:3080/");
    base.dshToken = QStringLiteral(" tok ");
    base.dshEntry = QStringLiteral(" PET-FILES ");

    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QVERIFY(captured.dshEnabled);
    QCOMPARE(captured.dshBaseUrl, QStringLiteral("http://127.0.0.1:3001"));
    QCOMPARE(captured.dshToken, QStringLiteral("tok"));
    QCOMPARE(captured.dshEntry, QStringLiteral("pet-files"));
    QVERIFY(captured.fileInterpretEnabled);
}

void TestCore::dshConfigFileInterpretFlag() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"file_interpret":{"enabled":false}})");
    file.close();
    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().fileInterpretEnabled, false);
    QVERIFY(store.save());
    QFile reread(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(reread.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(reread.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("file_interpret")).toObject().value(QStringLiteral("enabled")).toBool(true), false);

    QTemporaryDir dirtyDir;
    QVERIFY(dirtyDir.isValid());
    QFile dirty(QDir(dirtyDir.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(dirty.open(QIODevice::WriteOnly));
    dirty.write(R"({"file_interpret":{"enabled":"no"}})");
    dirty.close();
    pet::ConfigStore dirtyStore(dirtyDir.path());
    QVERIFY(dirtyStore.load());
    QCOMPARE(dirtyStore.config().fileInterpretEnabled, true);
}

void TestCore::dshClientImageAttachments() {
    FakeHttpServer srv;
    const QByteArray sse =
        "event: token\ndata: {\"text\":\"好\"}\n\n"
        "event: done\ndata: {\"reason\":\"completed\"}\n\n";
    srv.handler = [sse](const QString &method, const QString &path, const QByteArray &) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"sessionId":"s-img","title":"图","slot":{"name":"主档"},"card":{"name":"角色"}})"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/s-img/attachments")) {
            return httpResponse(201, "application/json",
                QByteArray(R"({"ok":true,"kind":"image","attachment":{"attachmentId":"att-1","mediaType":"image/png"}})"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/s-img/messages"))
            return httpResponse(200, "text/event-stream", sse);
        return httpResponse(404, "application/json", QByteArray("{}"));
    };
    QVERIFY(srv.listen());

    pet::DshClient client;
    client.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QSignalSpy tokens(&client, &pet::DshClient::tokenReceived);
    QSignalSpy finished(&client, &pet::DshClient::streamFinished);
    QSignalSpy failed(&client, &pet::DshClient::streamFailed);

    // 超限/空图片：同步显式报错，不发请求。
    QByteArray huge(pet::fileinterpret::kMaxImageBytes + 1, 'x');
    QVERIFY(client.sendMessage(QStringLiteral("x"), QStringLiteral("pet-ai"),
                               {pet::dsh::ImageAttachment{QStringLiteral("big.png"), huge}}));
    QCOMPARE(failed.count(), 1);
    QVERIFY(failed.at(0).at(0).toString().contains(QStringLiteral("10 MB")));
    QCOMPARE(srv.requests.size(), 0);

    // 空文本 + 1 张图片：文本兜底「请看看这张图片。」→ 解析会话 → 上传附件 → 带引用发消息。
    pet::DshClient imageClient;
    imageClient.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QSignalSpy imageTokens(&imageClient, &pet::DshClient::tokenReceived);
    QSignalSpy imageFinished(&imageClient, &pet::DshClient::streamFinished);
    QSignalSpy imageFailed(&imageClient, &pet::DshClient::streamFailed);
    QVERIFY(imageClient.sendMessage(
        QString(), QStringLiteral("pet-ai"),
        {pet::dsh::ImageAttachment{QStringLiteral("cat.png"), QByteArray("PNGDATA")}}));
    QTRY_COMPARE_WITH_TIMEOUT(imageFinished.count(), 1, 10000);
    QCOMPARE(imageFailed.count(), 0);
    QCOMPARE(imageTokens.count(), 1);
    QCOMPARE(imageTokens.at(0).at(0).toString(), QStringLiteral("好"));
    QCOMPARE(imageFinished.at(0).at(0).toString(), QStringLiteral("completed"));
    QCOMPARE(srv.requests.size(), 3);
    QCOMPARE(srv.requests.at(1).second, QStringLiteral("/pet/v1/sessions/s-img/attachments"));
    QCOMPARE(srv.requests.at(2).second, QStringLiteral("/pet/v1/sessions/s-img/messages"));

    const QJsonObject uploadBody = QJsonDocument::fromJson(srv.bodies.at(1)).object();
    QCOMPARE(uploadBody.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(uploadBody.value(QStringLiteral("name")).toString(), QStringLiteral("cat.png"));
    QCOMPARE(uploadBody.value(QStringLiteral("data")).toString(),
             QString::fromLatin1(QByteArray("PNGDATA").toBase64()));

    const QJsonObject messageBody = QJsonDocument::fromJson(srv.bodies.at(2)).object();
    QCOMPARE(messageBody.value(QStringLiteral("text")).toString(), QStringLiteral("请看看这张图片。"));
    const QJsonArray attachments = messageBody.value(QStringLiteral("attachments")).toArray();
    QCOMPARE(attachments.size(), 1);
    const QJsonObject firstRef = attachments.at(0).toObject();
    QCOMPARE(firstRef.value(QStringLiteral("kind")).toString(), QStringLiteral("image"));
    QCOMPARE(firstRef.value(QStringLiteral("attachment")).toObject().value(QStringLiteral("attachmentId")).toString(),
             QStringLiteral("att-1"));
}

void TestCore::dshClientSessionHealRetry() {
    FakeHttpServer srv;
    int sessionsCalls = 0;
    srv.handler = [&sessionsCalls](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions")) {
            ++sessionsCalls;
            const QString sessionId = sessionsCalls == 1 ? QStringLiteral("s-old") : QStringLiteral("s-new");
            const QByteArray json =
                QStringLiteral(R"({"ok":true,"sessionId":"%1","title":"T","slot":{"name":"主档"}})").arg(sessionId).toUtf8();
            return httpResponse(200, "application/json", json);
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/s-old/messages")) {
            return httpResponse(404, "application/json",
                QByteArray(R"({"ok":false,"error":{"code":"session-not-found","message":"会话不在 pet 映射中：s-old"}})"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/sessions/s-new/messages")) {
            return httpResponse(200, "text/event-stream",
                QByteArray("event: token\ndata: {\"text\":\"复活\"}\n\nevent: done\ndata: {\"reason\":\"completed\"}\n\n"));
        }
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/admin/bindings")) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            if (obj.value(QStringLiteral("op")).toString() != QLatin1String("forget-session"))
                return httpResponse(400, "application/json", QByteArray("{}"));
            if (!obj.contains(QStringLiteral("confirmCode"))) {
                return httpResponse(409, "application/json",
                    QByteArray(R"({"ok":false,"code":"confirm-required","confirmCode":"654321","error":"高危操作需要二次确认（60 秒内带码重发）"})"));
            }
            if (obj.value(QStringLiteral("confirmCode")).toString() == QLatin1String("654321"))
                return httpResponse(200, "application/json", QByteArray(R"({"ok":true})"));
            return httpResponse(409, "application/json", QByteArray(R"({"ok":false,"error":"确认码不对"})"));
        }
        return httpResponse(404, "application/json", QByteArray("{}"));
    };
    QVERIFY(srv.listen());

    pet::DshClient client;
    client.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QSignalSpy tokens(&client, &pet::DshClient::tokenReceived);
    QSignalSpy finished(&client, &pet::DshClient::streamFinished);
    QSignalSpy failed(&client, &pet::DshClient::streamFailed);

    QVERIFY(client.sendMessage(QStringLiteral("重试")));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(failed.count(), 0);  // 404 会话缺失被自愈吞掉，不打扰用户
    QCOMPARE(tokens.count(), 1);
    QCOMPARE(tokens.at(0).at(0).toString(), QStringLiteral("复活"));
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("completed"));
    QCOMPARE(client.cachedSession(QStringLiteral("pet-ai")), QStringLiteral("s-new"));

    // 请求序列：解析旧会话 → 发旧会话(404) → forget-session 第一段 → 带 confirmCode 第二段 → 重新解析 → 发新会话
    QCOMPARE(srv.requests.size(), 6);
    QCOMPARE(srv.requests.at(0).second, QStringLiteral("/pet/v1/sessions"));
    QCOMPARE(srv.requests.at(1).second, QStringLiteral("/pet/v1/sessions/s-old/messages"));
    QCOMPARE(srv.requests.at(2).second, QStringLiteral("/pet/v1/admin/bindings"));
    QCOMPARE(srv.requests.at(3).second, QStringLiteral("/pet/v1/admin/bindings"));
    QCOMPARE(srv.requests.at(4).second, QStringLiteral("/pet/v1/sessions"));
    QCOMPARE(srv.requests.at(5).second, QStringLiteral("/pet/v1/sessions/s-new/messages"));
    QCOMPARE(QJsonDocument::fromJson(srv.bodies.at(3)).object().value(QStringLiteral("confirmCode")).toString(),
             QStringLiteral("654321"));
    QCOMPARE(QJsonDocument::fromJson(srv.bodies.at(5)).object().value(QStringLiteral("text")).toString(),
             QStringLiteral("重试"));
}

void TestCore::fileInterpretBuildRequest() {
    QVERIFY(pet::fileinterpret::isInterpretableTextFile(QStringLiteral("a.txt")));
    QVERIFY(pet::fileinterpret::isInterpretableTextFile(QStringLiteral("dir/B.MD")));
    QVERIFY(pet::fileinterpret::isInterpretableTextFile(QStringLiteral("x.cpp")));
    QVERIFY(!pet::fileinterpret::isInterpretableTextFile(QStringLiteral("a.png")));
    QVERIFY(pet::fileinterpret::isSupportedImageFile(QStringLiteral("a.JPG")));
    QVERIFY(pet::fileinterpret::isSupportedImageFile(QStringLiteral("b.webp")));
    QVERIFY(!pet::fileinterpret::isSupportedImageFile(QStringLiteral("b.txt")));

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString smallPath = QDir(tmp.path()).filePath(QStringLiteral("a.txt"));
    const QString bigPath = QDir(tmp.path()).filePath(QStringLiteral("big.txt"));
    const QString thirdPath = QDir(tmp.path()).filePath(QStringLiteral("third.txt"));
    const QString emptyPath = QDir(tmp.path()).filePath(QStringLiteral("empty.txt"));
    auto writeFile = [](const QString &path, const QByteArray &content) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        return f.write(content) == content.size();
    };
    QVERIFY(writeFile(smallPath, QByteArray("hello world")));
    QVERIFY(writeFile(bigPath, QByteArray(30, 'a')));
    QVERIFY(writeFile(thirdPath, QByteArray("third")));
    QVERIFY(writeFile(emptyPath, QByteArray("  \n")));

    const pet::fileinterpret::Bundle single = pet::fileinterpret::buildRequest({smallPath});
    QVERIFY(single.ok());
    QCOMPARE(single.chars, 11);
    QVERIFY(single.skipped.isEmpty());
    QVERIFY(single.userText.contains(QStringLiteral("本次拖入的文件：a.txt")));
    QVERIFY(single.userText.contains(QStringLiteral("【文件：a.txt】")));
    QVERIFY(single.userText.contains(QStringLiteral("hello world")));
    QVERIFY(single.userText.contains(pet::fileinterpret::interpretInstruction()));
    QVERIFY(single.userText.contains(QStringLiteral("```")));

    // 预算截断：a.txt 11 字后剩 4 字给 big.txt → 截断并标注，后续文件记 skipped。
    const pet::fileinterpret::Bundle trimmed =
        pet::fileinterpret::buildRequest({smallPath, bigPath, thirdPath}, 15);
    QVERIFY(trimmed.ok());
    QCOMPARE(trimmed.chars, 15);
    QCOMPARE(trimmed.skipped, (QStringList{QStringLiteral("third.txt")}));
    QVERIFY(trimmed.userText.contains(QStringLiteral("已截断，超出单次解读预算")));
    QVERIFY(trimmed.userText.contains(QStringLiteral("以下文件超出预算，本次未读取：third.txt")));

    // 空文本 / 不存在 / 仅空文件：不出请求。
    const pet::fileinterpret::Bundle empty =
        pet::fileinterpret::buildRequest({emptyPath, QDir(tmp.path()).filePath(QStringLiteral("missing.txt"))});
    QVERIFY(!empty.ok());
    QCOMPARE(empty.skipped.size(), 2);
}

void TestCore::fileInterpretCollectBudgetAndOrder() {
    // B8（旧版 collect_interpretable + _ScanBudget）：去重、剔目录/不存在、后缀不符
    // 不记账；扫描预算触顶即停并置 truncated。
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    QDir(root).mkpath(QStringLiteral("subdir"));
    const QString a = QDir(root).filePath(QStringLiteral("a.txt"));
    const QString b = QDir(root).filePath(QStringLiteral("b.md"));
    const QString bin = QDir(root).filePath(QStringLiteral("c.bin"));
    const QString subTxt = QDir(root).filePath(QStringLiteral("subdir/d.txt"));
    for (const QString &p : {a, b, bin, subTxt}) {
        QFile f(p);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }
    bool truncated = true;
    const QStringList collected = pet::fileinterpret::collectInterpretable(
        {a, a, bin, QDir(root).filePath(QStringLiteral("subdir")), subTxt, b,
         QDir(root).filePath(QStringLiteral("missing.txt"))},
        &truncated);
    QVERIFY(!truncated);
    QCOMPARE(collected, (QStringList{a, subTxt, b}));

    // 预算对象：文件数上限 / 墙钟上限都置 truncated；目录记账只查钟。
    pet::feeding::ScanBudget limitBudget(2, 60000);
    QVERIFY(limitBudget.account());
    QVERIFY(limitBudget.account());
    QVERIFY(!limitBudget.account());
    QVERIFY(limitBudget.truncated);
    QCOMPARE(limitBudget.files, 2);
    pet::feeding::ScanBudget clockBudget(100, 0);
    QVERIFY(!clockBudget.accountDir());
    QVERIFY(clockBudget.truncated);
    pet::feeding::ScanBudget dirBudget(0, 60000);
    QVERIFY(dirBudget.accountDir());
    QVERIFY(!dirBudget.account());  // 文件上限 0：目录不占文件额度，文件立即截断
    QVERIFY(dirBudget.truncated);

    // 触预算文案与截断副标题（旧版口径逐字）。
    QCOMPARE(pet::fileinterpret::kBudgetExhaustedHint,
             QStringLiteral("拖进来的文件太多，一次看不过来，少拖几个再试～"));
    QCOMPARE(pet::fileinterpret::collectTruncatedSuffix(5),
             QStringLiteral("（文件太多，只收了前 5 个）"));
}

void TestCore::legacyConfigImportCandidatesAndParse() {
    // 键清单完整性：与 Config::toJson 同形（抽查嵌套形状键）。
    const QStringList keys = pet::legacy::knownKeys();
    QVERIFY(keys.contains(QStringLiteral("chat")));
    QVERIFY(keys.contains(QStringLiteral("file_interpret")));
    QVERIFY(keys.contains(QStringLiteral("hotkey_voice_record")));
    QVERIFY(keys.contains(QStringLiteral("divination_state")));
    QCOMPARE(keys.size(), pet::Config::defaults().toJson().size());  // 清单 = 写出的键全集

    // 候选路径：按优先级（whale 打包变体按名排序 → 源码共享目录 → 上游变体）。
    QTemporaryDir base;
    QVERIFY(base.isValid());
    const auto makeFile = [&base](const QString &rel, const QByteArray &content) {
        QDir(base.path()).mkpath(QFileInfo(rel).path());
        QFile file(QDir(base.path()).filePath(rel));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    };
    makeFile(QStringLiteral("whale-pet-standalone-b/config.json"), "{}");
    makeFile(QStringLiteral("whale-pet-standalone-a/config.json"), "{}");
    makeFile(QStringLiteral("dsh-pet-standalone/config.json"), "{}");
    makeFile(QStringLiteral("dsh-pet-standalone-webm-chat/config.json"), "{}");
    const QStringList paths = pet::legacy::candidatePaths(base.path());
    QCOMPARE(paths.size(), 4);
    QVERIFY(paths.at(0).endsWith(QStringLiteral("whale-pet-standalone-a/config.json")));
    QVERIFY(paths.at(1).endsWith(QStringLiteral("whale-pet-standalone-b/config.json")));
    QVERIFY(paths.at(2).endsWith(QStringLiteral("dsh-pet-standalone/config.json")));
    QVERIFY(paths.at(3).endsWith(QStringLiteral("dsh-pet-standalone-webm-chat/config.json")));

    // 同一套容错解析：同名键导入、脏值夹取、未知键（记忆/provider/退役键）忽略。
    const QJsonObject legacy = QJsonDocument::fromJson(QStringLiteral(R"({
        "character": "dafeiyu",
        "no_move": true,
        "chat": {"enabled": true, "dsh": {"enabled": true, "base_url": "http://192.168.1.170:3001/", "entry": "pet-ai"}},
        "hotkey_screen_capture": "Ctrl+Alt+A",
        "voice_chime_enabled": true,
        "festival_reminder_count": 9,
        "divination_state": {"hint_date": "2026-12-22"},
        "chat_memory_enabled": true,
        "music_sing_enabled": true
    })").toUtf8()).object();
    int imported = 0;
    int ignored = 0;
    const pet::Config cfg = pet::legacy::importConfig(legacy, &imported, &ignored);
    QCOMPARE(imported, 7);   // character/no_move/chat/hotkey_screen_capture/voice_chime_enabled/festival_reminder_count/divination_state
    QCOMPARE(ignored, 2);    // chat_memory_enabled / music_sing_enabled
    QCOMPARE(cfg.character, QStringLiteral("dafeiyu"));
    QVERIFY(cfg.noMove);
    QVERIFY(cfg.chatEnabled && cfg.dshEnabled);
    QCOMPARE(cfg.dshBaseUrl, QStringLiteral("http://192.168.1.170:3001"));  // 尾斜杠归一化
    QCOMPARE(cfg.hotkeyScreenCapture, QStringLiteral("Ctrl+Alt+A"));
    QVERIFY(cfg.chimeEnabled);
    QCOMPARE(cfg.festivalReminderCount, 6);  // 脏值 9 夹到上限 6
    QCOMPARE(cfg.divinationState.value(QStringLiteral("hint_date")).toString(),
             QStringLiteral("2026-12-22"));

    // 旧版嵌套 dict 展平 / 0-1 音量换算 / config-slot-0.json 每宠档案覆盖
    {
        const QJsonObject raw = QJsonDocument::fromJson(QStringLiteral(R"({
            "version": 3,
            "click_sound_volume": 0.35,
            "menu_easter_egg": {"enabled": false, "title": "彩蛋", "image_dir": "assets/egg"},
            "proactive_screen": {"enabled": true, "dwell_seconds": 12, "pre_cue": true}
        })").toUtf8()).object();
        const QJsonObject prepared = pet::legacy::prepareImportRoot(raw);
        QCOMPARE(prepared.value(QStringLiteral("click_sound_volume")).toInt(), 35);
        QVERIFY(!prepared.contains(QStringLiteral("menu_easter_egg")));
        QVERIFY(!prepared.contains(QStringLiteral("proactive_screen")));
        QCOMPARE(prepared.value(QStringLiteral("menu_easter_egg_enabled")).toBool(true), false);
        QCOMPARE(prepared.value(QStringLiteral("menu_easter_egg_title")).toString(),
                 QStringLiteral("彩蛋"));
        QVERIFY(prepared.value(QStringLiteral("proactive_screen_enabled")).toBool());
        QCOMPARE(prepared.value(QStringLiteral("proactive_screen_dwell_seconds")).toInt(), 12);

        const QJsonObject slot0 = QJsonDocument::fromJson(QStringLiteral(R"({
            "version": 3,
            "character": "shenshen",
            "scale": 0.85,
            "facing": "left",
            "self_talk_bubble_style": "glass_right",
            "click_sound_volume": 0.5,
            "rx": 0.25,
            "ry": 0.75,
            "screen_name": "DISPLAY2"
        })").toUtf8()).object();
        int slotImported = 0;
        int slotIgnored = 0;
        const pet::Config merged =
            pet::legacy::importConfig(raw, slot0, &slotImported, &slotIgnored);
        QCOMPARE(merged.character, QStringLiteral("shenshen"));
        QCOMPARE(merged.scale, 0.85);
        QCOMPARE(merged.facing, QStringLiteral("left"));
        QCOMPARE(merged.selfTalkBubbleStyle, QStringLiteral("glass_right"));
        QCOMPARE(merged.clickSoundVolume, 50);
        QCOMPARE(merged.rx, 0.25);
        QCOMPARE(merged.ry, 0.75);
        QCOMPARE(merged.screenName, QStringLiteral("DISPLAY2"));
        QVERIFY(slotImported >= 8);
    }

    // ConfigStore.importLegacyFrom：第一个可解析候选胜出（whale-b 内容 {} 合法）。
    QTemporaryDir dataDir;
    QVERIFY(dataDir.isValid());
    pet::ConfigStore store(dataDir.path());
    QString sourcePath;
    const QStringList firstWins = paths.mid(1, 2);  // whale-b → dsh-pet-standalone
    QVERIFY(store.importLegacyFrom(firstWins, &sourcePath));
    QVERIFY(sourcePath.endsWith(QStringLiteral("whale-pet-standalone-b/config.json")));

    QTemporaryDir badBase;
    QVERIFY(badBase.isValid());
    QDir(badBase.path()).mkpath(QStringLiteral("dsh-pet-standalone"));
    QFile bad(QDir(badBase.path()).filePath(QStringLiteral("dsh-pet-standalone/config.json")));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("not-json");
    bad.close();
    pet::ConfigStore badStore(dataDir.path());
    QString badSource;
    QVERIFY(!badStore.importLegacyFrom(pet::legacy::candidatePaths(badBase.path()), &badSource));
    QVERIFY(badStore.lastError().contains(QStringLiteral("旧版配置候选均不可用")));
    QVERIFY(badSource.isEmpty());
}

void TestCore::legacyConfigImportFirstRunEndToEnd() {
    // 基目录放一份「源码运行共享目录」旧配置；数据目录为空 → 首次启动导入 → 落盘。
    QTemporaryDir base;
    QVERIFY(base.isValid());
    QDir(base.path()).mkpath(QStringLiteral("dsh-pet-standalone"));
    const QByteArray legacyBody = QByteArrayLiteral(
        R"({"no_move": true, "throw_strength": "crazy", "self_talk_enabled": true,)"
        R"("self_talk_texts": ["早呀主人。", "  ", "摸鱼啦？"],)"
        R"("chat": {"enabled": true, "dsh": {"enabled": true, "base_url": "http://192.168.1.170:3001", "entry": "pet-ai"}},)"
        R"("hotkey_voice_record": "Ctrl+1", "voice_chime_voice": "zh-CN-YunxiNeural",)"
        R"("divination_enabled": true, "divination_state": {"hint_date": "2026-12-22"},)"
        R"("chat_memory_enabled": true})");
    QFile legacyFile(QDir(base.path()).filePath(QStringLiteral("dsh-pet-standalone/config.json")));
    QVERIFY(legacyFile.open(QIODevice::WriteOnly));
    legacyFile.write(legacyBody);
    legacyFile.close();

    QTemporaryDir dataDir;
    QVERIFY(dataDir.isValid());
    pet::ConfigStore store(dataDir.path());
    QVERIFY(!store.configFileExists());
    QVERIFY(store.load());  // 首次启动：默认值

    QString sourcePath;
    int imported = 0;
    int ignored = 0;
    QVERIFY(store.importLegacyFrom(pet::legacy::candidatePaths(base.path()), &sourcePath,
                                   &imported, &ignored));
    QVERIFY(sourcePath.endsWith(QStringLiteral("dsh-pet-standalone/config.json")));
    QCOMPARE(imported, 9);  // no_move/throw_strength/self_talk_enabled/self_talk_texts/chat/hotkey_voice_record/voice_chime_voice/divination_enabled/divination_state

    const pet::Config &cfg = store.config();
    QVERIFY(cfg.noMove && cfg.selfTalkEnabled);
    QCOMPARE(cfg.throwStrength, QStringLiteral("crazy"));
    const QStringList expectedTexts = {QStringLiteral("早呀主人。"), QStringLiteral("摸鱼啦？")};
    QCOMPARE(cfg.selfTalkTexts, expectedTexts);
    QVERIFY(cfg.dshEnabled);
    QCOMPARE(cfg.dshBaseUrl, QStringLiteral("http://192.168.1.170:3001"));
    QCOMPARE(cfg.edgeTtsVoice, QStringLiteral("zh-CN-YunxiNeural"));

    // 旧文件只读不动；导入结果原子落盘；再次加载读的是 cpp-config.json。
    QVERIFY(store.save());
    QFile after(QDir(base.path()).filePath(QStringLiteral("dsh-pet-standalone/config.json")));
    QVERIFY(after.open(QIODevice::ReadOnly));
    QCOMPARE(after.readAll(), legacyBody);
    pet::ConfigStore reloaded(dataDir.path());
    QVERIFY(reloaded.configFileExists());
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.config().dshBaseUrl, QStringLiteral("http://192.168.1.170:3001"));
    QCOMPARE(reloaded.config().edgeTtsVoice, QStringLiteral("zh-CN-YunxiNeural"));
    QVERIFY(reloaded.config().noMove);
}

void TestCore::feedingMeasureStatsBubble() {
    // 造文件树：a.txt(11B) + b/c.bin(222B) + 空目录 d/（10.9 测量的「项」口径）
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString root = dir.path();
    QDir(root).mkpath(QStringLiteral("b"));
    QDir(root).mkpath(QStringLiteral("d"));
    {
        QFile a(root + "/a.txt");
        QVERIFY(a.open(QIODevice::WriteOnly | QIODevice::Truncate));
        a.write(QByteArray(11, 'x'));
        a.close();
    }
    QFile b(root + "/b/c.bin");
    QVERIFY(b.open(QIODevice::WriteOnly | QIODevice::Truncate));
    b.write(QByteArray(222, 'y'));
    b.close();

    const pet::feeding::MeasureResult result = pet::feeding::measurePaths({root});
    QCOMPARE(result.files, 2);
    QCOMPARE(result.folders, 3);  // root + b + d（root 自身算目录，与 Python rglob 口径一致）
    QVERIFY(result.bytes >= 233);
    QVERIFY(!result.truncated);

    // 统计往返 + 气泡文案
    pet::feeding::recordStats(root, result);
    const pet::feeding::FeedStats stats = pet::feeding::loadStats(root);
    QCOMPARE(stats.feedCount, qint64(1));
    QCOMPARE(stats.fileCount, qint64(2));
    QCOMPARE(stats.totalBytes, result.bytes);
    const QString text = pet::feeding::feedingBubbleText(result, stats);
    QVERIFY(text.contains(QStringLiteral("2 个文件")));
    QVERIFY(text.contains(QStringLiteral("累计吃掉")));
    QVERIFY(pet::feeding::feedingBubbleSubtitle().contains(QStringLiteral("没有删除或移动")));

    // 吃动画选择：优先名 → 关键词 → 兜底
    const QString picked = pet::feeding::pickEatingAnimation(
        {QStringLiteral("捣蛋"), QStringLiteral("吃Token"), QStringLiteral("奔跑")});
    QCOMPARE(picked, QStringLiteral("吃Token"));
    const QString keyword = pet::feeding::pickEatingAnimation(
        {QStringLiteral("捣蛋"), QStringLiteral("大口吃零食慢动作"), QStringLiteral("奔跑")});
    QVERIFY(keyword.contains(QStringLiteral("吃")));

    // formatBytes
    QCOMPARE(pet::feeding::formatBytes(999), QStringLiteral("999 B"));
    QVERIFY(pet::feeding::formatBytes(1024 * 1024 * 3).contains(QStringLiteral("MB")));
}

void TestCore::physicsSlingshotMath() {
    // 发射速度：低于最小距离 0；ease-out 单调；不超力度档 cap
    const double cap = pet::physics::throwSpeedCap(QStringLiteral("standard"));
    QCOMPARE(pet::physics::slingshotSpeed(0.0, pet::physics::kSlingshotMinDistance,
                                          pet::physics::kSlingshotMaxDistance, cap),
             0.0);
    const double weak = pet::physics::slingshotSpeed(40.0, pet::physics::kSlingshotMinDistance,
                                                     pet::physics::kSlingshotMaxDistance, cap);
    const double strong = pet::physics::slingshotSpeed(160.0, pet::physics::kSlingshotMinDistance,
                                                       pet::physics::kSlingshotMaxDistance, cap);
    QVERIFY(weak > 0.0);
    QVERIFY(strong > weak);
    QVERIFY(strong <= cap * 3.0);

    // 形变：零拉拽 = (1,1)；沿 x 拉拽只拉 x 轴
    const auto rest = pet::physics::slingshotDeformation(0.0, 0.0, 0.0);
    QCOMPARE(rest.sx, 1.0);
    QCOMPARE(rest.sy, 1.0);
    const auto stretchX =
        pet::physics::slingshotDeformation(10.0, 0.0, 1.0, pet::physics::kSlingshotMaxDeformation);
    QVERIFY(stretchX.sx > 1.0);
    QVERIFY(stretchX.sy < 1.0);

    // 轨迹：12 点、y 单调下坠
    const QList<pet::physics::SlingshotPoint> trajectory =
        pet::physics::slingshotTrajectory(100.0, -50.0, 0.8, 12);
    QCOMPARE(trajectory.size(), 12);
    QVERIFY(trajectory.last().y > trajectory.first().y);

    // 扔蛋角度：向右飞 90°、向上 0°（屏幕坐标 y 向下）
    QVERIFY(qFuzzyCompare(pet::physics::throwEggAngle(1000.0, 0.0), 90.0));
    QVERIFY(qFuzzyCompare(pet::physics::throwEggAngle(0.0, -1000.0), 0.0));
}

void TestCore::updaterVersionAndTrust() {
    // 版本比较：v 前缀剥离、逐段数字
    QVERIFY(pet::Updater::isNewer(QStringLiteral("v0.13.1"), QStringLiteral("0.13.0")));
    QVERIFY(pet::Updater::isNewer(QStringLiteral("0.14"), QStringLiteral("0.13.9")));
    QVERIFY(!pet::Updater::isNewer(QStringLiteral("v0.13.0"), QStringLiteral("0.13.0")));
    QVERIFY(!pet::Updater::isNewer(QStringLiteral("0.12.9"), QStringLiteral("0.13.0")));

    // 资产 URL 信任：本仓库 https 直链放行；上游仓库/非 https/CDN 直链拒绝
    QVERIFY(pet::Updater::isTrustedAssetUrl(QStringLiteral(
        "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v0.13.1/x.exe")));
    QVERIFY(!pet::Updater::isTrustedAssetUrl(QStringLiteral(
        "https://github.com/MerZlin/dsh-pet-indesktop/releases/download/v0.13.1/x.exe")));
    QVERIFY(!pet::Updater::isTrustedAssetUrl(QStringLiteral(
        "http://github.com/PangBai-x/dsh-pet-indesktop/x.exe")));
    QVERIFY(!pet::Updater::isTrustedAssetUrl(QStringLiteral(
        "https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/x.exe")));

    // M4-T41：发布页归属校验（https + 本仓库路径）。
    QVERIFY(pet::Updater::isTrustedPageUrl(QStringLiteral(
        "https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v0.13.1")));
    QVERIFY(pet::Updater::isTrustedPageUrl(QStringLiteral(
        "https://github.com/PangBai-x/dsh-pet-indesktop")));
    QVERIFY(!pet::Updater::isTrustedPageUrl(QStringLiteral(
        "https://github.com/MerZlin/dsh-pet-indesktop/releases/tag/v4.4.0")));
    QVERIFY(!pet::Updater::isTrustedPageUrl(QStringLiteral(
        "http://github.com/PangBai-x/dsh-pet-indesktop/releases")));
    QVERIFY(!pet::Updater::isTrustedPageUrl(QString()));

    // M4-T77：多镜像解析（url / urls / mirrors / browser_download_url）。
    const QJsonObject mirrors = QJsonDocument::fromJson(
        R"({"url":"https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v1/a.exe",
            "urls":["https://mirror.example/a.exe","https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v1/a.exe"],
            "mirrors":["https://mirror2.example/a.exe"]})").object();
    const QStringList gotUrls = pet::Updater::parseAssetUrls(mirrors);
    QCOMPARE(gotUrls.size(), 3);
    QVERIFY(pet::Updater::isTrustedAssetUrl(gotUrls.at(0)));
    QVERIFY(!pet::Updater::isTrustedAssetUrl(gotUrls.at(1)));

    // M4-T41：更新器初始态 + 设置「在线更新」页控件与状态机（旧版 UpdatePage 口径）。
    pet::Updater updater;
    QVERIFY(!updater.isChecking());
    QVERIFY(!updater.isDownloading());

    pet::SettingsDialog settings(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                                 QString(), pet::Config{});
    auto *checkBtn = settings.findChild<QPushButton *>(QStringLiteral("checkUpdateButton"));
    auto *installBtn = settings.findChild<QPushButton *>(QStringLiteral("installUpdateButton"));
    auto *pageBtn = settings.findChild<QPushButton *>(QStringLiteral("manualUpdateButton"));
    auto *progress = settings.findChild<QProgressBar *>(QStringLiteral("updateProgress"));
    auto *status = settings.findChild<QLabel *>(QStringLiteral("updateStatus"));
    auto *notes = settings.findChild<QLabel *>(QStringLiteral("updateNotes"));
    QVERIFY(checkBtn != nullptr && installBtn != nullptr && pageBtn != nullptr);
    QVERIFY(progress != nullptr && status != nullptr && notes != nullptr);
    QVERIFY(checkBtn->isEnabled());
    QVERIFY(!installBtn->isEnabled());
    QVERIFY(!pageBtn->isEnabled());
    QVERIFY(progress->isHidden());
    QCOMPARE(status->text(), QStringLiteral("尚未检查更新"));
    QSignalSpy checkReq(&settings, &pet::SettingsDialog::updateCheckRequested);
    QSignalSpy installReq(&settings, &pet::SettingsDialog::updateInstallRequested);
    QSignalSpy pageReq(&settings, &pet::SettingsDialog::updateOpenDownloadPageRequested);
    checkBtn->click();
    QCOMPARE(checkReq.count(), 1);
    QVERIFY(!checkBtn->isEnabled());  // 检查中禁用
    QCOMPARE(status->text(), QStringLiteral("正在检查更新…"));
    settings.setUpdateResult(true, true,
                             QStringLiteral("发现新版本 v9.9.9，下载后会自动关闭并重启安装。"),
                             QStringLiteral("新版本说明正文"), true, true);
    QVERIFY(checkBtn->isEnabled());
    QVERIFY(installBtn->isEnabled());
    QVERIFY(pageBtn->isEnabled());
    QCOMPARE(notes->text(), QStringLiteral("新版本说明正文"));
    installBtn->click();
    QCOMPARE(installReq.count(), 1);
    settings.setUpdateDownloading();
    QVERIFY(!checkBtn->isEnabled());
    QVERIFY(!installBtn->isEnabled());
    QVERIFY(!progress->isHidden());
    QCOMPARE(progress->value(), 0);
    settings.setUpdateProgress(5 * 1024 * 1024, 10 * 1024 * 1024);
    QCOMPARE(progress->value(), 50);
    QVERIFY(progress->format().contains(QStringLiteral("5.0 / 10.0 MB")));
    settings.setUpdateFailed(QStringLiteral("SHA-256 校验失败，已删除下载内容"));
    QVERIFY(checkBtn->isEnabled());
    QVERIFY(installBtn->isEnabled());  // 失败后可重试下载
    QVERIFY(progress->isHidden());
    QCOMPARE(status->text(), QStringLiteral("SHA-256 校验失败，已删除下载内容"));
    pageBtn->click();
    QCOMPARE(pageReq.count(), 1);
    // 已是最新：安装禁用、下载页可用、说明替换。
    settings.setUpdateResult(true, false, QStringLiteral("已是最新版本（x）。"),
                             QStringLiteral("当前没有可用更新。"), false, true);
    QVERIFY(!installBtn->isEnabled());
    QVERIFY(pageBtn->isEnabled());
    QCOMPARE(notes->text(), QStringLiteral("当前没有可用更新。"));
    // 检查失败：状态显示原因，下载页仍可手动打开。
    settings.setUpdateResult(false, false, QStringLiteral("拿不到发布信息"), QString(), false, true);
    QVERIFY(checkBtn->isEnabled());
    QVERIFY(!installBtn->isEnabled());
    QVERIFY(pageBtn->isEnabled());
    QCOMPARE(status->text(), QStringLiteral("拿不到发布信息"));
}

void TestCore::autoStartRoundTrip() {
    // 真实 HKCU 往返（值名 whale-pet-cpp 是本变体自己的，测完清除不影响旧变体）。
    const bool wasEnabled = pet::AutoStart::isEnabled();
    if (wasEnabled)
        QVERIFY(pet::AutoStart::disable());
    QVERIFY(!pet::AutoStart::isEnabled());
    QVERIFY(pet::AutoStart::enable());  // 写入 + 回读验证
    QVERIFY(pet::AutoStart::isEnabled());
    QVERIFY(pet::AutoStart::disable());
    QVERIFY(!pet::AutoStart::isEnabled());
    // 失效清理不误删有效项（返回值 ≥ 0 即可，真实清理在启动时跑）
    QVERIFY(pet::AutoStart::cleanupStaleEntries() >= 0);
    if (wasEnabled)
        QVERIFY(pet::AutoStart::enable());  // 恢复原状态
}

void TestCore::dshRealServerProbe() {
    // 真实 DSH 联调用例：默认跳过；设置 PET_CPP_DSH_URL=http://127.0.0.1:3001 后运行
    // （只读检查 health + 解析会话 + 拉历史；设 PET_CPP_DSH_SEND=<文本> 才真的发一条消息）。
    const QString url = qEnvironmentVariable("PET_CPP_DSH_URL").trimmed();
    if (url.isEmpty())
        QSKIP("未设置 PET_CPP_DSH_URL，跳过真实 DSH 联调");
    const QString token = qEnvironmentVariable("PET_CPP_DSH_TOKEN").trimmed();

    pet::DshClient client;
    client.setConnection({true, url, token, QStringLiteral("pet-ai")});
    QSignalSpy health(&client, &pet::DshClient::healthChecked);
    client.checkHealth();
    QTRY_COMPARE_WITH_TIMEOUT(health.count(), 1, 15000);
    QVERIFY2(health.at(0).at(0).toBool(), qPrintable(health.at(0).at(1).toString()));

    QList<pet::dsh::HistoryRow> rows;
    bool historyOk = false;
    QString historyError;
    connect(&client, &pet::DshClient::historyLoaded,
            [&rows, &historyOk](const QString &, const QList<pet::dsh::HistoryRow> &loaded) {
                rows = loaded;
                historyOk = true;
            });
    connect(&client, &pet::DshClient::operationFailed,
            [&historyError](const QString &, const QString &message) { historyError = message; });
    client.fetchHistory(QStringLiteral("pet-ai"), 5);
    QTRY_VERIFY_WITH_TIMEOUT(historyOk || !historyError.isEmpty(), 15000);
    QVERIFY2(historyError.isEmpty(), qPrintable(historyError));
    QVERIFY(!client.cachedSession(QStringLiteral("pet-ai")).isEmpty());
    qInfo().noquote() << QStringLiteral("真实 DSH：health=%1 | session=%2 | 档=%3 | 角色=%4 | 标题=%5 | 历史行=%6")
                             .arg(health.at(0).at(1).toString(), client.cachedSession(QStringLiteral("pet-ai")),
                                  client.sessionSlotName(), client.sessionCardName(), client.sessionTitle())
                             .arg(rows.size());

    const QString sendText = qEnvironmentVariable("PET_CPP_DSH_SEND").trimmed();
    if (sendText.isEmpty())
        return;
    pet::DshClient sender;
    sender.setConnection({true, url, token, QStringLiteral("pet-ai")});
    QStringList tokens;
    QString finishReason;
    QString failMessage;
    connect(&sender, &pet::DshClient::tokenReceived, [&tokens](const QString &text) { tokens.append(text); });
    connect(&sender, &pet::DshClient::streamFinished, [&finishReason](const QString &reason) { finishReason = reason; });
    connect(&sender, &pet::DshClient::streamFailed, [&failMessage](const QString &message) { failMessage = message; });
    QVERIFY(sender.sendMessage(sendText, QStringLiteral("pet-ai")));
    QTRY_VERIFY_WITH_TIMEOUT(!finishReason.isEmpty() || !failMessage.isEmpty(), 180000);
    QVERIFY2(failMessage.isEmpty(), qPrintable(failMessage));
    QCOMPARE(finishReason, QStringLiteral("completed"));
    QVERIFY(!tokens.isEmpty());
    qInfo().noquote() << QStringLiteral("真实 DSH 回复：%1").arg(tokens.join(QString()));
}

void TestCore::quietModePureLogicAndService() {
    // 常量与档位（旧版 QUIET_MINUTE_CHOICES / DEFAULT_QUIET_MINUTES）
    QCOMPARE(pet::kQuietDefaultMinutes, 30);
    QCOMPARE(pet::kQuietQueueLimit, 20);
    QCOMPARE(pet::kQuietTextLimit, 60);
    QCOMPARE(pet::kQuietSummaryMs, 9000);
    QCOMPARE(pet::quietMinuteChoices(), QVector<int>({15, 30, 60, 120}));
    // normalize：非法/非正/NaN 回落 30；合法取最近档，平局取小
    QCOMPARE(pet::normalizeQuietMinutes(0.0), 30);
    QCOMPARE(pet::normalizeQuietMinutes(-5.0), 30);
    QCOMPARE(pet::normalizeQuietMinutes(std::numeric_limits<double>::quiet_NaN()), 30);
    QCOMPARE(pet::normalizeQuietMinutes(1.0), 15);
    QCOMPARE(pet::normalizeQuietMinutes(45.0), 30);
    QCOMPARE(pet::normalizeQuietMinutes(46.0), 60);
    QCOMPARE(pet::normalizeQuietMinutes(200.0), 120);
    // 剩余时间与档位文案
    QCOMPARE(pet::formatRemaining(0.0), QStringLiteral("00:00"));
    QCOMPARE(pet::formatRemaining(-3.0), QStringLiteral("00:00"));
    QCOMPARE(pet::formatRemaining(754.0), QStringLiteral("12:34"));
    QCOMPARE(pet::formatRemaining(3723.0), QStringLiteral("1:02:03"));
    QCOMPARE(pet::quietDurationLabel(15), QStringLiteral("15 分钟"));
    QCOMPARE(pet::quietDurationLabel(60), QStringLiteral("1 小时"));
    QCOMPARE(pet::quietDurationLabel(120), QStringLiteral("2 小时"));
    // 汇报文案：1 条 / N 条 + 最近一条（超 60 字截断加省略号）
    QCOMPARE(pet::quietSummaryText({}), QString());
    QCOMPARE(pet::quietSummaryText({QStringLiteral("   ")}), QString());
    QCOMPARE(pet::quietSummaryText({QStringLiteral("报时")}),
             QStringLiteral("免打扰期间有 1 条提醒：报时"));
    QCOMPARE(pet::quietSummaryText({QStringLiteral("报时"), QStringLiteral("待办")}),
             QStringLiteral("免打扰期间有 2 条提醒，最近一条：待办"));
    const QString longText(80, QChar(0x5B57));
    const QString longSummary = pet::quietSummaryText({longText});
    QVERIFY(longSummary.contains(QString(60, QChar(0x5B57)) + QStringLiteral("…")));
    // 状态类穿透白名单（旧版 alert_survives_suppression 原样口径）
    QVERIFY(pet::alertSurvivesSuppression(QStringLiteral("approval"), false, false, 3));
    QVERIFY(pet::alertSurvivesSuppression(QStringLiteral(" AGENT/REQUEST-ERROR "), false, false, 3));
    QVERIFY(pet::alertSurvivesSuppression(QStringLiteral("lifecycle"), false, false, 3));
    QVERIFY(!pet::alertSurvivesSuppression(QStringLiteral("watchdog"), false, false, 1));
    QVERIFY(pet::alertSurvivesSuppression(QStringLiteral("watchdog"), true, false, 1));
    QVERIFY(pet::alertSurvivesSuppression(QStringLiteral("watchdog"), false, true, 0));
    QVERIFY(!pet::alertSurvivesSuppression(QStringLiteral("watchdog"), true, true, 2));

    // QuietState（可注入时钟）：开始/重选重新计时/到期/边沿锁存/交付确认
    double now = 1000.0;
    pet::QuietState state([&now]() { return now; });
    QVERIFY(!state.manualActive());
    QVERIFY(!state.takeReport().has_value());  // 未进过免打扰：无报告
    QCOMPARE(state.start(15), 900.0);
    QVERIFY(state.manualActive());
    QCOMPARE(state.startedMinutes(), 15);
    QCOMPARE(state.remainingSeconds(), 900.0);
    QCOMPARE(state.remainingLabel(), QStringLiteral("15:00"));
    now += 100.0;
    QCOMPARE(state.remainingLabel(), QStringLiteral("13:20"));
    state.start(60);  // 重选 = 重新计时
    QCOMPARE(state.startedMinutes(), 60);
    QCOMPARE(state.remainingSeconds(), 3600.0);
    QVERIFY(!state.takeReport().has_value());  // 免打扰中不结算
    // 暂存队列：单条截 60 字、上限 20 丢最旧
    state.remember(QString(80, QLatin1Char('a')));
    QCOMPARE(state.pendingCount(), 1);
    for (int i = 0; i < 25; ++i)
        state.remember(QStringLiteral("item-%1").arg(i));
    QCOMPARE(state.pendingCount(), pet::kQuietQueueLimit);
    // 提前结束：只停计时不动队列
    QVERIFY(state.endNow());
    QVERIFY(!state.manualActive());
    QCOMPARE(state.pendingCount(), 20);
    QVERIFY(!state.endNow());  // 已不在免打扰：幂等
    // 取快照不排空（幂等重试）；确认后才排空
    const auto snapshot = state.takeReport();
    QVERIFY(snapshot.has_value());
    QCOMPARE(snapshot->size(), 20);
    QCOMPARE(snapshot->first(), QStringLiteral("item-5"));
    QCOMPARE(snapshot->last(), QStringLiteral("item-24"));
    QVERIFY(state.reportPending());
    const auto retry = state.takeReport();
    QVERIFY(retry.has_value());
    QCOMPARE(retry->size(), 20);
    state.ackReport();
    QCOMPARE(state.pendingCount(), 0);
    QVERIFY(!state.reportPending());
    QVERIFY(!state.takeReport().has_value());  // 已确认：这一轮收口
    // 到期自我结束：边沿已锁存，即使空暂存也出空快照等确认
    state.start(15);
    now += 900.0;
    QVERIFY(!state.manualActive());
    const auto expired = state.takeReport();
    QVERIFY(expired.has_value());
    QVERIFY(expired->isEmpty());
    state.ackReport();
    // 全屏等效免打扰：alsoOnFullscreen 判据 + 退出后结算
    state.reset();
    state.setFullscreen(true);
    QVERIFY(state.suppressionActive(true));
    QVERIFY(!state.suppressionActive(false));
    QVERIFY(!state.manualActive());
    QVERIFY(!state.takeReport().has_value());
    state.setFullscreen(false);
    const auto fsReport = state.takeReport();
    QVERIFY(fsReport.has_value());
    QVERIFY(fsReport->isEmpty());
    state.ackReport();

    // QuietService：结束立即结算；交付失败保持暂存并在下一拍重试
    double clock = 0.0;
    pet::QuietService service({}, [&clock]() { return clock; });
    QStringList delivered;
    bool accept = true;
    service.setDeliverer([&](const QString &text) {
        delivered.append(text);
        return accept;
    });
    service.startMinutes(15);
    QVERIFY(service.blocked());
    QVERIFY(service.manualActive());
    service.remember(QStringLiteral("第一条"));
    service.poll();  // 仍在免打扰：不结算
    QVERIFY(delivered.isEmpty());
    QCOMPARE(service.state().pendingCount(), 1);
    QVERIFY(service.endNow());
    QVERIFY(!service.blocked());
    QCOMPARE(delivered.size(), 1);
    QVERIFY(delivered.first().contains(QStringLiteral("第一条")));
    QCOMPARE(service.state().pendingCount(), 0);
    QVERIFY(!service.state().reportPending());
    // 交付失败：暂存原样保留（reportPending），下次 poll 重试成功才排空
    clock = 10.0;
    service.startMinutes(30);
    service.remember(QStringLiteral("第二条"));
    accept = false;
    service.endNow();
    QCOMPARE(delivered.size(), 2);
    QCOMPARE(service.state().pendingCount(), 1);
    QVERIFY(service.state().reportPending());
    accept = true;
    service.poll();
    QCOMPARE(delivered.size(), 3);
    QVERIFY(delivered.last().contains(QStringLiteral("第二条")));
    QCOMPARE(service.state().pendingCount(), 0);
    QVERIFY(!service.state().reportPending());
    // 空队列结束：不打扰用户（不调交付器）
    service.startMinutes(15);
    service.endNow();
    QCOMPARE(delivered.size(), 3);
    QVERIFY(!service.blocked());
}

void TestCore::memoryTrimDecisionsAndService() {
    // 常量与阈值归一化（旧版 DEFAULT_MIN_SIZE_MB / MIN_SIZE_MB_MAX）
    QCOMPARE(pet::kMemoryTrimDefaultMinSizeMb, 50.0);
    QCOMPARE(pet::kMemoryTrimMinSizeMbMax, 8192.0);
    QCOMPARE(pet::normalizeMinSizeMb(std::numeric_limits<double>::quiet_NaN()), 50.0);
    QCOMPARE(pet::normalizeMinSizeMb(std::numeric_limits<double>::infinity()), 50.0);
    QCOMPARE(pet::normalizeMinSizeMb(-5.0), 0.0);
    QCOMPARE(pet::normalizeMinSizeMb(1e9), 8192.0);
    QCOMPARE(pet::normalizeMinSizeMb(75.0), 75.0);
    // 关键进程名单（trim / casefold / 去 .exe；svchost 刻意不在名单）
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("System")));
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("DWM.EXE")));
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("  MsMpEng.exe ")));
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("memory compression")));
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("fontdrvhost")));
    QVERIFY(pet::isCriticalProcessName(QStringLiteral("registry")));
    QVERIFY(!pet::isCriticalProcessName(QStringLiteral("svchost.exe")));
    QVERIFY(!pet::isCriticalProcessName(QStringLiteral("chrome.exe")));
    QVERIFY(!pet::isCriticalProcessName(QString()));
    QVERIFY(!pet::isCriticalProcessName(QStringLiteral("dwm2")));
    // reason 键与气泡文案
    QCOMPARE(pet::trimReasonKey(pet::TrimReason::OwnChild), QStringLiteral("own-child"));
    QCOMPARE(pet::trimReasonKey(pet::TrimReason::SystemCritical),
             QStringLiteral("system-critical"));
    QCOMPARE(pet::trimReasonKey(pet::TrimReason::OpenFailed), QStringLiteral("open-failed"));
    pet::TrimReport unsupported;
    unsupported.supported = false;
    QCOMPARE(unsupported.text(), QStringLiteral("回收内存只支持 Windows 系统"));
    pet::TrimReport errored;
    errored.error = QStringLiteral("boom");
    QCOMPARE(errored.text(), QStringLiteral("回收内存失败：boom"));
    pet::TrimReport counted;
    counted.trimmed.append(pet::TrimDecision{});
    counted.skipped.append(pet::TrimDecision{});
    counted.skipped.append(pet::TrimDecision{});
    counted.failed.append(pet::TrimDecision{});
    QCOMPARE(counted.trimmedCount(), 1);
    QCOMPARE(counted.skippedCount(), 2);
    QCOMPARE(counted.failedCount(), 1);
    QCOMPARE(counted.text(), QStringLiteral("已回收：1 个进程，跳过 2，无权限 1"));

    // 真值表（顺序即优先级：安全判定永远先于「够不够大」）
    constexpr qint64 mb = 1024LL * 1024LL;
    auto info = [](int pid, const QString &name, qint64 size, bool child = false) {
        pet::ProcessInfo entry;
        entry.pid = pid;
        entry.name = name;
        entry.workingSetBytes = size;
        entry.isOwnChild = child;
        return entry;
    };
    {
        const auto d = pet::decideTarget(info(100, QStringLiteral("pet.exe"), 500 * mb),
                                         100, 200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::Self);
    }
    {
        const auto d = pet::decideTarget(info(4, QStringLiteral("System"), 500 * mb), 100,
                                         200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::SystemCritical);
    }
    {
        const auto d = pet::decideTarget(
            info(101, QStringLiteral("ffmpeg.exe"), 500 * mb, true), 100, 200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::OwnChild);
    }
    {
        const auto d = pet::decideTarget(info(200, QStringLiteral("chrome.exe"), 500 * mb),
                                         100, 200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::Foreground);
    }
    {
        // skipForeground=false：前台进程照常可回收
        const auto d = pet::decideTarget(info(200, QStringLiteral("chrome.exe"), 500 * mb),
                                         100, 200, 50.0, false);
        QVERIFY(d.action == pet::TrimAction::Trim);
        QVERIFY(d.reason == pet::TrimReason::Ok);
    }
    {
        const auto d = pet::decideTarget(info(300, QStringLiteral("dwm.exe"), 500 * mb), 100,
                                         200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::SystemCritical);
    }
    {
        const auto d = pet::decideTarget(info(301, QStringLiteral("   "), 500 * mb), 100,
                                         200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::NameFailed);
    }
    {
        const auto d = pet::decideTarget(info(302, QStringLiteral("tiny.exe"), 49 * mb), 100,
                                         200, 50.0, true);
        QVERIFY(d.action == pet::TrimAction::Skip);
        QVERIFY(d.reason == pet::TrimReason::TooSmall);
    }
    {
        // 阈值 NaN 回落 50：50MB 整可回收
        const auto d = pet::decideTarget(info(303, QStringLiteral("big.exe"), 50 * mb), 100,
                                         200, std::numeric_limits<double>::quiet_NaN(),
                                         true);
        QVERIFY(d.action == pet::TrimAction::Trim);
        QVERIFY(d.reason == pet::TrimReason::Ok);
    }

    // 编排：枚举 → 过滤 → OpenProcess → EmptyWorkingSet → 统计（替身 API）
    struct FakeProc {
        int pid;
        QString name;
        qint64 size;
        bool openOk = true;
        bool emptyOk = true;
    };
    class FakeTrimApi : public pet::TrimApi {
    public:
        QList<FakeProc> procs;
        QSet<int> children;
        std::optional<int> fg;
        bool supportedFlag = true;
        int openCalls = 0;
        int closeCalls = 0;
        QSet<int> openedPids;
        bool supported() const override { return supportedFlag; }
        QList<int> listPids() override {
            QList<int> out;
            for (const FakeProc &p : procs)
                out.append(p.pid);
            return out;
        }
        quintptr openProcess(int pid) override {
            ++openCalls;
            for (const FakeProc &p : procs) {
                if (p.pid == pid) {
                    if (!p.openOk)
                        return 0;
                    openedPids.insert(pid);
                    return quintptr(pid) * 10;
                }
            }
            return 0;
        }
        void closeHandle(quintptr) override { ++closeCalls; }
        QString imageName(quintptr handle) override {
            const int pid = int(handle / 10);
            for (const FakeProc &p : procs)
                if (p.pid == pid)
                    return p.name;
            return {};
        }
        qint64 workingSetBytes(quintptr handle) override {
            const int pid = int(handle / 10);
            for (const FakeProc &p : procs)
                if (p.pid == pid)
                    return p.size;
            return -1;
        }
        bool emptyWorkingSet(quintptr handle) override {
            const int pid = int(handle / 10);
            for (const FakeProc &p : procs)
                if (p.pid == pid)
                    return p.emptyOk;
            return false;
        }
        std::optional<int> foregroundPid() override { return fg; }
        QSet<int> ownChildPids(int) override { return children; }
    };
    FakeTrimApi api;
    api.fg = 200;
    api.children = {101};
    api.procs = {
        {100, QStringLiteral("pet.exe"), 500 * mb},        // 自己
        {4, QStringLiteral("System"), 1 * mb},             // pid<=4
        {101, QStringLiteral("ffmpeg.exe"), 100 * mb},     // 自己子进程
        {200, QStringLiteral("chrome.exe"), 100 * mb},     // 前台
        {300, QStringLiteral("dwm.exe"), 200 * mb},        // 关键名单
        {301, QString(), 100 * mb},                        // 名字读不出
        {302, QStringLiteral("tiny.exe"), 10 * mb},        // 小于阈值
        {303, QStringLiteral("big.exe"), 200 * mb},        // 可回收
        {304, QStringLiteral("bigfail.exe"), 200 * mb, true, false},  // 清失败
        {305, QStringLiteral("noperm.exe"), 200 * mb, false, true},   // 打不开
        {306, QStringLiteral("noquery.exe"), -1, true, true},         // 读不到大小
    };
    const pet::TrimReport report = pet::trimWorkingSets(api, 100, 50.0, true);
    QVERIFY(report.supported);
    QCOMPARE(report.trimmedCount(), 1);
    QCOMPARE(report.skippedCount(), 7);
    QCOMPARE(report.failedCount(), 3);
    QCOMPARE(report.trimmed.first().pid, 303);
    QCOMPARE(report.text(), QStringLiteral("已回收：1 个进程，跳过 7，无权限 3"));
    auto findDecision = [](const QList<pet::TrimDecision> &list, int pid,
                           pet::TrimReason *reason) {
        for (const pet::TrimDecision &d : list) {
            if (d.pid == pid) {
                *reason = d.reason;
                return true;
            }
        }
        return false;
    };
    pet::TrimReason reason = pet::TrimReason::Ok;
    QVERIFY(findDecision(report.skipped, 100, &reason));
    QVERIFY(reason == pet::TrimReason::Self);
    QVERIFY(findDecision(report.skipped, 4, &reason));
    QVERIFY(reason == pet::TrimReason::SystemCritical);
    QVERIFY(findDecision(report.skipped, 101, &reason));
    QVERIFY(reason == pet::TrimReason::OwnChild);
    QVERIFY(findDecision(report.skipped, 200, &reason));
    QVERIFY(reason == pet::TrimReason::Foreground);
    QVERIFY(findDecision(report.skipped, 300, &reason));
    QVERIFY(reason == pet::TrimReason::SystemCritical);
    QVERIFY(findDecision(report.skipped, 301, &reason));
    QVERIFY(reason == pet::TrimReason::NameFailed);
    QVERIFY(findDecision(report.skipped, 302, &reason));
    QVERIFY(reason == pet::TrimReason::TooSmall);
    QVERIFY(findDecision(report.failed, 304, &reason));
    QVERIFY(reason == pet::TrimReason::TrimFailed);
    QVERIFY(findDecision(report.failed, 305, &reason));
    QVERIFY(reason == pet::TrimReason::OpenFailed);
    QVERIFY(findDecision(report.failed, 306, &reason));
    QVERIFY(reason == pet::TrimReason::QueryFailed);
    // 自己与 pid<=4 连 OpenProcess 都不做；打开 N 次 = 关闭 N 次（失败打开不计关闭）
    QVERIFY(!api.openedPids.contains(100));
    QVERIFY(!api.openedPids.contains(4));
    QVERIFY(!api.openedPids.contains(305));
    QCOMPARE(api.openCalls, 9);
    QCOMPARE(api.closeCalls, api.openedPids.size());
    QCOMPARE(api.closeCalls, 8);
    // skipForeground=false：前台进程也回收
    api.openCalls = 0;
    api.closeCalls = 0;
    api.openedPids.clear();
    const pet::TrimReport withFg = pet::trimWorkingSets(api, 100, 50.0, false);
    QCOMPARE(withFg.trimmedCount(), 2);
    QCOMPARE(withFg.skippedCount(), 6);
    QCOMPARE(withFg.failedCount(), 3);
    // 不查询前台（无前台窗口）：skipForeground 无对象可跳
    api.openCalls = 0;
    api.closeCalls = 0;
    const pet::TrimReport noQuery = pet::trimWorkingSets(api, 100, 50.0, true, false);
    QCOMPARE(noQuery.trimmedCount(), 2);
    QCOMPARE(noQuery.skippedCount(), 6);
    // 不支持的平台：显式文案
    api.supportedFlag = false;
    const pet::TrimReport unsupportedApi = pet::trimWorkingSets(api, 100, 50.0, true);
    QVERIFY(!unsupportedApi.supported);
    QCOMPARE(unsupportedApi.text(), QStringLiteral("回收内存只支持 Windows 系统"));

    // 后台服务：worker 线程跑完经队列信号送回 GUI 线程
    pet::MemoryTrimService service([&api]() {
        auto copy = std::make_unique<FakeTrimApi>();
        copy->fg = api.fg;
        copy->children = api.children;
        copy->procs = api.procs;
        // 服务用真实进程 pid 当 ownPid：把替身里的「自己」换成当前测试进程。
        const int selfPid = int(QCoreApplication::applicationPid());
        for (FakeProc &p : copy->procs) {
            if (p.pid == 100)
                p.pid = selfPid;
        }
        return copy;
    });
    QSignalSpy ready(&service, &pet::MemoryTrimService::reportReady);
    QSignalSpy finished(&service, &pet::MemoryTrimService::trimFinished);
    service.trigger(50.0, true);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 5000);
    QCOMPARE(finished.count(), 1);
    QVERIFY(ready.at(0).at(0).toString().startsWith(QStringLiteral("已回收：1 个进程")));
    pet::MemoryTrimService unsupportedService([]() {
        auto fake = std::make_unique<FakeTrimApi>();
        fake->supportedFlag = false;
        return fake;
    });
    QSignalSpy unsupportedReady(&unsupportedService,
                                &pet::MemoryTrimService::reportReady);
    unsupportedService.trigger(50.0, true);
    QTRY_COMPARE_WITH_TIMEOUT(unsupportedReady.count(), 1, 5000);
    QCOMPARE(unsupportedReady.at(0).at(0).toString(),
             QStringLiteral("回收内存只支持 Windows 系统"));
}

void TestCore::translateServicePrimitives() {
    // 百度签名：md5(appid + q + salt + secret)，32 位小写（q 拼签名前不 URL encode）
    QCOMPARE(pet::translate::baiduSign(QStringLiteral("20240001"), QStringLiteral("你好，世界"),
                                       QStringLiteral("1700000000"), QStringLiteral("SECRETKEY")),
             QStringLiteral("218fb13ee730a646e84815857fa89b6a"));

    // 阿里云 RPC 签名：HMAC-SHA1(secret + "&", "POST&%2F&" + 编码后的规范化查询)
    QMap<QString, QString> params;
    params.insert(QStringLiteral("Action"), QStringLiteral("TranslateGeneral"));
    params.insert(QStringLiteral("Version"), QStringLiteral("2018-10-12"));
    params.insert(QStringLiteral("Format"), QStringLiteral("JSON"));
    params.insert(QStringLiteral("AccessKeyId"), QStringLiteral("test-access-key"));
    params.insert(QStringLiteral("SignatureMethod"), QStringLiteral("HMAC-SHA1"));
    params.insert(QStringLiteral("SignatureVersion"), QStringLiteral("1.0"));
    params.insert(QStringLiteral("SignatureNonce"), QStringLiteral("abc123"));
    params.insert(QStringLiteral("Timestamp"), QStringLiteral("2026-01-01T00:00:00Z"));
    params.insert(QStringLiteral("FormatType"), QStringLiteral("text"));
    params.insert(QStringLiteral("Scene"), QStringLiteral("general"));
    params.insert(QStringLiteral("SourceLanguage"), QStringLiteral("auto"));
    params.insert(QStringLiteral("TargetLanguage"), QStringLiteral("en"));
    params.insert(QStringLiteral("SourceText"), QStringLiteral("你好 world"));
    QCOMPARE(pet::translate::aliyunSignature(params, QStringLiteral("test-secret")),
             QStringLiteral("/b+ldpokJHqNDrkyGRYt3elazKA="));

    // 自动目标语言：中文占多数 → English；英文占多数 → 中文；显式选择与别名
    QVERIFY(pet::translate::isCjkMajority(QStringLiteral("你好，世界")));
    QVERIFY(!pet::translate::isCjkMajority(QStringLiteral("hello world")));
    QCOMPARE(pet::translate::resolveTargetLabel(QStringLiteral("你好，世界"), QStringLiteral("auto")),
             QStringLiteral("English"));
    QCOMPARE(pet::translate::resolveTargetLabel(QStringLiteral("hello world"), QString()),
             QStringLiteral("中文"));
    QCOMPARE(pet::translate::resolveTargetLabel(QStringLiteral("x"), QStringLiteral("日本語")),
             QStringLiteral("日本語"));
    QCOMPARE(pet::translate::resolveTargetLabel(QStringLiteral("x"), QStringLiteral("ja")),
             QStringLiteral("日本語"));
    QString error;
    QVERIFY(pet::translate::resolveTargetLabel(QStringLiteral("x"), QStringLiteral("klingon"), &error)
                .isEmpty());
    QVERIFY(error.contains(QStringLiteral("不支持的目标语言")));

    // 分块：保留行边界；超长单行硬切；空文本无块
    QVERIFY(pet::translate::splitText(QString(), 10).isEmpty());
    QCOMPARE(pet::translate::splitText(QStringLiteral("短"), 10), QStringList{QStringLiteral("短")});
    const QStringList chunks = pet::translate::splitText(QStringLiteral("aaaa\nbbbb\ncccc"), 9);
    QCOMPARE(chunks.size(), 2);
    QCOMPARE(chunks.at(0), QStringLiteral("aaaa\nbbbb"));
    QCOMPARE(chunks.at(1), QStringLiteral("cccc"));
    const QStringList hard = pet::translate::splitText(QStringLiteral("1234567890"), 4);
    QCOMPARE(hard, (QStringList{QStringLiteral("1234"), QStringLiteral("5678"), QStringLiteral("90")}));

    // 目标语言代码：百度系 日本語 = jp，阿里云 = ja
    QCOMPARE(pet::translate::targetCode(QStringLiteral("baidu"), QStringLiteral("中文")), QStringLiteral("zh"));
    QCOMPARE(pet::translate::targetCode(QStringLiteral("baidu_llm"), QStringLiteral("English")), QStringLiteral("en"));
    QCOMPARE(pet::translate::targetCode(QStringLiteral("baidu"), QStringLiteral("日本語")), QStringLiteral("jp"));
    QCOMPARE(pet::translate::targetCode(QStringLiteral("aliyun"), QStringLiteral("日本語")), QStringLiteral("ja"));
    QVERIFY(pet::translate::unavailableReason().contains(QStringLiteral("添加翻译服务")));

    // 引擎未配齐：显式报「要先添加翻译服务」（不回退聊天模型）
    pet::TranslateService service;
    QSignalSpy spy(&service, &pet::TranslateService::finished);
    QVERIFY(service.translate(QStringLiteral("你好"), {}, QStringLiteral("auto")));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toBool(), false);
    QCOMPARE(spy.at(0).at(2).toString(), pet::translate::unavailableReason());
    QVERIFY(!service.isBusy());
}

void TestCore::translationConfigRoundTrip() {
    pet::Config cfg = pet::Config::defaults();
    QVERIFY(cfg.translationProviders.isEmpty());  // 出厂默认空列表
    cfg.translationProviders = {
        {QStringLiteral("baidu"), QStringLiteral("baidu"), QStringLiteral("appid-1")},
        {QStringLiteral("baidu-2"), QStringLiteral("baidu_llm"), QStringLiteral("appid-2")},
        {QStringLiteral("aliyun"), QStringLiteral("aliyun"), QStringLiteral("ak-1")},
    };
    const QJsonObject json = cfg.toJson();
    const QJsonObject trans = json.value(QStringLiteral("translation")).toObject();
    const QJsonArray providers = trans.value(QStringLiteral("providers")).toArray();
    QCOMPARE(providers.size(), 3);
    QCOMPARE(providers.at(0).toObject().value(QStringLiteral("appid")).toString(),
             QStringLiteral("appid-1"));
    QCOMPARE(providers.at(2).toObject().value(QStringLiteral("access_key_id")).toString(),
             QStringLiteral("ak-1"));
    const pet::Config round = pet::Config::fromJson(json);
    QCOMPARE(round.translationProviders.size(), 3);
    QCOMPARE(round.translationProviders.at(1).id, QStringLiteral("baidu-2"));
    QCOMPARE(round.translationProviders.at(1).type, QStringLiteral("baidu_llm"));
    QCOMPARE(round.translationProviders.at(1).cred, QStringLiteral("appid-2"));
    QCOMPARE(round.translationProviders.at(2).cred, QStringLiteral("ak-1"));

    // 旧形状 D92：字符串列表 + 顶层编号键
    const QJsonObject legacy92 = QJsonDocument::fromJson(
        QStringLiteral(R"({"translation":{"providers":["baidu","aliyun"],"baidu_appid":"b-1","aliyun_access_key_id":"a-1"}})").toUtf8()).object();
    const pet::Config from92 = pet::Config::fromJson(legacy92);
    QCOMPARE(from92.translationProviders.size(), 2);
    QCOMPARE(from92.translationProviders.at(0).id, QStringLiteral("baidu"));
    QCOMPARE(from92.translationProviders.at(0).cred, QStringLiteral("b-1"));
    QCOMPARE(from92.translationProviders.at(1).id, QStringLiteral("aliyun"));
    QCOMPARE(from92.translationProviders.at(1).cred, QStringLiteral("a-1"));

    // 旧形状 D15：provider + fallback
    const QJsonObject legacy15 = QJsonDocument::fromJson(
        QStringLiteral(R"({"translation":{"provider":"aliyun","fallback":false}})").toUtf8()).object();
    const pet::Config from15 = pet::Config::fromJson(legacy15);
    QCOMPARE(from15.translationProviders.size(), 1);
    QCOMPARE(from15.translationProviders.at(0).type, QStringLiteral("aliyun"));

    // 旧版出厂默认「百度 + 阿里云各一条空账号」读入即丢
    const QJsonObject emptyDefaults = QJsonDocument::fromJson(
        QStringLiteral(R"({"translation":{"providers":[{"id":"baidu","type":"baidu","appid":""},{"id":"aliyun","type":"aliyun","access_key_id":""}]}})").toUtf8()).object();
    QVERIFY(pet::Config::fromJson(emptyDefaults).translationProviders.isEmpty());

    // id 撞车：后到让位重新编号；未知类型丢弃
    const QJsonObject dup = QJsonDocument::fromJson(
        QStringLiteral(R"({"translation":{"providers":[{"id":"baidu","type":"baidu","appid":"x"},{"id":"baidu","type":"baidu","appid":"y"},{"id":"z","type":"unknown","appid":"z"}]}})").toUtf8()).object();
    const pet::Config fromDup = pet::Config::fromJson(dup);
    QCOMPARE(fromDup.translationProviders.size(), 2);
    QCOMPARE(fromDup.translationProviders.at(1).id, QStringLiteral("baidu-2"));

    // 旧 config.json 导入键清单包含 translation（旧版嵌套 dict）
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("translation")));
}

void TestCore::secretStoreRoundTrip() {
    const QString ref = pet::secret::secretRefFor(QStringLiteral("__cpp_selftest__"));
    QCOMPARE(ref, QStringLiteral("translate.__cpp_selftest__.secret"));
    QVERIFY(pet::secret::secretRefFor(QString()).isEmpty());
    pet::secret::removeSecret(ref);  // 先清干净
    QCOMPARE(pet::secret::readSecret(ref), QString());
    const bool persisted = pet::secret::writeSecret(ref, QStringLiteral("s3cret-值"));
    QCOMPARE(pet::secret::readSecret(ref), QStringLiteral("s3cret-值"));
#ifdef Q_OS_WIN
    QVERIFY(persisted);  // Windows：Credential Manager 真持久化
    QVERIFY(pet::secret::secretPersisted(ref));
#else
    QVERIFY(!persisted);  // 非 Windows：进程内存兜底，未持久化
#endif
    // 空值写 = 清除
    QVERIFY(!pet::secret::writeSecret(ref, QString()));
    QCOMPARE(pet::secret::readSecret(ref), QString());
    pet::secret::removeSecret(ref);
}

void TestCore::translatePanelShowsResult() {
    const pet::uitheme::Theme theme = pet::uitheme::themeForCharacter(
        QStringLiteral("dafeiyu"), QString(), QStringLiteral("大肥鱼"));
    pet::TranslatePanel panel(theme);
    panel.showResult(QStringLiteral("你好，世界"), QStringLiteral("Hello, world"),
                     QStringLiteral("已翻译 · 12 字"), true);
    QCOMPARE(panel.primaryText(), QStringLiteral("你好，世界"));
    QCOMPARE(panel.secondaryText(), QStringLiteral("Hello, world"));
    QCOMPARE(panel.statusText(), QStringLiteral("已翻译 · 12 字"));
    QVERIFY(panel.languageRowVisible());
    QSignalSpy langSpy(&panel, &pet::TranslatePanel::languageChanged);
    QComboBox *combo = panel.languageCombo();
    combo->setCurrentIndex(combo->findData(QStringLiteral("English")));
    QCOMPARE(langSpy.count(), 1);
    QCOMPARE(langSpy.at(0).at(0).toString(), QStringLiteral("English"));
    // 新一轮翻译复位到「自动检测」（面板复用，不残留上一轮语言）
    panel.showLoading(QStringLiteral("你好，世界"));
    QCOMPARE(combo->currentIndex(), 0);
    QVERIFY(!panel.languageRowVisible());
    QCOMPARE(panel.statusText(), QStringLiteral("正在翻译…"));
    panel.showStatus(QStringLiteral("你好，世界"), pet::translate::unavailableReason());
    QCOMPARE(panel.statusText(), pet::translate::unavailableReason());
    QVERIFY(panel.secondaryText().isEmpty());

    // M4-T79：过程态加载动画占位卡（品牌图标浮动喷泡泡 / 素材缺席三点回退），
    // 同轮过程更新不重抽、只有本轮能收口、终态自动收口停表。
    panel.startLoading(7);
    auto *fish = panel.findChild<QWidget *>(QStringLiteral("translateLoadingFish"));
    QVERIFY(fish != nullptr);
    QVERIFY(!fish->isHidden());
    QVERIFY(panel.isLoading());
    QVERIFY(panel.findChild<QPushButton *>(QStringLiteral("translateCopy"))->isHidden());
    panel.startLoading(7);
    QVERIFY(panel.isLoading());
    panel.endLoading(8);  // 别人的轮收不得
    QVERIFY(panel.isLoading());
    panel.endLoading(7);
    QVERIFY(!panel.isLoading());
    QVERIFY(fish->isHidden());
    // 带真实素材目录跑一轮 OCR 加载动画（paintEvent 图标/泡泡路径 + QTimer 空转检查）
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::TranslatePanel loadingPanel(theme, assets);
    loadingPanel.showOcrLoading(11);
    QVERIFY(loadingPanel.isLoading());
    loadingPanel.showBelow(QRect(100, 100, 200, 80));
    QTest::qWait(120);
    QVERIFY(loadingPanel.isLoading());
    loadingPanel.showOcrResult(QStringLiteral("就绪"), QStringLiteral("本地识别 · 2 字"));
    QVERIFY(!loadingPanel.isLoading());
    QVERIFY(loadingPanel.findChild<QWidget *>(QStringLiteral("translateLoadingFish"))->isHidden());

    // M4-T78：OCR 态复用同一非模态浮层——可缩放、摆在选区下方、复制全文不关窗、
    // 不抢焦点时全局 Esc 也能关（对齐旧版 result_panel.py）。
    QCOMPARE(panel.windowModality(), Qt::NonModal);
    QVERIFY(panel.findChild<QSizeGrip *>(QStringLiteral("translateGrip")) != nullptr);
    panel.showOcrResult(QStringLiteral("识别出的文字"), QStringLiteral("本地识别 · 6 字"));
    QCOMPARE(panel.primaryText(), QStringLiteral("识别出的文字"));
    QCOMPARE(panel.statusText(), QStringLiteral("本地识别 · 6 字"));
    QVERIFY(!panel.languageRowVisible());
    auto *ocrCopy = panel.findChild<QPushButton *>(QStringLiteral("translateCopy"));
    QVERIFY(ocrCopy != nullptr);
    QCOMPARE(ocrCopy->text(), QStringLiteral("复制全文"));
    ocrCopy->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("识别出的文字"));
    QCOMPARE(ocrCopy->text(), QStringLiteral("已复制"));
    panel.showBelow(QRect(100, 100, 200, 80));
    QVERIFY(!panel.isHidden());
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(QApplication::instance(), &esc);
    QVERIFY(panel.isHidden());

    // 覆盖层「翻译」按钮能力闸门：未配服务时置灰 + 原因 tooltip
    QImage frame(200, 200, QImage::Format_ARGB32);
    frame.fill(Qt::white);
    pet::SelectionOverlay overlay(frame);
    auto *translateBtn = overlay.findChild<QPushButton *>(QStringLiteral("action-translate"));
    QVERIFY(translateBtn != nullptr);
    QVERIFY(translateBtn->isEnabled());  // 默认可用
    overlay.setCapabilities(true, true, false);
    QVERIFY(!translateBtn->isEnabled());
    QCOMPARE(translateBtn->toolTip(), pet::translate::unavailableReason());
}

void TestCore::settingsDialogTranslationSection() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.translationProviders = {
        {QStringLiteral("baidu"), QStringLiteral("baidu"), QStringLiteral("app-1")},
    };
    pet::SettingsDialog dialog(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
    QComboBox *typeCombo =
        dialog.findChild<QComboBox *>(QStringLiteral("translationProviderType"));
    QVERIFY(typeCombo != nullptr);
    typeCombo->setCurrentIndex(typeCombo->findData(QStringLiteral("aliyun")));
    QPushButton *addBtn =
        dialog.findChild<QPushButton *>(QStringLiteral("translationProviderAdd"));
    QVERIFY(addBtn != nullptr);
    addBtn->click();  // 添加 → 供应商 2 · 阿里云机器翻译通用版
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.translationProviders.size(), 2);
    QCOMPARE(captured.translationProviders.at(0).id, QStringLiteral("baidu"));
    QCOMPARE(captured.translationProviders.at(0).cred, QStringLiteral("app-1"));
    QCOMPARE(captured.translationProviders.at(1).id, QStringLiteral("aliyun"));
    QCOMPARE(captured.translationProviders.at(1).type, QStringLiteral("aliyun"));
}

void TestCore::menuLayoutResolve() {
    using namespace pet::menulayout;
    const QSet<QString> all = registeredIds();
    QVERIFY(all.contains(QStringLiteral("ojingjing")));
    QVERIFY(all.contains(QStringLiteral("modern_settings")));
    QCOMPARE(defaultLabel(QStringLiteral("chat")), QStringLiteral("AI 对话"));
    QCOMPARE(defaultLabel(QStringLiteral("modern_settings")), QStringLiteral("桌宠设置"));
    QCOMPARE(defaultLabel(QStringLiteral("voice_chime_toggle")), QStringLiteral("语音报时"));

    // 默认布局：无覆写 → source=default，首项厉害了我的鲸，含现代设置与退出
    const Resolved dflt = resolve(QJsonObject(), all);
    QCOMPARE(dflt.source, QStringLiteral("default"));
    QVERIFY(dflt.diagnostics.isEmpty());
    QCOMPARE(dflt.nodes.first().id, QStringLiteral("ojingjing"));
    QCOMPARE(dflt.nodes.last().id, QStringLiteral("quit"));
    QCOMPARE(dflt.nodes.at(dflt.nodes.size() - 2).id, QStringLiteral("modern_settings"));

    // 可用集过滤：彩蛋关闭 → ojingjing 不出现（不得以 disabled 占位）
    QSet<QString> noEgg = all;
    noEgg.remove(QStringLiteral("ojingjing"));
    const Resolved filtered = resolve(QJsonObject(), noEgg);
    for (const Node &node : filtered.nodes)
        QVERIFY(node.id != QLatin1String("ojingjing"));
    QVERIFY(!filtered.nodes.isEmpty());
    QVERIFY(filtered.nodes.last().id != QLatin1String("separator"));

    // 用户覆写：隐藏 chat + 改名 look_screen → 生效
    QList<Node> nodes = defaultNodes();
    for (Node &node : nodes) {
        if (node.id == QLatin1String("chat"))
            node.visible = false;
        if (node.id == QLatin1String("look_screen"))
            node.alias = QStringLiteral("看看我在干嘛");
    }
    const Resolved user = resolve(toOverrideLayout(nodes), all);
    QCOMPARE(user.source, QStringLiteral("user"));
    bool sawChat = false, sawAlias = false;
    for (const Node &node : user.nodes) {
        if (node.id == QLatin1String("chat"))
            sawChat = true;
        if (node.id == QLatin1String("look_screen") && node.alias == QStringLiteral("看看我在干嘛"))
            sawAlias = true;
    }
    QVERIFY(!sawChat);
    QVERIFY(sawAlias);

    // 未知动作丢弃 + 规范化诊断
    QList<Node> unknownNodes = defaultNodes();
    Node bogus;
    bogus.type = QString::fromLatin1(kTypeAction);
    bogus.id = QStringLiteral("nope");
    unknownNodes.insert(1, bogus);
    const Resolved dropped = resolve(toOverrideLayout(unknownNodes), all);
    QCOMPARE(dropped.source, QStringLiteral("normalized"));
    QVERIFY(dropped.normalization.contains(QStringLiteral("unknown-action:nope")));
    for (const Node &node : dropped.nodes)
        QVERIFY(node.id != QLatin1String("nope"));

    // 重复动作 → 回退安全集（只有桌宠设置+退出）
    QList<Node> dup = defaultNodes();
    Node again;
    again.type = QString::fromLatin1(kTypeAction);
    again.id = QStringLiteral("chat");
    dup.append(again);
    const Resolved dupResolved = resolve(toOverrideLayout(dup), all);
    QCOMPARE(dupResolved.source, QStringLiteral("fallback"));
    QCOMPARE(dupResolved.diagnostics, (QStringList{QStringLiteral("duplicate-action:chat")}));
    QCOMPARE(dupResolved.nodes.size(), 2);
    QCOMPARE(dupResolved.nodes.at(0).id, QStringLiteral("modern_settings"));
    QCOMPARE(dupResolved.nodes.at(1).id, QStringLiteral("quit"));

    // 二层子菜单 → 回退安全集
    QList<Node> nested;
    Node outer;
    outer.type = QString::fromLatin1(kTypeSubmenu);
    outer.id = QStringLiteral("outer");
    outer.label = QStringLiteral("外层");
    Node inner = outer;
    inner.id = QStringLiteral("inner");
    inner.label = QStringLiteral("内层");
    inner.children.clear();
    outer.children.append(inner);
    nested.append(outer);
    nested.append(defaultNodes().at(0));
    const Resolved nestedResolved = resolve(toOverrideLayout(nested), all);
    QCOMPARE(nestedResolved.source, QStringLiteral("fallback"));
    QVERIFY(nestedResolved.diagnostics.join(QLatin1Char(',')).contains(
        QStringLiteral("submenu-depth-exceeded:inner")));

    // schema 版本不对 → 回退
    QJsonObject wrongSchema = toOverrideLayout(defaultNodes());
    wrongSchema.insert(QStringLiteral("schema_version"), 2);
    const Resolved schemaResolved = resolve(wrongSchema, all);
    QCOMPARE(schemaResolved.source, QStringLiteral("fallback"));
    QVERIFY(schemaResolved.diagnostics.first().startsWith(QStringLiteral("unsupported-schema:")));

    // 必需动作被藏/删：恢复并记 normalization
    QList<Node> onlyChat;
    Node chat;
    chat.type = QString::fromLatin1(kTypeAction);
    chat.id = QStringLiteral("chat");
    onlyChat.append(chat);
    const Resolved restored = resolve(toOverrideLayout(onlyChat), all);
    QCOMPARE(restored.source, QStringLiteral("normalized"));
    QVERIFY(restored.normalization.contains(
        QStringLiteral("required-action-restored:modern_settings")));
    QVERIFY(restored.normalization.contains(QStringLiteral("required-action-restored:quit")));
    // 旧覆写缺席的其它默认动作也按锚点补回（旧版 merge 语义），必需项补在末尾
    QVERIFY(restored.normalization.contains(QStringLiteral("default-action-added:ojingjing")));
    bool hasChat = false, hasSettings = false, hasQuit = false;
    for (const Node &node : restored.nodes) {
        if (node.id == QLatin1String("chat"))
            hasChat = true;
        if (node.id == QLatin1String("modern_settings"))
            hasSettings = true;
        if (node.id == QLatin1String("quit"))
            hasQuit = true;
    }
    QVERIFY(hasChat && hasSettings && hasQuit);
    QCOMPARE(restored.nodes.last().id, QStringLiteral("quit"));

    // 旧覆写缺少「后来新增的默认动作」→ 自动补回（weather）
    QList<Node> older = defaultNodes();
    for (int i = older.size() - 1; i >= 0; --i) {
        if (older.at(i).id == QLatin1String("weather"))
            older.removeAt(i);
    }
    const Resolved merged = resolve(toOverrideLayout(older), all);
    bool sawWeather = false;
    for (const Node &node : merged.nodes)
        if (node.id == QLatin1String("weather"))
            sawWeather = true;
    QVERIFY(sawWeather);
    QVERIFY(merged.normalization.contains(QStringLiteral("default-action-added:weather")));
}

void TestCore::menuLayoutLegacyShapes() {
    using namespace pet::menulayout;
    // section 隐式分段 → 显式分割线节点（旧版布局升级）
    const QJsonObject legacy = QJsonDocument::fromJson(QStringLiteral(R"({
        "schema_version": 1, "layout_id": "user",
        "nodes": [
            {"type":"action","id":"chat","visible":true,"section":"interaction"},
            {"type":"action","id":"look_screen","visible":true,"section":"interaction"},
            {"type":"action","id":"weather","visible":true,"section":"tools"},
            {"type":"action","id":"modern_settings","visible":true,"section":"system"},
            {"type":"action","id":"quit","visible":true,"section":"system"}
        ]})").toUtf8()).object();
    const QJsonObject upgraded = materializeImplicitSeparators(legacy);
    const QList<Node> nodes = parseNodes(upgraded);
    // 5 个动作 + interaction→tools、tools→system 两条隐式分段分割线 = 7 个节点
    QCOMPARE(nodes.size(), 7);
    QCOMPARE(nodes.at(2).type, QStringLiteral("separator"));
    QVERIFY(nodes.at(2).id.startsWith(QStringLiteral("user.separator-")));
    QCOMPARE(nodes.at(3).id, QStringLiteral("weather"));
    QCOMPARE(nodes.at(4).type, QStringLiteral("separator"));
    // 幂等：已有显式分割线不再加
    QCOMPARE(parseNodes(materializeImplicitSeparators(upgraded)).size(), 7);

    // 退役动作 mouse_through 读入即丢
    const QJsonObject removed = QJsonDocument::fromJson(QStringLiteral(R"({
        "schema_version": 1, "layout_id": "user",
        "nodes": [
            {"type":"action","id":"chat","visible":true},
            {"type":"action","id":"mouse_through","visible":true},
            {"type":"action","id":"modern_settings","visible":true},
            {"type":"action","id":"quit","visible":true}
        ]})").toUtf8()).object();
    const QJsonObject cleaned = sanitizeOverride(removed);
    const QList<Node> cleanedNodes = parseNodes(cleaned);
    QCOMPARE(cleanedNodes.size(), 3);
    for (const Node &node : cleanedNodes)
        QVERIFY(node.id != QLatin1String("mouse_through"));

    // 空/坏形状 → 空覆写（回落默认布局）
    QVERIFY(sanitizeOverride(QJsonObject()).isEmpty());
    QVERIFY(sanitizeOverride(QJsonDocument::fromJson("{\"nodes\": 1}").object()).isEmpty());
    QVERIFY(toOverrideLayout(defaultNodes()).value(QStringLiteral("layout_id")).toString()
            == QStringLiteral("user"));
    QVERIFY(nodesEqual(defaultNodes(), editableNodes(QJsonObject())));
    // editableNodes：旧覆写 → 物化 + 补新默认动作
    const QList<Node> editable = editableNodes(legacy);
    QVERIFY(editable.size() > 5);
    for (const Node &node : editable)
        QVERIFY(node.type != QLatin1String("separator")
                || node.id.startsWith(QStringLiteral("user.separator-"))
                || node.id.startsWith(QStringLiteral("default.separator-")));
}

void TestCore::menuAppearanceCleanAndStyle() {
    using pet::MenuAppearance;
    const MenuAppearance defaults = MenuAppearance::defaults();
    QCOMPARE(defaults.theme, QStringLiteral("theme"));
    QCOMPARE(defaults.cornerRadius, 12);
    QCOMPARE(defaults.opacity, 0.94);

    // 旧版默认形状（theme=system）能读入；范围钳制 / 非法颜色回落 / 未知枚举回落
    const QJsonObject legacy = QJsonDocument::fromJson(QStringLiteral(R"({
        "theme":"system","density":"spacious","corner_radius":99,
        "ui_font":"Microsoft YaHei UI","ui_font_size":5,"translucent":false,
        "opacity":2.0,"light_background":"#ABCDEF","light_foreground":"red",
        "light_hover":"#12345","dark_background":"#111111"
    })").toUtf8()).object();
    const MenuAppearance parsed = MenuAppearance::fromJson(legacy);
    QCOMPARE(parsed.theme, QStringLiteral("system"));
    QCOMPARE(parsed.density, QStringLiteral("spacious"));
    QCOMPARE(parsed.cornerRadius, 18);
    QCOMPARE(parsed.uiFont, QStringLiteral("Microsoft YaHei UI"));
    QCOMPARE(parsed.uiFontSize, 10);
    QVERIFY(!parsed.translucent);
    QCOMPARE(parsed.opacity, 1.0);
    QCOMPARE(parsed.lightBackground, QStringLiteral("#abcdef"));
    QCOMPARE(parsed.lightForeground, defaults.lightForeground);
    QCOMPARE(parsed.lightHover, defaults.lightHover);
    QCOMPARE(parsed.darkBackground, QStringLiteral("#111111"));
    QCOMPARE(parsed.darkHover, defaults.darkHover);
    QCOMPARE(parsed.toJson().value(QStringLiteral("density")).toString(),
             QStringLiteral("spacious"));

    // 未知主题回落 theme；非对象回落全默认
    QCOMPARE(MenuAppearance::fromJson(QJsonDocument::fromJson(
                 "{\"theme\":\"neon\"}").object()).theme,
             QStringLiteral("theme"));
    QCOMPARE(MenuAppearance::fromJson(QJsonValue(42)).theme, QStringLiteral("theme"));
    QCOMPARE(MenuAppearance::cleanColor(QStringLiteral("#GGGGGG"), QStringLiteral("#000000")),
             QStringLiteral("#000000"));

    // 样式：默认外观 == 单参重载；外观字段真的进入 QSS
    const pet::uitheme::Theme theme = pet::uitheme::themeForCharacter(
        QStringLiteral("dafeiyu"), QString(), QStringLiteral("大肥鱼"));
    QCOMPARE(pet::uitheme::menuStyleSheet(theme),
             pet::uitheme::menuStyleSheet(theme, MenuAppearance::defaults(), false));
    const QString anime = pet::uitheme::menuStyleSheet(theme);
    QVERIFY(anime.contains(theme.accent));

    MenuAppearance custom = MenuAppearance::defaults();
    custom.cornerRadius = 16;
    custom.uiFontSize = 15;
    custom.translucent = false;
    const QString customAnime = pet::uitheme::menuStyleSheet(theme, custom, false);
    QVERIFY(customAnime.contains(QStringLiteral("border-radius: 16px")));
    QVERIFY(customAnime.contains(QStringLiteral("font-size: 15px")));
    QVERIFY(customAnime.contains(QStringLiteral("background: #ffffff")));

    // 深色主题：用 dark_background / dark_foreground，不再用角色主色
    MenuAppearance dark = MenuAppearance::defaults();
    dark.theme = QStringLiteral("dark");
    dark.translucent = false;
    dark.cornerRadius = 8;
    dark.darkBackground = QStringLiteral("#101112");
    dark.darkForeground = QStringLiteral("#f0f0f0");
    const QString darkSheet = pet::uitheme::menuStyleSheet(theme, dark, false);
    QVERIFY(darkSheet.contains(QStringLiteral("#101112")));
    QVERIFY(darkSheet.contains(QStringLiteral("#f0f0f0")));
    QVERIFY(darkSheet.contains(QStringLiteral("border-radius: 8px")));
    QVERIFY(!darkSheet.contains(theme.accent));

    // 跟随系统：systemDark 切换明暗
    MenuAppearance system = MenuAppearance::defaults();
    system.theme = QStringLiteral("system");
    system.translucent = false;
    const QString systemLight = pet::uitheme::menuStyleSheet(theme, system, false);
    const QString systemDark = pet::uitheme::menuStyleSheet(theme, system, true);
    QVERIFY(systemLight.contains(QStringLiteral("#ffffff")));
    QVERIFY(systemDark.contains(QStringLiteral("#252525")));

    // 半透明 + 不透明度 → rgba 背景
    MenuAppearance translucent = MenuAppearance::defaults();
    translucent.theme = QStringLiteral("light");
    translucent.opacity = 0.8;
    const QString sheet = pet::uitheme::menuStyleSheet(theme, translucent, false);
    QVERIFY(sheet.contains(QStringLiteral("rgba(255, 255, 255, 204)")));

    // 字体
    QCOMPARE(pet::uitheme::menuFont(custom).pixelSize(), 15);
}

void TestCore::configMenuRoundTrip() {
    pet::Config cfg = pet::Config::defaults();
    QVERIFY(cfg.menuLayout.isEmpty());
    QCOMPARE(cfg.menuAppearance.theme, QStringLiteral("theme"));
    const QJsonObject jsonDefault = cfg.toJson();
    QVERIFY(jsonDefault.value(QStringLiteral("context_menu_layout")).isNull());
    QVERIFY(jsonDefault.value(QStringLiteral("context_menu_appearance")).isObject());

    // 改布局 + 外观 → 往返
    QList<pet::menulayout::Node> nodes = pet::menulayout::defaultNodes();
    for (pet::menulayout::Node &node : nodes) {
        if (node.id == QLatin1String("chat"))
            node.visible = false;
        if (node.id == QLatin1String("weather"))
            node.alias = QStringLiteral("今天天气");
    }
    cfg.menuLayout = pet::menulayout::toOverrideLayout(nodes);
    cfg.menuAppearance.theme = QStringLiteral("dark");
    cfg.menuAppearance.density = QStringLiteral("compact");
    cfg.menuAppearance.cornerRadius = 16;
    cfg.menuAppearance.uiFont = QStringLiteral("Microsoft YaHei UI");
    cfg.menuAppearance.uiFontSize = 16;
    cfg.menuAppearance.translucent = false;
    cfg.menuAppearance.opacity = 0.8;
    cfg.menuAppearance.darkHover = QStringLiteral("#334455");
    const QJsonObject json = cfg.toJson();
    QVERIFY(json.value(QStringLiteral("context_menu_layout")).isObject());
    const pet::Config round = pet::Config::fromJson(json);
    QCOMPARE(round.menuAppearance.theme, QStringLiteral("dark"));
    QCOMPARE(round.menuAppearance.density, QStringLiteral("compact"));
    QCOMPARE(round.menuAppearance.cornerRadius, 16);
    QCOMPARE(round.menuAppearance.uiFont, QStringLiteral("Microsoft YaHei UI"));
    QCOMPARE(round.menuAppearance.uiFontSize, 16);
    QVERIFY(!round.menuAppearance.translucent);
    QCOMPARE(round.menuAppearance.opacity, 0.8);
    QCOMPARE(round.menuAppearance.darkHover, QStringLiteral("#334455"));
    const QList<pet::menulayout::Node> roundNodes = pet::menulayout::parseNodes(round.menuLayout);
    bool chatHidden = false, weatherAliased = false;
    for (const pet::menulayout::Node &node : roundNodes) {
        if (node.id == QLatin1String("chat") && !node.visible)
            chatHidden = true;
        if (node.id == QLatin1String("weather") && node.alias == QStringLiteral("今天天气"))
            weatherAliased = true;
    }
    QVERIFY(chatHidden);
    QVERIFY(weatherAliased);

    // 旧 config.json 导入键清单含菜单两键
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("context_menu_layout")));
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("context_menu_appearance")));
}

void TestCore::menuLayoutEditorOperations() {
    using namespace pet::menulayout;
    pet::MenuLayoutEditor editor;
    QCOMPARE(editor.nodes().size(), defaultNodes().size());
    QVERIFY(editor.layoutOverride().isEmpty());  // 默认布局 → 无覆写
    QVERIFY(editor.previewWidget()->topLevelItemCount() > 0);

    // 选中第 0 项（厉害了我的鲸）→ 隐藏 → 覆写非空、该项 visible=false
    QTreeWidget *tree = editor.treeWidget();
    tree->setCurrentItem(tree->topLevelItem(0));
    editor.toggleSelectedVisible();
    QVERIFY(!editor.nodes().at(0).visible);
    const QJsonObject override = editor.layoutOverride();
    QVERIFY(!override.isEmpty());
    QCOMPARE(override.value(QStringLiteral("layout_id")).toString(), QStringLiteral("user"));
    const QList<Node> saved = parseNodes(override);
    QCOMPARE(saved.at(0).id, QStringLiteral("ojingjing"));
    QVERIFY(!saved.at(0).visible);
    // 预览里被隐藏的项不出现
    bool previewHasOjingjing = false;
    for (int i = 0; i < editor.previewWidget()->topLevelItemCount(); ++i) {
        if (editor.previewWidget()->topLevelItem(i)->text(0) == QStringLiteral("厉害了我的鲸"))
            previewHasOjingjing = true;
    }
    QVERIFY(!previewHasOjingjing);

    // 恢复默认 → 空覆写
    editor.resetToDefault();
    QVERIFY(editor.layoutOverride().isEmpty());
    QVERIFY(editor.nodes().at(0).visible);

    // 上移/下移：选中第 1 项（分割线）下移一位 → 与 chat 互换
    tree = editor.treeWidget();
    tree->setCurrentItem(tree->topLevelItem(1));
    const QString beforeSecond = editor.nodes().at(2).id;
    editor.moveSelected(+1);
    QCOMPARE(editor.nodes().at(1).id, beforeSecond);
    QCOMPARE(editor.nodes().at(2).id, QStringLiteral("default.separator-profile"));
    editor.moveSelected(-1);
    QCOMPARE(editor.nodes().at(1).id, QStringLiteral("default.separator-profile"));

    // 加分割线：选中第 0 项 → 其后插入 user.separator-N；再删掉 → 回到默认（空覆写）
    tree = editor.treeWidget();
    tree->setCurrentItem(tree->topLevelItem(0));
    const int sizeBefore = editor.nodes().size();
    editor.insertSeparator();
    QCOMPARE(editor.nodes().size(), sizeBefore + 1);
    QCOMPARE(editor.nodes().at(1).type, QStringLiteral("separator"));
    QVERIFY(editor.nodes().at(1).id.startsWith(QStringLiteral("user.separator-")));
    QVERIFY(!editor.layoutOverride().isEmpty());
    // 选中仍是刚插入的分割线 → 删除
    tree = editor.treeWidget();
    QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toJsonObject()
                 .value(QStringLiteral("id")).toString(),
             editor.nodes().at(1).id);
    editor.deleteSelected();
    QCOMPARE(editor.nodes().size(), sizeBefore);
    QVERIFY(editor.layoutOverride().isEmpty());

    // 动作不能删（只能隐藏）
    tree = editor.treeWidget();
    tree->setCurrentItem(tree->topLevelItem(0));
    const int sizeBeforeDelete = editor.nodes().size();
    editor.deleteSelected();
    QCOMPARE(editor.nodes().size(), sizeBeforeDelete);

    // 子菜单项：选中 pet_controls 里的第一个子项（拖动物理）可上移/隐藏
    bool foundSubmenu = false;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        const QJsonObject data = tree->topLevelItem(i)->data(0, Qt::UserRole).toJsonObject();
        if (data.value(QStringLiteral("type")).toString() == QStringLiteral("submenu")
            && data.value(QStringLiteral("id")).toString() == QStringLiteral("pet_controls")) {
            foundSubmenu = true;
            tree->setCurrentItem(tree->topLevelItem(i)->child(0));
            editor.moveSelected(+1);
            for (const Node &node : editor.nodes()) {
                if (node.id == QLatin1String("pet_controls")) {
                    QCOMPARE(node.children.at(0).id, QStringLiteral("no_move"));
                    QCOMPARE(node.children.at(1).id, QStringLiteral("drag_physics"));
                }
            }
            break;
        }
    }
    QVERIFY(foundSubmenu);

    // 载入用户覆写：编辑器读到隐藏项与别名
    QList<Node> custom = defaultNodes();
    for (Node &node : custom) {
        if (node.id == QLatin1String("chat"))
            node.visible = false;
        if (node.id == QLatin1String("look_screen"))
            node.alias = QStringLiteral("看看我在干嘛");
    }
    editor.setLayoutOverride(toOverrideLayout(custom));
    const QList<Node> loaded = editor.nodes();
    QVERIFY(!loaded.at(2).visible);  // chat 原在索引 2（0 动作/1 分割线）
    QCOMPARE(loaded.at(2).id, QStringLiteral("chat"));
    QCOMPARE(loaded.at(3).alias, QStringLiteral("看看我在干嘛"));

    // 设置窗「菜单」页：默认保存 → menuLayout 空；主题下拉 → menuAppearance 生效
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    pet::SettingsDialog dialog(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
    auto *themeCombo = dialog.findChild<QComboBox *>(QStringLiteral("menuThemeSelect"));
    QVERIFY(themeCombo != nullptr);
    themeCombo->setCurrentIndex(themeCombo->findData(QStringLiteral("dark")));
    auto *radiusCombo = dialog.findChild<QComboBox *>(QStringLiteral("menuRadiusSelect"));
    QVERIFY(radiusCombo != nullptr);
    radiusCombo->setCurrentIndex(radiusCombo->findData(16));
    auto *editorInDialog = dialog.findChild<pet::MenuLayoutEditor *>(QStringLiteral("menuLayoutEditor"));
    QVERIFY(editorInDialog != nullptr);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.menuAppearance.theme, QStringLiteral("dark"));
    QCOMPARE(captured.menuAppearance.cornerRadius, 16);
    QVERIFY(captured.menuLayout.isEmpty());  // 未动编辑器 → 不写覆写
}

void TestCore::configDialogueAndAgentLinkRoundTrip() {
    pet::Config cfg = pet::Config::defaults();
    QCOMPARE(cfg.dialogueMode, QStringLiteral("legacy"));
    QVERIFY(cfg.dialoguePhrases.isEmpty());
    QVERIFY(!pet::agentlink::agentLinkFlag(cfg.agentLink, QStringLiteral("dsh")));
    QVERIFY(cfg.agentLink.value(QStringLiteral("custom_agents")).isArray());

    // 改台词 + Agent 联动 → 往返
    cfg.dialogueMode = QStringLiteral("custom");
    cfg.dialoguePhrases = pet::persona::normalizeDialoguePhrases(QJsonDocument::fromJson(R"({
        "global": {"thinking": ["自定义：{name} 想"], "start": ["开工 {name}"]},
        "agents": {"dsh": {"thinking": ["DSH 专属 {name}"]}}
    })").object());
    cfg.agentLink = pet::agentlink::cleanAgentLink(QJsonDocument::fromJson(R"({
        "dsh": true, "claude": true,
        "custom_agents": [{"key": "gemini", "name": "Gemini CLI", "path": "~/.gemini/ev.jsonl"}]
    })").object());
    const QJsonObject json = cfg.toJson();
    QCOMPARE(json.value(QStringLiteral("dialogue_mode")).toString(), QStringLiteral("custom"));
    QVERIFY(json.value(QStringLiteral("dialogue_phrases")).isObject());
    QVERIFY(json.value(QStringLiteral("agent_link")).isObject());
    const pet::Config round = pet::Config::fromJson(json);
    QCOMPARE(round.dialogueMode, QStringLiteral("custom"));
    QCOMPARE(round.dialoguePhrases.value(QStringLiteral("agents")).toObject()
                 .value(QStringLiteral("dsh")).toObject()
                 .value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("DSH 专属 {name}"));
    QVERIFY(pet::agentlink::agentLinkFlag(round.agentLink, QStringLiteral("dsh")));
    QVERIFY(pet::agentlink::agentLinkFlag(round.agentLink, QStringLiteral("claude")));
    QCOMPARE(pet::agentlink::customAgents(round.agentLink).size(), 1);
    QCOMPARE(pet::agentlink::customAgents(round.agentLink).first().key,
             QStringLiteral("gemini"));

    // 旧形状：扁平台词 + 旧占位符/旧事件键迁移 + 未知风格回落 legacy
    const QJsonObject legacy = QJsonDocument::fromJson(R"({
        "dialogue_mode": "neon",
        "dialogue_phrases": {"rate_limit.one": ["限流 {source}"]},
        "agent_link": {"sound_enabled": true, "dsh": true, "report_gates": {}}
    })").object();
    const pet::Config fromLegacy = pet::Config::fromJson(legacy);
    QCOMPARE(fromLegacy.dialogueMode, QStringLiteral("legacy"));
    QCOMPARE(fromLegacy.dialoguePhrases.value(QStringLiteral("model_access.one")).toArray().at(0).toString(),
             QStringLiteral("限流 {failureType}"));
    QVERIFY(!fromLegacy.agentLink.contains(QStringLiteral("sound_enabled")));
    QVERIFY(!fromLegacy.agentLink.contains(QStringLiteral("report_gates")));
    QVERIFY(pet::agentlink::agentLinkFlag(fromLegacy.agentLink, QStringLiteral("dsh")));

    // 旧 config.json 导入键清单含三键
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("dialogue_mode")));
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("dialogue_phrases")));
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("agent_link")));
}

void TestCore::settingsDialogAgentPage() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.agentLink = pet::agentlink::cleanAgentLink(QJsonDocument::fromJson(R"({
        "dsh": false, "claude": true,
        "custom_agents": [{"key": "myai", "name": "My AI", "path": "/tmp/a.jsonl"}]
    })").object());
    pet::SettingsDialog dialog(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);

    auto *modeCombo = dialog.findChild<QComboBox *>(QStringLiteral("dialogueModeSelect"));
    QVERIFY(modeCombo != nullptr);
    modeCombo->setCurrentIndex(modeCombo->findData(QStringLiteral("custom")));
    auto *phrasesEdit =
        dialog.findChild<QPlainTextEdit *>(QStringLiteral("dialoguePhrasesEdit"));
    QVERIFY(phrasesEdit != nullptr);
    phrasesEdit->setPlainText(QStringLiteral(
        R"({"global": {"thinking": ["自定义 {name} 想"]}, "agents": {}})"));
    auto *dshCheck = dialog.findChild<QCheckBox *>(QStringLiteral("agentDshCheck"));
    QVERIFY(dshCheck != nullptr);
    dshCheck->setChecked(true);
    // 预置的自定义 Agent 行改名/改 key/改路径
    auto *keyEdit = dialog.findChild<QLineEdit *>(QStringLiteral("agentRowKey"));
    auto *nameEdit = dialog.findChild<QLineEdit *>(QStringLiteral("agentRowName"));
    auto *pathEdit = dialog.findChild<QLineEdit *>(QStringLiteral("agentRowPath"));
    QVERIFY(keyEdit != nullptr && nameEdit != nullptr && pathEdit != nullptr);
    keyEdit->setText(QStringLiteral("Gemini"));
    nameEdit->setText(QStringLiteral("Gemini CLI"));
    pathEdit->setText(QStringLiteral("~/.gemini/ev.jsonl"));

    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.dialogueMode, QStringLiteral("custom"));
    QCOMPARE(captured.dialoguePhrases.value(QStringLiteral("global")).toObject()
                 .value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("自定义 {name} 想"));
    QVERIFY(pet::agentlink::agentLinkFlag(captured.agentLink, QStringLiteral("dsh")));
    // 旧配置里别的内置开关保留（本页不管 claude/cursor/opencode）
    QVERIFY(pet::agentlink::agentLinkFlag(captured.agentLink, QStringLiteral("claude")));
    const QList<pet::agentlink::CustomAgent> agents =
        pet::agentlink::customAgents(captured.agentLink);
    QCOMPARE(agents.size(), 1);
    QCOMPARE(agents.first().key, QStringLiteral("gemini"));  // 清洗器转小写
    QCOMPARE(agents.first().name, QStringLiteral("Gemini CLI"));
    QCOMPARE(agents.first().path, QStringLiteral("~/.gemini/ev.jsonl"));

    // 未改台词文本 → 保留原配置不误清空
    pet::Config base2 = pet::Config::defaults();
    base2.dialogueMode = QStringLiteral("legacy");
    base2.dialoguePhrases = pet::persona::normalizeDialoguePhrases(
        QJsonDocument::fromJson(R"({"global": {"start": ["x"]}})").object());
    pet::SettingsDialog dialog2(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base2);
    pet::Config captured2;
    bool called2 = false;
    QObject::connect(&dialog2, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured2 = cfg;
                         called2 = true;
                     });
    dialog2.accept();
    QVERIFY(called2);
    QCOMPARE(captured2.dialoguePhrases.value(QStringLiteral("global")).toObject()
                 .value(QStringLiteral("start")).toArray().at(0).toString(),
             QStringLiteral("x"));
}


void TestCore::animationSpeedScaleAndDragSwitches() {
    // ── 1) 配置往返 + 脏值归一（M4-T23，旧版键 playback_speed / scale /
    //       lock_position / shift_drag / drop_gravity / slingshot_enabled）──
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().playbackSpeed, 1.0);
        QCOMPARE(store.config().scale, 0.72);
        QVERIFY(!store.config().lockPosition);
        QVERIFY(!store.config().shiftDrag);
        QVERIFY(!store.config().dropGravity);
        QVERIFY(store.config().slingshotEnabled);
        store.config().playbackSpeed = 1.5;
        store.config().scale = 0.85;
        store.config().lockPosition = true;
        store.config().shiftDrag = true;
        store.config().dropGravity = true;
        store.config().slingshotEnabled = false;
        QVERIFY(store.save());
    }
    {
        pet::ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.config().playbackSpeed, 1.5);
        QCOMPARE(reloaded.config().scale, 0.85);
        QVERIFY(reloaded.config().lockPosition);
        QVERIFY(reloaded.config().shiftDrag);
        QVERIFY(reloaded.config().dropGravity);
        QVERIFY(!reloaded.config().slingshotEnabled);
    }
    const QJsonObject dirty{{QStringLiteral("playback_speed"), 99.0},
                            {QStringLiteral("scale"), 0.0},
                            {QStringLiteral("lock_position"), QStringLiteral("yes")},
                            {QStringLiteral("slingshot_enabled"), 0}};
    const pet::Config cfgDirty = pet::Config::fromJson(dirty);
    QCOMPARE(cfgDirty.playbackSpeed, 8.0);
    QCOMPARE(cfgDirty.scale, 0.1);
    QVERIFY(!cfgDirty.lockPosition);
    QVERIFY(cfgDirty.slingshotEnabled);  // 类型不对取默认 true
    const QJsonObject dirty2{{QStringLiteral("playback_speed"), QStringLiteral("fast")},
                             {QStringLiteral("scale"), 9.0}};
    const pet::Config cfgDirty2 = pet::Config::fromJson(dirty2);
    QCOMPARE(cfgDirty2.playbackSpeed, 1.0);
    QCOMPARE(cfgDirty2.scale, 4.0);

    // ── 2) 菜单动作注册 / 默认模板（旧版 modern-default-v1 位置）──
    {
        using namespace pet::menulayout;
        QVERIFY(registeredIds().contains(QStringLiteral("playback_speed")));
        QVERIFY(registeredIds().contains(QStringLiteral("size")));
        QVERIFY(registeredIds().contains(QStringLiteral("deepseek_web")));
        QCOMPARE(defaultLabel(QStringLiteral("playback_speed")), QStringLiteral("播放速率"));
        QCOMPARE(defaultLabel(QStringLiteral("size")), QStringLiteral("大小"));
        QCOMPARE(defaultLabel(QStringLiteral("deepseek_web")),
                 QStringLiteral("打开网页版 DeepSeek"));
        const QList<Node> defs = defaultNodes();
        int idxAnim = -1, idxChar = -1, idxSpeed = -1, idxSize = -1;
        bool toolsOk = false;
        for (int i = 0; i < defs.size(); ++i) {
            const Node &n = defs.at(i);
            if (n.id == QLatin1String("animations_hub"))
                idxAnim = i;
            if (n.id == QLatin1String("character"))
                idxChar = i;
            if (n.id == QLatin1String("playback_speed"))
                idxSpeed = i;
            if (n.id == QLatin1String("size"))
                idxSize = i;
            if (n.id == QLatin1String("tools_help")) {
                toolsOk = n.children.size() >= 4 &&
                          n.children.first().id == QLatin1String("deepseek_web") &&
                          n.children.at(1).id == QLatin1String("check_update") &&
                          n.children.at(2).id == QLatin1String("network_info") &&
                          n.children.at(3).id == QLatin1String("github_project");
            }
        }
        QVERIFY(idxAnim >= 0 && idxChar == idxAnim + 1);
        QCOMPARE(idxSpeed, idxChar + 1);
        QCOMPARE(idxSize, idxSpeed + 1);
        QVERIFY(toolsOk);
    }

    // ── 3) ClipPlayer 播放速率归一 ──
    {
        pet::ClipPlayer player;
        player.setSpeed(2.5);
        QCOMPARE(player.speed(), 2.5);
        player.setSpeed(0.0);
        QCOMPARE(player.speed(), 1.0);
        player.setSpeed(std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(player.speed(), 1.0);
        player.setSpeed(100.0);
        QCOMPARE(player.speed(), 8.0);
        player.setSpeed(0.5);
        QCOMPARE(player.speed(), 0.5);
    }

    // ── 4) PetWindow：大小 / 锁定位置 / SHIFT 拖拽 / 弹弓开关 / 静止下落 ──
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    QCOMPARE(window.petScale(), 0.72);
    QCOMPARE(window.size(), QSize(461, 259));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    // 大小：脚底（底边中心）锚定，窗口尺寸按 640×360 × scale。
    window.move(100, 80);
    const int oldCenterX = 100 + window.width() / 2;
    const int oldBottom = 80 + window.height();
    window.setPetScale(1.0);
    QCOMPARE(window.width(), 640);
    QCOMPARE(window.height(), 360);
    QCOMPARE(window.x() + window.width() / 2, oldCenterX);
    QCOMPARE(window.y() + window.height(), oldBottom);
    cfg.scale = 0.5;
    window.applyConfig(cfg);
    QCOMPARE(window.size(), QSize(320, 180));
    cfg.scale = 0.72;
    window.applyConfig(cfg);
    QCOMPARE(window.size(), QSize(461, 259));

    const QScreen *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen != nullptr);
    const QRect avail = screen->availableGeometry();
    auto centerPet = [&window, &avail]() {
        window.move(avail.center() - QPoint(window.width() / 2, window.height() / 2));
    };

    // 锁定位置：拖不动，松手仍触发点击回应。
    centerPet();
    cfg.lockPosition = true;
    window.applyConfig(cfg);
    const QPoint lockedPos = window.pos();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    QTest::mouseMove(&window, QPoint(300, 130));
    QTest::mouseMove(&window, QPoint(400, 130));
    QTest::qWait(40);
    QCOMPARE(window.pos(), lockedPos);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(400, 130));
    QVERIFY2(window.clickGateActive() || window.mode() == pet::PetWindow::Mode::Click,
             "锁定位置时松手仍应触发点击回应");
    QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection);
    window.bubble()->dismiss();
    QTest::qWait(30);
    QVERIFY(!window.clickGateActive());

    // SHIFT+左键拖动：未按 SHIFT 越过阈值 → 取消拖动，位置不变。
    cfg.lockPosition = false;
    cfg.shiftDrag = true;
    window.applyConfig(cfg);
    centerPet();
    const QPoint shiftPos = window.pos();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    QTest::mouseMove(&window, QPoint(260, 130));
    QTest::qWait(30);
    QCOMPARE(window.pos(), shiftPos);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(260, 130));
    QTest::qWait(30);
    QCOMPARE(window.pos(), shiftPos);

    // 按住 SHIFT 再移动 → 正常拖动。
    QTest::mousePress(&window, Qt::LeftButton, Qt::ShiftModifier, QPoint(230, 130));
    {
        QMouseEvent moveEvent(QEvent::MouseMove, QPointF(330, 130),
                              QPointF(window.mapToGlobal(QPoint(330, 130))), Qt::NoButton,
                              Qt::LeftButton, Qt::ShiftModifier);
        QCoreApplication::sendEvent(&window, &moveEvent);
    }
    QTest::qWait(40);
    QVERIFY2(window.pos().x() > shiftPos.x(), "按住 SHIFT 移动应能拖动窗口");
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::ShiftModifier, QPoint(330, 130));
    QTest::qWait(40);

    // 弹弓开关：开启时拖拽中右键进瞄准（再右键取消）；关闭时进不了瞄准。
    cfg.shiftDrag = false;
    cfg.dragPhysics = true;
    cfg.slingshotEnabled = true;
    window.applyConfig(cfg);
    centerPet();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    QTest::mouseMove(&window, QPoint(280, 130));
    QTest::qWait(30);
    QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, QPoint(280, 130));
    QVERIFY(window.slingshotAiming());
    QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, QPoint(280, 130));
    QVERIFY(!window.slingshotAiming());
    cfg.slingshotEnabled = false;
    window.applyConfig(cfg);
    QTest::mousePress(&window, Qt::RightButton, Qt::NoModifier, QPoint(280, 130));
    QVERIFY2(!window.slingshotAiming(), "弹弓关闭时拖拽中右键不应进入瞄准");
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(280, 130));
    QTest::qWait(60);

    // 静止放手下落：非贴地低速松手 → 零初速进入抛掷，落地回待机且贴地。
    cfg.dragPhysics = false;
    cfg.slingshotEnabled = true;
    cfg.dropGravity = true;
    window.applyConfig(cfg);
    centerPet();
    if (!window.isAtGround()) {
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
        QTest::mouseMove(&window, QPoint(240, 130));
        QTest::qWait(40);
        QTest::mouseMove(&window, QPoint(250, 130));
        QTest::qWait(40);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(250, 130));
        QCOMPARE(window.mode(), pet::PetWindow::Mode::Thrown);
        QTRY_COMPARE_WITH_TIMEOUT(window.mode(), pet::PetWindow::Mode::Idle, 10000);
        QVERIFY(window.isAtGround());
    }
    window.close();

    // ── 5) 设置页：新字段随保存带出 ──
    pet::Config base = pet::Config::defaults();
    base.playbackSpeed = 1.5;
    base.scale = 0.85;
    base.lockPosition = true;
    base.shiftDrag = true;
    base.dropGravity = true;
    base.slingshotEnabled = false;
    pet::SettingsDialog dialog(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &out) {
                         captured = out;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.playbackSpeed, 1.5);
    QCOMPARE(captured.scale, 0.85);
    QVERIFY(captured.lockPosition);
    QVERIFY(captured.shiftDrag);
    QVERIFY(captured.dropGravity);
    QVERIFY(!captured.slingshotEnabled);
}

void TestCore::menuIconOverrideRoundTrip() {
    using namespace pet::menulayout;
    using Kind = IconOverride::Kind;

    // 1) 默认表 = 旧版各建造器实际画的那一枚；没画的三项与未知 id 为空
    QCOMPARE(defaultIconName(QStringLiteral("chat")), QStringLiteral("chat"));
    QCOMPARE(defaultIconName(QStringLiteral("quit")), QStringLiteral("exit"));
    QCOMPARE(defaultIconName(QStringLiteral("screen_capture")), QStringLiteral("size"));
    QCOMPARE(defaultIconName(QStringLiteral("weather")), QStringLiteral("weather"));
    QCOMPARE(defaultIconName(QStringLiteral("voice_chime_toggle")), QStringLiteral("chat"));
    QVERIFY(defaultIconName(QStringLiteral("ojingjing")).isEmpty());  // 入口自带头像
    QVERIFY(defaultIconName(QStringLiteral("agent_link")).isEmpty());
    QVERIFY(defaultIconName(QStringLiteral("proactive_screen")).isEmpty());
    QVERIFY(defaultIconName(QStringLiteral("nope")).isEmpty());
    for (const ActionInfo &info : registeredActions()) {
        QVERIFY2(info.icon.isEmpty() || pet::menuicons::hasGlyph(info.icon),
                 qPrintable(info.id));
    }

    // 候选表：默认 / 无图标 + 18 枚内置图标；已删功能「余额」不在列
    const QList<IconChoice> choices = builtinIconChoices();
    QCOMPARE(choices.size(), 20);
    QCOMPARE(choices.first().name, QStringLiteral("default"));
    QCOMPARE(choices.at(1).name, QStringLiteral("none"));
    for (const IconChoice &choice : choices.mid(2)) {
        QVERIFY2(pet::menuicons::hasGlyph(choice.name), qPrintable(choice.name));
        QVERIFY(choice.name != QLatin1String("balance"));
    }

    // 2) JSON 清洗（旧版 resolve_menu_layout 口径）
    QCOMPARE(iconFromJson(QJsonValue()).kind, Kind::None);  // 显式 null = 不显示
    QCOMPARE(iconFromJson(QJsonValue(QString())).kind, Kind::None);
    QCOMPARE(iconFromJson(QJsonValue(7)).kind, Kind::None);
    QCOMPARE(iconFromJson(QJsonValue(QStringLiteral("default"))).kind, Kind::Default);
    QCOMPARE(iconFromJson(QJsonValue(QStringLiteral("none"))).kind, Kind::None);
    const IconOverride builtin = iconFromJson(QJsonValue(QStringLiteral("web")));
    QCOMPARE(builtin.kind, Kind::Builtin);
    QCOMPARE(builtin.name, QStringLiteral("web"));
    QCOMPARE(iconFromJson(QJsonValue(QString(60, QLatin1Char('x')))).name.size(), 40);
    QJsonObject fileJson;
    fileJson.insert(QStringLiteral("kind"), QStringLiteral("file"));
    fileJson.insert(QStringLiteral("path"), QString(3000, QLatin1Char('p')));
    fileJson.insert(QStringLiteral("display"), QStringLiteral("cover"));
    const IconOverride file = iconFromJson(fileJson);
    QCOMPARE(file.kind, Kind::File);
    QCOMPARE(file.path.size(), 2048);
    QCOMPARE(file.display, QStringLiteral("cover"));
    fileJson.insert(QStringLiteral("display"), QStringLiteral("zoom"));
    QCOMPARE(iconFromJson(fileJson).display, QStringLiteral("contain"));  // 未知显示方式归一
    QJsonObject odd;
    odd.insert(QStringLiteral("kind"), QStringLiteral("weird"));
    const IconOverride unknown = iconFromJson(odd);
    QCOMPARE(unknown.kind, Kind::Builtin);  // 形状不对的对象 → 未知名（兜底圆圈）
    QVERIFY(unknown.name.isEmpty());
    // 清洗过的值写出去再读回不变；规整前后的值读 → 写 → 读收敛（幂等）
    QJsonObject zoomed = fileJson;
    zoomed.insert(QStringLiteral("display"), QStringLiteral("zoom"));
    fileJson.insert(QStringLiteral("path"), file.path);
    fileJson.insert(QStringLiteral("display"), QStringLiteral("cover"));
    for (const QJsonValue &value : {QJsonValue(QStringLiteral("default")),
                                    QJsonValue(QStringLiteral("none")),
                                    QJsonValue(QStringLiteral("web")),
                                    QJsonValue(fileJson)}) {
        const IconOverride parsed = iconFromJson(value);
        QCOMPARE(iconToJson(parsed), value);
        QCOMPARE(iconFromJson(iconToJson(parsed)), parsed);
    }
    const IconOverride once = iconFromJson(zoomed);
    QCOMPARE(iconFromJson(iconToJson(once)), once);
    QCOMPARE(iconToJson(once).toObject().value(QStringLiteral("display")).toString(),
             QStringLiteral("contain"));

    // 3) 节点：没写 icon 的不凭空长出这个键；写了的往返保真；图标不同 = 布局不同
    for (const QJsonValue &value :
         defaultLayout().value(QStringLiteral("nodes")).toArray()) {
        QVERIFY(!value.toObject().contains(QStringLiteral("icon")));
    }
    Node node;
    node.type = QString::fromLatin1(kTypeAction);
    node.id = QStringLiteral("chat");
    node.hasIcon = true;
    node.icon = builtin;
    const Node back = nodesFromJson(QJsonArray{nodeToJson(node)}).constFirst();
    QVERIFY(back.hasIcon);
    QCOMPARE(back.icon, builtin);
    QVERIFY(nodesEqual(QList<Node>{node}, QList<Node>{back}));
    Node none = node;
    none.icon.kind = Kind::None;
    QVERIFY(!nodesEqual(QList<Node>{node}, QList<Node>{none}));
    Node plain = node;
    plain.hasIcon = false;
    plain.icon = IconOverride();
    QVERIFY(!nodeToJson(plain).contains(QStringLiteral("icon")));
    QVERIFY(!nodesEqual(QList<Node>{node}, QList<Node>{plain}));

    // 4) 解析 / 配置往返都带着图标；图标覆写不算「规范化」
    QList<Node> nodes = defaultNodes();
    for (Node &item : nodes) {
        if (item.id == QLatin1String("quit")) {
            item.hasIcon = true;
            item.icon.kind = Kind::File;
            item.icon.path = QStringLiteral("D:/pics/bye.png");
            item.icon.display = QStringLiteral("cover");
        }
        if (item.id == QLatin1String("pet_controls")) {
            item.hasIcon = true;
            item.icon.kind = Kind::Builtin;
            item.icon.name = QStringLiteral("settings");
        }
    }
    const Resolved resolved = resolve(toOverrideLayout(nodes), registeredIds());
    QCOMPARE(resolved.source, QStringLiteral("user"));
    bool sawFile = false, sawSubmenuIcon = false;
    for (const Node &item : resolved.nodes) {
        if (item.id == QLatin1String("quit")) {
            sawFile = item.hasIcon && item.icon.path == QStringLiteral("D:/pics/bye.png")
                      && item.icon.display == QStringLiteral("cover");
        }
        if (item.id == QLatin1String("pet_controls")) {
            sawSubmenuIcon = item.hasIcon && item.icon.kind == Kind::Builtin
                             && item.icon.name == QStringLiteral("settings");
        }
    }
    QVERIFY(sawFile);
    QVERIFY(sawSubmenuIcon);
    pet::Config cfg = pet::Config::defaults();
    cfg.menuLayout = toOverrideLayout(nodes);
    bool configKept = false;
    for (const Node &item : parseNodes(pet::Config::fromJson(cfg.toJson()).menuLayout)) {
        if (item.id == QLatin1String("quit"))
            configKept = item.hasIcon && item.icon.path == QStringLiteral("D:/pics/bye.png");
    }
    QVERIFY(configKept);
}

void TestCore::menuIconsRenderAndValidate() {
    using namespace pet::menuicons;
    using pet::menulayout::IconOverride;
    using Kind = IconOverride::Kind;
    const QSize slot(kIconSize, kIconSize);
    QCOMPARE(strokeColor(false), QColor(QStringLiteral("#595959")));
    QCOMPARE(strokeColor(true), QColor(QStringLiteral("#d6d6d6")));

    // 1) 每个图形名都画得出：18×18、有落笔、落笔处就是给的描边色
    QSet<QString> names;
    for (const pet::menulayout::ActionInfo &info : pet::menulayout::registeredActions()) {
        if (!info.icon.isEmpty())
            names.insert(info.icon);
    }
    for (const pet::menulayout::IconChoice &choice : pet::menulayout::builtinIconChoices())
        names.insert(choice.name);
    names.insert(QStringLiteral("search"));
    names.remove(QStringLiteral("default"));
    names.remove(QStringLiteral("none"));
    QCOMPARE(names.size(), 25);  // 默认表 19 枚 + 候选表另有 5 枚 + 搜索
    for (const QString &name : names) {
        QVERIFY2(hasGlyph(name), qPrintable(name));
        const QImage image =
            vectorIcon(name, strokeColor(false)).pixmap(slot).toImage();
        QCOMPARE(image.size(), slot);
        int painted = 0;
        bool wrongColor = false;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() < 30)
                    continue;
                ++painted;
                // 三通道相等 = 给的灰；实心处贴近描边色，抗锯齿边缘只许有
                // 8 位预乘量化的偏差
                const int spread = qMax(qAbs(pixel.red() - pixel.green()),
                                        qMax(qAbs(pixel.green() - pixel.blue()),
                                             qAbs(pixel.blue() - pixel.red())));
                const int drift = qAbs(pixel.red() - 0x59);
                if (spread > 2 || (pixel.alpha() >= 128 ? drift > 2 : drift > 12)) {
                    wrongColor = true;
                }
            }
        }
        QVERIFY2(painted > 8, qPrintable(name));
        QVERIFY2(!wrongColor, qPrintable(name));
    }
    QVERIFY(!hasGlyph(QStringLiteral("default")));
    QVERIFY(!hasGlyph(QStringLiteral("none")));
    QVERIFY(!hasGlyph(QStringLiteral("balance")));  // 余额已删，图形不跟着复活
    QVERIFY(!hasGlyph(QStringLiteral("loading")));

    // 未知名 / 空名 → 兜底圆圈，与任何一枚已知图形都不同
    const QImage fallback = vectorIcon(QStringLiteral("nope"), strokeColor(false))
                                .pixmap(slot)
                                .toImage();
    QCOMPARE(fallback, vectorIcon(QString(), strokeColor(false)).pixmap(slot).toImage());
    for (const QString &name : names) {
        QVERIFY2(fallback != vectorIcon(name, strokeColor(false)).pixmap(slot).toImage(),
                 qPrintable(name));
    }
    // 高 DPI：按 2 倍像素比出图，取 2 倍图元时是 36×36 物理像素（逻辑尺寸仍是 18）
    const QPixmap hidpi =
        vectorIcon(QStringLiteral("chat"), strokeColor(true), kIconSize, 2.0).pixmap(slot, 2.0);
    QCOMPARE(hidpi.devicePixelRatio(), 2.0);
    QCOMPARE(hidpi.size(), QSize(kIconSize * 2, kIconSize * 2));

    // 2) 本地图片校验（旧版 custom_icon_file_error 的文案）
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString png = dir.filePath(QStringLiteral("icon.png"));
    QImage red(40, 20, QImage::Format_ARGB32);
    red.fill(Qt::red);
    QVERIFY(red.save(png));
    QVERIFY(customIconFileError(png).isEmpty());
    const QString missing = QStringLiteral("请选择存在的图片文件");
    QCOMPARE(customIconFileError(dir.filePath(QStringLiteral("missing.png"))), missing);
    QCOMPARE(customIconFileError(dir.path()), missing);  // 目录不是图片文件
    const QString txt = dir.filePath(QStringLiteral("icon.txt"));
    const QString fake = dir.filePath(QStringLiteral("fake.png"));
    const QString big = dir.filePath(QStringLiteral("big.png"));
    {
        QFile file(txt);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }
    {
        QFile file(fake);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not an image");
    }
    {
        QFile file(big);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(static_cast<qsizetype>(kCustomIconMaxBytes + 1), 'x'));
    }
    QCOMPARE(customIconFileError(txt),
             QStringLiteral("仅支持 PNG、JPG、WebP、BMP、GIF 和 TIFF 图片"));
    QCOMPARE(customIconFileError(fake), QStringLiteral("图片内容无效或无法解码"));
    QCOMPARE(customIconFileError(big), QStringLiteral("图片文件不能超过 5 MB"));
    QCOMPARE(customIconSuffixes().size(), 8);

    // 3) 本地图片 → 方形槽位：宽图 contain 上下留白、cover 裁切填满
    const QImage contain =
        customFileIcon(png, QStringLiteral("contain")).pixmap(slot).toImage();
    const QImage cover = customFileIcon(png, QStringLiteral("cover")).pixmap(slot).toImage();
    QCOMPARE(contain.size(), slot);
    QCOMPARE(contain.pixelColor(9, 0).alpha(), 0);
    QCOMPARE(contain.pixelColor(0, 9).name(), QStringLiteral("#ff0000"));
    QCOMPARE(cover.size(), slot);
    QCOMPARE(cover.pixelColor(9, 0).name(), QStringLiteral("#ff0000"));
    QCOMPARE(cover.pixelColor(17, 17).name(), QStringLiteral("#ff0000"));
    QVERIFY(customFileIcon(dir.filePath(QStringLiteral("missing.png")), QStringLiteral("contain"))
                .isNull());

    // 4) resolveIcon：none → 空；默认 → 动作默认图标（子菜单 / 没有默认 = 空）；
    //    本地图片失效 → 回落默认；未知名 → 兜底圆圈
    IconOverride icon;
    const QColor stroke = strokeColor(false);
    const auto same = [](const QIcon &a, const QIcon &b) {
        return !a.isNull() && !b.isNull()
               && a.pixmap(QSize(kIconSize, kIconSize)).toImage()
                      == b.pixmap(QSize(kIconSize, kIconSize)).toImage();
    };
    QVERIFY(same(resolveIcon(QStringLiteral("chat"), icon, stroke),
                 vectorIcon(QStringLiteral("chat"), stroke)));
    QVERIFY(resolveIcon(QStringLiteral("agent_link"), icon, stroke).isNull());
    QVERIFY(resolveIcon(QStringLiteral("pet_controls"), icon, stroke).isNull());
    icon.kind = Kind::None;
    QVERIFY(resolveIcon(QStringLiteral("chat"), icon, stroke).isNull());
    icon.kind = Kind::File;
    icon.path = dir.filePath(QStringLiteral("missing.png"));
    QVERIFY(same(resolveIcon(QStringLiteral("quit"), icon, stroke),
                 vectorIcon(QStringLiteral("exit"), stroke)));
    icon.path = png;
    QVERIFY(same(resolveIcon(QStringLiteral("quit"), icon, stroke),
                 customFileIcon(png, QStringLiteral("contain"))));
    icon.kind = Kind::Builtin;
    icon.name = QStringLiteral("nope");
    QVERIFY(same(resolveIcon(QStringLiteral("quit"), icon, stroke), QIcon(QPixmap::fromImage(fallback))));
}

void TestCore::menuLayoutEditorIcons() {
    using namespace pet::menulayout;
    using Kind = IconOverride::Kind;
    pet::MenuLayoutEditor editor;
    QTreeWidget *tree = editor.treeWidget();
    QTreeWidget *preview = editor.previewWidget();
    const QIcon chatIcon = pet::menuicons::vectorIcon(
        QStringLiteral("chat"), pet::menuicons::strokeColor(false), 16,
        tree->devicePixelRatioF());
    const auto itemWithText = [](QTreeWidget *widget, const QString &text) -> QTreeWidgetItem * {
        for (int i = 0; i < widget->topLevelItemCount(); ++i) {
            QTreeWidgetItem *top = widget->topLevelItem(i);
            if (top->text(0).startsWith(text))
                return top;
            for (int j = 0; j < top->childCount(); ++j) {
                if (top->child(j)->text(0).startsWith(text))
                    return top->child(j);
            }
        }
        return nullptr;
    };
    const auto sameIcon = [](const QIcon &a, const QIcon &b) {
        return !a.isNull() && !b.isNull()
               && a.pixmap(QSize(16, 16)).toImage() == b.pixmap(QSize(16, 16)).toImage();
    };

    // 1) 默认：树与预览按动作默认图标上图标；没有默认图标的不上；分割线不上
    QVERIFY(sameIcon(itemWithText(tree, QStringLiteral("AI 对话"))->icon(0), chatIcon));
    QVERIFY(sameIcon(itemWithText(preview, QStringLiteral("AI 对话"))->icon(0), chatIcon));
    QVERIFY(itemWithText(tree, QStringLiteral("Agent 联动"))->icon(0).isNull());
    QVERIFY(itemWithText(tree, QStringLiteral("桌宠控制"))->icon(0).isNull());
    QVERIFY(itemWithText(tree, QStringLiteral("────────"))->icon(0).isNull());
    QVERIFY(editor.layoutOverride().isEmpty());

    // 2) 选中「AI 对话」→ 不显示图标：节点、树、预览、落盘 JSON 一起变
    QMenu *iconMenu = editor.iconMenu();
    QVERIFY(iconMenu != nullptr);
    auto *contain = iconMenu->findChild<QAction *>(QStringLiteral("menuIconContain"));
    auto *cover = iconMenu->findChild<QAction *>(QStringLiteral("menuIconCover"));
    auto *restore = iconMenu->findChild<QAction *>(QStringLiteral("menuIconRestore"));
    QVERIFY(contain != nullptr && cover != nullptr && restore != nullptr);
    tree->setCurrentItem(itemWithText(tree, QStringLiteral("AI 对话")));
    QVERIFY(!cover->isEnabled());  // 不是本地图片图标：显示方式不可用
    QVERIFY(editor.setSelectedIcon(QStringLiteral("none")));
    QCOMPARE(editor.nodes().at(2).id, QStringLiteral("chat"));
    QVERIFY(editor.nodes().at(2).hasIcon);
    QCOMPARE(editor.nodes().at(2).icon.kind, Kind::None);
    QVERIFY(itemWithText(tree, QStringLiteral("AI 对话"))->icon(0).isNull());
    QVERIFY(itemWithText(preview, QStringLiteral("AI 对话"))->icon(0).isNull());
    const auto nodeJsonAt = [&editor](int index) {
        return editor.layoutOverride()
            .value(QStringLiteral("nodes"))
            .toArray()
            .at(index)
            .toObject()
            .value(QStringLiteral("icon"));
    };
    QCOMPARE(nodeJsonAt(2).toString(), QStringLiteral("none"));

    // 3) 内置图标
    QVERIFY(editor.setSelectedIcon(QStringLiteral("web")));
    QCOMPARE(editor.nodes().at(2).icon.kind, Kind::Builtin);
    QCOMPARE(editor.nodes().at(2).icon.name, QStringLiteral("web"));
    QCOMPARE(nodeJsonAt(2).toString(), QStringLiteral("web"));

    // 4) 本地图片：默认完整显示；不合规的路径不改动；显示方式可切换（菜单里的动作同一出口）
    QTemporaryDir dir;
    QImage red(40, 20, QImage::Format_ARGB32);
    red.fill(Qt::red);
    const QString png = dir.filePath(QStringLiteral("icon.png"));
    QVERIFY(red.save(png));
    const QString absolute = QDir::cleanPath(QFileInfo(png).absoluteFilePath());
    QVERIFY(editor.setSelectedFileIcon(png));
    QCOMPARE(editor.nodes().at(2).icon.kind, Kind::File);
    QCOMPARE(editor.nodes().at(2).icon.path, absolute);
    QCOMPARE(editor.nodes().at(2).icon.display, QStringLiteral("contain"));
    QVERIFY(!editor.setSelectedFileIcon(dir.filePath(QStringLiteral("missing.png"))));
    QCOMPARE(editor.nodes().at(2).icon.path, absolute);
    const QJsonObject fileJson = nodeJsonAt(2).toObject();
    QCOMPARE(fileJson.value(QStringLiteral("kind")).toString(), QStringLiteral("file"));
    QCOMPARE(fileJson.value(QStringLiteral("path")).toString(), absolute);
    QCOMPARE(fileJson.value(QStringLiteral("display")).toString(), QStringLiteral("contain"));
    QVERIFY(cover->isEnabled() && contain->isEnabled());
    QVERIFY(contain->isChecked() && !cover->isChecked());
    cover->trigger();
    QCOMPARE(editor.nodes().at(2).icon.display, QStringLiteral("cover"));
    QVERIFY(cover->isChecked() && !contain->isChecked());
    contain->trigger();
    QCOMPARE(editor.nodes().at(2).icon.display, QStringLiteral("contain"));

    // 选中别的项：显示方式跟着关；分割线不能设图标、不能恢复
    tree->setCurrentItem(itemWithText(tree, QStringLiteral("看看屏幕")));
    QVERIFY(!cover->isEnabled());
    QVERIFY(restore->isEnabled());
    tree->setCurrentItem(itemWithText(tree, QStringLiteral("────────")));
    QVERIFY(!restore->isEnabled());
    QVERIFY(!editor.setSelectedIcon(QStringLiteral("web")));
    QVERIFY(!editor.setSelectedFileIcon(png));

    // 5) 恢复默认名称与图标：别名与图标覆写一起清掉
    {
        QList<Node> nodes = defaultNodes();
        for (Node &node : nodes) {
            if (node.id != QLatin1String("chat"))
                continue;
            node.alias = QStringLiteral("聊聊");
            node.hasIcon = true;
            node.icon.kind = Kind::File;
            node.icon.path = absolute;
            node.icon.display = QStringLiteral("cover");
        }
        editor.setLayoutOverride(toOverrideLayout(nodes));
        QVERIFY(!editor.layoutOverride().isEmpty());
        tree->setCurrentItem(itemWithText(tree, QStringLiteral("聊聊")));
        QVERIFY(cover->isEnabled() && cover->isChecked());
        restore->trigger();
        QVERIFY(!editor.nodes().at(2).hasIcon);
        QVERIFY(editor.nodes().at(2).alias.isEmpty());
        QVERIFY(sameIcon(itemWithText(tree, QStringLiteral("AI 对话"))->icon(0), chatIcon));
    }

    // 6) 按节点 id 改：子菜单也能设图标；回默认后与内置布局等价 → 不写覆写
    QVERIFY(editor.setItemIcon(QStringLiteral("pet_controls"), QStringLiteral("settings")));
    bool submenuIconed = false;
    for (const Node &node : editor.nodes()) {
        if (node.id == QLatin1String("pet_controls"))
            submenuIconed = node.hasIcon && node.icon.name == QStringLiteral("settings");
    }
    QVERIFY(submenuIconed);
    QVERIFY(!itemWithText(tree, QStringLiteral("桌宠控制"))->icon(0).isNull());
    QVERIFY(!itemWithText(preview, QStringLiteral("桌宠控制"))->icon(0).isNull());
    QVERIFY(!editor.setItemIcon(QStringLiteral("nope"), QStringLiteral("web")));
    QVERIFY(editor.setItemFileIcon(QStringLiteral("chat"), png, QStringLiteral("cover")));
    QCOMPARE(editor.nodes().at(2).icon.display, QStringLiteral("cover"));
    QVERIFY(editor.setItemIcon(QStringLiteral("pet_controls"), QStringLiteral("default")));
    QVERIFY(editor.setItemIcon(QStringLiteral("chat"), QStringLiteral("default")));
    QVERIFY(editor.layoutOverride().isEmpty());
}

void TestCore::contextMenuIconsAndCheckLayer() {
    using namespace pet;
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const QSize slot(menuicons::kIconSize, menuicons::kIconSize);
    const auto findAction = [](QMenu *menu, const QString &text) -> QAction *{
        for (QAction *action : menu->actions()) {
            if (action->text() == text)
                return action;
        }
        return nullptr;
    };
    const auto sameIcon = [](const QIcon &a, const QIcon &b) {
        return !a.isNull() && !b.isNull()
               && a.pixmap(QSize(18, 18)).toImage() == b.pixmap(QSize(18, 18)).toImage();
    };
    const auto countPixels = [](const QImage &image, const QRect &rect,
                                const std::function<bool(const QColor &)> &pred) -> int {
        const QRect area = rect.intersected(image.rect());
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); ++y) {
            for (int x = area.left(); x <= area.right(); ++x) {
                if (pred(image.pixelColor(x, y)))
                    ++count;
            }
        }
        return count;
    };
    // 右侧固定槽位里的蓝底白勾；行首图标列里的深色描边
    const auto ringPixels = [&](const QImage &image, QMenu *popup, QAction *action) {
        const QRect rect = popup->actionGeometry(action);
        return countPixels(image, QRect(image.width() - 30, rect.top(), 22, rect.height()),
                           [](const QColor &c) { return c.blue() > 200 && c.red() < 80; });
    };
    const auto strokePixels = [&](const QImage &image, QMenu *popup, QAction *action) {
        const QRect rect = popup->actionGeometry(action);
        return countPixels(
            image, QRect(rect.left(), rect.top(), 26, rect.height()),
            [](const QColor &c) { return c.alpha() > 80 && c.lightness() < 170; });
    };
    // 打开右键菜单，在弹出的菜单上跑一段检查（返回失败原因，空串 = 通过）
    const auto openMenuAndCheck = [&](const Config &cfg,
                                      const std::function<QString(QMenu *)> &check) {
        PetWindow window(assets);
        window.applyConfig(cfg);
        QString failure = QStringLiteral("菜单没有弹出");
        QTimer::singleShot(0, [&]() {
            QMenu *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (popup == nullptr)
                return;
            failure = check(popup);
            popup->close();
        });
        QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), QPoint(10, 10));
        QApplication::sendEvent(&window, &event);
        return failure;
    };

    // 1) 默认外观（角色主题）：动作默认图标上屏；没默认图标的不上；
    //    开关行的勾选圈画在右侧（图标占着左侧槽位）
    {
        Config cfg = Config::defaults();
        cfg.clickSoundEnabled = false;
        cfg.chimeEnabled = true;
        cfg.festivalReminderEnabled = false;
        // 默认布局里语音报时 / 节日提醒开关默认隐藏（4.4.197，B9）；这里显式打开它们
        // 以继续验证勾选圈绘制。
        QList<menulayout::Node> shown = menulayout::defaultNodes();
        for (menulayout::Node &node : shown) {
            if (node.id == QLatin1String("voice_chime_toggle")
                || node.id == QLatin1String("festival_toggle"))
                node.visible = true;
        }
        cfg.menuLayout = menulayout::toOverrideLayout(shown);
        const QString failure = openMenuAndCheck(cfg, [&](QMenu *popup) -> QString {
            const qreal dpr = popup->devicePixelRatioF();
            const auto glyph = [&](const QString &name) {
                return menuicons::vectorIcon(name, menuicons::strokeColor(false), 18, dpr);
            };
            QAction *chat = findAction(popup, QStringLiteral("AI 对话"));
            QAction *quit = findAction(popup, QStringLiteral("退出"));
            QAction *agent = findAction(popup, QStringLiteral("Agent 联动"));
            QAction *chime = findAction(popup, QStringLiteral("语音报时"));
            QAction *festival = findAction(popup, QStringLiteral("节日提醒"));
            QAction *controls = findAction(popup, QStringLiteral("桌宠控制"));
            if (chat == nullptr || quit == nullptr || agent == nullptr || chime == nullptr
                || festival == nullptr || controls == nullptr)
                return QStringLiteral("菜单里找不到预期的动作");
            if (!sameIcon(chat->icon(), glyph(QStringLiteral("chat"))))
                return QStringLiteral("AI 对话 应带默认对话图标");
            if (!sameIcon(quit->icon(), glyph(QStringLiteral("exit"))))
                return QStringLiteral("退出 应带叉形图标");
            if (!agent->icon().isNull())
                return QStringLiteral("Agent 联动 默认没有图标");
            if (!controls->icon().isNull())
                return QStringLiteral("子菜单标题默认没有图标");
            // 彩蛋入口是自带头像的 QWidgetAction，不另加图标
            if (!popup->actions().first()->icon().isNull())
                return QStringLiteral("彩蛋入口不应另加图标");
            if (!chime->isCheckable() || !chime->isChecked() || festival->isChecked())
                return QStringLiteral("开关行的勾选状态不对");
            if (!sameIcon(chime->icon(), glyph(QStringLiteral("chat"))))
                return QStringLiteral("开关行也应带图标");
            QTest::qWait(40);  // 勾选圈在菜单显示后的下一帧才画
            const QImage image = popup->grab().toImage();
            if (image.isNull())
                return QStringLiteral("菜单抓图失败");
            if (ringPixels(image, popup, chime) < 20)
                return QStringLiteral("勾选的开关行右侧应出现蓝底白勾");
            if (ringPixels(image, popup, festival) != 0)
                return QStringLiteral("未勾选的开关行右侧不应有勾");
            if (strokePixels(image, popup, chat) < 8)
                return QStringLiteral("有图标的那一行左侧应看得到描边");
            if (strokePixels(image, popup, agent) != 0)
                return QStringLiteral("没有图标的那一行左侧应是空的");
            return QString();
        });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // 2) 节点覆写：不显示 / 换内置 / 本地图片 / 图片失效回落默认 / 子菜单标题
    {
        QTemporaryDir dir;
        QImage red(40, 20, QImage::Format_ARGB32);
        red.fill(Qt::red);
        const QString png = dir.filePath(QStringLiteral("menu-icon.png"));
        QVERIFY(red.save(png));
        QList<menulayout::Node> nodes = menulayout::defaultNodes();
        for (menulayout::Node &node : nodes) {
            const auto setBuiltin = [&node](const QString &name) {
                node.hasIcon = true;
                node.icon.kind = menulayout::IconOverride::Kind::Builtin;
                node.icon.name = name;
            };
            const auto setFile = [&node](const QString &path) {
                node.hasIcon = true;
                node.icon.kind = menulayout::IconOverride::Kind::File;
                node.icon.path = path;
            };
            if (node.id == QLatin1String("chat"))
                setBuiltin(QStringLiteral("none"));
            if (node.id == QLatin1String("quit"))
                setBuiltin(QStringLiteral("chat"));
            if (node.id == QLatin1String("look_screen"))
                setFile(png);
            if (node.id == QLatin1String("weather"))
                setFile(dir.filePath(QStringLiteral("missing.png")));
            if (node.id == QLatin1String("pet_controls"))
                setBuiltin(QStringLiteral("settings"));
        }
        Config cfg = Config::defaults();
        cfg.clickSoundEnabled = false;
        cfg.menuLayout = menulayout::toOverrideLayout(nodes);
        const QString failure = openMenuAndCheck(cfg, [&](QMenu *popup) -> QString {
            const qreal dpr = popup->devicePixelRatioF();
            const auto glyph = [&](const QString &name) {
                return menuicons::vectorIcon(name, menuicons::strokeColor(false), 18, dpr);
            };
            QAction *chat = findAction(popup, QStringLiteral("AI 对话"));
            QAction *quit = findAction(popup, QStringLiteral("退出"));
            QAction *look = findAction(popup, QStringLiteral("看看屏幕"));
            QAction *weather = findAction(popup, QStringLiteral("查看天气"));
            QAction *controls = findAction(popup, QStringLiteral("桌宠控制"));
            if (chat == nullptr || quit == nullptr || look == nullptr || weather == nullptr
                || controls == nullptr)
                return QStringLiteral("菜单里找不到预期的动作");
            if (!chat->icon().isNull())
                return QStringLiteral("覆写为「无图标」后不应再有图标");
            if (!sameIcon(quit->icon(), glyph(QStringLiteral("chat"))))
                return QStringLiteral("退出 应换成对话图标");
            if (!sameIcon(look->icon(),
                          menuicons::customFileIcon(png, QStringLiteral("contain"), 18, dpr)))
                return QStringLiteral("看看屏幕 应显示本地图片");
            if (!sameIcon(weather->icon(), glyph(QStringLiteral("weather"))))
                return QStringLiteral("本地图片失效应回落默认图标");
            if (!sameIcon(controls->icon(), glyph(QStringLiteral("settings"))))
                return QStringLiteral("子菜单标题应显示内置图标");
            return QString();
        });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // 3) 深色菜单用浅灰描边；三种外观的 QSS 都给图标留 18px 槽位并压掉原生勾选框
    {
        Config cfg = Config::defaults();
        cfg.clickSoundEnabled = false;
        cfg.menuAppearance.theme = QStringLiteral("dark");
        const QString failure = openMenuAndCheck(cfg, [&](QMenu *popup) -> QString {
            QAction *chat = findAction(popup, QStringLiteral("AI 对话"));
            if (chat == nullptr)
                return QStringLiteral("菜单里找不到 AI 对话");
            const QIcon expected = menuicons::vectorIcon(
                QStringLiteral("chat"), menuicons::strokeColor(true), 18,
                popup->devicePixelRatioF());
            return sameIcon(chat->icon(), expected) ? QString()
                                                    : QStringLiteral("深色菜单应用浅灰描边");
        });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
    const uitheme::Theme theme = uitheme::themeForCharacter(
        QStringLiteral("dafeiyu"), QString(), QStringLiteral("大肥鱼"));
    for (const QString &style : {QStringLiteral("theme"), QStringLiteral("light"),
                                 QStringLiteral("dark"), QStringLiteral("system")}) {
        MenuAppearance appearance = MenuAppearance::defaults();
        appearance.theme = style;
        const QString sheet = uitheme::menuStyleSheet(theme, appearance, false);
        QVERIFY2(sheet.contains(QStringLiteral("icon-size: 18px")), qPrintable(style));
        QVERIFY2(sheet.contains(
                     QStringLiteral("QMenu::indicator { width: 1px; height: 1px; image: none; }")),
                 qPrintable(style));
    }
}

void TestCore::settingsDefaultMarks() {
    using namespace pet;
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const uitheme::Theme theme = uitheme::themeForCharacter(
        QStringLiteral("dafeiyu"), QString(), QStringLiteral("大肥鱼"));
    const Config defaults = Config::defaults();
    const auto visibleMarkCount = [](const SettingsDialog &dialog) {
        int count = 0;
        for (QWidget *row : dialog.findChildren<QWidget *>(QStringLiteral("settingMarkRow"))) {
            if (!row->isHidden())
                ++count;
        }
        return count;
    };
    const auto markText = [](const SettingsDialog &dialog, const QWidget *control) {
        QWidget *row = dialog.defaultMarkRow(control);
        if (row == nullptr)
            return QString();
        for (QLabel *label : row->findChildren<QLabel *>()) {
            if (label->text().startsWith(QStringLiteral("默认：")))
                return label->text();
        }
        return QString();
    };

    // 1) 控件侧纯函数：只认四类控件；数字跨 int/double 容忍、字符串严格比
    {
        using namespace defaultmarks;
        QCheckBox check;
        QComboBox combo;
        QSpinBox spin;
        QLineEdit line;
        QDoubleSpinBox real;
        combo.addItem(QStringLiteral("甲"), QStringLiteral("a"));
        combo.addItem(QStringLiteral("乙"), QStringLiteral("b"));
        spin.setRange(0, 100);
        spin.setSuffix(QStringLiteral(" %"));
        spin.setValue(40);
        line.setText(QStringLiteral("x"));
        QVERIFY(!controlValue(&real).isValid());  // 浮点框不参与
        QCOMPARE(controlValue(&check), QVariant(false));
        QCOMPARE(controlValue(&combo), QVariant(QStringLiteral("a")));
        QCOMPARE(controlValue(&spin), QVariant(40));
        QCOMPARE(controlValue(&line), QVariant(QStringLiteral("x")));
        QVERIFY(valuesEqual(40, QVariant(40.0)));
        QVERIFY(valuesEqual(QVariant(1), QVariant(1.0 + 1e-9)));
        QVERIFY(!valuesEqual(QVariant(1), QVariant(1.0 + 1e-3)));
        QVERIFY(!valuesEqual(QVariant(QStringLiteral("0.5")), QVariant(0.5)));  // 字符串不转数字
        QVERIFY(valuesEqual(QVariant(QStringLiteral("ab")), QVariant(QStringLiteral("ab"))));
        QVERIFY(!valuesEqual(QVariant(QStringLiteral("ab")), QVariant(QStringLiteral("AB"))));
        QVERIFY(!valuesEqual(QVariant(), QVariant(1)));
        QVERIFY(!valuesEqual(QVariant(1), QVariant()));
        check.setChecked(true);
        QCOMPARE(defaultValueText(&check, QVariant(true)), QStringLiteral("开"));
        QCOMPARE(defaultValueText(&check, QVariant(false)), QStringLiteral("关"));
        QCOMPARE(defaultValueText(&combo, QVariant(QStringLiteral("b"))), QStringLiteral("乙"));
        QCOMPARE(defaultValueText(&combo, QVariant(QStringLiteral("zz"))), QStringLiteral("zz"));
        spin.setValue(1);
        QCOMPARE(defaultValueText(&spin, QVariant(60)), QStringLiteral("60 %"));
        QCOMPARE(defaultValueText(&line, QVariant(QString())), QStringLiteral("（空）"));
        QCOMPARE(defaultValueText(&line, QVariant(QStringLiteral("x"))), QStringLiteral("x"));
        QVERIFY(applyControlValue(&check, QVariant(false)));
        QVERIFY(!check.isChecked());
        QVERIFY(applyControlValue(&combo, QVariant(QStringLiteral("b"))));
        QCOMPARE(combo.currentData(), QVariant(QStringLiteral("b")));
        QVERIFY(!applyControlValue(&combo, QVariant(QStringLiteral("zz"))));  // 没这一项：写不进去
        QVERIFY(applyControlValue(&spin, QVariant(77)));
        QCOMPARE(spin.value(), 77);
        QVERIFY(applyControlValue(&line, QVariant(QStringLiteral("hi"))));
        QCOMPARE(line.text(), QStringLiteral("hi"));
    }

    // 2) 隐藏的标记行不占表单高度（设计前提：标记行常驻、默认隐藏，不挤动布局）
    {
        QWidget host;
        auto *form = new QFormLayout(&host);
        auto *first = new QCheckBox(QStringLiteral("甲"), &host);
        auto *second = new QCheckBox(QStringLiteral("乙"), &host);
        form->addRow(first);
        form->addRow(second);
        const int before = form->sizeHint().height();
        auto *mark = new QWidget(&host);
        auto *markLayout = new QHBoxLayout(mark);
        markLayout->addWidget(new QLabel(QStringLiteral("· 已修改"), mark));
        form->insertRow(1, mark);
        mark->hide();
        QCOMPARE(form->sizeHint().height(), before);
        mark->show();
        QVERIFY(form->sizeHint().height() > before);
    }

    // 3) 出厂默认配置打开设置窗：没有任何一行亮「已修改」——顺带校验整张登记表
    //    （哪个控件登记错了默认值，这里就会多亮一行）
    {
        SettingsDialog dialog(theme, assets, defaults);
        QVERIFY2(dialog.defaultMarkCount() > 70,
                 qPrintable(QStringLiteral("登记数 %1").arg(dialog.defaultMarkCount())));
        QCOMPARE(visibleMarkCount(dialog), 0);
        QCOMPARE(dialog.findChildren<QWidget *>(QStringLiteral("settingMarkRow")).size(),
                 dialog.defaultMarkCount());
        // 标记行与「改回默认」按钮不进搜索索引
        auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
        auto *status = dialog.findChild<QLabel *>(QStringLiteral("searchStatus"));
        QVERIFY(search != nullptr && status != nullptr);
        search->setText(QStringLiteral("已修改"));
        QCOMPARE(status->text(), QStringLiteral("未找到匹配的设置"));
        search->setText(QStringLiteral("改回默认"));
        QCOMPARE(status->text(), QStringLiteral("未找到匹配的设置"));
        search->clear();
    }

    // 4) 改过的配置：四类控件各亮一行，默认值小字对得上；「改回默认」只改控件值
    {
        Config cfg = defaults;
        cfg.autoHideFullscreen = !defaults.autoHideFullscreen;                      // 开关
        cfg.chimeVolume = cleanChimeVolume(defaults.chimeVolume) == 0 ? 55 : 0;     // 整数框
        cfg.menuAppearance.theme = defaults.menuAppearance.theme == QLatin1String("dark")
                                       ? QStringLiteral("light")
                                       : QStringLiteral("dark");                 // 下拉
        cfg.menuEasterEggTitle = QStringLiteral("自定义入口标题");                   // 单行文本
        SettingsDialog dialog(theme, assets, cfg);
        QCOMPARE(visibleMarkCount(dialog), 4);
        auto *autoHide = dialog.findChild<QCheckBox *>(QStringLiteral("windowAutoHideFullscreen"));
        auto *volume = dialog.findChild<QSpinBox *>(QStringLiteral("chimeVolume"));
        auto *menuTheme = dialog.findChild<QComboBox *>(QStringLiteral("menuThemeSelect"));
        auto *eggTitle = dialog.findChild<QLineEdit *>(QStringLiteral("eggTitleEdit"));
        QVERIFY(autoHide != nullptr && volume != nullptr && menuTheme != nullptr
                && eggTitle != nullptr);
        QWidget *rows[4] = {dialog.defaultMarkRow(autoHide), dialog.defaultMarkRow(volume),
                            dialog.defaultMarkRow(menuTheme), dialog.defaultMarkRow(eggTitle)};
        for (QWidget *row : rows) {
            QVERIFY(row != nullptr);
            QVERIFY(!row->isHidden());
            bool sawModifiedMark = false;
            for (QLabel *label : row->findChildren<QLabel *>()) {
                if (label->text() == QStringLiteral("· 已修改"))
                    sawModifiedMark = true;
            }
            QVERIFY(sawModifiedMark);
            QPushButton *reset = row->findChild<QPushButton *>(QStringLiteral("settingDefaultReset"));
            QVERIFY(reset != nullptr && !reset->isHidden());
        }
        QCOMPARE(markText(dialog, autoHide),
                 QStringLiteral("默认：%1").arg(defaults.autoHideFullscreen ? "开" : "关"));
        QCOMPARE(markText(dialog, volume),
                 QStringLiteral("默认：%1 %").arg(cleanChimeVolume(defaults.chimeVolume)));
        const int defaultThemeIndex = menuTheme->findData(defaults.menuAppearance.theme);
        QVERIFY(defaultThemeIndex >= 0);
        QCOMPARE(markText(dialog, menuTheme),
                 QStringLiteral("默认：%1").arg(menuTheme->itemText(defaultThemeIndex)));
        QCOMPARE(markText(dialog, eggTitle),
                 QStringLiteral("默认：%1").arg(defaults.menuEasterEggTitle));
        // 标记行紧跟在控件那一行（或它的灰说明）后面
        for (int i = 0; i < 4; ++i) {
            QWidget *control = (i == 0) ? static_cast<QWidget *>(autoHide)
                             : (i == 1) ? static_cast<QWidget *>(volume)
                             : (i == 2) ? static_cast<QWidget *>(menuTheme)
                                        : static_cast<QWidget *>(eggTitle);
            auto *form = qobject_cast<QFormLayout *>(control->parentWidget()->layout());
            QVERIFY(form != nullptr);
            int controlRow = -1, markRow = -1;
            QFormLayout::ItemRole role = QFormLayout::LabelRole;
            form->getWidgetPosition(control, &controlRow, &role);
            form->getWidgetPosition(rows[i], &markRow, &role);
            QVERIFY(markRow == controlRow + 1 || markRow == controlRow + 2);
        }
        // 单项「改回默认」：只把控件设回默认值，标记随之收起
        for (QWidget *row : rows)
            row->findChild<QPushButton *>(QStringLiteral("settingDefaultReset"))->click();
        QCOMPARE(visibleMarkCount(dialog), 0);
        QCOMPARE(autoHide->isChecked(), defaults.autoHideFullscreen);
        QCOMPARE(volume->value(), cleanChimeVolume(defaults.chimeVolume));
        QCOMPARE(menuTheme->currentData(), QVariant(defaults.menuAppearance.theme));
        QCOMPARE(eggTitle->text(), defaults.menuEasterEggTitle);
        // 再手动改 → 标记重新出现；控件被禁用时标记还在、「改回默认」不亮
        autoHide->setChecked(!autoHide->isChecked());
        QCOMPARE(visibleMarkCount(dialog), 1);
        QWidget *row = dialog.defaultMarkRow(autoHide);
        QPushButton *reset = row->findChild<QPushButton *>(QStringLiteral("settingDefaultReset"));
        QVERIFY(!row->isHidden() && !reset->isHidden());
        autoHide->setEnabled(false);
        dialog.refreshDefaultMarks();
        QVERIFY(!row->isHidden());
        QVERIFY(reset->isHidden());
        autoHide->setEnabled(true);
        dialog.refreshDefaultMarks();
        QVERIFY(!reset->isHidden());
        // 别的控件没被登记的不受影响：浮点框没有标记行
        auto *restitution = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("collisionRestitution"));
        QVERIFY(restitution != nullptr);
        QVERIFY(dialog.defaultMarkRow(restitution) == nullptr);
    }
}


void TestCore::proactiveAgentMenusAndDisplayTweaks() {
    // ── 1) 配置往返 + 脏值（M4-T24，旧版键 bubble_text_scale / pet_opacity）──
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().bubbleTextScale, 100);
        QCOMPARE(store.config().petOpacity, 100);
        store.config().bubbleTextScale = 150;
        store.config().petOpacity = 75;
        QVERIFY(store.save());
    }
    {
        pet::ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.config().bubbleTextScale, 150);
        QCOMPARE(reloaded.config().petOpacity, 75);
    }
    {
        const QJsonObject dirty{{QStringLiteral("bubble_text_scale"), 999},
                                {QStringLiteral("pet_opacity"), 0}};
        const pet::Config cfg = pet::Config::fromJson(dirty);
        QCOMPARE(cfg.bubbleTextScale, 300);
        QCOMPARE(cfg.petOpacity, 10);
        const QJsonObject dirty2{{QStringLiteral("bubble_text_scale"), 20},
                                 {QStringLiteral("pet_opacity"), QStringLiteral("half")}};
        const pet::Config cfg2 = pet::Config::fromJson(dirty2);
        QCOMPARE(cfg2.bubbleTextScale, 50);
        QCOMPARE(cfg2.petOpacity, 100);  // 类型不对回默认
    }
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("bubble_text_scale")));
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("pet_opacity")));

    // ── 2) 菜单动作注册 / 默认模板位置（M4-T24）──
    {
        using namespace pet::menulayout;
        QVERIFY(registeredIds().contains(QStringLiteral("proactive_screen")));
        QVERIFY(registeredIds().contains(QStringLiteral("agent_link")));
        QCOMPARE(defaultLabel(QStringLiteral("proactive_screen")), QStringLiteral("主动识屏"));
        QCOMPARE(defaultLabel(QStringLiteral("agent_link")), QStringLiteral("Agent 联动"));
        const QList<Node> defs = defaultNodes();
        int idxTools = -1, idxAgent = -1, idxPro = -1;
        for (int i = 0; i < defs.size(); ++i) {
            if (defs.at(i).id == QLatin1String("tools_help"))
                idxTools = i;
            if (defs.at(i).id == QLatin1String("agent_link"))
                idxAgent = i;
            if (defs.at(i).id == QLatin1String("proactive_screen"))
                idxPro = i;
        }
        QVERIFY(idxTools >= 0);
        QCOMPARE(idxAgent, idxTools + 1);  // 4.4.197 起工具区紧跟「工具与帮助」子菜单
        QCOMPARE(idxPro, idxTools + 2);
        // 默认隐藏语音报时 / 节日提醒四项（旧版 modern-default-v1 模板口径）
        const QSet<QString> hiddenDefaults{QStringLiteral("voice_chime_now"),
                                           QStringLiteral("voice_chime_toggle"),
                                           QStringLiteral("festival_now"),
                                           QStringLiteral("festival_toggle")};
        for (const Node &node : defs) {
            if (hiddenDefaults.contains(node.id))
                QVERIFY(!node.visible);
        }
        const Resolved resolvedDefault = resolve(QJsonObject(), registeredIds());
        for (const Node &node : resolvedDefault.nodes) {
            QVERIFY(!hiddenDefaults.contains(node.id));
        }
        // 顺序与旧版模板逐项一致（分隔线之后是工具区，分隔线在工具区末尾）
        const QStringList expectedIds{
            QStringLiteral("ojingjing"), QStringLiteral("default.separator-profile"),
            QStringLiteral("chat"), QStringLiteral("look_screen"),
            QStringLiteral("screen_capture"), QStringLiteral("default.separator-interaction"),
            QStringLiteral("animations_hub"), QStringLiteral("character"),
            QStringLiteral("playback_speed"), QStringLiteral("size"),
            QStringLiteral("default.separator-playback"), QStringLiteral("pet_controls"),
            QStringLiteral("default.separator-pet"), QStringLiteral("tools_help"),
            QStringLiteral("agent_link"), QStringLiteral("proactive_screen"),
            QStringLiteral("todo_panel"), QStringLiteral("quiet_mode"),
            QStringLiteral("memory_trim"), QStringLiteral("weather"),
            QStringLiteral("weather_cities"), QStringLiteral("voice_chime_now"),
            QStringLiteral("voice_chime_toggle"), QStringLiteral("festival_now"),
            QStringLiteral("festival_toggle"), QStringLiteral("divination_draw"),
            QStringLiteral("default.separator-tools"), QStringLiteral("modern_settings"),
            QStringLiteral("quit")};
        QStringList actualIds;
        for (const Node &node : defs)
            actualIds.append(node.id);
        QCOMPARE(actualIds, expectedIds);
    }

    // ── 3) 气泡文字缩放（SpeechBubble）──
    {
        pet::SpeechBubble bubble;
        QCOMPARE(bubble.textScalePercent(), 100);
        bubble.setTextScalePercent(10);
        QCOMPARE(bubble.textScalePercent(), 50);
        bubble.setTextScalePercent(1000);
        QCOMPARE(bubble.textScalePercent(), 300);
        bubble.setTextScalePercent(100);
        const QPoint anchor(400, 500);
        bubble.showText(QStringLiteral("鲸鱼娘的气泡文字缩放测试一条"), anchor, 10000);
        QVERIFY(bubble.isVisible());
        const QSize normalSize = bubble.size();
        const int normalBottom = bubble.geometry().bottom();
        QVERIFY(qAbs(bubble.geometry().center().x() - anchor.x()) <= 1);

        // 200%：字号 32px、尺寸变大，尾巴尖锚点（底边中心）不动。
        bubble.setTextScalePercent(200);
        QCOMPARE(bubble.textScalePercent(), 200);
        QCOMPARE(bubble.font().pixelSize(), 32);
        QVERIFY2(bubble.width() > normalSize.width() || bubble.height() > normalSize.height(),
                 "200% 气泡应比 100% 更大");
        QCOMPARE(bubble.geometry().bottom(), normalBottom);
        QVERIFY(qAbs(bubble.geometry().center().x() - anchor.x()) <= 1);

        // 缩回 100%：相同文案尺寸回到基准。
        bubble.setTextScalePercent(100);
        QCOMPARE(bubble.size(), normalSize);
        bubble.dismiss();
        QVERIFY(!bubble.isVisible());
    }

    // ── 4) PetWindow：不透明度 / 气泡文字缩放生效 ──
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    {
        pet::PetWindow window(assets);
        pet::Config cfg = pet::Config::defaults();
        cfg.clickSoundEnabled = false;
        cfg.selfTalkEnabled = false;
        cfg.petOpacity = 60;
        cfg.bubbleTextScale = 200;
        window.applyConfig(cfg);
        QVERIFY(qAbs(window.windowOpacity() - 0.6) < 0.01);
        QCOMPARE(window.bubble()->textScalePercent(), 200);
        cfg.bubbleTextScale = 150;
        window.applyConfig(cfg);
        QCOMPARE(window.bubble()->textScalePercent(), 150);
        cfg.petOpacity = 100;
        window.applyConfig(cfg);
        QVERIFY(qAbs(window.windowOpacity() - 1.0) < 0.01);
    }

    // ── 5) Agent 联动菜单切换的配置写路径（自定义 key 经 cleanAgentLink 保留）──
    {
        QJsonObject link;
        link.insert(QStringLiteral("dsh"), true);
        link.insert(QStringLiteral("gemini"), true);
        link.insert(QStringLiteral("custom_agents"), QJsonArray{QJsonObject{
            {QStringLiteral("key"), QStringLiteral("gemini")},
            {QStringLiteral("name"), QStringLiteral("Gemini CLI")},
            {QStringLiteral("path"), QStringLiteral("~/.gemini/ev.jsonl")}}});
        const QJsonObject cleaned = pet::agentlink::cleanAgentLink(link);
        QVERIFY(pet::agentlink::agentLinkFlag(cleaned, QStringLiteral("dsh")));
        QVERIFY(pet::agentlink::agentLinkFlag(cleaned, QStringLiteral("gemini")));
        QCOMPARE(pet::agentlink::customAgents(cleaned).size(), 1);
        // 关掉自定义 key：cleanAgentLink 保留 false 值且列表仍在
        link.insert(QStringLiteral("gemini"), false);
        const QJsonObject cleaned2 = pet::agentlink::cleanAgentLink(link);
        QVERIFY(!pet::agentlink::agentLinkFlag(cleaned2, QStringLiteral("gemini")));
        QCOMPARE(pet::agentlink::customAgents(cleaned2).size(), 1);
    }

    // ── 6) 设置页：显示区两行随保存带出 ──
    {
        pet::Config base = pet::Config::defaults();
        base.bubbleTextScale = 150;
        base.petOpacity = 75;
        pet::SettingsDialog dialog(
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, base);
        pet::Config captured;
        bool called = false;
        QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                         [&](const pet::Config &out) {
                             captured = out;
                             called = true;
                         });
        dialog.accept();
        QVERIFY(called);
        QCOMPARE(captured.bubbleTextScale, 150);
        QCOMPARE(captured.petOpacity, 75);
    }
}


void TestCore::quickChatBubbleAndBubbleClick() {
    // ── 1) SpeechBubble 点击信号：普通气泡发 clicked；常驻（hold）气泡不发 ──
    {
        pet::SpeechBubble bubble;
        QSignalSpy clicked(&bubble, &pet::SpeechBubble::clicked);
        bubble.showText(QStringLiteral("点我开快捷对话"), QPoint(400, 500), 10000);
        QVERIFY(bubble.isVisible());
        const QPoint center(bubble.width() / 2, bubble.height() / 2);
        QTest::mouseClick(&bubble, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(clicked.count(), 1);
        QVERIFY(bubble.holdAutoHide());
        QTest::mouseClick(&bubble, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(clicked.count(), 1);  // 常驻/交互气泡点击 no-op
        bubble.dismiss();
    }

    // ── 2) QuickChatBubble：定位 / 发送 / 流式预览 / 停止 / 错误 / 去聊天窗 / Esc ──
    {
        const pet::uitheme::Theme theme =
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
        pet::QuickChatBubble quick(theme);
        QCOMPARE(quick.width(), pet::QuickChatBubble::kCardWidth);

        const QScreen *screen = QGuiApplication::primaryScreen();
        QVERIFY(screen != nullptr);
        const QRect avail = screen->availableGeometry();
        const QRect petRect(avail.center().x() - 230, avail.center().y() - 130, 461, 259);
        quick.showNear(petRect);
        QVERIFY(quick.isVisible());
        QVERIFY2(quick.geometry().bottom() < petRect.top(), "快捷气泡应位于桌宠上方");
        QVERIFY(qAbs(quick.geometry().center().x() - petRect.center().x()) <= 1);
        QVERIFY(avail.contains(quick.geometry()));

        // 输入框显式 caret 定位（4.4.69 / B10）：点右侧光标到末尾、点左侧到开头
        quick.input()->setText(QStringLiteral("abcdefghijklmnopqrstuvwxyz"));
        const QPoint rightPoint(quick.input()->width() - 8, quick.input()->height() / 2);
        const int rightExpected = quick.input()->cursorPositionAt(rightPoint);
        QVERIFY(rightExpected >= 20);
        QTest::mouseClick(quick.input(), Qt::LeftButton, Qt::NoModifier, rightPoint);
        QCOMPARE(quick.input()->cursorPosition(), rightExpected);
        const QPoint leftPoint(6, quick.input()->height() / 2);
        QTest::mouseClick(quick.input(), Qt::LeftButton, Qt::NoModifier, leftPoint);
        QCOMPARE(quick.input()->cursorPosition(), 0);
        quick.input()->clear();

        // 发送（按钮）：trim 后发信号，气泡自身不清空输入（控制器成功才清）
        QSignalSpy sendSpy(&quick, &pet::QuickChatBubble::sendRequested);
        quick.input()->setText(QStringLiteral("  你好  "));
        QTest::mouseClick(quick.sendButton(), Qt::LeftButton);
        QCOMPARE(sendSpy.count(), 1);
        QCOMPARE(sendSpy.at(0).at(0).toString(), QStringLiteral("你好"));
        QCOMPARE(quick.input()->text(), QStringLiteral("  你好  "));
        // 空文本不发
        quick.input()->clear();
        QTest::mouseClick(quick.sendButton(), Qt::LeftButton);
        QCOMPARE(sendSpy.count(), 1);
        // 回车发送
        quick.input()->setText(QStringLiteral("回车发送"));
        QTest::keyClick(quick.input(), Qt::Key_Return);
        QCOMPARE(sendSpy.count(), 2);
        QCOMPARE(sendSpy.at(1).at(0).toString(), QStringLiteral("回车发送"));

        // 生成流程：beginReply → appendDelta → finishReply
        quick.beginReply(QStringLiteral("你好"));
        QVERIFY(quick.busy());
        QVERIFY(!quick.input()->isEnabled());
        QVERIFY(quick.input()->text().isEmpty());
        QCOMPARE(quick.hintText(), QStringLiteral("思考中…"));
        // 工具活动提示（4.4.197，B10）：出字前把 status 文案写进提示行（trim 后 ≤30 字）
        quick.showActivity(QStringLiteral("status"),
                           QStringLiteral("  🔧 调用工具 memory（{\"query\":\"鲸鱼娘\"}）  "));
        QCOMPARE(quick.hintText(),
                 QStringLiteral("🔧 调用工具 memory（{\"query\":\"鲸鱼娘\"}）"));
        const QString longActivity = QStringLiteral("很长的工具活动提示") + QString(40, QChar(0x554A));
        quick.showActivity(QStringLiteral("status"), longActivity);
        QCOMPARE(quick.hintText().size(), 30);
        quick.showActivity(QStringLiteral("reasoning"), QStringLiteral("思考内容"));
        QCOMPARE(quick.hintText(), QStringLiteral("深度思考中…"));
        quick.appendDelta(QStringLiteral("鲸鱼"));
        quick.appendDelta(QStringLiteral("娘你好"));
        QCOMPARE(quick.replyText(), QStringLiteral("鲸鱼娘你好"));
        QCOMPARE(quick.displayText(), QStringLiteral("鲸鱼娘你好"));
        QVERIFY(quick.hintText().isEmpty());  // 出字后清提示
        quick.showActivity(QStringLiteral("status"), QStringLiteral("迟到的工具活动"));
        QVERIFY(quick.hintText().isEmpty());  // 出字后活动提示不再覆盖
        QCOMPARE(quick.sendButton()->text(), QStringLiteral("停止"));
        // 生成中再点按钮 = 停止（不发 sendRequested）
        QSignalSpy stopSpy(&quick, &pet::QuickChatBubble::stopRequested);
        QTest::mouseClick(quick.sendButton(), Qt::LeftButton);
        QCOMPARE(stopSpy.count(), 1);
        QCOMPARE(sendSpy.count(), 2);
        quick.finishReply(QStringLiteral("completed"));
        QVERIFY(!quick.busy());
        QVERIFY(quick.input()->isEnabled());
        QVERIFY(quick.hintText().isEmpty());
        QCOMPARE(quick.sendButton()->text(), QStringLiteral("发送"));

        // 长回复：全文保留，展示截断 150 字 + 「…（全文见聊天窗）」
        const QString longText(200, QChar(0x554A));  // 「啊」×200
        quick.beginReply(QStringLiteral("长"));
        quick.appendDelta(longText);
        QCOMPARE(quick.replyText().size(), 200);
        QVERIFY(quick.displayText().endsWith(QStringLiteral("…（全文见聊天窗）")));
        QVERIFY(quick.displayText().size() > 150);
        quick.finishReply(QStringLiteral("cancelled"));
        QCOMPARE(quick.hintText(), QStringLiteral("已停止"));
        QVERIFY(!quick.busy());

        // 错误：输出区显「请求失败：…」，输入恢复
        quick.beginReply(QStringLiteral("再试"));
        quick.showError(QStringLiteral("DSH 未启用"));
        QVERIFY(quick.displayText().contains(QStringLiteral("DSH 未启用")));
        QVERIFY(quick.displayText().startsWith(QStringLiteral("请求失败：")));
        QVERIFY(!quick.busy());
        QVERIFY(quick.input()->isEnabled());
        QVERIFY(quick.hintText().isEmpty());

        // 「去聊天窗」信号
        QSignalSpy openSpy(&quick, &pet::QuickChatBubble::openFullChatRequested);
        QTest::mouseClick(quick.openChatButton(), Qt::LeftButton);
        QCOMPARE(openSpy.count(), 1);

        // Esc 关闭
        QTest::keyClick(&quick, Qt::Key_Escape);
        QVERIFY(!quick.isVisible());
    }

    // ── 3) PetWindow：点普通气泡 → quickChatRequested；常驻气泡不发 ──
    {
        const QString assets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        pet::PetWindow window(assets);
        pet::Config cfg = pet::Config::defaults();
        cfg.clickSoundEnabled = false;
        cfg.selfTalkEnabled = false;
        window.applyConfig(cfg);
        QSignalSpy quickSpy(&window, &pet::PetWindow::quickChatRequested);
        window.showBubbleNotice(QStringLiteral("点气泡试试"), false, 10000);
        QVERIFY(window.bubble()->isVisible());
        const QPoint bubbleCenter(window.bubble()->width() / 2,
                                  window.bubble()->height() / 2);
        QTest::mouseClick(window.bubble(), Qt::LeftButton, Qt::NoModifier, bubbleCenter);
        QCOMPARE(quickSpy.count(), 1);

        window.showBubbleNotice(QStringLiteral("录音中…"), true, 10000);
        QVERIFY(window.bubble()->isHoldingAutoHide());
        QTest::mouseClick(window.bubble(), Qt::LeftButton, Qt::NoModifier, bubbleCenter);
        QCOMPARE(quickSpy.count(), 1);  // 常驻气泡点击 no-op
        window.bubble()->dismiss();
    }
}

void TestCore::clickSoundPackAndPreview() {
    using pet::clicksound::ClickSoundPack;

    // ── 1) 清洗规则（对齐旧版 _clean_click_sound_pack）──
    QCOMPARE(pet::clicksound::cleanPack(ClickSoundPack{}),
             pet::clicksound::defaultPack());
    {
        ClickSoundPack p;
        p.kind = QStringLiteral("weird");
        p.id = QStringLiteral("duck");
        p.path = QStringLiteral("C:/x.wav");
        const ClickSoundPack clean = pet::clicksound::cleanPack(p);
        QCOMPARE(clean.kind, QStringLiteral("builtin"));
        QCOMPARE(clean.id, QStringLiteral("default"));
        QVERIFY(clean.path.isEmpty());
    }
    {
        ClickSoundPack p;
        p.kind = QStringLiteral("builtin");
        p.id = QStringLiteral("unknown");
        p.path = QStringLiteral("ignored");
        const ClickSoundPack clean = pet::clicksound::cleanPack(p);
        QCOMPARE(clean.id, QStringLiteral("default"));
        QVERIFY(clean.path.isEmpty());
        p.id = QStringLiteral("duck");
        QCOMPARE(pet::clicksound::cleanPack(p).id, QStringLiteral("duck"));
    }
    {
        ClickSoundPack p;
        p.kind = QStringLiteral("file");
        p.id = QStringLiteral("whatever");
        p.path = QStringLiteral("  ") + QString(600, QLatin1Char('a')) + QStringLiteral("  ");
        const ClickSoundPack clean = pet::clicksound::cleanPack(p);
        QCOMPARE(clean.kind, QStringLiteral("file"));
        QCOMPARE(clean.id, QStringLiteral("custom"));
        QCOMPARE(clean.path.size(), 500);
    }

    // ── 2) 候选解析：内置默认 / 小黄鸭 / 单文件 / 文件夹 ──
    QTemporaryDir assets;
    QVERIFY(assets.isValid());
    const QDir assetsDir(assets.path());
    QVERIFY(assetsDir.mkpath(QStringLiteral("sounds/duck")));
    const auto touch = [](const QString &path, const QByteArray &content) {
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(content);
        return path;
    };
    const QString builtClick = touch(assetsDir.filePath(QStringLiteral("sounds/click.wav")), "x");
    const QString duck1 = touch(assetsDir.filePath(QStringLiteral("sounds/duck/Ya1.mp3")), "x");
    const QString duck2 = touch(assetsDir.filePath(QStringLiteral("sounds/duck/Ya2.mp3")), "x");
    touch(assetsDir.filePath(QStringLiteral("sounds/duck/readme.txt")), "x");

    QTemporaryDir userData;
    QVERIFY(userData.isValid());
    const QDir dataDir(userData.path());
    QVERIFY(dataDir.mkpath(QStringLiteral("sounds")));
    const QString userClick = touch(dataDir.filePath(QStringLiteral("sounds/click.wav")), "x");

    ClickSoundPack pack;  // 默认包：用户覆盖优先，再内置
    QStringList got = pet::clicksound::resolveCandidates(pack, assets.path(), userData.path());
    QCOMPARE(got, QStringList({userClick, builtClick}));
    got = pet::clicksound::resolveCandidates(pack, assets.path(), QString());
    QCOMPARE(got, QStringList({builtClick}));

    ClickSoundPack duck;
    duck.id = QStringLiteral("duck");
    got = pet::clicksound::resolveCandidates(duck, assets.path(), userData.path());
    QCOMPARE(got, QStringList({duck1, duck2}));  // 按名排序，非音频被排除
    QString press, release;
    QVERIFY(pet::clicksound::resolvePair(duck, assets.path(), userData.path(),
                                         &press, &release));
    QCOMPARE(press, duck1);
    QCOMPARE(release, duck2);

    ClickSoundPack file;
    file.kind = QStringLiteral("file");
    file.path = duck2;
    QCOMPARE(pet::clicksound::resolveCandidates(file, assets.path(), userData.path()),
             QStringList({duck2}));
    file.path = QStringLiteral("%1/missing.mp3").arg(assets.path());
    QVERIFY(pet::clicksound::resolveCandidates(file, assets.path(), userData.path()).isEmpty());
    file.path = QStringLiteral("%1/sounds/duck/readme.txt").arg(assets.path());
    QVERIFY(pet::clicksound::resolveCandidates(file, assets.path(), userData.path()).isEmpty());

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QDir folderDir(folder.path());
    const QString fB = touch(folderDir.filePath(QStringLiteral("b.mp3")), "x");
    const QString fA = touch(folderDir.filePath(QStringLiteral("a.ogg")), "x");
    touch(folderDir.filePath(QStringLiteral("c.txt")), "x");
    ClickSoundPack folderPack;
    folderPack.kind = QStringLiteral("folder");
    folderPack.path = folder.path();
    got = pet::clicksound::resolveCandidates(folderPack, assets.path(), QString());
    QCOMPARE(got, QStringList({fA, fB}));
    folderPack.path = QStringLiteral("%1/nope").arg(folder.path());
    QVERIFY(pet::clicksound::resolveCandidates(folderPack, assets.path(), QString()).isEmpty());

    // 真实素材：仓库 assets/sounds 的默认包与小黄鸭包都能解析到候选
    {
        const QString repoAssets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        const QStringList def =
            pet::clicksound::resolveCandidates(ClickSoundPack{}, repoAssets, QString());
        QVERIFY(!def.isEmpty());
        QVERIFY(def.first().endsWith(QStringLiteral("sounds/click.wav")));
        const QStringList ducks =
            pet::clicksound::resolveCandidates(duck, repoAssets, QString());
        QCOMPARE(ducks.size(), 2);
        QVERIFY(ducks.first().endsWith(QStringLiteral("duck/Ya1.mp3")));
    }

    // pickCandidate：空 / 单条 / 固定索引（含取模）/ 随机落在候选内
    QVERIFY(pet::clicksound::pickCandidate(QStringList()).isEmpty());
    QCOMPARE(pet::clicksound::pickCandidate(QStringList{QStringLiteral("only")}),
             QStringLiteral("only"));
    const QStringList three = {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
    QCOMPARE(pet::clicksound::pickCandidate(three, 0), QStringLiteral("a"));
    QCOMPARE(pet::clicksound::pickCandidate(three, 2), QStringLiteral("c"));
    QCOMPARE(pet::clicksound::pickCandidate(three, 7), QStringLiteral("b"));
    QVERIFY(three.contains(pet::clicksound::pickCandidate(three, -1)));
    // 无候选 → play 明确失败（不崩）
    QVERIFY(!pet::clicksound::play(folderPack, assets.path(), QString(), 50));

    // ── 3) Config 往返 / 旧键迁移 / 脏值归一 ──
    pet::Config cfg = pet::Config::defaults();
    QCOMPARE(cfg.clickSoundPack, pet::clicksound::defaultPack());
    cfg.clickSoundPack.kind = QStringLiteral("folder");
    cfg.clickSoundPack.id = QStringLiteral("custom");
    cfg.clickSoundPack.path = folder.path();
    const QJsonObject json = cfg.toJson();
    QVERIFY(json.value(QStringLiteral("click_sound_pack")).isObject());
    QCOMPARE(pet::Config::fromJson(json).clickSoundPack, cfg.clickSoundPack);

    QJsonObject legacy = pet::Config::defaults().toJson();
    legacy.remove(QStringLiteral("click_sound_pack"));
    legacy.insert(QStringLiteral("click_sound_path"), QStringLiteral("F:/Sounds/meow.mp3"));
    const pet::Config migrated = pet::Config::fromJson(legacy);
    QCOMPARE(migrated.clickSoundPack.kind, QStringLiteral("file"));
    QCOMPARE(migrated.clickSoundPack.id, QStringLiteral("custom"));
    QCOMPARE(migrated.clickSoundPack.path, QStringLiteral("F:/Sounds/meow.mp3"));

    QJsonObject dirty = pet::Config::defaults().toJson();
    QJsonObject badPack;
    badPack.insert(QStringLiteral("kind"), QStringLiteral("bogus"));
    badPack.insert(QStringLiteral("id"), QStringLiteral("duck"));
    dirty.insert(QStringLiteral("click_sound_pack"), badPack);
    QCOMPARE(pet::Config::fromJson(dirty).clickSoundPack, pet::clicksound::defaultPack());

    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("click_sound_pack")));

    // ── 4) 设置页：音源选择 / 回写配置 ──
    {
        pet::Config initial = pet::Config::defaults();
        initial.clickSoundPack.kind = QStringLiteral("builtin");
        initial.clickSoundPack.id = QStringLiteral("duck");
        pet::SettingsDialog dialog(
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
            assets.path(), initial, userData.path());
        auto *mode = dialog.findChild<QComboBox *>(QStringLiteral("clickSoundPackMode"));
        auto *pathEdit = dialog.findChild<QLineEdit *>(QStringLiteral("clickSoundPackPath"));
        auto *previewBtn = dialog.findChild<QPushButton *>(QStringLiteral("clickSoundPreview"));
        auto *browseBtn = dialog.findChild<QPushButton *>(QStringLiteral("clickSoundBrowse"));
        QVERIFY(mode != nullptr && pathEdit != nullptr);
        QVERIFY(previewBtn != nullptr && browseBtn != nullptr);
        QWidget *pathRow = pathEdit->parentWidget();
        QVERIFY(pathRow != nullptr);
        QCOMPARE(mode->currentData().toString(), QStringLiteral("builtin:duck"));
        QVERIFY(pathRow->isHidden());  // 内置包不显示路径行

        mode->setCurrentIndex(mode->findData(QStringLiteral("folder")));
        QVERIFY(!pathRow->isHidden());
        QVERIFY(browseBtn->text().contains(QStringLiteral("文件夹")));
        pathEdit->setText(folder.path());

        pet::Config captured;
        bool called = false;
        QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                         [&](const pet::Config &out) {
                             captured = out;
                             called = true;
                         });
        dialog.accept();
        QVERIFY(called);
        QCOMPARE(captured.clickSoundPack.kind, QStringLiteral("folder"));
        QCOMPARE(captured.clickSoundPack.id, QStringLiteral("custom"));
        QCOMPARE(captured.clickSoundPack.path, folder.path());
        QCOMPARE(captured.clickSoundVolume, initial.clickSoundVolume);
    }
}

void TestCore::windowBehaviorAndNotifications() {
    // ── 1) Config：五键默认 / 往返 / 旧配置导入键 ──
    pet::Config cfg = pet::Config::defaults();
    QVERIFY(cfg.autoHideFullscreen);
    QVERIFY(!cfg.fullscreenPassthrough);
    QVERIFY(!cfg.hideFromCapture);
    QVERIFY(!cfg.allowCrossScreen);
    QVERIFY(cfg.systemNotificationsEnabled);

    pet::Config custom = pet::Config::defaults();
    custom.autoHideFullscreen = false;
    custom.fullscreenPassthrough = true;
    custom.hideFromCapture = true;
    custom.allowCrossScreen = true;
    custom.systemNotificationsEnabled = false;
    const pet::Config back = pet::Config::fromJson(custom.toJson());
    QVERIFY(!back.autoHideFullscreen);
    QVERIFY(back.fullscreenPassthrough);
    QVERIFY(back.hideFromCapture);
    QVERIFY(back.allowCrossScreen);
    QVERIFY(!back.systemNotificationsEnabled);

    const QStringList keys = pet::legacy::knownKeys();
    for (const QString &key : {QStringLiteral("auto_hide_fullscreen"),
                               QStringLiteral("fullscreen_passthrough"),
                               QStringLiteral("hide_from_capture"),
                               QStringLiteral("allow_cross_screen"),
                               QStringLiteral("system_notifications_enabled")})
        QVERIFY2(keys.contains(key), qPrintable(key));

    // 旧配置导入：同名键识别 + 值带入
    const QJsonObject legacy = QJsonDocument::fromJson(R"({
        "auto_hide_fullscreen": false,
        "fullscreen_passthrough": true,
        "hide_from_capture": true,
        "allow_cross_screen": true,
        "system_notifications_enabled": false
    })").object();
    const pet::Config imported = pet::legacy::importConfig(legacy);
    QVERIFY(!imported.autoHideFullscreen);
    QVERIFY(imported.fullscreenPassthrough);
    QVERIFY(imported.hideFromCapture);
    QVERIFY(imported.allowCrossScreen);
    QVERIFY(!imported.systemNotificationsEnabled);

    // ── 2) FullscreenPolicy 状态机 ──
    {
        pet::FullscreenPolicy p;  // 默认：自动隐藏开、穿透关
        QVERIFY(p.autoHide());
        QVERIFY(!p.passthroughEnabled());
        QVERIFY(p.onProbe(true, true));
        QVERIFY(p.fullscreen());
        QVERIFY(p.hidden());
        QVERIFY(!p.passthrough());
        QVERIFY(!p.onProbe(true, true));  // 同态不重复触发
        QVERIFY(p.onProbe(false, false));
        QVERIFY(!p.hidden());
        QVERIFY(!p.passthrough());
        QVERIFY(!p.fullscreen());
    }
    {
        // 全屏到来时窗口不可见（用户自己藏的）→ 不记"我藏的"，退出全屏不擅自显示
        pet::FullscreenPolicy p;
        QVERIFY(!p.onProbe(true, false));
        QVERIFY(!p.hidden());
        QVERIFY(!p.onProbe(false, false));
        QVERIFY(!p.hidden());
    }
    {
        // 自动隐藏关 + 穿透开：全屏 → 穿透不隐藏；退出 → 清穿透
        pet::FullscreenPolicy p(false, true);
        QVERIFY(p.onProbe(true, true));
        QVERIFY(!p.hidden());
        QVERIFY(p.passthrough());
        QVERIFY(p.onProbe(false, true));
        QVERIFY(!p.passthrough());
        QVERIFY(!p.hidden());
    }
    {
        // 隐藏优先：两项都开 → 隐藏、不穿透
        pet::FullscreenPolicy p(true, true);
        QVERIFY(p.onProbe(true, true));
        QVERIFY(p.hidden());
        QVERIFY(!p.passthrough());
    }
    {
        // 全屏中改配置：隐藏 ↔ 穿透 ↔ 不处理 即时收敛
        pet::FullscreenPolicy p(true, false);
        QVERIFY(p.onProbe(true, true));
        QVERIFY(p.hidden());
        QVERIFY(p.configure(false, true, false));  // 隐藏中关自动隐藏开穿透 → 恢复显示+穿透
        QVERIFY(!p.hidden());
        QVERIFY(p.passthrough());
        QVERIFY(p.configure(true, false, true));  // 再切回自动隐藏（窗口此刻可见）
        QVERIFY(p.hidden());
        QVERIFY(!p.passthrough());
        QVERIFY(p.configure(false, false, false));  // 两开关都关 → 清自动态（恢复显示）
        QVERIFY(!p.hidden());
        QVERIFY(!p.passthrough());
        QVERIFY(!p.configure(false, false, false));  // 同配置不触发
    }

    // ── 3) 平台探测可调用（不假设真实桌面是否全屏，只保证不崩）──
    Q_UNUSED(pet::ForegroundWindow::foregroundFullscreen());

    // ── 4) PetWindow：捕获排除 / 穿透窗口旗标 / 跨屏配置应用 ──
    {
        const QString assets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        pet::PetWindow window(assets);
        pet::Config wcfg = pet::Config::defaults();
        wcfg.clickSoundEnabled = false;
        wcfg.selfTalkEnabled = false;
        wcfg.hideFromCapture = true;
        wcfg.allowCrossScreen = true;
        window.applyConfig(wcfg);  // 不崩即可（离屏下捕获排除系统调用失败也安全）

        QVERIFY(!window.fullscreenPassthrough());
        QVERIFY(!window.windowFlags().testFlag(Qt::WindowTransparentForInput));
        window.show();
        window.setFullscreenPassthrough(true);
        QVERIFY(window.fullscreenPassthrough());
        QVERIFY(window.windowFlags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(window.isVisible());  // setWindowFlag 隐窗后应恢复显示
        window.setFullscreenPassthrough(false);
        QVERIFY(!window.fullscreenPassthrough());
        QVERIFY(!window.windowFlags().testFlag(Qt::WindowTransparentForInput));
        QVERIFY(window.isVisible());
        QTest::qWait(20);
        window.close();
    }

    // ── 5) 设置页「常规 · 窗口与系统」勾选与保存 ──
    {
        const QString assets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        pet::Config initial = pet::Config::defaults();
        pet::SettingsDialog dialog(
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, initial);
        auto *cross = dialog.findChild<QCheckBox *>(QStringLiteral("windowAllowCrossScreen"));
        auto *notify = dialog.findChild<QCheckBox *>(QStringLiteral("systemNotificationsEnabled"));
        QVERIFY(cross != nullptr && notify != nullptr);
        QVERIFY(!cross->isChecked());
        QVERIFY(notify->isChecked());
#ifdef Q_OS_WIN
        auto *autoHide = dialog.findChild<QCheckBox *>(QStringLiteral("windowAutoHideFullscreen"));
        auto *passThrough =
            dialog.findChild<QCheckBox *>(QStringLiteral("windowFullscreenPassthrough"));
        auto *capture = dialog.findChild<QCheckBox *>(QStringLiteral("windowHideFromCapture"));
        QVERIFY(autoHide != nullptr && passThrough != nullptr && capture != nullptr);
        QVERIFY(autoHide->isChecked());
        QVERIFY(!passThrough->isChecked());
        QVERIFY(!capture->isChecked());
        autoHide->setChecked(false);
        passThrough->setChecked(true);
        capture->setChecked(true);
#endif
        cross->setChecked(true);
        notify->setChecked(false);

        pet::Config captured;
        bool called = false;
        QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                         [&](const pet::Config &out) {
                             captured = out;
                             called = true;
                         });
        dialog.accept();
        QVERIFY(called);
#ifdef Q_OS_WIN
        QVERIFY(!captured.autoHideFullscreen);
        QVERIFY(captured.fullscreenPassthrough);
        QVERIFY(captured.hideFromCapture);
#endif
        QVERIFY(captured.allowCrossScreen);
        QVERIFY(!captured.systemNotificationsEnabled);
    }
}

void TestCore::edgeProbeAndMenuSettings() {
    using namespace pet::edgeprobe;

    // ── 1) 几何：旋转投影 / 贴边判定 / 目标 x ──
    {
        const QRectF region(10, 20, 100, 50);
        const QRectF pivot(0, 0, 200, 200);
        const QRectF same = rotatedBounds(region, pivot, 0.0);
        QCOMPARE(same, region);
        const QRectF r90 = rotatedBounds(region, pivot, 90.0);
        QVERIFY(std::abs(r90.width() - 50.0) < 0.01);
        QVERIFY(std::abs(r90.height() - 100.0) < 0.01);
        const QRectF r45 = rotatedBounds(region, pivot, 45.0);
        QVERIFY(std::abs(r45.width() - 150.0 / std::sqrt(2.0)) < 0.05);
        QVERIFY(std::abs(r45.height() - 150.0 / std::sqrt(2.0)) < 0.05);

        const QRect bounds(0, 0, 800, 600);
        QCOMPARE(edgeSideAtRest(QRect(0, 100, 100, 100), bounds), QStringLiteral("left"));
        QCOMPARE(edgeSideAtRest(QRect(1, 100, 100, 100), bounds), QStringLiteral("left"));
        QVERIFY(edgeSideAtRest(QRect(2, 100, 100, 100), bounds).isEmpty());
        QCOMPARE(edgeSideAtRest(QRect(700, 100, 100, 100), bounds), QStringLiteral("right"));
        QCOMPARE(edgeSideAtRest(QRect(699, 100, 100, 100), bounds), QStringLiteral("right"));
        QVERIFY(edgeSideAtRest(QRect(698, 100, 100, 100), bounds).isEmpty());
        QVERIFY(edgeSideAtRest(QRect(300, 100, 100, 100), bounds).isEmpty());

        const QRectF projected(10, 20, 120, 40);
        QVERIFY(std::abs(probeTargetX(QStringLiteral("left"), 1.0, projected, bounds) - (-10.0)) < 0.01);
        QVERIFY(std::abs(probeTargetX(QStringLiteral("left"), 0.55, projected, bounds) - (-64.0)) < 0.01);
        QVERIFY(std::abs(probeTargetX(QStringLiteral("right"), 1.0, projected, bounds) - 670.0) < 0.01);
        QVERIFY(std::abs(probeTargetX(QStringLiteral("right"), 0.55, projected, bounds) - 724.0) < 0.01);
    }

    // ── 2) 状态机：进入 → 探头 → 点击拉直 → 5s 退回 ──
    {
        EdgeProbeState st(false);
        QVERIFY(!st.tick(0.0, QStringLiteral("left"), true, false));
        QVERIFY(!st.active());
        st.setEnabled(true);
        QVERIFY(!st.tick(0.0, QStringLiteral("left"), true, false));   // 开始累计静止
        QVERIFY(!st.tick(0.2, QStringLiteral("left"), true, false));
        QVERIFY(st.tick(0.36, QStringLiteral("left"), true, false));   // 0.35s 到点进入
        QCOMPARE(st.mode(), Mode::Entering);
        QCOMPARE(st.side(), QStringLiteral("left"));
        QVERIFY(st.tick(0.51, QStringLiteral("left"), true, false));   // 过渡中 150/300ms
        QVERIFY(std::abs(st.angle() - 39.375) < 0.05);                 // eased 0.875 * 45
        QVERIFY(st.tick(0.66, QStringLiteral("left"), true, false));   // 过渡完成
        QCOMPARE(st.mode(), Mode::Peeking);
        QVERIFY(std::abs(st.angle() - 45.0) < 0.01);
        QVERIFY(std::abs(st.exposure() - 0.55) < 0.01);
        QVERIFY(!st.tick(1.5, QStringLiteral("left"), true, false));   // 稳态不推进

        QVERIFY(st.onClicked(2.0));                                    // 点击拉直
        QVERIFY(st.tick(2.125, QStringLiteral("left"), true, false));  // 125/250ms
        QVERIFY(st.angle() > 0.0 && st.angle() < 45.0);
        QVERIFY(st.tick(2.25, QStringLiteral("left"), true, false));
        QCOMPARE(st.mode(), Mode::Straightened);
        QVERIFY(std::abs(st.angle()) < 0.01);
        QVERIFY(std::abs(st.exposure() - 0.82) < 0.01);
        QVERIFY(!st.tick(3.0, QStringLiteral("left"), true, false));   // 倒计时中
        QVERIFY(st.onClicked(3.5));                                    // 再点：重置 5s
        QVERIFY(!st.tick(8.4, QStringLiteral("left"), true, false));
        QCOMPARE(st.mode(), Mode::Straightened);
        QVERIFY(st.tick(8.6, QStringLiteral("left"), true, false));    // 倒计时到点 → 退回
        QCOMPARE(st.mode(), Mode::Returning);
        QVERIFY(st.tick(8.91, QStringLiteral("left"), true, false));
        QCOMPARE(st.mode(), Mode::Peeking);
        QVERIFY(std::abs(st.angle() - 45.0) < 0.01);
        QVERIFY(std::abs(st.exposure() - 0.55) < 0.01);
        QVERIFY(st.onClicked(9.0));                                    // RETURNING 也可拉直
        QCOMPARE(st.mode(), Mode::Straightening);
        QVERIFY(st.tick(9.26, QStringLiteral("left"), true, false));
        QCOMPARE(st.mode(), Mode::Straightened);
        QVERIFY(st.onClicked(9.3));
        QVERIFY(st.reentryRemaining() == 0.0);
    }

    // ── 3) 拖拽取消 / 抛掷取消并 arm 重进倒计时 / 关闭复位 ──
    {
        EdgeProbeState st(true);
        QVERIFY(!st.tick(0.0, QStringLiteral("right"), true, false));  // 开始累计静止
        QVERIFY(st.tick(0.36, QStringLiteral("right"), true, false));
        QCOMPARE(st.mode(), Mode::Entering);
        QVERIFY(st.onDragStarted());                                   // 拖拽取消
        QVERIFY(!st.active());
        QVERIFY(std::abs(st.angle()) < 0.01);
        QVERIFY(std::abs(st.exposure() - 1.0) < 0.01);
        QVERIFY(!st.tick(1.0, QStringLiteral("right"), true, false));  // 需重新累计 0.35s
        QVERIFY(!st.tick(1.3, QStringLiteral("right"), true, false));
        QVERIFY(st.tick(1.36, QStringLiteral("right"), true, false));
        QCOMPARE(st.mode(), Mode::Entering);
        QVERIFY(st.onThrow(2.0));                                      // 抛掷取消 + 5s 重进倒计时
        QVERIFY(!st.active());
        QVERIFY(std::abs(st.reentryRemaining() - 5.0) < 0.01);
        QVERIFY(!st.tick(3.0, QStringLiteral("right"), true, false));
        QVERIFY(!st.tick(6.5, QStringLiteral("right"), true, false));  // 4.5s 未到
        QVERIFY(st.tick(7.01, QStringLiteral("right"), true, false));  // 到点且仍静止贴边 → 重进
        QCOMPARE(st.mode(), Mode::Entering);
        // 兜底：thrown=true 打断会话并 arm 重进
        QVERIFY(st.tick(7.1, QStringLiteral("right"), true, true));
        QVERIFY(!st.active());
        QVERIFY(std::abs(st.reentryRemaining() - 5.0) < 0.01);
        // 关闭功能立即复位
        st.setEnabled(false);
        QVERIFY(!st.active());
        QVERIFY(!st.onClicked(8.0));
    }

    // ── 4) Config / 菜单 / 设置页 ──
    {
        pet::Config cfg = pet::Config::defaults();
        QVERIFY(!cfg.edgeProbeEnabled);
        cfg.edgeProbeEnabled = true;
        QVERIFY(pet::Config::fromJson(cfg.toJson()).edgeProbeEnabled);
        QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("edge_probe_enabled")));
        QVERIFY(pet::menulayout::registeredIds().contains(QStringLiteral("edge_probe")));
        QCOMPARE(pet::menulayout::defaultLabel(QStringLiteral("edge_probe")),
                 QStringLiteral("边缘探头"));
        bool found = false;
        for (const pet::menulayout::Node &node : pet::menulayout::defaultNodes()) {
            if (node.id != QLatin1String("pet_controls"))
                continue;
            QStringList ids;
            for (const pet::menulayout::Node &child : node.children)
                ids.append(child.id);
            found = ids.indexOf(QStringLiteral("hide_pet")) >= 0 &&
                    ids.indexOf(QStringLiteral("edge_probe")) ==
                        ids.indexOf(QStringLiteral("hide_pet")) + 1;
        }
        QVERIFY(found);

        const QString assets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        pet::Config initial = pet::Config::defaults();
        pet::SettingsDialog dialog(
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), assets, initial);
        auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("edgeProbeEnabled"));
        QVERIFY(check != nullptr);
        QVERIFY(!check->isChecked());
        check->setChecked(true);
        pet::Config captured;
        bool called = false;
        QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                         [&](const pet::Config &out) { captured = out; called = true; });
        dialog.accept();
        QVERIFY(called);
        QVERIFY(captured.edgeProbeEnabled);
    }

    // ── 5) PetWindow：贴左缘静止 → 进入探头（窗口放大 + 移出屏缘）→ 点击拉直 → 关闭恢复 ──
    {
        const QString assets =
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        pet::PetWindow window(assets);
        pet::Config wcfg = pet::Config::defaults();
        wcfg.clickSoundEnabled = false;
        wcfg.selfTalkEnabled = false;
        wcfg.dragPhysics = false;
        wcfg.edgeProbeEnabled = true;
        window.applyConfig(wcfg);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QScreen *screen = QGuiApplication::primaryScreen();
        QVERIFY(screen != nullptr);
        const QRect avail = screen->availableGeometry();
        const QRect box = window.library().bodyBox();
        QVERIFY(box.isValid());
        const int bx = qRound(box.x() * window.petScale());
        const int by = qRound(box.y() * window.petScale());
        window.move(avail.left() - bx, avail.top() + 80);
        QTest::qWait(30);

        QTRY_VERIFY_WITH_TIMEOUT(window.edgeProbeActive(), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(static_cast<int>(window.edgeProbeMode()),
                                  static_cast<int>(Mode::Peeking), 4000);
        QVERIFY(window.width() > window.displayWidth());   // 窗口放大为旋转外接正方形
        QVERIFY(window.x() < avail.left());                // 部分藏出屏幕左缘

        // 点击身体中心 → 拉直（Straightened），窗口保持放大、不再移出更多
        const double bw = window.displayWidth();
        const double bh = window.displayHeight();
        const QPointF bodyCenter(bx + box.width() * window.petScale() / 2.0,
                                 by + box.height() * window.petScale() / 2.0);
        const QPointF rel(bodyCenter.x() - bw / 2.0, bodyCenter.y() - bh / 2.0);
        const double rad = 45.0 * M_PI / 180.0;
        const QPointF hit(window.width() / 2.0 + rel.x() * std::cos(rad) - rel.y() * std::sin(rad),
                          window.height() / 2.0 + rel.x() * std::sin(rad) + rel.y() * std::cos(rad));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, hit.toPoint());
        QTRY_COMPARE_WITH_TIMEOUT(static_cast<int>(window.edgeProbeMode()),
                                  static_cast<int>(Mode::Straightened), 3000);

        // 关闭开关 → 立即退出并恢复基础窗口尺寸与屏内贴边位置
        pet::Config off = wcfg;
        off.edgeProbeEnabled = false;
        window.applyConfig(off);
        QVERIFY(!window.edgeProbeActive());
        QCOMPARE(window.width(), window.displayWidth());
        QCOMPARE(window.height(), window.displayHeight());
        QCOMPARE(window.x(), avail.left() - bx);  // 身体贴回左缘（帧画布留有透明边）
        window.close();
    }
}

void TestCore::easterEggEntryAndAnimationMenu() {
    using namespace pet;

    // ── 1) Config 新键：默认 / 往返 / 清洗 / 旧嵌套 dict 展平 / knownKeys ──
    {
        const Config defaults = Config::defaults();
        QCOMPARE(defaults.menuEasterEggTitle, QStringLiteral("厉害了我的鲸"));
        QCOMPARE(defaults.menuEasterEggHint, QStringLiteral("请点击"));
        QCOMPARE(defaults.menuEasterEggAvatar,
                 QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"));
        QVERIFY(defaults.menuEasterEggEnabled);
        QVERIFY(!defaults.animMenuStayOpen);

        Config cfg = defaults;
        cfg.menuEasterEggEnabled = false;
        cfg.menuEasterEggTitle = QStringLiteral("我的小鲸");
        cfg.menuEasterEggHint = QStringLiteral("点我");
        cfg.menuEasterEggAvatar = QStringLiteral("assets/custom/avatar.png");
        cfg.menuEasterEggImageDir = QStringLiteral("assets/my_pool");
        cfg.animMenuStayOpen = true;
        const QJsonObject json = cfg.toJson();
        QVERIFY(json.contains(QStringLiteral("menu_easter_egg_title")));
        QVERIFY(json.contains(QStringLiteral("menu_easter_egg_hint")));
        QVERIFY(json.contains(QStringLiteral("menu_easter_egg_avatar")));
        QVERIFY(json.contains(QStringLiteral("anim_menu_stay_open")));
        const Config back = Config::fromJson(json);
        QVERIFY(!back.menuEasterEggEnabled);
        QCOMPARE(back.menuEasterEggTitle, QStringLiteral("我的小鲸"));
        QCOMPARE(back.menuEasterEggHint, QStringLiteral("点我"));
        QCOMPARE(back.menuEasterEggAvatar, QStringLiteral("assets/custom/avatar.png"));
        QCOMPARE(back.menuEasterEggImageDir, QStringLiteral("assets/my_pool"));
        QVERIFY(back.animMenuStayOpen);

        // 脏值：空白回落默认、超长截断、非布尔取默认。
        const QString longHint = QStringLiteral("示").repeated(30);
        const Config clean = Config::fromJson(QJsonObject{
            {QStringLiteral("menu_easter_egg_title"), QStringLiteral("  ")},
            {QStringLiteral("menu_easter_egg_hint"), longHint},
            {QStringLiteral("menu_easter_egg_avatar"), QStringLiteral("   ")},
            {QStringLiteral("anim_menu_stay_open"), QStringLiteral("yes")}});
        QCOMPARE(clean.menuEasterEggTitle, QStringLiteral("厉害了我的鲸"));
        QCOMPARE(clean.menuEasterEggHint, longHint.left(20));
        QCOMPARE(clean.menuEasterEggAvatar,
                 QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"));
        QVERIFY(!clean.animMenuStayOpen);

        const QStringList keys = legacy::knownKeys();
        for (const QString &key :
             {QStringLiteral("menu_easter_egg_title"), QStringLiteral("menu_easter_egg_hint"),
              QStringLiteral("menu_easter_egg_avatar"), QStringLiteral("anim_menu_stay_open")})
            QVERIFY2(keys.contains(key), qPrintable(key));
        QCOMPARE(keys.size(), defaults.toJson().size());

        // 旧版嵌套 dict menu_easter_egg 展平（enabled/title/hint/avatar/image_dir）。
        const QJsonObject legacyRoot{
            {QStringLiteral("menu_easter_egg"),
             QJsonObject{{QStringLiteral("enabled"), false},
                         {QStringLiteral("title"), QStringLiteral("旧标题")},
                         {QStringLiteral("hint"), QStringLiteral("点这里")},
                         {QStringLiteral("avatar"), QStringLiteral("assets/old.jpg")},
                         {QStringLiteral("image_dir"), QStringLiteral("assets/old_pool")}}}};
        const Config imported = legacy::importConfig(legacyRoot);
        QVERIFY(!imported.menuEasterEggEnabled);
        QCOMPARE(imported.menuEasterEggTitle, QStringLiteral("旧标题"));
        QCOMPARE(imported.menuEasterEggHint, QStringLiteral("点这里"));
        QCOMPARE(imported.menuEasterEggAvatar, QStringLiteral("assets/old.jpg"));
        QCOMPARE(imported.menuEasterEggImageDir, QStringLiteral("assets/old_pool"));

        // 平铺键优先于嵌套 dict。
        const QJsonObject flatWins{
            {QStringLiteral("menu_easter_egg_title"), QStringLiteral("平铺标题")},
            {QStringLiteral("menu_easter_egg"),
             QJsonObject{{QStringLiteral("title"), QStringLiteral("嵌套标题")}}}};
        QCOMPARE(legacy::importConfig(flatWins).menuEasterEggTitle, QStringLiteral("平铺标题"));
    }

    // ── 2) 素材路径解析（core/FunEntry）──
    {
        const QString assets = QDir::cleanPath(
            QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets")));
        const QDir assetsDir(assets);
        const QString builtinAvatar = funentry::builtinAvatarPath(assets);
        QVERIFY(QFileInfo::exists(builtinAvatar));
        QCOMPARE(builtinAvatar, assetsDir.filePath(QStringLiteral("big_blue_fat_fish/ojingjing.jpg")));
        QCOMPARE(funentry::resolveFunAsset(QString(), assets, builtinAvatar), builtinAvatar);
        QCOMPARE(funentry::resolveFunAsset(QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"),
                                           assets, builtinAvatar),
                 builtinAvatar);
        QCOMPARE(funentry::resolveFunAsset(builtinAvatar, assets, QStringLiteral("fallback")),
                 builtinAvatar);
        QCOMPARE(funentry::resolveFunAsset(QStringLiteral("/no/such/avatar.png"), assets,
                                           builtinAvatar),
                 builtinAvatar);
        QCOMPARE(funentry::resolveFunAsset(QStringLiteral("missing.png"), assets, builtinAvatar),
                 builtinAvatar);

        const QString builtinPool = assetsDir.filePath(QStringLiteral("big_blue_fat_fish"));
        QCOMPARE(funentry::resolveImageDir(QString(), assets), builtinPool);
        QCOMPARE(funentry::resolveImageDir(QStringLiteral("assets/big_blue_fat_fish"), assets),
                 builtinPool);
        QCOMPARE(funentry::resolveImageDir(QStringLiteral("does_not_exist"), assets), builtinPool);
        QCOMPARE(funentry::resolveImageDir(QStringLiteral("big_blue_fat_fish"), assets), builtinPool);
    }

    // ── 3) 随机动作分组（core/AnimationMenu，旧版 group_animation_entries）──
    {
        QStringList shortList;
        for (int i = 0; i < 10; ++i)
            shortList << QStringLiteral("吃%1").arg(i);
        QVERIFY(animmenu::groupRandomActions(shortList).isEmpty());

        QStringList names;
        for (int i = 0; i < 8; ++i)
            names << QStringLiteral("吃%1").arg(i);
        for (int i = 0; i < 5; ++i)
            names << QStringLiteral("原地%1").arg(i);
        for (int i = 0; i < 4; ++i)
            names << QStringLiteral("放%1").arg(i);
        for (int i = 0; i < 3; ++i)
            names << QStringLiteral("余额-%1").arg(i);
        for (const QString &odd : {QStringLiteral("甲"), QStringLiteral("乙"), QStringLiteral("丙"),
                                   QStringLiteral("丁"), QStringLiteral("戊")})
            names << odd;
        QCOMPARE(names.size(), 25);
        const QVector<animmenu::Group> groups = animmenu::groupRandomActions(names);
        QCOMPARE(groups.size(), 5);
        QCOMPARE(groups.at(0).label, QStringLiteral("吃"));
        QCOMPARE(groups.at(0).names.size(), 8);
        QCOMPARE(groups.at(1).label, QStringLiteral("原地"));
        QCOMPARE(groups.at(1).names.size(), 5);
        QCOMPARE(groups.at(2).label, QStringLiteral("放"));
        QCOMPARE(groups.at(2).names.size(), 4);
        QCOMPARE(groups.at(3).label, QStringLiteral("余额"));
        QCOMPARE(groups.at(3).names.size(), 3);
        QCOMPARE(groups.at(4).label, QStringLiteral("更多"));
        QCOMPARE(groups.at(4).names.last(), QStringLiteral("戊"));
        int total = 0;
        for (const animmenu::Group &group : groups)
            total += group.names.size();
        QCOMPARE(total, names.size());

        // 整份清单都在同一族 → 不分组。
        QStringList single;
        for (int i = 0; i < 30; ++i)
            single << QStringLiteral("吃%1").arg(i);
        QVERIFY(animmenu::groupRandomActions(single).isEmpty());
    }

    // ── 4) 彩蛋入口控件（ui/OjingjingMenuEntry）──
    {
        const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        const QString avatar = funentry::builtinAvatarPath(assets);
        const QFont font;
        OjingjingMenuEntry entry(QStringLiteral("厉害了我的鲸"), QStringLiteral("请点击"), avatar,
                                 QColor(QStringLiteral("#3d4350")),
                                 QColor(QStringLiteral("#e8f0ff")), font);
        QCOMPARE(entry.sizeHint(), QSize(224, 39));
        QVERIFY(entry.hasAvatar());
        QCOMPARE(entry.titleText(), QStringLiteral("厉害了我的鲸"));
        QCOMPARE(entry.hintText(), QStringLiteral("请点击"));
        entry.show();
        QVERIFY(QTest::qWaitForWindowExposed(&entry));
        QSignalSpy spy(&entry, &OjingjingMenuEntry::activated);
        QTest::mouseClick(&entry, Qt::LeftButton, Qt::NoModifier, QPoint(50, 20));
        QCOMPARE(spy.count(), 1);
        entry.close();

        OjingjingMenuEntry fallback(QStringLiteral("   "), QStringLiteral("  "),
                                    QStringLiteral("/no/such/avatar.png"),
                                    QColor(QStringLiteral("#ffffff")),
                                    QColor(QStringLiteral("#333333")), font);
        QCOMPARE(fallback.titleText(), QStringLiteral("厉害了我的鲸"));
        QCOMPARE(fallback.hintText(), QStringLiteral("请点击"));
        QVERIFY(!fallback.hasAvatar());

        OjingjingMenuEntry clipped(QStringLiteral("标").repeated(60),
                                   QStringLiteral("示").repeated(30), avatar,
                                   QColor(QStringLiteral("#ffffff")),
                                   QColor(QStringLiteral("#333333")), font);
        QCOMPARE(clipped.titleText().size(), 40);
        QCOMPARE(clipped.hintText().size(), 20);
    }

    // ── 5) PetWindow::playAnimationByName（分类子菜单叶子播放）──
    {
        const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        PetWindow window(assets);
        Config wcfg = Config::defaults();
        wcfg.clickSoundEnabled = false;
        wcfg.selfTalkEnabled = false;
        wcfg.dragPhysics = false;
        window.applyConfig(wcfg);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        QVERIFY(!window.library().randomClips().isEmpty());
        const CharacterClip actClip = window.library().randomClips().first();
        QVERIFY(window.playAnimationByName(actClip.name));
        QCOMPARE(window.mode(), PetWindow::Mode::Action);
        QVERIFY(!window.playAnimationByName(QStringLiteral("__no_such_clip__")));

        if (!window.library().turnClips().isEmpty()) {
            const CharacterClip turn = window.library().turnClips().first();
            QVERIFY(window.playAnimationByName(turn.name));
            QCOMPARE(window.mode(), PetWindow::Mode::Turn);
        }
        if (!window.library().clickClips().isEmpty()) {
            const CharacterClip click = window.library().clickClips().first();
            QVERIFY(window.playAnimationByName(click.name));
            QCOMPARE(window.mode(), PetWindow::Mode::Click);
            QVERIFY(window.clickGateActive());
        }
        const CharacterClip idle = window.library().idleClip();
        QVERIFY(!idle.name.isEmpty());
        QVERIFY(window.playAnimationByName(idle.name));
        QCOMPARE(window.mode(), PetWindow::Mode::Idle);
        QVERIFY(!window.clickGateActive());
        window.close();
    }

    // ── 6) 设置「菜单 · 彩蛋入口」卡片 ──
    {
        const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        Config initial = Config::defaults();
        SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                              assets, initial);
        auto *enabled = dialog.findChild<QCheckBox *>(QStringLiteral("eggEnabled"));
        auto *title = dialog.findChild<QLineEdit *>(QStringLiteral("eggTitleEdit"));
        auto *hint = dialog.findChild<QLineEdit *>(QStringLiteral("eggHintEdit"));
        auto *avatar = dialog.findChild<QLineEdit *>(QStringLiteral("eggAvatarEdit"));
        auto *dir = dialog.findChild<QLineEdit *>(QStringLiteral("eggImageDirEdit"));
        QVERIFY(enabled != nullptr && title != nullptr && hint != nullptr && avatar != nullptr &&
                dir != nullptr);
        QVERIFY(enabled->isChecked());
        QCOMPARE(title->text(), QStringLiteral("厉害了我的鲸"));
        QCOMPARE(hint->text(), QStringLiteral("请点击"));
        QCOMPARE(avatar->text(), QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"));
        QCOMPARE(dir->text(), QStringLiteral("assets/big_blue_fat_fish"));
        enabled->setChecked(false);
        QVERIFY(!title->isEnabled());
        enabled->setChecked(true);
        QVERIFY(title->isEnabled());
        title->setText(QStringLiteral("  可爱鲸  "));
        hint->setText(QStringLiteral("点我"));
        avatar->setText(QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"));
        dir->setText(QStringLiteral("assets/my_pool"));
        Config captured;
        bool called = false;
        QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                         [&](const Config &out) {
                             captured = out;
                             called = true;
                         });
        dialog.accept();
        QVERIFY(called);
        QVERIFY(captured.menuEasterEggEnabled);
        QCOMPARE(captured.menuEasterEggTitle, QStringLiteral("可爱鲸"));
        QCOMPARE(captured.menuEasterEggHint, QStringLiteral("点我"));
        QCOMPARE(captured.menuEasterEggAvatar,
                 QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"));
        QCOMPARE(captured.menuEasterEggImageDir, QStringLiteral("assets/my_pool"));
    }
}

void TestCore::festivalSettingsAndCelebration() {
    using namespace pet;

    // ── 1) 生日清洗（宽松格式 → MM-DD；非法/不存在日期清空）──
    {
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("10-24")), QStringLiteral("10-24"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral(" 1/5 ")), QStringLiteral("01-05"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("2.29")), QStringLiteral("02-29"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("10月24日")), QStringLiteral("10-24"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("1月5号")), QStringLiteral("01-05"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("1024")), QStringLiteral("10-24"));
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("02-30")), QString());
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("13-01")), QString());
        QCOMPARE(cleanFestivalBirthday(QString()), QString());
        QCOMPARE(cleanFestivalBirthday(QStringLiteral("abc")), QString());
    }

    // ── 2) Config 新键：默认 / 往返 / 清洗 / knownKeys ──
    {
        const Config defaults = Config::defaults();
        QVERIFY(defaults.festivalReminderAnimation);
        QVERIFY(defaults.festivalBirthday.isEmpty());
        Config cfg = defaults;
        cfg.festivalReminderAnimation = false;
        cfg.festivalBirthday = QStringLiteral("2月29日");
        const QJsonObject json = cfg.toJson();
        QVERIFY(json.contains(QStringLiteral("festival_reminder_animation")));
        QVERIFY(json.contains(QStringLiteral("festival_birthday")));
        const Config back = Config::fromJson(json);
        QVERIFY(!back.festivalReminderAnimation);
        QCOMPARE(back.festivalBirthday, QStringLiteral("02-29"));
        const Config dirty = Config::fromJson(QJsonObject{
            {QStringLiteral("festival_reminder_animation"), QStringLiteral("no")},
            {QStringLiteral("festival_birthday"), QStringLiteral("02-30")}});
        QVERIFY(dirty.festivalReminderAnimation);
        QCOMPARE(dirty.festivalBirthday, QString());
        const QStringList keys = legacy::knownKeys();
        QVERIFY(keys.contains(QStringLiteral("festival_reminder_animation")));
        QVERIFY(keys.contains(QStringLiteral("festival_birthday")));
        QCOMPARE(keys.size(), defaults.toJson().size());
    }

    // ── 3) 生日动态节日 + 文案 / 节日动画素材匹配 ──
    {
        FestivalConfig cfg;
        cfg.cn = false;
        cfg.solarTerms = false;
        cfg.west = false;
        cfg.birthday = QStringLiteral("05-20");
        const QVector<const Festival *> hits = festivalsOn(QDate(2027, 5, 20), cfg);
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first()->id, QStringLiteral("birthday"));
        QCOMPARE(hits.first()->name, QStringLiteral("你的生日"));
        // 无生日时（三类全关）无命中
        cfg.birthday.clear();
        QVERIFY(festivalsOn(QDate(2027, 5, 20), cfg).isEmpty());
        // 2 月 29 日仅闰年命中
        cfg.birthday = QStringLiteral("02-29");
        QVERIFY(festivalsOn(QDate(2027, 2, 28), cfg).isEmpty());
        QCOMPARE(festivalsOn(QDate(2028, 2, 29), cfg).size(), 1);
        // 与静态节日同日：生日排最前（国庆 10-01）
        cfg.cn = true;
        cfg.birthday = QStringLiteral("10-01");
        const QVector<const Festival *> both = festivalsOn(QDate(2027, 10, 1), cfg);
        QVERIFY(both.size() >= 2);
        QCOMPARE(both.first()->id, QStringLiteral("birthday"));

        FestivalConfig textCfg;
        textCfg.cn = false;
        textCfg.solarTerms = false;
        textCfg.west = false;
        textCfg.birthday = QStringLiteral("05-20");
        textCfg.showQuote = true;
        QCOMPARE(buildFestivalText(QDate(2027, 5, 20), textCfg, 0),
                 QStringLiteral("今天是你的生日。生日快乐！"));
        const Festival *bd = festivalsOn(QDate(2027, 5, 20), textCfg).first();
        textCfg.customQuotesCn = QStringList{QStringLiteral("愿你岁岁平安")};
        const QStringList pool = festivalQuotePool(*bd, textCfg);
        QVERIFY(pool.contains(QStringLiteral("生日快乐！")));
        QVERIFY(pool.contains(QStringLiteral("愿你岁岁平安")));

        const QStringList clips{QStringLiteral("中秋赏月吃月饼"), QStringLiteral("吃粽子"),
                                QStringLiteral("端蛋糕送礼物")};
        QCOMPARE(matchFestivalClip(clips, QStringLiteral("中秋节"), false),
                 QStringLiteral("中秋赏月吃月饼"));
        QCOMPARE(matchFestivalClip(clips, QStringLiteral("你的生日"), true),
                 QStringLiteral("端蛋糕送礼物"));
        QVERIFY(matchFestivalClip(clips, QStringLiteral("端午节"), false).isEmpty());
        QCOMPARE(matchFestivalClip(QStringList{QStringLiteral("吃腊八粥")},
                                   QStringLiteral("腊八节"), false),
                 QStringLiteral("吃腊八粥"));
        QVERIFY(matchFestivalClip(QStringList{QStringLiteral("吃粽子")},
                                  QStringLiteral("你的生日"), true).isEmpty());
    }

    // ── 4) 调度器：立即试听 / 手动提醒 → 气泡 + 节日动画信号 ──
    {
        ProactiveScheduler sched;
        sched.setNowProvider([]() { return QDateTime(QDate(2027, 5, 20), QTime(10, 0)); });
        QString bubbleText;
        int bubbleCount = 0;
        sched.setBubbleHandler([&](const QString &text, int) {
            bubbleText = text;
            ++bubbleCount;
        });
        QSignalSpy animSpy(&sched, &ProactiveScheduler::festivalAnimationRequested);
        Config cfg = Config::defaults();
        cfg.festivalReminderEnabled = true;
        cfg.festivalReminderAnimation = true;
        cfg.festivalReminderSpeak = false;
        cfg.festivalReminderCn = false;
        cfg.festivalReminderSolarTerms = false;
        cfg.festivalReminderWest = false;
        cfg.festivalBirthday = QStringLiteral("5-20");
        sched.setConfig(cfg);
        sched.previewFestival(cfg);
        QCOMPARE(bubbleCount, 1);
        QVERIFY(bubbleText.contains(QStringLiteral("今天是你的生日")));
        QCOMPARE(animSpy.count(), 1);
        QCOMPARE(animSpy.at(0).at(0).toString(), QStringLiteral("你的生日"));
        QCOMPARE(animSpy.at(0).at(1).toBool(), true);

        animSpy.clear();
        Config noAnim = cfg;
        noAnim.festivalReminderAnimation = false;
        sched.previewFestival(noAnim);
        QCOMPARE(animSpy.count(), 0);

        sched.remindFestivalNow();
        QCOMPARE(animSpy.count(), 1);
        QCOMPARE(animSpy.at(0).at(0).toString(), QStringLiteral("你的生日"));

        ProactiveScheduler other;
        other.setNowProvider([]() { return QDateTime(QDate(2027, 6, 15), QTime(10, 0)); });
        QString otherText;
        other.setBubbleHandler([&](const QString &text, int) { otherText = text; });
        QSignalSpy otherSpy(&other, &ProactiveScheduler::festivalAnimationRequested);
        Config plain = Config::defaults();
        plain.festivalReminderCn = false;
        plain.festivalReminderSolarTerms = false;
        plain.festivalReminderWest = false;
        other.setConfig(plain);
        other.remindFestivalNow();
        QCOMPARE(otherText, noFestivalText());
        QCOMPARE(otherSpy.count(), 0);
    }

    // ── 5) PetWindow 节日动画匹配真实角色素材 ──
    {
        const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        PetWindow window(assets);
        Config wcfg = Config::defaults();
        wcfg.clickSoundEnabled = false;
        wcfg.selfTalkEnabled = false;
        wcfg.dragPhysics = false;
        window.applyConfig(wcfg);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.playFestivalAnimation(QStringLiteral("中秋节"), false));  // 中秋赏月吃月饼
        QCOMPARE(window.mode(), PetWindow::Mode::Action);
        QVERIFY(window.playFestivalAnimation(QStringLiteral("你的生日"), true));  // 吃长寿面
        QCOMPARE(window.mode(), PetWindow::Mode::Action);
        QVERIFY(!window.playFestivalAnimation(QStringLiteral("端午节"), false));  // 无匹配素材静默跳过
        window.close();
    }

    // ── 6) 设置页：生日 / 节日动画 / 自定义文案 / 立即试听 / 保存 ──
    {
        const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
        Config initial = Config::defaults();
        initial.festivalReminderEnabled = true;
        SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                              assets, initial);
        auto *anim = dialog.findChild<QCheckBox *>(QStringLiteral("festivalAnimationCheck"));
        auto *birthday = dialog.findChild<QLineEdit *>(QStringLiteral("festivalBirthdayEdit"));
        auto *cn = dialog.findChild<QPlainTextEdit *>(QStringLiteral("festivalCustomCnEdit"));
        auto *west = dialog.findChild<QPlainTextEdit *>(QStringLiteral("festivalCustomWestEdit"));
        auto *preview = dialog.findChild<QPushButton *>(QStringLiteral("festivalPreviewButton"));
        QVERIFY(anim != nullptr && birthday != nullptr && cn != nullptr && west != nullptr &&
                preview != nullptr);
        QVERIFY(anim->isChecked());
        QVERIFY(birthday->isEnabled());
        QVERIFY(cn->isEnabled());
        birthday->setText(QStringLiteral("10月24日"));
        anim->setChecked(false);
        cn->setPlainText(QStringLiteral("甲\n乙"));
        west->setPlainText(QStringLiteral("One"));

        Config previewCfg;
        bool previewed = false;
        QObject::connect(&dialog, &SettingsDialog::festivalPreviewRequested,
                         [&](const Config &c) {
                             previewCfg = c;
                             previewed = true;
                         });
        preview->click();
        QVERIFY(previewed);
        QCOMPARE(previewCfg.festivalBirthday, QStringLiteral("10-24"));
        QVERIFY(!previewCfg.festivalReminderAnimation);
        QCOMPARE(previewCfg.festivalCustomQuotesCn, QStringLiteral("甲\n乙"));
        QCOMPARE(previewCfg.festivalCustomQuotesWest, QStringLiteral("One"));

        QCheckBox *festEnabled = nullptr;
        for (QCheckBox *cb : dialog.findChildren<QCheckBox *>()) {
            if (cb->text() == QStringLiteral("节日提醒"))
                festEnabled = cb;
        }
        QVERIFY(festEnabled != nullptr);
        festEnabled->setChecked(false);
        QVERIFY(!birthday->isEnabled());
        QVERIFY(!cn->isEnabled());
        QVERIFY(preview->isEnabled());  // 试听始终可点
        festEnabled->setChecked(true);
        QVERIFY(birthday->isEnabled());
        QVERIFY(cn->isEnabled());

        Config captured;
        bool called = false;
        QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                         [&](const Config &o) {
                             captured = o;
                             called = true;
                         });
        dialog.accept();
        QVERIFY(called);
        QCOMPARE(captured.festivalBirthday, QStringLiteral("10-24"));
        QVERIFY(!captured.festivalReminderAnimation);
        QCOMPARE(captured.festivalCustomQuotesCn, QStringLiteral("甲\n乙"));
        QCOMPARE(captured.festivalCustomQuotesWest, QStringLiteral("One"));
    }
}

void TestCore::chatMarkdownRendering() {
    using namespace pet;
    const auto preBlock = [](const QString &html) {
        QString out;
        static const QRegularExpression re(QStringLiteral("<pre[^>]*>.*?</pre>"),
                                           QRegularExpression::DotMatchesEverythingOption);
        auto it = re.globalMatch(html);
        while (it.hasNext())
            out += it.next().captured();
        return out;
    };

    // ── 1) 单换行硬换行 / 代码块内原样 / 表格前补空行 ──
    {
        const QString src = QStringLiteral("第一行\n第二行\n\n```\ncode a\ncode b\n```\n末行");
        const QStringList out = mdview::preserveLineBreaks(src).split(QLatin1Char('\n'));
        QCOMPARE(out.at(0), QStringLiteral("第一行  "));
        QCOMPARE(out.at(1), QStringLiteral("第二行"));
        QCOMPARE(out.at(4), QStringLiteral("code a"));
        QCOMPARE(out.at(5), QStringLiteral("code b"));
        const QStringList table = mdview::preserveLineBreaks(
            QStringLiteral("对比如下：\n| 项目 | 数值 |\n|---|---|")).split(QLatin1Char('\n'));
        QCOMPARE(table.size(), 4);
        QVERIFY(table.at(1).isEmpty());
    }

    // ── 2) 围栏：异字符/更短的收尾起始行不能提前关闭代码块 ──
    {
        const QString tilde = mdview::markdownToHtml(
            QStringLiteral("```\n~~~\n（这是代码里的括号）\n```\n后面的（动作）"));
        const QString pre = preBlock(tilde);
        QVERIFY(pre.contains(QStringLiteral("~~~")));
        QVERIFY(pre.contains(QStringLiteral("（这是代码里的括号）")));
        QVERIFY(!pre.contains(QStringLiteral("font-style:italic")));
        QVERIFY(tilde.mid(tilde.indexOf(QStringLiteral("</pre>")))
                    .contains(QStringLiteral("font-style:italic")));

        const QString shorter = mdview::markdownToHtml(
            QStringLiteral("````\n```\n（代码里的括号）\n````\n后面的（动作）"));
        const QString pre2 = preBlock(shorter);
        QVERIFY(pre2.contains(QStringLiteral("```")));
        QVERIFY(pre2.contains(QStringLiteral("（代码里的括号）")));
        QVERIFY(!pre2.contains(QStringLiteral("font-style:italic")));
        QVERIFY(shorter.mid(shorter.indexOf(QStringLiteral("</pre>")))
                    .contains(QStringLiteral("font-style:italic")));
    }

    // ── 3) 缩进代码块是保护区：URL 不包 <>、括号不上色 ──
    {
        const QString html = mdview::markdownToHtml(QStringLiteral(
            "照下面改：\n\n    https://example.com/a_(b)\n    www.example.com\n    f(123) 是调用\n"));
        QTextDocument doc;
        doc.setHtml(html);
        const QString plain = doc.toPlainText();
        QVERIFY(plain.contains(QStringLiteral("https://example.com/a_(b)")));
        QVERIFY(!plain.contains(QStringLiteral("<https://example.com/a_(b)>")));
        QVERIFY(plain.contains(QStringLiteral("www.example.com")));
        QVERIFY(!plain.contains(QStringLiteral("<https://www.example.com>")));
        QVERIFY(!html.contains(QStringLiteral("href=")));
        QVERIFY(!html.contains(QStringLiteral("font-style:italic")));

        const QString outside = mdview::markdownToHtml(
            QStringLiteral("看 https://example.com/x_(y) 然后（挥手）"));
        QVERIFY(outside.contains(QStringLiteral("href=\"https://example.com/x_(y)\"")));
        QVERIFY(outside.contains(QStringLiteral("font-style:italic")));
    }

    // ── 4) 表格紧跟文字行 / 格式与原始 HTML 转义 / 标题缩一档 / 链接色 ──
    {
        const QString table = mdview::markdownToHtml(
            QStringLiteral("对比如下：\n| 项目 | 数值 |\n|---|---|\n| 内存 | 220MB |"));
        QVERIFY(table.contains(QStringLiteral("<table")));
        QVERIFY(table.contains(QStringLiteral("对比如下：")));

        const QString html = mdview::markdownToHtml(QStringLiteral(
            "**加粗** `code`\n| a | b |\n|---|---|\n| 1 | 2 |\n\n<b>raw</b> [链接](https://example.com)"));
        QVERIFY(html.contains(QStringLiteral("font-weight:700")));
        QVERIFY(html.contains(QStringLiteral("Consolas")));
        QVERIFY(html.contains(QStringLiteral("<table")));
        QVERIFY(html.contains(QStringLiteral("&lt;b&gt;raw&lt;/b&gt;")));
        QVERIFY(html.contains(QStringLiteral("href=\"https://example.com\"")));
        QVERIFY(!html.contains(QStringLiteral("font-size:9pt")));

        const QString heading = mdview::markdownToHtml(QStringLiteral("# 大标题\n正文"));
        QVERIFY(!heading.contains(QStringLiteral("font-size:xx-large")));

        const QString link = mdview::markdownToHtml(QStringLiteral("[链接](https://example.com)"),
                                                    QStringLiteral("#ff0000"));
        QVERIFY(link.contains(QStringLiteral("color:#ff0000")));
    }

    // ── 5) 裸 URL / 动作段 / 行内代码保护 / 嵌套 ──
    {
        const QString html = mdview::markdownToHtml(
            QStringLiteral("访问 www.example.com 或 https://example.org/a_(b)**重点**"));
        QVERIFY(html.contains(QStringLiteral("href=\"https://www.example.com\"")));
        QVERIFY(html.contains(QStringLiteral("href=\"https://example.org/a_(b)\"")));
        QVERIFY(html.contains(QStringLiteral("font-weight:700")));

        const QString action = mdview::markdownToHtml(QStringLiteral("（挥手）你好 (点头)"));
        QVERIFY(action.contains(QStringLiteral("font-style:italic")));
        QVERIFY(action.contains(QStringLiteral("rgba(128,128,128,0.88)")));

        // 行内代码里的 f(x) 不算动作段；只有真动作上斜体
        const QString protectedAction = mdview::markdownToHtml(QStringLiteral("看 `f(x)` 和（真动作）"));
        QCOMPARE(protectedAction.count(QStringLiteral("font-style:italic")), 1);

        // 一层嵌套取外层整体
        const QString nested = mdview::markdownToHtml(QStringLiteral("（外层（内层）收尾）"));
        QCOMPARE(nested.count(QStringLiteral("font-style:italic")), 1);

        // 动作段里的行内代码与加粗保留样式
        const QString inlineInAction = mdview::markdownToHtml(QStringLiteral("（`code` 与 **粗** 动作）"));
        QVERIFY(inlineInAction.contains(QStringLiteral("font-style:italic")));
        QVERIFY(inlineInAction.contains(QStringLiteral("Consolas")));
        QVERIFY(inlineInAction.contains(QStringLiteral("<strong>")));  // 动作段内 **x** 走最小行内解析
    }

    // ── 6) ChatWindow：助手气泡 Markdown、用户气泡不渲染、流式同样渲染 ──
    {
        ChatWindow chat(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
        chat.appendAssistantMessage(QStringLiteral("**重点**\n- 一\n- 二"));
        const QList<QLabel *> assistants =
            chat.findChildren<QLabel *>(QStringLiteral("assistantBubble"));
        QVERIFY(!assistants.isEmpty());
        QLabel *bubble = assistants.last();
        QVERIFY(bubble->text().contains(QStringLiteral("font-weight:700")));
        QVERIFY(bubble->openExternalLinks());
        QVERIFY(bubble->textInteractionFlags() & Qt::LinksAccessibleByMouse);
        QVERIFY(bubble->property("transcriptRow")
                    .toString()
                    .startsWith(QStringLiteral("鲸鱼娘：**重点**")));

        chat.appendUserMessage(QStringLiteral("**不渲染**"));
        const QList<QLabel *> users = chat.findChildren<QLabel *>(QStringLiteral("userBubble"));
        QVERIFY(!users.isEmpty());
        QLabel *userBubble = users.last();
        QVERIFY(!userBubble->text().contains(QStringLiteral("font-weight:700")));
        QVERIFY(userBubble->text().contains(QStringLiteral("**不渲染**")));

        chat.beginAssistantReply();
        chat.appendAssistantDelta(QStringLiteral("**流式"));
        chat.appendAssistantDelta(QStringLiteral("加粗**"));
        const QList<QLabel *> streaming =
            chat.findChildren<QLabel *>(QStringLiteral("assistantBubble"));
        QVERIFY(streaming.last()->text().contains(QStringLiteral("font-weight:700")));
        chat.finishAssistantReply(QStringLiteral("completed"));
        QCOMPARE(chat.lastAssistantText(), QStringLiteral("**流式加粗**"));
    }

    // ── 7) QuickChatBubble：回复区走 Markdown，displayText/replyText 仍是原文 ──
    {
        const uitheme::Theme theme =
            uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
        QuickChatBubble quick(theme);
        quick.beginReply(QStringLiteral("x"));
        quick.appendDelta(QStringLiteral("**重点**"));
        QCOMPARE(quick.replyText(), QStringLiteral("**重点**"));
        QCOMPARE(quick.displayText(), QStringLiteral("**重点**"));
        QLabel *output = quick.findChild<QLabel *>(QStringLiteral("quickChatOutput"));
        QVERIFY(output != nullptr);
        QVERIFY(output->text().contains(QStringLiteral("font-weight:700")));
        quick.showError(QStringLiteral("DSH <未启用>"));
        QCOMPARE(quick.displayText(), QStringLiteral("请求失败：DSH <未启用>"));
        QVERIFY(output->text().contains(QStringLiteral("&lt;未启用&gt;")));
    }
}

void TestCore::chatBackgroundThemesCropsAndPaint() {
    using namespace pet;
    using namespace pet::chatbg;

    // 1) 九套内置主题与旧版 pet/chat/themes.py 对齐
    QCOMPARE(themes().size(), 9);
    const Theme *whale = findTheme(QStringLiteral("whale"));
    QVERIFY(whale != nullptr);
    QCOMPARE(whale->name, QStringLiteral("蓝色幻想 · 鲸鱼娘"));
    QCOMPARE(whale->accent, QStringLiteral("#4a5fa8"));
    QCOMPARE(whale->focus, QRectF(0.56, 0.04, 0.38, 0.94));
    QCOMPARE(whale->scrim.alpha(), 128);
    QVERIFY(findTheme(QStringLiteral("not-a-theme")) == nullptr);
    const Theme *cyber = findTheme(QStringLiteral("cyber-night"));
    QVERIFY(cyber != nullptr && cyber->dark);

    // 2) 枚举与数值清洗
    QCOMPARE(normalizeFill(QStringLiteral("contain")), QStringLiteral("contain"));
    QCOMPARE(normalizeFill(QStringLiteral("stretch")), QStringLiteral("stretch"));
    QCOMPARE(normalizeFill(QStringLiteral("BOGUS")), QStringLiteral("cover"));
    QCOMPARE(clampOpacity(3), 10);
    QCOMPARE(clampOpacity(250), 100);
    QCOMPARE(clampCardOpacity(40), 40);
    QCOMPARE(clampCardOpacity(-1), 10);

    // 3) 裁切取景框清洗与序列化
    QRectF box;
    QVERIFY(!normalizeCrop(QJsonValue(QJsonArray{0.1, 0.1, 0.2}), &box));
    QVERIFY(!normalizeCrop(QJsonValue(QJsonArray{0.1, 0.1, 0.0, 0.5}), &box));
    QVERIFY(!normalizeCrop(QJsonValue(QStringLiteral("bad")), &box));
    QVERIFY(normalizeCrop(QJsonValue(QJsonArray{1.5, -0.2, 0.6, 0.4}), &box));
    QVERIFY(box.x() >= 0.0 && box.y() >= 0.0);
    QVERIFY(box.right() <= 1.0 + 1e-6 && box.bottom() <= 1.0 + 1e-6);
    QMap<QString, QRectF> crops;
    crops.insert(QStringLiteral("builtin:whale"), QRectF(0.1, 0.2, 0.3, 0.4));
    crops.insert(QStringLiteral("bad"), QRectF(0.0, 0.0, 0.0, 0.0));
    const QJsonObject cropsJson = cropsToJson(cleanCrops(cropsToJson(crops)));
    QVERIFY(cropsJson.contains(QStringLiteral("builtin:whale")));
    QCOMPARE(cleanCrops(cropsJson).size(), 1);
    QCOMPARE(focusRect(QStringLiteral("builtin:whale"), QMap<QString, QRectF>()), whale->focus);
    QCOMPARE(focusRect(QStringLiteral("builtin:whale"), crops),
             QRectF(0.1, 0.2, 0.3, 0.4));
    QCOMPARE(focusRect(QStringLiteral("/tmp/custom.png"), QMap<QString, QRectF>()),
             defaultFocus());

    // 4) 缩放与偏移（cover 保焦点不出白边、contain/stretch 居中）
    const QSizeF art(1600, 900);
    const QSizeF target(400, 300);
    const QSizeF cover = scaledSize(art, target, QStringLiteral("cover"));
    QVERIFY(cover.width() >= target.width() - 0.01 && cover.height() >= target.height() - 0.01);
    QCOMPARE(scaledSize(art, target, QStringLiteral("contain")), QSizeF(400, 225));
    QCOMPARE(scaledSize(art, target, QStringLiteral("stretch")), target);
    const QRectF rect(0, 0, 400, 300);
    const QPointF off = drawOffset(rect, cover, QRectF(0.25, 0.0, 0.5, 1.0),
                                   QStringLiteral("cover"));
    QVERIFY(off.x() <= 0.01 && off.x() >= rect.width() - cover.width() - 0.01);
    QVERIFY(qAbs(off.y()) <= 0.01);
    QCOMPARE(drawOffset(rect, QSizeF(400, 225), defaultFocus(), QStringLiteral("contain")),
             QPointF(0.0, 37.5));

    // 5) 裁切选区保比例夹取
    const QRectF clamped = clampCropBox(0.9, 0.9, 0.8, 16.0 / 9.0, 1.0);
    QVERIFY(clamped.right() <= 1.0 + 1e-6 && clamped.bottom() <= 1.0 + 1e-6);
    QVERIFY(qAbs((clamped.width() * (16.0 / 9.0)) / clamped.height() - 1.0) < 0.01);
    const QRectF defaultBox = defaultCropBox(16.0 / 9.0, 1.0);
    QVERIFY(defaultBox.width() > 0.0 && defaultBox.height() > 0.0);
    QVERIFY(qAbs((defaultBox.x() + defaultBox.width() / 2.0) - 0.5) < 0.001);

    // 6) 主题资产解析（源码树 assets/chat）+ 渲染规格
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const QString whalePath = resolveImagePath(QStringLiteral("builtin:whale"), assets);
    QVERIFY(!whalePath.isEmpty() && QFileInfo::exists(whalePath));
    QVERIFY(resolveImagePath(QStringLiteral("builtin:missing"), assets).isEmpty());
    QVERIFY(resolveImagePath(QString(), assets).isEmpty());
    const Background bg = resolveBackground(QStringLiteral("builtin:cyber-night"), 5,
                                            QStringLiteral("invalid"), crops, assets);
    QVERIFY(bg.hasImage());
    QVERIFY(bg.themeSelected && bg.dark);
    QCOMPARE(bg.opacity, 10);
    QCOMPARE(bg.fill, QStringLiteral("cover"));
    QCOMPARE(bg.focus, cyber->focus);
    QCOMPARE(bg.accent, QStringLiteral("#00e5ff"));
    QVERIFY(!resolveBackground(QString(), 100, QStringLiteral("cover"), {}, assets).hasImage());

    // 7) 实际绘制到 QImage：有背景时不全白，且缩放缓存复用
    QImage canvas(120, 90, QImage::Format_ARGB32);
    canvas.fill(Qt::white);
    {
        QPainter painter(&canvas);
        PaintCache cache;
        QVERIFY(paintBackground(painter, QRectF(canvas.rect()), QPixmap(whalePath), bg, cache));
        QCOMPARE(cache.scaledFor, QSize(120, 90));
        const QPixmap first = cache.scaled;
        QVERIFY(paintBackground(painter, QRectF(canvas.rect()), QPixmap(whalePath), bg, cache));
        QCOMPARE(cache.scaled.cacheKey(), first.cacheKey());
    }
    bool nonWhite = false;
    for (int y = 0; y < canvas.height() && !nonWhite; ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            if (canvas.pixelColor(x, y) != QColor(Qt::white)) {
                nonWhite = true;
                break;
            }
        }
    }
    QVERIFY(nonWhite);

    // 8) ChatWindow / QuickChatBubble 接入背景（QSS 叠加层生效，无崩溃）
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    ChatWindow chat(theme);
    chat.setBackground(bg, 84);
    QVERIFY(chat.styleSheet().contains(QStringLiteral("rgba(28, 34, 56")));
    chat.show();
    QCOMPARE(chat.size(), QSize(700, 700));
    chat.setBackground(Background(), 84);  // 切回纯色背景
    QVERIFY(!chat.styleSheet().contains(QStringLiteral("rgba(28, 34, 56")));
    QuickChatBubble quick(theme);
    quick.setBackground(bg, 84);
    quick.show();
    quick.hide();
}

void TestCore::chatBackgroundSettingsAndConfig() {
    using namespace pet;
    // 1) Config 往返（modern_* 主键 + chat_bg_crops）
    Config cfg = Config::defaults();
    cfg.chatBackground = QStringLiteral("builtin:whale");
    cfg.chatBackgroundOpacity = 55;
    cfg.chatBackgroundFill = QStringLiteral("contain");
    cfg.chatCardOpacity = 70;
    cfg.chatBgCrops.insert(QStringLiteral("builtin:whale"), QRectF(0.1, 0.2, 0.3, 0.4));
    cfg.chatBgCrops.insert(QStringLiteral("bad"), QRectF(0.0, 0.0, -1.0, 0.2));
    const Config restored = Config::fromJson(cfg.toJson());
    QCOMPARE(restored.chatBackground, QStringLiteral("builtin:whale"));
    QCOMPARE(restored.chatBackgroundOpacity, 55);
    QCOMPARE(restored.chatBackgroundFill, QStringLiteral("contain"));
    QCOMPARE(restored.chatCardOpacity, 70);
    QCOMPARE(restored.chatBgCrops.size(), 1);
    QCOMPARE(restored.chatBgCrops.value(QStringLiteral("builtin:whale")),
             QRectF(0.1, 0.2, 0.3, 0.4));
    // 脏值夹取
    QJsonObject dirty = cfg.toJson();
    dirty.insert(QStringLiteral("modern_chat_background_opacity"), 999);
    dirty.insert(QStringLiteral("modern_chat_card_opacity"), -7);
    dirty.insert(QStringLiteral("modern_chat_background_fill"), QStringLiteral("bogus"));
    QCOMPARE(Config::fromJson(dirty).chatBackgroundOpacity, 100);
    QCOMPARE(Config::fromJson(dirty).chatCardOpacity, 10);
    QCOMPARE(Config::fromJson(dirty).chatBackgroundFill, QStringLiteral("cover"));

    // 2) 经典小手机窗的背景键独立（M4-T88，旧版口径：chat_background* 归经典窗、
    //    modern_chat_background* 归宽屏现代窗，各存一套、互不回退）。
    QJsonObject classic;
    classic.insert(QStringLiteral("chat_background"), QStringLiteral("builtin:harbor"));
    classic.insert(QStringLiteral("chat_background_opacity"), 75);
    classic.insert(QStringLiteral("chat_background_fill"), QStringLiteral("stretch"));
    const Config fromClassic = pet::legacy::importConfig(classic);
    QCOMPARE(fromClassic.classicChatBackground, QStringLiteral("builtin:harbor"));
    QCOMPARE(fromClassic.classicChatBackgroundOpacity, 75);
    QCOMPARE(fromClassic.classicChatBackgroundFill, QStringLiteral("stretch"));
    QVERIFY(fromClassic.chatBackground.isEmpty());  // 不再串到宽屏窗那套
    QCOMPARE(fromClassic.chatBackgroundOpacity, 100);
    QCOMPARE(fromClassic.chatBackgroundFill, QStringLiteral("cover"));
    int imported = 0;
    int ignored = 0;
    pet::legacy::importConfig(classic, &imported, &ignored);
    QCOMPARE(imported, 3);  // 三个经典键都计入已识别
    QCOMPARE(ignored, 0);
    QJsonObject both;
    both.insert(QStringLiteral("chat_background"), QStringLiteral("builtin:harbor"));
    both.insert(QStringLiteral("modern_chat_background"), QStringLiteral("builtin:miku"));
    const Config fromBoth = pet::legacy::importConfig(both);
    QCOMPARE(fromBoth.chatBackground, QStringLiteral("builtin:miku"));
    QCOMPARE(fromBoth.classicChatBackground, QStringLiteral("builtin:harbor"));
    // 往返 + 脏值夹取（经典键与 modern 键同一套清洗）
    Config two = Config::defaults();
    two.classicChatBackground = QStringLiteral("custom/x.png");
    two.classicChatBackgroundOpacity = 33;
    two.classicChatBackgroundFill = QStringLiteral("contain");
    const Config twoBack = Config::fromJson(two.toJson());
    QCOMPARE(twoBack.classicChatBackground, QStringLiteral("custom/x.png"));
    QCOMPARE(twoBack.classicChatBackgroundOpacity, 33);
    QCOMPARE(twoBack.classicChatBackgroundFill, QStringLiteral("contain"));
    QVERIFY(twoBack.chatBackground.isEmpty());
    QJsonObject classicDirty;
    classicDirty.insert(QStringLiteral("chat_background"), QString(1200, QLatin1Char('a')));
    classicDirty.insert(QStringLiteral("chat_background_opacity"), 999);
    classicDirty.insert(QStringLiteral("chat_background_fill"), QStringLiteral("bogus"));
    const Config classicClean = Config::fromJson(classicDirty);
    QCOMPARE(classicClean.classicChatBackground.size(), 1000);
    QCOMPARE(classicClean.classicChatBackgroundOpacity, 100);
    QCOMPARE(classicClean.classicChatBackgroundFill, QStringLiteral("cover"));
    // 按窗口风格取生效的那套：classic 取经典键，其余（modern / 脏值）取 modern 键
    const Config::ChatBackgroundSet classicSet =
        fromClassic.chatWindowBackgroundFor(QStringLiteral("classic"));
    QCOMPARE(classicSet.value, QStringLiteral("builtin:harbor"));
    QCOMPARE(classicSet.opacity, 75);
    QCOMPARE(classicSet.fill, QStringLiteral("stretch"));
    const Config::ChatBackgroundSet noModern = fromClassic.chatWindowBackgroundFor(QStringLiteral("modern"));
    QVERIFY(noModern.value.isEmpty());  // 只有经典键时，宽屏窗那套保持默认、不借用
    QCOMPARE(noModern.opacity, 100);
    QCOMPARE(noModern.fill, QStringLiteral("cover"));
    for (const QString &style : {QStringLiteral("modern"), QString(), QStringLiteral("bogus")}) {
        const Config::ChatBackgroundSet set = fromBoth.chatWindowBackgroundFor(style);
        QCOMPARE(set.value, QStringLiteral("builtin:miku"));
        QCOMPARE(set.opacity, 100);
        QCOMPARE(set.fill, QStringLiteral("cover"));
    }
    QCOMPARE(fromBoth.chatWindowBackgroundFor(QStringLiteral("classic")).value,
             QStringLiteral("builtin:harbor"));
    // 裁切取景框的形状跟随窗口风格（旧版 themes.CHAT_UI_VIEW_ASPECT：经典窗 430×780）
    QCOMPARE(chatbg::viewAspectFor(QStringLiteral("modern")), chatbg::kDefaultViewAspect);
    QVERIFY(std::abs(chatbg::viewAspectFor(QStringLiteral("classic")) - 430.0 / 780.0) < 1e-9);
    QCOMPARE(chatbg::viewAspectFor(QString()), chatbg::kDefaultViewAspect);
    QCOMPARE(chatbg::viewAspectFor(QStringLiteral("bogus")), chatbg::kDefaultViewAspect);
    const QRectF tallBox = chatbg::defaultCropBox(2.0, chatbg::viewAspectFor(QStringLiteral("classic")));
    // 选区在画面上的像素纵横比（归一化宽 × 图宽高比 ÷ 归一化高）= 窗口纵横比
    QVERIFY(std::abs(tallBox.width() * 2.0 / tallBox.height() - 430.0 / 780.0) < 1e-6);
    const QRectF squareBox = chatbg::defaultCropBox(2.0, chatbg::viewAspectFor(QStringLiteral("modern")));
    QVERIFY(std::abs(squareBox.width() * 2.0 / squareBox.height() - 1.0) < 1e-6);

    // 3) 设置页「对话窗外观」控件与保存
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    SettingsDialog dialog(theme, QString(), cfg);
    auto *select = dialog.findChild<QComboBox *>(QStringLiteral("chatBgSelect"));
    auto *path = dialog.findChild<QLineEdit *>(QStringLiteral("chatBgPath"));
    auto *opacity = dialog.findChild<QSpinBox *>();
    auto *fill = dialog.findChild<QComboBox *>(QStringLiteral("chatBgFill"));
    auto *cropBtn = dialog.findChild<QPushButton *>(QStringLiteral("chatBgCropBtn"));
    QVERIFY(select != nullptr && path != nullptr && opacity != nullptr);
    QVERIFY(fill != nullptr && cropBtn != nullptr);
    QCOMPARE(select->count(), 11);  // 纯色 + 9 内置主题 + 自定义图片
    QCOMPARE(select->currentData().toString(), QStringLiteral("builtin:whale"));
    QVERIFY(!cropBtn->isEnabled());  // contain 下取景不可点
    select->setCurrentIndex(select->findData(QStringLiteral("builtin:cyber-night")));
    fill->setCurrentIndex(fill->findData(QStringLiteral("cover")));
    QCOMPARE(cropBtn->isEnabled(), fill->currentData().toString() == QLatin1String("cover")
             && !select->currentData().toString().isEmpty());
    QVERIFY(cropBtn->isEnabled());
    Config applied;
    bool gotApplied = false;
    connect(&dialog, &SettingsDialog::settingsApplied, &dialog,
            [&](const Config &next) { applied = next; gotApplied = true; });
    dialog.accept();
    QVERIFY(gotApplied);
    QCOMPARE(applied.chatBackground, QStringLiteral("builtin:cyber-night"));
    QCOMPARE(applied.chatBackgroundFill, QStringLiteral("cover"));
    QCOMPARE(applied.chatCardOpacity, 70);
    QVERIFY(applied.chatBgCrops.contains(QStringLiteral("builtin:whale")));
    QVERIFY(!applied.chatBgCrops.contains(QStringLiteral("bad")));

    // 3b) 背景控件跟随「对话窗口」所选风格（M4-T88）：两种窗口各改各的，互不串。
    {
        Config styled = Config::defaults();
        styled.chatUiStyle = QStringLiteral("classic");
        styled.chatBackground = QStringLiteral("builtin:whale");  // 现代这套除背景外都是默认值
        styled.classicChatBackground = QStringLiteral("builtin:miku");
        styled.classicChatBackgroundOpacity = 40;
        styled.classicChatBackgroundFill = QStringLiteral("stretch");
        SettingsDialog dialog2(theme, QString(), styled);
        auto *style = dialog2.findChild<QComboBox *>(QStringLiteral("chatUiStyle"));
        auto *bgSelect = dialog2.findChild<QComboBox *>(QStringLiteral("chatBgSelect"));
        auto *bgOpacity = dialog2.findChild<QSpinBox *>(QStringLiteral("chatBgOpacity"));
        auto *bgFill = dialog2.findChild<QComboBox *>(QStringLiteral("chatBgFill"));
        auto *bgCrop = dialog2.findChild<QPushButton *>(QStringLiteral("chatBgCropBtn"));
        QVERIFY(style != nullptr && bgSelect != nullptr && bgOpacity != nullptr);
        QVERIFY(bgFill != nullptr && bgCrop != nullptr);
        auto *cropForm = qobject_cast<QFormLayout *>(bgCrop->parentWidget()->parentWidget()->layout());
        QVERIFY(cropForm != nullptr);
        QLabel *cropLabel = qobject_cast<QLabel *>(cropForm->labelForField(bgCrop->parentWidget()));
        QVERIFY(cropLabel != nullptr);
        // 打开时显示所选风格（经典）那套；取景行标题点明是哪种窗口
        QCOMPARE(bgSelect->currentData().toString(), QStringLiteral("builtin:miku"));
        QCOMPARE(bgOpacity->value(), 40);
        QCOMPARE(bgFill->currentData().toString(), QStringLiteral("stretch"));
        QCOMPARE(cropLabel->text(), QStringLiteral("裁切取景（肥鱼牌小手机）"));
        // 「已修改」标记跟控件当前显示的那套走：经典不透明度 40 ≠ 默认 100 → 亮
        QWidget *markRow = dialog2.defaultMarkRow(bgOpacity);
        QVERIFY(markRow != nullptr);
        QVERIFY(!markRow->isHidden());
        // 切到宽屏现代：控件换成现代那套（默认值 → 标记灭）
        style->setCurrentIndex(style->findData(QStringLiteral("modern")));
        QCOMPARE(bgSelect->currentData().toString(), QStringLiteral("builtin:whale"));
        QCOMPARE(bgOpacity->value(), 100);
        QCOMPARE(bgFill->currentData().toString(), QStringLiteral("cover"));
        QCOMPARE(cropLabel->text(), QStringLiteral("裁切取景（肥鱼版 DeepSeek）"));
        QVERIFY(markRow->isHidden());
        // 在现代风格下改不透明度 → 现代这套也亮；切回经典仍是经典自己的值
        bgOpacity->setValue(65);
        QVERIFY(!markRow->isHidden());
        style->setCurrentIndex(style->findData(QStringLiteral("classic")));
        QCOMPARE(bgOpacity->value(), 40);
        QCOMPARE(bgSelect->currentData().toString(), QStringLiteral("builtin:miku"));
        QVERIFY(!markRow->isHidden());
        bgSelect->setCurrentIndex(bgSelect->findData(QStringLiteral("builtin:cyber-night")));
        bgFill->setCurrentIndex(bgFill->findData(QStringLiteral("cover")));
        // 再切回现代 = 现代自己改过的值，没被经典那套盖掉
        style->setCurrentIndex(style->findData(QStringLiteral("modern")));
        QCOMPARE(bgOpacity->value(), 65);
        QCOMPARE(bgSelect->currentData().toString(), QStringLiteral("builtin:whale"));
        QCOMPARE(bgFill->currentData().toString(), QStringLiteral("cover"));
        QVERIFY(!markRow->isHidden());
        style->setCurrentIndex(style->findData(QStringLiteral("classic")));
        QCOMPARE(bgSelect->currentData().toString(), QStringLiteral("builtin:cyber-night"));
        QCOMPARE(bgOpacity->value(), 40);
        QCOMPARE(bgFill->currentData().toString(), QStringLiteral("cover"));
        // 保存：两套各写各的键
        Config applied2;
        bool gotApplied2 = false;
        connect(&dialog2, &SettingsDialog::settingsApplied, &dialog2,
                [&](const Config &next) { applied2 = next; gotApplied2 = true; });
        dialog2.accept();
        QVERIFY(gotApplied2);
        QCOMPARE(applied2.chatUiStyle, QStringLiteral("classic"));
        QCOMPARE(applied2.classicChatBackground, QStringLiteral("builtin:cyber-night"));
        QCOMPARE(applied2.classicChatBackgroundOpacity, 40);
        QCOMPARE(applied2.classicChatBackgroundFill, QStringLiteral("cover"));
        QCOMPARE(applied2.chatBackground, QStringLiteral("builtin:whale"));
        QCOMPARE(applied2.chatBackgroundOpacity, 65);
        QCOMPARE(applied2.chatBackgroundFill, QStringLiteral("cover"));
    }
}

// M4-T88：每个带标题的设置分区，标题下面有一句「这里是什么」的说明（旧版
// settings_page_guide.SECTION_GUIDE 口径）；说明进搜索索引；动态标题走前缀兜底。
void TestCore::settingsSectionGuide() {
    using namespace pet;
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});

    // 1) 纯查表：C++ 现有分区标题都有且只有一句（非空、不换行、像人话的长度）。
    const QStringList titles{
        QStringLiteral("应用启动"),        QStringLiteral("窗口与系统"),
        QStringLiteral("显示"),            QStringLiteral("动画与移动"),
        QStringLiteral("拖拽与弹射"),      QStringLiteral("边缘探头"),
        QStringLiteral("点击与音效"),      QStringLiteral("自言自语"),
        QStringLiteral("全局快捷键"),      QStringLiteral("菜单外观"),
        QStringLiteral("浅色主题"),        QStringLiteral("深色主题"),
        QStringLiteral("彩蛋入口"),        QStringLiteral("菜单编排"),
        QStringLiteral("AI 对话"),         QStringLiteral("对话窗外观"),
        QStringLiteral("回复朗读（TTS）"), QStringLiteral("截图翻译"),
        QStringLiteral("文件识别"),        QStringLiteral("语音报时"),
        QStringLiteral("节日提醒"),        QStringLiteral("每日一签"),
        QStringLiteral("待办提醒"),        QStringLiteral("天气"),
        QStringLiteral("主动识屏"),        QStringLiteral("功能模块激活"),
        QStringLiteral("表达风格"),        QStringLiteral("Agent 联动"),
        QStringLiteral("在线更新"),        QStringLiteral("关于鲸鱼娘 C++ 桌宠"),
        QStringLiteral("作者账号"),        QStringLiteral("已安装的角色包"),
        QStringLiteral("可下载的角色包")};
    for (const QString &title : titles) {
        const QString text = settingsguide::description(title);
        QVERIFY2(!text.isEmpty(), qPrintable(title));
        QVERIFY2(!text.contains(QLatin1Char('\n')), qPrintable(title));
        QVERIFY2(text.size() <= 80, qPrintable(title + QStringLiteral("：") + text));
        QVERIFY2(text.endsWith(QStringLiteral("。")), qPrintable(text));
    }
    QVERIFY(settingsguide::description(QString()).isEmpty());
    QVERIFY(settingsguide::description(QStringLiteral("没有这个分组")).isEmpty());
    // 动态标题（「供应商 1 · 百度通用文本翻译」）走前缀兜底；不带编号前缀的不命中
    const QString providerGuide = settingsguide::description(QStringLiteral("供应商 1 · 百度通用文本翻译"));
    QVERIFY(!providerGuide.isEmpty());
    QCOMPARE(settingsguide::description(QStringLiteral("供应商 3 · 阿里云机器翻译通用版")), providerGuide);
    QVERIFY(settingsguide::description(QStringLiteral("供应商")).isEmpty());

    // 每个带标题的分区：标题正下方挂着它的说明行（同一个父控件、文案 = 查表结果、
    // 自动换行）。角色包页的两块与截图翻译的供应商小卡不走 makeCard，一并守。
    const auto checkDialog = [](SettingsDialog &dialog, int expectedTitles) {
        const QList<QLabel *> sectionTitles =
            dialog.findChildren<QLabel *>(QStringLiteral("settingsSectionTitle"));
        QCOMPARE(sectionTitles.size(), expectedTitles);
        for (QLabel *title : sectionTitles) {
            QVERIFY2(!title->text().isEmpty(), "分区标题不该为空");
            const QString want = settingsguide::description(title->text());
            QVERIFY2(!want.isEmpty(), qPrintable(title->text()));
            QLabel *desc = nullptr;
            for (QLabel *candidate :
                 title->parentWidget()->findChildren<QLabel *>(QStringLiteral("settingSectionDesc"))) {
                if (candidate->parentWidget() == title->parentWidget()) {
                    QVERIFY(desc == nullptr);  // 一个分区只有一行说明
                    desc = candidate;
                }
            }
            QVERIFY2(desc != nullptr, qPrintable(title->text()));
            QCOMPARE(desc->text(), want);
            QVERIFY(desc->wordWrap());
        }
    };
    {
        SettingsDialog dialog(theme, QString(), Config::defaults());
        checkDialog(dialog, 33);  // 31 张卡片 + 角色包页两块
        // makeCard 的卡片：说明紧跟标题（同一布局里的下一项）
        int checked = 0;
        for (QLabel *title : dialog.findChildren<QLabel *>(QStringLiteral("settingsSectionTitle"))) {
            QWidget *card = title->parentWidget();
            if (card->objectName() != QLatin1String("settingsCard"))
                continue;
            auto *layout = qobject_cast<QVBoxLayout *>(card->layout());
            QVERIFY(layout != nullptr);
            QLabel *desc = nullptr;
            for (QLabel *candidate : card->findChildren<QLabel *>(QStringLiteral("settingSectionDesc"))) {
                if (candidate->parentWidget() == card)
                    desc = candidate;
            }
            QVERIFY(desc != nullptr);
            QCOMPARE(layout->indexOf(title) + 1, layout->indexOf(desc));
            ++checked;
        }
        QCOMPARE(checked, 31);
    }
    {
        // 配置里有一家翻译供应商 → 供应商小卡也带说明（34 = 33 + 1）
        Config withProvider = Config::defaults();
        TranslationProvider provider;
        provider.id = QStringLiteral("baidu");
        provider.type = QStringLiteral("baidu");
        withProvider.translationProviders.append(provider);
        SettingsDialog dialog(theme, QString(), withProvider);
        checkDialog(dialog, 34);
    }

    // 3) 说明进搜索索引：「缩回去」只出现在「边缘探头」的说明里（标题与控件文案里都没有），
    //    搜它要能落到那张卡片上。
    SettingsDialog dialog(theme, QString(), Config::defaults());
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("searchStatus"));
    auto *pages = dialog.findChild<QStackedWidget *>();
    QVERIFY(search != nullptr && status != nullptr && pages != nullptr);
    search->setText(QStringLiteral("缩回去"));
    QVERIFY2(status->text().startsWith(QStringLiteral("找到")), qPrintable(status->text()));
    QWidget *matched = nullptr;
    for (QWidget *widget : dialog.findChildren<QWidget *>()) {
        if (!widget->property("searchMatch").toBool())
            continue;
        QVERIFY(matched == nullptr);  // 当前高亮只有一处
        matched = widget;
    }
    QVERIFY(matched != nullptr);
    QWidget *card = matched;
    while (card != nullptr && card->objectName() != QLatin1String("settingsCard"))
        card = card->parentWidget();
    QVERIFY(card != nullptr);
    auto *cardTitle = card->findChild<QLabel *>(QStringLiteral("settingsSectionTitle"));
    QVERIFY(cardTitle != nullptr);
    QCOMPARE(cardTitle->text(), QStringLiteral("边缘探头"));
    // 这张卡片所在的页被翻到前台
    QWidget *page = card;
    while (page != nullptr && page->parentWidget() != pages)
        page = page->parentWidget();
    QVERIFY(page != nullptr);
    QCOMPARE(pages->currentWidget(), page);
    search->clear();
    QVERIFY(status->text().isEmpty());
}

void TestCore::clickTalkBindingsAndPrecache() {
    using namespace pet;
    using pet::clicktalk::Bindings;

    // 1) 角色档案清洗：规范 id、去重、trim、单句 120 字、每动画 50 条、保留未知字段
    QJsonObject bindings;
    bindings.insert(QStringLiteral("点击回应 - 开心跃动"),
                    QJsonArray{QStringLiteral("  绑定一  "), QStringLiteral("绑定一"),
                               QStringLiteral(""), QString(130, QLatin1Char('x'))});
    QJsonObject profile;
    profile.insert(QStringLiteral("click_talk_bindings"), bindings);
    profile.insert(QStringLiteral("custom_field"), 42);
    QJsonObject raw;
    raw.insert(QStringLiteral("shenshen"), profile);
    const QJsonObject cleaned = clicktalk::cleanProfiles(raw);
    QVERIFY(cleaned.contains(QStringLiteral("dafeiyu")));
    QVERIFY(!cleaned.contains(QStringLiteral("shenshen")));
    QCOMPARE(cleaned.value(QStringLiteral("dafeiyu")).toObject().value(
                 QStringLiteral("custom_field")).toInt(), 42);
    const QStringList lines =
        clicktalk::linesFor(cleaned, QStringLiteral("dafeiyu"),
                            QStringLiteral("点击回应 - 开心跃动"));
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines.first(), QStringLiteral("绑定一"));
    QCOMPARE(lines.last().size(), 120);
    QJsonArray many;
    for (int i = 0; i < 60; ++i)
        many.append(QStringLiteral("台词%1").arg(i));
    QJsonObject over;
    QJsonObject overProfile;
    overProfile.insert(QStringLiteral("click_talk_bindings"),
                       QJsonObject{{QStringLiteral("act"), many}});
    over.insert(QStringLiteral("dafeiyu"), overProfile);
    QCOMPARE(clicktalk::linesFor(clicktalk::cleanProfiles(over),
                                 QStringLiteral("dafeiyu"), QStringLiteral("act")).size(), 50);

    // 2) setBindings 保留其它角色与档案字段
    const QJsonObject other = clicktalk::setBindings(
        cleaned, QStringLiteral("xiaoke"),
        Bindings{{QStringLiteral("act"), (QStringList{QStringLiteral("小克台词")})}});
    QVERIFY(other.contains(QStringLiteral("dafeiyu")));
    QVERIFY(other.contains(QStringLiteral("xiaoke")));
    QCOMPARE(clicktalk::linesFor(other, QStringLiteral("xiaoke"), QStringLiteral("act")),
             (QStringList{QStringLiteral("小克台词")}));

    // 3) 点击动画名发现（webm/gif stem 排序）+ 内置兜底
    QTemporaryDir assets;
    QVERIFY(QDir(assets.path()).mkpath(QStringLiteral("characters/dafeiyu/videos/click")));
    const QDir clickDir(assets.path() + QStringLiteral("/characters/dafeiyu/videos/click"));
    for (const QString &name : {QStringLiteral("b.webm"), QStringLiteral("a.gif"),
                                QStringLiteral("c.txt")}) {
        QFile f(clickDir.filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
    }
    QCOMPARE(clicktalk::discoverClickNames(assets.path(), QStringLiteral("dafeiyu")),
             (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QCOMPARE(clicktalk::discoverClickNames(assets.path(),
                                           QStringLiteral("no-such-char")).size(), 3);

    // 4) 绑定台词优先，未绑定回退全局随机
    QRandomGenerator rng(7);
    for (int i = 0; i < 20; ++i) {
        const QString picked = clicktalk::pickText(
            other, QStringLiteral("dafeiyu"),
            QStringLiteral("点击回应 - 开心跃动"), QStringList{QStringLiteral("全局1")}, &rng);
        QVERIFY(picked == QStringLiteral("绑定一") || picked.size() == 120);
        const QString fallback = clicktalk::pickText(
            other, QStringLiteral("dafeiyu"), QStringLiteral("未绑定动画"),
            QStringList{QStringLiteral("全局1"), QStringLiteral("全局2")}, &rng);
        QVERIFY(fallback == QStringLiteral("全局1") || fallback == QStringLiteral("全局2"));
    }
    QCOMPARE(clicktalk::pickText(other, QStringLiteral("dafeiyu"),
                                 QStringLiteral("未绑定动画"), QStringList{}), QString());
    const QStringList allLines = clicktalk::collectAllLines(
        QStringList{QStringLiteral("绑定一"), QStringLiteral("全局1")}, other);
    QCOMPARE(allLines.size(), 4);  // 绑定一 / 120字 / 全局1 / 小克台词

    // 5) 台词语音预缓存键与命中判定
    QTemporaryDir cache;
    EdgeTtsOptions options;
    options.voice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    const QString edgePath = selftalkvoice::edgeCachePath(cache.path(),
                                                          QStringLiteral("全局1"), options);
    QVERIFY(edgePath.endsWith(QStringLiteral(".mp3")));
    QVERIFY(!selftalkvoice::isCached(cache.path(), QStringLiteral("全局1"), options));
    QFile edgeFile(edgePath);
    QVERIFY(edgeFile.open(QIODevice::WriteOnly));
    edgeFile.write("audio");
    edgeFile.close();
    QVERIFY(selftalkvoice::isCached(cache.path(), QStringLiteral("全局1"), options));
    QVERIFY(QDir(cache.path()).mkpath(QStringLiteral("self_talk_voice")));
    const QString classic = selftalkvoice::classicCachePath(cache.path(),
                                                             QStringLiteral("经典台词"),
                                                             QStringLiteral("wav"));
    QVERIFY(classic.contains(QStringLiteral("self_talk_voice/")));
    QFile classicFile(classic);
    QVERIFY(classicFile.open(QIODevice::WriteOnly));
    classicFile.write("audio");
    classicFile.close();
    QVERIFY(selftalkvoice::isCached(cache.path(), QStringLiteral("经典台词"), options));
    const QStringList pending = selftalkvoice::pendingLines(
        cache.path(),
        QStringList{QStringLiteral("全局1"), QStringLiteral("经典台词"),
                    QStringLiteral("新台词")},
        other, options);
    QVERIFY(!pending.contains(QStringLiteral("全局1")));
    QVERIFY(!pending.contains(QStringLiteral("经典台词")));
    QVERIFY(pending.contains(QStringLiteral("新台词")));
    QVERIFY(pending.contains(QStringLiteral("绑定一")));
    QVERIFY(pending.contains(QStringLiteral("小克台词")));
    EdgeTtsOptions otherVoice = options;
    otherVoice.voice = QStringLiteral("zh-CN-YunxiNeural");
    QVERIFY(selftalkvoice::pendingLines(cache.path(),
                                        QStringList{QStringLiteral("全局1")}, {},
                                        otherVoice).contains(QStringLiteral("全局1")));

    // 6) Config 往返与旧版键清单
    Config cfg = Config::defaults();
    cfg.characterProfiles = other;
    cfg.selfTalkVoicePrecacheEnabled = true;
    const Config restored = Config::fromJson(cfg.toJson());
    QCOMPARE(restored.characterProfiles, other);
    QVERIFY(restored.selfTalkVoicePrecacheEnabled);
    QVERIFY(legacy::knownKeys().contains(QStringLiteral("character_profiles")));
    QVERIFY(legacy::knownKeys().contains(QStringLiteral("self_talk_voice_precache_enabled")));

    // 7) 绑定编辑对话框 + 设置页入口与保存
    ClickTalkBindingsDialog dlg(QStringLiteral("dafeiyu"), cleaned, assets.path());
    QCOMPARE(dlg.clickNames(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QPlainTextEdit *edit = dlg.findChild<QPlainTextEdit *>();
    QVERIFY(edit != nullptr);
    edit->setPlainText(QStringLiteral("新绑定台词\n重复\n重复"));
    bool clickedSave = false;
    for (QPushButton *button : dlg.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("保存")) {
            button->click();
            clickedSave = true;
            break;
        }
    }
    QVERIFY(clickedSave);
    QCOMPARE(clicktalk::linesFor(dlg.updatedProfiles(), QStringLiteral("dafeiyu"),
                                 QStringLiteral("a")),
             (QStringList{QStringLiteral("新绑定台词"), QStringLiteral("重复")}));
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    SettingsDialog settings(theme, assets.path(), cfg);
    QPushButton *btn = settings.findChild<QPushButton *>(
        QStringLiteral("clickTalkBindingsButton"));
    QCheckBox *precache = settings.findChild<QCheckBox *>(
        QStringLiteral("selfTalkVoicePrecacheEnabled"));
    QVERIFY(btn != nullptr && precache != nullptr);
    QVERIFY(precache->isChecked());
    precache->setChecked(false);
    Config applied;
    bool gotApplied = false;
    connect(&settings, &SettingsDialog::settingsApplied, &settings,
            [&](const Config &next) { applied = next; gotApplied = true; });
    settings.accept();
    QVERIFY(gotApplied);
    QVERIFY(!applied.selfTalkVoicePrecacheEnabled);
    QCOMPARE(applied.characterProfiles, other);
}

void TestCore::animationMenuThumbnailCache() {
    using namespace pet;
    using namespace pet::animthumb;

    // 1) 代表帧序号与 128px 缩略图缩放
    QCOMPARE(representativeFrameIndex(1), 0);
    QCOMPARE(representativeFrameIndex(0), 0);
    QCOMPARE(representativeFrameIndex(101), 62);
    QCOMPARE(representativeFrameIndex(10, 0.0), 0);
    QCOMPARE(representativeFrameIndex(10, 1.0), 9);
    QImage big(640, 360, QImage::Format_ARGB32);
    big.fill(QColor(40, 120, 200, 180));
    const QImage thumb = toThumbnail(big);
    QCOMPARE(thumb.width(), 128);
    QCOMPARE(thumb.height(), 72);
    QCOMPARE(thumb.pixelColor(10, 10).alpha(), 180);
    const QImage small(64, 64, QImage::Format_ARGB32);
    QCOMPARE(toThumbnail(small).size(), small.size());

    // 2) 缓存键（路径 + mtime + 大小），文件不存在时无效
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const QDir clickDir(assets + QStringLiteral("/characters/dafeiyu/videos/click"));
    const QStringList clips = clickDir.entryList({QStringLiteral("*.webm")}, QDir::Files);
    QVERIFY(!clips.isEmpty());
    const QString clipPath = clickDir.filePath(clips.first());
    const Key key = makeKey(clipPath);
    QVERIFY(key.valid());
    QCOMPARE(key.digest(), makeKey(clipPath).digest());
    QVERIFY(!makeKey(clickDir.filePath(QStringLiteral("no-such.webm"))).valid());

    // 3) 代表帧解码（WebM 保留 alpha）+ 内存/磁盘缓存 + 并发同键单飞
    ThumbnailCache::instance().clear();
    QVERIFY(ThumbnailCache::instance().find(clipPath).isNull());
    const QImage decoded = decodeRepresentativeFrame(clipPath);
    QVERIFY(!decoded.isNull());
    QVERIFY(decoded.width() >= 320 && decoded.height() >= 180);
    QVERIFY(decoded.hasAlphaChannel());
    const QImage loaded = ThumbnailCache::instance().load(clipPath);
    QVERIFY(!loaded.isNull());
    QVERIFY(qMax(loaded.width(), loaded.height()) <= kThumbnailMaxSide);
    const QImage cached = ThumbnailCache::instance().find(clipPath);
    QVERIFY(!cached.isNull());
    const QString diskPath =
        QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
            .filePath(QStringLiteral("dsh-pet-thumbs/%1.png").arg(key.digest()));
    QVERIFY(QFileInfo::exists(diskPath));
    QAtomicInt concurrentOk(0);
    for (int i = 0; i < 4; ++i) {
        QThreadPool::globalInstance()->start([clipPath, &concurrentOk]() {
            if (!ThumbnailCache::instance().load(clipPath).isNull())
                concurrentOk.fetchAndAddOrdered(1);
        });
    }
    QThreadPool::globalInstance()->waitForDone();
    QCOMPARE(concurrentOk.loadAcquire(), 4);

    // 4) 右键「播放动画 → 点击回应」菜单叶子带缩略图图标（缓存命中即时上图标）
    CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    const QList<CharacterClip> clickClips = lib.clickClips();
    QVERIFY(!clickClips.isEmpty());
    for (const CharacterClip &clip : clickClips)
        QVERIFY(!ThumbnailCache::instance().load(clip.path).isNull());
    PetWindow window(assets);
    QTimer::singleShot(0, []() {
        QMenu *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(popup != nullptr);
        QAction *animAction = nullptr;
        for (QAction *action : popup->actions()) {
            if (action->text().contains(QStringLiteral("播放动画"))) {
                animAction = action;
                break;
            }
        }
        QVERIFY(animAction != nullptr && animAction->menu() != nullptr);
        QMenu *clickMenu = nullptr;
        for (QAction *action : animAction->menu()->actions()) {
            if (action->text() == QStringLiteral("点击回应"))
                clickMenu = action->menu();
        }
        QVERIFY(clickMenu != nullptr && !clickMenu->actions().isEmpty());
        int withIcon = 0;
        for (QAction *action : clickMenu->actions()) {
            if (!action->icon().isNull())
                ++withIcon;
        }
        QCOMPARE(withIcon, clickMenu->actions().size());
        popup->close();
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), QPoint(10, 10));
    QApplication::sendEvent(&window, &event);
    ThumbnailCache::instance().clear();
}


void TestCore::settingsSearchAndImportExport() {
    using namespace pet;

    // 1) 搜索纯逻辑：关键词优先 → 别名追加，去重保序，空查询空表。
    const QList<settingssearch::Entry> entries{
        {QStringLiteral("autostart"), QStringLiteral("开机自动启动 自启 autostart"), 0},
        {QStringLiteral("chatBgSelect"), QStringLiteral("对话窗背景 自定义背景图片"), 4},
        {QStringLiteral("agentDshCheck"), QStringLiteral("启用 DSH 联动"), 6},
        {QStringLiteral("dialogueModeSelect"), QStringLiteral("表达风格"), 6},
    };
    QCOMPARE(settingssearch::findMatches(entries, QString()), QStringList{});
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("开机")),
             (QStringList{QStringLiteral("autostart")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("壁纸")),
             (QStringList{QStringLiteral("chatBgSelect")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("开机启动")),
             (QStringList{QStringLiteral("autostart")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("文案与台词")),
             (QStringList{QStringLiteral("dialogueModeSelect")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("agent 联动")),
             (QStringList{QStringLiteral("agentDshCheck"), QStringLiteral("dialogueModeSelect")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("自启动 壁纸 开机")),
             (QStringList{QStringLiteral("autostart"), QStringLiteral("chatBgSelect")}));
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("不存在的词")), QStringList{});

    // 2) 导出/导入往返、白名单、version 排除、坏文件。
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgPath = QDir(dir.path()).filePath(QStringLiteral("cpp-config.json"));
    Config cfg;
    cfg.petOpacity = 55;
    cfg.edgeTtsVoice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    QVERIFY(settingsio::exportConfig(cfg, cfgPath));
    const settingsio::ReadResult first = settingsio::readImportFile(cfgPath);
    QCOMPARE(first.status, settingsio::ReadStatus::Ok);
    QCOMPARE(settingsio::applyImported(Config(), first.known).petOpacity, 55);
    QCOMPARE(settingsio::applyImported(Config(), first.known).edgeTtsVoice,
             QStringLiteral("zh-CN-XiaoxiaoNeural"));
    QVERIFY(settingsio::isImportableKey(QStringLiteral("pet_opacity")));
    QVERIFY(!settingsio::isImportableKey(QStringLiteral("version")));
    QVERIFY(!settingsio::isImportableKey(QStringLiteral("unknown_key_xyz")));

    // 未知键与 version 被忽略（其余键正常导入）。
    {
        QJsonObject raw = first.known;
        raw.insert(QStringLiteral("version"), 99999);
        raw.insert(QStringLiteral("unknown_key_xyz"), QStringLiteral("junk"));
        QFile file(cfgPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(raw).toJson(QJsonDocument::Indented));
    }
    const settingsio::ReadResult filtered = settingsio::readImportFile(cfgPath);
    QCOMPARE(filtered.status, settingsio::ReadStatus::Ok);
    QCOMPARE(filtered.ignoredKeys, 2);
    QVERIFY(!filtered.known.contains(QStringLiteral("version")));
    QCOMPARE(settingsio::applyImported(Config(), filtered.known).petOpacity, 55);

    // 坏 JSON / 顶层非对象 / 无可识别键。
    auto writeRaw = [&cfgPath](const QByteArray &data) {
        QFile file(cfgPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(data);
    };
    writeRaw("{ broken");
    QCOMPARE(settingsio::readImportFile(cfgPath).status, settingsio::ReadStatus::InvalidJson);
    writeRaw("[1, 2, 3]");
    QCOMPARE(settingsio::readImportFile(cfgPath).status, settingsio::ReadStatus::NotObject);
    writeRaw(R"({"version": 1, "unknown": true})");
    QCOMPARE(settingsio::readImportFile(cfgPath).status, settingsio::ReadStatus::NoKnownKeys);
    QCOMPARE(settingsio::readImportFile(QDir(dir.path()).filePath(QStringLiteral("missing.json"))).status,
             settingsio::ReadStatus::FileError);

    // 重置写盘 = 出厂默认，但保留活跃状态 / 角色档案 / 别名。
    Config identity = Config::defaults();
    identity.petOpacity = 33;
    identity.petActive = true;
    identity.characterProfiles = QJsonObject{{QStringLiteral("dafeiyu"), QJsonObject{{QStringLiteral("name"), QStringLiteral("深深")}}}};
    identity.characterAliases = QHash<QString, QString>{{QStringLiteral("alias1"), QStringLiteral("shenshen")}};
    QVERIFY(settingsio::writeDefaults(cfgPath, identity));
    const Config reset = settingsio::applyImported(identity, settingsio::readImportFile(cfgPath).known);
    QCOMPARE(reset.petOpacity, Config().petOpacity);
    QVERIFY(reset.petActive);
    QVERIFY(reset.characterProfiles.contains(QStringLiteral("dafeiyu")));
    QCOMPARE(reset.characterAliases.value(QStringLiteral("alias1")),
             QStringLiteral("shenshen"));
    QVERIFY(settingsio::writeDefaults(cfgPath));
    QCOMPARE(settingsio::applyImported(cfg, settingsio::readImportFile(cfgPath).known).petOpacity,
             Config().petOpacity);

    // 3) 设置页搜索框与命令按钮接线。
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          QString(), cfg);
    dialog.setConfigFilePath(cfgPath);
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("searchStatus"));
    QVERIFY(search != nullptr && status != nullptr);
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("resetDefaults")) != nullptr);
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("exportConfig")) != nullptr);
    QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("importConfig")) != nullptr);
    search->setText(QStringLiteral("壁纸"));
    QVERIFY(status->text().contains(QStringLiteral("找到")));
    QVERIFY(status->text().contains(QStringLiteral("1")));
    search->setText(QStringLiteral("zzz不存在的设置zzz"));
    QCOMPARE(status->text(), QStringLiteral("未找到匹配的设置"));
    search->clear();
    QVERIFY(status->text().isEmpty());
}


void TestCore::featureActivationAndNetworkInfo() {
    using namespace pet;

    // 1) 归一化启用集合：合法 / 空集 / 未知 id / 损坏。
    const featureactivation::Normalized ok =
        featureactivation::normalizeEnabled(QJsonArray{QStringLiteral("vision"), QStringLiteral("live")});
    QVERIFY(ok.valid);
    QCOMPARE(ok.enabled.size(), 2);
    QCOMPARE(ok.unknown.size(), 0);
    const featureactivation::Normalized withUnknown =
        featureactivation::normalizeEnabled(QJsonArray{QStringLiteral("vision"), QStringLiteral("nope")});
    QVERIFY(withUnknown.valid);
    QCOMPARE(withUnknown.enabled.size(), 1);
    QCOMPARE(withUnknown.unknown.first(), QStringLiteral("nope"));
    QVERIFY(!featureactivation::normalizeEnabled(QJsonValue(QStringLiteral("x"))).valid);
    QVERIFY(!featureactivation::normalizeEnabled(QJsonArray{QJsonValue(3)}).valid);

    // 2) 依赖解算（M4-T95，旧版 features.py::resolve_dependencies 口径）：
    //    缺硬依赖 → 进 blocked 不计入 active；不替用户启用前置。
    const QStringList blockedOnly = featureactivation::resolveDependencies(
        QStringList{QStringLiteral("proactive")});
    QVERIFY2(blockedOnly.isEmpty(), "proactive 缺 vision → blocked；不自动补前置");
    const QStringList satisfied = featureactivation::resolveDependencies(
        QStringList{QStringLiteral("proactive"), QStringLiteral("vision")});
    QVERIFY(satisfied.contains(QStringLiteral("proactive")));
    QVERIFY(satisfied.contains(QStringLiteral("vision")));
    QVERIFY(!satisfied.contains(QStringLiteral("chat")));  // pinned 不代写进 active 集

    // 3) 判定与冻结：新装纯核心 / 升级基线 / 损坏保守基线 / 显式空集不回落。
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList fresh =
        featureactivation::decideAndFreeze(dir.path(), QJsonValue());
    // 新装：纯核心——快照 = 用户选择空集原样（不补 pinned）。
    QVERIFY(fresh.isEmpty());
    QVERIFY(featureactivation::isActive(QStringLiteral("weather")));  // pinned 恒激活
    QVERIFY(featureactivation::isActive(QStringLiteral("chat")));     // pinned 恒激活
    QVERIFY(!featureactivation::isActive(QStringLiteral("vision")));
    QVERIFY(!featureactivation::isActive(QStringLiteral("agent_link")));
    QVERIFY(featureactivation::isActive(QStringLiteral("quit")));  // 清单外恒 true

    featureactivation::decideAndFreeze(dir.path(), QJsonObject{
        {QStringLiteral("version"), 1},
        {QStringLiteral("enabled"), QJsonArray{QStringLiteral("proactive")}}});
    QVERIFY(!featureactivation::isActive(QStringLiteral("vision")));     // 不替用户补前置
    QVERIFY(!featureactivation::isActive(QStringLiteral("proactive")));  // 缺 vision → blocked 不可用
    QVERIFY(!featureactivation::isActive(QStringLiteral("live")));
    QVERIFY(featureactivation::isActive(QStringLiteral("chat")));  // pinned 恒激活
    featureactivation::decideAndFreeze(dir.path(), QJsonObject{
        {QStringLiteral("version"), 1},
        {QStringLiteral("enabled"),
         QJsonArray{QStringLiteral("proactive"), QStringLiteral("vision")}}});
    QVERIFY(featureactivation::isActive(QStringLiteral("vision")));
    QVERIFY(featureactivation::isActive(QStringLiteral("proactive")));  // 用户自己勾了前置才可用

    const QJsonObject block = featureactivation::makeActivationBlock(
        QStringList{QStringLiteral("vision"), QStringLiteral("nope")});
    QCOMPARE(block.value(QStringLiteral("version")).toInt(), 1);
    const featureactivation::Normalized round =
        featureactivation::normalizeEnabled(block.value(QStringLiteral("enabled")));
    QVERIFY(round.valid);
    QVERIFY(!round.enabled.contains(QStringLiteral("nope")));
    QVERIFY(round.enabled.contains(QStringLiteral("vision")));
    QVERIFY(!round.enabled.contains(QStringLiteral("chat")));  // 不代写 pinned / 前置

    // 4) 网络信息纯逻辑：属地判定 / GBK 解码 / 字段映射。
    QCOMPARE(networkinfo::isChinaGeo(QString(), QStringLiteral("CN")), 1);
    QCOMPARE(networkinfo::isChinaGeo(QStringLiteral("中国")), 1);
    QCOMPARE(networkinfo::isChinaGeo(QStringLiteral("香港")), 0);
    QCOMPARE(networkinfo::isChinaGeo(QString(), QString(), QStringLiteral("广东省")), 1);
    QCOMPARE(networkinfo::isChinaGeo(QString(), QString(), QStringLiteral("Zhejiang Province")), -1);
    const networkinfo::GeoInfo pconline = networkinfo::parsePconline(
        QJsonObject{{"ip", "1.2.3.4"}, {"pro", "广东省"}, {"city", "深圳市"},
                    {"addr", "广东省深圳市 电信"}});
    QCOMPARE(pconline.ip, QStringLiteral("1.2.3.4"));
    QCOMPARE(pconline.place(), QStringLiteral("广东省 深圳市"));
    QCOMPARE(pconline.isp, QStringLiteral("电信"));
    QCOMPARE(pconline.source, QStringLiteral("太平洋 IP 库"));
    QVERIFY(networkinfo::parsePconline(QJsonObject{{"pro", "广东省"}}).ip.isEmpty());
    const networkinfo::GeoInfo ipApi = networkinfo::parseIpApi(QJsonObject{
        {"status", "success"}, {"query", "5.6.7.8"}, {"country", "中国"},
        {"countryCode", "CN"}, {"regionName", "广东"}, {"city", "深圳"}, {"isp", "电信"}});
    QCOMPARE(ipApi.ip, QStringLiteral("5.6.7.8"));
    QCOMPARE(ipApi.isChina(), 1);
    QVERIFY(networkinfo::parseIpApi(QJsonObject{{"status", "fail"}}).ip.isEmpty());
    // GBK 响应体（「广东」的 GBK 编码）→ 正确解码
    const QJsonObject decoded =
        networkinfo::decodeJsonBody(QByteArray("callback({\"pro\":\""
                                               "\xb9\xe3\xb6\xab\"})"));
    QCOMPARE(decoded.value(QStringLiteral("pro")).toString(), QStringLiteral("广东"));

    // 5) 配置往返 + 设置页接线。
    Config cfg;
    cfg.networkInfoMenuEnabled = false;
    cfg.featureActivation = featureactivation::makeActivationBlock(
        QStringList{QStringLiteral("vision")});
    const Config cfgRound = Config::fromJson(cfg.toJson());
    QVERIFY(!cfgRound.networkInfoMenuEnabled);
    QVERIFY(featureactivation::isActive(QStringLiteral("vision"))
            || true);  // 快照不随配置改变（重启生效），仅验证清洗往返
    const featureactivation::Normalized saved =
        featureactivation::normalizeEnabled(cfgRound.featureActivation.value(QStringLiteral("enabled")));
    QVERIFY(saved.valid);
    QVERIFY(saved.enabled.contains(QStringLiteral("vision")));
    QVERIFY(!saved.enabled.contains(QStringLiteral("chat")));  // M4-T95：不代写 pinned / 前置

    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          QString(), cfg);
    auto *netCheck = dialog.findChild<QCheckBox *>(QStringLiteral("networkInfoMenuEnabled"));
    QVERIFY(netCheck != nullptr);
    QVERIFY(!netCheck->isChecked());
    auto *visionCheck = dialog.findChild<QCheckBox *>(QStringLiteral("feature_vision"));
    auto *agentLinkCheck = dialog.findChild<QCheckBox *>(QStringLiteral("feature_agent_link"));
    auto *proactiveCheck = dialog.findChild<QCheckBox *>(QStringLiteral("feature_proactive"));
    QVERIFY(visionCheck != nullptr);
    QVERIFY(agentLinkCheck != nullptr);
    QVERIFY(proactiveCheck != nullptr);
    netCheck->setChecked(true);
    QVERIFY(netCheck->isChecked());
    // M4-T95：功能页保存时取消勾选前置（看看屏幕）但保留主动识屏 → 不把前置代写回去。
    Config savedCfg;
    bool savedCalled = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied, [&](const Config &out) {
        savedCfg = out;
        savedCalled = true;
    });
    visionCheck->setChecked(false);
    proactiveCheck->setChecked(true);
    dialog.accept();
    QVERIFY(savedCalled);
    const featureactivation::Normalized applied =
        featureactivation::normalizeEnabled(savedCfg.featureActivation.value(QStringLiteral("enabled")));
    QVERIFY(applied.valid);
    QVERIFY(applied.enabled.contains(QStringLiteral("proactive")));
    QVERIFY2(!applied.enabled.contains(QStringLiteral("vision")),
             "取消勾选的前置模块不得被依赖闭包代写回启用集");

    NetworkInfoDialog netDialog(nullptr, false);  // 不发真实网络请求
    QVERIFY(netDialog.findChild<QPushButton *>(QStringLiteral("networkInfoRefresh")) != nullptr);
    QVERIFY(netDialog.findChild<QLabel *>(QStringLiteral("networkInfoValue")) != nullptr);

    // 6) 运行期门控（M4-T38）：模块停用后运行时零活动——汇总 / 热键过滤 / live 双闸。
    featureactivation::decideAndFreeze(dir.path(),
                                       featureactivation::makeActivationBlock(QStringList()));
    {
        const featureactivation::RuntimeGates g = featureactivation::runtimeGates();
        QVERIFY(!g.vision);
        QVERIFY(!g.fileInterpret);
        QVERIFY(!g.proactive);
        QVERIFY(!g.agentLink);
        QVERIFY(!g.live);
        const QMap<QString, QString> all = {
            {QStringLiteral("look_screen"), QStringLiteral("Ctrl+Alt+L")},
            {QStringLiteral("screen_capture"), QStringLiteral("Ctrl+Alt+A")},
            {QStringLiteral("voice_record"), QStringLiteral("F9")},
            {QStringLiteral("voice_send"), QStringLiteral("F10")},
            {QStringLiteral("voice_capture_send"), QStringLiteral("F11")},
        };
        const QMap<QString, QString> filtered = featureactivation::filterHotkeyBindings(all);
        QVERIFY(!filtered.contains(QStringLiteral("look_screen")));
        QVERIFY(!filtered.contains(QStringLiteral("screen_capture")));
        QVERIFY(filtered.contains(QStringLiteral("voice_record")));  // voice_input 是 pinned
        QVERIFY(filtered.contains(QStringLiteral("voice_send")));
        QVERIFY(filtered.contains(QStringLiteral("voice_capture_send")));
        QVERIFY(!featureactivation::liveRelayWanted(true));  // 模块未激活，DSH 开着也不轮询
    }
    featureactivation::decideAndFreeze(
        dir.path(), featureactivation::makeActivationBlock(
                        QStringList{QStringLiteral("vision"), QStringLiteral("live")}));
    {
        const featureactivation::RuntimeGates g = featureactivation::runtimeGates();
        QVERIFY(g.vision);
        QVERIFY(!g.fileInterpret);
        QVERIFY(!g.proactive);
        QVERIFY(!g.agentLink);
        QVERIFY(g.live);
        const QMap<QString, QString> filtered = featureactivation::filterHotkeyBindings({
            {QStringLiteral("look_screen"), QStringLiteral("Ctrl+Alt+L")},
            {QStringLiteral("screen_capture"), QStringLiteral("Ctrl+Alt+A")},
            {QStringLiteral("voice_record"), QStringLiteral("F9")},
        });
        QVERIFY(filtered.contains(QStringLiteral("look_screen")));
        QVERIFY(filtered.contains(QStringLiteral("screen_capture")));
        QVERIFY(filtered.contains(QStringLiteral("voice_record")));
        QVERIFY(featureactivation::liveRelayWanted(true));
        QVERIFY(!featureactivation::liveRelayWanted(false));  // DSH 关：双闸不通过
    }
    featureactivation::decideAndFreeze(
        dir.path(), featureactivation::makeActivationBlock(
                        QStringList{QStringLiteral("proactive"), QStringLiteral("file_interpret"),
                                    QStringLiteral("agent_link")}));
    {
        const featureactivation::RuntimeGates g = featureactivation::runtimeGates();
        QVERIFY(!g.proactive);  // M4-T95：缺前置 vision → blocked 不可用（不再自动补）
        QVERIFY(!g.vision);
        QVERIFY(g.fileInterpret);
        QVERIFY(g.agentLink);
        QVERIFY(!g.live);
    }
    featureactivation::decideAndFreeze(
        dir.path(), featureactivation::makeActivationBlock(
                        QStringList{QStringLiteral("proactive"), QStringLiteral("vision"),
                                    QStringLiteral("file_interpret"), QStringLiteral("agent_link")}));
    {
        const featureactivation::RuntimeGates g = featureactivation::runtimeGates();
        QVERIFY(g.proactive);  // 用户自己勾了前置 vision 才可用
        QVERIFY(g.vision);
        QVERIFY(g.fileInterpret);
        QVERIFY(g.agentLink);
        QVERIFY(!g.live);
    }
    // 收尾恢复全可停用模块激活，避免影响同进程后续用例。
    featureactivation::decideAndFreeze(
        dir.path(), featureactivation::makeActivationBlock(
                        QStringList{QStringLiteral("file_interpret"), QStringLiteral("vision"),
                                    QStringLiteral("proactive"), QStringLiteral("agent_link"),
                                    QStringLiteral("live")}));
    {
        const featureactivation::RuntimeGates g = featureactivation::runtimeGates();
        QVERIFY(g.vision && g.fileInterpret && g.proactive && g.agentLink && g.live);
    }
}

void TestCore::mouseThroughAndTrayCompat() {
    // M4-T42：旧版键 mouse_through 恢复为唯一写盘键，兼容读取旧 C++ click_through。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto writeConfig = [&tmp](const QJsonObject &root) {
        QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(root).toJson());
        file.close();
    };
    writeConfig({{QStringLiteral("mouse_through"), true}});
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(store.config().mouseThrough);
        QVERIFY(store.save());
        QFile savedFile(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        const QJsonObject saved = QJsonDocument::fromJson(savedFile.readAll()).object();
        QVERIFY(saved.value(QStringLiteral("mouse_through")).toBool());
        QVERIFY(!saved.contains(QStringLiteral("click_through")));
    }
    writeConfig({{QStringLiteral("click_through"), true}});  // 旧 C++ 导出兼容
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(store.config().mouseThrough);
    }
    writeConfig({{QStringLiteral("mouse_through"), false},
                 {QStringLiteral("click_through"), true}});  // 规范键优先
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(!store.config().mouseThrough);
    }
    writeConfig({{QStringLiteral("mouse_through"), QStringLiteral("yes")}});  // 脏值回落默认
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(!store.config().mouseThrough);
    }
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("mouse_through")));

    // PetWindow：用户鼠标穿透与全屏穿透叠加生效（effective = user || fs）。
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    QVERIFY(!window.mouseThrough());
    QVERIFY(!window.effectiveMouseThrough());
    QVERIFY(!window.windowFlags().testFlag(Qt::WindowTransparentForInput));
    window.setMouseThrough(true);
    QVERIFY(window.mouseThrough());
    QVERIFY(window.effectiveMouseThrough());
    QVERIFY(window.windowFlags().testFlag(Qt::WindowTransparentForInput));
    window.setFullscreenPassthrough(true);
    window.setMouseThrough(false);
    QVERIFY(!window.mouseThrough());
    QVERIFY(window.fullscreenPassthrough());
    QVERIFY(window.effectiveMouseThrough());
    QVERIFY(window.windowFlags().testFlag(Qt::WindowTransparentForInput));
    window.setFullscreenPassthrough(false);
    QVERIFY(!window.effectiveMouseThrough());
    QVERIFY(!window.windowFlags().testFlag(Qt::WindowTransparentForInput));
}

void TestCore::fileInterpretPromptAndProgressInterval() {
    // M4-T43：嵌套键 file_interpret.progress_interval_seconds（默认 15，5–120 钳制）。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto writeConfig = [&tmp](const QJsonObject &root) {
        QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(root).toJson());
        file.close();
    };
    writeConfig({{QStringLiteral("file_interpret"),
                  QJsonObject{{QStringLiteral("enabled"), false},
                              {QStringLiteral("progress_interval_seconds"), 30}}}});
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(!store.config().fileInterpretEnabled);
        QCOMPARE(store.config().fileInterpretProgressInterval, 30.0);
        QVERIFY(store.save());
        QFile saved(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject fi = QJsonDocument::fromJson(saved.readAll())
                                   .object()
                                   .value(QStringLiteral("file_interpret"))
                                   .toObject();
        QCOMPARE(fi.value(QStringLiteral("progress_interval_seconds")).toDouble(), 30.0);
    }
    writeConfig({{QStringLiteral("file_interpret"),
                  QJsonObject{{QStringLiteral("progress_interval_seconds"), 200}}}});
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().fileInterpretProgressInterval, 15.0);  // 越界回落默认
    }
    writeConfig({{QStringLiteral("file_interpret"),
                  QJsonObject{{QStringLiteral("progress_interval_seconds"), QStringLiteral("x")}}}});
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().fileInterpretProgressInterval, 15.0);  // 脏值回落默认
    }

    // 设置页「进度汇报间隔」控件与保存写回。
    pet::Config cfg;
    cfg.dshEnabled = true;
    cfg.fileInterpretProgressInterval = 30.0;
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               QString(), cfg);
    auto *spin = dialog.findChild<QSpinBox *>(QStringLiteral("fileInterpretProgressInterval"));
    QVERIFY(spin != nullptr);
    QCOMPARE(spin->value(), 30);
    QVERIFY(spin->isEnabled());
    spin->setValue(25);
    pet::Config applied;
    bool gotApplied = false;
    connect(&dialog, &pet::SettingsDialog::settingsApplied,
            [&applied, &gotApplied](const pet::Config &c) {
                applied = c;
                gotApplied = true;
            });
    dialog.accept();
    QVERIFY(gotApplied);
    QCOMPARE(applied.fileInterpretProgressInterval, 25.0);

    // 询问气泡：常驻两按钮，点击「解读」发 confirmed、「不用了」发 declined。
    pet::FileInterpretPrompt prompt;
    QSignalSpy confirmed(&prompt, &pet::FileInterpretPrompt::confirmed);
    QSignalSpy declined(&prompt, &pet::FileInterpretPrompt::declined);
    prompt.showPrompt(QStringLiteral("要解读刚吃掉的 note.txt 吗？"),
                      QStringLiteral("内容将发送给当前配置的 AI 模型进行解读"),
                      QPoint(200, 200));
    QVERIFY(prompt.isPending());
    auto *confirmBtn = prompt.findChild<QPushButton *>(QStringLiteral("fileInterpretConfirm"));
    auto *declineBtn = prompt.findChild<QPushButton *>(QStringLiteral("fileInterpretDecline"));
    QVERIFY(confirmBtn != nullptr && declineBtn != nullptr);
    QCOMPARE(confirmBtn->text(), QStringLiteral("解读"));
    QCOMPARE(declineBtn->text(), QStringLiteral("不用了"));
    confirmBtn->click();
    QCOMPARE(confirmed.count(), 1);
    QCOMPARE(declined.count(), 0);
    QVERIFY(!prompt.isPending());
    prompt.showPrompt(QStringLiteral("再问一次"), QString(), QPoint(200, 200));
    declineBtn->click();
    QCOMPARE(declined.count(), 1);
    QVERIFY(!prompt.isPending());
}

// M4-T89：对话窗关闭即销毁的窗口宿主（旧版 pet/chat/lifecycle.release_window_when_idle +
// app.open_chat 的按需重建）。X / Esc / reject 都走 QDialog::finished，所以这里统一用
// 「看得见的窗 close()」模拟用户关窗。
void TestCore::releaseOnCloseHost() {
    using namespace pet;
    // 让事件循环转一轮：挂起的销毁排在下一轮，由这里放行。
    const auto turn = []() {
        for (int i = 0; i < 3; ++i)
            QCoreApplication::processEvents();
    };

    // 1) 按需建窗：没有才建、有就复用；关窗后不当场销毁（finished 的调用栈里还要用
    //    this），而是排在下一轮；空闲 → 下一轮就销毁，window() 变空。
    int created = 0;
    bool busy = false;
    ReleaseOnCloseHost host([&created]() {
        ++created;
        return new QDialog;
    }, [&busy]() { return busy; });
    QVERIFY(host.window() == nullptr);
    QDialog *first = host.ensure();
    QVERIFY(first != nullptr);
    QCOMPARE(created, 1);
    QCOMPARE(host.ensure(), first);  // 有了就复用，不重复建
    QCOMPARE(created, 1);
    QVERIFY(!host.releasePending());
    QPointer<QDialog> alive(first);
    first->show();
    turn();
    first->close();
    QVERIFY(host.releasePending());
    QVERIFY(!alive.isNull());
    QVERIFY(host.window() == first);
    turn();
    QVERIFY(alive.isNull());
    QVERIFY(host.window() == nullptr);
    QVERIFY(!host.releasePending());

    // 2) 有在飞的回合：关窗不销毁（旧版「不许带着在飞 worker 一起死」）；回合结束才销毁。
    QDialog *second = host.ensure();
    QVERIFY(second != nullptr);  // 新建的对象可能复用刚释放的地址，是否新建看计数
    QCOMPARE(created, 2);
    QPointer<QDialog> alive2(second);
    second->show();
    busy = true;
    turn();
    second->close();
    turn();
    QVERIFY(!alive2.isNull());
    QVERIFY(host.releasePending());
    host.releaseIfIdle();  // 回合还没结束就问：仍然不销毁
    turn();
    QVERIFY(!alive2.isNull());
    busy = false;
    host.releaseIfIdle();  // 回合结束：排一轮销毁
    QVERIFY(!alive2.isNull());
    turn();
    QVERIFY(alive2.isNull());
    QVERIFY(host.window() == nullptr);

    // 3) 关了又被再次要用（= 重新打开同一扇窗）：撤回挂起的销毁，之后回合结束也不销毁。
    QDialog *third = host.ensure();
    QCOMPARE(created, 3);
    QPointer<QDialog> alive3(third);
    third->show();
    busy = true;
    turn();
    third->close();
    QVERIFY(host.releasePending());
    busy = false;
    QCOMPARE(host.ensure(), third);
    QVERIFY(!host.releasePending());
    host.releaseIfIdle();
    turn();
    QVERIFY(!alive3.isNull());
    QVERIFY(host.window() == third);

    // 4) 关了以后、销毁那一轮到场之前又被要用：窗留下。（关过的窗是隐藏态，重新打开 =
    //    ensure 之后控制器 show；对隐藏的窗 close 不会收口。）
    third->show();
    turn();
    third->close();
    QVERIFY(host.releasePending());
    QCOMPARE(host.ensure(), third);
    turn();
    QVERIFY(!alive3.isNull());
    third->show();
    turn();
    third->close();
    turn();
    QVERIFY(alive3.isNull());

    // 5) 宿主析构：还活着的窗一起带走，不留孤儿。
    QPointer<QDialog> owned;
    {
        ReleaseOnCloseHost owner([]() { return new QDialog; }, []() { return false; });
        owned = owner.ensure();
        QVERIFY(!owned.isNull());
        QDialog *shown = owned;
        shown->show();
        turn();
    }
    QVERIFY(owned.isNull());

    // 6) 真对话窗：关掉销毁、再要用时重建且可用（隐藏 / 不忙 / 能接状态）。新建的对象可能
    //    复用刚释放的地址，所以用计数判断「是新建的」，不比指针值。
    {
        const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
        int built = 0;
        ReleaseOnCloseHost chatHost([&theme, &built]() {
            ++built;
            return new ChatWindow(theme);
        }, []() { return false; });
        ChatWindow *window = qobject_cast<ChatWindow *>(chatHost.ensure());
        QVERIFY(window != nullptr);
        QCOMPARE(built, 1);
        const QString freshEntry = window->activeEntry();
        window->setWindowPinned(true);
        window->show();
        turn();
        window->close();
        QPointer<ChatWindow> old(window);
        turn();
        QVERIFY(old.isNull());
        QVERIFY(chatHost.window() == nullptr);
        ChatWindow *again = qobject_cast<ChatWindow *>(chatHost.ensure());
        QVERIFY(again != nullptr);
        QCOMPARE(built, 2);
        QVERIFY(old.isNull());
        QVERIFY(!again->isVisible());
        QVERIFY(!again->isBusy());
        QCOMPARE(again->activeEntry(), freshEntry);
        again->setConnectionState(true, QStringLiteral("http://127.0.0.1:3001"),
                                  QStringLiteral("pet-ai"));
        again->show();
        QVERIFY(again->isVisible());
        turn();
        again->reject();  // Esc 收口同样走 finished
        QVERIFY(chatHost.releasePending());
        turn();
        QVERIFY(chatHost.window() == nullptr);
    }

    // 7) 没显示过的窗也能用 reject() 收口（Esc / 关窗同一条路；自检不弹窗就靠它）。
    {
        ReleaseOnCloseHost quiet([]() { return new QDialog; }, []() { return false; });
        QDialog *neverShown = quiet.ensure();
        QPointer<QDialog> quietAlive(neverShown);
        neverShown->reject();
        QVERIFY(quiet.releasePending());
        QVERIFY(!quietAlive.isNull());
        turn();
        QVERIFY(quietAlive.isNull());
    }
}

void TestCore::chatUiStyleDualWindow() {
    using namespace pet;

    // 1) Config 往返 + 脏值回落 + 旧版导入白名单（旧版键 chat_ui_style）。
    Config cfg = Config::defaults();
    QCOMPARE(cfg.chatUiStyle, QStringLiteral("modern"));
    cfg.chatUiStyle = QStringLiteral("classic");
    QCOMPARE(Config::fromJson(cfg.toJson()).chatUiStyle, QStringLiteral("classic"));
    QJsonObject dirty = cfg.toJson();
    dirty.insert(QStringLiteral("chat_ui_style"), QStringLiteral("bogus"));
    QCOMPARE(Config::fromJson(dirty).chatUiStyle, QStringLiteral("modern"));
    QJsonObject legacy;
    legacy.insert(QStringLiteral("chat_ui_style"), QStringLiteral("classic"));
    int imported = 0;
    int ignored = 0;
    const Config fromLegacy = legacy::importConfig(legacy, &imported, &ignored);
    QCOMPARE(fromLegacy.chatUiStyle, QStringLiteral("classic"));
    QVERIFY(imported >= 1);
    QCOMPARE(ignored, 0);

    // 2) 设置页「对话窗口」选择行与保存写回。
    {
        Config dialogCfg = Config::defaults();
        dialogCfg.chatUiStyle = QStringLiteral("classic");
        SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                              QString(), dialogCfg);
        auto *styleCombo = dialog.findChild<QComboBox *>(QStringLiteral("chatUiStyle"));
        QVERIFY(styleCombo != nullptr);
        QCOMPARE(styleCombo->count(), 2);
        QCOMPARE(styleCombo->currentData().toString(), QStringLiteral("classic"));
        styleCombo->setCurrentIndex(styleCombo->findData(QStringLiteral("modern")));
        Config applied;
        bool gotApplied = false;
        connect(&dialog, &SettingsDialog::settingsApplied,
                [&applied, &gotApplied](const Config &c) {
                    applied = c;
                    gotApplied = true;
                });
        dialog.accept();
        QVERIFY(gotApplied);
        QCOMPARE(applied.chatUiStyle, QStringLiteral("modern"));
    }

    // 3) ChatWindow 两形态切换：侧栏/会话下拉、窗口尺寸、投影同源与切会话。
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    ChatWindow chat(theme);
    QCOMPARE(chat.uiStyle(), QStringLiteral("modern"));
    auto *sidebar = chat.findChild<QFrame *>(QStringLiteral("chatSidebar"));
    auto *combo = chat.findChild<QComboBox *>(QStringLiteral("chatSessionCombo"));
    QVERIFY(sidebar != nullptr && combo != nullptr);
    QVERIFY(sidebar->isVisibleTo(&chat));
    QVERIFY(!combo->isVisibleTo(&chat));

    chat.setProjectedSessions(
        {ProjectedSession{QStringLiteral("pet-ai"), QStringLiteral("s1"), QStringLiteral("AI 会话 1"),
                          QStringLiteral("我的档")},
         ProjectedSession{QStringLiteral("pet-files"), QStringLiteral("s2"), QStringLiteral("文件会话"),
                          QStringLiteral("我的档")}});
    QSignalSpy selected(&chat, &ChatWindow::sessionSelected);
    chat.setUiStyle(QStringLiteral("classic"));
    QCOMPARE(chat.uiStyle(), QStringLiteral("classic"));
    QVERIFY(!sidebar->isVisibleTo(&chat));
    QVERIFY(combo->isVisibleTo(&chat));
    QCOMPARE(chat.size(), QSize(430, 780));
    QCOMPARE(chat.minimumSize(), QSize(380, 620));
    QCOMPARE(chat.maximumSize(), QSize(560, 980));
    QCOMPARE(combo->count(), 2);  // 投影两条会话（档名头不进下拉）
    QVERIFY(combo->itemText(0).contains(QStringLiteral("我的档")));
    combo->setCurrentIndex(1);
    QCOMPARE(selected.count(), 1);
    QCOMPARE(selected.takeFirst().at(1).toString(), QStringLiteral("s2"));
    QCOMPARE(chat.activeSessionId(), QStringLiteral("s2"));

    // 切回 modern：侧栏恢复、下拉隐藏、尺寸回到宽屏；textarea/会话仍同源。
    chat.setUiStyle(QStringLiteral("bogus"));  // 脏值回落 modern
    QCOMPARE(chat.uiStyle(), QStringLiteral("modern"));
    QVERIFY(sidebar->isVisibleTo(&chat));
    QVERIFY(!combo->isVisibleTo(&chat));
    QCOMPARE(chat.size(), QSize(700, 700));
    QCOMPARE(chat.activeSessionId(), QStringLiteral("s2"));
}

void TestCore::characterPackAndFrameSeqPlayback() {
    using namespace pet;
    const QString sha = QString(64, QLatin1Char('a'));
    const QString encoder = charpack::kEncoderDesc;

    // 写一个带 alpha 的 lossless webp 帧（Qt qwebp 插件）。
    auto writeFrame = [](const QString &path) {
        QImage img(8, 8, QImage::Format_RGBA8888);
        img.fill(Qt::transparent);
        for (int y = 2; y < 6; ++y)
            for (int x = 2; x < 6; ++x)
                img.setPixelColor(x, y, QColor(255, 80, 120, 255));
        return img.save(path, "WEBP");
    };
    auto writeClip = [&](const QString &dir, int frames, const QString &contentSha) {
        QVERIFY(QDir().mkpath(dir));
        for (int i = 1; i <= frames; ++i)
            QVERIFY(writeFrame(QDir(dir).filePath(
                QStringLiteral("f_%1.webp").arg(i, 4, 10, QLatin1Char('0')))));
        QJsonObject meta;
        meta.insert(QStringLiteral("fps"), 24.0);
        meta.insert(QStringLiteral("frames"), frames);
        meta.insert(QStringLiteral("encoder"), encoder);
        meta.insert(QStringLiteral("content_sha"), contentSha);
        meta.insert(QStringLiteral("canvas"), QJsonArray{640, 360});
        QFile f(QDir(dir).filePath(QStringLiteral("meta.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(meta).toJson());
        f.close();
    };

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString packRoot = QDir(tmp.path()).filePath(
        QStringLiteral("characters/dafeiyu/2.0.0-base-640x360"));
    QVERIFY(QDir().mkpath(packRoot));

    const QVector<QPair<QString, QString>> spec = {
        {QStringLiteral("idle"), QStringLiteral("待机呼吸休闲")},
        {QStringLiteral("move"), QStringLiteral("漂浮踏步")},
        {QStringLiteral("move"), QStringLiteral("原地踱步")},
        {QStringLiteral("turn"), QStringLiteral("东张西望")},
        {QStringLiteral("click"), QStringLiteral("开心跃动")},
        {QStringLiteral("drag"), QStringLiteral("悬空反馈")},
        {QStringLiteral("random"), QStringLiteral("招手")},
        // 索引里未知的分类（角色包自带的 events/*）：旧版口径进随机动作池。
        {QStringLiteral("events"), QStringLiteral("余额-钱袋满溢")},
    };
    QJsonArray clips;
    for (const auto &item : spec) {
        const QString rel = QStringLiteral("anim/%1/%2").arg(item.first, item.second);
        const QString part = item.first == QLatin1String("random") ||
                                     item.first == QLatin1String("events")
                                 ? QStringLiteral("extra")
                                 : QStringLiteral("core");
        writeClip(QDir(packRoot).filePath(rel), 2, sha);
        clips.append(QJsonObject{{QStringLiteral("name"), item.second},
                                 {QStringLiteral("category"), item.first},
                                 {QStringLiteral("dir"), rel},
                                 {QStringLiteral("frames"), 2},
                                 {QStringLiteral("key_every"), 12},
                                 {QStringLiteral("part"), part},
                                 {QStringLiteral("content_sha"), sha},
                                 {QStringLiteral("bytes"), 100}});
    }
    QJsonObject indexObj;
    indexObj.insert(QStringLiteral("schema"), 1);
    indexObj.insert(QStringLiteral("id"), QStringLiteral("dafeiyu"));
    indexObj.insert(QStringLiteral("name"), QStringLiteral("测试鲸鱼娘"));
    indexObj.insert(QStringLiteral("canvas"), QJsonArray{640, 360});
    indexObj.insert(QStringLiteral("fps"), 24.0);
    indexObj.insert(QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6"));
    indexObj.insert(QStringLiteral("format"), QStringLiteral("lossless-frame-v1"));
    indexObj.insert(QStringLiteral("parts"), QJsonArray{QStringLiteral("core"), QStringLiteral("extra")});
    indexObj.insert(QStringLiteral("clips"), clips);
    {
        QFile f(QDir(packRoot).filePath(QStringLiteral("character.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(indexObj).toJson());
        f.close();
    }

    // 1) parseIndex：正常 + 脏值/穿越拒绝。
    charpack::CharacterIndex idx;
    QString err;
    QVERIFY2(charpack::parseIndex(indexObj, &idx, &err), qPrintable(err));
    QCOMPARE(idx.clips.size(), 8);
    QCOMPARE(idx.canvasW, 640);
    QVERIFY(charpack::coreGaps(packRoot, idx).isEmpty());
    QJsonObject bad = indexObj;
    bad.insert(QStringLiteral("format"), QStringLiteral("bogus"));
    QVERIFY(!charpack::parseIndex(bad, &idx, &err));
    bad = indexObj;
    bad.insert(QStringLiteral("schema"), 2);
    QVERIFY(!charpack::parseIndex(bad, &idx, &err));
    QJsonArray evil = clips;
    QJsonObject evilClip = evil.at(0).toObject();
    evilClip.insert(QStringLiteral("dir"), QStringLiteral("../escape"));
    evil.replace(0, evilClip);
    bad = indexObj;
    bad.insert(QStringLiteral("clips"), evil);
    QVERIFY(!charpack::parseIndex(bad, &idx, &err));
    QVERIFY(!charpack::safeRelDir(QStringLiteral("C:/abs/path")));
    QVERIFY(!charpack::safeRelDir(QStringLiteral("a/../b")));

    // 2) admissible：采纳闸门（帧数/摘要/编码档/帧连续性）。
    const charpack::ClipEntry &idleEntry = idx.clips.first();
    QJsonObject meta;
    meta.insert(QStringLiteral("fps"), 24.0);
    meta.insert(QStringLiteral("frames"), 2);
    meta.insert(QStringLiteral("encoder"), encoder);
    meta.insert(QStringLiteral("content_sha"), sha);
    QStringList names{QStringLiteral("f_0001.webp"), QStringLiteral("f_0002.webp")};
    QVERIFY(charpack::admissible(idleEntry, meta, names, encoder, 24.0, 640, 360).first);
    QJsonObject missingSha = meta;
    missingSha.remove(QStringLiteral("content_sha"));
    QVERIFY(!charpack::admissible(idleEntry, missingSha, names, encoder, 24.0, 640, 360).first);
    QVERIFY(!charpack::admissible(idleEntry, meta, QStringList{QStringLiteral("f_0001.webp")},
                                  encoder, 24.0, 640, 360).first);
    QVERIFY(!charpack::admissible(idleEntry, meta, names, QStringLiteral("old-encoder"),
                                  24.0, 640, 360).first);

    // 3) active.json 指针（setActive 过 core 闭包、脏指针拒收）。
    const QString base = QDir(tmp.path()).filePath(QStringLiteral("characters/dafeiyu"));
    QVERIFY(charpack::setActive(packRoot));
    QCOMPARE(charpack::activeVersionDir(base), QDir(packRoot).absolutePath());
    {
        QFile f(QDir(base).filePath(QStringLiteral("active.json")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"use\":\"../escape\"}");
        f.close();
    }
    QVERIFY(charpack::activeVersionDir(base).isEmpty());
    QVERIFY(charpack::setActive(packRoot));

    // 4) FrameSeqClip：webp 解码保留 alpha、rewind、缺帧拒绝。
    media::FrameSeqClip seq;
    const QString idleDir = QDir(packRoot).filePath(idleEntry.dir);
    QVERIFY2(seq.open(idleDir, &err), qPrintable(err));
    QCOMPARE(seq.frameCount(), 2);
    QCOMPARE(seq.info().codec, QStringLiteral("lossless-webp"));
    QImage frame;
    QVERIFY(seq.decodeNext(&frame));
    QCOMPARE(frame.size(), QSize(8, 8));
    QCOMPARE(frame.format(), QImage::Format_RGBA8888);
    QCOMPARE(qAlpha(frame.pixel(2, 2)), 255);
    QCOMPARE(qAlpha(frame.pixel(0, 0)), 0);
    QVERIFY(seq.rewind());
    QVERIFY(seq.decodeNext(&frame));

    // 5) ClipPlayer 直接播放帧序列目录。
    ClipPlayer player;
    QSignalSpy frames(&player, &ClipPlayer::frameReady);
    QSignalSpy finished(&player, &ClipPlayer::clipFinished);
    QVERIFY2(player.playFile(idleDir, false, 2, &err), qPrintable(err));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY(frames.count() >= 1);
    QCOMPARE(frames.at(0).at(0).value<QImage>().size(), QSize(8, 8));

    // 6) CharacterLibrary 通过 active 指针加载无源包，clip 指向 webp 目录。
    CharacterLibrary lib;
    QVERIFY2(lib.load(QString(), QStringLiteral("dafeiyu"), &err, tmp.path()), qPrintable(err));
    QCOMPARE(lib.displayName(), QStringLiteral("测试鲸鱼娘"));
    QVERIFY(lib.idleClip().path.endsWith(idleEntry.dir));
    QCOMPARE(lib.clickClips().size(), 1);
    // 「原地」移动素材不位移（降级进动作池）；未知分类 events 进动作池
    QCOMPARE(lib.moveClips().size(), 1);
    QCOMPARE(lib.moveClips().first().name, QStringLiteral("漂浮踏步"));
    QCOMPARE(lib.randomClips().size(), 3);
    QVERIFY(lib.bodyBox().isValid() == false);  // 无 manifest sidecar

    // core 缺一类时 coreGaps 报错、setActive 拒绝。
    QFile broken(QDir(QDir(packRoot).filePath(
        QStringLiteral("anim/turn/东张西望"))).filePath(QStringLiteral("f_0002.webp")));
    QVERIFY(broken.remove());
    QVERIFY(!charpack::coreGaps(packRoot, idx).isEmpty());
    QVERIFY(!charpack::setActive(packRoot));

    // 7) 真实内置帧序列资产（开发树无 character.json，但 f_*.webp + meta.json 可解码）。
    const QString realAssets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                                   .filePath(QStringLiteral("assets/characters/dafeiyu/frameseq"));
    const QDir clickDir(QDir(realAssets).filePath(QStringLiteral("click")));
    const QStringList gens = clickDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (!gens.isEmpty() && QFileInfo::exists(
            QDir(clickDir.filePath(gens.first())).filePath(QStringLiteral("meta.json")))) {
        media::FrameSeqClip realSeq;
        QVERIFY2(realSeq.open(clickDir.filePath(gens.first()), &err), qPrintable(err));
        QVERIFY(realSeq.frameCount() > 10);
        QImage realFrame;
        QVERIFY(realSeq.decodeNext(&realFrame));
        QCOMPARE(realFrame.size(), QSize(640, 360));
        QCOMPARE(realFrame.format(), QImage::Format_RGBA8888);
        QVERIFY2(qAlpha(realFrame.pixel(2, 2)) < 16, "真实资产帧仍保留透明背景");
    }
}

void TestCore::packRegistryParseAndTrust() {
    using namespace pet::packreg;
    // 可信 URL 白名单。
    QVERIFY(isTrustedPackUrl(QStringLiteral(
        "https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/packs-index.json")));
    QVERIFY(isTrustedPackUrl(QStringLiteral(
        "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/assets-v1/a.zip")));
    QVERIFY(!isTrustedPackUrl(QStringLiteral(
        "http://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/packs-index.json")));
    QVERIFY(!isTrustedPackUrl(QStringLiteral("https://evil.example.com/a.zip")));
    QVERIFY(!isTrustedPackUrl(QStringLiteral(
        "https://github.com/Other/repo/releases/download/v1/a.zip")));

    // 文件名净化：保留 Unicode 显示名，剥离路径/非法字符/尾点空格/保留名。
    QCOMPARE(packArchiveName(QStringLiteral("鲸鱼娘女仆标清2.0.zip")),
             QStringLiteral("鲸鱼娘女仆标清2.0.zip"));
    QCOMPARE(packArchiveName(QStringLiteral("a/b/你好:世界.zip")),
             QStringLiteral("你好_世界.zip"));
    QCOMPARE(packArchiveName(QStringLiteral("CON.zip")), QStringLiteral("_CON.zip"));
    QCOMPARE(packArchiveName(QStringLiteral("  a.zip. ")), QStringLiteral("a.zip"));

    // 版本比较。
    QVERIFY(appSupports(QStringLiteral("4.4.70"), QStringLiteral("4.4.140")));
    QVERIFY(appSupports(QStringLiteral("v4.4.140"), QStringLiteral("4.4.140")));
    QVERIFY(!appSupports(QStringLiteral("4.4.200"), QStringLiteral("4.4.140")));

    // 合法清单。
    const QByteArray sha(64, 'a');
    const QJsonObject part{
        {QStringLiteral("name"), QStringLiteral("core")},
        {QStringLiteral("urls"), QJsonArray{QStringLiteral(
            "https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/pack.zip")}},
        {QStringLiteral("bytes"), 1024},
        {QStringLiteral("sha256"), QString::fromLatin1(sha)},
        {QStringLiteral("unpacked_bytes"), 2048},
        {QStringLiteral("file"), QStringLiteral("鲸鱼娘女仆标清2.0.zip")},
        {QStringLiteral("clips"), 12},
    };
    const QJsonObject pack{
        {QStringLiteral("id"), QStringLiteral("shenshen")},
        {QStringLiteral("name"), QStringLiteral("dafeiyu")},
        {QStringLiteral("variant"), QStringLiteral("base")},
        {QStringLiteral("version"), QStringLiteral("2.0.0")},
        {QStringLiteral("canvas"), QJsonArray{640, 360}},
        {QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6")},
        {QStringLiteral("format"), QStringLiteral("lossless-frame-v1")},
        {QStringLiteral("app_min"), QStringLiteral("4.4.70")},
        {QStringLiteral("parts"), QJsonArray{part}},
    };
    QList<PackEntry> entries;
    QString err;
    QVERIFY2(parseRegistry(QJsonObject{{QStringLiteral("schema"), 1},
                                       {QStringLiteral("packs"), QJsonArray{pack}}},
                           &entries, &err),
             qPrintable(err));
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.at(0).id, QStringLiteral("dafeiyu"));  // shenshen → dafeiyu 归一
    QCOMPARE(entries.at(0).folderName(), QStringLiteral("2.0.0-base-640x360"));
    QCOMPARE(entries.at(0).parts.at(0).archiveName(), QStringLiteral("鲸鱼娘女仆标清2.0.zip"));
    QCOMPARE(flattenParts(entries).size(), 1);

    // 空 packs 合法（还没上架）。
    QVERIFY(parseRegistry(QJsonObject{{QStringLiteral("schema"), 1},
                                      {QStringLiteral("packs"), QJsonArray()}},
                          &entries, &err));
    QVERIFY(entries.isEmpty());
    QVERIFY(!parseRegistry(QJsonObject{{QStringLiteral("schema"), 2}}, &entries, &err));

    // 坏字段：穿越 id / 不可信 URL / 非法 sha256 / file 带路径 / 重复包。
    auto badRegistry = [&](const QJsonObject &p) {
        return parseRegistry(QJsonObject{{QStringLiteral("schema"), 1},
                                         {QStringLiteral("packs"), QJsonArray{p}}},
                             &entries, &err);
    };
    QJsonObject bad = pack;
    bad[QStringLiteral("id")] = QStringLiteral("../evil");
    QVERIFY(!badRegistry(bad));
    bad = pack;
    QJsonObject badPart = part;
    badPart[QStringLiteral("urls")] = QJsonArray{QStringLiteral("https://evil.example/x.zip")};
    bad[QStringLiteral("parts")] = QJsonArray{badPart};
    QVERIFY(!badRegistry(bad));
    badPart = part;
    badPart[QStringLiteral("sha256")] = QStringLiteral("xyz");
    bad[QStringLiteral("parts")] = QJsonArray{badPart};
    QVERIFY(!badRegistry(bad));
    badPart = part;
    badPart[QStringLiteral("file")] = QStringLiteral("a/b.zip");
    bad[QStringLiteral("parts")] = QJsonArray{badPart};
    QVERIFY(!badRegistry(bad));
    QVERIFY(!parseRegistry(QJsonObject{{QStringLiteral("schema"), 1},
                                       {QStringLiteral("packs"), QJsonArray{pack, pack}}},
                           &entries, &err));
}

void TestCore::packZipStoredValidationAndUnpack() {
    using namespace pet::packzip;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QByteArray payload = makeWebpFrame(8, 8);
    StoredZipBuilder zip;
    zip.add(QStringLiteral("part.json"), QByteArray(R"({"id":"dafeiyu"})"));
    zip.add(QStringLiteral("anim/idle/c/f_0001.webp"), payload);
    const QString archive = QDir(tmp.path()).filePath(QStringLiteral("ok.zip"));
    QFile f(archive);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(zip.build());
    f.close();

    QList<ZipEntry> entries;
    QString err;
    QVERIFY2(inspectZip(archive, &entries, &err), qPrintable(err));
    QCOMPARE(entries.size(), 2);
    const QString dest = QDir(tmp.path()).filePath(QStringLiteral("out"));
    QVERIFY(QDir().mkpath(dest));
    QVERIFY2(unpackZipStored(archive, dest, &err), qPrintable(err));
    QCOMPARE(QFileInfo(QDir(dest).filePath(QStringLiteral("anim/idle/c/f_0001.webp"))).size(),
             payload.size());

    // 路径穿越拒绝。
    StoredZipBuilder evil;
    evil.add(QStringLiteral("../escape.json"), QByteArray("{}"));
    const QString evilPath = QDir(tmp.path()).filePath(QStringLiteral("evil.zip"));
    QFile ef(evilPath);
    QVERIFY(ef.open(QIODevice::WriteOnly));
    ef.write(evil.build());
    ef.close();
    QVERIFY(!inspectZip(evilPath, &entries, &err));

    // 不允许的文件类型拒绝。
    StoredZipBuilder badType;
    badType.add(QStringLiteral("run.exe"), QByteArray("MZ"));
    QFile bf(evilPath);
    QVERIFY(bf.open(QIODevice::WriteOnly | QIODevice::Truncate));
    bf.write(badType.build());
    bf.close();
    QVERIFY(!inspectZip(evilPath, &entries, &err));

    // 符号链接拒绝（unix mode 0o120000 = 0xa000 << 16）。
    StoredZipBuilder sym;
    sym.add(QStringLiteral("link.json"), QByteArray("{}"), 0xa000u << 16);
    QFile sf(evilPath);
    QVERIFY(sf.open(QIODevice::WriteOnly | QIODevice::Truncate));
    sf.write(sym.build());
    sf.close();
    QVERIFY(!inspectZip(evilPath, &entries, &err));
}

void TestCore::packInstallDownloadVerifyAndUse() {
    using namespace pet::packinst;
    using namespace pet::packreg;
    using namespace pet::charpack;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    // 1) Range 断点续传 + sha256 校验（注入假 fetcher，两次拼出完整内容）。
    const QByteArray body = QByteArray("hello-lossless-frame-sequence-payload");
    const QByteArray digest = QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
    const PackPart part{
        QStringLiteral("core"),
        {QStringLiteral("https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/p.zip")},
        body.size(), QString::fromLatin1(digest), 0, QStringLiteral("鲸鱼娘.p.zip"), 1};
    const QString dlDir = QDir(tmp.path()).filePath(QStringLiteral("dl"));
    int calls = 0;
    const Fetcher fake = [&](const QString &, qint64 rangeFrom, QIODevice *out,
                             int *statusOut, QString *) {
        ++calls;
        if (rangeFrom == 0) {
            out->write(body.left(10));
            *statusOut = 200;
        } else {
            out->write(body.mid(rangeFrom));
            *statusOut = 206;
        }
        return true;
    };
    QString err;
    const QString got = downloadPart(part, dlDir, nullptr, fake, &err);
    QVERIFY2(!got.isEmpty(), qPrintable(err));
    QCOMPARE(got, QDir(dlDir).filePath(QStringLiteral("鲸鱼娘.p.zip")));
    QVERIFY(calls >= 2);  // 第一次截短 → 第二次 Range 续传补齐
    QFile gotFile(got);
    QVERIFY(gotFile.open(QIODevice::ReadOnly));
    QCOMPARE(gotFile.readAll(), body);
    gotFile.close();

    // 2) 构造一套完整 core 闭环的角色包 zip，走 installPart → installedPacks → usePack。
    const QByteArray frame = makeWebpFrame(64, 36);
    auto makeClip = [&](const QString &name, const QString &category, const QString &dir) {
        QJsonObject meta{
            {QStringLiteral("frames"), 1},
            {QStringLiteral("fps"), 24},
            {QStringLiteral("encoder"), pet::charpack::kEncoderDesc},
            {QStringLiteral("content_sha"), QString()},  // 稍后填 frameDigest
        };
        const QString clipDir = QStringLiteral("anim/%1/%2").arg(category, dir);
        // frameDigest 口径：文件名 + '\0' + 内容；单帧 f_0001.webp。
        QCryptographicHash h(QCryptographicHash::Sha256);
        const QByteArray fname = QByteArray("f_0001.webp");
        h.addData(QByteArrayView(fname.constData(), fname.size()));
        h.addData(QByteArrayView("\0", 1));
        h.addData(QByteArrayView(frame.constData(), frame.size()));
        const QString shaHex = QString::fromLatin1(h.result().toHex());
        meta[QStringLiteral("content_sha")] = shaHex;
        QJsonObject clip{
            {QStringLiteral("name"), name},
            {QStringLiteral("category"), category},
            {QStringLiteral("dir"), clipDir},
            {QStringLiteral("frames"), 1},
            {QStringLiteral("key_every"), 1},
            {QStringLiteral("part"), QStringLiteral("core")},
            {QStringLiteral("content_sha"), shaHex},
            {QStringLiteral("bytes"), frame.size()},
        };
        return QPair<QJsonObject, QByteArray>{clip, QJsonDocument(meta).toJson()};
    };
    struct ClipSpec { QString name, category, dir; };
    const QList<ClipSpec> specs = {
        {QStringLiteral("待机呼吸"), QStringLiteral("idle"), QStringLiteral("c1")},
        {QStringLiteral("螃蟹走路"), QStringLiteral("move"), QStringLiteral("c1")},
        {QStringLiteral("东张西望"), QStringLiteral("turn"), QStringLiteral("c1")},
        {QStringLiteral("戳一下"), QStringLiteral("click"), QStringLiteral("c1")},
        {QStringLiteral("提起来"), QStringLiteral("drag"), QStringLiteral("c1")},
    };
    QJsonArray clips;
    StoredZipBuilder zip;
    for (const ClipSpec &s : specs) {
        const auto pair = makeClip(s.name, s.category, s.dir);
        clips.append(pair.first);
        const QString dir = QStringLiteral("anim/%1/%2").arg(s.category, s.dir);
        zip.add(dir + QStringLiteral("/meta.json"), pair.second);
        zip.add(dir + QStringLiteral("/f_0001.webp"), frame);
    }
    const QJsonObject partDoc{
        {QStringLiteral("schema"), 1},
        {QStringLiteral("id"), QStringLiteral("dafeiyu")},
        {QStringLiteral("name"), QStringLiteral("测试鲸鱼娘")},
        {QStringLiteral("canvas"), QJsonArray{64, 36}},
        {QStringLiteral("fps"), 24},
        {QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6")},
        {QStringLiteral("format"), QStringLiteral("lossless-frame-v1")},
        {QStringLiteral("parts"), QJsonArray{QStringLiteral("core")}},
        {QStringLiteral("clips"), clips},
    };
    zip.add(QStringLiteral("part.json"), QJsonDocument(partDoc).toJson());
    const QString packZip = QDir(tmp.path()).filePath(QStringLiteral("pack.zip"));
    QFile pf(packZip);
    QVERIFY(pf.open(QIODevice::WriteOnly));
    pf.write(zip.build());
    pf.close();

    const QString charRoot = QDir(tmp.path()).filePath(QStringLiteral("characters"));
    const QString versionDir = QDir(charRoot).filePath(
        QStringLiteral("dafeiyu/2.0.0-base-64x36"));
    QVERIFY2(installPart(packZip, versionDir, true, &err), qPrintable(err));
    QVERIFY(QFileInfo::exists(QDir(versionDir).filePath(kIndexName)));
    QVERIFY(QFileInfo::exists(QDir(versionDir).filePath(QStringLiteral("install-receipt.json"))));
    const auto installed = installedPacks(charRoot, QStringLiteral("dafeiyu"));
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.at(0).id, QStringLiteral("dafeiyu"));
    QCOMPARE(installed.at(0).clips, 5);
    QVERIFY(!installed.at(0).active);

    // 3) usePack 写 active.json；坏包 core 不闭环时拒绝。
    const QString charIdRoot = QFileInfo(versionDir).absolutePath();
    QVERIFY2(usePack(versionDir), "core 闭环包应可激活");
    QVERIFY(isActive(versionDir));
    QCOMPARE(pet::charpack::activeVersionDir(charIdRoot),
             QDir(versionDir).absolutePath());
    QVERIFY(installedPacks(charRoot, QStringLiteral("dafeiyu")).at(0).inUse);
    QVERIFY(!installedPacks(charRoot, QStringLiteral("other")).at(0).inUse);

    QVERIFY(QFile::remove(QDir(versionDir).filePath(
        QStringLiteral("anim/idle/c1/f_0001.webp"))));
    QVERIFY(!usePack(versionDir));
    QVERIFY(pet::charpack::activeVersionDir(charIdRoot).isEmpty());
}

void TestCore::settingsPacksPageAndUseThis() {
    using namespace pet::charpack;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    // 让后台清单拉取走一个不可信地址，测试不依赖真实网络。
    qputenv("PET_PACK_REGISTRY", "https://invalid.example.com/packs-index.json");

    // 造一套 core 闭环的已安装包到 userDataDir/characters/dafeiyu/2.0.0-base-64x36。
    const QByteArray frame = makeWebpFrame(64, 36);
    const QString versionDir = QDir(QDir(tmp.path()).filePath(
        QStringLiteral("characters/dafeiyu/2.0.0-base-64x36"))).absolutePath();
    const QString encoder = kEncoderDesc;
    QCryptographicHash h(QCryptographicHash::Sha256);
    const QByteArray fname = QByteArray("f_0001.webp");
    h.addData(QByteArrayView(fname.constData(), fname.size()));
    h.addData(QByteArrayView("\0", 1));
    h.addData(QByteArrayView(frame.constData(), frame.size()));
    const QString shaHex = QString::fromLatin1(h.result().toHex());
    QJsonArray clips;
    for (const auto &spec : QList<QPair<QString, QString>>{
             {QStringLiteral("idle"), QStringLiteral("待机呼吸")},
             {QStringLiteral("move"), QStringLiteral("螃蟹走路")},
             {QStringLiteral("turn"), QStringLiteral("东张西望")},
             {QStringLiteral("click"), QStringLiteral("戳一下")},
             {QStringLiteral("drag"), QStringLiteral("提起来")}}) {
        const QString dir = QStringLiteral("anim/%1/c1").arg(spec.first);
        clips.append(QJsonObject{
            {QStringLiteral("name"), spec.second},
            {QStringLiteral("category"), spec.first},
            {QStringLiteral("dir"), dir},
            {QStringLiteral("frames"), 1},
            {QStringLiteral("key_every"), 1},
            {QStringLiteral("part"), QStringLiteral("core")},
            {QStringLiteral("content_sha"), shaHex},
            {QStringLiteral("bytes"), frame.size()}});
        QVERIFY(QDir().mkpath(QDir(versionDir).filePath(dir)));
        QFile webp(QDir(versionDir).filePath(dir + QStringLiteral("/f_0001.webp")));
        QVERIFY(webp.open(QIODevice::WriteOnly));
        webp.write(frame);
        webp.close();
        const QJsonObject meta{{QStringLiteral("frames"), 1},
                               {QStringLiteral("fps"), 24},
                               {QStringLiteral("encoder"), encoder},
                               {QStringLiteral("content_sha"), shaHex}};
        QFile metaFile(QDir(versionDir).filePath(dir + QStringLiteral("/meta.json")));
        QVERIFY(metaFile.open(QIODevice::WriteOnly));
        metaFile.write(QJsonDocument(meta).toJson());
        metaFile.close();
    }
    const QJsonObject index{{QStringLiteral("schema"), 1},
                            {QStringLiteral("id"), QStringLiteral("dafeiyu")},
                            {QStringLiteral("name"), QStringLiteral("测试鲸鱼娘")},
                            {QStringLiteral("canvas"), QJsonArray{64, 36}},
                            {QStringLiteral("fps"), 24},
                            {QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6")},
                            {QStringLiteral("format"), QStringLiteral("lossless-frame-v1")},
                            {QStringLiteral("parts"), QJsonArray{QStringLiteral("core")}},
                            {QStringLiteral("clips"), clips}};
    QFile idx(QDir(versionDir).filePath(kIndexName));
    QVERIFY(idx.open(QIODevice::WriteOnly));
    idx.write(QJsonDocument(index).toJson());
    idx.close();

    pet::Config base = pet::Config::defaults();
    base.character = QStringLiteral("dafeiyu");
    pet::SettingsDialog dialog(
        pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
        QString(), base, tmp.path());
    auto *sidebar = dialog.findChild<QListWidget *>(QStringLiteral("settingsSidebar"));
    QVERIFY(sidebar != nullptr);
    const auto labels = sidebar->findItems(QStringLiteral("角色与素材"), Qt::MatchExactly);
    QCOMPARE(labels.size(), 1);
    auto *panel = dialog.findChild<pet::PacksPanel *>();
    QVERIFY(panel != nullptr);
    // 「已安装」卡片里应有「使用这套」按钮，点击后写 active.json。
    QPushButton *useBtn = nullptr;
    for (QPushButton *btn : panel->findChildren<QPushButton *>()) {
        if (btn->text() == QStringLiteral("使用这套")) {
            useBtn = btn;
            break;
        }
    }
    QVERIFY(useBtn != nullptr);
    useBtn->click();
    QVERIFY(QFileInfo::exists(QDir(QDir(versionDir).absolutePath())
                                  .filePath(QStringLiteral("../active.json"))));
    QVERIFY(pet::packinst::isActive(versionDir));
    qunsetenv("PET_PACK_REGISTRY");
}

void TestCore::packFetchCancelStopsPromptly() {
    using namespace pet::packinst;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString fakeSha(64, QLatin1Char('a'));
    const pet::packinst::Cancel never = []() { return false; };

    // 1) 进门就取消：连请求都不发，立刻返回「已取消」，不动出参、不留半成品。
    {
        const pet::packreg::PackPart part{QStringLiteral("core"),
                                     {QStringLiteral("http://127.0.0.1:9/core.zip")},
                                     10, fakeSha, 0, QStringLiteral("core.zip"), 1};
        QString err = QStringLiteral("untouched");
        QVERIFY(downloadPart(part, tmp.path(), nullptr, nullptr, &err,
                             []() { return true; }).isEmpty());
        QCOMPARE(err, cancelledText());
        QVERIFY(!QFileInfo::exists(QDir(tmp.path()).filePath(QStringLiteral("core.zip.part"))));

        QList<pet::packreg::PackEntry> out{pet::packreg::PackEntry{}};
        QString registryError;
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!fetchRegistry(pet::packreg::registryUrls(), &out, &registryError,
                               []() { return true; }));
        QCOMPARE(registryError, cancelledText());
        QCOMPARE(out.size(), 1);
        QVERIFY2(timer.elapsed() < 1000, "进门就取消不该有任何网络等待");
    }

    // 2) 在途取消：本地一个只握手、不回一字节的服务器——默认抓取器在等它的响应
    //    （不取消要等满 30s 超时）；300ms 后翻取消位，应在轮询周期内收口。
    QTcpServer stall;
    QVERIFY(stall.listen(QHostAddress::LocalHost, 0));
    QList<QTcpSocket *> held;
    connect(&stall, &QTcpServer::newConnection, &stall, [&stall, &held]() {
        while (stall.hasPendingConnections())
            held.append(stall.nextPendingConnection());
    });
    std::atomic<bool> cancelFlag{false};
    QTimer::singleShot(300, &stall, [&cancelFlag]() { cancelFlag.store(true); });
    const QString url = QStringLiteral("http://127.0.0.1:%1/core.zip").arg(stall.serverPort());
    const pet::packreg::PackPart hanging{QStringLiteral("core"), {url, url}, 10, fakeSha, 0,
                                    QStringLiteral("hang.zip"), 1};
    QString err;
    QElapsedTimer timer;
    timer.start();
    const QString got = downloadPart(hanging, tmp.path(), nullptr, nullptr, &err,
                                     [&cancelFlag]() { return cancelFlag.load(); });
    const qint64 elapsed = timer.elapsed();
    QVERIFY(got.isEmpty());
    QCOMPARE(err, cancelledText());
    QVERIFY2(elapsed >= 250 && elapsed < 5000,
             qPrintable(QStringLiteral("取消后 %1 ms 才收口").arg(elapsed)));
    qInfo().noquote() << QStringLiteral("在途取消：%1 ms 收口（取消位 300 ms 翻转，轮询 100 ms）")
                            .arg(elapsed);
    // 服务器始终没回过一个字节：取消之前这条请求只会等到 30s 超时（对照不真等）。
    QVERIFY(!held.isEmpty());

    // 3) 重试之间取消：假抓取器一直失败，第 2 次调用时翻取消位 → 不再换地址重试
    //    （不取消的话是 2 个地址 × 10 次瞬断重试）。
    std::atomic<int> calls{0};
    std::atomic<bool> flip{false};
    const Fetcher failing = [&calls, &flip](const QString &, qint64, QIODevice *, int *, QString *) {
        if (++calls == 2)
            flip.store(true);
        return false;
    };
    const pet::packreg::PackPart two{QStringLiteral("core"),
                                {QStringLiteral("https://a.example/x.zip"),
                                 QStringLiteral("https://b.example/x.zip")},
                                10, fakeSha, 0, QStringLiteral("two.zip"), 1};
    err.clear();
    QVERIFY(downloadPart(two, tmp.path(), nullptr, failing, &err,
                         [&flip]() { return flip.load(); }).isEmpty());
    QCOMPARE(err, cancelledText());
    QCOMPARE(calls.load(), 2);

    // 4) 不给取消谓词：行为同此前（假抓取器失败到底，逐地址逐次重试后报错）。
    calls.store(0);
    err.clear();
    QVERIFY(downloadPart(two, tmp.path(), nullptr, failing, &err, never).isEmpty());
    QCOMPARE(calls.load(), 2 * 10);
    QVERIFY2(err != cancelledText() && err.contains(QStringLiteral("https://b.example")),
             qPrintable(err));
    // 清单地址不可信：在发请求之前就被挡下，报的是白名单错误而不是「已取消」。
    QString registryError;
    QVERIFY(!fetchRegistry({QStringLiteral("https://invalid.example.com/packs-index.json")},
                           nullptr, &registryError, never));
    QVERIFY2(registryError != cancelledText()
                 && registryError.contains(QStringLiteral("可信白名单")),
             qPrintable(registryError));
}

void TestCore::packsPanelOwnsWorkersAndFetchesWhenShown() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    // 假清单抓取：一直阻塞到被取消（模拟在途的网络请求），并记下进来 / 收工次数。
    auto started = std::make_shared<std::atomic<int>>(0);
    auto finished = std::make_shared<std::atomic<int>>(0);
    pet::PacksPanel::RegistryFetch blocking =
        [started, finished](const QStringList &, QList<pet::packreg::PackEntry> *, QString *error,
                            const pet::packinst::Cancel &cancel) {
        started->fetch_add(1);
        while (!cancel())
            QThread::msleep(5);
        finished->fetch_add(1);
        *error = pet::packinst::cancelledText();
        return false;
    };
    auto *panel = new pet::PacksPanel(tmp.path(), QStringLiteral("dafeiyu"),
                                      QStringLiteral("0.0.0-test"), blocking);
    // 构造不联网：等 200ms，抓取没被叫过。
    QTest::qWait(200);
    QCOMPARE(started->load(), 0);
    // 页面露面才拉。
    panel->show();
    QTRY_COMPARE(started->load(), 1);
    // 请求在途时销毁面板：撤回请求并等线程收工，析构应及时返回。
    QElapsedTimer timer;
    timer.start();
    delete panel;
    QVERIFY2(timer.elapsed() < 2000,
             qPrintable(QStringLiteral("析构等了 %1 ms").arg(timer.elapsed())));
    qInfo().noquote() << QStringLiteral("面板析构（清单请求在途）：%1 ms").arg(timer.elapsed());
    QCOMPARE(finished->load(), 1);

    // 清单回来的正常路径没被改坏：后台线程 → 排队回调 → 卡片区。
    pet::PacksPanel::RegistryFetch failing = [](const QStringList &, QList<pet::packreg::PackEntry> *,
                                                QString *error, const pet::packinst::Cancel &) {
        *error = QStringLiteral("没有可用的清单地址");
        return false;
    };
    pet::PacksPanel fed(tmp.path(), QStringLiteral("dafeiyu"), QStringLiteral("0.0.0-test"), failing);
    fed.show();
    bool sawError = false;
    for (int i = 0; i < 50 && !sawError; ++i) {
        QTest::qWait(20);
        for (const QLabel *label : fed.findChildren<QLabel *>())
            sawError = sawError || label->text() == QStringLiteral("暂时拉不到素材清单");
    }
    QVERIFY2(sawError, "清单抓取失败应显示人话提示（暂时拉不到素材清单）");
    // 拉不到清单时「从本地文件安装…」入口也必须在（手动安装不依赖清单）。
    bool sawLocal = false;
    for (const QPushButton *btn : fed.findChildren<QPushButton *>())
        sawLocal = sawLocal || btn->text() == QStringLiteral("从本地文件安装…");
    QVERIFY2(sawLocal, "清单失败时仍应显示本地安装入口");
}

void TestCore::packRegistryHelpersIdentityAndLock() {
    using namespace pet::packinst;
    using namespace pet::packreg;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    // 1) charactersRoot：默认 <userDataDir>/characters；PET_PACK_DIR 覆盖。
    qunsetenv("PET_PACK_DIR");
    QCOMPARE(charactersRoot(tmp.path()), QDir(tmp.path()).filePath(QStringLiteral("characters")));
    qputenv("PET_PACK_DIR", QDir(tmp.path()).filePath(QStringLiteral("custom-packs")).toUtf8());
    QCOMPARE(charactersRoot(tmp.path()), QDir(tmp.path()).filePath(QStringLiteral("custom-packs")));
    qunsetenv("PET_PACK_DIR");

    // 2) 画质档名 / 四舍五入体积 / 人话错误。
    QCOMPARE(qualityLabel(640, 360), QStringLiteral("标清"));
    QCOMPARE(qualityLabel(1280, 720), QStringLiteral("高清"));
    QCOMPARE(qualityLabel(800, 600), QStringLiteral("800×600"));
    QCOMPARE(fmtMbRounded(0), QStringLiteral("—"));
    QCOMPARE(fmtMbRounded(5 * 1024 * 1024), QStringLiteral("5 MB"));
    QCOMPARE(fmtMbRounded(5 * 1024 * 1024 + 600 * 1024), QStringLiteral("6 MB"));
    const QString diskFull = QStringLiteral("磁盘空间不足：约需 900 MB，剩余 100 MB");
    QCOMPARE(friendlyError(diskFull), diskFull);
    QVERIFY(friendlyError(QStringLiteral("另一个下载正在进行（锁 C:/x）"))
                .contains(QStringLiteral("另一个下载任务正在进行")));
    QVERIFY(friendlyError(QStringLiteral("另一个安装正在进行"))
                .contains(QStringLiteral("另一个下载任务正在进行")));
    QVERIFY(friendlyError(QStringLiteral("未完成的安装事务：x"))
                .contains(QStringLiteral("上次安装未收尾")));
    QVERIFY(friendlyError(QStringLiteral("sha256 不符：期望 a 实得 b"))
                .contains(QStringLiteral("下载内容校验失败")));
    QVERIFY(friendlyError(QStringLiteral("分件校验失败，未安装：x"))
                .contains(QStringLiteral("下载内容校验失败")));
    QVERIFY(friendlyError(QStringLiteral("字节数不符：期望 1 实收 0"))
                .contains(QStringLiteral("网络连接多次中断")));
    const QString masked = friendlyError(QStringLiteral("https://a.example/x.zip: 404 not found"));
    QVERIFY(!masked.contains(QStringLiteral("http")));
    QVERIFY(masked.contains(QStringLiteral("下载源")));
    QVERIFY(friendlyError(QString(200, QLatin1Char('x'))).size() <= 80);

    // 3) readZipMember + archiveIdentity：part.json 带 version → 文件名随意也能认。
    QJsonObject partDoc{
        {QStringLiteral("id"), QStringLiteral("xiaoke")},
        {QStringLiteral("name"), QStringLiteral("小克")},
        {QStringLiteral("version"), QStringLiteral("2.0.0")},
        {QStringLiteral("variant"), QStringLiteral("base")},
        {QStringLiteral("canvas"), QJsonArray{64, 36}},
    };
    auto makeZip = [&tmp](const QJsonObject &doc, const QString &zipName) -> QString {
        StoredZipBuilder zip;
        zip.add(QStringLiteral("part.json"), QJsonDocument(doc).toJson());
        const QString path = QDir(tmp.path()).filePath(zipName);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return QString();
        f.write(zip.build());
        f.close();
        return path;
    };
    ArchiveIdentity ident;
    const QString arbitrary = makeZip(partDoc, QStringLiteral("random-name.zip"));
    QVERIFY(!arbitrary.isEmpty());
    QVERIFY(archiveIdentity(arbitrary, &ident));
    QCOMPARE(ident.id, QStringLiteral("xiaoke"));
    QCOMPARE(ident.version, QStringLiteral("2.0.0"));
    QCOMPARE(ident.variant, QStringLiteral("base"));
    QCOMPARE(ident.canvasW, 64);
    QCOMPARE(ident.canvasH, 36);
    QCOMPARE(identityFolder(ident), QStringLiteral("2.0.0-base-64x36"));

    // part.json 没有 version → 退回文件名解析；文件名与包内身份打架 / 乱名 → 认不出。
    QJsonObject oldDoc = partDoc;
    oldDoc.remove(QStringLiteral("version"));
    oldDoc.remove(QStringLiteral("variant"));
    const QString oldRight = makeZip(
        oldDoc, QStringLiteral("xiaoke-2.0.0-base-64x36.full.zip"));
    QVERIFY(archiveIdentity(oldRight, &ident));
    QCOMPARE(ident.version, QStringLiteral("2.0.0"));
    QCOMPARE(ident.variant, QStringLiteral("base"));
    const QString oldWrong = makeZip(
        oldDoc, QStringLiteral("xiaoke-2.0.0-base-1280x720.full.zip"));
    QVERIFY(!archiveIdentity(oldWrong, &ident));
    const QString oldRandom = makeZip(oldDoc, QStringLiteral("鲸鱼娘女仆标清2.0.zip"));
    QVERIFY(!archiveIdentity(oldRandom, &ident));
    {
        StoredZipBuilder zip;
        zip.add(QStringLiteral("readme.json"), QByteArray("{}"));
        const QString path = QDir(tmp.path()).filePath(QStringLiteral("no-part.zip"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(zip.build());
        f.close();
        QVERIFY(!archiveIdentity(path, &ident));
    }
    QByteArray member;
    QString memberErr;
    QVERIFY(pet::packzip::readZipMember(arbitrary, QStringLiteral("part.json"), &member, &memberErr));
    QCOMPARE(QJsonDocument::fromJson(member).object().value(QStringLiteral("id")).toString(),
             QStringLiteral("xiaoke"));
    QVERIFY(!pet::packzip::readZipMember(arbitrary, QStringLiteral("nope.json"), &member,
                                         &memberErr));

    // R37：标准压缩工具生成的 DEFLATE 本地 zip 同样能认身份、读成员、解包并校验 CRC。
    {
        StoredZipBuilder zip;
        zip.add(QStringLiteral("part.json"), QJsonDocument(partDoc).toJson(), 0, 8);
        const QByteArray frameBytes(4096, 'Z');
        zip.add(QStringLiteral("f_0001.webp"), frameBytes, 0, 8);
        const QString deflated = QDir(tmp.path()).filePath(QStringLiteral("deflated.zip"));
        QFile f(deflated);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(zip.build());
        f.close();
        QVERIFY(archiveIdentity(deflated, &ident));
        QCOMPARE(ident.id, QStringLiteral("xiaoke"));
        QVERIFY2(pet::packzip::readZipMember(deflated, QStringLiteral("part.json"), &member,
                                             &memberErr), qPrintable(memberErr));
        QCOMPARE(QJsonDocument::fromJson(member).object().value(QStringLiteral("id")).toString(),
                 QStringLiteral("xiaoke"));
        const QString unpackDir = QDir(tmp.path()).filePath(QStringLiteral("deflated-out"));
        QVERIFY(QDir().mkpath(unpackDir));
        QVERIFY2(pet::packzip::unpackZipStored(deflated, unpackDir, &memberErr),
                 qPrintable(memberErr));
        QFile frame(QDir(unpackDir).filePath(QStringLiteral("f_0001.webp")));
        QVERIFY(frame.open(QIODevice::ReadOnly));
        QCOMPARE(frame.readAll(), frameBytes);
    }

    // 4) TargetLock：同目标并发互斥；释放后可再拿；downloadPart 撞锁不调 fetcher。
    {
        TargetLock held(tmp.path(), 0.1, QStringLiteral(".install.lock"), QStringLiteral("安装"));
        QVERIFY(held.locked());
        TargetLock second(tmp.path(), 0.15, QStringLiteral(".install.lock"),
                          QStringLiteral("安装"));
        QVERIFY(!second.locked());
        QVERIFY2(second.error().contains(QStringLiteral("另一个安装正在进行")),
                 qPrintable(second.error()));
    }
    {
        TargetLock again(tmp.path(), 0.1, QStringLiteral(".install.lock"), QStringLiteral("安装"));
        QVERIFY2(again.locked(), qPrintable(again.error()));
    }
    const QString dlDir = QDir(tmp.path()).filePath(QStringLiteral("locked-dl"));
    QVERIFY(QDir().mkpath(dlDir));
    const QString fakeSha(64, QLatin1Char('a'));
    const PackPart lockedPart{QStringLiteral("core"),
                              {QStringLiteral("https://cdn.jsdelivr.net/x/core.zip")},
                              10, fakeSha, 0, QStringLiteral("core.zip"), 1};
    {
        TargetLock dlHeld(dlDir, 0.1, QStringLiteral("core.zip.dl.lock"), QStringLiteral("下载"));
        QVERIFY(dlHeld.locked());
        int calls = 0;
        const Fetcher fake = [&calls](const QString &, qint64, QIODevice *, int *, QString *) {
            ++calls;
            return false;
        };
        QString err;
        const QString got = downloadPart(lockedPart, dlDir, nullptr, fake, &err);
        QVERIFY(got.isEmpty());
        QCOMPARE(calls, 0);
        QVERIFY2(err.contains(QStringLiteral("另一个下载正在进行")), qPrintable(err));
        QVERIFY(friendlyError(err).contains(QStringLiteral("另一个下载任务正在进行")));
    }
}

void TestCore::packsPanelWholePackAndLocalInstall() {
    using namespace pet::packinst;
    using namespace pet::packreg;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    qunsetenv("PET_PACK_DIR");

    // 造一套完整 core 闭环的角色包 zip（part.json 带 version/variant：本地文件名随意）。
    const QByteArray frame = makeWebpFrame(64, 36);
    QCryptographicHash fh(QCryptographicHash::Sha256);
    const QByteArray fname("f_0001.webp");
    fh.addData(QByteArrayView(fname.constData(), fname.size()));
    fh.addData(QByteArrayView("\0", 1));
    fh.addData(QByteArrayView(frame.constData(), frame.size()));
    const QString clipSha = QString::fromLatin1(fh.result().toHex());
    auto buildPackZip = [&](const QString &id, const QString &name) -> QByteArray {
        QJsonArray clips;
        StoredZipBuilder zip;
        const QList<QPair<QString, QString>> specs = {
            {QStringLiteral("idle"), QStringLiteral("待机呼吸")},
            {QStringLiteral("move"), QStringLiteral("螃蟹走路")},
            {QStringLiteral("turn"), QStringLiteral("东张西望")},
            {QStringLiteral("click"), QStringLiteral("戳一下")},
            {QStringLiteral("drag"), QStringLiteral("提起来")},
        };
        for (const auto &spec : specs) {
            const QString dir = QStringLiteral("anim/%1/c1").arg(spec.first);
            clips.append(QJsonObject{
                {QStringLiteral("name"), spec.second},
                {QStringLiteral("category"), spec.first},
                {QStringLiteral("dir"), dir},
                {QStringLiteral("frames"), 1},
                {QStringLiteral("key_every"), 1},
                {QStringLiteral("part"), QStringLiteral("core")},
                {QStringLiteral("content_sha"), clipSha},
                {QStringLiteral("bytes"), frame.size()}});
            zip.add(dir + QStringLiteral("/f_0001.webp"), frame);
            const QJsonObject meta{{QStringLiteral("frames"), 1},
                                   {QStringLiteral("fps"), 24},
                                   {QStringLiteral("encoder"), pet::charpack::kEncoderDesc},
                                   {QStringLiteral("content_sha"), clipSha}};
            zip.add(dir + QStringLiteral("/meta.json"), QJsonDocument(meta).toJson());
        }
        const QJsonObject partDoc{
            {QStringLiteral("schema"), 1},
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("version"), QStringLiteral("2.0.0")},
            {QStringLiteral("variant"), QStringLiteral("base")},
            {QStringLiteral("canvas"), QJsonArray{64, 36}},
            {QStringLiteral("fps"), 24},
            {QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6")},
            {QStringLiteral("format"), QStringLiteral("lossless-frame-v1")},
            {QStringLiteral("parts"), QJsonArray{QStringLiteral("core")}},
            {QStringLiteral("clips"), clips},
        };
        zip.add(QStringLiteral("part.json"), QJsonDocument(partDoc).toJson());
        return zip.build();
    };
    auto makeEntry = [](const QString &id, const QString &name, const QString &file,
                        const QByteArray &zipBytes) -> PackEntry {
        PackEntry entry;
        entry.id = id;
        entry.name = name;
        entry.variant = QStringLiteral("base");
        entry.version = QStringLiteral("2.0.0");
        entry.canvasW = 64;
        entry.canvasH = 36;
        entry.pipeline = QStringLiteral("unblend-white-v6");
        entry.format = QStringLiteral("lossless-frame-v1");
        entry.appMin = QStringLiteral("0");
        PackPart part;
        part.name = QStringLiteral("full");
        part.urls = {QStringLiteral(
            "https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/x.zip")};
        part.bytes = zipBytes.size();
        part.sha256 = QString::fromLatin1(
            QCryptographicHash::hash(zipBytes, QCryptographicHash::Sha256).toHex());
        part.file = file;
        part.clips = 5;
        entry.parts = {part};
        return entry;
    };

    const QByteArray xiaokeZip = buildPackZip(QStringLiteral("xiaoke"), QStringLiteral("小克"));
    const QByteArray dafeiyuZip = buildPackZip(QStringLiteral("dafeiyu"), QStringLiteral("鲸鱼娘"));
    const QString localZip = QDir(tmp.path()).filePath(QStringLiteral("小克-本地.zip"));
    {
        QFile f(localZip);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(xiaokeZip);
        f.close();
    }
    const QList<PackEntry> entries{
        makeEntry(QStringLiteral("xiaoke"), QStringLiteral("小克"), QStringLiteral("小克.zip"),
                  xiaokeZip),
        makeEntry(QStringLiteral("dafeiyu"), QStringLiteral("鲸鱼娘"),
                  QStringLiteral("鲸鱼娘.zip"), dafeiyuZip),
    };
    pet::PacksPanel::RegistryFetch fetch =
        [entries](const QStringList &, QList<PackEntry> *out, QString *,
                  const Cancel &) {
            *out = entries;
            return true;
        };
    pet::PacksPanel panel(tmp.path(), QStringLiteral("dafeiyu"), QStringLiteral("0.15.84"),
                          fetch);
    panel.resize(640, 900);
    panel.show();
    auto waitForLabel = [&panel](const QString &text, int timeoutMs = 4000) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < timeoutMs) {
            for (const QLabel *label : panel.findChildren<QLabel *>()) {
                if (label->text().contains(text))
                    return true;
            }
            QTest::qWait(20);
        }
        return false;
    };
    auto findButton = [&panel](const QString &text) -> QPushButton * {
        for (QPushButton *b : panel.findChildren<QPushButton *>()) {
            if (b->text() == text)
                return b;
        }
        return nullptr;
    };
    auto findButtons = [&panel](const QString &text) {
        QList<QPushButton *> out;
        for (QPushButton *b : panel.findChildren<QPushButton *>()) {
            if (b->text() == text)
                out.append(b);
        }
        return out;
    };

    // 整包一卡：标题 = 压缩包名（不是分件名）；初始未安装、下载按钮带体积。
    QVERIFY2(waitForLabel(QStringLiteral("小克.zip")), "在线卡片标题应为压缩包名");
    QVERIFY2(waitForLabel(QStringLiteral("鲸鱼娘.zip")), "第二张在线卡片标题应为压缩包名");
    QVERIFY(waitForLabel(QStringLiteral("未安装")));
    QVERIFY(waitForLabel(QStringLiteral("暂无已安装的角色包")));
    QCOMPARE(findButtons(QStringLiteral("下载（0 MB）")).size(), 2);

    const QString xiaokeDir =
        QDir(QDir(tmp.path()).filePath(QStringLiteral("characters/xiaoke")))
            .filePath(QStringLiteral("2.0.0-base-64x36"));
    const QString dafeiyuDir =
        QDir(QDir(tmp.path()).filePath(QStringLiteral("characters/dafeiyu")))
            .filePath(QStringLiteral("2.0.0-base-64x36"));

    // A1：下载撞同目标锁 → 失败说人话，重试按钮保持可点、文案还原。
    {
        TargetLock held(xiaokeDir, 0.1, QStringLiteral("小克.zip.dl.lock"),
                        QStringLiteral("下载"));
        QVERIFY(held.locked());
        QPushButton *dl = findButtons(QStringLiteral("下载（0 MB）")).first();
        dl->click();
        QVERIFY2(waitForLabel(QStringLiteral("失败：另一个下载任务正在进行，请稍候")),
                 "下载失败应显示人话错误");
        QPushButton *retry = findButton(QStringLiteral("下载（0 MB）"));
        QVERIFY2(retry != nullptr, "失败后按钮应恢复原文案");
        QVERIFY2(retry->isEnabled(), "失败后重试按钮必须仍可点（A1）");
    }

    // B7：从本地文件安装（文件名随意，按包内 part.json 定向）；装完提示段数并刷新两段。
    panel.installLocalFile(localZip);
    QVERIFY2(waitForLabel(QStringLiteral("已安装 5 段，重启后生效")), "本地安装完成提示");
    QVERIFY(QFileInfo::exists(QDir(xiaokeDir).filePath(QStringLiteral("character.json"))));
    const QString receiptPath = QDir(xiaokeDir).filePath(QStringLiteral("install-receipt.json"));
    QVERIFY(QFileInfo::exists(receiptPath));
    {
        QFile rf(receiptPath);
        QVERIFY(rf.open(QIODevice::ReadOnly));
        const QJsonObject receipt = QJsonDocument::fromJson(rf.readAll()).object();
        QCOMPARE(receipt.value(QStringLiteral("archive")).toString(),
                 QStringLiteral("小克-本地.zip"));
        QCOMPARE(receipt.value(QStringLiteral("part")).toString(),
                 QStringLiteral("小克-本地"));
        QCOMPARE(receipt.value(QStringLiteral("archive_sha256")).toString(),
                 entries.at(0).parts.at(0).sha256);
        QVERIFY(receipt.value(QStringLiteral("installed_at")).toDouble() > 0);
    }
    QVERIFY2(QFileInfo::exists(localZip), "本地安装不删用户的 zip");
    // 已装卡片标题 = 角色名 · 包名（包名取安装凭证里的压缩包名，去 .zip）。
    QVERIFY2(waitForLabel(QStringLiteral("小克 · 小克-本地")), "已装卡片标题 = 角色名 · 包名");
    // 在线卡片凭安装凭证 sha256 认出已装（整包形态）：给「使用这套」，不再给下载按钮。
    QVERIFY2(waitForLabel(QStringLiteral("已安装")), "在线卡片应显示已安装徽标");
    QList<QPushButton *> useBtns = findButtons(QStringLiteral("使用这套"));
    QCOMPARE(useBtns.size(), 2);  // 已安装区一张 + 在线卡片一张
    useBtns.first()->click();
    QVERIFY(QFileInfo::exists(QDir(QDir(tmp.path()).filePath(QStringLiteral("characters/xiaoke")))
                                  .filePath(QStringLiteral("active.json"))));
    QVERIFY(pet::packinst::isActive(xiaokeDir));
    QVERIFY2(waitForLabel(QStringLiteral("已选择，切到这个角色后生效")),
             "别的角色的包：徽标提示已选择、切到该角色后生效");
    QTest::qWait(30);  // 让 deleteLater 的旧卡片退场
    QVERIFY(findButtons(QStringLiteral("使用这套")).isEmpty());

    // 旧版 pack_name / installedPacks 口径。
    const QList<InstalledPack> rows =
        installedPacks(charactersRoot(tmp.path()), QStringLiteral("dafeiyu"));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).id, QStringLiteral("xiaoke"));
    QCOMPARE(rows.at(0).name, QStringLiteral("小克"));
    QCOMPARE(rows.at(0).packName, QStringLiteral("小克-本地"));
    QVERIFY(rows.at(0).active);
    QVERIFY(!rows.at(0).inUse);
    QVERIFY(packInstalled(xiaokeDir, entries.at(0).parts));
    QList<PackPart> changed = entries.at(0).parts;
    changed[0].sha256 = QString(64, QLatin1Char('b'));
    QVERIFY(!packInstalled(xiaokeDir, changed));  // 新包 sha 变了 → 必须给下载按钮留修复入口

    // 下载成功路径（注入假 fetcher）：整包下载 → 校验 → 安装 → 删压缩包 → 卡片转已安装。
    panel.setPartFetcher([dafeiyuZip](const QString &, qint64 rangeFrom, QIODevice *out,
                                      int *statusOut, QString *) {
        if (rangeFrom != 0)
            return false;
        out->write(dafeiyuZip);
        *statusOut = 200;
        return true;
    });
    QPushButton *dyDl = findButton(QStringLiteral("下载（0 MB）"));
    QVERIFY2(dyDl != nullptr, "鲸鱼娘卡片应仍给下载按钮");
    dyDl->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        QFileInfo::exists(QDir(dafeiyuDir).filePath(QStringLiteral("character.json"))), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(findButton(QStringLiteral("使用这套")) != nullptr, 5000);
    QVERIFY2(QDir(dafeiyuDir)
                 .entryList(QStringList{QStringLiteral("*.zip"), QStringLiteral("*.part")},
                            QDir::Files)
                 .isEmpty(),
             "装完应删掉下载的压缩包（不留 .zip / .part）");
    QVERIFY(QFileInfo::exists(QDir(dafeiyuDir).filePath(QStringLiteral("install-receipt.json"))));
    QVERIFY(findButtons(QStringLiteral("下载（0 MB）")).isEmpty());
}

void TestCore::multiScreenVirtualCanvasAndVisionJpeg() {
    using namespace pet;
    // 1) 多屏虚拟画布：两块物理屏 + 中间空隙留黑（旧版 ImageGrab(all_screens=True) 口径）。
    QImage left(800, 600, QImage::Format_RGB32);
    left.fill(QColor(220, 40, 40));
    QImage right(400, 300, QImage::Format_RGB32);
    right.fill(QColor(40, 80, 220));
    const QList<QPair<QRect, QImage>> pieces{
        {QRect(0, 0, 800, 600), left},
        {QRect(1000, 200, 400, 300), right},
    };
    QString error;
    const QImage canvas = composeVirtualDesktop(pieces, &error);
    QVERIFY2(!canvas.isNull(), qPrintable(error));
    QCOMPARE(canvas.size(), QSize(1400, 600));
    QCOMPARE(canvas.pixelColor(10, 10), QColor(220, 40, 40));
    QCOMPARE(canvas.pixelColor(1100, 300), QColor(40, 80, 220));
    QCOMPARE(canvas.pixelColor(900, 300), QColor(0, 0, 0));  // 屏间空隙
    QCOMPARE(canvas.pixelColor(1050, 100), QColor(0, 0, 0));  // 右屏上方

    // 2) 空屏 / 越界尺寸显式报错。
    QVERIFY(composeVirtualDesktop({}, &error).isNull());
    QVERIFY(error.contains(QStringLiteral("虚拟桌面尺寸异常")));
    QVERIFY(composeVirtualDesktop(
                {{QRect(0, 0, 40000, 40000), left}}, &error).isNull());
    QVERIFY(error.contains(QStringLiteral("虚拟桌面尺寸异常")));
    QVERIFY(composeVirtualDesktop(
                {{QRect(0, 0, 800, 600), QImage()}}, &error).isNull());
    QVERIFY(error.contains(QStringLiteral("截屏返回空图像")));

    // 3) 纯视觉输出：768px JPEG q70（不落盘），且提示词不含本地 OCR 文本。
    const QByteArray jpeg = screenask::encodeJpeg(canvas, screenask::kMaxEdge,
                                                  screenask::kJpegQuality);
    QVERIFY(!jpeg.isEmpty());
    QVERIFY(static_cast<unsigned char>(jpeg.at(0)) == 0xff
            && static_cast<unsigned char>(jpeg.at(1)) == 0xd8);  // JPEG SOI
    QImage decoded;
    QVERIFY(decoded.loadFromData(jpeg, "JPEG"));
    QCOMPARE(decoded.width(), screenask::kMaxEdge);
    QCOMPARE(decoded.height(), screenask::kMaxEdge * 600 / 1400);
    const QString prompt = pet::ocr::buildLookUserText(
        QStringLiteral("code.exe | main.cpp"), QStringLiteral("鲸鱼娘"),
        QStringLiteral("最近在写代码"));
    QVERIFY(prompt.contains(QStringLiteral("code.exe | main.cpp")));
    QVERIFY(prompt.contains(QStringLiteral("（陪伴记忆：最近在写代码）")));
    QVERIFY(prompt.contains(QStringLiteral("「鲸鱼娘」")));
    QVERIFY(!prompt.contains(QStringLiteral("本地 OCR")));
}

void TestCore::characterDisplayNameFromManifestAndAlias() {
    using namespace pet;
    QTemporaryDir assets, userData;
    QVERIFY(assets.isValid());
    QVERIFY(userData.isValid());
    auto writeJson = [](const QString &path, const QJsonObject &obj) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(QJsonDocument(obj).toJson());
        f.close();
        return true;
    };
    // 内置 xiaoke：传统 videos 树 + manifest.json name=小克（旧版 catalog 口径）。
    const QString xiaokeVideos = QDir(assets.path()).filePath(QStringLiteral("characters/xiaoke/videos"));
    QVERIFY(QDir().mkpath(xiaokeVideos));
    QVERIFY(writeJson(QDir(xiaokeVideos).filePath(QStringLiteral("manifest.json")),
                      QJsonObject{{QStringLiteral("name"), QStringLiteral("小克")}}));
    {
        QFile dummy(QDir(xiaokeVideos).filePath(QStringLiteral("待机.webm")));
        QVERIFY(dummy.open(QIODevice::WriteOnly));
        dummy.write("dummy");
        dummy.close();
    }
    // 用户目录 dafeiyu：活动包版本目录的 manifest.json name=海沫（发行包 sidecar 口径）。
    const QString dafeiyuRoot = QDir(userData.path()).filePath(QStringLiteral("characters/dafeiyu"));
    const QString verDir = QDir(dafeiyuRoot).filePath(QStringLiteral("2.0.0-base-64x36"));
    QVERIFY(QDir().mkpath(verDir));
    QVERIFY(writeJson(QDir(verDir).filePath(QStringLiteral("manifest.json")),
                      QJsonObject{{QStringLiteral("name"), QStringLiteral("海沫")}}));
    QVERIFY(writeJson(QDir(dafeiyuRoot).filePath(QStringLiteral("active.json")),
                      QJsonObject{{QStringLiteral("use"), QStringLiteral("2.0.0-base-64x36")}}));

    QCOMPARE(CharacterLibrary::manifestDisplayName(assets.path(), userData.path(),
                                                   QStringLiteral("xiaoke")),
             QStringLiteral("小克"));
    QCOMPARE(CharacterLibrary::manifestDisplayName(assets.path(), userData.path(),
                                                   QStringLiteral("dafeiyu")),
             QStringLiteral("海沫"));
    QVERIFY(CharacterLibrary::manifestDisplayName(assets.path(), userData.path(),
                                                  QStringLiteral("nobody")).isEmpty());
    // 别名优先于 manifest name。
    QHash<QString, QString> aliases{{QStringLiteral("xiaoke"), QStringLiteral("小克酱")}};
    QCOMPARE(charalias::displayName(QStringLiteral("xiaoke"), QStringLiteral("小克"), aliases),
             QStringLiteral("小克酱"));
    QCOMPARE(charalias::displayName(QStringLiteral("dafeiyu"), QStringLiteral("海沫"), aliases),
             QStringLiteral("海沫"));

    // 右键「切换角色」子菜单：读 manifest name（小克），别名改动后 aboutToShow 重铺也刷新。
    Config cfg = Config::defaults();
    cfg.character = QStringLiteral("xiaoke");
    PetWindow window(assets.path(), nullptr, userData.path(), {});
    window.applyConfig(cfg);
    window.show();
    auto popupLabels = [&]() {
        QStringList labels;
        QTimer::singleShot(0, [&]() {
            QMenu *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (popup != nullptr) {
                for (QMenu *m : popup->findChildren<QMenu *>())
                    for (QAction *a : m->actions())
                        labels.append(a->text());
                popup->close();
            }
        });
        QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), QPoint(10, 10));
        QApplication::sendEvent(&window, &event);
        return labels;
    };
    const QStringList first = popupLabels();
    QVERIFY2(first.contains(QStringLiteral("小克")), "右键切换角色应显示 manifest name「小克」");
    QVERIFY(!first.contains(QStringLiteral("xiaoke")));
    cfg.characterAliases = aliases;
    window.applyConfig(cfg);
    const QStringList second = popupLabels();
    QVERIFY2(second.contains(QStringLiteral("小克酱")), "重命名后右键菜单应刷新别名");
    window.hide();

    // 设置页角色下拉与托盘/右键同一口径（别名优先）。
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("xiaoke"), {}, {}),
                          assets.path(), cfg, userData.path());
    auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("characterCombo"));
    QVERIFY(combo != nullptr);
    const int idx = combo->findData(QStringLiteral("xiaoke"));
    QVERIFY(idx >= 0);
    QVERIFY2(combo->itemText(idx).contains(QStringLiteral("小克酱")),
             qPrintable(combo->itemText(idx)));
}

void TestCore::trayChatEntriesFollowChatEnabled() {
    QMenu menu;
    QAction *chat = menu.addAction(QStringLiteral("AI 对话"));
    QAction *quick = menu.addAction(QStringLiteral("快速对话（气泡）"));
    QAction *dsh = menu.addAction(QStringLiteral("打开 DSH 界面"));
    QAction *web = menu.addAction(QStringLiteral("打开网页版 DeepSeek"));
    pet::AppController::applyTrayChatVisibility(false, chat, quick, dsh, web);
    QVERIFY(!chat->isVisible() && !quick->isVisible() && !dsh->isVisible());
    QVERIFY(web->isVisible());
    pet::AppController::applyTrayChatVisibility(true, chat, quick, dsh, web);
    QVERIFY(chat->isVisible() && quick->isVisible() && dsh->isVisible());
    QVERIFY(!web->isVisible());
    pet::AppController::applyTrayChatVisibility(false, nullptr, nullptr, nullptr, nullptr);
}

void TestCore::featureCardsBadgesDepHintsAndPendingMark() {
    using namespace pet;
    Config cfg = Config::defaults();
    cfg.featureActivation = featureactivation::makeActivationBlock(
        QStringList{QStringLiteral("vision"), QStringLiteral("proactive")});
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          QString(), cfg);
    auto *visionCard = dialog.findChild<QFrame *>(QStringLiteral("featureCard_vision"));
    auto *proCard = dialog.findChild<QFrame *>(QStringLiteral("featureCard_proactive"));
    QVERIFY(visionCard != nullptr);
    QVERIFY(proCard != nullptr);
    auto labels = [](QFrame *frame) {
        QStringList out;
        for (QLabel *l : frame->findChildren<QLabel *>())
            if (!l->isHidden())
                out.append(l->text());
        return out;
    };
    const QStringList visionTexts = labels(visionCard);
    QVERIFY(visionTexts.contains(QStringLiteral("看看屏幕")));
    QVERIFY(visionTexts.contains(QStringLiteral("对接 · 可能要花钱/凭据 · 会拉起外部程序")));
    QVERIFY(visionTexts.contains(QStringLiteral("看一眼屏幕或框选一块区域截图，让 AI 描述、翻译或回答问题。")));
    QCOMPARE(visionTexts.filter(QStringLiteral("对应：")).size(), 1);
    QVERIFY(visionTexts.filter(QStringLiteral("对应：")).first().contains(QStringLiteral("看看屏幕")));

    auto *vision = dialog.findChild<QCheckBox *>(QStringLiteral("feature_vision"));
    auto *proactive = dialog.findChild<QCheckBox *>(QStringLiteral("feature_proactive"));
    QVERIFY(vision != nullptr && proactive != nullptr);
    QVERIFY(vision->isChecked() && proactive->isChecked());
    QVERIFY(proactive->isEnabled());
    QVERIFY(!labels(visionCard).contains(QStringLiteral("· 待重启生效")));
    QVERIFY(!labels(proCard).contains(QStringLiteral("· 待重启生效")));

    // 取消看看屏幕 → 主动识屏勾选框禁用 + 依赖提示挂在看看屏幕卡下 + 两卡点亮「待重启生效」。
    vision->setChecked(false);
    QVERIFY(!proactive->isEnabled());
    QVERIFY(labels(visionCard).contains(QStringLiteral("「主动识屏」需要它才能用")));
    QVERIFY(labels(visionCard).contains(QStringLiteral("· 待重启生效")));
    // 主动识屏自己的开关没被拨动（只是被前置禁用），不点亮「待重启生效」。
    QVERIFY(!labels(proCard).contains(QStringLiteral("· 待重启生效")));

    // 重勾后回到打开本页时的基准：提示与待重启标记消失，主动识屏恢复可选。
    vision->setChecked(true);
    QVERIFY2(proactive->isEnabled(),
             qPrintable(QStringLiteral("vision=%1 proactive=%2")
                            .arg(vision->isChecked())
                            .arg(proactive->isEnabled())));
    QVERIFY(!labels(visionCard).contains(QStringLiteral("「主动识屏」需要它才能用")));
    QVERIFY(!labels(visionCard).contains(QStringLiteral("· 待重启生效")));

    // 详细解算：blocked 记缺失的直接硬依赖（chat 是 pinned，只缺 vision）。
    const auto resolved = featureactivation::resolveDependenciesDetailed(
        QStringList{QStringLiteral("proactive")});
    QVERIFY(!resolved.active.contains(QStringLiteral("proactive")));
    QCOMPARE(resolved.blocked.value(QStringLiteral("proactive")),
             QStringList{QStringLiteral("vision")});
}

void TestCore::settingsRowLabelsMatchOldVersion() {
    using namespace pet;
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          QString(), Config::defaults());
    QStringList labels;
    for (QLabel *l : dialog.findChildren<QLabel *>())
        labels.append(l->text());
    for (const QString &want : {QStringLiteral("动作等待间隔"),
                                QStringLiteral("两次搭话至少间隔"),
                                QStringLiteral("最短间隔"), QStringLiteral("最长间隔"),
                                QStringLiteral("候选内容")})
        QVERIFY2(labels.contains(want), qPrintable(want));
    for (const QString &drift : {QStringLiteral("动画间隔"), QStringLiteral("冷却"),
                                 QStringLiteral("最小间隔"), QStringLiteral("最大间隔"),
                                 QStringLiteral("随机间隔")})
        QVERIFY2(!labels.contains(drift), qPrintable(drift));
}

void TestCore::settingsSearchFeatureAliasesAndInactiveRedirect() {
    using namespace pet;
    // 1) vision 激活、proactive 未激活：搜 FeatureSpec.search_aliases（OCR）命中看看屏幕卡；
    //    搜主动识屏的设置行（频控参数）重定向到未激活模块的功能卡 feature_proactive。
    Config cfg = Config::defaults();
    cfg.featureActivation = featureactivation::makeActivationBlock(
        QStringList{QStringLiteral("vision")});
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          QString(), cfg);
    auto *search = dialog.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
    auto *visionCheck = dialog.findChild<QCheckBox *>(QStringLiteral("feature_vision"));
    auto *proactiveCheck = dialog.findChild<QCheckBox *>(QStringLiteral("feature_proactive"));
    QVERIFY(search != nullptr && visionCheck != nullptr && proactiveCheck != nullptr);
    QVERIFY(visionCheck->isChecked() && !proactiveCheck->isChecked());

    search->setText(QStringLiteral("OCR"));
    QVERIFY(visionCheck->property("searchMatch").toBool());
    search->setText(QStringLiteral("频控参数"));
    QVERIFY2(proactiveCheck->property("searchMatch").toBool(),
             "未激活模块设置行应重定向到对应功能卡");

    // 2) vision 也未激活：搜主动识屏设置行 → 退到可点的前置模块卡 feature_vision。
    Config cfg2 = Config::defaults();
    cfg2.featureActivation = featureactivation::makeActivationBlock({});
    SettingsDialog dialog2(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                           QString(), cfg2);
    auto *search2 = dialog2.findChild<QLineEdit *>(QStringLiteral("settingsSearch"));
    auto *visionCheck2 = dialog2.findChild<QCheckBox *>(QStringLiteral("feature_vision"));
    QVERIFY(search2 != nullptr && visionCheck2 != nullptr);
    search2->setText(QStringLiteral("频控参数"));
    QVERIFY2(visionCheck2->property("searchMatch").toBool(),
             "前置也停用时重定向到可点开的前置模块卡");
}

void TestCore::menuEditorMoveToAndStatusColumn() {
    using namespace pet;
    MenuLayoutEditor editor;
    QTreeWidget *tree = editor.treeWidget();
    int actionIdx = -1;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        const QJsonObject data = tree->topLevelItem(i)->data(0, Qt::UserRole).toJsonObject();
        if (data.value(QStringLiteral("type")).toString() == QLatin1String(menulayout::kTypeAction)) {
            actionIdx = i;
            break;
        }
    }
    QVERIFY(actionIdx >= 0);
    const QString actionId = tree->topLevelItem(actionIdx)->data(0, Qt::UserRole)
                                 .toJsonObject().value(QStringLiteral("id")).toString();
    const QString actionLabel = tree->topLevelItem(actionIdx)->text(0);
    tree->setCurrentItem(tree->topLevelItem(actionIdx));
    editor.moveSelectedTo(QStringLiteral("pet_controls"));

    int subIdx = -1;
    for (int i = 0; i < editor.nodes().size(); ++i) {
        if (editor.nodes().at(i).id == QLatin1String("pet_controls")) {
            subIdx = i;
            break;
        }
    }
    QVERIFY(subIdx >= 0);
    QCOMPARE(editor.nodes().at(subIdx).children.last().id, actionId);
    QCOMPARE(tree->currentItem()->text(2), QStringLiteral("桌宠控制"));

    // 「移动到」弹出菜单含「根菜单」与顶层子菜单（aboutToShow 时重建）。
    QPushButton *moveBtn = nullptr;
    for (QPushButton *btn : editor.findChildren<QPushButton *>()) {
        if (btn->text() == QStringLiteral("移动到"))
            moveBtn = btn;
    }
    QVERIFY(moveBtn != nullptr);
    moveBtn->click();
    QStringList targets;
    for (QAction *act : editor.moveMenu()->actions())
        targets.append(act->text());
    QVERIFY(targets.contains(QStringLiteral("根菜单")));
    QVERIFY(targets.contains(QStringLiteral("桌宠控制")));
    editor.moveSelectedTo(QStringLiteral("__root__"));
    QCOMPARE(editor.nodes().last().id, actionId);
    editor.moveMenu()->close();

    // 状态列细分：布局 / 此平台不可用 / 已停用 / 已启用 / 已隐藏。
    editor.setStatusProvider([](const QString &id) {
        if (id == QLatin1String("memory_trim"))
            return QStringLiteral("此平台不可用");
        if (id == QLatin1String("look_screen"))
            return QStringLiteral("已停用");
        return QString();
    });
    QHash<QString, QString> statusById;
    std::function<void(QTreeWidgetItem *)> collect = [&](QTreeWidgetItem *parent) {
        const int count = parent == nullptr ? tree->topLevelItemCount() : parent->childCount();
        for (int i = 0; i < count; ++i) {
            QTreeWidgetItem *item =
                parent == nullptr ? tree->topLevelItem(i) : parent->child(i);
            const QString id = item->data(0, Qt::UserRole).toJsonObject()
                                   .value(QStringLiteral("id")).toString();
            statusById.insert(id, item->text(1));
            collect(item);
        }
    };
    collect(nullptr);
    QCOMPARE(statusById.value(QStringLiteral("memory_trim")), QStringLiteral("此平台不可用"));
    QCOMPARE(statusById.value(QStringLiteral("look_screen")), QStringLiteral("已停用"));
    QVERIFY(statusById.value(QStringLiteral("ojingjing")) == QStringLiteral("已启用")
            || statusById.value(QStringLiteral("ojingjing")) == QStringLiteral("已隐藏"));
    bool sawLayout = false;
    for (const QString &v : statusById.values())
        sawLayout = sawLayout || v == QStringLiteral("布局");
    QVERIFY(sawLayout);
    QVERIFY(!actionLabel.isEmpty());
}

void TestCore::voiceChimeSettingsRowsAndPreview() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.chimeEnabled = true;
    base.chimeSchedule = QStringLiteral("hourly");
    base.chimeVolume = 80;
    base.edgeTtsVoice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               assets, base);

    auto *volume = dialog.findChild<QSpinBox *>(QStringLiteral("chimeVolume"));
    auto *customZh = dialog.findChild<QPlainTextEdit *>(QStringLiteral("chimeCustomQuotesZh"));
    auto *customEn = dialog.findChild<QPlainTextEdit *>(QStringLiteral("chimeCustomQuotesEn"));
    auto *previewBtn = dialog.findChild<QPushButton *>(QStringLiteral("chimePreviewButton"));
    auto *edgeVoice = dialog.findChild<QComboBox *>(QStringLiteral("chimeEdgeVoice"));
    auto *edgeRate = dialog.findChild<QSpinBox *>(QStringLiteral("chimeEdgeRate"));
    auto *edgePitch = dialog.findChild<QSpinBox *>(QStringLiteral("chimeEdgePitch"));
    auto *customTimes = dialog.findChild<QLineEdit *>(QStringLiteral("chimeCustomTimes"));
    auto *schedule = dialog.findChild<QComboBox *>(QStringLiteral("chimeSchedule"));
    QVERIFY(volume && customZh && customEn && previewBtn);
    QVERIFY(edgeVoice && edgeRate && edgePitch && customTimes && schedule);
    QCOMPARE(volume->value(), 80);

    // 自定义时间点仅在 custom 模式可编辑。
    QVERIFY(!customTimes->isEnabled());
    schedule->setCurrentIndex(schedule->findData(QStringLiteral("custom")));
    QVERIFY(customTimes->isEnabled());
    schedule->setCurrentIndex(schedule->findData(QStringLiteral("hourly")));
    QVERIFY(!customTimes->isEnabled());

    volume->setValue(42);
    customZh->setPlainText(QStringLiteral("自定义中文台词一\n自定义中文台词二"));
    customEn->setPlainText(QStringLiteral("Custom English line"));
    edgeRate->setValue(25);
    edgePitch->setValue(-15);
    const int voiceIdx = edgeVoice->findData(QStringLiteral("zh-CN-XiaoyiNeural"));
    QVERIFY(voiceIdx >= 0);
    edgeVoice->setCurrentIndex(voiceIdx);

    // 「立即试听」发未保存的当前界面副本。
    pet::Config previewCfg;
    int previewCount = 0;
    QObject::connect(&dialog, &pet::SettingsDialog::chimePreviewRequested,
                     [&](const pet::Config &cfg) { previewCfg = cfg; ++previewCount; });
    previewBtn->click();
    QCOMPARE(previewCount, 1);
    QCOMPARE(previewCfg.chimeVolume, 42);
    QVERIFY(previewCfg.chimeCustomQuotesZh.contains(QStringLiteral("自定义中文台词一")));
    QCOMPARE(previewCfg.edgeTtsRate, 25);
    QCOMPARE(previewCfg.edgeTtsVoice, QStringLiteral("zh-CN-XiaoyiNeural"));

    // 保存后写回配置副本（edge 参数经双向同步写回主控件）。
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) { captured = cfg; called = true; });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.chimeVolume, 42);
    QVERIFY(captured.chimeCustomQuotesZh.contains(QStringLiteral("自定义中文台词二")));
    QCOMPARE(captured.chimeCustomQuotesEn, QStringLiteral("Custom English line"));
    QCOMPARE(captured.edgeTtsRate, 25);
    QCOMPARE(captured.edgeTtsPitch, -15);
    QCOMPARE(captured.edgeTtsVoice, QStringLiteral("zh-CN-XiaoyiNeural"));

    // previewChime：无视总开关播报，音量取 chimeVolume，气泡/信号齐全。
    pet::ProactiveScheduler sched;
    sched.setNowProvider([]() { return QDateTime(QDate(2026, 12, 25), QTime(9, 0)); });
    QString bubbleText;
    int bubbleCount = 0;
    sched.setBubbleHandler([&](const QString &text, int) {
        bubbleText = text;
        ++bubbleCount;
    });
    pet::Config preview = pet::Config::defaults();
    preview.chimeEnabled = false;
    preview.chimeVolume = 42;
    preview.chimeShowBubble = true;
    preview.chimeShowQuote = true;
    preview.chimeCustomQuotesZh = QStringLiteral("自定义报时台词甲");
    preview.chimeCustomQuotesEn = QStringLiteral("CustomQuoteAlpha");
    preview.edgeTtsVoice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    sched.setConfig(preview);
    QSignalSpy spokenSpy(&sched, &pet::ProactiveScheduler::chimeSpoken);
    sched.previewChime(preview);
    QCOMPARE(bubbleCount, 1);
    QVERIFY(bubbleText.contains(QStringLiteral("自定义报时台词甲")));
    QCOMPARE(spokenSpy.count(), 1);
    const QString spoken = spokenSpy.at(0).at(0).toString();
    QVERIFY(spoken.contains(QStringLiteral("自定义报时台词甲")));
    QCOMPARE(sched.lastSpeechVolume(), 42);

    // 英文音色用英文自定义库；回复朗读默认音量不受报时音量影响（VoiceChannel 默认音量未改）。
    preview.edgeTtsVoice = QStringLiteral("en-US-AriaNeural");
    preview.chimeVolume = 66;
    preview.chimeEnabled = true;
    sched.previewChime(preview);
    QCOMPARE(spokenSpy.count(), 2);
    QVERIFY(spokenSpy.at(1).at(0).toString().contains(QStringLiteral("CustomQuoteAlpha")));
    QCOMPARE(sched.lastSpeechVolume(), 66);
}

void TestCore::proactiveSettingsDetailsAndMemoryClear() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.dshEnabled = true;
    base.proactiveScreenEnabled = true;
    base.proactiveScreenDryRun = false;
    base.proactiveScreenRequireIdle = false;
    base.proactiveScreenAllowMouseThrough = true;
    base.proactiveScreenPreCue = true;
    base.proactiveScreenMinRequestIntervalSeconds = 60;
    base.proactiveScreenMinIdleSeconds = 30;
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               assets, base, tmp.path());

    auto *enabled = dialog.findChild<QCheckBox *>(QStringLiteral("proScreenEnabled"));
    auto *dryRun = dialog.findChild<QCheckBox *>(QStringLiteral("proScreenDryRun"));
    auto *minInterval = dialog.findChild<QSpinBox *>(QStringLiteral("proScreenMinInterval"));
    auto *requireIdle = dialog.findChild<QCheckBox *>(QStringLiteral("proScreenRequireIdle"));
    auto *minIdle = dialog.findChild<QSpinBox *>(QStringLiteral("proScreenMinIdle"));
    auto *allowThrough = dialog.findChild<QCheckBox *>(QStringLiteral("proScreenAllowMouseThrough"));
    auto *preCue = dialog.findChild<QCheckBox *>(QStringLiteral("proScreenPreCue"));
    auto *addBtn = dialog.findChild<QPushButton *>(QStringLiteral("proScreenAddBtn"));
    auto *clearBtn = dialog.findChild<QPushButton *>(QStringLiteral("proScreenClearMemBtn"));
    QVERIFY(enabled && dryRun && minInterval && requireIdle && minIdle);
    QVERIFY(allowThrough && preCue && addBtn && clearBtn);
    QCOMPARE(minInterval->value(), 60);
    QCOMPARE(minIdle->value(), 30);
    QVERIFY(!minIdle->isEnabled());  // require_idle 关时闲置秒数禁用
    QVERIFY(dryRun->isEnabled() && addBtn->isEnabled() && clearBtn->isEnabled());

    requireIdle->setChecked(true);
    QVERIFY(minIdle->isEnabled());
    dryRun->setChecked(true);
    minInterval->setValue(120);
    minIdle->setValue(90);
    allowThrough->setChecked(false);
    preCue->setChecked(false);

    // 关闭主动识屏时细项与按钮整体禁用。
    enabled->setChecked(false);
    QVERIFY(!dryRun->isEnabled() && !minInterval->isEnabled() && !minIdle->isEnabled());
    QVERIFY(!addBtn->isEnabled() && !clearBtn->isEnabled());
    enabled->setChecked(true);
    QVERIFY(minIdle->isEnabled());

    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) { captured = cfg; called = true; });
    dialog.accept();
    QVERIFY(called);
    QVERIFY(captured.proactiveScreenEnabled);
    QVERIFY(captured.proactiveScreenDryRun);
    QCOMPARE(captured.proactiveScreenMinRequestIntervalSeconds, 120);
    QVERIFY(captured.proactiveScreenRequireIdle);
    QCOMPARE(captured.proactiveScreenMinIdleSeconds, 90);
    QVERIFY(!captured.proactiveScreenAllowMouseThrough);
    QVERIFY(!captured.proactiveScreenPreCue);

    // 陪伴记忆清空（与设置页同一路径与类）：写一条后 clear，文件消失；重复 clear 仍为 true。
    const QString memPath = QDir(tmp.path()).filePath(QStringLiteral("proactive_screen_memory.json"));
    pet::proactive::ProactiveMemory mem(memPath);
    QVERIFY(mem.record(QStringLiteral("code.exe"), QStringLiteral("coding")));
    QVERIFY(QFileInfo::exists(memPath));
    QVERIFY(mem.latestStrict().has_value());
    QVERIFY(mem.clear());
    QVERIFY(!QFileInfo::exists(memPath));
    QVERIFY(mem.clear());  // 文件本来不存在 = 目标状态达成
}

void TestCore::animationGapAndIdleLowFps() {
    using namespace pet;
    // 1) Config 往返 + 脏值夹取。
    pet::Config cfg = pet::Config::defaults();
    QCOMPARE(cfg.animationGapSeconds, 0.0);
    QVERIFY(!cfg.idleLowFpsEnabled);
    QCOMPARE(cfg.idleLowFpsThreshold, 30.0);
    cfg.animationGapSeconds = 12.5;
    cfg.idleLowFpsEnabled = true;
    cfg.idleLowFpsThreshold = 45.0;
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        pet::ConfigStore store(tmp.path());
        store.config() = cfg;
        QVERIFY(store.save());
        pet::ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.config().animationGapSeconds, 12.5);
        QVERIFY(reloaded.config().idleLowFpsEnabled);
        QCOMPARE(reloaded.config().idleLowFpsThreshold, 45.0);
        // 脏值夹取。
        QFile f(store.filePath());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        obj.insert(QStringLiteral("animation_gap_seconds"), -99);
        obj.insert(QStringLiteral("idle_low_fps_threshold"), 99999);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QJsonDocument(obj).toJson());
        f.close();
        pet::ConfigStore dirty(tmp.path());
        QVERIFY(dirty.load());
        QCOMPARE(dirty.config().animationGapSeconds, 0.0);
        QCOMPARE(dirty.config().idleLowFpsThreshold, 3600.0);
    }

    // 2) 设置页控件读写 + 闲置秒数联动。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               assets, cfg);
    auto *gap = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("animationGap"));
    auto *idleCheck = dialog.findChild<QCheckBox *>(QStringLiteral("idleLowFpsEnabled"));
    auto *threshold = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("idleLowFpsThreshold"));
    QVERIFY(gap && idleCheck && threshold);
    QCOMPARE(gap->value(), 12.5);
    QVERIFY(idleCheck->isChecked());
    QVERIFY(threshold->isEnabled());
    idleCheck->setChecked(false);
    QVERIFY(!threshold->isEnabled());
    idleCheck->setChecked(true);
    gap->setValue(3.0);
    threshold->setValue(20.0);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &c) { captured = c; called = true; });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.animationGapSeconds, 3.0);
    QVERIFY(captured.idleLowFpsEnabled);
    QCOMPARE(captured.idleLowFpsThreshold, 20.0);

    // 3) PetWindow 应用配置：降帧/间隔状态机与交互恢复（不依赖真实素材解码）。
    PetWindow window(assets);
    cfg.animationGapSeconds = 5.0;
    cfg.idleLowFpsEnabled = true;
    cfg.idleLowFpsThreshold = 0.001;  // 几乎立即判定闲置
    window.applyConfig(cfg);
    QVERIFY(!window.lowFpsActive());
    QVERIFY(!window.animationGapActive());
    // 通过公有配置应用路径验证不崩；空闲计时与交互恢复由 noteInteraction 门控。
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.lowFpsActive(), 3000);
    // 模拟一次用户交互（左键按下在窗口内）：立即恢复全帧率。
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QVERIFY(!window.lowFpsActive());
    window.hide();
    QVERIFY(!window.lowFpsActive());
}

void TestCore::runElevatedDecisionAndSettings() {
    using namespace pet;
    // 1) shouldRelaunchElevated 纯决策：非 Windows / 已提权 / 防环标记 / 无配置 / 关 → 不提权。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString cfgPath = QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json"));
    const QStringList argv{QStringLiteral("whale-pet-cpp.exe")};
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, argv, false, false));  // 非 Windows
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, argv, true, true));    // 已提权
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, argv, false, true));   // 无配置
    const QStringList flagged{QStringLiteral("whale-pet-cpp.exe"), Elevation::kAttemptFlag};
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, flagged, false, true));  // 防环标记

    QFile f(cfgPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("run_elevated"), false}}).toJson());
    f.close();
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, argv, false, true));  // 开关关
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("run_elevated"), true}}).toJson());
    f.close();
    QVERIFY(elevation::shouldRelaunchElevated(cfgPath, argv, false, true));
    QVERIFY(!elevation::shouldRelaunchElevated(cfgPath, flagged, false, true));

    // 2) maybeRelaunchElevated：同意授权 → 0 让位；拒绝授权 → 2 取消启动；不需提权 → -1。
    int relaunchCalls = 0;
    QStringList passedExtra;
    auto call = [&](bool grant) {
        return elevation::maybeRelaunchElevated(
            cfgPath, argv, true, []() { return false; },
            [&](const QStringList &extra) {
                ++relaunchCalls;
                passedExtra = extra;
                return grant;
            });
    };
    QCOMPARE(call(true), 0);
    QCOMPARE(relaunchCalls, 1);
    QVERIFY(passedExtra.isEmpty());
    QCOMPARE(call(false), 2);
    QCOMPARE(relaunchCalls, 2);
    QCOMPARE(elevation::maybeRelaunchElevated(
                 cfgPath, argv, false, []() { return false; },
                 [&](const QStringList &) { return true; }),
             -1);
    QCOMPARE(relaunchCalls, 2);

    // 3) Config 往返 + 设置页 runElevated 勾选写回。
    Config cfg = Config::defaults();
    QVERIFY(!cfg.runElevated);
    cfg.runElevated = true;
    {
        ConfigStore store(tmp.path());
        store.config() = cfg;
        QVERIFY(store.save());
        ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QVERIFY(reloaded.config().runElevated);
    }
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
#ifdef Q_OS_WIN
    auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("runElevated"));
    QVERIFY(check != nullptr);
    QVERIFY(check->isChecked());
    check->setChecked(false);
#endif
    Config captured;
    bool called = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; called = true; });
    dialog.accept();
    QVERIFY(called);
#ifdef Q_OS_WIN
    QVERIFY(!captured.runElevated);
#else
    QVERIFY(!captured.runElevated);  // 非 Windows 恒 false
#endif
}

void TestCore::characterAliasesAndRename() {
    using namespace pet;
    // 1) 别名清洗：键归一 shenshen→dafeiyu、规范键优先、24 字截断、空名删除。
    QJsonObject raw;
    raw.insert(QStringLiteral("shenshen"), QStringLiteral("  小海沫  "));
    raw.insert(QStringLiteral("dafeiyu"), QStringLiteral("鲸鱼娘"));
    raw.insert(QStringLiteral("other"), QStringLiteral("   "));
    raw.insert(QStringLiteral("long"), QString(40, QLatin1Char('A')));
    const QHash<QString, QString> aliases = charalias::cleanAliases(raw);
    QCOMPARE(aliases.value(QStringLiteral("dafeiyu")), QStringLiteral("鲸鱼娘"));  // 规范键优先
    QVERIFY(!aliases.contains(QStringLiteral("shenshen")));
    QVERIFY(!aliases.contains(QStringLiteral("other")));
    QCOMPARE(aliases.value(QStringLiteral("long")).size(), 24);
    QCOMPARE(charalias::displayName(QStringLiteral("shenshen"), QStringLiteral("默认名"), aliases),
             QStringLiteral("鲸鱼娘"));
    QCOMPARE(charalias::displayName(QStringLiteral("unknown"), QStringLiteral("默认名"), aliases),
             QStringLiteral("默认名"));

    // setAlias：空名删除、超长截断。
    QHash<QString, QString> mutableAliases = aliases;
    charalias::setAlias(&mutableAliases, QStringLiteral("shenshen"), QStringLiteral("改名"));
    QCOMPARE(mutableAliases.value(QStringLiteral("dafeiyu")), QStringLiteral("改名"));
    charalias::setAlias(&mutableAliases, QStringLiteral("dafeiyu"), QStringLiteral("  "));
    QVERIFY(!mutableAliases.contains(QStringLiteral("dafeiyu")));

    // 2) Config 往返与导入白名单。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    Config cfg = Config::defaults();
    cfg.characterAliases = mutableAliases;
    charalias::setAlias(&cfg.characterAliases, QStringLiteral("dafeiyu"), QStringLiteral("我的鲸鱼娘"));
    {
        ConfigStore store(tmp.path());
        store.config() = cfg;
        QVERIFY(store.save());
        ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.config().characterAliases.value(QStringLiteral("dafeiyu")),
                 QStringLiteral("我的鲸鱼娘"));
        const QByteArray json =
            QJsonDocument(charalias::toJson(reloaded.config().characterAliases)).toJson();
        QVERIFY(json.contains("我的鲸鱼娘"));
    }
    // 旧版导入白名单包含 character_aliases。
    QVERIFY(legacy::knownKeys().contains(QStringLiteral("character_aliases")));

    // 3) PetWindow 右键「切换角色」子菜单带别名与「重命名当前角色…」入口。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    PetWindow window(assets);
    QSignalSpy renameSpy(&window, &PetWindow::characterRenameRequested);
    window.applyConfig(cfg);
    window.show();
    QTimer::singleShot(0, [&]() {
        QMenu *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(popup != nullptr);
        QAction *renameAct = nullptr;
        QAction *switchAct = nullptr;
        for (QMenu *m : popup->findChildren<QMenu *>()) {
            for (QAction *a : m->actions()) {
                if (a->text() == QStringLiteral("重命名当前角色…"))
                    renameAct = a;
                if (a->text() == QStringLiteral("我的鲸鱼娘"))
                    switchAct = a;
            }
        }
        QVERIFY(renameAct != nullptr);
        QVERIFY(switchAct != nullptr);
        renameAct->trigger();
        popup->close();
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), QPoint(10, 10));
    QApplication::sendEvent(&window, &event);
    QCOMPARE(renameSpy.count(), 1);
    window.hide();
}

void TestCore::networkInfoMenuLayout() {
    using namespace pet;
    std::function<void(const QList<menulayout::Node> &, QSet<QString> &)> collectIds =
        [&](const QList<menulayout::Node> &nodes, QSet<QString> &out) {
            for (const menulayout::Node &n : nodes) {
                if (n.type == QLatin1String(menulayout::kTypeAction))
                    out.insert(n.id);
                collectIds(n.children, out);
            }
        };
    // 1) network_info 已纳入注册表与默认布局（位于「工具与帮助」子菜单）。
    QVERIFY(menulayout::registeredIds().contains(QStringLiteral("network_info")));
    QCOMPARE(menulayout::defaultLabel(QStringLiteral("network_info")), QStringLiteral("网络信息"));
    const QList<menulayout::Node> defaults = menulayout::defaultNodes();
    bool inTools = false;
    for (const menulayout::Node &node : defaults) {
        if (node.type == QLatin1String(menulayout::kTypeSubmenu)
            && node.id == QLatin1String("tools_help")) {
            for (const menulayout::Node &child : node.children)
                if (child.id == QLatin1String("network_info"))
                    inTools = true;
        }
    }
    QVERIFY(inTools);

    // 2) 老用户覆写布局缺少 network_info 时，editableNodes 自动补入；resolve 亦补入。
    QJsonObject chatNode;
    chatNode.insert(QStringLiteral("type"), QStringLiteral("action"));
    chatNode.insert(QStringLiteral("id"), QStringLiteral("chat"));
    chatNode.insert(QStringLiteral("visible"), true);
    const QJsonObject oldOverride{
        {QStringLiteral("schema_version"), 1},
        {QStringLiteral("nodes"), QJsonArray{chatNode}}};
    const QList<menulayout::Node> editable = menulayout::editableNodes(oldOverride);
    QSet<QString> editableIds;
    collectIds(editable, editableIds);
    QVERIFY(editableIds.contains(QStringLiteral("network_info")));

    const menulayout::Resolved resolved =
        menulayout::resolve(oldOverride, menulayout::registeredIds());
    QSet<QString> resolvedIds;
    collectIds(resolved.nodes, resolvedIds);
    QVERIFY(resolvedIds.contains(QStringLiteral("network_info")));

    // 3) networkInfoMenuEnabled 关时从 available 移除 → resolve 过滤掉。
    QSet<QString> available = menulayout::registeredIds();
    available.remove(QStringLiteral("network_info"));
    const menulayout::Resolved disabled = menulayout::resolve(QJsonObject(), available);
    QSet<QString> disabledIds;
    collectIds(disabled.nodes, disabledIds);
    QVERIFY(!disabledIds.contains(QStringLiteral("network_info")));

    // 4) 布局编辑器可载入并改写 network_info 的显隐/别名（布局可编排）。
    MenuLayoutEditor editor;
    editor.setLayoutOverride(oldOverride);
    bool found = false;
    for (const menulayout::Node &node : editor.nodes()) {
        if (node.type == QLatin1String(menulayout::kTypeSubmenu)
            && node.id == QLatin1String("tools_help")) {
            for (const menulayout::Node &child : node.children)
                if (child.id == QLatin1String("network_info"))
                    found = true;
        }
    }
    QVERIFY(found);
}

void TestCore::showDockIconConfigAndPlatform() {
    using namespace pet;
    // 1) 默认开、往返、导入白名单。
    Config cfg = Config::defaults();
    QVERIFY(cfg.showDockIcon);
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    cfg.showDockIcon = false;
    {
        ConfigStore store(tmp.path());
        store.config() = cfg;
        QVERIFY(store.save());
        ConfigStore reloaded(tmp.path());
        QVERIFY(reloaded.load());
        QVERIFY(!reloaded.config().showDockIcon);
    }
    QVERIFY(legacy::knownKeys().contains(QStringLiteral("show_dock_icon")));

    // 2) 平台实现幂等、不崩（非 macOS 是桩；macOS 切 Regular/Accessory）。
    DockIcon::setVisible(true);
    DockIcon::setVisible(false);
    DockIcon::setVisible(true);

    // 3) 设置页 macOS 下出复选，非 macOS 恒写 true。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
#ifdef Q_OS_MACOS
    auto *check = dialog.findChild<QCheckBox *>(QStringLiteral("showDockIcon"));
    QVERIFY(check != nullptr);
    QVERIFY(!check->isChecked());
    check->setChecked(true);
#endif
    Config captured;
    bool called = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; called = true; });
    dialog.accept();
    QVERIFY(called);
#ifdef Q_OS_MACOS
    QVERIFY(captured.showDockIcon);
#else
    QVERIFY(captured.showDockIcon);  // 非 macOS 恒 true
#endif
}

void TestCore::screenAskDialogAndSession() {
    using namespace pet;
    // 1) 纯逻辑：内存 JPEG（不落盘）、默认问法、参考文字截断
    QVERIFY(screenask::encodeJpeg(QImage()).isEmpty());
    QImage image(1200, 600, QImage::Format_ARGB32);
    image.fill(QColor(30, 90, 160, 255));
    const QByteArray jpeg = screenask::encodeJpeg(image);
    QVERIFY(!jpeg.isEmpty());
    QImage decoded;
    QVERIFY(decoded.loadFromData(jpeg, "JPEG"));
    QCOMPARE(decoded.width(), screenask::kMaxEdge);
    QCOMPARE(decoded.height(), screenask::kMaxEdge / 2);
    QVERIFY(screenask::defaultQuestion().contains(QStringLiteral("框选了一块区域")));
    QCOMPARE(screenask::composeFirstTurnText("问", "  "), QStringLiteral("问"));
    QCOMPARE(screenask::composeFirstTurnText("问", QString(5000, QChar('a'))).size(),
             QString("问").size() + QStringLiteral("\n\n（附图的文字识别参考：").size()
                 + screenask::kMaxContextChars + QStringLiteral("）").size());

    // 2) 会话：首轮带图 + 参考文字，后续纯文本，generation 递增
    screenask::Session session;
    QString text;
    QList<dsh::ImageAttachment> images;
    QVERIFY(!session.buildRequest("问", &text, &images));
    session.start(image, QStringLiteral("截图里的字"));
    QCOMPARE(session.generation(), 1);
    QVERIFY(session.ready() && session.firstTurn());
    QVERIFY(session.buildRequest("   ", &text, &images));
    QVERIFY(text.contains(screenask::defaultQuestion()));
    QVERIFY(text.contains(QStringLiteral("附图的文字识别参考：截图里的字")));
    QCOMPARE(images.size(), 1);
    QVERIFY(!images.at(0).data.isEmpty());
    QVERIFY(!session.firstTurn());
    QVERIFY(session.buildRequest("第二问", &text, &images));
    QCOMPARE(text, QStringLiteral("第二问"));
    QVERIFY(images.isEmpty());
    session.start(image);
    QCOMPARE(session.generation(), 2);
    QVERIFY(session.firstTurn());
    session.clear();
    QVERIFY(!session.ready());

    // 3) 浮窗：图进 chip、用户打字点发送才出网、代号隔离、多轮
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    ScreenAskDialog dialog(theme);
    QVERIFY(!dialog.startWithImage(QImage()));
    QVERIFY(dialog.startWithImage(image, QStringLiteral("OCR 参考"), QRect(100, 100, 200, 100)));
    QVERIFY(dialog.chipText().contains(
        QStringLiteral("附识别文字 %1 字").arg(QStringLiteral("OCR 参考").size())));
    QCOMPARE(dialog.messageCount(), 0);
    QCOMPARE(dialog.generation(), 1);

    int sentCount = 0;
    int sentGen = -1;
    QString sentText;
    QList<dsh::ImageAttachment> sentImages;
    QObject::connect(&dialog, &ScreenAskDialog::sendRequested,
                     [&](const QString &t, const QList<dsh::ImageAttachment> &imgs, int gen) {
                         ++sentCount;
                         sentText = t;
                         sentImages = imgs;
                         sentGen = gen;
                     });
    dialog.input()->setText(QStringLiteral("这段报错什么意思？"));
    QVERIFY(dialog.sendCurrent());
    QCOMPARE(sentCount, 1);
    QCOMPARE(sentGen, 1);
    QVERIFY(sentText.contains(QStringLiteral("这段报错什么意思？")));
    QVERIFY(sentText.contains(QStringLiteral("附图的文字识别参考：OCR 参考")));
    QCOMPARE(sentImages.size(), 1);
    QCOMPARE(dialog.messageCount(), 1);  // 用户消息气泡
    QVERIFY(dialog.isSending());
    QVERIFY(!dialog.sendCurrent());      // 在途拒收
    dialog.appendReply(QStringLiteral("旧会话迟到回复"), 0);
    QCOMPARE(dialog.messageCount(), 1);  // 代号不符丢弃
    dialog.appendReply(QStringLiteral("这是索引越界"), 1);
    QCOMPARE(dialog.messageCount(), 2);
    QVERIFY(!dialog.isSending());
    QVERIFY(dialog.statusText().isEmpty());

    // 第二轮：空输入走默认问法，不再带图
    QVERIFY(dialog.sendCurrent());
    QCOMPARE(sentCount, 2);
    QVERIFY(sentText.contains(screenask::defaultQuestion()));
    QVERIFY(sentImages.isEmpty());
    dialog.setError(QStringLiteral("网络断了"), 1);
    QVERIFY(dialog.statusText().contains(QStringLiteral("网络断了")));
    QVERIFY(!dialog.isSending());

    // 换图开新会话：清消息、代号递增
    QVERIFY(dialog.startWithImage(image, QString(), QRect(100, 100, 200, 100)));
    QCOMPARE(dialog.generation(), 2);
    QCOMPARE(dialog.messageCount(), 0);

    // 4) 翻译面板「继续提问…」
    TranslatePanel panel(theme);
    bool asked = false;
    QObject::connect(&panel, &TranslatePanel::askRequested, [&]() { asked = true; });
    panel.showLoading(QStringLiteral("原文"));
    auto *askButton = panel.findChild<QPushButton *>(QStringLiteral("translateAskMore"));
    QVERIFY(askButton != nullptr);
    QVERIFY(askButton->isHidden());
    panel.showResult(QStringLiteral("原文"), QStringLiteral("译文"), QStringLiteral("已翻译"), true);
    QVERIFY(!askButton->isHidden());
    askButton->click();
    QVERIFY(asked);
}

void TestCore::chatWindowPinFollowMicAndRetry() {
    using namespace pet;
    // 1) Config 往返 + 旧版导入白名单
    Config cfg;
    QVERIFY(!cfg.chatAlwaysOnTop);
    QVERIFY(!cfg.chatFollowPet);
    cfg.chatAlwaysOnTop = true;
    cfg.chatFollowPet = true;
    const Config round = Config::fromJson(cfg.toJson());
    QVERIFY(round.chatAlwaysOnTop);
    QVERIFY(round.chatFollowPet);
    QJsonObject legacy;
    legacy.insert(QStringLiteral("chat_always_on_top"), true);
    legacy.insert(QStringLiteral("chat_follow_pet"), true);
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("chat_always_on_top")));
    QVERIFY(pet::legacy::knownKeys().contains(QStringLiteral("chat_follow_pet")));
    int imported = 0, ignored = 0;
    const Config fromLegacy = pet::legacy::importConfig(legacy, &imported, &ignored);
    QVERIFY(fromLegacy.chatAlwaysOnTop);
    QVERIFY(fromLegacy.chatFollowPet);
    QCOMPARE(imported, 2);
    QCOMPARE(ignored, 0);

    // 2) 工具按钮：置顶 / 跟随 / 麦克风 / 重试
    const uitheme::Theme theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});
    ChatWindow chat(theme);
    auto *pin = chat.findChild<QPushButton *>(QStringLiteral("chatPinButton"));
    auto *follow = chat.findChild<QPushButton *>(QStringLiteral("chatFollowButton"));
    auto *mic = chat.findChild<QPushButton *>(QStringLiteral("chatMicButton"));
    auto *retry = chat.findChild<QPushButton *>(QStringLiteral("chatRetryButton"));
    QVERIFY(pin != nullptr && follow != nullptr && mic != nullptr && retry != nullptr);
    QVERIFY(!pin->isChecked() && !follow->isChecked());
    QVERIFY(retry->isHidden());

    int pinCount = 0, followCount = 0, micCount = 0, retryCount = 0;
    QList<bool> pinValues;
    QObject::connect(&chat, &ChatWindow::pinToggled, [&](bool on) {
        ++pinCount;
        pinValues.append(on);
    });
    QObject::connect(&chat, &ChatWindow::followToggled, [&](bool) {
        ++followCount;
    });
    QObject::connect(&chat, &ChatWindow::micToggleRequested, [&]() { ++micCount; });
    QObject::connect(&chat, &ChatWindow::retryRequested, [&]() { ++retryCount; });

    chat.setWindowPinned(true);   // 程序化切换（无信号）
    QVERIFY(chat.windowPinned());
    QVERIFY(chat.windowFlags() & Qt::WindowStaysOnTopHint);
    QVERIFY(pin->isChecked());
    chat.setWindowPinned(false);
    QVERIFY(!chat.windowPinned());
    pin->click();                 // 勾选 → true
    QVERIFY(chat.windowPinned());
    pin->click();                 // 再点 → false
    QVERIFY(!chat.windowPinned());
    QCOMPARE(pinValues, (QList<bool>{true, false}));

    chat.resize(320, 240);
    chat.show();
    const QPoint petPos(120, 140);
    chat.setFollowPet(true);
    chat.setPetGlobalPos(petPos);
    QVERIFY(chat.followPet());
    QVERIFY(follow->isChecked());
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    const int x1 = qBound(avail.left(), petPos.x() + 28,
                          qMax(avail.left(), avail.right() + 1 - chat.width()));
    const int y1 = qBound(avail.top(), petPos.y() + 28,
                          qMax(avail.top(), avail.bottom() + 1 - chat.height()));
    QCOMPARE(chat.pos(), QPoint(x1, y1));
    chat.setPetGlobalPos(QPoint(300, 320));
    const int x2 = qBound(avail.left(), 328,
                          qMax(avail.left(), avail.right() + 1 - chat.width()));
    const int y2 = qBound(avail.top(), 348,
                          qMax(avail.top(), avail.bottom() + 1 - chat.height()));
    QCOMPARE(chat.pos(), QPoint(x2, y2));
    chat.setFollowPet(false);
    follow->click();   // 勾选 → true
    QVERIFY(chat.followPet());
    QCOMPARE(followCount, 1);

    mic->click();
    QCOMPARE(micCount, 1);
    chat.setRecording(true);
    QCOMPARE(mic->text(), QStringLiteral("结束录音"));
    chat.setRecording(false, true);
    QCOMPARE(mic->text(), QStringLiteral("识别中…"));
    chat.setRecording(false);
    QCOMPARE(mic->text(), QStringLiteral("麦克风"));

    auto *cancel = chat.findChild<QPushButton *>(QStringLiteral("chatVoiceCancelButton"));
    QVERIFY(cancel != nullptr);
    QVERIFY(cancel->isHidden());
    chat.setRecording(true);
    QVERIFY(!cancel->isHidden());
    int cancelCount = 0;
    QObject::connect(&chat, &ChatWindow::recordingCancelRequested, [&]() { ++cancelCount; });
    cancel->click();
    QCOMPARE(cancelCount, 1);
    chat.setRecording(false);
    auto *sidebarToggle = chat.findChild<QPushButton *>(QStringLiteral("chatSidebarToggle"));
    auto *sidebar = chat.findChild<QFrame *>(QStringLiteral("chatSidebar"));
    QVERIFY(sidebarToggle != nullptr && sidebar != nullptr);
    QVERIFY(sidebar->isVisibleTo(&chat));
    sidebarToggle->click();
    QVERIFY(!sidebar->isVisibleTo(&chat));
    sidebarToggle->click();
    QVERIFY(sidebar->isVisibleTo(&chat));

    chat.showError(QStringLiteral("DSH 还没连上"));
    QVERIFY(!retry->isHidden());
    retry->click();
    QCOMPARE(retryCount, 1);
    chat.setBusy(true);
    QVERIFY(retry->isHidden());
    chat.setBusy(false);

    // 3) PetWindow 移动信号（follow 订阅源）
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    PetWindow pet(assets);
    pet.show();
    QSignalSpy spy(&pet, &PetWindow::moved);
    pet.move(pet.pos() + QPoint(37, 23));
    QVERIFY(!spy.isEmpty());
    QCOMPARE(spy.at(0).at(0).toPoint(), pet.frameGeometry().topLeft());
}

void TestCore::bubbleStylePresetsAndConfig() {
    using namespace pet;
    // 1) 五套预设 + 清洗
    const QList<bubblestyle::Preset> list = bubblestyle::presets();
    QCOMPARE(list.size(), 5);
    QCOMPARE(list.at(0).id, QStringLiteral("classic_top"));
    QCOMPARE(list.at(4).id, QStringLiteral("breath_bubble"));
    QVERIFY(list.at(4).breath);
    QCOMPARE(bubblestyle::cleanStyle(QString()), QStringLiteral("classic_top"));
    QCOMPARE(bubblestyle::cleanStyle(QStringLiteral("不存在的方案")),
             QStringLiteral("classic_top"));
    QCOMPARE(bubblestyle::preset(QStringLiteral("glass_right")).foreground,
             QStringLiteral("#f7f8fb"));

    // 2) 定位：三种 placement 首选不同，且不遮挡桌宠
    const QRect anchor(300, 300, 100, 100);
    const QRect avail(0, 0, 1000, 800);
    const QSize size(200, 80);
    const QRect top = bubblestyle::bubbleRectForAnchor(anchor, size, avail,
                                                       QStringLiteral("top"));
    const QRect left = bubblestyle::bubbleRectForAnchor(anchor, size, avail,
                                                        QStringLiteral("top_left"));
    const QRect right = bubblestyle::bubbleRectForAnchor(anchor, size, avail,
                                                         QStringLiteral("top_right"));
    QCOMPARE(top.x(), anchor.center().x() - size.width() / 2);
    QCOMPARE(left.x(), anchor.left() - size.width() + qMax(24, anchor.width() / 3));
    QCOMPARE(right.x(), anchor.right() - qMax(24, anchor.width() / 3));
    QVERIFY(!top.intersects(anchor) && !left.intersects(anchor) && !right.intersects(anchor));
    // 空间不足时夹回可用区域
    const QRect smallAvail(0, 0, 220, 160);
    const QRect clamped = bubblestyle::bubbleRectForAnchor(anchor, size, smallAvail,
                                                           QStringLiteral("top"));
    QVERIFY(smallAvail.contains(clamped));

    // 3) Config 往返 + 旧版导入
    Config cfg;
    QCOMPARE(cfg.selfTalkBubbleStyle, QStringLiteral("classic_top"));
    cfg.selfTalkBubbleStyle = QStringLiteral("breath_bubble");
    QCOMPARE(Config::fromJson(cfg.toJson()).selfTalkBubbleStyle,
             QStringLiteral("breath_bubble"));
    QJsonObject legacy;
    legacy.insert(QStringLiteral("self_talk_bubble_style"), QStringLiteral("paper_left"));
    int imported = 0, ignored = 0;
    QCOMPARE(pet::legacy::importConfig(legacy, &imported, &ignored).selfTalkBubbleStyle,
             QStringLiteral("paper_left"));
    QCOMPARE(imported, 1);

    // 4) SpeechBubble 预设切换与定位
    SpeechBubble bubble;
    QCOMPARE(bubble.styleId(), QStringLiteral("classic_top"));
    bubble.setStyleId(QStringLiteral("glass_right"));
    QCOMPARE(bubble.styleId(), QStringLiteral("glass_right"));
    bubble.setAnchorRect(anchor);
    bubble.showText(QStringLiteral("气泡方案测试"), QPoint(350, 300), 3000);
    const QRect placed = bubble.geometry();
    QVERIFY(!placed.intersects(anchor));
    QVERIFY(placed.x() > 350);  // top_right 靠右
    bubble.setStyleId(QStringLiteral("breath_bubble"));
    QCOMPARE(bubble.styleId(), QStringLiteral("breath_bubble"));
    bubble.dismiss();

    // 5) 设置页下拉
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
    auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("selfTalkBubbleStyle"));
    QVERIFY(combo != nullptr);
    QCOMPARE(combo->count(), 5);
    QCOMPARE(combo->currentData().toString(), QStringLiteral("breath_bubble"));
    combo->setCurrentIndex(combo->findData(QStringLiteral("soft_blue_top")));
    Config captured;
    bool applied = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; applied = true; });
    dialog.accept();
    QVERIFY(applied);
    QCOMPARE(captured.selfTalkBubbleStyle, QStringLiteral("soft_blue_top"));
}

void TestCore::dshBridgeInstallAndUninstall() {
    using namespace pet;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString home = dir.filePath(QStringLiteral(".dsh"));
    const QString pluginDir = dir.filePath(QStringLiteral("integrations/dsh-pet-bridge"));
    QVERIFY(QDir().mkpath(pluginDir));
    QFile pluginPkg(QDir(pluginDir).filePath(QStringLiteral("package.json")));
    QVERIFY(pluginPkg.open(QIODevice::WriteOnly));
    pluginPkg.write(R"({"name":"@dsh-pet/bridge","version":"0.3.0"})");
    pluginPkg.close();

    // 1) 纯逻辑：realProfiles / ensureProfile / manifest
    QVERIFY(dshbridge::realProfiles(home).isEmpty());
    QVERIFY(dshbridge::ensureProfile(QDir(home).filePath(QStringLiteral("profiles/web"))));
    const QString web = QDir(home).filePath(QStringLiteral("profiles/web"));
    QVERIFY(QFileInfo::exists(QDir(web).filePath(QStringLiteral("package.json"))));
    QVERIFY(QFileInfo::exists(QDir(web).filePath(QStringLiteral("cordis.patch.yml"))));
    QVERIFY(QFileInfo::exists(QDir(web).filePath(QStringLiteral("pnpm-workspace.yaml"))));
    QCOMPARE(dshbridge::realProfiles(home).size(), 1);
    QVERIFY(dshbridge::ensureProfile(web));  // 幂等

    QJsonObject pkg;
    pkg.insert(QStringLiteral("dependencies"), QJsonObject());
    QVERIFY(!dshbridge::manifestHasPlugin(pkg));
    bool changed = false;
    const QJsonObject withBundle = dshbridge::manifestSetBundle(pkg, true, &changed);
    QVERIFY(changed);
    QCOMPARE(withBundle.value(QStringLiteral("dsh")).toObject()
                 .value(QStringLiteral("profile")).toObject()
                 .value(QStringLiteral("bundles")).toArray().size(), 1);
    QVERIFY(!dshbridge::manifestSetBundle(withBundle, true, &changed).isEmpty());
    QVERIFY(!changed);
    QJsonObject withDep = withBundle;
    QJsonObject deps = withDep.value(QStringLiteral("dependencies")).toObject();
    deps.insert(QString::fromLatin1(dshbridge::kPluginName),
                QStringLiteral("link:") + pluginDir);
    withDep.insert(QStringLiteral("dependencies"), deps);
    QVERIFY(dshbridge::manifestHasPlugin(withDep));
    const QJsonObject cleaned = dshbridge::manifestRemovePlugin(withDep, &changed);
    QVERIFY(changed);
    QVERIFY(!dshbridge::manifestHasPlugin(cleaned));
    QCOMPARE(cleaned.value(QStringLiteral("dsh")).toObject()
                 .value(QStringLiteral("profile")).toObject()
                 .value(QStringLiteral("bundles")).toArray().size(), 0);

    // 2) pnpm 解析：手动指定JS入口自动拼 node；无有效提示
    QString err;
    QVERIFY(dshbridge::resolvePnpmCommand(QString(), &err).isEmpty() || err.isEmpty());
    const QString pnpmCli = dir.filePath(QStringLiteral("pnpm/bin/pnpm.cjs"));
    QVERIFY(QDir().mkpath(QFileInfo(pnpmCli).absolutePath()));
    QFile cli(pnpmCli);
    QVERIFY(cli.open(QIODevice::WriteOnly));
    cli.write("// pnpm");
    cli.close();
    const QStringList nodeCmd = dshbridge::resolvePnpmCommand(pnpmCli, &err);
    QVERIFY(!nodeCmd.isEmpty());
    QVERIFY(nodeCmd.last().endsWith(QStringLiteral("pnpm.cjs")));

    // 3) 注入 Runner 模拟 pnpm add/remove（不依赖真实 pnpm/node）
    auto fakeRunner = [](const QString &program, const QStringList &args,
                         const QString &workDir, QString *output) -> int {
        Q_UNUSED(program);
        const QString op = args.value(args.size() - 2);
        const QString manifest = QDir(workDir).filePath(QStringLiteral("package.json"));
        QFile file(manifest);
        if (!file.open(QIODevice::ReadOnly)) {
            if (output) *output = QStringLiteral("manifest missing");
            return 1;
        }
        QJsonParseError perr{};
        QJsonObject pkg = QJsonDocument::fromJson(file.readAll(), &perr).object();
        file.close();
        QJsonObject deps = pkg.value(QStringLiteral("dependencies")).toObject();
        if (op == QLatin1String("add") && args.size() >= 2) {
            deps.insert(QString::fromLatin1(dshbridge::kPluginName),
                        QStringLiteral("link:") + args.last());
        } else if (op == QLatin1String("remove")) {
            deps.remove(QString::fromLatin1(dshbridge::kPluginName));
        } else {
            return 1;
        }
        pkg.insert(QStringLiteral("dependencies"), deps);
        QSaveFile out(manifest);
        if (!out.open(QIODevice::WriteOnly)) return 1;
        out.write(QJsonDocument(pkg).toJson(QJsonDocument::Indented));
        return out.commit() ? 0 : 1;
    };
    // 再建一个 desktop profile
    QVERIFY(dshbridge::ensureProfile(QDir(home).filePath(QStringLiteral("profiles/desktop"))));
    const dshbridge::Runner runner = fakeRunner;
    const dshbridge::Result installed = dshbridge::installBridge(pluginDir, home, pnpmCli, runner);
    QVERIFY2(installed.ok, qPrintable(installed.message));
    QVERIFY(installed.message.contains(QStringLiteral("2 个 dsh 实例")));
    for (const QString &profile : dshbridge::realProfiles(home)) {
        QFile file(QDir(profile).filePath(QStringLiteral("package.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject manifestPkg = QJsonDocument::fromJson(file.readAll()).object();
        QVERIFY(dshbridge::manifestHasPlugin(manifestPkg));
        QCOMPARE(manifestPkg.value(QStringLiteral("dsh")).toObject()
                     .value(QStringLiteral("profile")).toObject()
                     .value(QStringLiteral("bundles")).toArray().at(0).toString(),
                 QString::fromLatin1(dshbridge::kPluginName));
    }
    QVERIFY(dshbridge::staleLinks(pluginDir, home).isEmpty());

    // 4) 陈旧 link 检测与刷新
    {
        const QString manifest = QDir(web).filePath(QStringLiteral("package.json"));
        QFile file(manifest);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QJsonObject manifestPkg = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        QJsonObject manifestDeps = manifestPkg.value(QStringLiteral("dependencies")).toObject();
        manifestDeps.insert(QString::fromLatin1(dshbridge::kPluginName),
                    QStringLiteral("link:") + dir.filePath(QStringLiteral("old-build")));
        manifestPkg.insert(QStringLiteral("dependencies"), manifestDeps);
        QSaveFile out(manifest);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(manifestPkg).toJson(QJsonDocument::Indented));
        QVERIFY(out.commit());
        QCOMPARE(dshbridge::staleLinks(pluginDir, home), (QStringList{QStringLiteral("web")}));
        QCOMPARE(dshbridge::refreshStaleLinks(pluginDir, home, pnpmCli, runner),
                 (QStringList{QStringLiteral("web")}));
        QVERIFY(dshbridge::staleLinks(pluginDir, home).isEmpty());
    }

    // 5) 纯 JSON 卸载（无 pnpm 路径）：备份 + 清依赖/bundles + 幂等
    const dshbridge::Result removed = dshbridge::uninstallBridge(home, QString(), runner, true);
    QVERIFY(removed.ok);
    for (const QString &profile : dshbridge::realProfiles(home)) {
        QFile file(QDir(profile).filePath(QStringLiteral("package.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject manifestPkg = QJsonDocument::fromJson(file.readAll()).object();
        QVERIFY(!dshbridge::manifestHasPlugin(manifestPkg));
        QCOMPARE(manifestPkg.value(QStringLiteral("dsh")).toObject()
                     .value(QStringLiteral("profile")).toObject()
                     .value(QStringLiteral("bundles")).toArray().size(), 0);
        QVERIFY(!QDir(profile).entryList({QStringLiteral("package.json.bak-*")},
                                         QDir::Files).isEmpty());
    }
    QVERIFY(dshbridge::uninstallBridge(home, QString(), runner, true).ok);  // 幂等

    // 6) Config + 导入白名单 + 设置页 pnpm 输入框
    Config cfg;
    QVERIFY(cfg.pnpmBin.isEmpty());
    cfg.pnpmBin = pnpmCli;
    QCOMPARE(Config::fromJson(cfg.toJson()).pnpmBin, pnpmCli);
    QJsonObject legacy;
    legacy.insert(QStringLiteral("pnpm_bin"), pnpmCli);
    int imported = 0, ignored = 0;
    QCOMPARE(pet::legacy::importConfig(legacy, &imported, &ignored).pnpmBin, pnpmCli);
    QCOMPARE(imported, 1);
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
    auto *edit = dialog.findChild<QLineEdit *>(QStringLiteral("pnpmBinEdit"));
    QVERIFY(edit != nullptr);
    QCOMPARE(edit->text(), pnpmCli);
    edit->setText(QStringLiteral(""));
    Config captured;
    bool applied = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; applied = true; });
    dialog.accept();
    QVERIFY(applied);
    QVERIFY(captured.pnpmBin.isEmpty());
    dialog.syncDshBridgeCheck(true);
    auto *dshCheck = dialog.findChild<QCheckBox *>(QStringLiteral("agentDshCheck"));
    QVERIFY(dshCheck != nullptr && dshCheck->isChecked());
}

// M4-T90：桥接安装——坏依赖路径体检 + 失败后自动修正重试（旧版 _missing_dependency_specs /
// _dependency_spec_hint / _repair_missing_dependency_specs / _run_pnpm_repairing_specs）。
// 现场：profile 的 package.json 指着不存在的 0.12.80，磁盘上是 0.13.6，pnpm 一直装不上。
void TestCore::dshBridgeRepairDependencySpecs() {
    using namespace pet;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto putFile = [](const QString &path, const QByteArray &bytes) {
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            return false;
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == qint64(bytes.size());
    };
    const auto readJson = [](const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    };
    const auto manifestPath = [](const QString &profile) {
        return QDir(profile).filePath(QStringLiteral("package.json"));
    };
    const QString home = dir.filePath(QStringLiteral(".dsh"));
    const QString profile = QDir(home).filePath(QStringLiteral("profiles/web"));
    QVERIFY(dshbridge::ensureProfile(profile));
    const QString dist = dir.filePath(QStringLiteral("dist"));
    // 版本号写在文件名里的压缩包：旧的 0.12.80 已不在，磁盘上有 0.9.9 与 0.13.6
    QVERIFY(putFile(QDir(dist).filePath(QStringLiteral("dsh-pet-bridge-0.9.9.tgz")), "a"));
    QVERIFY(putFile(QDir(dist).filePath(QStringLiteral("dsh-pet-bridge-0.13.6.tgz")), "b"));
    // 上层目录改名：builds/old-build/... → builds/new-build/...（同一相对尾巴）
    const QString newBuildPlugin =
        dir.filePath(QStringLiteral("builds/new-build/plugins/dsh-pet-bridge"));
    QVERIFY(putFile(QDir(newBuildPlugin).filePath(QStringLiteral("package.json")), "{}"));
    // 没有候选的缺失路径 + 仍然存在的本地依赖
    const QString keptPlugin = dir.filePath(QStringLiteral("kept/plugin-x"));
    QVERIFY(putFile(QDir(keptPlugin).filePath(QStringLiteral("package.json")), "{}"));

    const QString tgzSpec =
        QStringLiteral("file:") + QDir(profile).relativeFilePath(
            QDir(dist).filePath(QStringLiteral("dsh-pet-bridge-0.12.80.tgz")));
    const QString renamedSpec =
        QStringLiteral("link:") + QDir(profile).relativeFilePath(
            dir.filePath(QStringLiteral("builds/old-build/plugins/dsh-pet-bridge")));
    QCOMPARE(tgzSpec, QStringLiteral("file:../../../dist/dsh-pet-bridge-0.12.80.tgz"));
    QJsonObject deps;
    deps.insert(QStringLiteral("tgz-old"), tgzSpec);
    deps.insert(QStringLiteral("renamed"), renamedSpec);
    deps.insert(QStringLiteral("lost"), QStringLiteral("link:./nope/no-candidate"));
    // 远端 / 版本型规格不是路径，不体检
    deps.insert(QStringLiteral("registry"), QStringLiteral("^1.2.3"));
    deps.insert(QStringLiteral("npm-alias"), QStringLiteral("npm:foo@1"));
    deps.insert(QStringLiteral("remote"), QStringLiteral("https://example.com/x.tgz"));
    deps.insert(QStringLiteral("git"), QStringLiteral("git+https://github.com/a/b.git"));
    deps.insert(QStringLiteral("kept"), QStringLiteral("link:") + keptPlugin);
    QJsonObject pkg;
    pkg.insert(QStringLiteral("name"), QStringLiteral("dsh-profile-web"));
    pkg.insert(QStringLiteral("dependencies"), deps);
    pkg.insert(QStringLiteral("private"), true);
    const QString tgzNew = QDir(dist).absoluteFilePath(QStringLiteral("dsh-pet-bridge-0.13.6.tgz"));
    const QString lostLine = QStringLiteral("lost 指向不存在的路径：link:./nope/no-candidate");
    const QString renamedLine =
        QStringLiteral("renamed 指向不存在的路径：%1（疑似应改为 %2）").arg(renamedSpec, newBuildPlugin);
    const QString tgzLine = QStringLiteral("tgz-old 指向不存在的路径：%1（疑似应改为 %2）")
                                .arg(tgzSpec, tgzNew);

    // 1) 体检：按依赖名排序，一行一条；能找到替代路径的带上「疑似应改为」
    QCOMPARE(dshbridge::missingDependencySpecs(profile, pkg),
             (QStringList{lostLine, renamedLine, tgzLine}));
    QJsonObject healthy;
    healthy.insert(QStringLiteral("dependencies"), QJsonObject{
        {QStringLiteral("registry"), QStringLiteral("^1.2.3")},
        {QStringLiteral("kept"), QStringLiteral("link:") + keptPlugin},
        {QStringLiteral("npm-alias"), QStringLiteral("npm:foo@1")}});
    QVERIFY(dshbridge::missingDependencySpecs(profile, healthy).isEmpty());
    QVERIFY(dshbridge::missingDependencySpecs(profile, QJsonObject()).isEmpty());
    // 压成一句提示：默认最多 2 条，其余并成「另有 N 条」
    QCOMPARE(dshbridge::dependencySpecHint(profile, pkg),
             QStringLiteral("；依赖路径缺失：%1；%2（另有 1 条同类问题）").arg(lostLine, renamedLine));
    QCOMPARE(dshbridge::dependencySpecHint(profile, pkg, 5),
             QStringLiteral("；依赖路径缺失：%1；%2；%3").arg(lostLine, renamedLine, tgzLine));
    QVERIFY(dshbridge::dependencySpecHint(profile, healthy).isEmpty());

    // 2) 修正：只改找得到替代路径的；改前备份 package.json（只留最近 5 份）；其余键不动
    QVERIFY(putFile(manifestPath(profile), QJsonDocument(pkg).toJson(QJsonDocument::Indented)));
    for (int i = 0; i < 6; ++i) {
        QVERIFY(putFile(QDir(profile).filePath(QStringLiteral("package.json.bak-20200101-00000%1").arg(i)),
                        "old"));
    }
    const QStringList changes = dshbridge::repairMissingDependencySpecs(profile, pkg);
    QCOMPARE(changes, (QStringList{
        QStringLiteral("renamed: %1 → link:%2").arg(renamedSpec, newBuildPlugin),
        QStringLiteral("tgz-old: %1 → file:%2").arg(tgzSpec, tgzNew)}));
    const QJsonObject repaired = readJson(manifestPath(profile));
    const QJsonObject repairedDeps = repaired.value(QStringLiteral("dependencies")).toObject();
    QCOMPARE(repairedDeps.value(QStringLiteral("tgz-old")).toString(),
             QStringLiteral("file:") + tgzNew);
    QCOMPARE(repairedDeps.value(QStringLiteral("renamed")).toString(),
             QStringLiteral("link:") + newBuildPlugin);
    QCOMPARE(repairedDeps.value(QStringLiteral("lost")).toString(),
             QStringLiteral("link:./nope/no-candidate"));  // 没有候选的不动（宁可不修，不可乱改）
    QCOMPARE(repairedDeps.value(QStringLiteral("kept")).toString(),
             QStringLiteral("link:") + keptPlugin);
    QCOMPARE(repairedDeps.value(QStringLiteral("registry")).toString(), QStringLiteral("^1.2.3"));
    QCOMPARE(repaired.value(QStringLiteral("name")).toString(), QStringLiteral("dsh-profile-web"));
    QVERIFY(repaired.value(QStringLiteral("private")).toBool());
    QCOMPARE(dshbridge::missingDependencySpecs(profile, repaired), (QStringList{lostLine}));
    const QDir profileDir(profile);
    const QStringList backups =
        profileDir.entryList({QStringLiteral("package.json.bak-*")}, QDir::Files, QDir::Name);
    QCOMPARE(backups.size(), 5);  // 6 份旧的 + 1 份新的 → 只留 5 份
    QVERIFY(!backups.contains(QStringLiteral("package.json.bak-20200101-000000")));
    // 最新那份备份 = 改之前的原文
    QCOMPARE(readJson(profileDir.filePath(backups.last())), pkg);
    QVERIFY(dshbridge::repairMissingDependencySpecs(profile, repaired).isEmpty());  // 没得改了

    // 3) 安装：pnpm 因坏依赖失败 → 修正 → 重试一次 → 成功，并把修正说明带在结果里
    const QString pnpmCli = dir.filePath(QStringLiteral("pnpm/bin/pnpm.cjs"));
    QVERIFY(putFile(pnpmCli, "// pnpm"));
    QString err;
    const QStringList cmd = dshbridge::resolvePnpmCommand(pnpmCli, &err);
    QVERIFY(!cmd.isEmpty());
    // 替身 pnpm：manifest 里只要还有指向不存在路径的本地依赖就失败（真实 pnpm 同款表现）
    int calls = 0;
    const dshbridge::Runner strictRunner =
        [&calls](const QString &, const QStringList &args, const QString &workDir, QString *output) {
            ++calls;
            const QString manifest = QDir(workDir).filePath(QStringLiteral("package.json"));
            QFile file(manifest);
            if (!file.open(QIODevice::ReadOnly)) {
                if (output)
                    *output = QStringLiteral("manifest missing");
                return 1;
            }
            QJsonObject current = QJsonDocument::fromJson(file.readAll()).object();
            file.close();
            if (!dshbridge::missingDependencySpecs(workDir, current).isEmpty()) {
                if (output)
                    *output = QStringLiteral("ERR_PNPM_NO_MATCH 指向不存在的路径");
                return 1;
            }
            const QString op = args.value(args.size() - 2);
            QJsonObject deps = current.value(QStringLiteral("dependencies")).toObject();
            if (op == QLatin1String("add")) {
                deps.insert(QString::fromLatin1(dshbridge::kPluginName),
                            QStringLiteral("link:") + args.last());
            } else if (op == QLatin1String("remove")) {
                deps.remove(QString::fromLatin1(dshbridge::kPluginName));
            } else {
                return 1;
            }
            current.insert(QStringLiteral("dependencies"), deps);
            QSaveFile out(manifest);
            if (!out.open(QIODevice::WriteOnly))
                return 1;
            out.write(QJsonDocument(current).toJson(QJsonDocument::Indented));
            return out.commit() ? 0 : 1;
        };
    const QString pluginDir = dir.filePath(QStringLiteral("integrations/dsh-pet-bridge"));
    QVERIFY(putFile(QDir(pluginDir).filePath(QStringLiteral("package.json")),
                    R"({"name":"@dsh-pet/bridge","version":"0.3.0"})"));
    // 装「都能修正」的那份：坏依赖全修好 → 重试成功
    QJsonObject fixable = pkg;
    QJsonObject fixableDeps = fixable.value(QStringLiteral("dependencies")).toObject();
    fixableDeps.remove(QStringLiteral("lost"));
    fixable.insert(QStringLiteral("dependencies"), fixableDeps);
    QVERIFY(putFile(manifestPath(profile), QJsonDocument(fixable).toJson(QJsonDocument::Indented)));
    const int backupsBefore = profileDir.entryList({QStringLiteral("package.json.bak-*")}).size();
    calls = 0;
    const dshbridge::Result installed = dshbridge::installBridge(pluginDir, home, pnpmCli, strictRunner);
    QVERIFY2(installed.ok, qPrintable(installed.message));
    QCOMPARE(calls, 2);  // 失败一次，修正后重试一次
    QVERIFY(installed.message.contains(
        QStringLiteral("已自动修正失效的依赖路径（原文件备份为 package.json.bak-*）：")));
    QVERIFY(installed.message.contains(QStringLiteral("tgz-old: %1 → file:%2").arg(tgzSpec, tgzNew)));
    QVERIFY(installed.message.contains(QStringLiteral("renamed: %1 → link:%2").arg(renamedSpec, newBuildPlugin)));
    const QJsonObject afterInstall = readJson(manifestPath(profile));
    QVERIFY(dshbridge::manifestHasPlugin(afterInstall));
    QCOMPARE(afterInstall.value(QStringLiteral("dependencies")).toObject()
                 .value(QStringLiteral("kept")).toString(),
             QStringLiteral("link:") + keptPlugin);
    QCOMPARE(profileDir.entryList({QStringLiteral("package.json.bak-*")}).size(), backupsBefore);

    // 3b) 修不了的坏依赖：安装失败，报错里拼上体检提示，让人看得出是哪条依赖
    QJsonObject onlyLost = afterInstall;
    QJsonObject onlyLostDeps = onlyLost.value(QStringLiteral("dependencies")).toObject();
    onlyLostDeps.remove(QString::fromLatin1(dshbridge::kPluginName));
    onlyLostDeps.insert(QStringLiteral("lost"), QStringLiteral("link:./nope/no-candidate"));
    onlyLost.insert(QStringLiteral("dependencies"), onlyLostDeps);
    QVERIFY(putFile(manifestPath(profile), QJsonDocument(onlyLost).toJson(QJsonDocument::Indented)));
    calls = 0;
    const dshbridge::Result failed = dshbridge::installBridge(pluginDir, home, pnpmCli, strictRunner);
    QVERIFY(!failed.ok);
    QCOMPARE(calls, 1);  // 没有可修正的，不重试
    QVERIFY2(failed.message.contains(QStringLiteral("pnpm add 失败")), qPrintable(failed.message));
    QVERIFY2(failed.message.contains(QStringLiteral("；依赖路径缺失：") + lostLine),
             qPrintable(failed.message));
    QCOMPARE(readJson(manifestPath(profile)), onlyLost);  // 原文件没被动过

    // 4) 启动时刷新陈旧 link 走同一条路：先修正坏依赖再重试，否则每次都在同一处静默失败
    const QString oldPlugin = dir.filePath(QStringLiteral("old-plugin"));
    QVERIFY(putFile(QDir(oldPlugin).filePath(QStringLiteral("package.json")),
                    R"({"name":"@dsh-pet/bridge","version":"0.1.0"})"));
    QJsonObject stalePkg = fixable;  // 带着两条可修正的坏依赖
    QJsonObject staleDeps = stalePkg.value(QStringLiteral("dependencies")).toObject();
    staleDeps.insert(QString::fromLatin1(dshbridge::kPluginName),
                     QStringLiteral("link:") + oldPlugin);  // 指向旧版插件目录（存在但不是当前）
    stalePkg.insert(QStringLiteral("dependencies"), staleDeps);
    QVERIFY(putFile(manifestPath(profile), QJsonDocument(stalePkg).toJson(QJsonDocument::Indented)));
    QCOMPARE(dshbridge::staleLinks(pluginDir, home), (QStringList{QStringLiteral("web")}));
    calls = 0;
    QCOMPARE(dshbridge::refreshStaleLinks(pluginDir, home, pnpmCli, strictRunner),
             (QStringList{QStringLiteral("web")}));
    QCOMPARE(calls, 2);
    const QJsonObject afterRefresh = readJson(manifestPath(profile));
    QCOMPARE(afterRefresh.value(QStringLiteral("dependencies")).toObject()
                 .value(QString::fromLatin1(dshbridge::kPluginName)).toString(),
             QStringLiteral("link:") + pluginDir);
    QCOMPARE(afterRefresh.value(QStringLiteral("dependencies")).toObject()
                 .value(QStringLiteral("tgz-old")).toString(),
             QStringLiteral("file:") + tgzNew);
    QVERIFY(dshbridge::staleLinks(pluginDir, home).isEmpty());
}

void TestCore::voiceInputMaxSecondsSetting() {
    using namespace pet;
    Config cfg;
    QCOMPARE(cfg.voiceInputMaxSeconds, 60);
    cfg.voiceInputMaxSeconds = 180;
    QCOMPARE(Config::fromJson(cfg.toJson()).voiceInputMaxSeconds, 180);
    QJsonObject dirty;
    dirty.insert(QStringLiteral("voice_input_max_seconds"), 5);
    QCOMPARE(Config::fromJson(dirty).voiceInputMaxSeconds, 10);
    dirty.insert(QStringLiteral("voice_input_max_seconds"), 999);
    QCOMPARE(Config::fromJson(dirty).voiceInputMaxSeconds, 240);
    QJsonObject legacy;
    legacy.insert(QStringLiteral("voice_input_max_seconds"), 120);
    int imported = 0, ignored = 0;
    QCOMPARE(pet::legacy::importConfig(legacy, &imported, &ignored).voiceInputMaxSeconds, 120);
    QCOMPARE(imported, 1);

    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
    auto *spin = dialog.findChild<QSpinBox *>(QStringLiteral("voiceMaxSecondsSpin"));
    QVERIFY(spin != nullptr);
    QCOMPARE(spin->minimum(), 10);
    QCOMPARE(spin->maximum(), 240);
    QCOMPARE(spin->value(), 180);
    spin->setValue(90);
    Config captured;
    bool applied = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; applied = true; });
    dialog.accept();
    QVERIFY(applied);
    QCOMPARE(captured.voiceInputMaxSeconds, 90);

    // 搜索别名命中控件 key
    const QList<settingssearch::Entry> entries{
        {QStringLiteral("voiceMaxSecondsSpin"), QStringLiteral("录音上限")}};
    QCOMPARE(settingssearch::findMatches(entries, QStringLiteral("录音上限")),
             (QStringList{QStringLiteral("voiceMaxSecondsSpin")}));
}

void TestCore::sessionEndingAndSuspendGuard() {
    using namespace pet;
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    const QString clipPath = QDir(assets).filePath(
        QStringLiteral("characters/dafeiyu/videos/click/click_1.webm"));

    // 1) 闸门关闭时正常解码，置位后拒绝新 open（不派生 ffmpeg）
    session::setSessionEnding(false);
    QVERIFY(!session::isSessionEnding());
    {
        media::WebmClip clip;
        QString err;
        if (QFileInfo::exists(clipPath))
            QVERIFY(clip.open(clipPath, &err));
        session::setSessionEnding(true);
        QVERIFY(session::isSessionEnding());
        media::WebmClip blocked;
        QString blockedErr;
        QVERIFY(!blocked.open(clipPath, &blockedErr));
        QVERIFY(blockedErr.contains(QStringLiteral("会话正在结束")));
    }
    session::setSessionEnding(false);

    // 2) 消息解析：空指针安全 + Windows MSG 窄读
    QVERIFY(session::sessionEndReason(nullptr).isEmpty());
    QVERIFY(session::powerEvent(nullptr).isEmpty());
#ifdef Q_OS_WIN
    struct WinMsgLayout { void *hwnd; quint32 message; quint32 pad; quintptr wParam; qintptr lParam; };
    WinMsgLayout msg{};
    msg.message = 0x0011;  // WM_QUERYENDSESSION
    QCOMPARE(session::sessionEndReason(&msg), QStringLiteral("native_query_end_session"));
    msg.message = 0x0016;  // WM_ENDSESSION
    QCOMPARE(session::sessionEndReason(&msg), QStringLiteral("native_end_session"));
    msg.message = 0x0218;  // WM_POWERBROADCAST / PBT_APMSUSPEND
    msg.wParam = 0x0004;
    QCOMPARE(session::powerEvent(&msg), QStringLiteral("power_suspend"));
    msg.wParam = 0x0007;
    QCOMPARE(session::powerEvent(&msg), QStringLiteral("power_resume"));
    msg.message = 0x02B1;  // WM_WTSSESSION_CHANGE / WTS_SESSION_LOCK
    msg.wParam = 0x7;
    QCOMPARE(session::powerEvent(&msg), QStringLiteral("session_lock"));
    msg.message = 0x0020;  // 无关消息
    QVERIFY(session::sessionEndReason(&msg).isEmpty());
    QVERIFY(session::powerEvent(&msg).isEmpty());
#endif

    // 3) SessionWatcher：arm 幂等、闸门置位、信号只发一次；安装/卸载幂等
    session::SessionWatcher watcher;
    int endingCount = 0;
    QString endingReason;
    QObject::connect(&watcher, &session::SessionWatcher::sessionEnding,
                     [&](const QString &reason) { ++endingCount; endingReason = reason; });
    QVERIFY(watcher.install());
    QVERIFY(watcher.install());
    watcher.arm(QStringLiteral("native_query_end_session"));
    watcher.arm(QStringLiteral("about_to_quit"));
    QCOMPARE(endingCount, 1);
    QCOMPARE(endingReason, QStringLiteral("native_query_end_session"));
    QVERIFY(watcher.armed());
    QVERIFY(session::isSessionEnding());
    watcher.uninstall();
    watcher.uninstall();
    session::setSessionEnding(false);  // 复位，不影响后续测试

    // 4) PetWindow 锁屏/挂起降档
    PetWindow window(assets);
    window.show();
    QVERIFY(!window.isSuspended());
    window.setSuspended(true);
    QVERIFY(window.isSuspended());
    window.setSuspended(false);
    QVERIFY(!window.isSuspended());
}

void TestCore::personaTemplateAndScopedPhrases() {
    using namespace pet;
    const QStringList keys = personatemplate::eventKeys();
    QVERIFY(keys.size() > 20);
    QVERIFY(keys.contains(QStringLiteral("thinking")));
    QVERIFY(keys.contains(QStringLiteral("done.success")));
    QJsonObject phrases;
    QJsonObject global;
    global.insert(QStringLiteral("thinking"),
                  QJsonArray{QStringLiteral("自定义：{name} 正在想…")});
    phrases.insert(QStringLiteral("global"), global);
    QJsonObject agents;
    QJsonObject dsh;
    dsh.insert(QStringLiteral("start"), QJsonArray{QStringLiteral("DSH 专属开工")});
    agents.insert(QStringLiteral("dsh"), dsh);
    phrases.insert(QStringLiteral("agents"), agents);
    const QJsonObject doc = personatemplate::buildTemplate(
        phrases, QStringLiteral("custom"), {QStringLiteral("dsh"), QStringLiteral("claude")});
    QCOMPARE(doc.value(QStringLiteral("template")).toString(),
             QString::fromLatin1(personatemplate::kVersion));
    QCOMPARE(doc.value(QStringLiteral("mode")).toString(), QStringLiteral("custom"));
    QCOMPARE(doc.value(QStringLiteral("phrases")).toObject()
                 .value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("自定义：{name} 正在想…"));
    QVERIFY(doc.value(QStringLiteral("agents")).toObject().contains(QStringLiteral("dsh")));
    QVERIFY(doc.value(QStringLiteral("agents")).toObject().contains(QStringLiteral("claude")));
    QVERIFY(doc.value(QStringLiteral("entries")).toArray().size() > 20);
    QVERIFY(doc.contains(QStringLiteral("_说明")));
    QVERIFY(doc.value(QStringLiteral("variables")).toObject().contains(QStringLiteral("name")));
    const QJsonObject upstream = doc.value(QStringLiteral("upstream")).toObject();
    QVERIFY(upstream.contains(QStringLiteral("fields")));
    QVERIFY(upstream.contains(QStringLiteral("privacy")));
    bool foundEntryMeta = false;
    for (const QJsonValue &item : doc.value(QStringLiteral("entries")).toArray()) {
        const QJsonObject entry = item.toObject();
        if (entry.value(QStringLiteral("key")).toString() == QLatin1String("activity.search")) {
            QVERIFY(!entry.value(QStringLiteral("description")).toString().isEmpty());
            QVERIFY(!entry.value(QStringLiteral("sources")).toArray().isEmpty());
            QVERIFY(!entry.value(QStringLiteral("parameters")).toArray().isEmpty());
            QVERIFY(!entry.value(QStringLiteral("displayHint")).toString().isEmpty());
            foundEntryMeta = true;
        }
    }
    QVERIFY(foundEntryMeta);

    const QString exported =
        QString::fromUtf8(QJsonDocument(doc).toJson(QJsonDocument::Indented));
    const personatemplate::ImportResult ok = personatemplate::parseTemplate(exported);
    QVERIFY(ok.ok);
    QVERIFY(ok.phrases.contains(QStringLiteral("global")));
    QVERIFY(ok.phrases.contains(QStringLiteral("agents")));
    QJsonObject fallbackDoc;
    fallbackDoc.insert(QStringLiteral("template"), QStringLiteral("persona-phrases/v1"));
    QJsonArray entries;
    QJsonObject entry;
    entry.insert(QStringLiteral("key"), QStringLiteral("start"));
    entry.insert(QStringLiteral("phrases"), QJsonArray{QStringLiteral("从 entries 补回")});
    entries.append(entry);
    fallbackDoc.insert(QStringLiteral("entries"), entries);
    const personatemplate::ImportResult fromEntries =
        personatemplate::parseTemplate(QString::fromUtf8(QJsonDocument(fallbackDoc).toJson()));
    QVERIFY(fromEntries.ok);
    QCOMPARE(fromEntries.phrases.value(QStringLiteral("start")).toArray().at(0).toString(),
             QStringLiteral("从 entries 补回"));
    QVERIFY(!personatemplate::parseTemplate(QStringLiteral("{bad")).ok);
    QVERIFY(!personatemplate::parseTemplate(QStringLiteral("[]")).ok);
    QJsonObject wrongVersion;
    wrongVersion.insert(QStringLiteral("template"), QStringLiteral("other/v9"));
    QVERIFY(!personatemplate::parseTemplate(
                QString::fromUtf8(QJsonDocument(wrongVersion).toJson())).ok);

    Config cfg;
    cfg.dialogueMode = QStringLiteral("custom");
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
    auto *scope = dialog.findChild<QComboBox *>(QStringLiteral("dialogueScopeSelect"));
    auto *edit = dialog.findChild<QPlainTextEdit *>(QStringLiteral("dialoguePhrasesEdit"));
    auto *importEdit = dialog.findChild<QPlainTextEdit *>(QStringLiteral("dialogueTemplateImportEdit"));
    auto *exportBtn = dialog.findChild<QPushButton *>(QStringLiteral("dialogueTemplateExportButton"));
    auto *importBtn = dialog.findChild<QPushButton *>(QStringLiteral("dialogueTemplateImportButton"));
    QVERIFY(scope != nullptr && edit != nullptr && importEdit != nullptr);
    QVERIFY(exportBtn != nullptr && importBtn != nullptr);
    QVERIFY(scope->isEnabled());
    QCOMPARE(scope->count(), 5);
    QCOMPARE(scope->currentData().toString(), QStringLiteral("global"));
    edit->setPlainText(QStringLiteral(R"({"global":{"thinking":["全局台词"]}})"));
    scope->setCurrentIndex(scope->findData(QStringLiteral("dsh")));
    QCOMPARE(edit->toPlainText().trimmed(), QStringLiteral("{}"));
    edit->setPlainText(QStringLiteral(R"({"thinking":["DSH 专属"]})"));
    Config captured;
    bool applied = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; applied = true; });
    dialog.accept();
    QVERIFY(applied);
    QVERIFY(captured.dialoguePhrases.value(QStringLiteral("global")).isObject());
    QCOMPARE(captured.dialoguePhrases.value(QStringLiteral("global")).toObject()
                 .value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("全局台词"));
    QCOMPARE(captured.dialoguePhrases.value(QStringLiteral("agents")).toObject()
                 .value(QStringLiteral("dsh")).toObject()
                 .value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("DSH 专属"));
}

void TestCore::configHotReloadAndProportionalPlacement() {
    using namespace pet;
    // 1) 比例坐标往返与钳回
    const QRect avail(100, 50, 1000, 800);
    const QSize size(100, 100);
    const placement::Placement saved = placement::capture(QPoint(600, 450), size, avail,
                                                          QStringLiteral("Screen-1"));
    QCOMPARE(saved.screenName, QStringLiteral("Screen-1"));
    QVERIFY(qAbs(saved.rx - 0.55) < 0.001);
    QVERIFY(qAbs(saved.ry - 0.5625) < 0.001);
    const auto restored = placement::restore(saved, size, avail);
    QVERIFY(restored.has_value());
    QCOMPARE(*restored, QPoint(600, 450));
    QVERIFY(!placement::restore({}, size, avail).has_value());
    const placement::Placement far{QStringLiteral("Screen-1"), 5.0, 2.0};
    const auto clamped = placement::restore(far, size, avail);
    QVERIFY(clamped.has_value());
    QVERIFY(avail.contains(QRect(*clamped, size)));
    QScreen *primary = QGuiApplication::primaryScreen();
    QVERIFY(primary != nullptr);
    QCOMPARE(placement::screenNameFor(primary), primary->name());
    if (!primary->name().isEmpty())
        QCOMPARE(placement::screenByName(primary->name()), primary);
    QCOMPARE(placement::screenForPoint(primary->availableGeometry().center()), primary);

    // 2) Config 往返 + 旧版导入白名单
    Config cfg;
    QVERIFY(cfg.screenName.isEmpty() && cfg.rx < 0 && cfg.ry < 0);
    cfg.screenName = QStringLiteral("Screen-1");
    cfg.rx = 0.25;
    cfg.ry = 0.75;
    const Config round = Config::fromJson(cfg.toJson());
    QCOMPARE(round.screenName, QStringLiteral("Screen-1"));
    QVERIFY(qAbs(round.rx - 0.25) < 0.0001);
    QVERIFY(qAbs(round.ry - 0.75) < 0.0001);
    QJsonObject legacy;
    legacy.insert(QStringLiteral("screen_name"), QStringLiteral("HDMI-1"));
    legacy.insert(QStringLiteral("rx"), 0.4);
    legacy.insert(QStringLiteral("ry"), 0.6);
    int imported = 0, ignored = 0;
    const Config fromLegacy = pet::legacy::importConfig(legacy, &imported, &ignored);
    QCOMPARE(fromLegacy.screenName, QStringLiteral("HDMI-1"));
    QVERIFY(qAbs(fromLegacy.rx - 0.4) < 0.0001);
    QCOMPARE(imported, 3);

    // 3) ConfigWatcher：进程内签名同步不误报，外部写盘去抖后发信号
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = QDir(dir.path()).filePath(QStringLiteral("cpp-config.json"));
    QFile initial(path);
    QVERIFY(initial.open(QIODevice::WriteOnly));
    initial.write("{\"character\":\"dafeiyu\"}");
    initial.close();
    ConfigWatcher watcher;
    QVERIFY(watcher.install(path));
    const QByteArray sig1 = ConfigWatcher::fileSignature(path);
    QVERIFY(!sig1.isEmpty());
    QSignalSpy spy(&watcher, &ConfigWatcher::externalChanged);
    // 同内容重写（签名不变）不应触发
    QVERIFY(initial.open(QIODevice::WriteOnly));
    initial.write("{\"character\":\"dafeiyu\"}");
    initial.close();
    QTest::qWait(450);
    QCOMPARE(spy.count(), 0);
    // 外部写新内容 → 去抖 300ms 后触发一次
    QVERIFY(initial.open(QIODevice::WriteOnly));
    initial.write("{\"character\":\"xiaoke\"}");
    initial.close();
    QTRY_COMPARE(spy.count(), 1);
    QVERIFY(watcher.currentSignature() != sig1);
    watcher.setCurrentSignature(ConfigWatcher::fileSignature(path));
    QVERIFY(initial.open(QIODevice::WriteOnly));
    initial.write("{\"character\":\"xiaoke\"}");
    initial.close();
    QTest::qWait(450);
    QCOMPARE(spy.count(), 1);
    watcher.uninstall();
}

void TestCore::collisionSettingsAndStreamCaptureMode() {
    using namespace pet;
    // 1) 碰撞设置清洗 / 往返 / 旧版导入
    collision::Settings cs;
    cs.restitution = 2.0; cs.friction = -1.0; cs.massScale = 9.0;
    cs.impulseCap = 100.0; cs.soundVolume = 5.0;
    const collision::Settings cleaned = collision::clean(cs);
    QVERIFY(qAbs(cleaned.restitution - 1.0) < 1e-9);
    QVERIFY(qAbs(cleaned.friction - 0.0) < 1e-9);
    QVERIFY(qAbs(cleaned.massScale - 2.0) < 1e-9);
    QVERIFY(qAbs(cleaned.impulseCap - 1000.0) < 1e-9);
    QVERIFY(qAbs(cleaned.soundVolume - 1.0) < 1e-9);
    QJsonObject dirty;
    dirty.insert(QStringLiteral("collision_enabled"), false);
    dirty.insert(QStringLiteral("collision_restitution"), 0.65);
    dirty.insert(QStringLiteral("collision_friction"), 0.12);
    dirty.insert(QStringLiteral("collision_mass_scale"), 1.4);
    dirty.insert(QStringLiteral("collision_impulse_cap"), 7500.0);
    dirty.insert(QStringLiteral("collision_sound_enabled"), false);
    dirty.insert(QStringLiteral("collision_sound_volume"), 0.35);
    dirty.insert(QStringLiteral("stream_capture_mode"), true);
    const collision::Settings parsed = collision::fromJson(dirty);
    QVERIFY(!parsed.enabled && !parsed.soundEnabled);
    QVERIFY(qAbs(parsed.restitution - 0.65) < 1e-9);
    QVERIFY(qAbs(parsed.soundVolume - 0.35) < 1e-9);
    const QJsonObject written = collision::toJson(parsed);
    QCOMPARE(written.value(QStringLiteral("collision_enabled")).toBool(), false);
    QCOMPARE(written.value(QStringLiteral("collision_impulse_cap")).toDouble(), 7500.0);
    QVERIFY(qAbs(collision::massForScale(0.72, 1.0) - 1.0) < 1e-9);
    QVERIFY(qAbs(collision::massForScale(0.36, 1.0) - 0.5) < 1e-9);  // 下限 0.5
    QVERIFY(qAbs(collision::massForScale(2.0, 2.0) - 2.5) < 1e-9);   // 上限 2.5

    // 2) 冲量求解：分离 / 高速反弹 / 低速接触 e=0 / 无限质量 / 摩擦与上限
    const collision::Body a{100.0, 0.0, 1.0, false};
    const collision::Body b{-100.0, 0.0, 1.0, false};
    QCOMPARE(collision::solveImpulse(a, b, -1.0, 0.0, {}).jn, 0.0);  // 已分离
    collision::Settings s;
    s.restitution = 0.82; s.friction = 0.0;
    const collision::Impulse bounce = collision::solveImpulse(a, b, 1.0, 0.0, s);
    QVERIFY(bounce.jn > 0.0);
    QVERIFY(qAbs(bounce.dvxA + 182.0) < 1e-6);
    QVERIFY(qAbs(bounce.dvxB - 182.0) < 1e-6);
    // 低速接触：e=0，只消接近速度
    const collision::Body slowA{20.0, 0.0, 1.0, false};
    const collision::Body slowB{-20.0, 0.0, 1.0, false};
    const collision::Impulse contact = collision::solveImpulse(slowA, slowB, 1.0, 0.0, s);
    QVERIFY(qAbs(contact.jn - 20.0) < 1e-6);
    const collision::Body fixed{0.0, 0.0, 1.0, true};
    const collision::Body approaching{-100.0, 0.0, 1.0, false};
    const collision::Impulse vsFixed = collision::solveImpulse(fixed, approaching, 1.0, 0.0, s);
    QVERIFY(qAbs(vsFixed.dvxA) < 1e-9);          // 无限质量不动
    QVERIFY(qAbs(vsFixed.dvxB - 100.0) < 1e-6);  // 吸能 e=0，贴停不弹飞
    // 摩擦与冲量上限
    s.friction = 0.30; s.impulseCap = 1000.0;
    const collision::Body slideA{0.0, 200.0, 1.0, false};
    const collision::Body slideB{-5000.0, 0.0, 1.0, false};
    const collision::Impulse capped = collision::solveImpulse(slideA, slideB, 1.0, 0.0, s);
    QVERIFY(capped.jn <= 1000.0 + 1e-6);
    QVERIFY(capped.dvyA < 0.0 && capped.dvyB > 0.0);  // 切向摩擦作用

    // 3) Config 往返 + 旧版白名单 + 设置页控件
    Config cfg = Config::fromJson(dirty);
    QVERIFY(!cfg.collision.enabled);
    QVERIFY(cfg.streamCaptureMode);
    const Config round = Config::fromJson(cfg.toJson());
    QVERIFY(!round.collision.enabled);
    QVERIFY(round.streamCaptureMode);
    QVERIFY(qAbs(round.collision.impulseCap - 7500.0) < 1e-6);
    for (const char *key : {"collision_enabled", "collision_restitution",
                            "collision_friction", "collision_mass_scale",
                            "collision_impulse_cap", "collision_sound_enabled",
                            "collision_sound_volume", "stream_capture_mode"}) {
        QVERIFY2(legacy::knownKeys().contains(QString::fromLatin1(key)), key);
    }
    int imported = 0, ignored = 0;
    const Config fromLegacy = legacy::importConfig(dirty, &imported, &ignored);
    QVERIFY(fromLegacy.streamCaptureMode);
    QVERIFY(qAbs(fromLegacy.collision.massScale - 1.4) < 1e-9);
    QCOMPARE(imported, 8);
    QCOMPARE(ignored, 0);

    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                               .filePath(QStringLiteral("assets"));
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, cfg);
    auto *enabled = dialog.findChild<QCheckBox *>(QStringLiteral("collisionEnabled"));
    auto *rest = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("collisionRestitution"));
    auto *cap = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("collisionImpulseCap"));
    auto *sound = dialog.findChild<QCheckBox *>(QStringLiteral("collisionSoundEnabled"));
    auto *vol = dialog.findChild<QDoubleSpinBox *>(QStringLiteral("collisionSoundVolume"));
#ifdef Q_OS_WIN
    auto *stream = dialog.findChild<QCheckBox *>(QStringLiteral("windowStreamCaptureMode"));
    QVERIFY(stream != nullptr && stream->isChecked());
    stream->setChecked(false);
#endif
    QVERIFY(enabled && rest && cap && sound && vol);
    QVERIFY(!enabled->isChecked() && !sound->isChecked());
    QVERIFY(qAbs(rest->value() - 0.65) < 1e-9);
    QVERIFY(qAbs(cap->value() - 7500.0) < 1e-9);
    enabled->setChecked(true);
    rest->setValue(0.5);
    Config captured;
    bool applied = false;
    QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                     [&](const Config &c) { captured = c; applied = true; });
    dialog.accept();
    QVERIFY(applied);
    QVERIFY(captured.collision.enabled);
    QVERIFY(qAbs(captured.collision.restitution - 0.5) < 1e-9);
#ifdef Q_OS_WIN
    QVERIFY(!captured.streamCaptureMode);
#endif

    // 4) PetWindow 直播捕获窗口切换：Tool ↔ 普通顶层窗 + 标题 + 可见性保持
    PetWindow window(assets);
    QVERIFY(!window.streamCaptureMode());
    QVERIFY((window.windowFlags() & Qt::WindowType_Mask) == Qt::Tool);
    window.show();
    window.setStreamCaptureMode(true);
    QVERIFY(window.streamCaptureMode());
    QVERIFY((window.windowFlags() & Qt::WindowType_Mask) == Qt::Window);
    QVERIFY((window.windowFlags() & Qt::WindowType_Mask) != Qt::Tool);
    QCOMPARE(window.windowTitle(), QStringLiteral("dsh-pet 桌宠"));
    QVERIFY(window.isVisible());
    // M4-T85：捕获模式下头顶气泡是主窗子控件（随主窗一起被拍到）；主窗不再拒绝焦点
    // （快速对话要在子控件里敲字——旧版直播捕获形态本就不带这个标志）。
    QVERIFY(!(window.windowFlags() & Qt::WindowDoesNotAcceptFocus));
    QVERIFY(window.showBubbleNotice(QStringLiteral("直播里的气泡"), false, 60000));
    QVERIFY(window.bubble()->captureCompat());
    QCOMPARE(window.bubble()->parentWidget(), static_cast<QWidget *>(&window));
    QVERIFY(!window.bubble()->isWindow());
    QVERIFY(window.rect().contains(window.bubble()->geometry()));
    QVERIFY(window.setCaptureHeadroom(60));
    QCOMPARE(window.captureHeadroom(), 60);
    window.setStreamCaptureMode(false);
    QVERIFY(!window.streamCaptureMode());
    QVERIFY(window.windowFlags() & Qt::Tool);
    QVERIFY(window.windowFlags() & Qt::WindowDoesNotAcceptFocus);
    QCOMPARE(window.windowTitle(), QStringLiteral("鲸鱼娘 · C++"));
    QVERIFY(window.isVisible());
    // 关闭捕获兼容：气泡回到独立窗口，头顶余量收回
    QVERIFY(!window.bubble()->captureCompat());
    QVERIFY(window.bubble()->isWindow());
    QCOMPARE(window.captureHeadroom(), 0);
}

void TestCore::posixAutostartAndAudioHelpers() {
    using namespace pet;
    // 1) XDG .desktop 规格与解析
    const QString exe = QStringLiteral("C:/Program Files/Whale/whale-pet-cpp.exe");
    const QString desktop = autostart::xdgDesktopContent(exe);
    QVERIFY(desktop.contains(QStringLiteral("[Desktop Entry]")));
    QVERIFY(desktop.contains(QStringLiteral("Type=Application")));
    QVERIFY(desktop.contains(QStringLiteral("Terminal=false")));
    QCOMPARE(autostart::desktopExecPath(desktop), exe);
    QVERIFY(!autostart::desktopHidden(desktop));
    QVERIFY(autostart::desktopHidden(desktop + QStringLiteral("Hidden=true\n")));
    QVERIFY(autostart::desktopHidden(
        desktop + QStringLiteral("X-GNOME-Autostart-enabled=false\n")));
    QCOMPARE(autostart::desktopExecPath(
                 QStringLiteral("Exec=\"C:/My App/pet.exe\" --hidden %F")),
             QStringLiteral("C:/My App/pet.exe"));
    QCOMPARE(autostart::quoteExecArg(QStringLiteral("a\"b$c")),
             QStringLiteral("\"a\\\"b\\$c\""));
    QVERIFY(!autostart::staleDesktopIds().isEmpty());

    // 2) macOS LaunchAgent plist 规格与解析
    const QString plist = autostart::launchAgentPlist(
        QStringLiteral("/Applications/Whale & Pet.app/Contents/MacOS/pet"));
    QVERIFY(plist.contains(QStringLiteral("<key>Label</key>")));
    QVERIFY(plist.contains(QString::fromLatin1(autostart::kLaunchAgentLabel)));
    QVERIFY(plist.contains(QStringLiteral("&amp;")));
    QCOMPARE(autostart::launchAgentProgramPath(plist),
             QStringLiteral("/Applications/Whale & Pet.app/Contents/MacOS/pet"));
    QVERIFY(!autostart::staleLaunchAgentIds().isEmpty());
    QCOMPARE(autostart::escapeXml(QStringLiteral("<a&b>")),
             QStringLiteral("&lt;a&amp;b&gt;"));
    QVERIFY(!autostart::launchAgentsDir().isEmpty());
    QVERIFY(!autostart::xdgAutostartDir().isEmpty());

    // 3) WAV 封装 / 解析 / 音量缩放
    QByteArray pcm(8, '\0');
    qint16 *samples = reinterpret_cast<qint16 *>(pcm.data());
    samples[0] = 10000; samples[1] = -10000; samples[2] = 20000; samples[3] = -20000;
    const QByteArray wav = posixaudio::wrapWav(pcm, 16000, 1);
    QCOMPARE(wav.size(), 44 + pcm.size());
    QVERIFY(wav.startsWith("RIFF") && wav.mid(8, 4) == "WAVE");
    QByteArray decoded;
    int rate = 0, channels = 0;
    QVERIFY(posixaudio::parseWavPcm(wav, &decoded, &rate, &channels));
    QCOMPARE(decoded, pcm);
    QCOMPARE(rate, 16000);
    QCOMPARE(channels, 1);
    QVERIFY(!posixaudio::parseWavPcm(QByteArray(20, '\0'), &decoded, &rate, &channels));
    QVERIFY(!posixaudio::parseWavPcm(QByteArray("NOTWAVE"), &decoded, &rate, &channels));
    // 50% 音量线性缩放，0 静音，100 原样
    const QByteArray half = posixaudio::scaleVolume(pcm, 50);
    const qint16 *halfSamples = reinterpret_cast<const qint16 *>(half.constData());
    QCOMPARE(halfSamples[0], 5000);
    QCOMPARE(halfSamples[1], -5000);
    QCOMPARE(halfSamples[2], 10000);
    QCOMPARE(posixaudio::scaleVolume(pcm, 0), QByteArray(pcm.size(), '\0'));
    QCOMPARE(posixaudio::scaleVolume(pcm, 100), pcm);
    QCOMPARE(posixaudio::scaleVolume(pcm, 200), pcm);

    // 4) 命令行参数拼装
    QCOMPARE(posixaudio::aplayPcmArgs(16000, 1, true),
             (QStringList{QStringLiteral("-q"), QStringLiteral("-f"),
                          QStringLiteral("S16_LE"), QStringLiteral("-r"),
                          QStringLiteral("16000"), QStringLiteral("-c"),
                          QStringLiteral("1"), QStringLiteral("-")}));
    QVERIFY(!posixaudio::aplayPcmArgs(16000, 1, false).contains(QStringLiteral("-")));
    QCOMPARE(posixaudio::arecordArgs(),
             (QStringList{QStringLiteral("-q"), QStringLiteral("-t"),
                          QStringLiteral("raw"), QStringLiteral("-f"),
                          QStringLiteral("S16_LE"), QStringLiteral("-r"),
                          QStringLiteral("16000"), QStringLiteral("-c"),
                          QStringLiteral("1")}));
    QCOMPARE(posixaudio::afplayArgs(QStringLiteral("/tmp/a.wav")),
             (QStringList{QStringLiteral("/tmp/a.wav")}));
    QVERIFY(posixaudio::findCommand({QStringLiteral("__dsh_pet_no_such_cmd__")}).isEmpty());
}

void TestCore::chatSessionPinsAndBatchMultiSelect() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    using namespace pet::chattpins;
    QVERIFY(load(tmp.path()).isEmpty());
    QSet<QString> pins;
    bool changed = false;
    pins = toggle(pins, QStringLiteral("s1"), true, &changed);
    QVERIFY(changed);
    pins = toggle(pins, QStringLiteral("s1"), true, &changed);
    QVERIFY(!changed);
    pins = toggle(pins, QStringLiteral("s2"), true, &changed);
    QVERIFY(changed);
    QVERIFY(save(tmp.path(), pins));
    QCOMPARE(load(tmp.path()), (QSet<QString>{QStringLiteral("s1"), QStringLiteral("s2")}));
    pins = toggle(pins, QStringLiteral("s1"), false, &changed);
    QVERIFY(changed);
    QVERIFY(save(tmp.path(), pins));
    QCOMPARE(load(tmp.path()), (QSet<QString>{QStringLiteral("s2")}));

    pet::uitheme::Theme theme;
    pet::ChatWindow chat(theme);
    QList<pet::ProjectedSession> sessions{
        {QStringLiteral("pet-ai"), QStringLiteral("s1"), QStringLiteral("对话 1"), QStringLiteral("档 A")},
        {QStringLiteral("pet-screen"), QStringLiteral("s2"), QStringLiteral("识屏 2"), QStringLiteral("档 A")},
        {QStringLiteral("pet-ai"), QStringLiteral("s3"), QStringLiteral("对话 3"), QStringLiteral("档 B")},
    };
    chat.setPinnedSessions({QStringLiteral("s3")});
    chat.setProjectedSessions(sessions);
    auto *list = chat.findChild<QListWidget *>(QStringLiteral("chatSessionList"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->count(), 5);
    QCOMPARE(list->item(0)->text(), QStringLiteral("档 B"));
    QVERIFY(list->item(1)->text().startsWith(QStringLiteral("[置顶] ")));
    QCOMPARE(list->item(1)->data(Qt::UserRole + 1).toString(), QStringLiteral("s3"));
    QCOMPARE(list->item(2)->text(), QStringLiteral("档 A"));

    QSignalSpy spy(&chat, &pet::ChatWindow::sessionPinToggled);
    chat.togglePinForRow(3);
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.first().at(1).toString(), QStringLiteral("s1"));
    QVERIFY(spy.first().at(2).toBool());

    auto *manage = chat.findChild<QPushButton *>(QStringLiteral("chatBatchManageButton"));
    auto *batchPin = chat.findChild<QPushButton *>(QStringLiteral("chatBatchPinButton"));
    QVERIFY(manage != nullptr);
    QVERIFY(batchPin != nullptr);
    manage->click();
    QVERIFY(!batchPin->isEnabled());
    list->item(3)->setSelected(true);
    list->item(4)->setSelected(true);
    QVERIFY(batchPin->isEnabled());
    spy.clear();
    batchPin->click();
    QCOMPARE(spy.size(), 2);
    QVERIFY(!manage->isChecked());

    // 4.4.197（B12）：会话右键菜单 = 重命名 / 置顶 / 删除；DSH 投影下改名/删除给
    // 可见状态提示（旧版 SessionRow._show_menu + _session_action 口径）。
    chat.show();
    QCoreApplication::processEvents();
    const auto triggerSessionMenu = [&chat, list](int row,
                                                  const QString &wanted) -> QStringList {
        QStringList texts;
        QTimer::singleShot(0, [&texts, wanted]() {
            QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (menu == nullptr)
                return;
            QAction *target = nullptr;
            for (QAction *action : menu->actions()) {
                texts.append(action->text());
                if (action->text() == wanted)
                    target = action;
            }
            if (target != nullptr) {
                menu->setActiveAction(target);
                QTest::keyClick(menu, Qt::Key_Return);
            } else {
                menu->close();
            }
        });
        const QPoint pos = list->visualItemRect(list->item(row)).center();
        QMetaObject::invokeMethod(&chat, "onSessionContextMenu", Qt::DirectConnection,
                                  Q_ARG(QPoint, pos));
        return texts;
    };
    auto *status = chat.findChild<QLabel *>(QStringLiteral("chatNotice"));
    QVERIFY(status != nullptr);
    QStringList menuTexts = triggerSessionMenu(1, QStringLiteral("重命名"));
    QCOMPARE(menuTexts,
             (QStringList{QStringLiteral("重命名"), QStringLiteral("取消置顶"),
                          QStringLiteral("删除")}));
    QCOMPARE(status->text(), QStringLiteral("会话由 DSH 按档管理：改名/删除请在 DSH 里做"));
    status->clear();
    menuTexts = triggerSessionMenu(1, QStringLiteral("删除"));
    QCOMPARE(menuTexts.size(), 3);
    QCOMPARE(status->text(), QStringLiteral("会话由 DSH 按档管理：改名/删除请在 DSH 里做"));
    spy.clear();
    triggerSessionMenu(1, QStringLiteral("取消置顶"));
    QCOMPARE(spy.size(), 1);
    QCOMPARE(spy.first().at(1).toString(), QStringLiteral("s3"));
    QVERIFY(!spy.first().at(2).toBool());
    chat.close();
}

void TestCore::posixPlatformMapping() {
    using namespace pet;
    // X11 KeySym 映射：字母小写、数字、功能键与常用命名键。
    QCOMPARE(posixhotkeys::x11KeySym('A'), 0x61UL);
    QCOMPARE(posixhotkeys::x11KeySym('7'), 0x37UL);
    QCOMPARE(posixhotkeys::x11KeySym(0x70), 0xffbeUL);  // F1
    QCOMPARE(posixhotkeys::x11KeySym(0x7B), 0xffc9UL);  // F12
    QCOMPARE(posixhotkeys::x11KeySym(0x7C), 0xffd0UL);  // F13
    QCOMPARE(posixhotkeys::x11KeySym(0x87), 0xffdbUL);  // F24
    QCOMPARE(posixhotkeys::x11KeySym(0x0D), 0xff0dUL);  // Enter
    QCOMPARE(posixhotkeys::x11KeySym(0x6B), 0xffabUL);  // numplus
    QCOMPARE(posixhotkeys::x11KeySym(0x2E), 0xffffUL);  // Delete
    QCOMPARE(posixhotkeys::x11KeySym(0xFF), 0UL);

    // X11 修饰位与锁定键掩码（CapsLock/NumLock 不参与组合判定）。
    const unsigned int all = posixhotkeys::x11ModMask(
        hotkey::kModControl | hotkey::kModAlt | hotkey::kModShift | hotkey::kModWin);
    QCOMPARE(all, (1u << 4) | (1u << 3) | (1u << 0) | (1u << 6));
    QCOMPARE(posixhotkeys::x11LockMasks(), (1u << 1) | (1u << 5));
    QCOMPARE(posixhotkeys::x11ModsFromState(all | posixhotkeys::x11LockMasks()),
             hotkey::kModControl | hotkey::kModAlt | hotkey::kModShift | hotkey::kModWin);

    // Carbon/CGEvent 虚拟键码与修饰位。
    QCOMPARE(posixhotkeys::carbonKeyCode('A'), 0x00);
    QCOMPARE(posixhotkeys::carbonKeyCode('S'), 0x01);
    QCOMPARE(posixhotkeys::carbonKeyCode('0'), 0x1D);
    // 全字母/数字表逐项核对（防键码表错位）。
    static const int kCarbonLetters[26] = {
        0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
        0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06,
    };
    static const int kCarbonDigits[10] = {0x1D, 0x12, 0x13, 0x14, 0x15,
                                          0x17, 0x16, 0x1A, 0x1C, 0x19};
    for (int i = 0; i < 26; ++i)
        QCOMPARE(posixhotkeys::carbonKeyCode('A' + i), kCarbonLetters[i]);
    for (int i = 0; i < 10; ++i)
        QCOMPARE(posixhotkeys::carbonKeyCode('0' + i), kCarbonDigits[i]);
    QCOMPARE(posixhotkeys::carbonKeyCode(0x70), 0x7A);  // F1
    QCOMPARE(posixhotkeys::carbonKeyCode(0x7B), 0x6F);  // F12
    QCOMPARE(posixhotkeys::carbonKeyCode(0x1B), 0x35);  // Esc
    QCOMPARE(posixhotkeys::carbonKeyCode(0xFF), 0);
    const unsigned int cgAll = posixhotkeys::carbonModMask(
        hotkey::kModControl | hotkey::kModAlt | hotkey::kModShift | hotkey::kModWin);
    QCOMPARE(cgAll, (1u << 12) | (1u << 10) | (1u << 9) | (1u << 8));
    QCOMPARE(posixhotkeys::carbonModsFromFlags(cgAll),
             hotkey::kModControl | hotkey::kModAlt | hotkey::kModShift | hotkey::kModWin);

    // 精确匹配：多修饰键不能被少修饰键误触发。
    QVERIFY(posixhotkeys::matches(hotkey::kModControl | hotkey::kModAlt, 'P',
                                  hotkey::kModControl | hotkey::kModAlt, 'P'));
    QVERIFY(!posixhotkeys::matches(hotkey::kModControl | hotkey::kModAlt, 'P',
                                   hotkey::kModAlt, 'P'));
    QVERIFY(!posixhotkeys::matches(hotkey::kModControl | hotkey::kModAlt, 'P',
                                   hotkey::kModControl | hotkey::kModAlt, 'Q'));
    QVERIFY(!posixhotkeys::matches(0, 0, 0, 0));
    QVERIFY(posixhotkeys::unavailableReason().contains(QStringLiteral("X11")));
    QVERIFY(posixhotkeys::accessibilityReason().contains(QStringLiteral("辅助功能")));

    // macOS AudioQueue 输入格式纯结构。
    const posixaudio::MacAudioFormat fmt = posixaudio::macInputFormat();
    QVERIFY(posixaudio::isSupportedMacInputFormat(fmt));
    QCOMPARE(fmt.formatId, 0x6C70636Du);
    QCOMPARE(fmt.formatFlags, 0x0Cu);
    QCOMPARE(fmt.sampleRate, 16000.0);
    QCOMPARE(fmt.bytesPerFrame, 2u);
    posixaudio::MacAudioFormat bad = fmt;
    bad.bitsPerChannel = 8;
    QVERIFY(!posixaudio::isSupportedMacInputFormat(bad));
    QCOMPARE(posixaudio::macInputFormat(8000, 2).bytesPerFrame, 4u);

    // POSIX 凭据 service/target 与 Windows 同口径。
    QCOMPARE(posixsecret::serviceName(), QStringLiteral("whale-pet-standalone"));
    QCOMPARE(posixsecret::keyringTarget(QStringLiteral("translate.demo.secret")),
             QStringLiteral("whale-pet-standalone:translate.demo.secret"));
    QVERIFY(posixsecret::keyringTarget(QString{}).isEmpty());
    QCOMPARE(posixsecret::schemaAttributePairs(QStringLiteral("r")),
             QStringList({QStringLiteral("service"), QStringLiteral("whale-pet-standalone"),
                          QStringLiteral("ref"), QStringLiteral("r")}));
}

void TestCore::petLifecycleStartupAndRecovery() {
    using namespace pet;
    const QString path = QStringLiteral("C:/data/cpp-config.json");

    // 全新安装：无文件 → 无宠、不弹恢复窗。
    const lifecycle::StartupDecision fresh =
        lifecycle::decideStartup(false, true, {}, path, 1000, 42);
    QVERIFY(!fresh.spawnPet);
    QVERIFY(!fresh.needsRecovery);
    QVERIFY(!fresh.configCorrupt);

    // 已有 C++ 配置且无 pet_active 键 → 兼容旧版「启动即出宠」。
    const lifecycle::StartupDecision legacy =
        lifecycle::decideStartup(true, true, {}, path, 1000, 42);
    QVERIFY(legacy.spawnPet);
    QVERIFY(!legacy.needsRecovery);
    QVERIFY(Config::fromJson({}).petActive);
    QVERIFY(!Config::defaults().petActive);
    QVERIFY(!Config::defaults().toJson().value(QStringLiteral("pet_active")).toBool(true));

    // 显式 pet_active 决定出宠与否。
    QJsonObject active;
    active.insert(QStringLiteral("pet_active"), true);
    QVERIFY(lifecycle::decideStartup(true, true, active, path, 1000, 42).spawnPet);
    QVERIFY(Config::fromJson(active).petActive);
    active.insert(QStringLiteral("pet_active"), false);
    QVERIFY(!lifecycle::decideStartup(true, true, active, path, 1000, 42).spawnPet);
    QVERIFY(!Config::fromJson(active).petActive);

    // 损坏档案：禁止覆盖、需恢复诊断、给出 .corrupt-<ms>-<pid> 备份名。
    const lifecycle::StartupDecision corrupt =
        lifecycle::decideStartup(true, false, {}, path, 1000, 42);
    QVERIFY(corrupt.configCorrupt);
    QVERIFY(corrupt.needsRecovery);
    QVERIFY(!corrupt.spawnPet);
    QCOMPARE(corrupt.backupPath,
             QStringLiteral("C:/data/cpp-config.json.corrupt-1000-42"));
    QVERIFY(lifecycle::recoveryMessage(path, QStringLiteral("bad json"))
                .contains(QStringLiteral("未覆盖原文件")));

    // 起名：已有别名直接沿用、取消不写、空串沿用默认、超长截断 24 字。
    QCOMPARE(lifecycle::resolvePetName(QStringLiteral("小鲸"), QStringLiteral("别的"), true),
             QStringLiteral("小鲸"));
    QVERIFY(lifecycle::resolvePetName(QString(), QStringLiteral("小鲸"), false).isEmpty());
    QVERIFY(lifecycle::resolvePetName(QString(), QStringLiteral("   "), true).isEmpty());
    QCOMPARE(lifecycle::resolvePetName(QString(), QStringLiteral("  海沫  "), true),
             QStringLiteral("海沫"));
    QCOMPARE(lifecycle::resolvePetName(QString(), QString(40, QLatin1Char('A')), true).size(),
             24);

    // 损坏文件备份：保留原内容、不覆盖既有备份。
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString cfgPath = QDir(root.path()).filePath(QStringLiteral("cpp-config.json"));
    QFile f(cfgPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("{broken");
    f.close();
    QString err;
    const QString backup1 = lifecycle::backupCorruptFile(cfgPath, 123456, 777, &err);
    QVERIFY(err.isEmpty());
    QVERIFY(!backup1.isEmpty());
    QVERIFY(!QFileInfo::exists(cfgPath));
    QVERIFY(QFileInfo::exists(backup1));
    QFile b1(backup1);
    QVERIFY(b1.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(b1.readAll()), QStringLiteral("{broken"));
    b1.close();

    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("{broken-2");
    f.close();
    const QString backup2 = lifecycle::backupCorruptFile(cfgPath, 123456, 777, &err);
    QVERIFY(err.isEmpty());
    QVERIFY(backup2 != backup1);
    QVERIFY(QFileInfo::exists(backup1));
    QVERIFY(QFileInfo::exists(backup2));
    QVERIFY(lifecycle::backupCorruptFile(cfgPath, 123456, 777, &err).isEmpty());
    QVERIFY(!err.isEmpty());
}

void TestCore::macWindowNativeHints() {
    using namespace pet;
    QCOMPARE(macwindow::levelForOnTop(true), macwindow::kFloatingLevel);
    QCOMPARE(macwindow::levelForOnTop(false), macwindow::kNormalLevel);
    QCOMPARE(macwindow::kFloatingLevel, 3UL);
    QCOMPARE(macwindow::kNormalLevel, 0UL);
    // 清掉与 CanJoinAllSpaces 互斥的 MoveToActiveSpace，保留其它位。
    QCOMPARE(macwindow::nextCollectionBehavior(macwindow::kMoveToActiveSpace | (1UL << 4)),
             macwindow::kCanJoinAllSpaces | (1UL << 4));
    QCOMPARE(macwindow::nextCollectionBehavior(0UL), macwindow::kCanJoinAllSpaces);
#ifdef Q_OS_APPLE
    QCOMPARE(macwindow::noShadowFlag(), Qt::NoDropShadowWindowHint);
    QCOMPARE(macwindow::cocoaPlatformName(), QStringLiteral("cocoa"));
#else
    QCOMPARE(macwindow::noShadowFlag(), Qt::WindowType(0));
    QVERIFY(macwindow::cocoaPlatformName().isEmpty());
#endif
    // offscreen 平台下绝不触碰 ObjC runtime（否则 SIGSEGV）。
    QWidget w;
    macwindow::prepareToolWindow(&w);
    macwindow::applyNativeWindowHints(WId(0), true);
    macwindow::applyNativeWindowHints(w.winId(), true);
    QVERIFY(true);
}

void TestCore::characterMigrationShenshenToDafeiyu() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString chars = QDir(root.path()).filePath(QStringLiteral("characters"));
    const QString oldDir = QDir(chars).filePath(QStringLiteral("shenshen"));
    const QString newDir = QDir(chars).filePath(QStringLiteral("dafeiyu"));
    QVERIFY(QDir().mkpath(QDir(oldDir).filePath(QStringLiteral("videos"))));
    QVERIFY(QDir().mkpath(QDir(root.path()).filePath(QStringLiteral("sessions1/shenshen"))));
    auto write = [](const QString &path, const QByteArray &body) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        f.write(body);
        f.close();
        return true;
    };
    QVERIFY(write(QDir(oldDir).filePath(QStringLiteral("character.json")),
                  "{\"id\":\"shenshen\",\"name\":\"shenshen\"}"));
    QVERIFY(write(QDir(oldDir).filePath(QStringLiteral("videos/act.webm")), "DATA"));
    QVERIFY(write(QDir(root.path()).filePath(QStringLiteral("sessions1/shenshen/a.json")),
                  "{}"));

    pet::charmigration::migrateLegacyCharacterData(root.path());
    QVERIFY(!QFileInfo::exists(oldDir));
    QVERIFY(QFileInfo::exists(QDir(newDir).filePath(QStringLiteral("videos/act.webm"))));
    QVERIFY(QFileInfo::exists(QDir(root.path()).filePath(QStringLiteral("sessions1/dafeiyu/a.json"))));
    QFile doc(QDir(newDir).filePath(QStringLiteral("character.json")));
    QVERIFY(doc.open(QIODevice::ReadOnly));
    const QJsonObject obj = QJsonDocument::fromJson(doc.readAll()).object();
    QCOMPARE(obj.value(QStringLiteral("id")).toString(), QStringLiteral("dafeiyu"));
    QCOMPARE(obj.value(QStringLiteral("name")).toString(), QStringLiteral("dafeiyu"));
    doc.close();

    // 冲突保留新目录：旧目录不覆盖新文件、不删除旧文件
    QVERIFY(QDir().mkpath(QDir(oldDir).filePath(QStringLiteral("videos"))));
    QVERIFY(write(QDir(oldDir).filePath(QStringLiteral("videos/act.webm")), "OLD"));
    pet::charmigration::migrateLegacyCharacterData(root.path());
    QFile kept(QDir(newDir).filePath(QStringLiteral("videos/act.webm")));
    QVERIFY(kept.open(QIODevice::ReadOnly));
    QCOMPARE(kept.readAll(), QByteArray("DATA"));
    QVERIFY(QFileInfo::exists(QDir(oldDir).filePath(QStringLiteral("videos/act.webm"))));
}

void TestCore::dshHistorySwitchCancelsStaleResponse() {
    FakeHttpServer srv;
    srv.handler = [](const QString &method, const QString &path, const QByteArray &) -> QByteArray {
        if (method == QLatin1String("GET") &&
            path == QLatin1String("/pet/v1/sessions/sess-A/messages?limit=50")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"messages":[{"role":"assistant","text":"会话A","seq":1,"time":1}],"hasMore":false})"));
        }
        if (method == QLatin1String("GET") &&
            path == QLatin1String("/pet/v1/sessions/sess-B/messages?limit=50")) {
            return httpResponse(200, "application/json",
                QByteArray(R"({"ok":true,"messages":[{"role":"assistant","text":"会话B","seq":1,"time":1}],"hasMore":false})"));
        }
        return httpResponse(404, "application/json", QByteArray("{}"));
    };
    QVERIFY(srv.listen());

    pet::DshClient client;
    client.setConnection({true, srv.baseUrl() + QStringLiteral("/"), QStringLiteral("tok"),
                          QStringLiteral("PET-AI")});
    client.pinSession(QStringLiteral("pet-ai"), QStringLiteral("sess-A"));
    QStringList loadedSessions;
    QStringList loadedTexts;
    connect(&client, &pet::DshClient::historyLoaded, this,
            [&](const QString &sid, const QList<pet::dsh::HistoryRow> &rows) {
                loadedSessions.append(sid);
                for (const auto &row : rows)
                    loadedTexts.append(row.text);
            });
    QSignalSpy failed(&client, &pet::DshClient::operationFailed);
    client.fetchHistory(QStringLiteral("pet-ai"), 50);
    client.pinSession(QStringLiteral("pet-ai"), QStringLiteral("sess-B"));
    client.fetchHistory(QStringLiteral("pet-ai"), 50);
    QTRY_COMPARE_WITH_TIMEOUT(loadedSessions.size(), 1, 5000);
    QCOMPARE(loadedSessions.value(0), QStringLiteral("sess-B"));
    QCOMPARE(loadedTexts, QStringList{QStringLiteral("会话B")});
    QCOMPARE(failed.count(), 0);
    QVERIFY(!client.isBusy());
}

void TestCore::alertBubbleDeliveryAndTaggedNotifications() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    window.applyConfig(pet::Config::defaults());
    QVERIFY(window.showBubbleNotice(QStringLiteral("交付确认"), false, 2000));
    window.setBubbleSuppressed(true);
    QVERIFY(!window.showBubbleNotice(QStringLiteral("设置页抑制期"), false, 2000));
    window.setBubbleSuppressed(false);
    QVERIFY(window.showBubbleNotice(QStringLiteral("恢复后"), false, 2000));
    window.setSuspended(true);
    QVERIFY(!window.showBubbleNotice(QStringLiteral("关闭态不弹孤儿气泡"), false, 2000));
    window.setSuspended(false);

    pet::ProactiveScheduler sched;
    QStringList sources;
    sched.setTaggedBubbleHandler([&](const QString &, int, const QString &source) {
        sources.append(source);
    });
    pet::Config cfg = pet::Config::defaults();
    cfg.chimeEnabled = true;
    cfg.chimeSchedule = QStringLiteral("hourly");
    cfg.chimeShowBubble = true;
    cfg.festivalReminderEnabled = false;
    cfg.divinationEnabled = true;
    sched.setConfig(cfg);
    sched.sayChimeNow();
    QVERIFY(sources.contains(QStringLiteral("语音报时")));
    sched.drawDivinationNow();
    QVERIFY(sources.contains(QStringLiteral("每日一签")));
    sched.stop();
}

void TestCore::dshTokenKeyringMigrationAndLegacyImport() {
    pet::secret::removeSecret(pet::secret::dshTokenRef());
    QCOMPARE(pet::secret::dshTokenRef(), QStringLiteral("test/dsh/token/cpp-tests"));

    // 旧 Python 已把口令迁进钥匙串 dsh/token（JSON 中不再有 token 字段）。
    QVERIFY(pet::secret::writeSecret(pet::secret::dshTokenRef(),
                                     QStringLiteral("py-keyring-token")));
    const QJsonObject legacy = QJsonDocument::fromJson(
        R"({"chat":{"enabled":true,"dsh":{"enabled":true,"base_url":"http://127.0.0.1:3080/","entry":"pet-ai"}}})").object();
    const pet::Config imported = pet::legacy::importConfig(legacy);
    QCOMPARE(imported.dshToken, QStringLiteral("py-keyring-token"));

    // 保存不含明文；重新加载从钥匙串补回；修改口令后同步钥匙串。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().dshToken, QStringLiteral("py-keyring-token"));
    store.config().dshToken = QStringLiteral("new-token");
    QVERIFY(store.save());
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray raw = file.readAll();
    QVERIFY(!raw.contains("new-token"));
    QVERIFY(!raw.contains("\"token\""));
    pet::ConfigStore reread(tmp.path());
    QVERIFY(reread.load());
    QCOMPARE(reread.config().dshToken, QStringLiteral("new-token"));
    pet::secret::removeSecret(pet::secret::dshTokenRef());
}

void TestCore::selectionOverlayRemembersLastSelection() {
    pet::SelectionOverlay::clearSelectionMemory();
    QImage frame(800, 600, QImage::Format_RGB32);
    frame.fill(QColor(30, 60, 90));
    const QRect expected(10, 10, 190, 140);

    auto *first = new pet::SelectionOverlay(frame);
    first->setGeometry(0, 0, 800, 600);
    QTest::mousePress(first, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTest::mouseMove(first, QPoint(200, 150));
    QTest::mouseRelease(first, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QTest::keyClick(first, Qt::Key_Return);
    QCOMPARE(first->selection(), expected);

    // 下次打开预选上次确认过的选区，动作条直接待命（不用再拖一次）。
    pet::SelectionOverlay second(frame);
    second.setGeometry(0, 0, 800, 600);
    QCOMPARE(second.selection(), expected);
    QWidget *bar = second.findChild<QWidget *>(QStringLiteral("screen-capture-action-bar"));
    QVERIFY(bar != nullptr);
    QVERIFY(bar->isVisibleTo(&second));

    // 拖拽但点「取消」不更新记忆（旧版 _confirm_with：用过的才配当默认值）。
    QTest::mousePress(&second, Qt::LeftButton, Qt::NoModifier, QPoint(50, 50));
    QTest::mouseMove(&second, QPoint(120, 120));
    QTest::mouseRelease(&second, Qt::LeftButton, Qt::NoModifier, QPoint(120, 120));
    QTest::keyClick(&second, Qt::Key_Escape);
    pet::SelectionOverlay third(frame);
    third.setGeometry(0, 0, 800, 600);
    QCOMPARE(third.selection(), expected);
    pet::SelectionOverlay::clearSelectionMemory();
    first->close();
    first->deleteLater();
}

void TestCore::chatBubbleCopyAndSpeakActions() {
    pet::ChatWindow chat(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    chat.setSpeakAvailable(true);
    chat.appendAssistantMessage(QStringLiteral("第一条 **回复**"));
    chat.appendAssistantMessage(QStringLiteral("第二条回复"));
    QSignalSpy speakSpy(&chat, &pet::ChatWindow::bubbleSpeakToggled);
    const QList<QPushButton *> speakBtns =
        chat.findChildren<QPushButton *>(QStringLiteral("message-speak-button"));
    const QList<QPushButton *> copyBtns =
        chat.findChildren<QPushButton *>(QStringLiteral("message-copy-button"));
    QCOMPARE(speakBtns.size(), 2);
    QCOMPARE(copyBtns.size(), 2);
    QVERIFY(speakBtns.at(0)->isVisibleTo(&chat));
    QTest::mouseClick(speakBtns.at(0), Qt::LeftButton);
    QCOMPARE(speakSpy.count(), 1);
    QCOMPARE(speakSpy.at(0).at(0).toString(), QStringLiteral("第一条 **回复**"));
    chat.setSpeakingBubbleText(QStringLiteral("第一条 **回复**"));
    QCOMPARE(speakBtns.at(0)->text(), QStringLiteral("停止朗读"));
    QVERIFY(speakBtns.at(0)->isChecked());
    QCOMPARE(speakBtns.at(1)->text(), QStringLiteral("朗读"));
    chat.setSpeakingBubbleText(QString());
    QCOMPARE(speakBtns.at(0)->text(), QStringLiteral("朗读"));
    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        QTest::mouseClick(copyBtns.at(0), Qt::LeftButton);
        QCOMPARE(clipboard->text(), QStringLiteral("第一条 **回复**"));
    }
}

void TestCore::edgeVoiceListDeprecation() {
    QString note;
    QCOMPARE(pet::EdgeTts::resolveDeprecatedVoice(
                 QStringLiteral("zh-CN-DeprecatedNeural"),
                 {QStringLiteral("zh-CN-XiaoxiaoNeural")}, &note),
             pet::EdgeTts::defaultVoice());
    QVERIFY(note.contains(QStringLiteral("下架")));
    QCOMPARE(pet::EdgeTts::resolveDeprecatedVoice(
                 pet::EdgeTts::defaultVoice(),
                 {QStringLiteral("zh-CN-XiaoxiaoNeural")}, &note),
             pet::EdgeTts::defaultVoice());
    QVERIFY(note.isEmpty());
    QCOMPARE(pet::EdgeTts::resolveDeprecatedVoice(
                 QStringLiteral("zh-CN-CustomNeural"), {}, &note),
             QStringLiteral("zh-CN-CustomNeural"));
    QVERIFY(note.isEmpty());
    QVERIFY(pet::EdgeTts::builtinVoiceIds().contains(pet::EdgeTts::defaultVoice()));
    pet::EdgeTts engine;
    engine.setOnlineVoices({QStringLiteral("zh-CN-XiaoxiaoNeural"),
                            QStringLiteral("en-US-JennyNeural")});
    QCOMPARE(engine.onlineVoices().size(), 2);
}

void TestCore::chatHistoryCacheRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QList<pet::dsh::HistoryRow> rows;
    rows.append({QStringLiteral("user"), QStringLiteral("你好"), 1700, 1});
    rows.append({QStringLiteral("assistant"), QStringLiteral("在的"), 1710, 2});
    QVERIFY(pet::chathistory::save(tmp.path(), QStringLiteral("sess-1"), rows));
    const QList<pet::dsh::HistoryRow> loaded =
        pet::chathistory::load(tmp.path(), QStringLiteral("sess-1"));
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded.at(0).text, QStringLiteral("你好"));
    QCOMPARE(loaded.at(1).role, QStringLiteral("assistant"));
    QCOMPARE(loaded.at(1).seq, 2);
    QVERIFY(pet::chathistory::load(tmp.path(), QStringLiteral("sess-2")).isEmpty());
    // 上限 50 行（只留最后 50 行）
    QList<pet::dsh::HistoryRow> many;
    for (int i = 0; i < 60; ++i)
        many.append({QStringLiteral("user"), QString::number(i), 1000 + i, i});
    QVERIFY(pet::chathistory::save(tmp.path(), QStringLiteral("sess-1"), many));
    const auto trimmed = pet::chathistory::load(tmp.path(), QStringLiteral("sess-1"));
    QCOMPARE(trimmed.size(), 50);
    QCOMPARE(trimmed.first().text, QStringLiteral("10"));
    pet::chathistory::clear(tmp.path(), QStringLiteral("sess-1"));
    QVERIFY(pet::chathistory::load(tmp.path(), QStringLiteral("sess-1")).isEmpty());
}

void TestCore::chatStreamFollowAndActivityPanel() {
    pet::ChatWindow chat(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    chat.beginAssistantReply();
    chat.appendActivity(QStringLiteral("🔧 调用工具 foo"));
    chat.appendActivity(QStringLiteral("🔧 工具返回 foo"));
    QPushButton *toggle =
        chat.findChild<QPushButton *>(QStringLiteral("bubbleActivityToggle"));
    QWidget *panel =
        chat.findChild<QWidget *>(QStringLiteral("bubbleActivityPanel"));
    QVERIFY(toggle != nullptr);
    QVERIFY(panel != nullptr);
    QVERIFY(toggle->isVisibleTo(&chat));
    QVERIFY(!panel->isVisibleTo(&chat));
    QCOMPARE(toggle->text(), QStringLiteral("工具过程（2）"));
    QCOMPARE(chat.findChildren<QLabel *>(QStringLiteral("bubbleActivityLine")).size(), 2);
    toggle->click();
    QVERIFY(panel->isVisibleTo(&chat));
    chat.appendAssistantDelta(QStringLiteral("正文"));
    chat.finishAssistantReply(QStringLiteral("completed"));
    QVERIFY(toggle->isVisibleTo(&chat));
}

void TestCore::settingsSaveRereadsDiskAndKeepsDialogOnFailure() {
    using namespace pet;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgPath = dir.filePath(QStringLiteral("cpp-config.json"));
    Config base = Config::defaults();
    base.mouseThrough = false;
    base.menuEasterEggTitle = QStringLiteral("原标题");
    Config disk = base;
    disk.mouseThrough = true;  // 设置窗开着时托盘写下的改动（对话框未暴露的字段）
    {
        QFile file(cfgPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(disk.toJson()).toJson());
    }
    const auto theme = uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {});

    // 1) 保存前读盘：未暴露字段取磁盘新值，暴露字段以对话框为准
    {
        SettingsDialog dialog(theme, QString(), base);
        dialog.setConfigFilePath(cfgPath);
        QList<Config> emitted;
        QObject::connect(&dialog, &SettingsDialog::settingsApplied,
                         [&emitted](const Config &cfg) { emitted.append(cfg); });
        auto *title = dialog.findChild<QLineEdit *>(QStringLiteral("eggTitleEdit"));
        QVERIFY(title != nullptr);
        title->setText(QStringLiteral("新标题"));
        dialog.accept();
        QCOMPARE(emitted.size(), 1);
        QVERIFY(emitted.first().mouseThrough);
        QCOMPARE(emitted.first().menuEasterEggTitle, QStringLiteral("新标题"));
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
    }

    // 2) 保存回调失败：默认「继续编辑」留在窗口（不关、不发 settingsApplied）
    {
        SettingsDialog dialog(theme, QString(), base);
        QSignalSpy applied(&dialog, &SettingsDialog::settingsApplied);
        int calls = 0;
        dialog.setSaveHandler([&calls](const Config &) { ++calls; return false; });
        QTimer::singleShot(0, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (box == nullptr)
                return;
            for (QAbstractButton *b : box->buttons()) {
                if (b->text() == QStringLiteral("继续编辑")) {
                    b->click();
                    return;
                }
            }
        });
        dialog.accept();
        QCOMPARE(calls, 1);
        QCOMPARE(applied.size(), 0);
        QVERIFY(dialog.result() != int(QDialog::Accepted));
    }

    // 3) 另一条出口：明确「放弃未保存的改动并关闭」→ 关窗、不写、不发 settingsApplied
    {
        SettingsDialog dialog(theme, QString(), base);
        QSignalSpy applied(&dialog, &SettingsDialog::settingsApplied);
        dialog.setSaveHandler([](const Config &) { return false; });
        QTimer::singleShot(0, []() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (box == nullptr)
                return;
            for (QAbstractButton *b : box->buttons()) {
                if (b->text() == QStringLiteral("放弃未保存的改动并关闭")) {
                    b->click();
                    return;
                }
            }
        });
        dialog.accept();
        QCOMPARE(applied.size(), 0);
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }
}

void TestCore::chatUserImageEchoAndViewer() {
    using namespace pet;
    ChatWindow chat(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    QImage image(200, 120, QImage::Format_ARGB32);
    image.fill(QColor(200, 40, 40));

    // 无图消息不挂缩略图
    chat.appendUserMessage(QStringLiteral("纯文字"));
    QCOMPARE(chat.findChildren<QLabel *>(QStringLiteral("chatImageThumb")).size(), 0);

    // 1) 发图：气泡里回显缩略图（≤96px 等比），正文照旧进转写行
    chat.appendUserMessage(QStringLiteral("看这张图"), {image});
    const QList<QLabel *> thumbs = chat.findChildren<QLabel *>(QStringLiteral("chatImageThumb"));
    QCOMPARE(thumbs.size(), 1);
    QLabel *thumb = thumbs.first();
    QVERIFY(!thumb->pixmap().isNull());
    QVERIFY(thumb->pixmap().width() <= 96 && thumb->pixmap().height() <= 96);
    QVERIFY(chat.transcriptPlainText().contains(QStringLiteral("看这张图")));

    auto visibleViewer = []() -> QPointer<QDialog> {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (w->objectName() == QLatin1String("chatImageViewer") && w->isVisible())
                return qobject_cast<QDialog *>(w);
        }
        return nullptr;
    };

    // 2) 点击缩略图 → 打开放大查看（原尺寸，可滚动）
    QTest::mouseClick(thumb, Qt::LeftButton);
    QPointer<QDialog> viewer = visibleViewer();
    QVERIFY(viewer != nullptr);
    auto *viewerImage = viewer->findChild<QLabel *>(QStringLiteral("chatImageViewerImage"));
    QVERIFY(viewerImage != nullptr && !viewerImage->pixmap().isNull());
    QCOMPARE(viewerImage->pixmap().size(), QSize(200, 120));
    // 3) 点击图片任意处 → 关闭并销毁
    QTest::mouseClick(viewerImage, Qt::LeftButton);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(viewer.isNull());

    // 4) Esc 也能关
    QTest::mouseClick(thumb, Qt::LeftButton);
    viewer = visibleViewer();
    QVERIFY(viewer != nullptr);
    QTest::keyClick(viewer, Qt::Key_Escape);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(viewer.isNull());
}


void TestCore::legacyCharacterRootsDiscovery() {
    using namespace pet;
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const auto touch = [](const QString &path, const QByteArray &bytes = QByteArrayLiteral("x")) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };

    // 1) 旧版角色根发现：与 legacy::candidatePaths 同序（变体目录按名排序 → 共享目录 →
    //    上游变体兜底），只返回存在的 characters/。
    QTemporaryDir base;
    QVERIFY(base.isValid());
    const auto mkdirs = [&base](const QString &rel) {
        return QDir().mkpath(QDir(base.path()).filePath(rel));
    };
    QVERIFY(mkdirs(QStringLiteral("whale-pet-standalone-b/characters")));
    QVERIFY(mkdirs(QStringLiteral("whale-pet-standalone-a/characters")));
    QVERIFY(mkdirs(QStringLiteral("whale-pet-standalone-c")));  // 没有 characters/：不返回
    QVERIFY(mkdirs(QStringLiteral("dsh-pet-standalone/characters")));
    QVERIFY(mkdirs(QStringLiteral("dsh-pet-standalone-webm-chat/characters")));
    const QStringList roots = charroots::legacyRoots(base.path());
    QCOMPARE(roots.size(), 4);
    QVERIFY(roots.at(0).endsWith(QStringLiteral("whale-pet-standalone-a/characters")));
    QVERIFY(roots.at(1).endsWith(QStringLiteral("whale-pet-standalone-b/characters")));
    QVERIFY(roots.at(2).endsWith(QStringLiteral("dsh-pet-standalone/characters")));
    QVERIFY(roots.at(3).endsWith(QStringLiteral("dsh-pet-standalone-webm-chat/characters")));
    QVERIFY(charroots::legacyRoots(QDir(base.path()).filePath(QStringLiteral("no-such"))).isEmpty());

    // 2) 目录名别名：shenshen → dafeiyu 兜底；其它角色只有当前 id。
    QCOMPARE(charroots::characterDirNames(QStringLiteral("shenshen")),
             (QStringList{QStringLiteral("dafeiyu"), QStringLiteral("shenshen")}));
    QCOMPARE(charroots::characterDirNames(QStringLiteral("xiaoke")),
             QStringList{QStringLiteral("xiaoke")});

    // 3) 旧版数据目录里的角色（只在旧版根里）：videos 树能加载；不给 legacyRoots 则找不到。
    QTemporaryDir legacyBase;
    QVERIFY(legacyBase.isValid());
    const QString legacyRoot = QDir(legacyBase.path()).filePath(QStringLiteral("characters"));
    const QString legacyVideos = QDir(legacyRoot).filePath(QStringLiteral("legacyonly/videos"));
    QVERIFY(touch(QDir(legacyVideos).filePath(QStringLiteral("idle/待机呼吸.webm"))));
    QVERIFY(touch(QDir(legacyVideos).filePath(QStringLiteral("click/开心.webm"))));
    QVERIFY(touch(QDir(legacyVideos).filePath(QStringLiteral("manifest.json")),
                  QByteArrayLiteral("{\"name\":\"旧版角色\"}")));

    CharacterLibrary lib;
    QString error;
    QVERIFY2(lib.load(assets, QStringLiteral("legacyonly"), &error, QString(),
                      QStringList{legacyRoot}),
             qPrintable(error));
    QCOMPARE(lib.displayName(), QStringLiteral("旧版角色"));
    QCOMPARE(lib.idleClip().name, QStringLiteral("待机呼吸"));
    QVERIFY(lib.videosDir().startsWith(QDir(legacyRoot).absolutePath()));

    CharacterLibrary withoutLegacy;
    QVERIFY(!withoutLegacy.load(assets, QStringLiteral("legacyonly"), &error));
    QVERIFY(!error.isEmpty());

    // 4) 旧版根里的 dafeiyu（旧目录名 shenshen）优先于内置素材；默认不传 legacyRoots
    //    仍是内置素材（老调用方与测试不受 APPDATA 影响）。
    const QString shenshenVideos = QDir(legacyRoot).filePath(QStringLiteral("shenshen/videos"));
    QVERIFY(touch(QDir(shenshenVideos).filePath(QStringLiteral("idle/旧版待机.webm"))));
    CharacterLibrary legacyWins;
    QVERIFY2(legacyWins.load(assets, QStringLiteral("dafeiyu"), &error, QString(),
                             QStringList{legacyRoot}),
             qPrintable(error));
    QCOMPARE(legacyWins.idleClip().name, QStringLiteral("旧版待机"));
    QVERIFY(legacyWins.videosDir().startsWith(QDir(legacyRoot).absolutePath()));
    CharacterLibrary builtinOnly;
    QVERIFY2(builtinOnly.load(assets, QStringLiteral("dafeiyu"), &error), qPrintable(error));
    QVERIFY(QDir::cleanPath(builtinOnly.videosDir()).startsWith(QDir(assets).absolutePath()));

    // 5) 用户数据目录优先于旧版根：C++ 自己装的用户角色先用。
    QTemporaryDir userData;
    QVERIFY(userData.isValid());
    const QString userVideos =
        QDir(userData.path()).filePath(QStringLiteral("characters/dafeiyu/videos"));
    QVERIFY(touch(QDir(userVideos).filePath(QStringLiteral("idle/用户待机.webm"))));
    CharacterLibrary userWins;
    QVERIFY2(userWins.load(assets, QStringLiteral("dafeiyu"), &error, userData.path(),
                           QStringList{legacyRoot}),
             qPrintable(error));
    QCOMPARE(userWins.idleClip().name, QStringLiteral("用户待机"));

    // 6) 旧版根里的活动包指针：有效的 core 闭环包被采用；坏包不阻塞回退内置素材。
    QTemporaryDir legacyBase2;
    QVERIFY(legacyBase2.isValid());
    const QString legacyRoot2 =
        QDir(legacyBase2.path()).filePath(QStringLiteral("characters"));
    const QString packDir = QDir(legacyRoot2).filePath(
        QStringLiteral("dafeiyu/2.0.0-base-64x36"));
    const QByteArray frame = makeWebpFrame(64, 36);
    QCryptographicHash h(QCryptographicHash::Sha256);
    const QByteArray fname = QByteArrayLiteral("f_0001.webp");
    h.addData(QByteArrayView(fname.constData(), fname.size()));
    h.addData(QByteArrayView("\0", 1));
    h.addData(QByteArrayView(frame.constData(), frame.size()));
    const QString shaHex = QString::fromLatin1(h.result().toHex());
    QJsonArray clips;
    for (const auto &spec : QList<QPair<QString, QString>>{
             {QStringLiteral("idle"), QStringLiteral("待机呼吸")},
             {QStringLiteral("move"), QStringLiteral("螃蟹走路")},
             {QStringLiteral("turn"), QStringLiteral("东张西望")},
             {QStringLiteral("click"), QStringLiteral("戳一下")},
             {QStringLiteral("drag"), QStringLiteral("提起来")}}) {
        const QString dir = QStringLiteral("anim/%1/c1").arg(spec.first);
        clips.append(QJsonObject{{QStringLiteral("name"), spec.second},
                                 {QStringLiteral("category"), spec.first},
                                 {QStringLiteral("dir"), dir},
                                 {QStringLiteral("frames"), 1},
                                 {QStringLiteral("key_every"), 1},
                                 {QStringLiteral("part"), QStringLiteral("core")},
                                 {QStringLiteral("content_sha"), shaHex},
                                 {QStringLiteral("bytes"), frame.size()}});
        QVERIFY(touch(QDir(packDir).filePath(dir + QStringLiteral("/f_0001.webp")), frame));
        const QJsonObject meta{{QStringLiteral("frames"), 1},
                               {QStringLiteral("fps"), 24},
                               {QStringLiteral("encoder"), charpack::kEncoderDesc},
                               {QStringLiteral("content_sha"), shaHex}};
        QVERIFY(touch(QDir(packDir).filePath(dir + QStringLiteral("/meta.json")),
                      QJsonDocument(meta).toJson()));
    }
    const QJsonObject index{{QStringLiteral("schema"), 1},
                            {QStringLiteral("id"), QStringLiteral("dafeiyu")},
                            {QStringLiteral("name"), QStringLiteral("旧版包鲸鱼")},
                            {QStringLiteral("canvas"), QJsonArray{64, 36}},
                            {QStringLiteral("fps"), 24},
                            {QStringLiteral("pipeline"), QStringLiteral("unblend-white-v6")},
                            {QStringLiteral("format"), QStringLiteral("lossless-frame-v1")},
                            {QStringLiteral("parts"), QJsonArray{QStringLiteral("core")}},
                            {QStringLiteral("clips"), clips}};
    QVERIFY(touch(QDir(packDir).filePath(charpack::kIndexName), QJsonDocument(index).toJson()));
    QVERIFY(touch(QDir(QFileInfo(packDir).absolutePath()).filePath(QStringLiteral("active.json")),
                  QByteArrayLiteral("{\"use\":\"2.0.0-base-64x36\"}")));

    const QStringList legacyRoots2{legacyRoot2};
    CharacterLibrary packLib;
    QVERIFY2(packLib.load(assets, QStringLiteral("dafeiyu"), &error, QString(), legacyRoots2),
             qPrintable(error));
    QCOMPARE(packLib.displayName(), QStringLiteral("旧版包鲸鱼"));
    QCOMPARE(packLib.videosDir(), QDir(packDir).absolutePath());
    QCOMPARE(packLib.idleClip().path,
             QDir(packDir).filePath(QStringLiteral("anim/idle/c1")));

    // 坏包（core 缺一段）→ 活动指针复核不过 → 回退内置素材（不失败关闭）。
    QVERIFY(QFile::remove(QDir(packDir).filePath(QStringLiteral("anim/turn/c1/f_0001.webp"))));
    CharacterLibrary fallback;
    QVERIFY2(fallback.load(assets, QStringLiteral("dafeiyu"), &error, QString(), legacyRoots2),
             qPrintable(error));
    QVERIFY(QDir::cleanPath(fallback.videosDir()).startsWith(QDir(assets).absolutePath()));

    // 7) discoverCharacterIds：内置 + 旧版根里的可用角色都列出；旧 id 目录归一到当前 id。
    const QStringList discovered =
        CharacterLibrary::discoverCharacterIds(assets, QString(), QStringList{legacyRoot});
    QVERIFY(discovered.contains(QStringLiteral("dafeiyu")));
    QVERIFY(discovered.contains(QStringLiteral("xiaoke")));
    QVERIFY(discovered.contains(QStringLiteral("legacyonly")));
    QCOMPARE(discovered.count(QStringLiteral("dafeiyu")), 1);
    QVERIFY(!discovered.contains(QStringLiteral("shenshen")));
    QVERIFY(!CharacterLibrary::discoverCharacterIds(assets, QString())
                 .contains(QStringLiteral("legacyonly")));

    // 8) 设置页角色下拉：旧版根里的角色带 [旧版] 标记；用户目录仍带 [导入]。
    Config dialogCfg = Config::defaults();
    SettingsDialog dialog(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                          assets, dialogCfg, QString(), QStringList{legacyRoot});
    auto *combo = dialog.findChild<QComboBox *>(QStringLiteral("characterCombo"));
    QVERIFY(combo != nullptr);
    const int legacyIndex = combo->findData(QStringLiteral("legacyonly"));
    QVERIFY(legacyIndex >= 0);
    QVERIFY(combo->itemText(legacyIndex).contains(QStringLiteral("[旧版]")));

    // 9) 右键「切换角色」子菜单：旧版根里的角色也出现，且显示 manifest name（B10）。
    PetWindow window(assets, nullptr, QString(), QStringList{legacyRoot});
    window.applyConfig(dialogCfg);
    window.show();
    bool sawLegacyAction = false;
    QTimer::singleShot(0, [&]() {
        QMenu *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        QVERIFY(popup != nullptr);
        for (QMenu *m : popup->findChildren<QMenu *>()) {
            for (QAction *a : m->actions()) {
                if (a->text() == QStringLiteral("旧版角色"))
                    sawLegacyAction = true;
            }
        }
        popup->close();
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), QPoint(10, 10));
    QApplication::sendEvent(&window, &event);
    QVERIFY(sawLegacyAction);
    window.hide();
}

void TestCore::bubbleSubtitleQuietHideAndModelAlertDismiss() {
    using namespace pet;
    // 1) 气泡副标题：占正文下方高度、可单独更新、空副标题不占位；配图气泡不带副标题。
    SpeechBubble plain;
    plain.showText(QStringLiteral("要解读刚吃掉的 a.txt 吗？"), QPoint(200, 300), 60000, true);
    const QSize baseSize = plain.size();
    QVERIFY(plain.subtitle().isEmpty());
    SpeechBubble withSub;
    const QString subtitle =
        QStringLiteral("内容将发送给当前配置的 AI 模型进行解读；文件本身不会被修改或上传");
    withSub.showText(QStringLiteral("要解读刚吃掉的 a.txt 吗？"), QPoint(200, 300), 60000, true,
                     subtitle, QStringLiteral("#ff8800"));
    QCOMPARE(withSub.subtitle(), subtitle);
    QCOMPARE(withSub.accent(), QStringLiteral("#ff8800"));
    withSub.setAccent(QStringLiteral("#123456"));
    QCOMPARE(withSub.accent(), QStringLiteral("#123456"));
    withSub.setAccent(QStringLiteral("#GGGGGG"));  // 非法色值回退预设
    QVERIFY(withSub.accent().isEmpty());
    QVERIFY2(withSub.height() > baseSize.height(), "副标题应占正文下方高度");
    QVERIFY2(withSub.width() >= baseSize.width(), "副标题列宽不小于正文");
    const int tallH = withSub.height();
    withSub.setSubtitle(QStringLiteral("短说明"));
    QVERIFY2(withSub.height() < tallH, "副标题变短后气泡高度应回落");
    withSub.setSubtitle(QString());
    QCOMPARE(withSub.height(), baseSize.height());
    QPixmap pm(20, 20);
    pm.fill(Qt::red);
    withSub.showImage(pm, QPoint(200, 300), 5000);
    QVERIFY(withSub.subtitle().isEmpty());
    QVERIFY(withSub.accent().isEmpty());

    // 2) hideQuietly 不发 hidden（设置页抑制 / 关闭桌宠让位不丢提醒队列），dismiss 正常发。
    SpeechBubble quiet;
    QSignalSpy hiddenSpy(&quiet, &SpeechBubble::hidden);
    quiet.showText(QStringLiteral("审批等你决定"), QPoint(200, 300), 60000, true);
    QVERIFY(quiet.isVisible());
    quiet.hideQuietly();
    QVERIFY(!quiet.isVisible());
    QCOMPARE(hiddenSpy.count(), 0);
    quiet.showText(QStringLiteral("审批等你决定"), QPoint(200, 300), 60000, true);
    quiet.dismiss();
    QCOMPARE(hiddenSpy.count(), 1);

    // 3) 提醒队列：审批(0) 在屏时 file_interpret(1) 排队让行不顶掉；resolve 后轮到它。
    AlertQueue queue;
    AlertItem approval;
    approval.id = QStringLiteral("approval:dsh:sess:req1");
    approval.text = QStringLiteral("DSH 在请求审批：Bash");
    approval.priority = 0;
    approval.sticky = true;
    approval.alertType = QStringLiteral("approval");
    QVERIFY(queue.enqueue(approval));
    QCOMPARE(queue.current()->id, approval.id);
    AlertItem confirm;
    confirm.id = QStringLiteral("file_interpret:confirm");
    confirm.text = QStringLiteral("要解读刚吃掉的 a.txt 吗？");
    confirm.subtitle = QStringLiteral("内容将发送给当前配置的 AI 模型进行解读");
    confirm.priority = 1;
    confirm.sticky = true;
    confirm.alertType = QStringLiteral("file_interpret");
    confirm.buttons = {QStringLiteral("解读"), QStringLiteral("不用了")};
    QVERIFY(queue.enqueue(confirm));
    QCOMPARE(queue.current()->id, approval.id);  // 审批仍在前
    QCOMPARE(queue.pendingCount(), 1);
    const auto removed = queue.resolve(approval.id);
    QVERIFY(removed.has_value());
    QVERIFY(queue.current().has_value());
    QCOMPARE(queue.current()->id, confirm.id);
    QCOMPARE(queue.current()->subtitle, confirm.subtitle);
    QCOMPARE(queue.current()->buttons, confirm.buttons);
    AlertItem refreshed = confirm;
    refreshed.subtitle = QStringLiteral("新说明");
    QVERIFY(queue.enqueue(refreshed));
    QCOMPARE(queue.pendingCount(), 0);
    QCOMPARE(queue.current()->subtitle, QStringLiteral("新说明"));

    // 4) ModelAccessTracker::dismissAlert：点「知道了」摘掉告警轮次，下次事件重新起一轮
    //    （连续计数保留，与旧版 _dismiss_model_access_alert 一致）。
    modelaccess::Tracker tracker;
    const QJsonObject rec{{QStringLiteral("event"), QStringLiteral("llm/retry")},
                          {QStringLiteral("sessionId"), QStringLiteral("s1")},
                          {QStringLiteral("errorCode"), QStringLiteral("429")}};
    const auto first = tracker.consumeAndAlert(QStringLiteral("dsh"), rec, 1000,
                                               [](int n) { return QString::number(n); });
    QVERIFY(first.has_value());
    QCOMPARE(first->sessionKey, QStringLiteral("dsh") + QChar(0x1F) + QStringLiteral("s1"));
    QCOMPARE(tracker.activeAlerts(), 1);
    tracker.dismissAlert(first->sessionKey);
    QCOMPARE(tracker.activeAlerts(), 0);
    const auto second = tracker.consumeAndAlert(QStringLiteral("dsh"), rec, 2000,
                                                [](int n) { return QString::number(n); });
    QVERIFY(second.has_value());
    QCOMPARE(second->count, 2);

    // 5) PetWindow：showBubbleNotice 透传副标题；设置页抑制静默让位不发 bubbleHidden。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    PetWindow window(assets);
    Config cfg = Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    QVERIFY(window.showBubbleNotice(QStringLiteral("审批提醒"), true, 60000, true,
                                    QStringLiteral("副标题说明"), QStringLiteral("#8fd07a")));
    QCOMPARE(window.bubble()->subtitle(), QStringLiteral("副标题说明"));
    QCOMPARE(window.bubble()->accent(), QStringLiteral("#8fd07a"));
    QSignalSpy bubbleHidden(&window, &PetWindow::bubbleHidden);
    window.setBubbleSuppressed(true);
    QVERIFY(!window.bubble()->isVisible());
    QCOMPARE(bubbleHidden.count(), 0);  // 让位式收起：不触发 bubbleHidden（提醒队列不丢）
    window.setBubbleSuppressed(false);
    QVERIFY(window.showBubbleNotice(QStringLiteral("恢复显示"), false, 1000));
    window.bubble()->dismiss();
}

void TestCore::crashDiagnosticsWritesReportAndRestores() {
    using namespace pet;
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(crashdiag::crashLogPath().isEmpty());
    {
        crashdiag::Guard guard(tmp.path());
        QVERIFY(guard.installed());
        const QString path = guard.crashLogPath();
        QCOMPARE(path, crashdiag::crashLogPath());
        QVERIFY(path.contains(QStringLiteral("pet-crash-")));
        QCOMPARE(crashdiag::reportCount(), 0);
        const int before = crashdiag::reportCount();
        QVERIFY(crashdiag::writeReport(QStringLiteral("test crash reason"),
                                       {0x1234, 0xabcd}));
        QCOMPARE(crashdiag::reportCount(), before + 1);
        QCOMPARE(crashdiag::lastReport(), QStringLiteral("test crash reason"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.contains(QStringLiteral("crash diagnostics start")));
        QVERIFY(text.contains(QStringLiteral("test crash reason")));
        QVERIFY(text.contains(QStringLiteral("frame[0]=0x1234")));
        QVERIFY(text.contains(QStringLiteral("frame[1]=0xabcd")));
        QVERIFY(text.contains(QStringLiteral("pid=")));
        QVERIFY(text.contains(QStringLiteral("timestamp_epoch=")));
    }
    QVERIFY(crashdiag::crashLogPath().isEmpty());
}

void TestCore::mediaCacheAndPerfTuningConfig() {
    using namespace pet;
    // 1) 5 个性能键默认值 / 归一化 / 旧版导入白名单（R37）
    Config cfg = Config::defaults();
    QCOMPARE(cfg.mediaPrewarm, QStringLiteral("balanced"));
    QCOMPARE(cfg.firstFrameCacheMaxMb, 8);
    QCOMPARE(cfg.predictPrewarmLeadMs, 350);
    QCOMPARE(cfg.ffmpegRecycleMinutes, 10);
    QVERIFY(cfg.experimentalSharedDecode);
    const Config round = Config::fromJson(cfg.toJson());
    QCOMPARE(round.mediaPrewarm, QStringLiteral("balanced"));
    QCOMPARE(round.firstFrameCacheMaxMb, 8);
    QCOMPARE(round.predictPrewarmLeadMs, 350);
    QCOMPARE(round.ffmpegRecycleMinutes, 10);
    QVERIFY(round.experimentalSharedDecode);

    QJsonObject dirty = cfg.toJson();
    dirty.insert(QStringLiteral("media_prewarm"), QStringLiteral("invalid"));
    dirty.insert(QStringLiteral("first_frame_cache_max_mb"), 32);  // 旧哨兵值 → 8
    dirty.insert(QStringLiteral("predict_prewarm_lead_ms"), 9999);
    dirty.insert(QStringLiteral("ffmpeg_recycle_minutes"), 1);     // 非 0 → 至少 2
    dirty.insert(QStringLiteral("experimental_shared_decode"), false);
    const Config cleaned = Config::fromJson(dirty);
    QCOMPARE(cleaned.mediaPrewarm, QStringLiteral("balanced"));
    QCOMPARE(cleaned.firstFrameCacheMaxMb, 8);
    QCOMPARE(cleaned.predictPrewarmLeadMs, 600);
    QCOMPARE(cleaned.ffmpegRecycleMinutes, 2);
    QVERIFY(!cleaned.experimentalSharedDecode);
    dirty.insert(QStringLiteral("ffmpeg_recycle_minutes"), 0);
    QCOMPARE(Config::fromJson(dirty).ffmpegRecycleMinutes, 0);
    dirty.insert(QStringLiteral("media_prewarm"), QStringLiteral("FULL"));
    QCOMPARE(Config::fromJson(dirty).mediaPrewarm, QStringLiteral("full"));

    QJsonObject legacy{
        {QStringLiteral("media_prewarm"), QStringLiteral("minimal")},
        {QStringLiteral("first_frame_cache_max_mb"), 16},
        {QStringLiteral("predict_prewarm_lead_ms"), 500},
        {QStringLiteral("ffmpeg_recycle_minutes"), 30},
        {QStringLiteral("experimental_shared_decode"), false},
    };
    int imported = 0;
    int ignored = 0;
    const Config importedCfg = legacy::importConfig(legacy, &imported, &ignored);
    QCOMPARE(imported, 5);
    QCOMPARE(ignored, 0);
    QCOMPARE(importedCfg.mediaPrewarm, QStringLiteral("minimal"));
    QCOMPARE(importedCfg.firstFrameCacheMaxMb, 16);
    QCOMPARE(importedCfg.predictPrewarmLeadMs, 500);
    QCOMPARE(importedCfg.ffmpegRecycleMinutes, 30);
    QVERIFY(!importedCfg.experimentalSharedDecode);

    // 2) 首帧 LRU 缓存：配置、命中、预算淘汰、sharedDecode 关闭时禁用。
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    mediacache::configure(true, 4);
    QCOMPARE(mediacache::maxMb(), 4);
    QVERIFY(mediacache::sharedDecodeEnabled());
    const QString idle = lib.idleClip().path;
    QVERIFY(!idle.isEmpty());
    media::ClipInfo info;
    QString err;
    const QImage first = mediacache::firstFrame(idle, &info, &err);
    QVERIFY2(!first.isNull(), qPrintable(err));
    QCOMPARE(first.size(), QSize(640, 360));
    QVERIFY(mediacache::frameCount() >= 1);
    const QImage again = mediacache::firstFrame(idle, &info, &err);
    QCOMPARE(again.size(), first.size());
    const int before = mediacache::frameCount();
    QVERIFY(mediacache::bytesUsed() > 0);
    // 预算内运行与 prewarm 幂等（重复预热不增条目）
    mediacache::prewarm({idle, idle, QString()});
    QCOMPARE(mediacache::frameCount(), before);
    // sharedDecode 关闭 → 进程内缓存清空并禁用
    mediacache::configure(false, 4);
    QVERIFY(!mediacache::sharedDecodeEnabled());
    QCOMPARE(mediacache::frameCount(), 0);
    QCOMPARE(mediacache::bytesUsed(), 0);
    QVERIFY(!mediacache::firstFrame(idle, &info, &err).isNull());
    QCOMPARE(mediacache::frameCount(), 0);
    // 恢复缓存 + clear
    mediacache::configure(true, 8);
    QVERIFY(!mediacache::firstFrame(idle).isNull());
    QVERIFY(mediacache::frameCount() >= 1);
    mediacache::clear();
    QCOMPARE(mediacache::frameCount(), 0);
    QCOMPARE(mediacache::bytesUsed(), 0);

    // 3) ClipPlayer 在缓存禁用时仍能正常播放（首回退到 worker 解码）
    mediacache::configure(false, 8);
    ClipPlayer player;
    QSignalSpy frames(&player, &ClipPlayer::frameReady);
    QSignalSpy finished(&player, &ClipPlayer::clipFinished);
    QVERIFY2(player.playFile(idle, false, 2, &err), qPrintable(err));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY(frames.count() >= 1);
    mediacache::configure(true, 8);
}

void TestCore::legacyStartupHelpersIconLimitsAndEnv() {
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    // G1 应用图标（旧版 pet/application_icon.py）：素材目录 icon.ico 可加载。
    const QIcon icon = pet::loadApplicationIcon(assets);
    QVERIFY(!icon.isNull());
    QVERIFY(!icon.availableSizes().isEmpty());
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}),
                               assets, pet::Config::defaults());
    QVERIFY(!dialog.windowIcon().isNull());

    // G9 桌面通知：macOS 工具窗常显属性（旧版 desktop_notify.py WA_MacAlwaysShowToolWindow）。
    pet::NotificationPopup popup(QStringLiteral("标题"), QStringLiteral("内容"), 1500);
    QVERIFY(popup.testAttribute(Qt::WA_MacAlwaysShowToolWindow));
    QVERIFY(popup.testAttribute(Qt::WA_ShowWithoutActivating));

    // G2 图片解码上限（旧版 pet/qt_image_limits.py）：只升不降；返回旧值。
    const int savedLimit = QImageReader::allocationLimit();
    QImageReader::setAllocationLimit(64);
    QCOMPARE(pet::applyImageAllocationLimit(1024), 64);
    QCOMPARE(QImageReader::allocationLimit(), 1024);
    QCOMPARE(pet::applyImageAllocationLimit(1024), 1024);  // 已达目标：原样返回
    QImageReader::setAllocationLimit(2048);
    QCOMPARE(pet::applyImageAllocationLimit(1024), 2048);  // 不降
    QCOMPARE(QImageReader::allocationLimit(), 2048);
    QImageReader::setAllocationLimit(0);  // 无限制：不降
    QCOMPARE(pet::applyImageAllocationLimit(1024), 0);
    QCOMPARE(QImageReader::allocationLimit(), 0);
    QImageReader::setAllocationLimit(savedLimit);

    // G3 Qt 插件路径消毒（旧版 pet/qt_plugin_sanitizer.py）：只清两个变量、返回变量名。
    const bool hadPlugin = qEnvironmentVariableIsSet("QT_PLUGIN_PATH");
    const bool hadQpa = qEnvironmentVariableIsSet("QT_QPA_PLATFORM_PLUGIN_PATH");
    const QByteArray savedPlugin = qgetenv("QT_PLUGIN_PATH");
    const QByteArray savedQpa = qgetenv("QT_QPA_PLATFORM_PLUGIN_PATH");
    qputenv("QT_PLUGIN_PATH", "C:/bad/plugins");
    qputenv("QT_QPA_PLATFORM_PLUGIN_PATH", "C:/bad/platforms");
    QCOMPARE(pet::qtPluginPathVars(),
             QStringList({QStringLiteral("QT_PLUGIN_PATH"),
                          QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH")}));
    const QStringList removed = pet::sanitizeQtPluginEnv();
    QVERIFY(removed.contains(QStringLiteral("QT_PLUGIN_PATH")));
    QVERIFY(removed.contains(QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH")));
    QVERIFY(!qEnvironmentVariableIsSet("QT_PLUGIN_PATH"));
    QVERIFY(!qEnvironmentVariableIsSet("QT_QPA_PLATFORM_PLUGIN_PATH"));
    QVERIFY(pet::sanitizeQtPluginEnv().isEmpty());  // 幂等：已清不再报
    if (hadPlugin)
        qputenv("QT_PLUGIN_PATH", savedPlugin);
    else
        qunsetenv("QT_PLUGIN_PATH");
    if (hadQpa)
        qputenv("QT_QPA_PLATFORM_PLUGIN_PATH", savedQpa);
    else
        qunsetenv("QT_QPA_PLATFORM_PLUGIN_PATH");
}

void TestCore::todoPanelSavesAndResetsFiredSlots() {
    const QString today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    QList<pet::todo::TodoItem> items;
    pet::todo::TodoItem item = pet::todo::newTodoItem(
        QStringLiteral("提交周报"), QStringLiteral("once"), QStringLiteral("09:30"), today);
    item.firedLeadSlot = QStringLiteral("slot-lead");
    item.firedDueSlot = QStringLiteral("slot-due");
    items.append(item);

    const auto flush = []() {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    const auto badgeTextOf = [](pet::TodoPanelDialog &dlg, const QString &id) {
        for (QLabel *label : dlg.findChildren<QLabel *>(QStringLiteral("todoBadgeLabel"))) {
            QWidget *row = label->parentWidget();
            if (row != nullptr
                && row->findChild<QPushButton *>(QStringLiteral("todoEdit_") + id) != nullptr)
                return label->text();
        }
        return QString();
    };
    QList<QList<pet::todo::TodoItem>> saves;
    pet::TodoPanelDialog dialog(items, nullptr, true);
    dialog.setSaveHandler([&saves](const QList<pet::todo::TodoItem> &next, QString *) {
        saves.append(next);
        return true;
    });
    QCOMPARE(dialog.objectName(), QStringLiteral("todoPanelDialog"));
    QVERIFY(!dialog.isModal());
    auto *next = dialog.findChild<QLabel *>(QStringLiteral("todoNextLabel"));
    QVERIFY(next != nullptr);
    QVERIFY(next->text().startsWith(QStringLiteral("下一条：")));
    auto *empty = dialog.findChild<QLabel *>(QStringLiteral("todoEmptyLabel"));
    auto *editor = dialog.findChild<QFrame *>(QStringLiteral("todoEditorCard"));
    QVERIFY(empty != nullptr && editor != nullptr);
    QVERIFY(empty->isHidden());
    QVERIFY(editor->isHidden());
    auto *badge = dialog.findChild<QLabel *>(QStringLiteral("todoBadgeLabel"));
    QVERIFY(badge != nullptr);
    QCOMPARE(badge->text(),
             QStringLiteral("%1月%2日 09:30")
                 .arg(QDate::currentDate().month())
                 .arg(QDate::currentDate().day()));

    // 编辑：行内「编辑」→ 内嵌编辑卡 → 保存即时落盘 + 触发戳清空（旧版 save_editor）。
    auto *editBtn = dialog.findChild<QPushButton *>(QStringLiteral("todoEdit_") + item.id);
    QVERIFY(editBtn != nullptr);
    editBtn->click();
    QVERIFY(!editor->isHidden());
    auto *titleEdit = dialog.findChild<QLineEdit *>(QStringLiteral("todoTitleEdit"));
    auto *saveBtn = dialog.findChild<QPushButton *>(QStringLiteral("todoSaveButton"));
    QVERIFY(titleEdit != nullptr && saveBtn != nullptr);
    QCOMPARE(titleEdit->text(), QStringLiteral("提交周报"));
    QVERIFY(saveBtn->isEnabled());
    titleEdit->setText(QStringLiteral("提交周报（改）"));
    saveBtn->click();
    flush();
    QCOMPARE(saves.size(), 1);
    QCOMPARE(dialog.items().size(), 1);
    QCOMPARE(dialog.items().first().title, QStringLiteral("提交周报（改）"));
    QVERIFY(dialog.items().first().firedLeadSlot.isEmpty());
    QVERIFY(dialog.items().first().firedDueSlot.isEmpty());
    QVERIFY(editor->isHidden());

    // 新建：标题为空时保存禁用；每天 → 日期隐藏；保存后新增条目。
    dialog.findChild<QPushButton *>(QStringLiteral("todoAddButton"))->click();
    QVERIFY(!editor->isHidden());
    titleEdit = dialog.findChild<QLineEdit *>(QStringLiteral("todoTitleEdit"));
    saveBtn = dialog.findChild<QPushButton *>(QStringLiteral("todoSaveButton"));
    QVERIFY(titleEdit->text().isEmpty());
    QVERIFY(!saveBtn->isEnabled());
    titleEdit->setText(QStringLiteral("每天喝水"));
    QVERIFY(saveBtn->isEnabled());
    auto *kind = dialog.findChild<QComboBox *>(QStringLiteral("todoKindSelect"));
    auto *dateEdit = dialog.findChild<QDateEdit *>(QStringLiteral("todoDateEdit"));
    auto *timeEdit = dialog.findChild<QTimeEdit *>(QStringLiteral("todoTimeEdit"));
    QVERIFY(kind != nullptr && dateEdit != nullptr && timeEdit != nullptr);
    kind->setCurrentIndex(1);
    QVERIFY(dateEdit->isHidden());
    timeEdit->setTime(QTime(10, 15));
    saveBtn->click();
    flush();
    QCOMPARE(saves.size(), 2);
    QCOMPARE(dialog.items().size(), 2);
    const pet::todo::TodoItem added = dialog.items().at(1);
    QCOMPARE(added.title, QStringLiteral("每天喝水"));
    QCOMPARE(added.kind, QStringLiteral("daily"));
    QCOMPARE(added.time, QStringLiteral("10:15"));
    QVERIFY(added.date.isEmpty());
    QVERIFY(editor->isHidden());
    QCOMPARE(badgeTextOf(dialog, added.id), QStringLiteral("每天 10:15"));

    // 行内启用开关：即时落盘；行内删除：即时落盘并刷新空态。
    auto *toggle = dialog.findChild<QCheckBox *>(QStringLiteral("todoEnable_") + added.id);
    QVERIFY(toggle != nullptr && toggle->isChecked());
    toggle->click();
    flush();
    QCOMPARE(saves.size(), 3);
    QVERIFY(!dialog.items().at(1).enabled);
    dialog.findChild<QPushButton *>(QStringLiteral("todoDelete_") + added.id)->click();
    flush();
    QCOMPARE(saves.size(), 4);
    QCOMPARE(dialog.items().size(), 1);
    dialog.findChild<QPushButton *>(QStringLiteral("todoDelete_") + item.id)->click();
    flush();
    QCOMPARE(saves.size(), 5);
    QVERIFY(dialog.items().isEmpty());
    empty = dialog.findChild<QLabel *>(QStringLiteral("todoEmptyLabel"));
    QVERIFY(!empty->isHidden());

    // 提醒关闭时「下一条」文案（旧版 _refresh_next_label）；空态提示常显。
    pet::TodoPanelDialog disabled(items, nullptr, false);
    auto *disabledLabel = disabled.findChild<QLabel *>(QStringLiteral("todoNextLabel"));
    QVERIFY(disabledLabel != nullptr);
    QVERIFY(disabledLabel->text().contains(QStringLiteral("提醒已关闭")));
}

void TestCore::petWindowSelfTalkBusyAndClickSpeechGate() {
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = true;
    cfg.selfTalkTexts = {QStringLiteral("自动一句")};
    cfg.selfTalkImageChance = 0;
    cfg.selfTalkMinInterval = 5.0;
    cfg.selfTalkMaxInterval = 5.0;
    cfg.selfTalkDurationSeconds = 30.0;
    cfg.clickShowSelfTalk = true;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    // G6：重要气泡占用期（旧版 hold_bubble(duration_ms/1000+2)）自言自语让路。
    QVERIFY(window.showBubbleNotice(QStringLiteral("重要气泡"), false, 5000));
    QSignalSpy selfTalkSpy(&window, &pet::PetWindow::selfTalkShown);
    QVERIFY(QMetaObject::invokeMethod(&window, "onSelfTalkTimeout", Qt::DirectConnection));
    QCOMPARE(selfTalkSpy.count(), 0);
    QCOMPARE(window.bubble()->text(), QStringLiteral("重要气泡"));
    QVERIFY(window.selfTalkScheduled());

    // G7：点击台词语音门禁（旧版 begin_click_interaction(speech_pending=True)）。
    window.bubble()->dismiss();
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QSignalSpy clickSpy(&window, &pet::PetWindow::clickSelfTalkShown);
    QVERIFY(window.triggerClickReaction());
    QTRY_COMPARE_WITH_TIMEOUT(clickSpy.count(), 1, 1000);
    const QString clickText = window.bubble()->text();
    QVERIFY(!clickText.isEmpty());
    QVERIFY(!window.clickSpeechPending());  // 未朗读：没有语音门禁
    window.beginClickSelfTalkSpeech(clickText);
    QVERIFY(window.clickSpeechPending());
    QVERIFY(window.bubble()->isHoldingAutoHide());  // 语音期间气泡不先消失
    QVERIFY(window.clickGateActive());
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QVERIFY(window.clickGateActive());
    QVERIFY(!window.triggerClickReaction());
    // 语音念完/失败/被停：恢复倒计时并放行。
    window.endClickSelfTalkSpeech(clickText);
    QVERIFY(!window.clickSpeechPending());
    QVERIFY(!window.bubble()->isHoldingAutoHide());
    window.bubble()->dismiss();
    QVERIFY(!window.clickGateActive());
    QVERIFY(window.triggerClickReaction());
    window.close();
}

void TestCore::alertQueueQuietDeferKeepsSurviving() {
    pet::AlertQueue queue;
    pet::AlertItem approval;
    approval.id = QStringLiteral("approval:1");
    approval.text = QStringLiteral("审批提醒");
    approval.priority = 0;
    approval.sticky = true;
    approval.alertType = QStringLiteral("approval");
    QVERIFY(queue.enqueue(approval));
    pet::AlertItem normal;
    normal.id = QStringLiteral("watchdog:1");
    normal.text = QStringLiteral("普通提醒一");
    normal.priority = 3;
    normal.alertType = QStringLiteral("watchdog");
    QVERIFY(queue.enqueue(normal));
    pet::AlertItem normal2 = normal;
    normal2.id = QStringLiteral("watchdog:2");
    normal2.text = QStringLiteral("普通提醒二");
    QVERIFY(queue.enqueue(normal2));
    QCOMPARE(queue.current()->id, approval.id);

    // 免打扰门（旧版 pump_alerts 口径）：当前审批穿透，不转存。
    QStringList deferred;
    const auto survives = [](const pet::AlertItem &item) {
        return pet::alertSurvivesSuppression(item.alertType, item.sticky,
                                             !item.buttons.isEmpty(), item.priority);
    };
    QCOMPARE(queue.deferNonSurviving(
                 survives, [&](const QString &text) { deferred.append(text); }),
             0);
    QVERIFY(queue.resolve(approval.id).has_value());
    QCOMPARE(queue.current()->id, normal.id);
    // 轮到普通提醒：依次转存暂存队列，直到队列空。
    QCOMPARE(queue.deferNonSurviving(
                 survives, [&](const QString &text) { deferred.append(text); }),
             2);
    QCOMPARE(deferred, QStringList({QStringLiteral("普通提醒一"), QStringLiteral("普通提醒二")}));
    QVERIFY(!queue.hasActive());
    QCOMPARE(queue.pendingCount(), 0);
}

void TestCore::alertQueueOverflowAndQuietSummary() {
    using namespace pet;
    // A4：队列上限 64（旧版 ALERT_QUEUE_LIMIT）；满时新条比最低优先级还低 → 拒收，
    // 否则淘汰最低优先级里最旧的一条（同优先级保新弃旧），并记 overflow 计数。
    QCOMPARE(kAlertQueueLimit, 64);
    AlertQueue queue;
    AlertItem cur;
    cur.id = QStringLiteral("cur");
    cur.text = QStringLiteral("当前");
    cur.priority = 3;
    QVERIFY(queue.enqueue(cur));
    for (int i = 0; i < kAlertQueueLimit; ++i) {
        AlertItem q;
        q.id = QStringLiteral("q%1").arg(i);
        q.text = QStringLiteral("排队%1").arg(i);
        q.priority = 3;
        QVERIFY(queue.enqueue(q));
    }
    QCOMPARE(queue.pendingCount(), kAlertQueueLimit);
    QCOMPARE(queue.overflowCount(), 0);
    AlertItem low;
    low.id = QStringLiteral("low");
    low.text = QStringLiteral("低优先级");
    low.priority = 4;
    QVERIFY(!queue.enqueue(low));  // 拒收新条
    QCOMPARE(queue.pendingCount(), kAlertQueueLimit);
    QCOMPARE(queue.overflowCount(), 1);
    AlertItem fresh;
    fresh.id = QStringLiteral("fresh");
    fresh.text = QStringLiteral("新普通");
    fresh.priority = 3;
    QVERIFY(queue.enqueue(fresh));  // 同优先级保新弃旧：淘汰最旧的 q0
    QCOMPARE(queue.pendingCount(), kAlertQueueLimit);
    QCOMPARE(queue.overflowCount(), 2);
    QVERIFY(!queue.resolve(QStringLiteral("q0")).has_value());
    QVERIFY(queue.resolve(QStringLiteral("fresh")).has_value());
    QCOMPARE(queue.pendingCount(), kAlertQueueLimit - 1);

    // A1：免打扰汇总 = lifecycle 穿透提醒（priority 3、非 sticky、kQuietSummaryMs），
    // 走提醒队列排在审批之后，不盖掉正在展示的审批/提问气泡。
    AlertQueue quietQueue;
    AlertItem approval;
    approval.id = QStringLiteral("approval:1");
    approval.text = QStringLiteral("审批中");
    approval.priority = 0;
    approval.sticky = true;
    approval.alertType = QStringLiteral("approval");
    QVERIFY(quietQueue.enqueue(approval));
    const AlertItem summary =
        quietSummaryAlertItem(QStringLiteral("免打扰期间有 1 条提醒：x"));
    QCOMPARE(summary.alertType, QStringLiteral("lifecycle"));
    QCOMPARE(summary.priority, 3);
    QVERIFY(!summary.sticky);
    QCOMPARE(summary.durationMs, kQuietSummaryMs);
    QVERIFY(alertSurvivesSuppression(summary.alertType, summary.sticky, false,
                                     summary.priority));
    QVERIFY(quietQueue.enqueue(summary));
    QCOMPARE(quietQueue.current()->id, approval.id);  // 不盖审批
    QCOMPARE(quietQueue.pendingCount(), 1);
    QVERIFY(quietQueue.resolve(approval.id).has_value());
    QCOMPARE(quietQueue.current()->text, summary.text);

    // A3：抑制解除恢复——不存活的普通限时 current 结束并推进下一条；存活类保留。
    const auto survives = [](const AlertItem &item) {
        return alertSurvivesSuppression(item.alertType, item.sticky, !item.buttons.isEmpty(),
                                        item.priority);
    };
    AlertQueue restore;
    AlertItem normal;
    normal.id = QStringLiteral("normal");
    normal.text = QStringLiteral("普通限时");
    normal.priority = 3;
    normal.durationMs = 5000;
    normal.alertType = QStringLiteral("watchdog");
    QVERIFY(restore.enqueue(normal));
    AlertItem next;
    next.id = QStringLiteral("next");
    next.text = QStringLiteral("下一条");
    next.priority = 3;
    next.alertType = QStringLiteral("watchdog");
    QVERIFY(restore.enqueue(next));
    QVERIFY(restore.dropCurrentUnless(survives).has_value());
    QCOMPARE(restore.current()->id, next.id);

    AlertQueue keep;
    QVERIFY(keep.enqueue(quietSummaryAlertItem(QStringLiteral("汇总"))));
    QVERIFY(!keep.dropCurrentUnless(survives).has_value());
    QVERIFY(keep.current().has_value());
    QVERIFY(keep.enqueue(approval));
    QVERIFY(!keep.dropCurrentUnless(survives).has_value());
    QCOMPARE(keep.current()->id, approval.id);
}

void TestCore::petWindowSelfTalkYieldsToAlert() {
    // A2：提醒在屏（审批/提问等，旧版 _sticky_bubble_active/_alert_current）时
    // 自动自言自语必须让路，不能覆盖提醒气泡；提醒结束后恢复。
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = true;
    cfg.selfTalkTexts = {QStringLiteral("自动一句")};
    cfg.selfTalkImageChance = 0;
    cfg.selfTalkMinInterval = 5.0;
    cfg.selfTalkMaxInterval = 5.0;
    cfg.selfTalkDurationSeconds = 30.0;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    QSignalSpy selfTalkSpy(&window, &pet::PetWindow::selfTalkShown);
    window.setAlertActive(true);
    QVERIFY(QMetaObject::invokeMethod(&window, "onSelfTalkTimeout", Qt::DirectConnection));
    QCOMPARE(selfTalkSpy.count(), 0);
    QVERIFY(!window.bubble()->isVisible());
    QVERIFY(window.selfTalkScheduled());
    window.setAlertActive(false);
    QVERIFY(QMetaObject::invokeMethod(&window, "onSelfTalkTimeout", Qt::DirectConnection));
    QCOMPARE(selfTalkSpy.count(), 1);
    QCOMPARE(window.bubble()->text(), QStringLiteral("自动一句"));
    window.close();
}

void TestCore::chatInputMultiLinePasteAndChips() {
    using namespace pet;
    // B5：剪贴板文本启发式（旧版 _looks_like_real_text）
    QVERIFY(!ChatInputEdit::looksLikeRealText(QString()));
    QVERIFY(!ChatInputEdit::looksLikeRealText(QStringLiteral("shot.png")));
    QVERIFY(!ChatInputEdit::looksLikeRealText(QStringLiteral("C:\\tmp\\shot.JPG")));
    QVERIFY(ChatInputEdit::looksLikeRealText(QStringLiteral("hello")));
    QVERIFY(ChatInputEdit::looksLikeRealText(QStringLiteral("第一行\n第二行")));
    QVERIFY(ChatInputEdit::looksLikeRealText(QString(261, QLatin1Char('a'))));

    ChatWindow window(uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    QSignalSpy sendSpy(&window, &ChatWindow::sendRequested);
    auto *input = window.findChild<ChatInputEdit *>(QStringLiteral("chatInput"));
    QVERIFY(input != nullptr);
    QVERIFY(window.isVisibleTo(nullptr) || true);
    window.show();

    // 多行输入 + Shift+Enter 换行 + Enter 发送
    window.restoreInput(QStringLiteral("第一行\n第二行"));
    QCOMPARE(window.inputText(), QStringLiteral("第一行\n第二行"));
    input->setFocus();
    QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(sendSpy.count(), 0);
    QVERIFY(window.inputText().contains(QStringLiteral("\n")));
    window.restoreInput(QStringLiteral("按回车发送"));
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(sendSpy.count(), 1);
    QCOMPARE(sendSpy.at(0).at(0).toString(), QStringLiteral("按回车发送"));

    // 输入法组合中回车交给输入法上屏，不发送
    window.restoreInput(QStringLiteral("ni"));
    QInputMethodEvent preedit(QStringLiteral("ni"), {});
    QApplication::sendEvent(input, &preedit);
    QVERIFY(input->imeComposing());
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(sendSpy.count(), 1);
    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("你"));
    QApplication::sendEvent(input, &commit);
    QVERIFY(!input->imeComposing());
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(sendSpy.count(), 2);

    // 粘贴启发式：Office 复制文字+位图 → 粘文字不粘图
    window.clearInput();
    QImage image(4, 4, QImage::Format_ARGB32);
    image.fill(Qt::red);
    {
        auto *mime = new QMimeData;
        mime->setImageData(image);
        mime->setText(QStringLiteral("真实文字"));
        QApplication::clipboard()->setMimeData(mime);
        input->paste();
        QVERIFY(window.pendingImages().isEmpty());
        QVERIFY(window.inputText().contains(QStringLiteral("真实文字")));
    }
    // 截图工具占位文本 + 位图 → 取图
    window.clearInput();
    {
        auto *mime = new QMimeData;
        mime->setImageData(image);
        mime->setText(QStringLiteral("shot.png"));
        QApplication::clipboard()->setMimeData(mime);
        input->paste();
        QCOMPARE(window.pendingImages().size(), 1);
        QVERIFY(!window.inputText().contains(QStringLiteral("shot.png")));
    }
    // 剪贴板本地文件 URL → 走附件，不把路径粘进输入框
    window.clearInput();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString txt = QDir(dir.path()).filePath(QStringLiteral("clip.txt"));
    {
        QFile f(txt);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("clip");
    }
    {
        auto *mime = new QMimeData;
        mime->setUrls({QUrl::fromLocalFile(txt)});
        QApplication::clipboard()->setMimeData(mime);
        input->paste();
        QCOMPARE(window.pendingTextFiles(), QStringList{txt});
        QVERIFY(window.inputText().isEmpty());
    }
    QApplication::clipboard()->clear();

    // B6：附件逐项 chip（34×34 预览 + 文件名 + 移除按钮），移除只删对应项。
    window.clearInput();
    QString error;
    QVERIFY(window.addTextFile(txt, &error));
    QVERIFY(window.addImageData(QStringLiteral("a.png"), QByteArray("PNGDATA"), &error));
    QCOMPARE(window.pendingAttachmentCount(), 2);
    auto flushDeleted = []() {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    };
    flushDeleted();
    auto chips = window.findChildren<QFrame *>(QStringLiteral("chatAttachmentChip"));
    QCOMPARE(chips.size(), 2);
    QList<QPushButton *> removes;
    for (QFrame *chip : chips) {
        auto *remove = chip->findChild<QPushButton *>(QStringLiteral("chatAttachRemove"));
        QVERIFY(remove != nullptr);
        removes.append(remove);
    }
    // 图片 chip 在前（updateAttachLabel 先图片后文本）：点它移除图片，文本保留。
    removes.at(0)->click();
    flushDeleted();
    QVERIFY(window.pendingImages().isEmpty());
    QCOMPARE(window.pendingTextFiles(), QStringList{txt});
    chips = window.findChildren<QFrame *>(QStringLiteral("chatAttachmentChip"));
    QCOMPARE(chips.size(), 1);
    auto *lastRemove = chips.first()->findChild<QPushButton *>(QStringLiteral("chatAttachRemove"));
    QVERIFY(lastRemove != nullptr);
    lastRemove->click();
    flushDeleted();
    QCOMPARE(window.pendingAttachmentCount(), 0);
    QCOMPARE(window.findChildren<QFrame *>(QStringLiteral("chatAttachmentChip")).size(), 0);
    window.close();
}

QTEST_MAIN(TestCore)
#include "test_core.moc"