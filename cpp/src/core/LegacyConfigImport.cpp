#include "core/LegacyConfigImport.h"
#include "platform/SecretStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace pet {
namespace legacy {

QString roamingBaseDir() {
    // 排障 / 测试覆盖入口：显式指定旧配置基目录。
    const QByteArray overrideDir = qgetenv("DSH_PET_LEGACY_CONFIG_DIR");
    if (!overrideDir.isEmpty())
        return QString::fromLocal8Bit(overrideDir);
#ifdef Q_OS_WIN
    // 旧 Python `_default_base`：win32 用 %APPDATA%（找不到环境变量回退主目录）。
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.trimmed().isEmpty())
        return appData;
#endif
    // 非 Windows：旧版用 ~/.config（Linux）或 ~/Library/Application Support（macOS）。
    const QString generic =
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return generic.isEmpty() ? QDir::homePath() : generic;
}

QStringList candidatePaths(const QString &baseDir) {
    QStringList paths;
    const QDir base(baseDir);
    if (!base.exists())
        return paths;

    // 1) fork 打包变体目录（whale-pet-standalone-<variant>，按目录名排序保证稳定）。
    const QFileInfoList forkDirs =
        base.entryInfoList(QStringList{QStringLiteral("whale-pet-standalone-*")},
                           QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &dir : forkDirs) {
        const QString candidate = QDir(dir.filePath()).filePath(QStringLiteral("config.json"));
        if (QFileInfo::exists(candidate))
            paths.append(candidate);
    }
    // 2) fork 源码运行共享目录（DSH 时期的活跃配置）。
    const QString shared =
        QDir(base).filePath(QStringLiteral("dsh-pet-standalone/config.json"));
    if (QFileInfo::exists(shared))
        paths.append(shared);
    // 3) 上游变体目录（兜底；其 chat.dsh 可能缺席、provider 键会被忽略）。
    const QString upstream =
        QDir(base).filePath(QStringLiteral("dsh-pet-standalone-webm-chat/config.json"));
    if (QFileInfo::exists(upstream))
        paths.append(upstream);
    return paths;
}

QStringList knownKeys() {
    return {
        QStringLiteral("character"),
        QStringLiteral("window"),
        QStringLiteral("mouse_through"),
        QStringLiteral("click_sound_enabled"),
        QStringLiteral("click_sound_volume"),
        QStringLiteral("click_sound_pack"),
        QStringLiteral("click_show_self_talk"),
        QStringLiteral("menu_easter_egg_enabled"),
        QStringLiteral("menu_easter_egg_image_dir"),
        QStringLiteral("menu_easter_egg_title"),
        QStringLiteral("menu_easter_egg_hint"),
        QStringLiteral("menu_easter_egg_avatar"),
        QStringLiteral("anim_menu_stay_open"),
        QStringLiteral("media_prewarm"),
        QStringLiteral("first_frame_cache_max_mb"),
        QStringLiteral("predict_prewarm_lead_ms"),
        QStringLiteral("ffmpeg_recycle_minutes"),
        QStringLiteral("experimental_shared_decode"),
        QStringLiteral("auto_update_enabled"),
        QStringLiteral("run_elevated"),
        QStringLiteral("autostart_wanted"),
        QStringLiteral("on_top"),
        QStringLiteral("auto_hide_fullscreen"),
        QStringLiteral("show_dock_icon"),
        QStringLiteral("pet_active"),
        QStringLiteral("fullscreen_passthrough"),
        QStringLiteral("hide_from_capture"),
        QStringLiteral("allow_cross_screen"),
        QStringLiteral("system_notifications_enabled"),
        QStringLiteral("edge_probe_enabled"),
        QStringLiteral("self_talk_image_dir"),
        QStringLiteral("self_talk_image_chance"),
        QStringLiteral("self_talk_image_scale"),
        QStringLiteral("bubble_text_scale"),
        QStringLiteral("pet_opacity"),
        QStringLiteral("self_talk_speak_enabled"),
        QStringLiteral("chat_always_on_top"),
        QStringLiteral("chat_follow_pet"),
        QStringLiteral("self_talk_bubble_style"),
        QStringLiteral("pnpm_bin"),
        QStringLiteral("voice_input_max_seconds"),
        QStringLiteral("screen_name"),
        QStringLiteral("rx"),
        QStringLiteral("ry"),
        QStringLiteral("collision_enabled"),
        QStringLiteral("collision_restitution"),
        QStringLiteral("collision_friction"),
        QStringLiteral("collision_mass_scale"),
        QStringLiteral("collision_impulse_cap"),
        QStringLiteral("collision_sound_enabled"),
        QStringLiteral("collision_sound_volume"),
        QStringLiteral("stream_capture_mode"),
        QStringLiteral("feature_activation"),
        QStringLiteral("network_info_menu_enabled"),
        QStringLiteral("character_profiles"),
        QStringLiteral("character_aliases"),
        QStringLiteral("self_talk_voice_precache_enabled"),
        QStringLiteral("self_talk_enabled"),
        QStringLiteral("self_talk_texts"),
        QStringLiteral("self_talk_duration_seconds"),
        QStringLiteral("self_talk_min_interval"),
        QStringLiteral("self_talk_max_interval"),
        QStringLiteral("facing"),
        QStringLiteral("no_move"),
        QStringLiteral("drag_physics"),
        QStringLiteral("throw_strength"),
        QStringLiteral("playback_speed"),
        QStringLiteral("animation_gap_seconds"),
        QStringLiteral("idle_low_fps_enabled"),
        QStringLiteral("idle_low_fps_threshold"),
        QStringLiteral("scale"),
        QStringLiteral("lock_position"),
        QStringLiteral("shift_drag"),
        QStringLiteral("drop_gravity"),
        QStringLiteral("slingshot_enabled"),
        QStringLiteral("chat"),
        QStringLiteral("file_interpret"),
        QStringLiteral("chat_reply_voice_enabled"),
        QStringLiteral("chat_reply_voice_volume"),
        QStringLiteral("voice_chime_voice"),
        QStringLiteral("voice_chime_rate"),
        QStringLiteral("voice_chime_pitch"),
        QStringLiteral("hotkey_look_screen"),
        QStringLiteral("hotkey_screen_capture"),
        QStringLiteral("hotkey_voice_record"),
        QStringLiteral("hotkey_voice_send"),
        QStringLiteral("hotkey_voice_capture"),
        QStringLiteral("voice_chime_enabled"),
        QStringLiteral("voice_chime_schedule"),
        QStringLiteral("voice_chime_custom_times"),
        QStringLiteral("voice_chime_volume"),
        QStringLiteral("voice_chime_show_bubble"),
        QStringLiteral("voice_chime_show_quote"),
        QStringLiteral("voice_chime_custom_quotes_zh"),
        QStringLiteral("voice_chime_custom_quotes_en"),
        QStringLiteral("festival_reminder_enabled"),
        QStringLiteral("festival_reminder_cn"),
        QStringLiteral("festival_reminder_solar_terms"),
        QStringLiteral("festival_reminder_west"),
        QStringLiteral("festival_reminder_mode"),
        QStringLiteral("festival_reminder_count"),
        QStringLiteral("festival_reminder_times"),
        QStringLiteral("festival_reminder_show_quote"),
        QStringLiteral("festival_reminder_speak"),
        QStringLiteral("festival_reminder_animation"),
        QStringLiteral("festival_birthday"),
        QStringLiteral("festival_custom_quotes_cn"),
        QStringLiteral("festival_custom_quotes_west"),
        QStringLiteral("divination_enabled"),
        QStringLiteral("divination_speak"),
        QStringLiteral("divination_hint"),
        QStringLiteral("todo_reminder_enabled"),
        QStringLiteral("quiet_minutes_default"),
        QStringLiteral("todo_reminder_lead_minutes"),
        QStringLiteral("todo_reminder_speak"),
        QStringLiteral("mem_skip_foreground"),
        QStringLiteral("mem_min_size_mb"),
        QStringLiteral("weather_enabled"),
        QStringLiteral("weather_city"),
        QStringLiteral("weather_city_list"),
        QStringLiteral("weather_city_codes"),
        // 旧版嵌套 dict `proactive_screen` 不进键清单（同 menu_easter_egg 惯例：
        // 嵌套 dict 由下方展平逻辑单独处理，清单只列写出的键）。
        QStringLiteral("proactive_screen_enabled"),
        QStringLiteral("proactive_screen_dry_run"),
        QStringLiteral("proactive_screen_preset"),
        QStringLiteral("proactive_screen_allow_when_mouse_through"),
        QStringLiteral("proactive_screen_whitelist"),
        QStringLiteral("proactive_screen_dwell_seconds"),
        QStringLiteral("proactive_screen_require_idle"),
        QStringLiteral("proactive_screen_min_idle_seconds"),
        QStringLiteral("proactive_screen_cooldown_minutes"),
        QStringLiteral("proactive_screen_daily_cap"),
        QStringLiteral("proactive_screen_min_request_interval_seconds"),
        QStringLiteral("proactive_screen_change_threshold"),
        QStringLiteral("proactive_screen_pre_cue"),
        QStringLiteral("divination_state"),
        // 截图翻译（M4-T20）：旧 config.json 嵌套 dict `translation.providers`
        // 由 Config::fromJson 归一（密钥不在配置里，旧钥匙串里的密钥 C++ 可直接读）。
        QStringLiteral("translation"),
        // 对话窗背景（M4-T32 / M4-T88）：modern_* 归宽屏现代窗、chat_background* 归
        // 经典小手机窗，两种窗口各存一套，六个键都计入已识别。
        QStringLiteral("modern_chat_background"),
        QStringLiteral("modern_chat_background_opacity"),
        QStringLiteral("modern_chat_background_fill"),
        QStringLiteral("modern_chat_card_opacity"),
        QStringLiteral("chat_background"),
        QStringLiteral("chat_background_opacity"),
        QStringLiteral("chat_background_fill"),
        // 对话窗口双风格（M4-T44，旧版同名顶层键）
        QStringLiteral("chat_ui_style"),
        QStringLiteral("chat_bg_crops"),
        // 右键菜单布局与外观（M4-T21，旧版同名顶层键）
        QStringLiteral("context_menu_layout"),
        QStringLiteral("context_menu_appearance"),
        // 表达风格 + Agent 联动（M4-T22，旧版同名顶层键）
        QStringLiteral("dialogue_mode"),
        QStringLiteral("dialogue_phrases"),
        QStringLiteral("dialogue_last_scope"),
        QStringLiteral("agent_link"),
    };
}

QJsonObject prepareImportRoot(const QJsonObject &raw) {
    QJsonObject root = raw;
    // 旧版 menu_easter_egg 是嵌套 dict（enabled/title/hint/avatar/image_dir）：
    // 展平成 C++ 平铺键（缺省不覆盖显式值）。
    const QJsonObject egg = raw.value(QStringLiteral("menu_easter_egg")).toObject();
    if (!egg.isEmpty()) {
        if (!root.contains(QStringLiteral("menu_easter_egg_enabled")))
            root.insert(QStringLiteral("menu_easter_egg_enabled"),
                        egg.value(QStringLiteral("enabled")).toBool(true));
        const QString imageDir =
            egg.value(QStringLiteral("image_dir")).toString().trimmed();
        if (!imageDir.isEmpty() &&
            !root.contains(QStringLiteral("menu_easter_egg_image_dir")))
            root.insert(QStringLiteral("menu_easter_egg_image_dir"), imageDir);
        const QString title = egg.value(QStringLiteral("title")).toString().trimmed();
        if (!title.isEmpty() && !root.contains(QStringLiteral("menu_easter_egg_title")))
            root.insert(QStringLiteral("menu_easter_egg_title"), title);
        const QString hint = egg.value(QStringLiteral("hint")).toString().trimmed();
        if (!hint.isEmpty() && !root.contains(QStringLiteral("menu_easter_egg_hint")))
            root.insert(QStringLiteral("menu_easter_egg_hint"), hint);
        const QString avatar = egg.value(QStringLiteral("avatar")).toString().trimmed();
        if (!avatar.isEmpty() && !root.contains(QStringLiteral("menu_easter_egg_avatar")))
            root.insert(QStringLiteral("menu_easter_egg_avatar"), avatar);
        root.remove(QStringLiteral("menu_easter_egg"));
    }
    // 旧版 proactive_screen 是嵌套 dict（DEFAULT_PROACTIVE_CONFIG 键集）：逐键
    // 展平成 C++ 平铺前缀键（缺省不覆盖显式值；与平铺键同名的旧键优先）。
    const QJsonObject proactive =
        raw.value(QStringLiteral("proactive_screen")).toObject();
    if (!proactive.isEmpty()) {
        static const QStringList flatSuffixes = {
            QStringLiteral("enabled"),          QStringLiteral("dry_run"),
            QStringLiteral("preset"),           QStringLiteral("allow_when_mouse_through"),
            QStringLiteral("whitelist"),        QStringLiteral("dwell_seconds"),
            QStringLiteral("require_idle"),     QStringLiteral("min_idle_seconds"),
            QStringLiteral("cooldown_minutes"), QStringLiteral("daily_cap"),
            QStringLiteral("min_request_interval_seconds"),
            QStringLiteral("change_threshold"), QStringLiteral("pre_cue")};
        for (const QString &suffix : flatSuffixes) {
            const QString flat = QStringLiteral("proactive_screen_") + suffix;
            if (!proactive.contains(suffix) || root.contains(flat))
                continue;
            root.insert(flat, proactive.value(suffix));
        }
        root.remove(QStringLiteral("proactive_screen"));
    }
    // 旧版 click_sound_volume 是 0.0–1.0（默认 0.70），C++ 是 0–100。旧文件带
    // version 键；C++ 导出没有 version，因此 0/1 不会在 C++ 导出导入时被误放大。
    if (raw.contains(QStringLiteral("version"))) {
        const QJsonValue volume = raw.value(QStringLiteral("click_sound_volume"));
        if (volume.isDouble()) {
            const double v = volume.toDouble();
            if (v >= 0.0 && v <= 1.0) {
                root.insert(QStringLiteral("click_sound_volume"),
                            static_cast<int>(qRound(v * 100.0)));
            }
        }
    }
    return root;
}

QString slotProfilePathForConfig(const QString &configPath) {
    if (configPath.trimmed().isEmpty())
        return QString();
    const QFileInfo info(configPath);
    const QString slotPath =
        QDir(info.absolutePath()).filePath(QStringLiteral("config-slot-0.json"));
    return QFileInfo::exists(slotPath) ? slotPath : QString();
}

Config importConfig(const QJsonObject &legacyRoot, int *importedKeys, int *ignoredKeys) {
    return importConfig(legacyRoot, QJsonObject(), importedKeys, ignoredKeys);
}

Config importConfig(const QJsonObject &legacyRoot, const QJsonObject &legacySlot0,
                    int *importedKeys, int *ignoredKeys) {
    const QStringList keys = knownKeys();
    int imported = 0;
    for (const QString &key : keys) {
        if (legacyRoot.contains(key))
            ++imported;
    }
    if (ignoredKeys != nullptr)
        *ignoredKeys = legacyRoot.size() - imported;
    // 旧版每宠档案（config-slot-0.json）只覆盖每宠键；旧版迁移后这些键不再留在
    // 全局 config.json，因此没有 slot0 时仍按原逻辑保留 config.json 里的值。
    QJsonObject root = prepareImportRoot(legacyRoot);
    if (!legacySlot0.isEmpty()) {
        const QJsonObject slot = prepareImportRoot(legacySlot0);
        static const QStringList perPetKeys = {
            QStringLiteral("character"),
            QStringLiteral("scale"),
            QStringLiteral("playback_speed"),
            QStringLiteral("drag_physics"),
            QStringLiteral("drop_gravity"),
            QStringLiteral("throw_strength"),
            QStringLiteral("ffmpeg_recycle_minutes"),
            QStringLiteral("click_sound_enabled"),
            QStringLiteral("click_sound_volume"),
            QStringLiteral("click_sound_pack"),
            QStringLiteral("collision_enabled"),
            QStringLiteral("collision_sound_enabled"),
            QStringLiteral("collision_sound_volume"),
            QStringLiteral("self_talk_enabled"),
            QStringLiteral("self_talk_texts"),
            QStringLiteral("self_talk_duration_seconds"),
            QStringLiteral("self_talk_image_dir"),
            QStringLiteral("self_talk_image_scale"),
            QStringLiteral("self_talk_image_chance"),
            QStringLiteral("self_talk_min_interval"),
            QStringLiteral("self_talk_max_interval"),
            QStringLiteral("self_talk_speak_enabled"),
            QStringLiteral("self_talk_bubble_style"),
            QStringLiteral("bubble_text_scale"),
            QStringLiteral("click_show_self_talk"),
            QStringLiteral("facing"),
            QStringLiteral("rx"),
            QStringLiteral("ry"),
            QStringLiteral("screen_name")};
        for (const QString &key : perPetKeys) {
            if (slot.contains(key)) {
                root.insert(key, slot.value(key));
                if (importedKeys != nullptr && !legacyRoot.contains(key))
                    ++imported;
            }
        }
    }
    if (importedKeys != nullptr)
        *importedKeys = imported;
    // 同一套容错解析：键名同形（M0 起约定），缺键保默认、脏值夹取、未知键忽略。
    Config out = Config::fromJson(root);
    // M4-T77：旧 Python 已把口令迁进钥匙串 dsh/token（JSON 里不再有 token 字段），
    // 导入时从同一系统凭据条目补回，避免「导配置后连不上 DSH 要重输口令」。
    if (out.dshToken.isEmpty())
        out.dshToken = secret::readSecret(secret::dshTokenRef());
    return out;
}

}  // namespace legacy
}  // namespace pet
