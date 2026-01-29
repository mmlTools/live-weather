#pragma once
#include "weather_state.hpp"

// Load/save per-profile settings
void ws_load(WeatherSettings &s);
void ws_save(const WeatherSettings &s);
