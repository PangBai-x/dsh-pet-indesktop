// 鲸鱼娘桌宠 C++ (Qt 6) 重构版入口。
// M0：配置/日志/透明置顶主窗/托盘/单实例/--self-test。

#include <iostream>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QColor>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QJsonObject>
#include <QLineEdit>
#include <QLockFile>
#include <QPoint>
#include <QPointer>
#include <QTemporaryDir>
#include <QUrl>
#include <QtEndian>

#include "app/AppController.h"
#include "core/AppIcon.h"
#include "core/AudioClip.h"
#include "core/AuthorAccounts.h"
#include "core/BubbleText.h"
#include "core/CharacterLibrary.h"
#include "core/CharacterRoots.h"
#include "core/ChatBackground.h"
#include "core/ChatLink.h"
#include "core/Chime.h"
#include "core/ClientVersion.h"
#include "core/ClipPlayer.h"
#include "core/Config.h"
#include "core/DshBridge.h"
#include "core/Divination.h"
#include "core/Festival.h"
#include "core/FestivalCalendar.h"
#include "core/DshClient.h"
#include "core/DshProtocol.h"
#include "core/DshTts.h"
#include "core/Elevation.h"
#include "core/EdgeTts.h"
#include "core/FileInterpret.h"
#include "core/HotkeySpec.h"
#include "core/ImageLimits.h"
#include "core/LegacyConfigImport.h"
#include "core/CrashDiagnostics.h"
#include "core/Logging.h"
#include "core/MenuIcons.h"
#include "core/MenuLayout.h"
#include "core/PackInstall.h"
#include "core/Movement.h"
#include "core/OcrService.h"
#include "core/Paths.h"
#include "core/Physics.h"
#include "core/QtEnvSanitizer.h"
#include "core/ReplySpeechReader.h"
#include "core/SpeechText.h"
#include "core/UninstallCleanup.h"
#include "core/WindowHider.h"
#include "core/VoiceChannel.h"
#include "core/VoiceInput.h"
#include "core/VoicePlayer.h"
#include "platform/AudioOut.h"
#include "platform/Elevation.h"
#include "ui/ChatWindow.h"
#include "ui/UiTheme.h"
#include "ui/PetWindow.h"
#include "ui/SettingsDefaultMarks.h"
#include "ui/SettingsDialog.h"
#include "ui/SettingsSectionGuide.h"
#include "ui/ReleaseOnCloseHost.h"
#include "ui/SpeechBubble.h"

namespace {

bool runSelfTest(const pet::LaunchPaths &paths) {
    bool ok = true;
    auto check = [&ok](bool cond, const QString &what) {
        qInfo().noquote() << (cond ? QStringLiteral("[self-test] PASS ") : QStringLiteral("[self-test] FAIL ")) + what;
        if (!cond)
            ok = false;
    };

    check(!paths.dataDir.isEmpty(), QStringLiteral("dataDir 非空"));
    check(!paths.assetsDir.isEmpty(), QStringLiteral("assetsDir 定位成功"));

    const QString testDataDir = QDir(paths.dataDir).filePath(QStringLiteral("selftest"));
    QDir(testDataDir).removeRecursively();
    pet::ConfigStore store(testDataDir);
    check(store.load(), QStringLiteral("ConfigStore.load() 首次启动默认值成功"));
    check(store.config().character == QStringLiteral("dafeiyu"), QStringLiteral("默认角色 dafeiyu"));
    check(store.config().windowPos == QPoint(-1, -1), QStringLiteral("默认窗口位置未记录"));
    check(store.config().selfTalkMinInterval == 20.0 && store.config().selfTalkMaxInterval == 60.0,
          QStringLiteral("默认自言自语间隔 20-60s"));
    check(!store.config().dragPhysics && !store.config().noMove &&
              store.config().throwStrength == QStringLiteral("standard") &&
              store.config().facing == QStringLiteral("left"),
          QStringLiteral("默认行为配置（拖拽物理关/可走动/力度标准/朝左）"));
    store.config().windowPos = QPoint(123, 456);
    store.config().clickSoundVolume = 55;
    store.config().dragPhysics = true;
    store.config().noMove = true;
    store.config().throwStrength = QStringLiteral("strong");
    store.config().selfTalkMinInterval = 12.0;
    store.config().selfTalkMaxInterval = 30.0;
    store.config().facing = QStringLiteral("right");
    check(store.save(), QStringLiteral("ConfigStore.save() 成功"));
    pet::ConfigStore reloaded(testDataDir);
    check(reloaded.load(), QStringLiteral("ConfigStore.load() 回读成功"));
    check(reloaded.config().windowPos == QPoint(123, 456), QStringLiteral("窗口位置回读一致"));
    check(reloaded.config().clickSoundVolume == 55, QStringLiteral("音量回读一致"));
    check(reloaded.config().dragPhysics && reloaded.config().noMove &&
              reloaded.config().throwStrength == QStringLiteral("strong") &&
              reloaded.config().facing == QStringLiteral("right"),
          QStringLiteral("行为配置回读一致"));
    check(reloaded.config().selfTalkMinInterval == 12.0 &&
              reloaded.config().selfTalkMaxInterval == 30.0,
          QStringLiteral("自言自语间隔回读一致"));

    pet::CharacterLibrary library;
    QString libError;
    const bool libraryOk = library.load(paths.assetsDir, QStringLiteral("dafeiyu"), &libError);
    check(libraryOk, QStringLiteral("角色素材索引加载成功 %1").arg(libError));
    check(!library.idleClip().path.isEmpty(), QStringLiteral("找到待机动画"));
    check(library.clickClips().size() == 5, QStringLiteral("找到 5 条点击回应动画"));
    check(!library.dragClip().path.isEmpty(), QStringLiteral("找到拖拽动画"));
    check(library.bodyBox().isValid(), QStringLiteral("manifest body_box 有效"));
    check(library.moveStride(QStringLiteral("螃蟹走路")) == 220.0,
          QStringLiteral("移动步幅表：螃蟹走路=220px"));
    check(library.moveCurve(QStringLiteral("左转奔跑")).size() >= 2,
          QStringLiteral("移动逐帧曲线已加载"));
    check(library.moveStride(QStringLiteral("不存在")) == 120.0,
          QStringLiteral("步幅缺省 120px"));
    // M4-T82：events/ 与未知分类目录进动作池；含文字动画登记 no_mirror（朝右不镜像）。
    {
        int balanceClips = 0;
        for (const pet::CharacterClip &clip : library.randomClips()) {
            if (clip.name.startsWith(QStringLiteral("余额-")))
                ++balanceClips;
        }
        check(balanceClips == 6 && library.noMirror().size() == 6
                  && library.noMirror().contains(QStringLiteral("写福字")),
              QStringLiteral("events/ 进动作池（余额 6 段）、text_clips 六段不镜像"));
    }

    pet::media::ClipInfo clipInfo;
    QImage probeFrame;
    QString probeError;
    const bool probeOk = pet::ClipPlayer::probe(library.idleClip().path, &clipInfo, &probeFrame,
                                                &probeError);
    check(probeOk, QStringLiteral("webm 首帧解码成功 %1").arg(probeError));
    check(probeFrame.size() == QSize(640, 360), QStringLiteral("首帧 640×360"));
    check(clipInfo.codec == QStringLiteral("libvpx-vp9"), QStringLiteral("VP9 走 libvpx-vp9"));
    check(qAlpha(probeFrame.pixel(2, 2)) < 16, QStringLiteral("首帧背景透明（alpha 保留）"));
    check(qAlpha(probeFrame.pixel(320, 180)) > 200, QStringLiteral("首帧角色区不透明"));

    pet::PetWindow window(paths.assetsDir);
    const Qt::WindowFlags flags = window.windowFlags();
    check(flags.testFlag(Qt::FramelessWindowHint), QStringLiteral("主窗无边框"));
    check(flags.testFlag(Qt::WindowStaysOnTopHint), QStringLiteral("主窗置顶"));
    check(flags.testFlag(Qt::Tool), QStringLiteral("主窗为工具窗（不进任务栏）"));
    check(flags.testFlag(Qt::WindowDoesNotAcceptFocus), QStringLiteral("主窗不抢前台焦点"));
    check(window.testAttribute(Qt::WA_TranslucentBackground), QStringLiteral("主窗透明背景"));
    check(window.size() == QSize(461, 259), QStringLiteral("主窗 640×360 × 0.72 缩放"));
    check(!window.trayIcon().isNull(), QStringLiteral("托盘图标可用"));
    check(window.library().clickClips().size() == 5, QStringLiteral("主窗素材索引就绪"));

    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("自检气泡"), QPoint(400, 400), 60000);
    check(bubble.isVisible(), QStringLiteral("气泡显示成功"));
    check(bubble.holdAutoHide(), QStringLiteral("气泡自动隐藏可暂停"));
    check(bubble.isHoldingAutoHide(), QStringLiteral("气泡处于暂停态"));
    const int heldRemaining = bubble.remainingAutoHideMs();
    check(heldRemaining >= 0 && heldRemaining <= 60000, QStringLiteral("暂停保留剩余时长"));
    check(bubble.releaseAutoHide(), QStringLiteral("气泡自动隐藏可恢复"));
    bubble.dismiss();

    // ---- M4-T80：气泡长文本口径（旧版 speech_bubble_text）----
    {
        using namespace pet::bubbletext;
        const QFontMetrics fm(bubble.font());
        check(normalize(QStringLiteral("## 标题\n**加粗**")) == QStringLiteral("标题 加粗"),
              QStringLiteral("气泡文本规整：去 Markdown 记号 + 折叠空白"));
        const QString longText(300, QChar(0x5B57));  // 「字」
        const QStringList pages = paginate(fm, longText, wrapWidth(columnForText(longText)),
                                           maxLines(longText));
        int totalChars = 0;
        int maxPageLines = 0;
        for (const QString &page : pages) {
            totalChars += page.size() - page.count(QLatin1Char('\n'));
            maxPageLines = qMax(maxPageLines, page.count(QLatin1Char('\n')) + 1);
        }
        check(pages.size() >= 2 && totalChars == longText.size() && maxPageLines <= 6,
              QStringLiteral("长文分页不丢内容、每页 ≤6 行：%1 页").arg(pages.size()));
        check(pageDots(0, pages.size()).startsWith(QStringLiteral("● ○")),
              QStringLiteral("页码圆点 ● ○ …"));
        pet::SpeechBubble paged;
        paged.setFixedPageDwellMs(20);
        paged.showText(longText, QPoint(400, 400), 3200);
        check(paged.pageCount() == pages.size() && paged.pageIndex() == 0
                  && paged.text() == longText && paged.height() <= 320,
              QStringLiteral("长文气泡首页就位、不撑成一根长条（高 %1）").arg(paged.height()));
        paged.dismiss();
        pet::SpeechBubble timed;
        timed.showText(longText, QPoint(400, 400), 3200);
        check(timed.remainingAutoHideMs() > 3200,
              QStringLiteral("多页气泡总时长 = max(入参, 逐页停留之和)"));
        timed.dismiss();
    }

    // ---- M4-T81：对话窗 ↔ 桌宠联动（旧版 pet_link + 语音绑定气泡）----
    {
        using namespace pet::chatlink;
        QStringList bubbles;
        int unlocks = 0;
        pet::chatlink::ChatPetLink link;
        link.setStreamRefreshMs(0);
        link.setBubbleHandler([&bubbles](const QString &text, bool, int) {
            bubbles.append(text);
            return true;
        });
        link.setClickLockHandler([&unlocks](const QString &text) {
            if (text.isEmpty())
                ++unlocks;
        });
        link.setWillSpeakHandler([](const QString &) { return true; });
        link.replyStarted();
        link.replyDelta(QString(75, QChar(0x5B57)));  // 「字」×75
        const QString reply = QStringLiteral("第一句。最后一句（摇尾巴）。");
        link.replyFinished(reply, true);
        check(bubbles.size() == 3 && bubbles.at(0) == thinkingText()
                  && bubbles.at(1).size() == kStreamBubbleChars && bubbles.at(2) == reply
                  && link.bound(),
              QStringLiteral("思考 → 流式（截 60 字）→ 回复全文上屏并与语音绑定"));
        link.speechSentenceFinished(QStringLiteral("第一句。"));
        const bool stillBound = link.bound();
        link.speechSentenceFinished(QStringLiteral("最后一句。"));
        check(stillBound && !link.bound() && unlocks == 1,
              QStringLiteral("语音绑定气泡：最后一句念完才收、解锁点击"));
    }

    // ---- M4-T83：作者账号表 + 抓屏前隐藏自家窗口（旧版 WindowHider）----
    {
        const QList<pet::authors::Account> accounts = pet::authors::accounts();
        check(accounts.size() == 4
                  && accounts.first().url == QUrl(QStringLiteral("https://space.bilibili.com/367752855"))
                  && accounts.at(1).url.isEmpty()
                  && pet::authors::platformLabel(accounts.last()) == QStringLiteral("GitHub（原作者）"),
              QStringLiteral("作者账号表：机主三行 + 原作者一行，抖音不做链接"));
        QWidget shown;
        QWidget userHidden;
        shown.show();
        userHidden.hide();
        pet::WindowHider hider({&shown, &userHidden});
        const int hid = hider.hideAll();
        const bool bothGone = !shown.isVisible();
        const int restored = hider.restoreAll();
        check(hid == 1 && bothGone && restored == 1 && shown.isVisible()
                  && !userHidden.isVisible(),
              QStringLiteral("抓屏前只藏可见窗口，事后只还原自己藏过的（藏 %1 还 %2）")
                  .arg(hid).arg(restored));
    }

    // ---- M4-T84：已取消的抓取不碰网络、立刻收口 ----
    {
        const pet::packreg::PackPart part{
            QStringLiteral("core"),
            {QStringLiteral("https://cdn.jsdelivr.net/gh/PangBai-x/dsh-pet-indesktop@main/x.zip")},
            1, QString(64, QLatin1Char('0')), 0, QStringLiteral("x.zip"), 1};
        QString error;
        const QString got = pet::packinst::downloadPart(
            part, QDir::tempPath(), nullptr, nullptr, &error, []() { return true; });
        check(got.isEmpty() && error == pet::packinst::cancelledText(),
              QStringLiteral("已取消的分件下载立刻返回，不发请求"));
    }

    // ---- M4-T85：直播捕获兼容——头顶余量脚底不动、气泡成为主窗子控件 ----
    {
        pet::PetWindow captureWindow(paths.assetsDir);
        const QRect content = captureWindow.contentRect();
        const bool grew = captureWindow.setCaptureHeadroom(60);
        const bool feetKept = grew && captureWindow.height() == content.height() + 60
                              && captureWindow.contentRect() == content;
        const bool back =
            captureWindow.setCaptureHeadroom(0) && captureWindow.contentRect() == content;
        check(feetKept && back,
              QStringLiteral("头顶余量：窗口向上长 60px、角色原地不动、收回复原"));

        QWidget captureHost;
        captureHost.setObjectName(QStringLiteral("captureHost"));
        captureHost.setGeometry(600, 100, 320, 320);
        captureHost.show();
        pet::SpeechBubble captured;
        captured.setAnchorRect(QRect(700, 260, 120, 120));
        captured.showText(QStringLiteral("直播里的气泡"), QPoint(760, 260), 60000, true);
        captured.setCaptureCompat(true, &captureHost);
        const bool childKept = captured.parentWidget() == &captureHost && !captured.isWindow()
                               && captured.isVisible()
                               && captureHost.rect().contains(captured.geometry());
        captured.setCaptureCompat(false);
        check(childKept && captured.isWindow() && captured.parentWidget() == nullptr,
              QStringLiteral("直播捕获兼容：头顶气泡成为主窗子控件，关闭后恢复独立窗口"));
        captured.dismiss();
    }

    // ---- M4-T86：菜单图标——内置矢量图标 / 本地图片校验 / 图标覆写往返 ----
    {
        const QImage chat = pet::menuicons::vectorIcon(
                                QStringLiteral("chat"), pet::menuicons::strokeColor(false))
                                .pixmap(pet::menuicons::kIconSize, pet::menuicons::kIconSize)
                                .toImage();
        bool painted = false;
        for (int y = 0; y < chat.height() && !painted; ++y) {
            for (int x = 0; x < chat.width(); ++x) {
                if (chat.pixelColor(x, y).alpha() > 100) {
                    painted = true;
                    break;
                }
            }
        }
        const bool tableOk =
            pet::menuicons::hasGlyph(pet::menulayout::defaultIconName(QStringLiteral("quit")));
        const QString missing =
            pet::menuicons::customIconFileError(QDir::tempPath() + QStringLiteral("/没有这个图标.png"));
        check(painted && tableOk && missing == QStringLiteral("请选择存在的图片文件"),
              QStringLiteral("菜单图标：内置矢量图标画得出、本地图片不合规会报原因"));

        pet::menulayout::Node node;
        node.type = QString::fromLatin1(pet::menulayout::kTypeAction);
        node.id = QStringLiteral("chat");
        node.hasIcon = true;
        node.icon.kind = pet::menulayout::IconOverride::Kind::File;
        node.icon.path = QStringLiteral("D:/pics/a.png");
        node.icon.display = QStringLiteral("cover");
        const pet::menulayout::Node back = pet::menulayout::nodesFromJson(
                                               QJsonArray{pet::menulayout::nodeToJson(node)})
                                               .constFirst();
        check(back.hasIcon && back.icon == node.icon,
              QStringLiteral("菜单布局：图标覆写写入再读回保持不变"));
    }

    // ---- M4-T87：设置页「已修改」标记——四类控件的取值 / 比较 / 默认值文案 / 写回 ----
    {
        QCheckBox probe;
        QComboBox combo;
        probe.setChecked(true);
        combo.addItem(QStringLiteral("甲"), QStringLiteral("a"));
        combo.addItem(QStringLiteral("乙"), QStringLiteral("b"));
        const bool readOk = pet::defaultmarks::controlValue(&probe).toBool()
                            && pet::defaultmarks::valuesEqual(
                                   pet::defaultmarks::controlValue(&combo), QVariant(QStringLiteral("a")));
        const bool writeOk = pet::defaultmarks::applyControlValue(&combo, QVariant(QStringLiteral("b")))
                             && combo.currentData() == QVariant(QStringLiteral("b"));
        const bool textOk = pet::defaultmarks::defaultValueText(&probe, QVariant(true))
                                == QStringLiteral("开")
                            && pet::defaultmarks::defaultValueText(
                                   &combo, QVariant(QStringLiteral("b"))) == QStringLiteral("乙");
        check(readOk && writeOk && textOk,
              QStringLiteral("设置页标记：开关 / 下拉的取值、比较、默认值文案与写回"));
    }

    // ---- M4-T88：组描述查表 / 经典对话窗独立背景键 / 裁切选区形状跟随窗口风格 ----
    {
        pet::Config classic = pet::Config::defaults();
        classic.classicChatBackground = QStringLiteral("builtin:harbor");
        classic.classicChatBackgroundOpacity = 40;
        const pet::Config round = pet::Config::fromJson(classic.toJson());
        const bool keysOk = round.classicChatBackground == QStringLiteral("builtin:harbor")
                            && round.classicChatBackgroundOpacity == 40
                            && round.chatBackground.isEmpty();
        const bool pickOk =
            classic.chatWindowBackgroundFor(QStringLiteral("classic")).value
                == QStringLiteral("builtin:harbor")
            && classic.chatWindowBackgroundFor(QStringLiteral("modern")).value.isEmpty();
        const bool aspectOk = pet::chatbg::viewAspectFor(QStringLiteral("classic")) < 1.0
                              && pet::chatbg::viewAspectFor(QStringLiteral("modern"))
                                     == pet::chatbg::kDefaultViewAspect;
        const bool guideOk =
            !pet::settingsguide::description(QStringLiteral("对话窗外观")).isEmpty()
            && pet::settingsguide::description(QStringLiteral("没有这个分组")).isEmpty();
        check(keysOk && pickOk && aspectOk && guideOk,
              QStringLiteral("组描述查表 / 经典对话窗独立背景键 / 裁切选区形状跟随窗口风格"));
    }

    // ---- M4-T89：对话窗关闭即销毁的宿主（收起后空闲即销毁、要用时重建；自检不弹窗，
    // 用 reject() 收口——Esc / 关窗同样走 QDialog::finished）----
    {
        pet::ReleaseOnCloseHost host([]() { return new QDialog; }, []() { return false; });
        QDialog *first = host.ensure();
        QPointer<QDialog> alive(first);
        first->reject();
        const bool pending = host.releasePending() && !alive.isNull();  // 不在 finished 调用栈里当场删
        for (int i = 0; i < 3; ++i)
            QCoreApplication::processEvents();
        QDialog *second = host.ensure();
        check(pending && alive.isNull() && second != nullptr && host.window() == second
                  && !host.releasePending(),
              QStringLiteral("对话窗关闭即销毁：收起后空闲即销毁、要用时重建"));
    }

    // ---- M4-T90：桥接安装的坏依赖路径——体检提示 + 备份后修正（不跑 pnpm）----
    {
        QTemporaryDir dir;
        bool bridgeOk = dir.isValid();
        const QString dist = dir.filePath(QStringLiteral("dist"));
        const QString profile = dir.filePath(QStringLiteral("profile"));
        bridgeOk = bridgeOk && QDir().mkpath(dist) && QDir().mkpath(profile);
        for (const QString &name : {QStringLiteral("dsh-pet-bridge-0.9.9.tgz"),
                                    QStringLiteral("dsh-pet-bridge-0.13.6.tgz")}) {
            QFile file(QDir(dist).filePath(name));
            bridgeOk = bridgeOk && file.open(QIODevice::WriteOnly);
        }
        const QJsonObject pkg{{QStringLiteral("dependencies"),
                               QJsonObject{{QStringLiteral("old"),
                                            QStringLiteral("file:../dist/dsh-pet-bridge-0.12.80.tgz")},
                                           {QStringLiteral("registry"), QStringLiteral("^1.2.3")}}}};
        const QStringList findings = pet::dshbridge::missingDependencySpecs(profile, pkg);
        const QString hint = pet::dshbridge::dependencySpecHint(profile, pkg);
        bridgeOk = bridgeOk && findings.size() == 1
                   && hint.startsWith(QStringLiteral("；依赖路径缺失：old 指向不存在的路径"))
                   && hint.contains(QStringLiteral("dsh-pet-bridge-0.13.6.tgz"));
        {
            QFile manifest(QDir(profile).filePath(QStringLiteral("package.json")));
            bridgeOk = bridgeOk && manifest.open(QIODevice::WriteOnly);
            manifest.write(QJsonDocument(pkg).toJson(QJsonDocument::Indented));
        }
        const QStringList changes = pet::dshbridge::repairMissingDependencySpecs(profile, pkg);
        const QString manifestPath = QDir(profile).filePath(QStringLiteral("package.json"));
        QFile manifest(manifestPath);
        bridgeOk = bridgeOk && changes.size() == 1
                   && changes.first().startsWith(
                       QStringLiteral("old: file:../dist/dsh-pet-bridge-0.12.80.tgz → file:"))
                   && changes.first().endsWith(QStringLiteral("dsh-pet-bridge-0.13.6.tgz"))
                   && manifest.open(QIODevice::ReadOnly);
        const QJsonObject repaired =
            QJsonDocument::fromJson(manifest.readAll()).object();
        bridgeOk = bridgeOk && pet::dshbridge::missingDependencySpecs(profile, repaired).isEmpty()
                   && QDir(profile).entryList({QStringLiteral("package.json.bak-*")}, QDir::Files).size() == 1
                   && pet::dshbridge::repairMissingDependencySpecs(profile, repaired).isEmpty();
        check(bridgeOk, QStringLiteral("桥接坏依赖路径：体检提示 + 备份后修正"));
    }

    // ---- M4-T91：设置保存前从磁盘重读（吸收设置窗打开期间外部写下的未暴露字段）----
    {
        QTemporaryDir dir;
        bool saveOk = dir.isValid();
        const QString cfgPath = dir.filePath(QStringLiteral("cpp-config.json"));
        pet::Config base = pet::Config::defaults();
        base.mouseThrough = false;
        base.petOpacity = 80;
        pet::Config disk = base;
        disk.mouseThrough = true;  // 设置窗开着时，托盘「鼠标穿透」写下的改动
        {
            QFile file(cfgPath);
            saveOk = saveOk && file.open(QIODevice::WriteOnly)
                     && file.write(QJsonDocument(disk.toJson()).toJson()) > 0;
        }
        pet::SettingsDialog dialog(
            pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), QString(), base);
        dialog.setConfigFilePath(cfgPath);
        pet::Config emitted;
        QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                         [&emitted](const pet::Config &cfg) { emitted = cfg; });
        auto *title = dialog.findChild<QLineEdit *>(QStringLiteral("eggTitleEdit"));
        saveOk = saveOk && title != nullptr;
        if (title != nullptr)
            title->setText(QStringLiteral("改过的标题"));  // 对话框暴露的字段：以对话框为准
        dialog.accept();
        saveOk = saveOk && emitted.mouseThrough
                 && emitted.menuEasterEggTitle == QStringLiteral("改过的标题");
        check(saveOk, QStringLiteral("设置保存前读盘：未暴露字段取磁盘新值、暴露字段以对话框为准"));
    }

    // ---- M4-T92：对话窗发图回显缩略图 + 点击放大查看（不弹真窗：直接发事件后收口）----
    {
        bool echoOk = true;
        pet::ChatWindow chat(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
        QImage image(160, 90, QImage::Format_ARGB32);
        image.fill(QColor(30, 120, 200));
        chat.appendUserMessage(QStringLiteral("看这张图"), {image});
        const QList<QLabel *> thumbs = chat.findChildren<QLabel *>(QStringLiteral("chatImageThumb"));
        echoOk = echoOk && thumbs.size() == 1 && !thumbs.first()->pixmap().isNull()
                 && thumbs.first()->pixmap().width() <= 96;
        if (!thumbs.isEmpty()) {
            QMouseEvent click(QEvent::MouseButtonRelease, QPointF(4, 4), QPointF(4, 4),
                              Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(thumbs.first(), &click);
            QDialog *viewer = nullptr;
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (w->objectName() == QLatin1String("chatImageViewer") && w->isVisible())
                    viewer = qobject_cast<QDialog *>(w);
            }
            auto *label = viewer != nullptr
                              ? viewer->findChild<QLabel *>(QStringLiteral("chatImageViewerImage"))
                              : nullptr;
            echoOk = echoOk && viewer != nullptr && label != nullptr
                     && label->pixmap().size() == QSize(160, 90);
            if (viewer != nullptr)
                viewer->close();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        }
        check(echoOk, QStringLiteral("对话窗发图回显缩略图 + 点击放大查看（原尺寸、关闭即销毁）"));
    }

    // ---- M2a：物理 / 移动纯函数 ----
    const QList<pet::physics::TrailSample> trail{
        {1.00, 0.0, 0.0}, {1.04, 44.0, 0.0}, {1.08, 88.0, 0.0}, {1.10, 110.0, 0.0}};
    const pet::physics::Velocity release =
        pet::physics::estimateReleaseVelocity(trail, 1.10, pet::physics::throwSpeedCap(QStringLiteral("standard")));
    check(release.vx > 500.0 && qAbs(release.vy) < 1.0,
          QStringLiteral("松手初速估算：向右甩出 vx=%1").arg(release.vx));
    check(pet::physics::estimateReleaseVelocity(trail, 1.50).speed() == 0.0,
          QStringLiteral("松手前停顿=原地放下"));
    pet::physics::ThrowState throwState{200.0, 100.0, 800.0, -300.0, false};
    const pet::physics::ThrowBounds bounds{0.0, 0.0, 1000.0, 500.0};
    for (int i = 0; i < 3000 && !pet::physics::isAtRest(throwState, bounds.bottom); ++i)
        throwState = pet::physics::throwStep(throwState, 1.0 / 60.0, bounds);
    check(pet::physics::isAtRest(throwState, bounds.bottom),
          QStringLiteral("抛掷在边界内弹跳后静止"));
    check(throwState.px >= -0.01 && throwState.px <= 1000.01 && throwState.py <= 500.01,
          QStringLiteral("抛掷位置不越出屏幕边界"));

    const pet::movement::QuantizedMove qm = pet::movement::quantizeMove(200.0, 86.4, 500.0, 5.0);
    check(qm.loops == 2 && qAbs(qm.distance - 172.8) < 0.01 && qAbs(qm.duration - 10.0) < 0.01,
          QStringLiteral("步幅量化：200px→2 圈 172.8px 10s"));
    const pet::movement::Reach reach = pet::movement::bodyReach(0.0, 799.0, 152.0, 156.0, 20.0);
    check(qAbs(reach.cx - 230.0) < 0.01 && qAbs(reach.leftBound - 98.0) < 0.01 &&
              qAbs(reach.rightBound - 701.0) < 0.01,
          QStringLiteral("身体可达界口径"));
    check(pet::movement::inwardFacing(230.0, 98.0, 701.0) == QStringLiteral("right"),
          QStringLiteral("偏左时朝内方向=右"));
    check(qAbs(pet::movement::moveProgressAtFrames(QVector<double>(), 24, 1, 12.0) - 0.5) < 1e-9 &&
              pet::movement::moveProgressAtFrames(QVector<double>(), 24, 1, 23.0) == 1.0,
          QStringLiteral("无曲线线性进度 + 末拍到位"));

    // ---- M2a：主窗自动自言自语排程 ----
    pet::Config talkCfg = pet::Config::defaults();
    talkCfg.selfTalkEnabled = true;
    pet::PetWindow schedulerWindow(paths.assetsDir);
    schedulerWindow.applyConfig(talkCfg);
    check(schedulerWindow.selfTalkScheduled(), QStringLiteral("自动自言自语已排程"));
    check(schedulerWindow.facingName() == QStringLiteral("left"), QStringLiteral("初始朝向 left"));
    talkCfg.selfTalkEnabled = false;
    schedulerWindow.applyConfig(talkCfg);
    check(!schedulerWindow.selfTalkScheduled(), QStringLiteral("关闭后不排程"));

    // ---- M2b：DSH 协议 / 连接配置 / 对话窗 ----
    check(!store.config().dshEnabled && store.config().chatEnabled &&
              store.config().dshBaseUrl == QStringLiteral("http://127.0.0.1:3001") &&
              store.config().dshEntry == QStringLiteral("pet-ai"),
          QStringLiteral("默认 DSH 配置（未启用 / 127.0.0.1:3001 / pet-ai）"));
    store.config().dshEnabled = true;
    store.config().dshBaseUrl = QStringLiteral("http://127.0.0.1:3080/");
    store.config().dshToken = QStringLiteral("tok");
    store.config().dshEntry = QStringLiteral("PET-FILES");
    check(store.save(), QStringLiteral("DSH 配置保存成功"));
    pet::ConfigStore dshReloaded(testDataDir);
    check(dshReloaded.load() && dshReloaded.config().dshEnabled &&
              dshReloaded.config().dshBaseUrl == QStringLiteral("http://127.0.0.1:3001") &&
              dshReloaded.config().dshToken == QStringLiteral("tok") &&
              dshReloaded.config().dshEntry == QStringLiteral("pet-files"),
          QStringLiteral("DSH 配置回读（旧端口迁移 + 入口归一化）"));

    // ---- M4-T8：旧版 config.json 一次性导入 ----
    check(!pet::legacy::knownKeys().isEmpty() &&
              pet::legacy::knownKeys().contains(QStringLiteral("chat")),
          QStringLiteral("旧版导入：已知键清单含 chat"));
    {
        QTemporaryDir legacyBase;
        QDir(legacyBase.path()).mkpath(QStringLiteral("dsh-pet-standalone"));
        QFile legacyFile(QDir(legacyBase.path()).filePath(
            QStringLiteral("dsh-pet-standalone/config.json")));
        check(legacyFile.open(QIODevice::WriteOnly),
              QStringLiteral("旧版导入：写入样例旧配置"));
        legacyFile.write(QByteArrayLiteral(
            R"({"no_move": true, "chat": {"enabled": true, "dsh": {"enabled": true, )"
            R"("base_url": "http://192.168.1.170:3001", "entry": "pet-ai"}}, )"
            R"("hotkey_screen_capture": "Ctrl+Alt+A", "divination_enabled": true, )"
            R"("chat_memory_enabled": true})"));
        legacyFile.close();
        const QStringList candidates = pet::legacy::candidatePaths(legacyBase.path());
        check(candidates.size() == 1 &&
                  candidates.first().endsWith(QStringLiteral("dsh-pet-standalone/config.json")),
              QStringLiteral("旧版导入：候选路径发现（源码共享目录）"));
        QTemporaryDir importDataDir;
        pet::ConfigStore importStore(importDataDir.path());
        check(!importStore.configFileExists(), QStringLiteral("旧版导入：首次启动判定"));
        QString importedFrom;
        int importedKeys = 0;
        int ignoredKeys = 0;
        check(importStore.importLegacyFrom(candidates, &importedFrom, &importedKeys,
                                           &ignoredKeys) &&
                  importedFrom.endsWith(QStringLiteral("dsh-pet-standalone/config.json")) &&
                  importedKeys == 4 && ignoredKeys == 1,
              QStringLiteral("旧版导入：导入成功与键数统计（4 导入 / 1 忽略）"));
        check(importStore.config().noMove && importStore.config().dshEnabled &&
                  importStore.config().dshBaseUrl ==
                      QStringLiteral("http://192.168.1.170:3001") &&
                  importStore.config().hotkeyScreenCapture == QStringLiteral("Ctrl+Alt+A") &&
                  importStore.config().divinationEnabled && !importStore.config().selfTalkEnabled,
              QStringLiteral("旧版导入：字段值（chat.dsh / 热键 / 记忆键忽略 / 缺键保默认）"));
        check(importStore.save(), QStringLiteral("旧版导入：原子落盘 cpp-config.json"));
        pet::ConfigStore importReloaded(importDataDir.path());
        check(importReloaded.load() && importReloaded.configFileExists() &&
                  importReloaded.config().dshBaseUrl ==
                      QStringLiteral("http://192.168.1.170:3001"),
              QStringLiteral("旧版导入：重启读 cpp-config.json（不再重导）"));
    }

    // ---- M4-T93：旧版数据目录已装角色 / 角色包发现 ----
    {
        QTemporaryDir legacyCharsBase;
        QDir(legacyCharsBase.path()).mkpath(QStringLiteral("dsh-pet-standalone/characters"));
        const QString legacyCharsRoot = QDir(legacyCharsBase.path())
                                            .filePath(QStringLiteral("dsh-pet-standalone/characters"));
        const QString legacyVideos =
            QDir(legacyCharsRoot).filePath(QStringLiteral("legacyonly/videos"));
        QDir().mkpath(QDir(legacyVideos).filePath(QStringLiteral("idle")));
        QFile legacyIdle(QDir(legacyVideos).filePath(QStringLiteral("idle/待机呼吸.webm")));
        check(legacyIdle.open(QIODevice::WriteOnly) && legacyIdle.write("x") == 1,
              QStringLiteral("旧版角色发现：写入样例旧版角色"));
        legacyIdle.close();
        const QStringList legacyRoots = pet::charroots::legacyRoots(legacyCharsBase.path());
        check(legacyRoots.size() == 1 &&
                  legacyRoots.first().endsWith(QStringLiteral("dsh-pet-standalone/characters")),
              QStringLiteral("旧版角色发现：旧版数据目录 characters/ 根"));
        pet::CharacterLibrary legacyLib;
        QString legacyErr;
        check(legacyLib.load(paths.assetsDir, QStringLiteral("legacyonly"), &legacyErr,
                             QString(), legacyRoots) &&
                  legacyLib.idleClip().name == QStringLiteral("待机呼吸"),
              QStringLiteral("旧版角色发现：只装在旧版数据目录的角色可加载"));
        const QStringList discovered = pet::CharacterLibrary::discoverCharacterIds(
            paths.assetsDir, QString(), legacyRoots);
        check(discovered.contains(QStringLiteral("legacyonly")) &&
                  discovered.contains(QStringLiteral("dafeiyu")),
              QStringLiteral("旧版角色发现：discoverCharacterIds 含旧版角色与内置角色"));
    }

    pet::dsh::SseFrameParser sseParser;
    const QList<pet::dsh::SseFrame> sseFrames = sseParser.feed(QStringLiteral(
        "event: token\ndata: {\"text\":\"你好\"}\n\nevent: done\ndata: {\"reason\":\"completed\"}\n\n"));
    check(sseFrames.size() == 2 && sseFrames[0].event == QStringLiteral("token") &&
              sseFrames[1].event == QStringLiteral("done"),
          QStringLiteral("SSE 帧解析：token + done 两帧"));
    const pet::dsh::MappedEvent tokenMapped = pet::dsh::mapSseEvent(
        QStringLiteral("token"), QJsonObject{{QStringLiteral("text"), QStringLiteral("你好")}});
    const pet::dsh::MappedEvent toolMapped = pet::dsh::mapSseEvent(
        QStringLiteral("tool"), QJsonObject{{QStringLiteral("phase"), QStringLiteral("call")},
                                             {QStringLiteral("name"), QStringLiteral("memory")}});
    const pet::dsh::MappedEvent doneMapped = pet::dsh::mapSseEvent(
        QStringLiteral("done"), QJsonObject{{QStringLiteral("reason"), QStringLiteral("completed")}});
    const pet::dsh::MappedEvent errorMapped = pet::dsh::mapSseEvent(
        QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), QStringLiteral("boom")},
                                              {QStringLiteral("message"), QStringLiteral("炸了")}});
    check(tokenMapped.kind == pet::dsh::MappedEvent::Kind::Text && tokenMapped.value == QStringLiteral("你好") &&
              toolMapped.kind == pet::dsh::MappedEvent::Kind::Activity &&
              toolMapped.value.contains(QStringLiteral("调用工具 memory")) &&
              doneMapped.kind == pet::dsh::MappedEvent::Kind::End && doneMapped.value == QStringLiteral("completed") &&
              errorMapped.kind == pet::dsh::MappedEvent::Kind::Fail &&
              errorMapped.value == QStringLiteral("DSH 后端错误（boom）：炸了"),
          QStringLiteral("SSE 事件映射：token/tool/done/error"));
    const QJsonObject historyBody{
        {QStringLiteral("messages"),
         QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                                {QStringLiteral("text"), QStringLiteral("在的")}},
                    QJsonObject{{QStringLiteral("role"), QStringLiteral("tool")},
                                {QStringLiteral("text"), QStringLiteral("过程")}},
                    QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                {QStringLiteral("text"), QString()},
                                {QStringLiteral("attachmentNames"), QJsonArray{QStringLiteral("a.png")}}}}}};
    const QList<pet::dsh::HistoryRow> historyRows = pet::dsh::parseHistoryMessages(historyBody);
    check(historyRows.size() == 2 && historyRows[0].text == QStringLiteral("在的") &&
              historyRows[1].text == QStringLiteral("[图片 a.png]"),
          QStringLiteral("历史投影：跳过 tool、图片占位保留"));
    check(pet::dsh::errorMessageFromHttp(
              409, QStringLiteral("/pet/v1/sessions"),
              QStringLiteral("{\"ok\":false,\"error\":{\"code\":\"x\",\"message\":\"入口未绑定档\"}}"),
              QString()) == QStringLiteral("DSH /pet/v1/sessions HTTP 409：入口未绑定档"),
          QStringLiteral("HTTP 错误提取插件中文 message"));

    pet::DshClient dshClient;
    check(!dshClient.enabled() && dshClient.cachedSession(QStringLiteral("pet-ai")).isEmpty(),
          QStringLiteral("DshClient 默认未启用且无会话缓存"));
    pet::ChatWindow chatWindow(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    chatWindow.setConnectionState(true, QStringLiteral("http://127.0.0.1:3001"), QStringLiteral("pet-ai"));
    chatWindow.setSessionContext(QStringLiteral("主档"), QStringLiteral("大肥鱼"), QStringLiteral("聊天"));
    chatWindow.appendUserMessage(QStringLiteral("你好"));
    chatWindow.beginAssistantReply();
    chatWindow.appendAssistantDelta(QStringLiteral("在的"));
    chatWindow.finishAssistantReply(QStringLiteral("completed"));
    check(chatWindow.connectionText().contains(QStringLiteral("已连接 DSH")) &&
              chatWindow.sessionContextText().contains(QStringLiteral("角色：大肥鱼")) &&
              chatWindow.transcriptPlainText().contains(QStringLiteral("鲸鱼娘：在的")),
          QStringLiteral("对话窗：连接状态 / 档角色会话标题 / 流式转写"));

    // ---- M2b-2：文件解读 / 图片附件限制 ----
    check(pet::fileinterpret::isInterpretableTextFile(QStringLiteral("a.txt")) &&
              pet::fileinterpret::isSupportedImageFile(QStringLiteral("a.png")) &&
              !pet::fileinterpret::isInterpretableTextFile(QStringLiteral("a.png")),
          QStringLiteral("文件解读/图片类型分类"));
    const QString samplePath = QDir(testDataDir).filePath(QStringLiteral("sample.txt"));
    {
        QFile sample(samplePath);
        if (sample.open(QIODevice::WriteOnly))
            sample.write("hello whale");
    }
    const pet::fileinterpret::Bundle sampleBundle = pet::fileinterpret::buildRequest({samplePath});
    check(sampleBundle.ok() && sampleBundle.chars == 11 &&
              sampleBundle.userText.contains(QStringLiteral("【文件：sample.txt】")) &&
              sampleBundle.userText.contains(QStringLiteral("hello whale")) &&
              sampleBundle.userText.contains(pet::fileinterpret::interpretInstruction()),
          QStringLiteral("文件解读请求拼装：清单+内容+指令"));
    pet::ChatWindow dropWindow(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    QString dropError;
    check(dropWindow.addImageData(QStringLiteral("x.png"), QByteArray("PNG"), &dropError) &&
              dropWindow.pendingImages().size() == 1 && !dropWindow.addImageData(QStringLiteral("e.png"), QByteArray(), &dropError),
          QStringLiteral("对话窗待发送图片附件的加入与空图拒绝"));
    dropWindow.clearPendingImages();
    check(pet::Config::defaults().fileInterpretEnabled, QStringLiteral("文件解读默认开启"));

    // ---- M3a：语音文本 / TTS 客户端 / 音频解码 / 语音通道 / 回复朗读器 ----
    check(!pet::Config::defaults().chatReplyVoiceEnabled, QStringLiteral("念出回复默认关闭"));
    check(pet::speech::stripActions(QStringLiteral("你好（尾巴摇）世界")) == QStringLiteral("你好世界") &&
              pet::speech::stripActions(QStringLiteral("（外（内）层）好")) == QStringLiteral("好") &&
              pet::speech::stripActions(QStringLiteral("Hello (waving) world")) == QStringLiteral("Hello world"),
          QStringLiteral("语音文本：剥括号舞台指示（嵌套/英文补空格）"));
    {
        const QString cleaned = pet::speech::cleanForSpeech(
            QStringLiteral("## 标题\n**粗体** `code(x)` [链接](http://x.y)\n（笑）好呀。"));
        const QStringList sentences =
            pet::speech::splitSentences(QStringLiteral("第一句。第二句！（动作）第三句？"));
        check(cleaned.contains(QStringLiteral("粗体 code(x) 链接")) &&
                  !cleaned.contains(QStringLiteral("http://")) &&
                  !cleaned.contains(QStringLiteral("（笑）")) &&
                  sentences == QStringList{QStringLiteral("第一句。"), QStringLiteral("第二句！"),
                                           QStringLiteral("第三句？")} &&
                  pet::speech::splitSentences(QStringLiteral("（只有动作）")).isEmpty(),
              QStringLiteral("语音文本：markdown 清洗 + 切句 + 纯动作不出声"));
    }
    check(pet::DshTts::looksPlayableAudio(QByteArray("\xff\xf3\xc4\xc4", 4) + QByteArray(400, '\x11')) &&
              !pet::DshTts::looksPlayableAudio(QByteArray(16, '\x01')) &&
              pet::DshTts::fallbackCategory(QStringLiteral("DSH /pet/v1/tts HTTP 502：x")) ==
                  QStringLiteral("插件返回 HTTP 502"),
          QStringLiteral("TTS 音频准入 + 失败归类"));
    {
        QByteArray pcm(1600, '\0');  // 100ms 8kHz mono 16-bit 静音
        QByteArray wav;
        auto u32 = [&wav](quint32 v) {
            uchar b[4];
            qToLittleEndian<quint32>(v, b);
            wav.append(reinterpret_cast<const char *>(b), 4);
        };
        auto u16 = [&wav](quint16 v) {
            uchar b[2];
            qToLittleEndian<quint16>(v, b);
            wav.append(reinterpret_cast<const char *>(b), 2);
        };
        wav += QByteArrayLiteral("RIFF");
        u32(36 + pcm.size());
        wav += QByteArrayLiteral("WAVEfmt ");
        u32(16);
        u16(1);
        u16(1);
        u32(8000);
        u32(16000);
        u16(2);
        u16(16);
        wav += QByteArrayLiteral("data");
        u32(pcm.size());
        wav += pcm;
        const QString wavPath = QDir(testDataDir).filePath(QStringLiteral("selftest.wav"));
        QFile wavFile(wavPath);
        if (wavFile.open(QIODevice::WriteOnly))
            wavFile.write(wav);
        wavFile.close();
        pet::PcmClip clip;
        QString decodeError;
        const bool decoded = pet::decodeAudioFile(wavPath, &clip, &decodeError);
        check(decoded && clip.sampleRate == 8000 && clip.channels == 1 &&
                  clip.durationMs() >= 95 && clip.durationMs() <= 105,
              QStringLiteral("FFmpeg 解码音频 → S16 PCM（8000Hz 单声道 ~100ms）"));
    }
    {
        pet::ReplySpeechReader reader;
        bool idle = true;
        QStringList spoken;
        reader.setEnabled([]() { return true; });
        reader.setIdle([&idle]() { return idle; });
        reader.setSpeak([&spoken](const QString &sentence, const QString &, const QString &) {
            spoken.append(sentence);
            return true;
        });
        reader.feed(QStringLiteral("第一句。第二句！"), QStringLiteral("s1"), QStringLiteral("pet-ai"));
        idle = false;
        reader.pump();
        const int pendingWhileBusy = reader.pending();
        idle = true;
        reader.pump();
        check(spoken.size() == 2 && pendingWhileBusy == 1 && reader.pending() == 0 &&
                  spoken.at(0) == QStringLiteral("第一句。") && spoken.at(1) == QStringLiteral("第二句！"),
              QStringLiteral("回复朗读器：拆句滴灌 / 通道忙时不丢句"));
        reader.stop();
        check(reader.pending() == 0, QStringLiteral("回复朗读器 stop 清队"));
    }
    {
        pet::AudioOut audioOut;
        pet::VoiceChannel channel(QDir(testDataDir).filePath(QStringLiteral("tts-cache")), &audioOut);
        bool failedSeen = false;
        QString failedMessage;
        QObject::connect(&channel, &pet::VoiceChannel::speechFailed, &channel,
                         [&failedSeen, &failedMessage](const QString &, const QString &message) {
                             failedSeen = true;
                             failedMessage = message;
                         });
        channel.setConnection({false, QStringLiteral("http://127.0.0.1:3001"), QString(),
                               QStringLiteral("pet-ai")});
        const bool accepted = channel.speak(QStringLiteral("测试。"));
        check(!channel.isBusy() && accepted && failedSeen &&
                  failedMessage.contains(QStringLiteral("还没连接 DSH")),
              QStringLiteral("语音通道：未连接 DSH 时显式失败（不静默、不留忙态）"));
    }

    // ---- M3b：热键文本口径 / 语音输入辅助 / 配置键 ----
    check(pet::hotkey::normalize(QStringLiteral("alt+ctrl+p")) == QStringLiteral("Ctrl+Alt+P") &&
              pet::hotkey::normalize(QStringLiteral("F9")) == QStringLiteral("F9") &&
              pet::hotkey::normalize(QStringLiteral("P")).isEmpty() &&
              pet::hotkey::normalize(QStringLiteral("Ctrl+Alt")).isEmpty(),
          QStringLiteral("全局快捷键：修饰键顺序/裸 F 键放行/裸字母与无主键拒绝"));
    check(pet::hotkey::display(QString()) == QStringLiteral("未设置") &&
              pet::hotkey::fromKeyEvent(Qt::Key_P, Qt::ControlModifier | Qt::AltModifier) ==
                  QStringLiteral("Ctrl+Alt+P"),
          QStringLiteral("全局快捷键：未设置文案 + Qt 按键录制转换"));
    {
        const pet::Config defaults = pet::Config::defaults();
        check(defaults.chatReplyVoiceVolume == 100 && defaults.hotkeyVoiceRecord.isEmpty() &&
                  defaults.hotkeyVoiceSend.isEmpty(),
              QStringLiteral("语音/热键默认配置（音量 100、出厂不绑热键）"));
    }
    {
        QByteArray pcm(3200, '\0');
        qToLittleEndian<qint16>(1200, reinterpret_cast<uchar *>(pcm.data()));
        const QByteArray silentWav = pet::voiceinput::pcmToWav(QByteArray(3200, '\0'));
        const QByteArray speechWav = pet::voiceinput::pcmToWav(pcm);
        pet::voiceinput::VoiceStateMachine sm;
        const bool start = sm.toggleRecord().effect == QStringLiteral("start");
        sm.forceSending();
        const bool failed = sm.failSend().state == QStringLiteral("pending");
        const bool retried = sm.captureSend().effect == QStringLiteral("capture_send");
        check(silentWav.size() == 44 + 3200 && !pet::voiceinput::wavHasSpeech(silentWav) &&
                  pet::voiceinput::wavHasSpeech(speechWav) && start && failed && retried,
              QStringLiteral("语音输入：WAV 封装/静音判定/状态机（录音→发送失败待重试）"));
    }

    // ---- M3b-2：本地 edge 兜底 ----
    check(pet::EdgeTts::generateSecMsGec(1700000000) ==
              QStringLiteral("2CD23A2CA0B2595A-F3C846C370E05F9CC83ACC5F995C5F5D87A4D0F14CE8936A0F902E64099E38A2"),
          QStringLiteral("本地 edge 兜底：Sec-MS-GEC v2 令牌（Python edge_tts 测试向量）"));
    check(pet::EdgeTts::rateArg(10) == QStringLiteral("+10%") &&
              pet::EdgeTts::rateArg(-20) == QStringLiteral("-20%") &&
              pet::EdgeTts::pitchArg(0) == QStringLiteral("+0Hz") &&
              pet::EdgeTts::buildSsml(QStringLiteral("你好 <&> 世界"),
                                      QStringLiteral("zh-CN-XiaoxiaoNeural"), 0, 0)
                  .contains(QStringLiteral("你好 &lt;&amp;&gt; 世界")),
          QStringLiteral("本地 edge 兜底：SSML 参数与转义"));
    {
        const pet::Config defaults = pet::Config::defaults();
        check(defaults.edgeTtsVoice == pet::EdgeTts::defaultVoice() && defaults.edgeTtsRate == 0 &&
                  defaults.edgeTtsPitch == 0,
              QStringLiteral("本地 edge 兜底：默认音色/语速/音调配置"));
    }
    check(pet::EdgeTts::cacheKey(QStringLiteral("你好"), pet::EdgeTtsOptions{}).size() == 64 &&
              pet::EdgeTts::cacheKey(QStringLiteral("你好"), pet::EdgeTtsOptions{}) ==
                  pet::EdgeTts::cacheKey(QStringLiteral("你好"), pet::EdgeTtsOptions{}),
          QStringLiteral("本地 edge 兜底：缓存键确定性（sha256）"));

    // ---- M3c-1：主动播报（报时 / 节日 / 每日一签） ----
    {
        const pet::LunarDate sf = pet::solarToLunar(QDate(2026, 2, 17));
        const pet::LunarDate leap = pet::solarToLunar(QDate(2025, 7, 25));
        check(sf.isValid() && sf.year == 2026 && sf.month == 1 && sf.day == 1 && !sf.isLeap &&
                  leap.isValid() && leap.month == 6 && leap.day == 1 && leap.isLeap &&
                  pet::solarTermOn(QDate(2026, 4, 5)) == QStringLiteral("清明") &&
                  pet::springFestival(2026) == QDate(2026, 2, 17),
              QStringLiteral("农历查表：春节 / 闰六月 / 清明节气"));
    }
    {
        const QDateTime morning(QDate(2026, 1, 1), QTime(9, 0));
        const QDateTime minute(QDate(2026, 1, 1), QTime(9, 5));
        const QDateTime afternoon(QDate(2026, 1, 1), QTime(15, 45));
        const pet::ChimeConfig cfg = pet::chimeConfigFrom(pet::Config::defaults());
        check(pet::buildChimeText(morning) == QStringLiteral("现在是上午九点整") &&
                  pet::buildChimeText(minute) == QStringLiteral("现在上午九点05分") &&
                  pet::buildChimeBubbleText(afternoon) == QStringLiteral("现在下午 15:45") &&
                  pet::buildChimeSentence(morning, cfg) ==
                      QStringLiteral("现在是上午九点整。认真摸鱼，好好生活。"),
              QStringLiteral("报时文本：中文口播 / 气泡 / 台词（对齐旧 Python 向量）"));
    }
    {
        const QSet<QString> times = pet::cleanCustomTimes(QStringLiteral("9:00, 12:30, 99:99"));
        pet::ChimeConfig hourly = pet::chimeConfigFrom(pet::Config::defaults());
        hourly.schedule = QStringLiteral("hourly");
        pet::ChimeConfig custom = hourly;
        custom.schedule = QStringLiteral("custom");
        custom.customTimes = times;
        const QDateTime nine(QDate(2026, 1, 1), QTime(9, 0));
        check(times.size() == 2 && times.contains(QStringLiteral("09:00")) &&
                  times.contains(QStringLiteral("12:30")) &&
                  pet::isChimeMinute(nine, hourly) &&
                  !pet::isChimeMinute(nine.addSecs(1800), hourly) &&
                  pet::chimeSlot(nine, hourly) == QStringLiteral("2026-01-01T09:00#hourly") &&
                  pet::chimeIndexInDay(QDateTime(QDate(2026, 1, 1), QTime(9, 30)), hourly) == 9 &&
                  pet::chimeSlot(QDateTime(QDate(2026, 1, 1), QTime(12, 30)), custom) ==
                      QStringLiteral("2026-01-01T12:30#custom"),
              QStringLiteral("报时调度：自定义时间点清洗 / 整点判定 / 槽位与日内序号"));
    }
    {
        const pet::FestivalConfig cfg = pet::festivalConfigFrom(pet::Config::defaults());
        const QVector<const pet::Festival *> spring = pet::festivalsOn(QDate(2026, 2, 17), cfg);
        const QVector<const pet::Festival *> qingming = pet::festivalsOn(QDate(2026, 4, 5), cfg);
        check(spring.size() == 1 && spring.first()->id == QStringLiteral("chunjie") &&
                  pet::buildFestivalText(QDate(2026, 2, 17), cfg) ==
                      QStringLiteral("今天是春节。对此欢终宴，倾壶待曙光。") &&
                  qingming.size() == 2 && qingming.at(0)->id == QStringLiteral("qingming") &&
                  qingming.at(1)->id == QStringLiteral("easter") &&
                  pet::festivalReminderTimes(cfg) ==
                      QStringList({QStringLiteral("09:00"), QStringLiteral("21:00")}) &&
                  pet::festivalReminderSlot(QDateTime(QDate(2026, 2, 17), QTime(9, 0)), cfg) ==
                      QStringLiteral("2026-02-17T09:00") &&
                  pet::festivalStartupSlot(QDateTime(QDate(2026, 2, 17), QTime(8, 59)), cfg).isEmpty() &&
                  pet::festivalStartupSlot(QDateTime(QDate(2026, 2, 17), QTime(12, 0)), cfg) ==
                      QStringLiteral("2026-02-17#startup"),
              QStringLiteral("节日提醒：命中与排序（清明+复活节）/ 文案 / 提醒时间与槽位"));
    }
    {
        const pet::DivinationQuote &first = pet::drawDivinationForDay(QDate(2026, 1, 1), {});
        const pet::DivinationQuote &again = pet::drawDivinationForDay(QDate(2026, 1, 1), {});
        check(first.id == 37 && first.tier == QStringLiteral("中平") &&
                  first.title == QStringLiteral("朝三暮四") && again.id == first.id &&
                  pet::divinationQuotes().size() == 48 &&
                  pet::divinationSpeechText(first).startsWith(QStringLiteral("今日中平签，朝三暮四。")) &&
                  pet::noFestivalText() == QStringLiteral("今天没有特别的节日或节气。"),
              QStringLiteral("每日一签：确定性抽签（旧 Python 向量）/ 签库 48 支 / 播报文本"));
    }
    {
        const pet::Config defaults = pet::Config::defaults();
        check(!defaults.chimeEnabled && !defaults.festivalReminderEnabled &&
                  defaults.divinationEnabled && defaults.divinationHint &&
                  defaults.chimeSchedule == QStringLiteral("hourly") &&
                  defaults.festivalReminderMode == QStringLiteral("times") &&
                  defaults.festivalReminderCount == 2,
              QStringLiteral("主动播报默认配置（报时/节日出厂关闭，每日一签开）"));
    }

    {
        const QString modelDir = pet::ocr::resolveModelDir();
        check(!modelDir.isEmpty() && pet::ocr::modelProblem(modelDir).isEmpty(),
              QStringLiteral("本地 OCR 模型目录就绪：%1").arg(modelDir));
        check(pet::ocr::modelFiles().size() == 3,
              QStringLiteral("本地 OCR 模型清单 3 个文件（det/cls/rec）"));
        int chars = 0;
        QString ocrError;
        const bool ocrProbeOk = pet::OcrService::probe(modelDir, &chars, &ocrError);
        check(ocrProbeOk && chars == 18710,
              QStringLiteral("本地 OCR 模型可加载（字符表 %1 项）%2")
                  .arg(chars)
                  .arg(ocrError.isEmpty() ? QString() : QStringLiteral("：") + ocrError));

        QList<pet::OcrTextBlock> blocks;
        pet::OcrTextBlock a;
        a.text = QStringLiteral("world");
        a.score = 0.9;
        a.box = {QPointF(100, 10), QPointF(160, 10), QPointF(160, 30), QPointF(100, 30)};
        pet::OcrTextBlock b;
        b.text = QStringLiteral("你好");
        b.score = 0.95;
        b.box = {QPointF(10, 11), QPointF(70, 11), QPointF(70, 31), QPointF(10, 31)};
        pet::OcrTextBlock c;
        c.text = QStringLiteral("第二行");
        c.score = 0.93;
        c.box = {QPointF(10, 60), QPointF(90, 60), QPointF(90, 80), QPointF(10, 80)};
        blocks << a << b << c;
        check(pet::ocr::renderText(pet::ocr::readingLines(blocks)) ==
                  QStringLiteral("你好 world\n第二行"),
              QStringLiteral("本地 OCR 阅读顺序与行内拼接（CJK 不插空格）"));
        const QString prompt = pet::ocr::buildLookUserText(
            QStringLiteral("notepad.exe | 记事本"), QStringLiteral("鲸鱼娘"));
        check(prompt.contains(QStringLiteral("notepad.exe | 记事本")) &&
                  prompt.contains(QStringLiteral("「鲸鱼娘」")) &&
                  !prompt.contains(QStringLiteral("本地 OCR")),
              QStringLiteral("识屏提示词为纯视觉口径（含元数据与身份提示、不附 OCR）"));
    }

    check(!pet::logFilePath().isEmpty(), QStringLiteral("日志文件已打开"));

    qInfo().noquote() << QStringLiteral("[self-test] %1").arg(ok ? QStringLiteral("OK") : QStringLiteral("FAILED"));
    return ok;
}

}  // namespace

int main(int argc, char *argv[]) {
    // 提权分流（M4-T50）：在任何锁之前决策；argv 原始快照供防环标记与透传。
    QStringList rawArgs;
    for (int i = 0; i < argc; ++i)
        rawArgs.append(QString::fromLocal8Bit(argv[i]));
    // Qt 插件路径消毒（4.4.195，旧版 pet/qt_plugin_sanitizer.py，issue #323）：
    // 外部注入的 QT_PLUGIN_PATH / QT_QPA_PLATFORM_PLUGIN_PATH 会让 Qt 加载到
    // 不匹配的平台插件而启动失败；必须在构造 QApplication 之前清掉。
    const QStringList removedQtPluginVars = pet::sanitizeQtPluginEnv();
    QApplication app(argc, argv);
    // 提高单图解码内存上限（4.4.195，旧版 pet/qt_image_limits.py）：只升不降。
    pet::applyImageAllocationLimit();
    QCoreApplication::setOrganizationName(QStringLiteral("PangBai-x"));
    QCoreApplication::setApplicationName(QStringLiteral("dsh-pet-cpp"));
    QCoreApplication::setApplicationVersion(QStringLiteral(PET_CPP_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("鲸鱼娘桌宠 C++ 重构版（M1 动画与点击交互）"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption selfTestOpt(QStringLiteral("self-test"),
                                         QStringLiteral("启动自检后退出（离屏可跑）"));
    const QCommandLineOption assetsOpt(QStringLiteral("assets-dir"),
                                       QStringLiteral("指定素材目录（覆盖自动探测）"),
                                       QStringLiteral("dir"));
    const QCommandLineOption dataOpt(QStringLiteral("data-dir"),
                                     QStringLiteral("指定数据目录（与 Python 版隔离）"),
                                     QStringLiteral("dir"));
    const QCommandLineOption cleanupOpt(QStringLiteral("uninstall-cleanup"),
                                        QStringLiteral("执行卸载清理后退出（由卸载器调用）"));
    const QCommandLineOption purgeOpt(QStringLiteral("purge"),
                                      QStringLiteral("卸载清理时彻底清除个人数据与凭据"));
    parser.addOption(selfTestOpt);
    parser.addOption(assetsOpt);
    parser.addOption(dataOpt);
    parser.addOption(cleanupOpt);
    parser.addOption(purgeOpt);
    parser.process(app);

    const pet::LaunchPaths paths{pet::resolveDataDir(parser.value(dataOpt)),
                                 pet::resolveAssetsDir(parser.value(assetsOpt))};
    // 应用图标（4.4.195，旧版 pet/application_icon.py）：assets/icon.ico 存在时设为
    // 应用级窗口图标（设置窗/对话框/直播捕获模式任务栏统一；缺失返回空图标不报错）。
    QApplication::setWindowIcon(pet::loadApplicationIcon(paths.assetsDir));

    // 卸载清理（M4-T65）：必须在创建数据目录 / 加载日志 / 提权分流之前分流——
    // purge 模式要删除整个数据目录，绝不能先把目录重建或把日志文件捏在手里。
    if (parser.isSet(cleanupOpt)) {
        pet::uninstall::Options opts;
        opts.dataDir = paths.dataDir;
        opts.purge = parser.isSet(purgeOpt);
        const pet::uninstall::Result result = pet::uninstall::run(opts);
        for (const QString &line : result.lines)
            std::cout << line.toStdString() << std::endl;
        const QString logPath = pet::uninstall::defaultLogPath(
            opts.dataDir, QDir::tempPath(), opts.purge);
        pet::uninstall::writeResultRecord(logPath, result, opts.purge);
        return result.ok() ? 0 : 1;
    }

    QDir().mkpath(paths.dataDir);
    pet::installLogging(paths.dataDir);
    if (!removedQtPluginVars.isEmpty())
        qInfo().noquote() << "已清除外部 Qt 插件路径变量："
                          << removedQtPluginVars.join(QStringLiteral(", "));
    // R37：崩溃取证挂在日志之后、任何业务之前；RAII 覆盖所有提前 return 分支。
    pet::crashdiag::Guard crashGuard(paths.dataDir);

    qInfo().noquote() << QStringLiteral("whale-pet-cpp %1 启动 | %2")
                             .arg(QStringLiteral(PET_CPP_VERSION), pet::platformDescription());
    qInfo().noquote() << "dataDir=" << paths.dataDir;
    qInfo().noquote() << "assetsDir=" << (paths.assetsDir.isEmpty() ? QStringLiteral("(未找到)") : paths.assetsDir);
    if (paths.assetsDir.isEmpty())
        qWarning() << "未找到素材目录：可用 --assets-dir 或环境变量 DSH_PET_CPP_ASSETS 指定";

    if (parser.isSet(selfTestOpt)) {
        const bool ok = runSelfTest(paths);
        pet::uninstallLogging();
        return ok ? 0 : 1;
    }

    // 提权分流（M4-T50，旧版 pet/elevation.py）：读主配置 cpp-config.json 的
    // run_elevated；同意授权 → 本进程让位退出（0），拒绝 → 取消本次启动（2，
    // D57 不降级运行）。提权决策发生在任何锁之前，提权子进程可干净拿单实例锁。
    {
        const QString configPath = QDir(paths.dataDir).filePath(QStringLiteral("cpp-config.json"));
#ifdef Q_OS_WIN
        const bool isWindows = true;
#else
        const bool isWindows = false;
#endif
        const int rc = pet::elevation::maybeRelaunchElevated(
            configPath, rawArgs, isWindows,
            []() { return pet::Elevation::isAdmin(); },
            [](const QStringList &extra) {
                return pet::Elevation::relaunchElevated(extra);
            });
        if (rc >= 0) {
            pet::uninstallLogging();
            return rc;
        }
    }

    // 单实例：与 Python 版不同数据目录，并存互不影响。
    QLockFile lock(QDir(paths.dataDir).filePath(QStringLiteral("instance.lock")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(200)) {
        qWarning() << "已有另一个实例在运行，退出";
        pet::uninstallLogging();
        return 0;
    }

    QApplication::setQuitOnLastWindowClosed(false);
    pet::AppController controller(paths);
    if (!controller.start()) {
        qCritical() << "启动失败";
        pet::uninstallLogging();
        return 1;
    }
    const int rc = app.exec();
    qInfo() << "事件循环结束，退出码" << rc;
    pet::uninstallLogging();
    return rc;
}
