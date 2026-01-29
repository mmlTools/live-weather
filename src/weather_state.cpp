#include "weather_state.hpp"

// Optional: seed sensible defaults so the plugin behaves well on first run
static WeatherContext make_default_ctx() {
    WeatherContext c;
    c.settings.themeId            = "default";
    c.settings.resourcesPath      = ""; // resolved to module 'themes' folder at runtime if empty
    c.settings.browserSourceName  = "Weather Overlay";
    c.settings.units              = "metric";
    c.settings.lang               = "en";
    c.settings.intervalSec        = 15;    // clamped later by timer code
    return c;
}

static WeatherContext g_ctx = make_default_ctx();

WeatherContext& ctx() {
    return g_ctx;
}
