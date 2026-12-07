#include "app/autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {

const QString kEntryName = QStringLiteral("clack-clack.desktop");

QString entryPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return dir + QLatin1Char('/') + QStringLiteral("autostart") + QLatin1Char('/') + kEntryName;
}

QString entryContent()
{
    const QString executable = QCoreApplication::applicationFilePath();
    return QStringLiteral("[Desktop Entry]\n"
                          "Type=Application\n"
                          "Name=Clack Clack\n"
                          "Comment=键鼠同步桌宠\n"
                          "Exec=%1\n"
                          "Terminal=false\n"
                          "X-GNOME-Autostart-enabled=true\n")
        .arg(executable);
}

} // namespace

Autostart::Autostart(QObject *parent)
    : QObject(parent)
    , m_path(entryPath())
{
}

bool Autostart::isEnabled() const
{
#ifdef Q_OS_WIN
    QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    return run.contains(QStringLiteral("ClackClack"));
#else
    return QFileInfo::exists(m_path);
#endif
}

bool Autostart::setEnabled(bool enabled)
{
#ifdef Q_OS_WIN
    QSettings run(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    if (enabled) {
        run.setValue(QStringLiteral("ClackClack"), QCoreApplication::applicationFilePath());
    } else {
        run.remove(QStringLiteral("ClackClack"));
    }
    run.sync();
    return true;
#else
    if (!enabled) {
        if (!QFileInfo::exists(m_path)) {
            return true;
        }
        return QFile::remove(m_path);
    }

    const QFileInfo info(m_path);
    QDir().mkpath(info.absolutePath());

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning().noquote() << "[autostart] 无法写入:" << m_path;
        return false;
    }
    file.write(entryContent().toUtf8());
    return file.commit();
#endif
}

QString Autostart::filePath() const
{
    return m_path;
}
