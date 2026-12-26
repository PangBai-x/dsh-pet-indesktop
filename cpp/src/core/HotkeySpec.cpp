#include "core/HotkeySpec.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

#include <cmath>

namespace pet::hotkey {

namespace {

constexpr int kMaxText = 64;

int namedKey(const QString &low) {
    static const QHash<QString, int> table = [] {
        QHash<QString, int> m;
        m.insert(QStringLiteral("space"), 0x20);
        m.insert(QStringLiteral("tab"), 0x09);
        m.insert(QStringLiteral("enter"), 0x0D);
        m.insert(QStringLiteral("return"), 0x0D);
        m.insert(QStringLiteral("esc"), 0x1B);
        m.insert(QStringLiteral("escape"), 0x1B);
        m.insert(QStringLiteral("backspace"), 0x08);
        m.insert(QStringLiteral("insert"), 0x2D);
        m.insert(QStringLiteral("delete"), 0x2E);
        m.insert(QStringLiteral("del"), 0x2E);
        m.insert(QStringLiteral("home"), 0x24);
        m.insert(QStringLiteral("end"), 0x23);
        m.insert(QStringLiteral("pageup"), 0x21);
        m.insert(QStringLiteral("pagedown"), 0x22);
        m.insert(QStringLiteral("pgup"), 0x21);
        m.insert(QStringLiteral("pgdn"), 0x22);
        m.insert(QStringLiteral("left"), 0x25);
        m.insert(QStringLiteral("up"), 0x26);
        m.insert(QStringLiteral("right"), 0x27);
        m.insert(QStringLiteral("down"), 0x28);
        m.insert(QStringLiteral("printscreen"), 0x2C);
        m.insert(QStringLiteral("prtsc"), 0x2C);
        m.insert(QStringLiteral("pause"), 0x13);
        m.insert(QStringLiteral("capslock"), 0x14);
        m.insert(QStringLiteral("numlock"), 0x90);
        m.insert(QStringLiteral("scrolllock"), 0x91);
        for (int i = 0; i <= 9; ++i)
            m.insert(QStringLiteral("num%1").arg(i), 0x60 + i);
        m.insert(QStringLiteral("num*"), 0x6A);
        m.insert(QStringLiteral("numplus"), 0x6B);
        m.insert(QStringLiteral("num-"), 0x6D);
        m.insert(QStringLiteral("num."), 0x6E);
        m.insert(QStringLiteral("num/"), 0x6F);
        for (int n = 1; n <= 24; ++n)
            m.insert(QStringLiteral("f%1").arg(n), 0x70 + (n - 1));
        return m;
    }();
    return table.value(low, 0);
}

bool isAsciiLetterOrDigit(QChar ch, int *vk) {
    const ushort u = ch.unicode();
    if (u >= 'a' && u <= 'z') {
        *vk = u - 'a' + 'A';
        return true;
    }
    if (u >= 'A' && u <= 'Z') {
        *vk = u;
        return true;
    }
    if (u >= '0' && u <= '9') {
        *vk = u;
        return true;
    }
    return false;
}

int keyCode(const QString &token) {
    const QString t = token.trimmed();
    if (t.isEmpty())
        return 0;
    if (t.size() == 1) {
        const QChar ch = t.at(0);
        if (ch.unicode() > 0x7F)
            return 0;  // 非 ASCII 单字符一律不认（避免 dotless-i / long-s 误注册）
        int vk = 0;
        return isAsciiLetterOrDigit(ch, &vk) ? vk : 0;
    }
    for (const QChar ch : t) {
        if (ch.unicode() > 0x7F)
            return 0;  // 原始 token 必须全 ASCII（Kelvin 符号小写化后会变 k）
    }
    return namedKey(t.toLower());
}

bool isBareFunctionKeyToken(const QString &token) {
    const int vk = namedKey(token.toLower());
    return vk >= 0x70 && vk <= 0x87;
}

QString keyName(int vk) {
    switch (vk) {
    case 0x0D: return QStringLiteral("Enter");
    case 0x1B: return QStringLiteral("Esc");
    case 0x2E: return QStringLiteral("Delete");
    case 0x21: return QStringLiteral("PageUp");
    case 0x22: return QStringLiteral("PageDown");
    case 0x2C: return QStringLiteral("PrintScreen");
    case 0x14: return QStringLiteral("CapsLock");
    case 0x90: return QStringLiteral("NumLock");
    case 0x91: return QStringLiteral("ScrollLock");
    case 0x20: return QStringLiteral("Space");
    case 0x09: return QStringLiteral("Tab");
    case 0x08: return QStringLiteral("Backspace");
    case 0x2D: return QStringLiteral("Insert");
    case 0x24: return QStringLiteral("Home");
    case 0x23: return QStringLiteral("End");
    case 0x25: return QStringLiteral("Left");
    case 0x26: return QStringLiteral("Up");
    case 0x27: return QStringLiteral("Right");
    case 0x28: return QStringLiteral("Down");
    case 0x13: return QStringLiteral("Pause");
    case 0x6A: return QStringLiteral("num*");
    case 0x6B: return QStringLiteral("numplus");
    case 0x6D: return QStringLiteral("num-");
    case 0x6E: return QStringLiteral("num.");
    case 0x6F: return QStringLiteral("num/");
    default: break;
    }
    if (vk >= 0x60 && vk <= 0x69)
        return QStringLiteral("num%1").arg(vk - 0x60);
    if (vk >= 0x70 && vk <= 0x87)
        return QStringLiteral("F%1").arg(vk - 0x70 + 1);
    if (vk >= 'A' && vk <= 'Z')
        return QString(QChar(vk));
    if (vk >= '0' && vk <= '9')
        return QString(QChar(vk));
    return QString();
}

}  // namespace

std::optional<Binding> parse(const QString &text) {
    QString raw = text.trimmed();
    if (raw.isEmpty() || raw.size() > kMaxText)
        return std::nullopt;
    raw.replace(QRegularExpression(QStringLiteral("(?i)num\\+")), QStringLiteral("numplus"));
    raw.remove(QLatin1Char(' '));
    QStringList parts = raw.split(QLatin1Char('+'));
    parts.removeAll(QString());
    if (parts.size() == 1) {
        const QString token = parts.at(0);
        if (isBareFunctionKeyToken(token))
            return Binding{0, namedKey(token.toLower())};
        return std::nullopt;
    }
    if (parts.size() < 2)
        return std::nullopt;
    int mods = 0;
    int vk = 0;
    for (const QString &part : parts) {
        const QString low = part.toLower();
        if (low == QLatin1String("ctrl") || low == QLatin1String("control")) {
            mods |= kModControl;
            continue;
        }
        if (low == QLatin1String("alt")) {
            mods |= kModAlt;
            continue;
        }
        if (low == QLatin1String("shift")) {
            mods |= kModShift;
            continue;
        }
        if (low == QLatin1String("win") || low == QLatin1String("meta") ||
            low == QLatin1String("super")) {
            mods |= kModWin;
            continue;
        }
        const int code = keyCode(part);
        if (code == 0 || vk != 0)
            return std::nullopt;
        vk = code;
    }
    if (mods == 0 || vk == 0)
        return std::nullopt;
    return Binding{mods, vk};
}

QString canonical(int mods, int vk) {
    const QString name = keyName(vk);
    if (name.isEmpty())
        return QString();
    QStringList order;
    if (mods & kModControl)
        order.append(QStringLiteral("Ctrl"));
    if (mods & kModAlt)
        order.append(QStringLiteral("Alt"));
    if (mods & kModShift)
        order.append(QStringLiteral("Shift"));
    if (mods & kModWin)
        order.append(QStringLiteral("Win"));
    if (order.isEmpty()) {
        if (vk >= 0x70 && vk <= 0x87)
            return name;
        return QString();
    }
    order.append(name);
    return order.join(QLatin1Char('+'));
}

QString normalize(const QString &text) {
    const std::optional<Binding> parsed = parse(text);
    if (!parsed)
        return QString();
    return canonical(parsed->mods, parsed->vk);
}

QString display(const QString &text) {
    const QString normalized = normalize(text);
    return normalized.isEmpty() ? QStringLiteral("未设置") : normalized;
}

QString fromKeyEvent(int qtKey, Qt::KeyboardModifiers modifiers) {
    int mods = 0;
    if (modifiers & Qt::ControlModifier)
        mods |= kModControl;
    if (modifiers & Qt::AltModifier)
        mods |= kModAlt;
    if (modifiers & Qt::ShiftModifier)
        mods |= kModShift;
    if (modifiers & Qt::MetaModifier)
        mods |= kModWin;

    int vk = 0;
    // 小键盘按键在 Qt 侧靠 KeypadModifier 表达，但虚拟键码与主键盘不同
    // （对齐旧版 pet/settings_hotkeys.py::chord_to_text）；namedKey 已能解析
    // num0..num9 / num* / numplus 等，录制端也要能录出来。
    if (modifiers & Qt::KeypadModifier) {
        if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
            vk = 0x60 + (qtKey - Qt::Key_0);
        else {
            switch (qtKey) {
            case Qt::Key_multiply: case Qt::Key_Asterisk: vk = 0x6A; break;
            case Qt::Key_Plus: vk = 0x6B; break;
            case Qt::Key_Minus: vk = 0x6D; break;
            case Qt::Key_Period: vk = 0x6E; break;
            case Qt::Key_Slash: vk = 0x6F; break;
            default: break;
            }
        }
    }
    if (vk == 0) {
        if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
            vk = 'A' + (qtKey - Qt::Key_A);
        else if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
            vk = '0' + (qtKey - Qt::Key_0);
        else if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24)
            vk = 0x70 + (qtKey - Qt::Key_F1);
        else {
            switch (qtKey) {
            case Qt::Key_Space: vk = 0x20; break;
            case Qt::Key_Tab: vk = 0x09; break;
            case Qt::Key_Return: case Qt::Key_Enter: vk = 0x0D; break;
            case Qt::Key_Escape: vk = 0x1B; break;
            case Qt::Key_Backspace: vk = 0x08; break;
            case Qt::Key_Insert: vk = 0x2D; break;
            case Qt::Key_Delete: vk = 0x2E; break;
            case Qt::Key_Home: vk = 0x24; break;
            case Qt::Key_End: vk = 0x23; break;
            case Qt::Key_PageUp: vk = 0x21; break;
            case Qt::Key_PageDown: vk = 0x22; break;
            case Qt::Key_Left: vk = 0x25; break;
            case Qt::Key_Up: vk = 0x26; break;
            case Qt::Key_Right: vk = 0x27; break;
            case Qt::Key_Down: vk = 0x28; break;
            case Qt::Key_Print: vk = 0x2C; break;
            case Qt::Key_Pause: vk = 0x13; break;
            case Qt::Key_CapsLock: vk = 0x14; break;
            case Qt::Key_NumLock: vk = 0x90; break;
            case Qt::Key_ScrollLock: vk = 0x91; break;
            default: break;
            }
        }
    }
    if (vk == 0)
        return QString();
    return canonical(mods, vk);
}

QStringList actions() {
    return {QStringLiteral("look_screen"), QStringLiteral("screen_capture"),
            QStringLiteral("voice_record"), QStringLiteral("voice_send"),
            QStringLiteral("voice_capture_send")};
}

QString actionLabel(const QString &action) {
    if (action == QLatin1String("look_screen"))
        return QStringLiteral("看看屏幕");
    if (action == QLatin1String("screen_capture"))
        return QStringLiteral("截图提问");
    if (action == QLatin1String("voice_record"))
        return QStringLiteral("语音输入·录音开关");
    if (action == QLatin1String("voice_send"))
        return QStringLiteral("语音输入·发送");
    if (action == QLatin1String("voice_capture_send"))
        return QStringLiteral("语音输入·截图并发送");
    return action;
}

QString configKey(const QString &action) {
    if (action == QLatin1String("look_screen"))
        return QStringLiteral("hotkey_look_screen");
    if (action == QLatin1String("screen_capture"))
        return QStringLiteral("hotkey_screen_capture");
    if (action == QLatin1String("voice_record"))
        return QStringLiteral("hotkey_voice_record");
    if (action == QLatin1String("voice_send"))
        return QStringLiteral("hotkey_voice_send");
    if (action == QLatin1String("voice_capture_send"))
        return QStringLiteral("hotkey_voice_capture");
    return QString();
}

}  // namespace pet::hotkey
