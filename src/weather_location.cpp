#include "weather_location.hpp"
#include <obs-module.h>

#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <curl/curl.h>
#include <string>
#include <atomic>
#include <thread>
#include <chrono>

// ------------------ small persistence (flag file under plugin_config) ------------------

static QString pluginConfigDir()
{
#if defined(_WIN32)
    const char* appdata = std::getenv("APPDATA");
    if (!appdata) return {};
    return QDir::toNativeSeparators(QString::fromLocal8Bit(appdata)) +
           "/obs-studio/plugin_config/obs-weather-plugin";
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return QString::fromLocal8Bit(home) + "/Library/Application Support/obs-studio/plugin_config/obs-weather-plugin";
#else
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return QString::fromLocal8Bit(home) + "/.config/obs-studio/plugin_config/obs-weather-plugin";
#endif
}

static QString autoFlagPath()
{
    return pluginConfigDir() + "/auto_location.flag";
}

bool ws_auto_location_enabled()
{
    QFile f(autoFlagPath());
    return f.exists();
}

void ws_set_auto_location_enabled(bool enabled)
{
    QDir().mkpath(pluginConfigDir());
    QFile f(autoFlagPath());
    if (enabled) {
        if (!f.exists()) {
            if (f.open(QIODevice::WriteOnly)) {
                f.write("1");
                f.close();
            }
        }
    } else {
        if (f.exists()) f.remove();
    }
}

// ------------------ libcurl helpers ------------------

static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    auto *buf = static_cast<std::string*>(userdata);
    buf->append(ptr, size * nmemb);
    return size * nmemb;
}

// IP geolocation: try a couple endpoints
static bool ip_geolocate(QString &lat, QString &lon, QString *label)
{
    const char* urls[] = {
        "https://ipapi.co/json/",
        "https://ipinfo.io/json",
        "http://ip-api.com/json"
    };

    for (const char* url : urls) {
        CURL *h = curl_easy_init();
        if (!h) break;

        std::string buf;
        std::string ua = std::string("obs-weather-plugin/") + PLUGIN_VERSION_STR;

        curl_easy_setopt(h, CURLOPT_URL, url);
        curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(h, CURLOPT_USERAGENT, ua.c_str());
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 8L);

        CURLcode rc = curl_easy_perform(h);
        long code = 0; curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
        curl_easy_cleanup(h);

        if (rc != CURLE_OK || code/100 != 2) continue;

        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(buf));
        if (!doc.isObject()) continue;
        const QJsonObject o = doc.object();

        if (QString(url).contains("ipapi.co")) {
            auto laV = o.value("latitude"); auto loV = o.value("longitude");
            if (laV.isDouble() && loV.isDouble()) {
                lat = QString::number(laV.toDouble(), 'f', 6);
                lon = QString::number(loV.toDouble(), 'f', 6);
                if (label) *label = QString("%1, %2").arg(o.value("city").toString(), o.value("country_name").toString());
                return true;
            }
        } else if (QString(url).contains("ipinfo.io")) {
            const QString loc = o.value("loc").toString();
            const auto parts = loc.split(',');
            if (parts.size() == 2) {
                lat = parts[0].trimmed();
                lon = parts[1].trimmed();
                if (label) *label = QString("%1, %2").arg(o.value("city").toString(), o.value("country").toString());
                return true;
            }
        } else {
            auto laV = o.value("lat"); auto loV = o.value("lon");
            if (laV.isDouble() && loV.isDouble()) {
                lat = QString::number(laV.toDouble(), 'f', 6);
                lon = QString::number(loV.toDouble(), 'f', 6);
                if (label) *label = QString("%1, %2").arg(o.value("city").toString(), o.value("country").toString());
                return true;
            }
        }
    }
    return false;
}

#ifdef _WIN32
// defined in win_location.cpp
bool winloc_is_available();
void winloc_fetch_async(std::function<void(QString, QString, QString, QString)> cb);
#endif

bool ws_auto_locate_now(QString &latOut, QString &lonOut, QString *labelOut)
{
#ifdef _WIN32
    // Prefer precise Windows location when available; fallback to IP
    if (winloc_is_available()) {
        // Synchronous wrapper via event
        std::atomic<bool> done{false};
        QString la, lo, lab, err;
        winloc_fetch_async([&](QString a, QString b, QString c, QString d){
            la = a; lo = b; lab = c; err = d; done = true;
        });
        // Simple wait (max ~5s)
        for (int i=0; i<500 && !done.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!err.isEmpty() || la.isEmpty() || lo.isEmpty()) {
            // fallback to IP
            if (!ip_geolocate(la, lo, &lab)) return false;
        }
        latOut = la; lonOut = lo; if (labelOut) *labelOut = lab;
        return true;
    }
#endif
    // Non-Windows or Windows no-access: IP
    return ip_geolocate(latOut, lonOut, labelOut);
}

bool ws_refresh_location_if_enabled(QString &latInOut, QString &lonInOut)
{
    if (!ws_auto_location_enabled())
        return false;

    QString la, lo;
    if (!ws_auto_locate_now(la, lo, nullptr))
        return false;

    bool changed = false;
    if (la != latInOut) { latInOut = la; changed = true; }
    if (lo != lonInOut) { lonInOut = lo; changed = true; }
    return changed;
}
