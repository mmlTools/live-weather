// weather_common.hpp
#pragma once
#include <obs-module.h>
#include <obs-frontend-api.h>

// Tiny logging helpers
#define LOGI(...) blog(LOG_INFO,    __VA_ARGS__)
#define LOGW(...) blog(LOG_WARNING, __VA_ARGS__)
#define LOGE(...) blog(LOG_ERROR,   __VA_ARGS__)

// Constants (config section & dock id)
static constexpr const char* CFG_SECTION = "obs_weather";
static constexpr const char* DOCK_ID     = "obs_weather_dock";

// CString → QString helper (safe for null)
#include <QString>
inline QString qstr(const char *s) { return s ? QString::fromUtf8(s) : QString(); }
