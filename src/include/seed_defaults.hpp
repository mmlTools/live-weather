// seed_defaults.hpp
#pragma once

// Idempotent: ensures default assets exist (themes, locales).
// Tries to seed into the global OBS data folder first:
//   <obs_root>/data/obs-plugins/live-weather
// If that fails (e.g., not writable), falls back to per-user:
//   %APPDATA%/obs-studio/plugin_config/live-weather
void obs_weather_seed_defaults_once();
