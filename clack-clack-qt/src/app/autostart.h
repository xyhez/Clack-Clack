#pragma once

#include <QObject>
#include <QString>

/**
 * @brief 开机自启管理。
 *
 * 通过 XDG 自动启动目录下的 .desktop 文件实现，不依赖桌面环境特定接口。
 */
class Autostart : public QObject
{
    Q_OBJECT

public:
    explicit Autostart(QObject *parent = nullptr);

    /**
     * @brief 当前是否已启用开机自启。
     */
    bool isEnabled() const;

    /**
     * @brief 启用或关闭开机自启。
     * @return 写入或删除成功返回 true。
     */
    bool setEnabled(bool enabled);

    /**
     * @brief 自动启动项文件路径。
     */
    QString filePath() const;

private:
    QString m_path;
};
