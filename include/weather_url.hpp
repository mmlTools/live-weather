//weather_url.hpp
#pragma once
#include <QString>

struct WeatherSettings;

// Build final HTTP URL used by the Browser Source, e.g.
// http://127.0.0.1:8085/themes/<theme>/index.html?interval=15
QString build_overlay_url(const WeatherSettings &s);
