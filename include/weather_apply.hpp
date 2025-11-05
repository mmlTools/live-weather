//weather_apply.hpp
#pragma once
#include "weather_state.hpp"

void apply_to_browser_source(const WeatherSettings &s);
void save_and_apply(WeatherSettings &s);

// NEW: called by the timer each tick; refreshes location, fetches weather,
// and writes output.json (no Browser Source reset).
void weather_tick(WeatherSettings &s);
