#include "agent/sessionlauncher.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace Agent {

namespace {

constexpr int kMaxSessionIdLength = 128;

QString resolveOpenCode()
{
    const QString fromPath = QStandardPaths::findExecutable(QStringLiteral("opencode"));
    if (!fromPath.isEmpty()) {
        return fromPath;
    }

    // 桌面会话的 PATH 通常不含用户自装目录，按常见安装位置再找一遍。
    const QStringList candidates = {
        QDir::homePath() + QStringLiteral("/.opencode/bin/opencode"),
        QDir::homePath() + QStringLiteral("/.local/bin/opencode"),
        QStringLiteral("/usr/local/bin/opencode"),
        QStringLiteral("/usr/bin/opencode"),
    };
    for (const QString &candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.isFile() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
    }
    return QString();
}

QString quoteForShell(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

} // namespace

QString SessionLauncher::terminalProgram()
{
    const QString override = qEnvironmentVariable("CLACK_AGENT_TERMINAL");
    if (!override.isEmpty()) {
        const QString resolved = QStandardPaths::findExecutable(override);
        return resolved.isEmpty() ? override : resolved;
    }

    const char *const candidates[] = {"x-terminal-emulator", "deepin-terminal", "xterm"};
    for (const char *candidate : candidates) {
        const QString path = QStandardPaths::findExecutable(QString::fromLatin1(candidate));
        if (!path.isEmpty()) {
            return path;
        }
    }

    const QString fallback = QStringLiteral("/usr/lib/deepin-daemon/default-terminal");
    if (QFileInfo(fallback).isExecutable()) {
        return fallback;
    }
    return QString();
}

bool SessionLauncher::open(const QString &sessionID, const QString &directory, QString *error)
{
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_-]*$"));
    if (sessionID.size() > kMaxSessionIdLength || !valid.match(sessionID).hasMatch()) {
        if (error) {
            *error = QStringLiteral("非法的会话 ID");
        }
        return false;
    }

    const QString terminal = terminalProgram();
    if (terminal.isEmpty()) {
        if (error) {
            *error = QStringLiteral("未找到可用终端");
        }
        return false;
    }

    const QString opencode = resolveOpenCode();
    if (opencode.isEmpty()) {
        if (error) {
            *error = QStringLiteral("找不到 opencode 命令，请检查安装路径");
        }
        return false;
    }

    QString workDir = directory;
    if (workDir.isEmpty() || !QFileInfo(workDir).isDir()) {
        workDir = QDir::homePath();
    }

    // deepin-terminal 的 --execute 只接受一条命令字符串，其他终端按 argv 传参。
    const QString canonical = QFileInfo(terminal).canonicalFilePath();
    const QString base = QFileInfo(canonical.isEmpty() ? terminal : canonical).fileName();

    QStringList arguments;
    if (base.contains(QStringLiteral("deepin-terminal")) || base == QLatin1String("default-terminal")) {
        arguments << QStringLiteral("-w") << workDir << QStringLiteral("-e")
                  << QStringLiteral("%1 --session %2").arg(quoteForShell(opencode), sessionID);
    } else {
        arguments << QStringLiteral("-e") << opencode << QStringLiteral("--session") << sessionID;
    }

    qint64 pid = 0;
    if (!QProcess::startDetached(terminal, arguments, workDir, &pid)) {
        if (error) {
            *error = QStringLiteral("无法启动终端 %1").arg(terminal);
        }
        return false;
    }
    return true;
}

} // namespace Agent
