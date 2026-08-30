#ifdef _WIN32
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Devices.Geolocation.h>
#include <QString>
#include <functional>
#include <thread>

using namespace winrt;
using namespace Windows::Devices::Geolocation;
using namespace Windows::Foundation;

static bool winloc_try_request_access(GeolocationAccessStatus& out)
{
    try {
        init_apartment(apartment_type::multi_threaded);
        out = Geolocator::RequestAccessAsync().get();
        return true;
    } catch (...) {
        return false;
    }
}

bool winloc_is_available()
{
    GeolocationAccessStatus status = GeolocationAccessStatus::Unspecified;
    if (!winloc_try_request_access(status))
        return false;
    return status == GeolocationAccessStatus::Allowed;
}

void winloc_fetch_async(std::function<void(QString, QString, QString, QString)> cb)
{
    std::thread([cb]() {
        try {
            init_apartment(apartment_type::multi_threaded);

            auto status = Geolocator::RequestAccessAsync().get();
            if (status != GeolocationAccessStatus::Allowed) {
                cb({}, {}, {}, QStringLiteral("Windows location access denied or disabled"));
                return;
            }

            Geolocator geo;
            geo.DesiredAccuracy(PositionAccuracy::High);

            auto pos = geo.GetGeopositionAsync().get();
            auto coord = pos.Coordinate().Point().Position();

            const QString lat = QString::number(coord.Latitude,  'f', 6);
            const QString lon = QString::number(coord.Longitude, 'f', 6);
            cb(lat, lon, QString(), QString());
        } catch (const winrt::hresult_error& e) {
            cb({}, {}, {}, QString::fromWCharArray(e.message().c_str()));
        } catch (...) {
            cb({}, {}, {}, QStringLiteral("Unknown Windows location error"));
        }
    }).detach();
}
#endif
