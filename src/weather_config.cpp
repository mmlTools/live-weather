#include "weather_common.hpp"
#include "weather_config.hpp"
#include <util/config-file.h>
#include <QRegularExpression>

static QString extractThemeIdFromOverlayUrl(const QString &overlayUrl)
{
    // Try to find ".../themes/<themeId>/index.html"
    // Be tolerant for slashes and backslashes
    QRegularExpression rx(R"(([/\\])themes\1([^/\\]+)\1index\.html$)",
                          QRegularExpression::CaseInsensitiveOption);
    auto m = rx.match(overlayUrl.trimmed());
    return m.hasMatch() ? m.captured(2) : QString();
}

void ws_load(WeatherSettings &s)
{
    config_t *cfg = obs_frontend_get_profile_config();
    if (!cfg) return;

    s.apiKey  = qstr(config_get_string(cfg, CFG_SECTION, "api_key"));
    s.lat     = qstr(config_get_string(cfg, CFG_SECTION, "lat"));
    s.lon     = qstr(config_get_string(cfg, CFG_SECTION, "lon"));
    s.units   = qstr(config_get_string(cfg, CFG_SECTION, "units"));
    s.lang    = qstr(config_get_string(cfg, CFG_SECTION, "lang"));
    s.browserSourceName = qstr(config_get_string(cfg, CFG_SECTION, "browser_source_name"));
    s.intervalSec = (int)config_get_int(cfg, CFG_SECTION, "interval_sec");

    // NEW: themeId (preferred)
    s.themeId = qstr(config_get_string(cfg, CFG_SECTION, "theme_id"));

    // --- Migration helpers for older configs ---
    // Older keys we used before:
    const QString oldTheme = qstr(config_get_string(cfg, CFG_SECTION, "theme"));          // css name
    const QString oldOverlay = qstr(config_get_string(cfg, CFG_SECTION, "overlay_url"));  // absolute/relative file/URL

    if (s.themeId.isEmpty()) {
        if (!oldTheme.isEmpty()) {
            // if old theme existed, reuse as folder name
            s.themeId = oldTheme;
        } else if (!oldOverlay.isEmpty()) {
            const auto guess = extractThemeIdFromOverlayUrl(oldOverlay);
            if (!guess.isEmpty()) s.themeId = guess;
        }
    }
    if (s.themeId.isEmpty()) s.themeId = "default";

    if (s.units.isEmpty()) s.units = "metric";
    if (s.lang.isEmpty())  s.lang  = "en";
    if (s.intervalSec <= 0) s.intervalSec = 60;
    if (s.browserSourceName.isEmpty()) s.browserSourceName = "Weather Overlay";
}

void ws_save(const WeatherSettings &s)
{
    config_t *cfg = obs_frontend_get_profile_config();
    if (!cfg) return;

    config_set_string(cfg, CFG_SECTION, "api_key", s.apiKey.toUtf8().constData());
    config_set_string(cfg, CFG_SECTION, "lat",     s.lat.toUtf8().constData());
    config_set_string(cfg, CFG_SECTION, "lon",     s.lon.toUtf8().constData());
    config_set_string(cfg, CFG_SECTION, "units",   s.units.toUtf8().constData());
    config_set_string(cfg, CFG_SECTION, "lang",    s.lang.toUtf8().constData());
    config_set_string(cfg, CFG_SECTION, "browser_source_name", s.browserSourceName.toUtf8().constData());
    config_set_int   (cfg, CFG_SECTION, "interval_sec", s.intervalSec);

    // NEW canonical key
    config_set_string(cfg, CFG_SECTION, "theme_id", s.themeId.toUtf8().constData());

    // Clean up deprecated keys (optional)
    config_remove_value(cfg, CFG_SECTION, "overlay_url");
    config_remove_value(cfg, CFG_SECTION, "theme");

    config_save(cfg);
}
