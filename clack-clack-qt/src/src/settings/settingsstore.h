#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

/**
 * @brief 设置读写与持久化。
 *
 * 字段与取值来自前端 event chunk 的默认设置对象与各选项表：
 * keyboardLayout 取 auto 或 us/gb/fr/de/ja/ko/ru/es/uk，
 * language 取 auto 或 zh/en/fr/de/ja/ko/ru/es/uk，
 * keyboardTone 取 mahjong/mx-clear/mx-blue，mouseTone 取 crisp/g502，
 * 音量为 0 至 100 的整数，streamBackground 取 transparent 或 green。
 *
 * 持久化文件与 Tauri 实现共用同一路径，便于两套实现共享用户设置。
 */
class SettingsStore : public QObject
{
    Q_OBJECT

public:
    explicit SettingsStore(QObject *parent = nullptr);

    /**
     * @brief 当前完整设置。
     */
    QJsonObject settings() const;

    /**
     * @brief 合并补丁、归一化并持久化。
     * @param patch 需要覆盖的字段；systemLanguage 由后端探测，拒绝写入。
     * @return 合并并归一化后的完整设置。
     */
    QJsonObject applyPatch(const QJsonObject &patch);

    /**
     * @brief 从磁盘重新读取；文件不存在或损坏时保留默认值。
     */
    void load();

    /**
     * @brief 写回磁盘，失败时输出警告但不中断。
     */
    void save() const;

    /**
     * @brief 持久化文件路径。
     */
    QString filePath() const;

    /**
     * @brief 探测系统语言，取值为 zh 或前端支持的布局语言。
     */
    static QString detectSystemLanguage();

private:
    QJsonObject m_settings;
    QString m_path;
};
