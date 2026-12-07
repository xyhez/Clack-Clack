#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>

class QWidget;

/**
 * @brief 处理前端通过 invoke 调用的 plugin:window|* 命令。
 *
 * 前端打包了完整的 @tauri-apps/api 窗口类，实际只会用到其中一小部分。
 * 这里实现常用命令，其余返回安全的默认值并记录一次警告。
 */
class WindowPlugin : public QObject
{
    Q_OBJECT

public:
    /**
     * @param window 目标窗口。
     * @param parent 生命周期管理者。
     */
    explicit WindowPlugin(QWidget *window, QObject *parent = nullptr);

    /**
     * @brief 尝试处理一条 plugin:window|* 命令。
     * @param command 命令名，含前缀。
     * @param args    参数。
     * @param result  输出返回值。
     * @return 已处理返回 true；未识别的命令返回 false。
     */
    bool handle(const QString &command, const QJsonObject &args, QJsonValue *result);

signals:
    /**
     * @brief 前端请求关闭窗口（close 或 destroy）。
     */
    void closeRequested();

private:
    QWidget *m_window = nullptr;
};
