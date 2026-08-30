//weather_apply.hpp
#pragma once
#include "weather_state.hpp"

bool apply_to_browser_source(WeatherSettings &s);
bool save_and_apply(WeatherSettings &s);

// Writes config.json next to the currently selected theme's index.html.
// Theme script.js is responsible for pulling weather data; the plugin only
// outputs configuration (provider, units, language, location, etc.).
bool write_theme_config_json(const WeatherSettings &s);
