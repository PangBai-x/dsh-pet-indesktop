#include "core/AutoStartSpec.h"

#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>

namespace pet::autostart {

const QStringList &staleDesktopIds() {
    static const QStringList ids{
        QStringLiteral("whale-pet-cpp.desktop"),
        QStringLiteral("dsh-pet-standalone.desktop"),
        QStringLiteral("whale-pet-standalone.desktop"),
    };
    return ids;
}

const QStringList &staleLaunchAgentIds() {
    static const QStringList ids{
        QStringLiteral("com.dsh-pet.whale-pet-cpp.plist"),
        QStringLiteral("com.dsh-pet.standalone.plist"),
        QStringLiteral("com.whalepet.standalone.plist"),
    };
    return ids;
}

QString xdgAutostartDir() {
    const QString xdg = qEnvironmentVariable("XDG_CONFIG_HOME").trimmed();
    const QString base = xdg.isEmpty()
                             ? QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                             : xdg;
    return QDir(base).filePath(QStringLiteral("autostart"));
}

QString launchAgentsDir() {
    return QDir(QDir::homePath()).filePath(QStringLiteral("Library/LaunchAgents"));
}

QString quoteExecArg(const QString &arg) {
    QString escaped = arg;
    escaped.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    escaped.replace(QStringLiteral("\""), QStringLiteral("\\\""));
    escaped.replace(QStringLiteral("$"), QStringLiteral("\\$"));
    escaped.replace(QStringLiteral("`"), QStringLiteral("\\`"));
    return QStringLiteral("\"") + escaped + QStringLiteral("\"");
}

QString escapeXml(const QString &text) {
    QString out = text;
    out.replace(QStringLiteral("&"), QStringLiteral("&amp;"));
    out.replace(QStringLiteral("<"), QStringLiteral("&lt;"));
    out.replace(QStringLiteral(">"), QStringLiteral("&gt;"));
    out.replace(QStringLiteral("\""), QStringLiteral("&quot;"));
    out.replace(QStringLiteral("'"), QStringLiteral("&apos;"));
    return out;
}

QString xdgDesktopContent(const QString &execPath) {
    return QStringLiteral(
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=鲸鱼娘桌宠\n"
               "Comment=鲸鱼娘 C++ 桌宠\n"
               "Exec=%1\n"
               "Icon=dsh-pet\n"
               "Terminal=false\n"
               "Categories=Utility;\n"
               "X-GNOME-Autostart-enabled=true\n"
               "NoDisplay=false\n")
        .arg(quoteExecArg(execPath.trimmed()));
}

QString launchAgentPlist(const QString &execPath) {
    return QStringLiteral(
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
               "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
               "<plist version=\"1.0\">\n"
               "<dict>\n"
               "  <key>Label</key>\n"
               "  <string>%1</string>\n"
               "  <key>ProgramArguments</key>\n"
               "  <array>\n"
               "    <string>%2</string>\n"
               "  </array>\n"
               "  <key>RunAtLoad</key>\n"
               "  <true/>\n"
               "  <key>KeepAlive</key>\n"
               "  <false/>\n"
               "</dict>\n"
               "</plist>\n")
        .arg(QString::fromLatin1(kLaunchAgentLabel), escapeXml(execPath.trimmed()));
}

QString desktopExecPath(const QString &desktopContent) {
    for (const QString &line : desktopContent.split(QLatin1Char('\n'))) {
        if (!line.startsWith(QStringLiteral("Exec=")))
            continue;
        const QString raw = line.mid(5).trimmed();
        QString first;
        if (raw.startsWith(QLatin1Char('"'))) {
            int close = -1;
            for (int i = 1; i < raw.size(); ++i) {
                if (raw.at(i) == QLatin1Char('\\') && i + 1 < raw.size()) {
                    ++i;
                    continue;
                }
                if (raw.at(i) == QLatin1Char('"')) {
                    close = i;
                    break;
                }
            }
            first = raw.mid(1, close > 0 ? close - 1 : raw.size() - 1);
        } else {
            const int space = raw.indexOf(QLatin1Char(' '));
            first = space > 0 ? raw.left(space) : raw;
        }
        first.remove(QRegularExpression(QStringLiteral("\\s%[fFuUdDnNickvm]\\b")));
        first.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        first.replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
        return first;
    }
    return {};
}

bool desktopHidden(const QString &desktopContent) {
    for (const QString &line : desktopContent.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.compare(QStringLiteral("Hidden=true"), Qt::CaseInsensitive) == 0
            || trimmed.compare(QStringLiteral("X-GNOME-Autostart-enabled=false"),
                               Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

QString launchAgentProgramPath(const QString &plistContent) {
    const int arrayPos = plistContent.indexOf(
        QStringLiteral("<key>ProgramArguments</key>"));
    if (arrayPos < 0)
        return {};
    static const QRegularExpression re(QStringLiteral("<string>([^<]*)</string>"));
    const QRegularExpressionMatch match = re.match(plistContent, arrayPos);
    if (!match.hasMatch())
        return {};
    QString path = match.captured(1);
    path.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    path.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    path.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    path.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    path.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    return path;
}

}  // namespace pet::autostart
