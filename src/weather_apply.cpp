#include "weather_common.hpp"
#include "weather_apply.hpp"
#include "weather_config.hpp"
#include "weather_location.hpp"
#include "server.hpp"

#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QDateTime>

#include <curl/curl.h>
#include <string>

// Fallbacks in case CMake defs didn't make it in (paranoid but harmless)
#ifndef PLUGIN_NAME_STR
#define PLUGIN_NAME_STR "obs-weather-plugin"
#endif
#ifndef PLUGIN_VERSION_STR
#define PLUGIN_VERSION_STR "0.1.0"
#endif

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

// Absolute path to module data file (resolves to full path under OBS data)
static QString moduleFileAbs(const QString &relPath)
{
    char *path = obs_module_file(relPath.toUtf8().constData());
    const QString p = QString::fromUtf8(path ? path : "");
    if (path) bfree(path);
    return QFileInfo(p).absoluteFilePath();
}

// libcurl write callback
static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    auto *buf = static_cast<std::string*>(userdata);
    buf->append(ptr, size * nmemb);
    return size * nmemb;
}

static bool http_get_string(const std::string &url, std::string &out, long *httpCode = nullptr)
{
    CURL *h = curl_easy_init();
    if (!h) return false;
    out.clear();

    std::string ua = std::string(PLUGIN_NAME_STR) + "/" + PLUGIN_VERSION_STR;
    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_USERAGENT, ua.c_str());
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 10L);

    LOGI("[obs-weather] Fetching: %s", url.c_str());

    CURLcode rc = curl_easy_perform(h);
    long code = 0; curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(h);

    if (httpCode) *httpCode = code;

    if (rc == CURLE_OK && (code / 100 == 2)) {
        LOGI("[obs-weather] Fetch OK (HTTP %ld, %zu bytes)", code, out.size());
        return true;
    } else {
        LOGW("[obs-weather] Fetch FAIL (rc=%d, HTTP %ld)", (int)rc, code);
        return false;
    }
}

// Build OpenWeather API URL
static std::string build_ow_url(const WeatherSettings &s)
{
    // https://api.openweathermap.org/data/2.5/weather?lat=...&lon=...&appid=...&units=...&lang=...
    QUrl u("https://api.openweathermap.org/data/2.5/weather");
    QUrlQuery q;
    q.addQueryItem("lat",   s.lat);
    q.addQueryItem("lon",   s.lon);
    q.addQueryItem("appid", s.apiKey);
    q.addQueryItem("units", s.units);
    q.addQueryItem("lang",  s.lang);
    u.setQuery(q);
    return u.toString(QUrl::FullyEncoded).toStdString();
}

// Fetch weather JSON and augment with timestamp + coords
static bool fetch_weather_json(const WeatherSettings &s, QJsonDocument &outDoc)
{
    if (s.apiKey.isEmpty() || s.lat.isEmpty() || s.lon.isEmpty())
        return false;

    std::string body; long code = 0;
    const std::string url = build_ow_url(s);
    if (!http_get_string(url, body, &code)) {
        // Already logged by http_get_string
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(body));
    if (doc.isNull() || (!doc.isObject() && !doc.isArray())) {
        LOGW("[obs-weather] Invalid JSON from OpenWeather");
        return false;
    }

    QJsonObject root;
    root["source"]     = QString("openweather");
    root["fetched_at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    root["lat"]        = s.lat;
    root["lon"]        = s.lon;
    root["units"]      = s.units;
    root["lang"]       = s.lang;

    if (doc.isObject()) {
        root["data"] = doc.object();
    } else if (doc.isArray()) {
        root["data"] = QJsonValue(doc.array());
    } else {
        root["data"] = QJsonObject();
    }

    outDoc = QJsonDocument(root);
    return true;
}

// Per-user writable base for runtime files (fallback when theme dir is read-only)
static QString userCacheBase(const QString &themeId)
{
#if defined(_WIN32)
    const char* appdata = std::getenv("APPDATA");
    if (!appdata) return {};
    return QDir::toNativeSeparators(QString::fromLocal8Bit(appdata))
        + "/obs-studio/plugin_config/obs-weather-plugin/runtime/" + themeId;
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return QString::fromLocal8Bit(home)
        + "/Library/Application Support/obs-studio/plugin_config/obs-weather-plugin/runtime/" + themeId;
#else
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return QString::fromLocal8Bit(home)
        + "/.config/obs-studio/plugin_config/obs-weather-plugin/runtime/" + themeId;
#endif
}

struct OutputTarget {
    QString jsonPathAbs;  // main JSON the theme reads (./output.json)
};

// Choose output target: prefer alongside the theme; else per-user fallback.
static OutputTarget choose_output_target(const QString &themeId)
{
    const QString themeDir = moduleFileAbs(QString("themes/%1").arg(themeId));
    const QString primaryJson = QDir(themeDir).absoluteFilePath("output.json");

    // Probe write permissions in theme dir
    bool canWrite = false;
    if (QDir().mkpath(themeDir)) {
        QFile test(primaryJson + ".testwrite");
        if (test.open(QIODevice::WriteOnly)) {
            canWrite = true;
            test.close();
            QFile::remove(test.fileName());
        }
    }

    OutputTarget t;
    if (canWrite) {
        t.jsonPathAbs = primaryJson;
    } else {
        const QString base = userCacheBase(themeId);
        QDir().mkpath(base);
        t.jsonPathAbs = QDir(base).absoluteFilePath("output.json");
    }
    return t;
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

    QFile::remove(destPath); // Windows needs explicit remove before rename sometimes
    if (!QFile::rename(tmp, destPath)) {
        LOGW("[obs-weather] Rename failed: %s", destPath.toUtf8().constData());
        QFile::remove(tmp);
        return false;
    }
    return true;
}

// Build pure HTTP URL: http://127.0.0.1:<port>/themes/<theme>/index.html
static QString build_http_overlay_url(const WeatherSettings &s) {
    const int portRunning = weather_server_port();
    const int p = (portRunning > 0 ? portRunning : (s.webPort > 0 ? s.webPort : 8085));
    const QString base = QString("http://127.0.0.1:%1").arg(p);
    const QString idx  = QString("/themes/%1/index.html").arg(s.themeId);
    return (base + idx);
}

// -----------------------------------------------------------------------------
// Public API
// -----------------------------------------------------------------------------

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

    // Ensure we have a valid output.json path (write-side location)
    (void)choose_output_target(s.themeId);

    const QString httpUrl = build_http_overlay_url(s); // no query params

    obs_data_t *settings = obs_source_get_settings(src);
    obs_data_set_bool(settings, "is_local_file", false);
    obs_data_set_string(settings, "url", httpUrl.toUtf8().constData());
    obs_source_update(src, settings);
    obs_data_release(settings);
    obs_source_release(src);

    LOGI("[obs-weather] Browser Source '%s' -> %s",
         s.browserSourceName.toUtf8().constData(), httpUrl.toUtf8().constData());
}

void save_and_apply(WeatherSettings &s)
{
    // Persist settings and set Browser Source URL (pure HTTP)
    ws_save(s);
    apply_to_browser_source(s);
}

// Timer-driven: refresh location (if enabled), fetch weather, write ONLY output.json
void weather_tick(WeatherSettings &s)
{
    // 1) Refresh location if auto-locate is enabled
    if (ws_refresh_location_if_enabled(s.lat, s.lon)) {
        ws_save(s); // persist new coordinates for UI/next runs
        // No need to reset Browser Source: HTTP URL stays the same.
    }

    // 2) Fetch weather JSON
    QJsonDocument doc;
    if (!fetch_weather_json(s, doc)) {
        // Keep last data; overlay will continue showing previous values.
        return;
    }

    // 3) Decide output path (same logic as when we applied)
    const OutputTarget tgt = choose_output_target(s.themeId);

    // 4) Write JSON atomically (ONLY JSON; no JS)
    const QByteArray jsonBytes = doc.toJson(QJsonDocument::Compact);
    if (!write_atomic_file(tgt.jsonPathAbs, jsonBytes)) {
        LOGW("[obs-weather] Failed to write %s", tgt.jsonPathAbs.toUtf8().constData());
    }
}
