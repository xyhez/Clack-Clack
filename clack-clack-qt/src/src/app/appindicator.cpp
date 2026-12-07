#include "app/appindicator.h"

#include <gtk/gtk.h>
#include <libayatana-appindicator/app-indicator.h>

namespace {

const char *const kToggleText = "显示 / 隐藏";
const char *const kSettingsText = "设置…";
const char *const kResetText = "重置位置";
const char *const kQuitText = "退出";

struct Action
{
    std::function<void()> run;
};

void onItemActivated(GtkMenuItem *, gpointer data)
{
    auto *action = static_cast<Action *>(data);
    if (action && action->run) {
        action->run();
    }
}

void destroyAction(gpointer data, GClosure *)
{
    delete static_cast<Action *>(data);
}

GtkWidget *appendItem(GtkWidget *menu, const char *text, std::function<void()> run)
{
    GtkWidget *item = gtk_menu_item_new_with_label(text);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);

    auto *action = new Action;
    action->run = std::move(run);
    g_signal_connect_data(item, "activate", G_CALLBACK(onItemActivated), action, destroyAction,
                          G_CONNECT_DEFAULT);
    return item;
}

} // namespace

bool AppIndicatorTray::init(const std::string &iconName, const std::string &tooltip,
                            const Callbacks &callbacks)
{
    if (!gtk_init_check(nullptr, nullptr)) {
        return false;
    }

    GtkWidget *menu = gtk_menu_new();
    appendItem(menu, kToggleText, callbacks.toggle);
    appendItem(menu, kSettingsText, callbacks.openSettings);
    appendItem(menu, kResetText, callbacks.resetPosition);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    appendItem(menu, kQuitText, callbacks.quit);
    gtk_widget_show_all(menu);

    AppIndicator *indicator = app_indicator_new("clack-clack", iconName.c_str(),
                                                APP_INDICATOR_CATEGORY_APPLICATION_STATUS);
    if (!indicator) {
        return false;
    }

    app_indicator_set_status(indicator, APP_INDICATOR_STATUS_ACTIVE);
    app_indicator_set_icon_full(indicator, iconName.c_str(), tooltip.c_str());
    app_indicator_set_menu(indicator, GTK_MENU(menu));
    return true;
}

void AppIndicatorTray::pump()
{
    gtk_main_iteration_do(FALSE);
}
