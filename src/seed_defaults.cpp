#include <obs-module.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#ifdef ENABLE_EMBEDDED_DEFAULTS
  // From CMake embed step:
  //   HAVE_index_html, index_html, etc.
  //   HAVE_style_css,  style_css,  etc.
  //   HAVE_script_js,  script_js,  etc.
  //   HAVE_theme_settings_json, theme_settings_json
  //   HAVE_manifest_ini, manifest_ini
  //   HAVE_en_US_ini,    en_US_ini
  //   HAVE_ro_RO_ini,    ro_RO_ini
  #include "embedded_assets.hpp"
#endif

#if defined(_WIN32)
  #include <windows.h>
#endif

namespace fs = std::filesystem;

// ---------- Helpers: paths ----------

// Per-user writable config
static fs::path get_user_plugin_config_dir()
{
#if defined(_WIN32)
    const char* appdata = std::getenv("APPDATA");
    if (!appdata) return {};
    return fs::path(appdata) / "obs-studio" / "plugin_config" / "live-weather";
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return fs::path(home) / "Library" / "Application Support" / "obs-studio" / "plugin_config" / "live-weather";
#else
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return fs::path(home) / ".config" / "obs-studio" / "plugin_config" / "live-weather";
#endif
}

// Derive <obs_root>/data/obs-plugins/live-weather from the DLL location:
//   <obs_root>/obs-plugins/64bit/live-weather.dll  →  <obs_root>/data/obs-plugins/live-weather
static fs::path get_global_data_dir_from_dll()
{
#if defined(_WIN32)
    HMODULE hmod = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(&get_global_data_dir_from_dll),
                            &hmod)) {
        return {};
    }

    char dllPath[MAX_PATH];
    DWORD n = GetModuleFileNameA(hmod, dllPath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return {};

    fs::path p(dllPath);
    auto obsPlugins64 = p.parent_path();     // .../obs-plugins/64bit
    auto obsPlugins   = obsPlugins64.parent_path(); // .../obs-plugins
    auto obsRoot      = obsPlugins.parent_path();   // .../<obs_root>

    return obsRoot / "data" / "obs-plugins" / "live-weather";
#else
    return {}; // On non-Windows, prefer per-user path directly
#endif
}

// ---------- Helpers: IO ----------

static bool write_text_if_missing(const fs::path& p, const std::string& s)
{
    std::error_code ec;
    if (fs::exists(p, ec))
        return true;

    fs::create_directories(p.parent_path(), ec);
    if (ec) {
        blog(LOG_WARNING, "[live-weather] mkdir failed: %s (%s)",
            p.parent_path().string().c_str(), ec.message().c_str());
        return false;
    }

    std::ofstream o(p, std::ios::binary);
    if (!o) {
        blog(LOG_WARNING, "[live-weather] open for write failed: %s", p.string().c_str());
        return false;
    }
    o.write(s.data(), static_cast<std::streamsize>(s.size()));
    if (!o.good()) {
        blog(LOG_WARNING, "[live-weather] write failed: %s", p.string().c_str());
        return false;
    }
    return true;
}

static bool seed_default_theme(const fs::path& theme_root)
{
#ifndef ENABLE_EMBEDDED_DEFAULTS
    (void)theme_root;
    return false;
#else
    using namespace obs_weather_embedded;
    bool ok_any = false;

#ifdef HAVE_index_html
    ok_any |= write_text_if_missing(theme_root / "index.html", std::string(index_html));
#else
    blog(LOG_INFO, "[live-weather] No embedded theme file: index.html");
#endif

#ifdef HAVE_style_css
    ok_any |= write_text_if_missing(theme_root / "style.css", std::string(style_css));
#else
    blog(LOG_INFO, "[live-weather] No embedded theme file: style.css");
#endif

#ifdef HAVE_script_js
    ok_any |= write_text_if_missing(theme_root / "script.js", std::string(script_js));
#else
    blog(LOG_INFO, "[live-weather] No embedded theme file: script.js");
#endif

#ifdef HAVE_theme_settings_json
    ok_any |= write_text_if_missing(theme_root / "theme-settings.json", std::string(theme_settings_json));
#else
    blog(LOG_INFO, "[live-weather] No embedded theme file: theme-settings.json");
#endif

#ifdef HAVE_manifest_ini
    ok_any |= write_text_if_missing(theme_root / "manifest.ini", std::string(manifest_ini));
#else
    blog(LOG_INFO, "[live-weather] No embedded theme file: manifest.ini");
#endif

    return ok_any;
#endif
}

static bool seed_locales(const fs::path& locale_root)
{
#ifndef ENABLE_EMBEDDED_DEFAULTS
    (void)locale_root;
    return false;
#else
    using namespace obs_weather_embedded;
    bool ok_any = false;

#ifdef HAVE_en_US_ini
    ok_any |= write_text_if_missing(locale_root / "en-US.ini", std::string(en_US_ini));
#else
    blog(LOG_INFO, "[live-weather] No embedded locale: en-US.ini");
#endif

#ifdef HAVE_ro_RO_ini
    ok_any |= write_text_if_missing(locale_root / "ro-RO.ini", std::string(ro_RO_ini));
#else
    blog(LOG_INFO, "[live-weather] No embedded locale: ro-RO.ini");
#endif

    return ok_any;
#endif
}

static bool seed_into_root(const fs::path& root, const char* tag)
{
    if (root.empty()) return false;

    std::error_code ec;
    fs::create_directories(root / "themes" / "default", ec);
    fs::create_directories(root / "locale", ec);

    bool any_theme  = seed_default_theme(root / "themes" / "default");
    bool any_locale = seed_locales(root / "locale");

    if (any_theme || any_locale) {
        blog(LOG_INFO, "[live-weather] Seeded defaults to %s: %s", tag, root.string().c_str());
    } else {
        blog(LOG_INFO, "[live-weather] Nothing to seed at %s (already present?): %s", tag, root.string().c_str());
    }
    return any_theme || any_locale;
}

// ---------- Public entry ----------

void obs_weather_seed_defaults_once()
{
    // 1) Try global OBS data folder derived from DLL path (Windows)
    if (seed_into_root(get_global_data_dir_from_dll(), "global"))
        return;

    // 2) Fallback to per-user writable config
    fs::path user_root = get_user_plugin_config_dir();
    if (user_root.empty()) {
        blog(LOG_WARNING, "[live-weather] Could not resolve per-user config directory.");
        return;
    }
    seed_into_root(user_root, "per-user");
}
