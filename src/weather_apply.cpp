#include "weather_common.hpp"
#include "weather_apply.hpp"
#include "weather_config.hpp"
#include "weather_location.hpp"
#include <thread>

// No local HTTP server.
// Browser Source uses OBS native local file loading.
// Weather fetch + presentation logic is owned by the theme's script.js.


// -----------------------------------------------------------------------------
// Browser Source refresh (equivalent to clicking "Refresh cache of current page").
// OBS exposes this as a button property named "refreshnocache" on Browser Sources.
// -----------------------------------------------------------------------------
static void refresh_browser_source(obs_source_t *src)
{
    if (!src)
        return;

    obs_properties_t *props = obs_source_properties(src);
    if (!props)
        return;

    obs_property_t *btn = obs_properties_get(props, "refreshnocache");
    if (btn) {
        // This triggers the property button callback for the source.
        // (Same technique used by common "refresh browser sources" scripts.)
        obs_property_button_clicked(btn, src);
    }

    obs_properties_destroy(props);
}

// Prevent overlapping auto-location network requests.
static std::atomic_bool g_autoLocInFlight{false};
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

#include "theme_settings.hpp"

#include <QCoreApplication>
#include <QMetaObject>
#include <QSignalBlocker>

#include <atomic>

// Needed because we touch QLineEdit/QLabel methods through QPointer in the dock ctx.
#include <QLineEdit>
#include <QLabel>

// Absolute path to module data file (resolves to full path under OBS data)
static QString moduleFileAbs(const QString &relPath)
{
    char *path = obs_module_file(relPath.toUtf8().constData());
    const QString p = QString::fromUtf8(path ? path : "");
    if (path) bfree(path);
    return QFileInfo(p).absoluteFilePath();
}

// Atomic write (write tmp then rename)
static bool write_atomic_file(const QString &destPath, const QByteArray &bytes)
{
    const QString dir = QFileInfo(destPath).absolutePath();
    QDir().mkpath(dir);

    const QString tmp = destPath + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        LOGW("[obs-weather] Cannot open tmp for write: %s", tmp.toUtf8().constData());
        return false;
    }
    if (f.write(bytes) != bytes.size()) {
        LOGW("[obs-weather] Short write to: %s", tmp.toUtf8().constData());
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.flush();
    f.close();

    QFile::remove(destPath); // Windows sometimes needs explicit remove before rename
    if (!QFile::rename(tmp, destPath)) {
        LOGW("[obs-weather] Rename failed: %s", destPath.toUtf8().constData());
        QFile::remove(tmp);
        return false;
    }
    return true;
}

// Resolve themes root: user-selected folder or module data "themes" folder.
static QString resolve_themes_root_abs(const WeatherSettings &s)
{
    if (!s.resourcesPath.trimmed().isEmpty()) {
        const QString p = QFileInfo(s.resourcesPath.trimmed()).absoluteFilePath();
        if (QFileInfo(p).isDir())
            return p;
    }
    return moduleFileAbs("themes");
}

static QString resolve_theme_dir_abs(const WeatherSettings &s)
{
    const QString root = resolve_themes_root_abs(s);
    return QDir(root).absoluteFilePath(s.themeId.isEmpty() ? QString("default") : s.themeId);
}

static QString resolve_theme_index_abs(const WeatherSettings &s)
{
    return QDir(resolve_theme_dir_abs(s)).absoluteFilePath("index.html");
}

static QString resolve_theme_manifest_abs(const WeatherSettings &s)
{
    return QDir(resolve_theme_dir_abs(s)).absoluteFilePath("manifest.ini");
}

static QString resolve_theme_config_abs(const WeatherSettings &s)
{
    return QDir(resolve_theme_dir_abs(s)).absoluteFilePath("config.json");
}

void write_theme_config_json(const WeatherSettings &s)
{
    QJsonObject cfg;
    cfg["schema_version"] = 2;
    cfg["provider"]   = "open-meteo";
    cfg["location_mode"] = s.locationMode;
    cfg["city"]       = s.city;
    cfg["lat"]        = s.lat;
    cfg["lon"]        = s.lon;
    cfg["units"]      = s.units;
    cfg["lang"]       = s.lang;
    cfg["interval"]   = s.intervalSec;
    cfg["updated_at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    // Optional: merge theme-defined settings (theme-settings.json) as effective values.
    // Theme JS can read them from config.json under the "theme" object.
    {
        const QString themeDir = resolve_theme_dir_abs(s);
        const QString tsPath = theme_settings_path(themeDir);
        QJsonObject tsRoot;
        QString err;
        if (theme_settings_load(tsPath, tsRoot, &err)) {
            const QJsonObject eff = theme_settings_effective_values(tsRoot);
            if (!eff.isEmpty())
                cfg.insert("theme", eff);
        }
    }

    const QJsonDocument doc(cfg);
    const QByteArray bytes = doc.toJson(QJsonDocument::Compact);

    const QString dest = resolve_theme_config_abs(s);
    if (!write_atomic_file(dest, bytes)) {
        LOGW("[obs-weather] Failed to write theme config.json (resources path must be writable): %s", dest.toUtf8().constData());
    }
}

void apply_to_browser_source(const WeatherSettings &s)
{
    if (s.browserSourceName.isEmpty()) {
        LOGW("[obs-weather] No Browser Source name set");
        return;
    }

    obs_source_t *src = obs_get_source_by_name(s.browserSourceName.toUtf8().constData());
    if (!src) {
        LOGW("[obs-weather] Browser Source '%s' not found", s.browserSourceName.toUtf8().constData());
        return;
    }

    const char *sid = obs_source_get_id(src);
    if (strcmp(sid, "browser_source") != 0) {
        LOGW("[obs-weather] Source '%s' is not a Browser Source (id=%s)",
             s.browserSourceName.toUtf8().constData(), sid);
        obs_source_release(src);
        return;
    }

    const QString indexAbs = resolve_theme_index_abs(s);
    const QString manifestAbs = resolve_theme_manifest_abs(s);
    if (!QFileInfo(indexAbs).exists()) {
        LOGW("[obs-weather] Theme index.html not found: %s", indexAbs.toUtf8().constData());
        obs_source_release(src);
        return;
    }
    if (!QFileInfo(manifestAbs).exists()) {
        LOGW("[obs-weather] Theme manifest.ini not found (theme is invalid by spec): %s", manifestAbs.toUtf8().constData());
        obs_source_release(src);
        return;
    }

    // Theme owns styling + weather fetch. We only write config.json.
    write_theme_config_json(s);

    obs_data_t *settings = obs_source_get_settings(src);
    obs_data_set_bool(settings, "is_local_file", true);
    obs_data_set_string(settings, "local_file", indexAbs.toUtf8().constData());
    // Clear URL to avoid confusion (Browser Source ignores it when local file is enabled)
    obs_data_set_string(settings, "url", "");
    obs_source_update(src, settings);
    obs_data_release(settings);

    // Force immediate reload so the new local file + config is visible right away.
    refresh_browser_source(src);
    obs_source_release(src);

    LOGI("[obs-weather] Browser Source '%s' -> local file: %s",
         s.browserSourceName.toUtf8().constData(), indexAbs.toUtf8().constData());
}

void save_and_apply(WeatherSettings &s)
{
    ws_save(s);
    apply_to_browser_source(s);
}

// Timer-driven: refresh location (if enabled), write ONLY config.json
void weather_tick(WeatherSettings &s)
{
    // Auto-detect location ONLY.
    // IMPORTANT: never block the OBS/Qt UI thread. Location detection may do network I/O.
    if (!ws_auto_location_enabled())
        return;

    if (g_autoLocInFlight.exchange(true))
        return; // don't overlap requests

    WeatherSettings *sp = &s;

    std::thread([sp] {
        QString la, lo, label;
        const bool ok = ws_auto_locate_now(la, lo, &label);

        QMetaObject::invokeMethod(QCoreApplication::instance(), [sp, ok, la, lo, label] {
            g_autoLocInFlight.store(false);

            if (!ok || !ws_auto_location_enabled())
                return;

            const bool changed = (la != sp->lat) || (lo != sp->lon) || (!label.isEmpty() && label != sp->city);
            if (!changed)
                return;

            sp->locationMode = "coords";
            sp->lat = la;
            sp->lon = lo;
            if (!label.isEmpty())
                sp->city = label;

            ws_save(*sp);
            write_theme_config_json(*sp);

            // Keep dock UI in sync (block signals to avoid feedback loops)
            auto &c = ctx();
            c.uiUpdating = true;
            if (c.latEdit) {
                QSignalBlocker b(*c.latEdit);
                c.latEdit->setText(la);
            }
            if (c.lonEdit) {
                QSignalBlocker b(*c.lonEdit);
                c.lonEdit->setText(lo);
            }
            if (c.cityEdit && !label.isEmpty()) {
                QSignalBlocker b(*c.cityEdit);
                c.cityEdit->setText(label);
            }
            if (c.cityStatus && !label.isEmpty())
                c.cityStatus->setText(QString("Auto-detect: %1\nlat=%2, lon=%3").arg(label, la, lo));
            c.uiUpdating = false;
        },
        Qt::QueuedConnection);
    }).detach();
}
