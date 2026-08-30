/* live-weather - Weather overlay plugin for OBS Studio
   GPLv2-or-later */
#include "weather_common.hpp"
#include "weather_state.hpp"
#include "weather_config.hpp" // <-- add this
#include "weather_dock.hpp"
#include "weather_apply.hpp"
#include "weather_location.hpp" // ws_auto_location_enabled()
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
	// Save & Apply is the only configuration write path. Auto-location runs
	// from the dock and stages its result in memory, so no background timer may
	// rewrite config.json behind the user's back.
	if (g_autoLocTimer)
		g_autoLocTimer->stop();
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
	ws_load(ctx().settings); // <-- now visible

	// If user didn't set a resources path yet, default to the module's "themes" directory.
	if (ctx().settings.resourcesPath.trimmed().isEmpty() ||
	    !QFileInfo(ctx().settings.resourcesPath.trimmed()).isDir()) {
		const QString themesRoot = default_themes_root_abs();
		if (!themesRoot.isEmpty())
			ctx().settings.resourcesPath = themesRoot;
	}

	// UI: Dock (all settings live inside the dock)
	create_weather_dock();

	// Applying is always explicit; the compatibility timer remains disabled.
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
