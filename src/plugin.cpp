/* live-weather - Weather overlay plugin for OBS Studio
   GPLv2-or-later */
#include "weather_common.hpp"
#include "weather_state.hpp"
#include "weather_config.hpp"     // <-- add this
#include "weather_dock.hpp"
#include "weather_apply.hpp"      // save_and_apply(..), weather_tick(..)
#include "weather_location.hpp"   // ws_auto_location_enabled()
#include "seed_defaults.hpp"
#include "weather_themes.hpp"
// No local HTTP server: Browser Source uses OBS local file loading.

#include <obs-module.h>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <algorithm> // std::clamp

// ---------------- Auto-location timer ----------------
// NOTE: We do not poll the weather provider in the plugin.
// The theme's script.js handles fetching weather data.
// We only keep a QTimer for auto-detect location (optional).
static QTimer *g_autoLocTimer = nullptr;

static void update_auto_location_timer()
{
    auto &s = ctx().settings;
    const bool enabled = ws_auto_location_enabled();

    if (!enabled) {
        if (g_autoLocTimer) {
            g_autoLocTimer->stop();
        }
        return;
    }

    if (!g_autoLocTimer) {
        g_autoLocTimer = new QTimer(nullptr);
        QObject::connect(g_autoLocTimer, &QTimer::timeout, [] {
            weather_tick(ctx().settings);
        });
    }

    // Reuse the existing update interval as the auto-location refresh cadence,
    // but tick a little earlier than the theme's weather pull (interval - 5s)
    // so config.json is written before script.js starts its fetch.
    // Minimum 5s to avoid a busy loop.
    const int sec = std::clamp(s.intervalSec - 5, 5, 3600);
    const int ms = sec * 1000;
    g_autoLocTimer->stop();
    g_autoLocTimer->start(ms);
}

extern "C" void weather_rearm_timer_after_settings_change()
{
    // Kept for API compatibility with older builds; now only re-arms auto-location.
    update_auto_location_timer();
}

extern "C" void weather_update_autoloc_timer()
{
    update_auto_location_timer();
}

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME_STR, "en-US")

bool obs_module_load(void)
{
    obs_weather_seed_defaults_once();
    LOGI("[%s] loaded (v%s)", PLUGIN_NAME_STR, PLUGIN_VERSION_STR);

    // Load persisted config into shared context
    ws_load(ctx().settings);   // <-- now visible

    // If user didn't set a resources path yet, default to the module's "themes" directory.
    if (ctx().settings.resourcesPath.trimmed().isEmpty() ||
        !QFileInfo(ctx().settings.resourcesPath.trimmed()).isDir()) {
        const QString themesRoot = default_themes_root_abs();
        if (!themesRoot.isEmpty())
            ctx().settings.resourcesPath = themesRoot;
    }

    // UI: Dock (all settings live inside the dock)
    create_weather_dock();

    // OBS loads modules before the frontend is fully initialized (sources, scenes, etc.).
    // Defer initial apply until OBS reports finished loading.
    static bool appliedOnce = false;
    obs_frontend_add_event_callback(
        [](obs_frontend_event ev, void *) {
            if (ev != OBS_FRONTEND_EVENT_FINISHED_LOADING)
                return;
            if (appliedOnce)
                return;
            appliedOnce = true;

            // Give OBS a tick to finish constructing sources on some platforms.
            QTimer::singleShot(250, [] {
                save_and_apply(ctx().settings);
                update_auto_location_timer();
            });
        },
        nullptr);

    // Start auto-location timer only if the user enabled it.
    update_auto_location_timer();

    return true;
}

void obs_module_unload(void)
{
    if (g_autoLocTimer) {
        g_autoLocTimer->stop();
        delete g_autoLocTimer;
        g_autoLocTimer = nullptr;
    }

    destroy_weather_dock();

    LOGI("[%s] unloaded", PLUGIN_NAME_STR);
}
