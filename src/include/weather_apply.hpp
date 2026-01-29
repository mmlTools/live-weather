//weather_apply.hpp
#pragma once
#include "weather_state.hpp"

void apply_to_browser_source(const WeatherSettings &s);
void save_and_apply(WeatherSettings &s);

// Writes config.json next to the currently selected theme's index.html.
// Theme script.js is responsible for pulling OpenWeather; the plugin only
// outputs configuration (api key, units, language, location, etc.).
void write_theme_config_json(const WeatherSettings &s);

// Called by the auto-location loop (only when enabled). Updates lat/lon and
// re-writes config.json when location changes. No OpenWeather polling.
void weather_tick(WeatherSettings &s);
