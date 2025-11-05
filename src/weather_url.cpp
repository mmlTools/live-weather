#include "weather_url.hpp"
#include "weather_state.hpp"   // WeatherSettings
#include "server.hpp"          // weather_server_port()
#include "weather_common.hpp"  // LOGI

#include <QUrl>
#include <QUrlQuery>

QString build_overlay_url(const WeatherSettings &s)
{
    const int portRunning = weather_server_port();
    const int p = (portRunning > 0 ? portRunning : (s.webPort > 0 ? s.webPort : 8085));

    const QString base = QString("http://127.0.0.1:%1").arg(p);
    const QString idx  = QString("/themes/%1/index.html").arg(s.themeId);

    QUrl url(base + idx);
    QUrlQuery q;
    q.addQueryItem("interval", QString::number(s.intervalSec));
    url.setQuery(q);

    const QString finalUrl = url.toString(QUrl::FullyEncoded);
    LOGI("[obs-weather] Overlay URL -> %s", finalUrl.toUtf8().constData());
    return finalUrl;
}
