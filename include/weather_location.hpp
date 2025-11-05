//weather_location.hpp
#pragma once
#include <QString>

// Minimal API for auto-location integration

// Returns true if user enabled auto-location (flag is stored in a small file under plugin_config).
bool ws_auto_location_enabled();

// Enable/disable auto-location (persists the flag).
void ws_set_auto_location_enabled(bool enabled);

// Try to get current lat/lon now.
// On Windows: prefer WinRT precise location if available/allowed, else fallback to IP.
// On other OSes: IP only.
// Returns true on success and fills lat/lon (as strings), and optional label (city, country).
bool ws_auto_locate_now(QString &latOut, QString &lonOut, QString *labelOut = nullptr);

// Convenience: before each polling tick, call this. If auto-location is enabled,
// it will try to refresh and update the provided lat/lon if successful.
// Returns true if it updated either coordinate.
bool ws_refresh_location_if_enabled(QString &latInOut, QString &lonInOut);
