#pragma once

#include <QString>

namespace Agent {

/**
 * @brief 在终端里打开指定 OpenCode 会话。
 *
 * 通过 `opencode --session <id>` 新开一个 TUI，工作目录取会话所属目录。
 * 终端优先取环境变量 `CLACK_AGENT_TERMINAL`，否则按
 * x-terminal-emulator / deepin-terminal / xterm 的顺序回退。
 */
class SessionLauncher
{
public:
    /**
     * @brief 启动终端并载入会话。
     * @param sessionID  OpenCode 会话 ID。
     * @param directory  会话所属目录，空时用用户主目录。
     * @param error      失败时的原因，可为 nullptr。
     */
    static bool open(const QString &sessionID, const QString &directory, QString *error = nullptr);

    /**
     * @brief 当前选中的终端程序，找不到时为空。
     */
    static QString terminalProgram();
};

} // namespace Agent
