/* obs-weather-plugin - Weather overlay plugin for OBS Studio
   GPLv2-or-later */
#include "weather_common.hpp"
#include "weather_state.hpp"
#include "weather_config.hpp"     // <-- add this
#include "weather_dock.hpp"
#include "weather_apply.hpp"      // save_and_apply(..), weather_tick(..)
#include "seed_defaults.hpp"
#include "server.hpp"

#include <obs-module.h>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <algorithm> // std::clamp

// ---------------- Poll timer ----------------
static QTimer *g_pollTimer = nullptr;

static void arm_poll_timer() {
    auto &s = ctx().settings;

    if (!g_pollTimer) {
        g_pollTimer = new QTimer(nullptr);
        QObject::connect(g_pollTimer, &QTimer::timeout, []{
            weather_tick(ctx().settings);
        });
    }

    const int ms = std::clamp(s.intervalSec, 5, 3600) * 1000;
    g_pollTimer->stop();
    g_pollTimer->start(ms);
}

extern "C" void weather_rearm_timer_after_settings_change() {
    arm_poll_timer();
}

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME_STR, "en-US")

bool obs_module_load(void)
{
    obs_weather_seed_defaults_once();
    LOGI("[%s] loaded (v%s)", PLUGIN_NAME_STR, PLUGIN_VERSION_STR);

    // Load persisted config into shared context
    ws_load(ctx().settings);   // <-- now visible

    // Resolve docRoot as the folder that contains "/themes"
    auto moduleFileAbs = [](const QString &relPath) -> QString {
        char *path = obs_module_file(relPath.toUtf8().constData());
        const QString p = QString::fromUtf8(path ? path : "");
        if (path) bfree(path);
        return QFileInfo(p).absoluteFilePath();
    };

    QString indexAbs = moduleFileAbs("themes/default/index.html");
    QString docRoot;
    if (QFileInfo(indexAbs).exists()) {
        // indexAbs = <docRoot>/themes/default/index.html  -> climb two dirs to get <docRoot>
        QDir dir = QFileInfo(indexAbs).dir();   // .../themes/default
        dir.cdUp();                             // .../themes
        dir.cdUp();                             // <docRoot>
        docRoot = dir.absolutePath();
    } else {
        // Fallback
        char *rootC = obs_module_file("");
        docRoot = QString::fromUtf8(rootC ? rootC : "");
        if (rootC) bfree(rootC);
    }
    LOGI("[obs-weather] resolved docRoot: %s", docRoot.toUtf8().constData());

    if (ctx().settings.webPort <= 0) ctx().settings.webPort = 8085;

    const int bound = weather_server_start(docRoot, ctx().settings.webPort);
    if (!bound) {
        LOGW("[obs-weather] Could not start local HTTP server; overlay will not load over HTTP");
    } else if (bound != ctx().settings.webPort) {
        LOGI("[obs-weather] Port adjusted to %d (requested %d)", bound, ctx().settings.webPort);
        ctx().settings.webPort = bound; // keep the actual port for building URLs
        ws_save(ctx().settings);        // <-- now visible
    }

    // UI: Dock + Tools menu item
    create_weather_dock();
    obs_frontend_add_tools_menu_item("Weather Settings…",
        [](void*) { open_weather_settings_dialog(); }, nullptr);

    // Initial Browser Source URL -> HTTP server
    save_and_apply(ctx().settings);

    // Start periodic polling
    arm_poll_timer();

    return true;
}

void obs_module_unload(void)
{
    if (g_pollTimer) {
        g_pollTimer->stop();
        delete g_pollTimer;
        g_pollTimer = nullptr;
    }

    destroy_weather_dock();
    weather_server_stop();

    LOGI("[%s] unloaded", PLUGIN_NAME_STR);
}
