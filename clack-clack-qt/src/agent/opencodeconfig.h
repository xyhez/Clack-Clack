#pragma once

#include <QByteArray>
#include <QString>

namespace Agent {

/**
 * @brief 本地 OpenCode 服务的连接参数。
 */
struct Endpoint
{
    QString url;
    QString password;

    bool isValid() const;
};

/**
 * @brief 解析 service.json。
 *
 * 只读取需要的两个字段，缺失或格式不对时返回无效端点，不抛异常。
 */
Endpoint parseEndpoint(const QByteArray &json);

/**
 * @brief 共享服务的状态文件路径：`$XDG_STATE_HOME/opencode/service.json`。
 */
QString serviceStatePath();

} // namespace Agent
