#include "settings/settingsstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

const QStringList kBreeds = {
    QStringLiteral("black"), QStringLiteral("siamese"), QStringLiteral("huangzongzi"),
    QStringLiteral("wangcai"), QStringLiteral("tuxedo"), QStringLiteral("ragdoll"),
    QStringLiteral("zijun"), QStringLiteral("lihua"),
    QStringLiteral("calico"),
};

const QStringList kLayouts = {
    QStringLiteral("us"), QStringLiteral("gb"), QStringLiteral("fr"), QStringLiteral("de"),
    QStringLiteral("ja"), QStringLiteral("ko"), QStringLiteral("ru"), QStringLiteral("es"),
    QStringLiteral("uk"),
};

constexpr double kMinScale = 0.5;
constexpr double kMaxScale = 2.0;
constexpr int kMinAutoSwapMinutes = 1;
constexpr int kMaxAutoSwapMinutes = 1440;
constexpr int kMaxVolume = 100;

// 默认值与前端 event chunk 的默认设置对象逐字段一致。
QJsonObject defaultSettings()
{
    QJsonObject defaults;
    defaults.insert(QStringLiteral("language"), QStringLiteral("auto"));
    defaults.insert(QStringLiteral("systemLanguage"), SettingsStore::detectSystemLanguage());
    defaults.insert(QStringLiteral("keyboardSound"), false);
    defaults.insert(QStringLiteral("mouseSound"), false);
    defaults.insert(QStringLiteral("keyboardTone"), QStringLiteral("mx-blue"));
    defaults.insert(QStringLiteral("mouseTone"), QStringLiteral("crisp"));
    defaults.insert(QStringLiteral("keyboardVolume"), kMaxVolume);
    defaults.insert(QStringLiteral("mouseVolume"), kMaxVolume);
    defaults.insert(QStringLiteral("keyboardLayout"), QStringLiteral("auto"));
    defaults.insert(QStringLiteral("breed"), QStringLiteral("black"));
    defaults.insert(QStringLiteral("breedNames"), QJsonObject());
    defaults.insert(QStringLiteral("handoverAnimation"), true);
    defaults.insert(QStringLiteral("duelVoice"), true);
    defaults.insert(QStringLiteral("autoSwap"), false);
    defaults.insert(QStringLiteral("autoSwapMinutes"), 30);
    defaults.insert(QStringLiteral("scale"), 1);
    defaults.insert(QStringLiteral("mirrorMode"), false);
    defaults.insert(QStringLiteral("showKeyLabels"), true);
    defaults.insert(QStringLiteral("showKeyBubbles"), true);
    defaults.insert(QStringLiteral("privacyMode"), false);
    defaults.insert(QStringLiteral("paused"), false);
    defaults.insert(QStringLiteral("clickThrough"), false);
    defaults.insert(QStringLiteral("streamBackground"), QStringLiteral("transparent"));
    defaults.insert(QStringLiteral("alwaysOnTop"), true);
    defaults.insert(QStringLiteral("showOnAllSpaces"), true);
    defaults.insert(QStringLiteral("reducedMotion"), false);
    defaults.insert(QStringLiteral("hideInFullscreen"), true);
    defaults.insert(QStringLiteral("fullscreenTargets"), QJsonArray());
    defaults.insert(QStringLiteral("hidden"), false);
    return defaults;
}

// 把越界或非法的取值收敛回合法范围。
void normalize(QJsonObject &settings)
{
    const QString breed = settings.value(QStringLiteral("breed")).toString();
    if (!kBreeds.contains(breed)) {
        settings.insert(QStringLiteral("breed"), QStringLiteral("black"));
    }

    const QString layout = settings.value(QStringLiteral("keyboardLayout")).toString();
    if (layout != QStringLiteral("auto") && !kLayouts.contains(layout)) {
        settings.insert(QStringLiteral("keyboardLayout"), QStringLiteral("auto"));
    }

    const double scale = settings.value(QStringLiteral("scale")).toDouble(1.0);
    settings.insert(QStringLiteral("scale"), qBound(kMinScale, scale, kMaxScale));

    const int minutes = settings.value(QStringLiteral("autoSwapMinutes")).toInt(30);
    settings.insert(QStringLiteral("autoSwapMinutes"), qBound(kMinAutoSwapMinutes, minutes, kMaxAutoSwapMinutes));

    const int keyboardVolume = settings.value(QStringLiteral("keyboardVolume")).toInt(kMaxVolume);
    settings.insert(QStringLiteral("keyboardVolume"), qBound(0, keyboardVolume, kMaxVolume));
    const int mouseVolume = settings.value(QStringLiteral("mouseVolume")).toInt(kMaxVolume);
    settings.insert(QStringLiteral("mouseVolume"), qBound(0, mouseVolume, kMaxVolume));

    settings.insert(QStringLiteral("systemLanguage"), SettingsStore::detectSystemLanguage());
}

QString configFilePath()
{
    const QString overrideDir = qEnvironmentVariable("CLACK_CONFIG_DIR");
    if (!overrideDir.isEmpty()) return overrideDir + QStringLiteral("/settings.json");
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return dir + QLatin1Char('/') + QStringLiteral("clack-clack") + QLatin1Char('/')
        + QStringLiteral("settings.json");
}

} // namespace

SettingsStore::SettingsStore(QObject *parent)
    : QObject(parent)
    , m_settings(defaultSettings())
    , m_path(configFilePath())
{
    load();
}

QJsonObject SettingsStore::settings() const
{
    return m_settings;
}

QJsonObject SettingsStore::applyPatch(const QJsonObject &patch)
{
    for (auto it = patch.constBegin(); it != patch.constEnd(); ++it) {
        // systemLanguage 由后端探测，不接受前端写入。
        if (it.key() == QStringLiteral("systemLanguage")) {
            continue;
        }
        m_settings.insert(it.key(), it.value());
    }

    normalize(m_settings);
    save();
    return m_settings;
}

void SettingsStore::load()
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        qWarning().noquote() << "[settings] 解析失败，保留默认值:" << m_path;
        return;
    }

    const QJsonObject stored = document.object();
    const QJsonObject defaults = defaultSettings();
    for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it) {
        if (stored.contains(it.key())) {
            m_settings.insert(it.key(), stored.value(it.key()));
        }
    }
    // 允许磁盘上存在默认集合之外的字段，避免升级后丢字段。
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
        if (!m_settings.contains(it.key())) {
            m_settings.insert(it.key(), it.value());
        }
    }

    normalize(m_settings);
}

void SettingsStore::save() const
{
    const QFileInfo info(m_path);
    QDir().mkpath(info.absolutePath());

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning().noquote() << "[settings] 无法写入:" << m_path;
        return;
    }
    file.write(QJsonDocument(m_settings).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        qWarning().noquote() << "[settings] 提交失败:" << m_path;
    }
}

QString SettingsStore::filePath() const
{
    return m_path;
}

QString SettingsStore::detectSystemLanguage()
{
    static const QStringList keys = {
        QStringLiteral("LC_ALL"), QStringLiteral("LC_MESSAGES"), QStringLiteral("LANGUAGE"),
        QStringLiteral("LANG"),
    };

    for (const QString &key : keys) {
        const QString raw = qEnvironmentVariable(key.toLatin1().constData());
        if (raw.isEmpty()) {
            continue;
        }

        const QString first = raw.split(QLatin1Char(':')).first();
        const QString lang = first.split(QLatin1Char('.')).first().split(QLatin1Char('_')).first().toLower();
        if (lang == QStringLiteral("zh") || kLayouts.contains(lang)) {
            return lang;
        }
    }

    return QStringLiteral("en");
}
