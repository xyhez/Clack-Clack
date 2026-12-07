#pragma once

#include <QUrl>
#include <QWidget>

class Bridge;
class QWebEngineView;

/**
 * @brief 设置窗口：普通带装饰窗口，承载 settings.html。
 *
 * 初始隐藏，由托盘菜单或前端请求打开；关闭时只隐藏不销毁。
 * 页面通过独立的 Bridge 实例与后端交互，并监听 panel-status 事件。
 */
class SettingsWindow : public QWidget
{
    Q_OBJECT

public:
    /**
     * @param bridge     该窗口专用的命令与事件桥。
     * @param shimScript 按窗口 label 生成的注入脚本。
     * @param parent     父窗口。
     */
    SettingsWindow(Bridge *bridge, const QString &shimScript, QWidget *parent = nullptr);

    /**
     * @brief 显示并置顶设置窗口。
     */
    void open();

    /**
     * @brief 设置要装载的页面地址。
     */
    void setPageUrl(const QUrl &url);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QWebEngineView *m_view = nullptr;
    QUrl m_pageUrl;
};
