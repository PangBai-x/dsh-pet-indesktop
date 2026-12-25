#include "ui/SettingsSectionGuide.h"

#include <QLabel>

namespace pet::settingsguide {

namespace {

// 分区标题 → 一句人话。顺序 = 设置窗里的分区顺序；新增带标题的分区必须在这里补一行
// （test_core 的 settingsSectionGuide 守着：带标题却没说明的分区会让用例变红）。
const struct {
    QString title;
    QString text;
} kGuide[] = {
    // 常规
    {QStringLiteral("应用启动"),
     QStringLiteral("开机后要不要自动把桌宠叫起来、要不要一启动就查更新。")},
    {QStringLiteral("窗口与系统"),
     QStringLiteral("全屏玩游戏或看视频时它是藏起来还是让鼠标穿透过去，会不会出现在截屏、"
                    "录屏和直播画面里，能不能被拖到别的显示器上，以及桌面通知这类系统开关。")},
    // 桌宠行为
    {QStringLiteral("显示"),
     QStringLiteral("桌宠用哪个角色、显示多大、多透明，气泡里的字有多大。")},
    {QStringLiteral("动画与移动"),
     QStringLiteral("动作播放多快、待机时自己走动还是原地待着。")},
    {QStringLiteral("拖拽与弹射"),
     QStringLiteral("拖它、甩它、把它弹出去时的手感。")},
    {QStringLiteral("边缘探头"),
     QStringLiteral("拖到屏幕左右边缘，它会探出身子看一眼再缩回去。")},
    // 互动
    {QStringLiteral("点击与音效"),
     QStringLiteral("点它一下会发生什么：音效、说句话。")},
    {QStringLiteral("自言自语"),
     QStringLiteral("没人理它的时候，它多久冒一句话、说什么、带不带配图。")},
    {QStringLiteral("全局快捷键"),
     QStringLiteral("给「看看屏幕 / 截图提问 / 语音」各录一个全局组合键；空着就是不绑，"
                    "右键菜单照常能用。")},
    // 菜单
    {QStringLiteral("菜单外观"),
     QStringLiteral("右键菜单的配色、圆角、字体和透明度。")},
    {QStringLiteral("浅色主题"),
     QStringLiteral("浅色菜单的底色、文字色和悬停色。")},
    {QStringLiteral("深色主题"),
     QStringLiteral("深色菜单的底色、文字色和悬停色。")},
    {QStringLiteral("彩蛋入口"),
     QStringLiteral("右键菜单里那个小彩蛋，以及它弹出来的图和话。")},
    {QStringLiteral("菜单编排"),
     QStringLiteral("右键菜单长什么样：有哪些项、按什么顺序排。")},
    // DSH 连接
    {QStringLiteral("AI 对话"),
     QStringLiteral("把对话交给 DSH 服务（会话、人格、记忆、模型都在那边，桌宠只管显示）；"
                    "服务没连上会明确提示。")},
    {QStringLiteral("对话窗外观"),
     QStringLiteral("聊天窗用哪种窗口、配什么背景图、多透明。")},
    {QStringLiteral("回复朗读（TTS）"),
     QStringLiteral("AI 的回复要不要念出来；合成走 DSH 插件的语音服务，连不上时用本地兜底音色。")},
    // 功能
    {QStringLiteral("截图翻译"),
     QStringLiteral("截图动作条上那个「翻译」按钮按列表顺序依次尝试；只把认出来的文字发出去，"
                    "截图原图不出本机。")},
    {QStringLiteral("文件识别"),
     QStringLiteral("把文件拖到桌宠身上，它会读一遍并说点什么；这里调它隔多久汇报一次进度。")},
    {QStringLiteral("语音报时"),
     QStringLiteral("几点报时、多久报一次；报的时候出不出声、冒不冒气泡、念不念台词。")},
    {QStringLiteral("节日提醒"),
     QStringLiteral("开不开节日提醒、提醒哪些节日、一天提醒几次，以及出声、播动画、附文案"
                    "各开不开。")},
    {QStringLiteral("每日一签"),
     QStringLiteral("右键「抽支签」出当天的签，一天一支；这里管开关、要不要念、要不要每天提醒。")},
    {QStringLiteral("待办提醒"),
     QStringLiteral("到点了提醒你该做什么；待办条目在右键菜单「待办提醒」面板里增删改。")},
    {QStringLiteral("天气"),
     QStringLiteral("在气泡里带上你所在城市的天气。")},
    {QStringLiteral("主动识屏"),
     QStringLiteral("它偶尔看看你正在用的软件，说句话，截图不保存；这里定看得多勤、什么时候看、"
                    "只看哪些软件。")},
    {QStringLiteral("功能模块激活"),
     QStringLiteral("哪些功能在右键菜单和设置里出现；关掉的模块对应入口不再出现，重启后生效，"
                    "有依赖的会一起带上。")},
    // Agent 联动
    {QStringLiteral("表达风格"),
     QStringLiteral("它说话是什么风格，以及一份可以整体替换的文案模板。")},
    {QStringLiteral("Agent 联动"),
     QStringLiteral("让桌宠知道你正在用哪些 AI 编程助手（DSH、Claude Code、Cursor、OpenCode 等），"
                    "并在它们干活时搭话。")},
    // 更新与关于
    {QStringLiteral("在线更新"),
     QStringLiteral("看看有没有新版本；有就能直接下载安装，或者去下载页。")},
    {QStringLiteral("关于鲸鱼娘 C++ 桌宠"),
     QStringLiteral("现在装的是哪个版本，以及项目主页。")},
    {QStringLiteral("作者账号"),
     QStringLiteral("BiliBili、抖音与 GitHub（含原作者）。")},
    // 角色与素材（PacksPanel 里自建的两块，不走 SettingsDialog::makeCard）
    {QStringLiteral("已安装的角色包"),
     QStringLiteral("当前已经装好的角色素材，以及它们占用的空间。")},
    {QStringLiteral("可下载的角色包"),
     QStringLiteral("可以下载到本机的动画分件；装好后对应的动画就能播放。")},
};

// 标题带位置编号的分区（截图翻译的供应商卡是「供应商 1 · 百度通用文本翻译」这类动态
// 标题）：静态表按标题逐字对不上，用前缀兜一句通用的。前缀命中即用，不要求逐条登记
// ——否则加一张卡就漏一条描述（旧版 SECTION_PREFIX_GUIDE 同义）。
const struct {
    QString prefix;
    QString text;
} kPrefixGuide[] = {
    {QStringLiteral("供应商 "),
     QStringLiteral("这一家的编号与密钥；位置就是优先级，排在前面的先尝试，失败才换下一家。")},
};

}  // namespace

QString description(const QString &sectionTitle) {
    if (sectionTitle.isEmpty())
        return QString();
    for (const auto &entry : kGuide) {
        if (entry.title == sectionTitle)
            return entry.text;
    }
    for (const auto &entry : kPrefixGuide) {
        if (sectionTitle.startsWith(entry.prefix))
            return entry.text;
    }
    return QString();
}

QLabel *makeDescriptionLabel(const QString &sectionTitle, QWidget *parent) {
    const QString text = description(sectionTitle);
    if (text.isEmpty())
        return nullptr;
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("settingSectionDesc"));
    label->setWordWrap(true);
    return label;
}

}  // namespace pet::settingsguide
