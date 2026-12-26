#include "core/Config.h"

#include "core/DshProtocol.h"
#include "core/ChatBackground.h"
#include "core/BubbleStyle.h"
#include "core/CollisionSettings.h"
#include "core/FeatureActivation.h"
#include "core/ClickTalk.h"
#include "core/CharacterAlias.h"
#include "core/HotkeySpec.h"
#include "core/Festival.h"
#include "core/LegacyConfigImport.h"
#include "core/AgentLink.h"
#include "core/MemoryTrim.h"
#include "core/MenuLayout.h"
#include "core/PersonaPhrases.h"
#include "core/QuietMode.h"
#include "core/Weather.h"
#include "platform/SecretStore.h"

#include <QDir>
#include <QtGlobal>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSaveFile>

namespace pet {

QStringList Config::defaultSelfTalkTexts() {
    return {QStringLiteral("好女孩……"), QStringLiteral("好模型……"),
            QStringLiteral("欧鲸鲸……"), QStringLiteral("今天也要认真工作呀。"),
            QStringLiteral("再陪你一会儿。")};
}

Config Config::defaults() {
    Config cfg;
    cfg.selfTalkTexts = defaultSelfTalkTexts();
    cfg.agentLink = agentlink::cleanAgentLink(QJsonObject());
    return cfg;
}

QJsonObject Config::toJson() const {
    QJsonObject root;
    root.insert(QStringLiteral("character"), character);
    QJsonObject window;
    window.insert(QStringLiteral("x"), windowPos.x());
    window.insert(QStringLiteral("y"), windowPos.y());
    root.insert(QStringLiteral("window"), window);
    root.insert(QStringLiteral("mouse_through"), mouseThrough);
    root.insert(QStringLiteral("click_sound_enabled"), clickSoundEnabled);
    root.insert(QStringLiteral("click_sound_pack"), clicksound::packToJson(clickSoundPack));
    root.insert(QStringLiteral("menu_easter_egg_enabled"), menuEasterEggEnabled);
    root.insert(QStringLiteral("menu_easter_egg_image_dir"), menuEasterEggImageDir);
    root.insert(QStringLiteral("menu_easter_egg_title"), menuEasterEggTitle);
    root.insert(QStringLiteral("menu_easter_egg_hint"), menuEasterEggHint);
    root.insert(QStringLiteral("menu_easter_egg_avatar"), menuEasterEggAvatar);
    root.insert(QStringLiteral("anim_menu_stay_open"), animMenuStayOpen);
    root.insert(QStringLiteral("todo_reminder_enabled"), todoReminderEnabled);
    root.insert(QStringLiteral("todo_reminder_lead_minutes"), todoReminderLeadMinutes);
    root.insert(QStringLiteral("todo_reminder_speak"), todoReminderSpeak);
    root.insert(QStringLiteral("quiet_minutes_default"), quietMinutesDefault);
    root.insert(QStringLiteral("mem_skip_foreground"), memSkipForeground);
    root.insert(QStringLiteral("mem_min_size_mb"), memMinSizeMb);
    root.insert(QStringLiteral("weather_enabled"), weatherEnabled);
    root.insert(QStringLiteral("weather_city"), weatherCity);
    QJsonArray weatherCityArr;
    for (const QString &city : weatherCityList)
        weatherCityArr.append(city);
    root.insert(QStringLiteral("weather_city_list"), weatherCityArr);
    QJsonObject weatherCodes;
    for (auto it = weatherCityCodes.constBegin(); it != weatherCityCodes.constEnd(); ++it)
        weatherCodes.insert(it.key(), it.value());
    root.insert(QStringLiteral("weather_city_codes"), weatherCodes);
    // 主动识屏（M4-T12d）：键名沿用旧 Python `proactive_screen` 平铺前缀。
    root.insert(QStringLiteral("proactive_screen_enabled"), proactiveScreenEnabled);
    root.insert(QStringLiteral("proactive_screen_dry_run"), proactiveScreenDryRun);
    root.insert(QStringLiteral("proactive_screen_preset"), proactiveScreenPreset);
    root.insert(QStringLiteral("proactive_screen_allow_when_mouse_through"),
                proactiveScreenAllowMouseThrough);
    QJsonArray proactiveWhitelist;
    for (const QString &rule : proactiveScreenWhitelist)
        proactiveWhitelist.append(rule);
    root.insert(QStringLiteral("proactive_screen_whitelist"), proactiveWhitelist);
    root.insert(QStringLiteral("proactive_screen_dwell_seconds"), proactiveScreenDwellSeconds);
    root.insert(QStringLiteral("proactive_screen_require_idle"), proactiveScreenRequireIdle);
    root.insert(QStringLiteral("proactive_screen_min_idle_seconds"),
                proactiveScreenMinIdleSeconds);
    root.insert(QStringLiteral("proactive_screen_cooldown_minutes"),
                proactiveScreenCooldownMinutes);
    root.insert(QStringLiteral("proactive_screen_daily_cap"), proactiveScreenDailyCap);
    root.insert(QStringLiteral("proactive_screen_min_request_interval_seconds"),
                proactiveScreenMinRequestIntervalSeconds);
    root.insert(QStringLiteral("proactive_screen_change_threshold"),
                proactiveScreenChangeThreshold);
    root.insert(QStringLiteral("proactive_screen_pre_cue"), proactiveScreenPreCue);
    root.insert(QStringLiteral("auto_update_enabled"), autoUpdateEnabled);
    root.insert(QStringLiteral("run_elevated"), runElevated);
    root.insert(QStringLiteral("autostart_wanted"), autostartWanted);
    root.insert(QStringLiteral("on_top"), onTop);
    root.insert(QStringLiteral("auto_hide_fullscreen"), autoHideFullscreen);
    root.insert(QStringLiteral("fullscreen_passthrough"), fullscreenPassthrough);
    root.insert(QStringLiteral("show_dock_icon"), showDockIcon);
    root.insert(QStringLiteral("pet_active"), petActive);
    root.insert(QStringLiteral("hide_from_capture"), hideFromCapture);
    root.insert(QStringLiteral("allow_cross_screen"), allowCrossScreen);
    root.insert(QStringLiteral("system_notifications_enabled"),
                systemNotificationsEnabled);
    root.insert(QStringLiteral("edge_probe_enabled"), edgeProbeEnabled);
    root.insert(QStringLiteral("self_talk_image_dir"), selfTalkImageDir);
    root.insert(QStringLiteral("self_talk_image_chance"), selfTalkImageChance);
    root.insert(QStringLiteral("self_talk_image_scale"), selfTalkImageScale);
    root.insert(QStringLiteral("bubble_text_scale"), bubbleTextScale);
    root.insert(QStringLiteral("pet_opacity"), petOpacity);
    root.insert(QStringLiteral("self_talk_speak_enabled"), selfTalkSpeakEnabled);
    root.insert(QStringLiteral("character_profiles"), characterProfiles);
    root.insert(QStringLiteral("character_aliases"), charalias::toJson(characterAliases));
    root.insert(QStringLiteral("self_talk_voice_precache_enabled"), selfTalkVoicePrecacheEnabled);
    root.insert(QStringLiteral("click_sound_volume"), clickSoundVolume);
    root.insert(QStringLiteral("click_show_self_talk"), clickShowSelfTalk);
    root.insert(QStringLiteral("self_talk_enabled"), selfTalkEnabled);
    QJsonArray texts;
    for (const QString &line : selfTalkTexts)
        texts.append(line);
    root.insert(QStringLiteral("self_talk_texts"), texts);
    root.insert(QStringLiteral("self_talk_duration_seconds"), selfTalkDurationSeconds);
    root.insert(QStringLiteral("self_talk_min_interval"), selfTalkMinInterval);
    root.insert(QStringLiteral("self_talk_max_interval"), selfTalkMaxInterval);
    root.insert(QStringLiteral("facing"), facing);
    root.insert(QStringLiteral("no_move"), noMove);
    root.insert(QStringLiteral("drag_physics"), dragPhysics);
    root.insert(QStringLiteral("throw_strength"), throwStrength);
    root.insert(QStringLiteral("playback_speed"), playbackSpeed);
    root.insert(QStringLiteral("animation_gap_seconds"), animationGapSeconds);
    root.insert(QStringLiteral("idle_low_fps_enabled"), idleLowFpsEnabled);
    root.insert(QStringLiteral("idle_low_fps_threshold"), idleLowFpsThreshold);
    root.insert(QStringLiteral("media_prewarm"), mediaPrewarm);
    root.insert(QStringLiteral("first_frame_cache_max_mb"), firstFrameCacheMaxMb);
    root.insert(QStringLiteral("predict_prewarm_lead_ms"), predictPrewarmLeadMs);
    root.insert(QStringLiteral("ffmpeg_recycle_minutes"), ffmpegRecycleMinutes);
    root.insert(QStringLiteral("experimental_shared_decode"), experimentalSharedDecode);
    root.insert(QStringLiteral("scale"), scale);
    root.insert(QStringLiteral("lock_position"), lockPosition);
    root.insert(QStringLiteral("shift_drag"), shiftDrag);
    root.insert(QStringLiteral("drop_gravity"), dropGravity);
    root.insert(QStringLiteral("slingshot_enabled"), slingshotEnabled);
    // 聊天与 DSH 连接面：嵌套形状与旧 Python `config.json` 的 chat.dsh 一致，
    // 便于最后切换时直接导入（无本地 provider 字段）。
    QJsonObject dsh;
    dsh.insert(QStringLiteral("enabled"), dshEnabled);
    dsh.insert(QStringLiteral("base_url"), dshBaseUrl);
    // M4-T77：连接口令只存系统钥匙串（secret::dshTokenRef），不落 cpp-config.json。
    dsh.insert(QStringLiteral("entry"), dshEntry);
    QJsonObject chat;
    chat.insert(QStringLiteral("enabled"), chatEnabled);
    chat.insert(QStringLiteral("dsh"), dsh);
    root.insert(QStringLiteral("chat"), chat);
    root.insert(QStringLiteral("file_interpret"),
                QJsonObject{{QStringLiteral("enabled"), fileInterpretEnabled},
                            {QStringLiteral("progress_interval_seconds"),
                             fileInterpretProgressInterval}});
    root.insert(QStringLiteral("chat_reply_voice_enabled"), chatReplyVoiceEnabled);
    root.insert(QStringLiteral("chat_always_on_top"), chatAlwaysOnTop);
    root.insert(QStringLiteral("chat_follow_pet"), chatFollowPet);
    root.insert(QStringLiteral("self_talk_bubble_style"),
                bubblestyle::cleanStyle(selfTalkBubbleStyle));
    root.insert(QStringLiteral("pnpm_bin"), pnpmBin);
    root.insert(QStringLiteral("voice_input_max_seconds"),
                qBound(10, voiceInputMaxSeconds, 240));
    root.insert(QStringLiteral("screen_name"), screenName.isEmpty() ? QJsonValue() : QJsonValue(screenName));
    root.insert(QStringLiteral("rx"), rx < 0 ? QJsonValue() : QJsonValue(rx));
    root.insert(QStringLiteral("ry"), ry < 0 ? QJsonValue() : QJsonValue(ry));
    const QJsonObject collisionObj = collision::toJson(collision);
    for (auto it = collisionObj.constBegin(); it != collisionObj.constEnd(); ++it)
        root.insert(it.key(), it.value());
    root.insert(QStringLiteral("stream_capture_mode"), streamCaptureMode);
    // 对话窗背景（M4-T32）：宽屏现代窗那套，键沿用旧版肥鱼版 DeepSeek 的 modern_* 前缀。
    root.insert(QStringLiteral("modern_chat_background"), chatBackground);
    root.insert(QStringLiteral("modern_chat_background_opacity"), chatBackgroundOpacity);
    root.insert(QStringLiteral("modern_chat_background_fill"), chatBackgroundFill);
    root.insert(QStringLiteral("modern_chat_card_opacity"), chatCardOpacity);
    // 经典小手机窗自己那套（M4-T88，旧版同名顶层键；两种窗口各存各的）。
    root.insert(QStringLiteral("chat_background"), classicChatBackground);
    root.insert(QStringLiteral("chat_background_opacity"), classicChatBackgroundOpacity);
    root.insert(QStringLiteral("chat_background_fill"), classicChatBackgroundFill);
    root.insert(QStringLiteral("chat_ui_style"), chatUiStyle);
    root.insert(QStringLiteral("chat_bg_crops"), chatbg::cropsToJson(chatBgCrops));
    root.insert(QStringLiteral("chat_reply_voice_volume"), chatReplyVoiceVolume);
    root.insert(QStringLiteral("voice_chime_voice"), edgeTtsVoice);
    root.insert(QStringLiteral("voice_chime_rate"), edgeTtsRate);
    root.insert(QStringLiteral("voice_chime_pitch"), edgeTtsPitch);
    root.insert(QStringLiteral("hotkey_look_screen"), hotkeyLookScreen);
    root.insert(QStringLiteral("hotkey_screen_capture"), hotkeyScreenCapture);
    root.insert(QStringLiteral("hotkey_voice_record"), hotkeyVoiceRecord);
    root.insert(QStringLiteral("hotkey_voice_send"), hotkeyVoiceSend);
    root.insert(QStringLiteral("hotkey_voice_capture"), hotkeyVoiceCapture);
    // 主动播报（M3c-1）：键名与旧 Python config.json 一致。
    root.insert(QStringLiteral("voice_chime_enabled"), chimeEnabled);
    root.insert(QStringLiteral("voice_chime_schedule"), chimeSchedule);
    root.insert(QStringLiteral("voice_chime_custom_times"), chimeCustomTimes);
    root.insert(QStringLiteral("voice_chime_volume"), chimeVolume);
    root.insert(QStringLiteral("voice_chime_show_bubble"), chimeShowBubble);
    root.insert(QStringLiteral("voice_chime_show_quote"), chimeShowQuote);
    root.insert(QStringLiteral("voice_chime_custom_quotes_zh"), chimeCustomQuotesZh);
    root.insert(QStringLiteral("voice_chime_custom_quotes_en"), chimeCustomQuotesEn);
    root.insert(QStringLiteral("festival_reminder_enabled"), festivalReminderEnabled);
    root.insert(QStringLiteral("festival_reminder_cn"), festivalReminderCn);
    root.insert(QStringLiteral("festival_reminder_solar_terms"), festivalReminderSolarTerms);
    root.insert(QStringLiteral("festival_reminder_west"), festivalReminderWest);
    root.insert(QStringLiteral("festival_reminder_mode"), festivalReminderMode);
    root.insert(QStringLiteral("festival_reminder_count"), festivalReminderCount);
    root.insert(QStringLiteral("festival_reminder_times"), festivalReminderTimes);
    root.insert(QStringLiteral("festival_reminder_show_quote"), festivalReminderShowQuote);
    root.insert(QStringLiteral("festival_reminder_speak"), festivalReminderSpeak);
    root.insert(QStringLiteral("festival_reminder_animation"), festivalReminderAnimation);
    root.insert(QStringLiteral("festival_birthday"), festivalBirthday);
    root.insert(QStringLiteral("festival_custom_quotes_cn"), festivalCustomQuotesCn);
    root.insert(QStringLiteral("festival_custom_quotes_west"), festivalCustomQuotesWest);
    root.insert(QStringLiteral("divination_enabled"), divinationEnabled);
    root.insert(QStringLiteral("divination_speak"), divinationSpeak);
    root.insert(QStringLiteral("divination_hint"), divinationHint);
    root.insert(QStringLiteral("divination_state"), divinationState);
    // 截图翻译（M4-T20）：与旧 Python config.json 的 `translation.providers` 同形
    // （密钥不进配置，只存系统钥匙串——见 platform/SecretStore.h）。
    {
        QJsonArray providersArr;
        for (const TranslationProvider &provider : translationProviders) {
            QJsonObject item;
            item.insert(QStringLiteral("id"), provider.id);
            item.insert(QStringLiteral("type"), provider.type);
            item.insert(provider.type == QLatin1String("aliyun")
                            ? QStringLiteral("access_key_id")
                            : QStringLiteral("appid"),
                        provider.cred);
            providersArr.append(item);
        }
        QJsonObject translation;
        translation.insert(QStringLiteral("providers"), providersArr);
        root.insert(QStringLiteral("translation"), translation);
    }
    // 右键菜单布局与外观（M4-T21，旧版同名键：layout 空 = 无覆写 → JSON null）。
    root.insert(QStringLiteral("context_menu_layout"),
                menuLayout.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(menuLayout));
    root.insert(QStringLiteral("context_menu_appearance"), menuAppearance.toJson());
    // 表达风格 + Agent 联动（M4-T22，旧版同名顶层键；agent_link 只存清洗后的块）。
    root.insert(QStringLiteral("dialogue_mode"), dialogueMode);
    root.insert(QStringLiteral("dialogue_phrases"), dialoguePhrases);
    root.insert(QStringLiteral("dialogue_last_scope"), dialogueLastScope);
    root.insert(QStringLiteral("agent_link"), agentLink);
    root.insert(QStringLiteral("feature_activation"), featureActivation);
    root.insert(QStringLiteral("network_info_menu_enabled"), networkInfoMenuEnabled);
    return root;
}

static int intOr(const QJsonValue &value, int fallback) {
    if (value.isDouble()) {
        const double d = value.toDouble();
        if (d >= -1000000.0 && d <= 1000000.0)
            return static_cast<int>(d);
    }
    return fallback;
}

static double doubleOr(const QJsonValue &value, double fallback) {
    return value.isDouble() ? value.toDouble() : fallback;
}

namespace {

bool isTranslationProviderType(const QString &type) {
    return type == QLatin1String("baidu") || type == QLatin1String("baidu_llm")
           || type == QLatin1String("aliyun");
}

QString translationCredField(const QString &type) {
    return type == QLatin1String("aliyun") ? QStringLiteral("access_key_id")
                                           : QStringLiteral("appid");
}

QString cleanTranslationCred(const QString &type, const QString &raw) {
    const int limit = type == QLatin1String("aliyun") ? 128 : 64;
    return raw.trimmed().left(limit);
}

QString freshTranslationId(const QString &kind, const QSet<QString> &taken) {
    if (!taken.contains(kind))
        return kind;
    int index = 2;
    while (taken.contains(QStringLiteral("%1-%2").arg(kind).arg(index)))
        ++index;
    return QStringLiteral("%1-%2").arg(kind).arg(index);
}

/// 旧版 `translation` 域归一（M4-T20，移植自 `config._translation_providers_from`）：
/// 三种历史形状就地迁移（D93 字典列表 / D92 字符串列表 + 顶层编号 / D15 provider+fallback），
/// 顺序原样保留（顺序 = 优先级）；未知类型丢弃、id 撞车重新编号；出厂默认的
/// 「百度 + 阿里云各一条空账号」旧形状读入即丢。
QList<TranslationProvider> parseTranslationProviders(const QJsonValue &value) {
    const QJsonObject data = value.toObject();
    if (data.isEmpty())
        return {};
    QJsonArray rawItems;
    const QJsonValue providersValue = data.value(QStringLiteral("providers"));
    if (providersValue.isArray()) {
        rawItems = providersValue.toArray();
    } else if (data.contains(QStringLiteral("provider"))
               || data.contains(QStringLiteral("fallback"))
               || data.contains(QStringLiteral("baidu_appid"))
               || data.contains(QStringLiteral("aliyun_access_key_id"))) {
        const QString primary = data.value(QStringLiteral("provider"))
                                        .toString()
                                        .trimmed()
                                        .toLower()
                                    == QLatin1String("aliyun")
                                    ? QStringLiteral("aliyun")
                                    : QStringLiteral("baidu");
        const QString other = primary == QLatin1String("aliyun")
                                  ? QStringLiteral("baidu")
                                  : QStringLiteral("aliyun");
        rawItems.append(primary);
        if (data.value(QStringLiteral("fallback")).toBool(true))
            rawItems.append(other);
    } else {
        return {};
    }

    QList<TranslationProvider> entries;
    QSet<QString> taken;
    for (const QJsonValue &itemValue : rawItems) {
        TranslationProvider entry;
        if (itemValue.isObject()) {
            const QJsonObject item = itemValue.toObject();
            entry.type = item.value(QStringLiteral("type")).toString().trimmed().toLower();
            if (!isTranslationProviderType(entry.type))
                continue;
            const QString rawId = item.value(QStringLiteral("id")).toString().trimmed().toLower();
            QString safe;
            for (const QChar ch : rawId) {
                if (ch.isLetterOrNumber() || ch == QLatin1Char('-') || ch == QLatin1Char('_'))
                    safe.append(ch);
            }
            entry.id = safe.left(32);
            if (entry.id.isEmpty() || taken.contains(entry.id))
                entry.id = freshTranslationId(entry.type, taken);
            entry.cred = cleanTranslationCred(
                entry.type, item.value(translationCredField(entry.type)).toString());
        } else if (itemValue.isString()) {
            entry.type = itemValue.toString().trimmed().toLower();
            if (!isTranslationProviderType(entry.type))
                continue;
            entry.id = entry.type;
            const QString legacyKey =
                entry.type == QLatin1String("baidu")
                    ? QStringLiteral("baidu_appid")
                    : (entry.type == QLatin1String("aliyun")
                           ? QStringLiteral("aliyun_access_key_id")
                           : QString());
            entry.cred = legacyKey.isEmpty()
                             ? QString()
                             : cleanTranslationCred(
                                   entry.type, data.value(legacyKey).toString());
        } else {
            continue;
        }
        taken.insert(entry.id);
        entries.append(entry);
    }
    if (entries.size() == 2
        && entries.at(0).id == QLatin1String("baidu")
        && entries.at(0).type == QLatin1String("baidu") && entries.at(0).cred.isEmpty()
        && entries.at(1).id == QLatin1String("aliyun")
        && entries.at(1).type == QLatin1String("aliyun") && entries.at(1).cred.isEmpty()) {
        return {};
    }
    return entries;
}

}  // namespace

Config Config::fromJson(const QJsonObject &obj) {
    Config cfg = Config::defaults();

    const QJsonValue character = obj.value(QStringLiteral("character"));
    if (character.isString() && !character.toString().trimmed().isEmpty())
        cfg.character = character.toString().trimmed();

    const QJsonValue windowValue = obj.value(QStringLiteral("window"));
    if (windowValue.isObject()) {
        const QJsonObject window = windowValue.toObject();
        cfg.windowPos = QPoint(
            intOr(window.value(QStringLiteral("x")), -1),
            intOr(window.value(QStringLiteral("y")), -1));
    }

    if (obj.value(QStringLiteral("mouse_through")).isBool())
        cfg.mouseThrough = obj.value(QStringLiteral("mouse_through")).toBool();
    else if (obj.value(QStringLiteral("click_through")).isBool())
        cfg.mouseThrough = obj.value(QStringLiteral("click_through")).toBool();  // 旧 C++ 配置兼容
    if (obj.value(QStringLiteral("click_sound_enabled")).isBool())
        cfg.clickSoundEnabled = obj.value(QStringLiteral("click_sound_enabled")).toBool();
    if (obj.value(QStringLiteral("click_sound_pack")).isObject()) {
        cfg.clickSoundPack =
            clicksound::packFromJson(obj.value(QStringLiteral("click_sound_pack")).toObject());
    } else if (obj.value(QStringLiteral("click_sound_path")).isString() &&
               !obj.value(QStringLiteral("click_sound_path")).toString().trimmed().isEmpty()) {
        // 旧版音效包之前的 click_sound_path：迁移为自定义单文件音源。
        clicksound::ClickSoundPack legacy;
        legacy.kind = QStringLiteral("file");
        legacy.id = QStringLiteral("custom");
        legacy.path = obj.value(QStringLiteral("click_sound_path")).toString().trimmed();
        cfg.clickSoundPack = clicksound::cleanPack(legacy);
    }
        cfg.menuEasterEggEnabled =
            obj.value(QStringLiteral("menu_easter_egg_enabled")).toBool(true);
        cfg.menuEasterEggImageDir =
            obj.value(QStringLiteral("menu_easter_egg_image_dir"))
                .toString()
                .trimmed()
                .left(500);
        if (cfg.menuEasterEggImageDir.isEmpty())
            cfg.menuEasterEggImageDir = QStringLiteral("assets/big_blue_fat_fish");
        cfg.menuEasterEggTitle =
            obj.value(QStringLiteral("menu_easter_egg_title")).toString().trimmed().left(40);
        if (cfg.menuEasterEggTitle.isEmpty())
            cfg.menuEasterEggTitle = QStringLiteral("厉害了我的鲸");
        cfg.menuEasterEggHint =
            obj.value(QStringLiteral("menu_easter_egg_hint")).toString().trimmed().left(20);
        if (cfg.menuEasterEggHint.isEmpty())
            cfg.menuEasterEggHint = QStringLiteral("请点击");
        cfg.menuEasterEggAvatar = obj.value(QStringLiteral("menu_easter_egg_avatar"))
                                      .toString()
                                      .trimmed()
                                      .left(500);
        if (cfg.menuEasterEggAvatar.isEmpty())
            cfg.menuEasterEggAvatar =
                QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg");
        cfg.animMenuStayOpen =
            obj.value(QStringLiteral("anim_menu_stay_open")).toBool(false);
        cfg.autoUpdateEnabled = obj.value(QStringLiteral("auto_update_enabled")).toBool(false);
        cfg.runElevated = obj.value(QStringLiteral("run_elevated")).toBool(false);
        cfg.autostartWanted = obj.value(QStringLiteral("autostart_wanted")).toBool(false);
        cfg.onTop = obj.value(QStringLiteral("on_top")).toBool(true);
        cfg.autoHideFullscreen =
            obj.value(QStringLiteral("auto_hide_fullscreen")).toBool(true);
        cfg.fullscreenPassthrough =
            obj.value(QStringLiteral("fullscreen_passthrough")).toBool(false);
        cfg.showDockIcon = obj.value(QStringLiteral("show_dock_icon")).toBool(true);
        // 无 pet_active 键 = 升级自旧版「启动即出宠」，不打断既有 C++ 用户。
        cfg.petActive = obj.contains(QStringLiteral("pet_active"))
                            ? obj.value(QStringLiteral("pet_active")).toBool(false)
                            : true;
        cfg.hideFromCapture =
            obj.value(QStringLiteral("hide_from_capture")).toBool(false);
        cfg.allowCrossScreen =
            obj.value(QStringLiteral("allow_cross_screen")).toBool(false);
        cfg.systemNotificationsEnabled =
            obj.value(QStringLiteral("system_notifications_enabled")).toBool(true);
        cfg.edgeProbeEnabled = obj.value(QStringLiteral("edge_probe_enabled")).toBool(false);
        cfg.selfTalkImageDir =
            obj.value(QStringLiteral("self_talk_image_dir")).toString().trimmed().left(500);
        cfg.selfTalkImageChance =
            qBound(0, obj.value(QStringLiteral("self_talk_image_chance")).toInt(30), 100);
        cfg.selfTalkImageScale =
            qBound(50, obj.value(QStringLiteral("self_talk_image_scale")).toInt(100), 300);
        cfg.bubbleTextScale =
            qBound(50, obj.value(QStringLiteral("bubble_text_scale")).toInt(100), 300);
        cfg.petOpacity = qBound(10, obj.value(QStringLiteral("pet_opacity")).toInt(100), 100);
        cfg.selfTalkSpeakEnabled =
            obj.value(QStringLiteral("self_talk_speak_enabled")).toBool(false);
        cfg.characterProfiles =
            clicktalk::cleanProfiles(obj.value(QStringLiteral("character_profiles")).toObject());
        cfg.characterAliases =
            charalias::cleanAliases(obj.value(QStringLiteral("character_aliases")));
        cfg.selfTalkVoicePrecacheEnabled =
            obj.value(QStringLiteral("self_talk_voice_precache_enabled")).toBool(false);
    cfg.clickSoundVolume = qBound(0, intOr(obj.value(QStringLiteral("click_sound_volume")), 70), 100);
    if (obj.value(QStringLiteral("click_show_self_talk")).isBool())
        cfg.clickShowSelfTalk = obj.value(QStringLiteral("click_show_self_talk")).toBool();
    if (obj.value(QStringLiteral("self_talk_enabled")).isBool())
        cfg.selfTalkEnabled = obj.value(QStringLiteral("self_talk_enabled")).toBool();

    const QJsonValue textsValue = obj.value(QStringLiteral("self_talk_texts"));
    if (textsValue.isArray()) {
        QStringList texts;
        for (const QJsonValue &v : textsValue.toArray()) {
            if (v.isString()) {
                const QString line = v.toString().trimmed();
                if (!line.isEmpty())
                    texts.append(line);
            }
        }
        if (!texts.isEmpty())
            cfg.selfTalkTexts = texts;
    }
    if (obj.value(QStringLiteral("self_talk_duration_seconds")).isDouble()) {
        const double d = obj.value(QStringLiteral("self_talk_duration_seconds")).toDouble();
        if (d >= 1.0 && d <= 300.0)
            cfg.selfTalkDurationSeconds = d;
        else
            cfg.selfTalkDurationSeconds = qBound(1.0, d, 300.0);
    }

    // 自动自言自语节奏：各夹 5–3600 秒，max 不得小于 min（脏值取默认再比较）。
    auto intervalOr = [&obj](const QString &key, double fallback) {
        const QJsonValue v = obj.value(key);
        if (!v.isDouble())
            return fallback;
        const double d = v.toDouble();
        if (v.isDouble() && (qIsNaN(d) || qIsInf(d)))
            return fallback;
        return qBound(5.0, d, 3600.0);
    };
    cfg.selfTalkMinInterval = intervalOr(QStringLiteral("self_talk_min_interval"), 20.0);
    cfg.selfTalkMaxInterval = intervalOr(QStringLiteral("self_talk_max_interval"), 60.0);
    if (cfg.selfTalkMaxInterval < cfg.selfTalkMinInterval)
        cfg.selfTalkMaxInterval = cfg.selfTalkMinInterval;

    if (obj.value(QStringLiteral("no_move")).isBool())
        cfg.noMove = obj.value(QStringLiteral("no_move")).toBool();
    if (obj.value(QStringLiteral("drag_physics")).isBool())
        cfg.dragPhysics = obj.value(QStringLiteral("drag_physics")).toBool();
    // 动画速率 / 显示大小 / 拖拽输入开关（M4-T23，旧版键同名）。
    auto finiteDoubleOr = [&obj](const QString &key, double fallback, double lo,
                                 double hi) {
        const QJsonValue v = obj.value(key);
        if (!v.isDouble())
            return fallback;
        const double d = v.toDouble();
        if (qIsNaN(d) || qIsInf(d))
            return fallback;
        return qBound(lo, d, hi);
    };
    cfg.playbackSpeed =
        finiteDoubleOr(QStringLiteral("playback_speed"), 1.0, 0.1, 8.0);
    cfg.animationGapSeconds =
        finiteDoubleOr(QStringLiteral("animation_gap_seconds"), 0.0, 0.0, 3600.0);
    if (obj.value(QStringLiteral("idle_low_fps_enabled")).isBool())
        cfg.idleLowFpsEnabled = obj.value(QStringLiteral("idle_low_fps_enabled")).toBool();
    cfg.idleLowFpsThreshold =
        finiteDoubleOr(QStringLiteral("idle_low_fps_threshold"), 30.0, 1.0, 3600.0);
    {
        const QString prewarm = obj.value(QStringLiteral("media_prewarm")).toString().trimmed().toLower();
        cfg.mediaPrewarm = (prewarm == QLatin1String("full") || prewarm == QLatin1String("minimal"))
                               ? prewarm
                               : QStringLiteral("balanced");
    }
    const int ffb = static_cast<int>(finiteDoubleOr(
        QStringLiteral("first_frame_cache_max_mb"), 8.0, 4.0, 64.0));
    cfg.firstFrameCacheMaxMb = ffb == 32 ? 8 : ffb;  // 旧默认 32 视为迁移哨兵值
    cfg.predictPrewarmLeadMs = static_cast<int>(finiteDoubleOr(
        QStringLiteral("predict_prewarm_lead_ms"), 350.0, 200.0, 600.0));
    const double recycle = finiteDoubleOr(
        QStringLiteral("ffmpeg_recycle_minutes"), 10.0, 0.0, 120.0);
    cfg.ffmpegRecycleMinutes = recycle <= 0.0 ? 0 : static_cast<int>(qMax(2.0, recycle));
    if (obj.value(QStringLiteral("experimental_shared_decode")).isBool())
        cfg.experimentalSharedDecode =
            obj.value(QStringLiteral("experimental_shared_decode")).toBool();
    cfg.scale = finiteDoubleOr(QStringLiteral("scale"), 0.72, 0.1, 4.0);
    if (obj.value(QStringLiteral("lock_position")).isBool())
        cfg.lockPosition = obj.value(QStringLiteral("lock_position")).toBool();
    if (obj.value(QStringLiteral("shift_drag")).isBool())
        cfg.shiftDrag = obj.value(QStringLiteral("shift_drag")).toBool();
    if (obj.value(QStringLiteral("drop_gravity")).isBool())
        cfg.dropGravity = obj.value(QStringLiteral("drop_gravity")).toBool();
    if (obj.value(QStringLiteral("slingshot_enabled")).isBool())
        cfg.slingshotEnabled = obj.value(QStringLiteral("slingshot_enabled")).toBool();

    const QJsonValue facing = obj.value(QStringLiteral("facing"));
    if (facing.isString() && facing.toString().trimmed().toLower() == QLatin1String("right"))
        cfg.facing = QStringLiteral("right");
    else
        cfg.facing = QStringLiteral("left");

    const QJsonValue strength = obj.value(QStringLiteral("throw_strength"));
    if (strength.isString()) {
        const QString s = strength.toString().trimmed().toLower();
        if (s == QLatin1String("gentle") || s == QLatin1String("standard") ||
            s == QLatin1String("strong") || s == QLatin1String("crazy"))
            cfg.throwStrength = s;
    }

    // 聊天与 DSH 连接面：缺字段取默认、类型不对忽略、地址/入口归一化（D78 旧端口迁移）。
    const QJsonValue chatValue = obj.value(QStringLiteral("chat"));
    if (chatValue.isObject()) {
        const QJsonObject chat = chatValue.toObject();
        if (chat.value(QStringLiteral("enabled")).isBool())
            cfg.chatEnabled = chat.value(QStringLiteral("enabled")).toBool();
        const QJsonValue dshValue = chat.value(QStringLiteral("dsh"));
        if (dshValue.isObject()) {
            const QJsonObject dsh = dshValue.toObject();
            if (dsh.value(QStringLiteral("enabled")).isBool())
                cfg.dshEnabled = dsh.value(QStringLiteral("enabled")).toBool();
            if (dsh.value(QStringLiteral("base_url")).isString())
                cfg.dshBaseUrl = dsh::normalizeBaseUrl(
                    dsh.value(QStringLiteral("base_url")).toString());
            if (dsh.value(QStringLiteral("token")).isString())
                cfg.dshToken = dsh.value(QStringLiteral("token")).toString().trimmed();
            if (dsh.value(QStringLiteral("entry")).isString())
                cfg.dshEntry = dsh::normalizeEntry(dsh.value(QStringLiteral("entry")).toString());
        }
    }
    const QJsonValue interpretValue = obj.value(QStringLiteral("file_interpret"));
    if (interpretValue.isObject()) {
        const QJsonObject interpretObj = interpretValue.toObject();
        const QJsonValue enabled = interpretObj.value(QStringLiteral("enabled"));
        if (enabled.isBool())
            cfg.fileInterpretEnabled = enabled.toBool();
        const QJsonValue interval = interpretObj.value(QStringLiteral("progress_interval_seconds"));
        if (interval.isDouble()) {
            const double value = interval.toDouble();
            cfg.fileInterpretProgressInterval =
                (value >= 5.0 && value <= 120.0) ? value : 15.0;
        }
    }
    {
        // 对话窗背景（M4-T32 / M4-T88）：modern_chat_background* 归宽屏现代窗，
        // chat_background* 归经典小手机窗——两种窗口风格各存一套、互不回退（旧版
        // 口径）；设置页的背景控件跟随所选风格编辑对应的那套。清洗规则见
        // core/ChatBackground.h。
        cfg.chatBackground =
            obj.value(QStringLiteral("modern_chat_background")).toString().trimmed().left(1000);
        cfg.chatBackgroundOpacity = chatbg::clampOpacity(
            intOr(obj.value(QStringLiteral("modern_chat_background_opacity")), 100));
        cfg.chatBackgroundFill =
            chatbg::normalizeFill(obj.value(QStringLiteral("modern_chat_background_fill")).toString());
        cfg.classicChatBackground =
            obj.value(QStringLiteral("chat_background")).toString().trimmed().left(1000);
        cfg.classicChatBackgroundOpacity = chatbg::clampOpacity(
            intOr(obj.value(QStringLiteral("chat_background_opacity")), 100));
        cfg.classicChatBackgroundFill =
            chatbg::normalizeFill(obj.value(QStringLiteral("chat_background_fill")).toString());
        cfg.chatCardOpacity = chatbg::clampCardOpacity(
            intOr(obj.value(QStringLiteral("modern_chat_card_opacity")), 84));
        const QString uiStyle = obj.value(QStringLiteral("chat_ui_style")).toString().trimmed();
        cfg.chatUiStyle = (uiStyle == QLatin1String("classic"))
                              ? QStringLiteral("classic")
                              : QStringLiteral("modern");
        cfg.chatBgCrops = chatbg::cleanCrops(obj.value(QStringLiteral("chat_bg_crops")).toObject());
    }
    if (obj.value(QStringLiteral("chat_reply_voice_enabled")).isBool())
        cfg.chatReplyVoiceEnabled = obj.value(QStringLiteral("chat_reply_voice_enabled")).toBool();
    if (obj.value(QStringLiteral("chat_always_on_top")).isBool())
        cfg.chatAlwaysOnTop = obj.value(QStringLiteral("chat_always_on_top")).toBool();
    if (obj.value(QStringLiteral("chat_follow_pet")).isBool())
        cfg.chatFollowPet = obj.value(QStringLiteral("chat_follow_pet")).toBool();
    cfg.selfTalkBubbleStyle =
        bubblestyle::cleanStyle(obj.value(QStringLiteral("self_talk_bubble_style")).toString());
    cfg.pnpmBin = obj.value(QStringLiteral("pnpm_bin")).toString().trimmed();
    cfg.voiceInputMaxSeconds =
        qBound(10, intOr(obj.value(QStringLiteral("voice_input_max_seconds")), 60), 240);
    cfg.screenName = obj.value(QStringLiteral("screen_name")).toString().trimmed();
    const QJsonValue rawRx = obj.value(QStringLiteral("rx"));
    const QJsonValue rawRy = obj.value(QStringLiteral("ry"));
    cfg.rx = (rawRx.isDouble() && rawRx.toDouble() >= 0.0) ? rawRx.toDouble() : -1.0;
    cfg.ry = (rawRy.isDouble() && rawRy.toDouble() >= 0.0) ? rawRy.toDouble() : -1.0;
    cfg.collision = collision::fromJson(obj);
    if (obj.value(QStringLiteral("stream_capture_mode")).isBool())
        cfg.streamCaptureMode = obj.value(QStringLiteral("stream_capture_mode")).toBool();
    cfg.chatReplyVoiceVolume =
        qBound(0, intOr(obj.value(QStringLiteral("chat_reply_voice_volume")), 100), 100);
    {
        const QJsonValue voice = obj.value(QStringLiteral("voice_chime_voice"));
        if (voice.isString()) {
            const QString text = voice.toString().trimmed();
            if (!text.isEmpty())
                cfg.edgeTtsVoice = text.left(64);
        }
        cfg.edgeTtsRate = qBound(-100, intOr(obj.value(QStringLiteral("voice_chime_rate")), 0), 100);
        cfg.edgeTtsPitch = qBound(-50, intOr(obj.value(QStringLiteral("voice_chime_pitch")), 0), 50);
    }
    auto hotkeyOr = [&obj](const QString &key) {
        const QJsonValue v = obj.value(key);
        return v.isString() ? hotkey::normalize(v.toString()) : QString();
    };
    cfg.hotkeyLookScreen = hotkeyOr(QStringLiteral("hotkey_look_screen"));
    cfg.hotkeyScreenCapture = hotkeyOr(QStringLiteral("hotkey_screen_capture"));
    cfg.hotkeyVoiceRecord = hotkeyOr(QStringLiteral("hotkey_voice_record"));
    cfg.hotkeyVoiceSend = hotkeyOr(QStringLiteral("hotkey_voice_send"));
    cfg.hotkeyVoiceCapture = hotkeyOr(QStringLiteral("hotkey_voice_capture"));
    // 主动播报（M3c-1）：缺字段取默认、类型不对忽略、数值越界夹取。
    auto boolOr = [&obj](const QString &key, bool fallback) {
        const QJsonValue v = obj.value(key);
        return v.isBool() ? v.toBool() : fallback;
    };
    auto stringOr = [&obj](const QString &key, const QString &fallback) {
        const QJsonValue v = obj.value(key);
        return v.isString() ? v.toString() : fallback;
    };
    cfg.todoReminderEnabled = boolOr(QStringLiteral("todo_reminder_enabled"), true);
    cfg.todoReminderLeadMinutes =
        qBound(0, intOr(obj.value(QStringLiteral("todo_reminder_lead_minutes")), 5), 60);
    cfg.todoReminderSpeak = boolOr(QStringLiteral("todo_reminder_speak"), false);
    cfg.quietMinutesDefault = normalizeQuietMinutes(
        double(intOr(obj.value(QStringLiteral("quiet_minutes_default")), 30)));
    cfg.memSkipForeground = boolOr(QStringLiteral("mem_skip_foreground"), true);
    cfg.memMinSizeMb = normalizeMinSizeMb(
        doubleOr(obj.value(QStringLiteral("mem_min_size_mb")), kMemoryTrimDefaultMinSizeMb));
    cfg.weatherEnabled = boolOr(QStringLiteral("weather_enabled"), true);
    cfg.weatherCity = stringOr(QStringLiteral("weather_city"), QString()).trimmed().left(weather::kMaxCityName);
    {
        const QJsonArray cityArr =
            obj.value(QStringLiteral("weather_city_list")).toArray();
        QStringList cities;
        for (const QJsonValue &city : cityArr)
            cities.append(city.toString());
        cfg.weatherCityList = weather::normalizeCityList(cities);
        QMap<QString, QString> codes;
        const QJsonObject codesObj =
            obj.value(QStringLiteral("weather_city_codes")).toObject();
        for (auto it = codesObj.constBegin(); it != codesObj.constEnd(); ++it)
            codes.insert(it.key(), it.value().toString());
        cfg.weatherCityCodes = weather::normalizeCityCodes(codes);
        // 当前城市为空退回列表首项（旧版 current_city 口径）。
        if (cfg.weatherCity.isEmpty() && !cfg.weatherCityList.isEmpty())
            cfg.weatherCity = cfg.weatherCityList.first();
    }
    cfg.chimeEnabled = boolOr(QStringLiteral("voice_chime_enabled"), false);
    cfg.chimeSchedule = stringOr(QStringLiteral("voice_chime_schedule"), QStringLiteral("hourly")).trimmed();
    cfg.chimeCustomTimes = stringOr(QStringLiteral("voice_chime_custom_times"), QString());
    cfg.chimeVolume = qBound(0, intOr(obj.value(QStringLiteral("voice_chime_volume")), 80), 100);
    cfg.chimeShowBubble = boolOr(QStringLiteral("voice_chime_show_bubble"), true);
    cfg.chimeShowQuote = boolOr(QStringLiteral("voice_chime_show_quote"), true);
    cfg.chimeCustomQuotesZh = stringOr(QStringLiteral("voice_chime_custom_quotes_zh"), QString());
    cfg.chimeCustomQuotesEn = stringOr(QStringLiteral("voice_chime_custom_quotes_en"), QString());
    cfg.festivalReminderEnabled = boolOr(QStringLiteral("festival_reminder_enabled"), false);
    cfg.festivalReminderCn = boolOr(QStringLiteral("festival_reminder_cn"), true);
    cfg.festivalReminderSolarTerms = boolOr(QStringLiteral("festival_reminder_solar_terms"), true);
    cfg.festivalReminderWest = boolOr(QStringLiteral("festival_reminder_west"), true);
    cfg.festivalReminderMode = stringOr(QStringLiteral("festival_reminder_mode"), QStringLiteral("times")).trimmed();
    cfg.festivalReminderCount = qBound(1, intOr(obj.value(QStringLiteral("festival_reminder_count")), 2), 6);
    cfg.festivalReminderTimes = stringOr(QStringLiteral("festival_reminder_times"), QStringLiteral("09:00"));
    cfg.festivalReminderShowQuote = boolOr(QStringLiteral("festival_reminder_show_quote"), true);
    cfg.festivalReminderSpeak = boolOr(QStringLiteral("festival_reminder_speak"), false);
    cfg.festivalReminderAnimation =
        boolOr(QStringLiteral("festival_reminder_animation"), true);
    cfg.festivalBirthday =
        cleanFestivalBirthday(stringOr(QStringLiteral("festival_birthday"), QString()));
    cfg.festivalCustomQuotesCn = stringOr(QStringLiteral("festival_custom_quotes_cn"), QString());
    cfg.festivalCustomQuotesWest = stringOr(QStringLiteral("festival_custom_quotes_west"), QString());
    cfg.divinationEnabled = boolOr(QStringLiteral("divination_enabled"), true);
    cfg.divinationSpeak = boolOr(QStringLiteral("divination_speak"), false);
    cfg.divinationHint = boolOr(QStringLiteral("divination_hint"), true);
    const QJsonValue divState = obj.value(QStringLiteral("divination_state"));
    if (divState.isObject())
        cfg.divinationState = divState.toObject();
    // 主动识屏（M4-T12d）：平铺键；白名单逐条 trim 去空。
    cfg.proactiveScreenEnabled = boolOr(QStringLiteral("proactive_screen_enabled"), false);
    cfg.proactiveScreenDryRun = boolOr(QStringLiteral("proactive_screen_dry_run"), false);
    cfg.proactiveScreenPreset =
        stringOr(QStringLiteral("proactive_screen_preset"), QStringLiteral("balanced"))
            .trimmed()
            .toLower();
    cfg.proactiveScreenAllowMouseThrough =
        boolOr(QStringLiteral("proactive_screen_allow_when_mouse_through"), true);
    const QJsonArray proactiveArr =
        obj.value(QStringLiteral("proactive_screen_whitelist")).toArray();
    for (const QJsonValue &rule : proactiveArr) {
        const QString trimmed = rule.toString().trimmed();
        if (!trimmed.isEmpty())
            cfg.proactiveScreenWhitelist.append(trimmed);
    }
    cfg.proactiveScreenDwellSeconds =
        qBound(15, intOr(obj.value(QStringLiteral("proactive_screen_dwell_seconds")), 45), 600);
    cfg.proactiveScreenRequireIdle =
        boolOr(QStringLiteral("proactive_screen_require_idle"), false);
    cfg.proactiveScreenMinIdleSeconds =
        qBound(0, intOr(obj.value(QStringLiteral("proactive_screen_min_idle_seconds")), 30), 3600);
    cfg.proactiveScreenCooldownMinutes =
        qBound(0.5, doubleOr(obj.value(QStringLiteral("proactive_screen_cooldown_minutes")), 5.0),
               120.0);
    cfg.proactiveScreenDailyCap =
        qBound(1, intOr(obj.value(QStringLiteral("proactive_screen_daily_cap")), 15), 9999);
    cfg.proactiveScreenMinRequestIntervalSeconds =
        qBound(30,
               intOr(obj.value(QStringLiteral("proactive_screen_min_request_interval_seconds")),
                     60),
               3600);
    cfg.proactiveScreenChangeThreshold =
        qBound(0, intOr(obj.value(QStringLiteral("proactive_screen_change_threshold")), 8), 32);
    cfg.proactiveScreenPreCue = boolOr(QStringLiteral("proactive_screen_pre_cue"), true);
    cfg.translationProviders =
        parseTranslationProviders(obj.value(QStringLiteral("translation")));
    cfg.menuLayout = menulayout::sanitizeOverride(
        obj.value(QStringLiteral("context_menu_layout")).toObject());
    cfg.menuAppearance =
        MenuAppearance::fromJson(obj.value(QStringLiteral("context_menu_appearance")));
    cfg.dialogueLastScope =
            obj.value(QStringLiteral("dialogue_last_scope")).toString(QStringLiteral("global"));
    cfg.dialogueMode =
        persona::cleanMode(obj.value(QStringLiteral("dialogue_mode")).toString());
    cfg.dialoguePhrases =
        persona::normalizeDialoguePhrases(obj.value(QStringLiteral("dialogue_phrases")));
    persona::migrateDialoguePhrases(cfg.dialoguePhrases);
    cfg.agentLink = agentlink::cleanAgentLink(obj.value(QStringLiteral("agent_link")));
    cfg.featureActivation = obj.value(QStringLiteral("feature_activation")).isObject()
                                ? obj.value(QStringLiteral("feature_activation")).toObject()
                                : QJsonObject();
    cfg.networkInfoMenuEnabled =
        obj.value(QStringLiteral("network_info_menu_enabled")).isBool()
            ? obj.value(QStringLiteral("network_info_menu_enabled")).toBool(true)
            : true;
    return cfg;
}

QJsonObject Config::proactiveScreenRaw() const {
    // 旧版 `proactive_screen` 嵌套 dict 语义的平铺键集合 → 同名 JSON dict
    QJsonObject raw;
    raw.insert(QStringLiteral("enabled"), proactiveScreenEnabled);
    raw.insert(QStringLiteral("dry_run"), proactiveScreenDryRun);
    raw.insert(QStringLiteral("preset"), proactiveScreenPreset);
    raw.insert(QStringLiteral("allow_when_mouse_through"), proactiveScreenAllowMouseThrough);
    QJsonArray whitelist;
    for (const QString &rule : proactiveScreenWhitelist)
        whitelist.append(rule);
    raw.insert(QStringLiteral("whitelist"), whitelist);
    raw.insert(QStringLiteral("dwell_seconds"), proactiveScreenDwellSeconds);
    raw.insert(QStringLiteral("require_idle"), proactiveScreenRequireIdle);
    raw.insert(QStringLiteral("min_idle_seconds"), proactiveScreenMinIdleSeconds);
    raw.insert(QStringLiteral("cooldown_minutes"), proactiveScreenCooldownMinutes);
    raw.insert(QStringLiteral("daily_cap"), proactiveScreenDailyCap);
    raw.insert(QStringLiteral("min_request_interval_seconds"),
               proactiveScreenMinRequestIntervalSeconds);
    raw.insert(QStringLiteral("change_threshold"), proactiveScreenChangeThreshold);
    raw.insert(QStringLiteral("pre_cue"), proactiveScreenPreCue);
    return raw;
}

Config::ChatBackgroundSet Config::chatWindowBackgroundFor(const QString &uiStyle) const {
    if (uiStyle == QLatin1String("classic")) {
        return {classicChatBackground, classicChatBackgroundOpacity, classicChatBackgroundFill};
    }
    return {chatBackground, chatBackgroundOpacity, chatBackgroundFill};
}

ConfigStore::ConfigStore(QString dataDir)
    : m_dataDir(std::move(dataDir)),
      m_filePath(QDir(m_dataDir).filePath(QStringLiteral("cpp-config.json"))) {}

bool ConfigStore::load() {
    m_config = Config::defaults();
    m_lastError.clear();

    // 口令水合（M4-T77）：优先读钥匙串（旧 Python 已把 dsh/token 迁进同一条目）；
    // 若配置里仍残留旧明文，则一次性迁入钥匙串，随后保存不再落明文。
    const auto hydrateDshToken = [this]() {
        const QString ref = secret::dshTokenRef();
        if (m_config.dshToken.isEmpty()) {
            m_config.dshToken = secret::readSecret(ref);
        } else if (!secret::writeSecret(ref, m_config.dshToken)) {
            qWarning().noquote() << "DSH 连接口令无法持久化到系统钥匙串，本次仅内存有效";
        }
    };
    QFile file(m_filePath);
    if (!file.exists()) {
        hydrateDshToken();
        return true;  // 首次启动：默认值
    }
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("无法打开配置文件 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        m_lastError = QStringLiteral("配置文件不是合法 JSON 对象 %1：%2")
                          .arg(m_filePath, parseError.errorString());
        return false;
    }
    m_config = Config::fromJson(doc.object());
    hydrateDshToken();
    return true;
}

bool ConfigStore::configFileExists() const {
    return QFileInfo::exists(m_filePath);
}

bool ConfigStore::importLegacyFrom(const QStringList &candidatePaths, QString *sourcePath,
                                   int *importedKeys, int *ignoredKeys) {
    m_lastError.clear();
    if (sourcePath != nullptr)
        sourcePath->clear();
    QStringList tried;
    for (const QString &path : candidatePaths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            tried.append(QStringLiteral("%1（%2）").arg(path, file.errorString()));
            continue;
        }
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            tried.append(
                QStringLiteral("%1（%2）").arg(path, parseError.errorString()));
            continue;
        }
        QJsonObject slotProfile;
        const QString slotPath = legacy::slotProfilePathForConfig(path);
        if (!slotPath.isEmpty()) {
            QFile slotFile(slotPath);
            if (slotFile.open(QIODevice::ReadOnly)) {
                QJsonParseError slotError{};
                const QJsonDocument slotDoc =
                    QJsonDocument::fromJson(slotFile.readAll(), &slotError);
                if (slotError.error == QJsonParseError::NoError && slotDoc.isObject())
                    slotProfile = slotDoc.object();
            }
        }
        m_config = legacy::importConfig(doc.object(), slotProfile, importedKeys, ignoredKeys);
        if (sourcePath != nullptr)
            *sourcePath = path;
        return true;
    }
    m_lastError = tried.isEmpty()
                      ? QStringLiteral("没有可用的旧版 config.json 候选")
                      : QStringLiteral("旧版配置候选均不可用：%1").arg(tried.join(QStringLiteral("；")));
    return false;
}

bool ConfigStore::save() const {
    m_lastError.clear();
    // 口令写入系统钥匙串（空值=清除）；写盘 JSON 不含明文。
    const QString ref = secret::dshTokenRef();
    if (!m_config.dshToken.isEmpty() && !secret::writeSecret(ref, m_config.dshToken))
        qWarning().noquote() << "DSH 连接口令无法持久化到系统钥匙串，本次仅内存有效";
    else if (m_config.dshToken.isEmpty())
        secret::removeSecret(ref);
    if (!QDir().mkpath(m_dataDir)) {
        m_lastError = QStringLiteral("无法创建数据目录 %1").arg(m_dataDir);
        return false;
    }
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        m_lastError = QStringLiteral("无法写入配置文件 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    file.write(QJsonDocument(m_config.toJson()).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        m_lastError = QStringLiteral("保存配置文件失败 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    return true;
}

}  // namespace pet
