#pragma once

#include <QUrl>
#include <QWidget>

class Bridge;
class QTimer;
class QWebEnginePage;
class QWebEngineView;

/**
 * @brief 设置窗口：普通带装饰窗口，承载 settings.html。
 *
 * 页面在第一次打开时才加载，避免启动时就多养一个渲染进程；
 * 隐藏后先冻结，长时间不打开再丢弃以释放内存。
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
     * @brief 设置要装载的页面地址，实际加载推迟到首次打开。
     */
    void setPageUrl(const QUrl &url);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void ensureLoaded();

    QWebEngineView *m_view = nullptr;
    QWebEnginePage *m_page = nullptr;
    QTimer *m_discardTimer = nullptr;
    QUrl m_pageUrl;
    bool m_loaded = false;
};
