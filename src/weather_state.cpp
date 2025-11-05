#include "weather_state.hpp"

// Optional: seed sensible defaults so the plugin behaves well on first run
static WeatherContext make_default_ctx() {
    WeatherContext c;
    c.settings.themeId            = "default";
    c.settings.browserSourceName  = "Weather Overlay";
    c.settings.units              = "metric";
    c.settings.lang               = "en";
    c.settings.intervalSec        = 15;    // clamped later by timer code
    c.settings.webPort            = 8085;  // default HTTP port
    return c;
}

static WeatherContext g_ctx = make_default_ctx();

WeatherContext& ctx() {
    return g_ctx;
}
