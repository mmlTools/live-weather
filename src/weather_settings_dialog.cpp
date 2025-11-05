#include "weather_settings_dialog.hpp"
#include "weather_state.hpp"
#include "weather_config.hpp"
#include "weather_apply.hpp"
#include "weather_themes.hpp"
#include "weather_common.hpp"
#include "weather_location.hpp"  // auto-location helpers (persist + fetch)

#include <QFormLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QHBoxLayout>
#include <QToolButton>
#include <QLabel>
#include <QCheckBox>
#include <QStringList>
#include <QFileInfo>
#include <QDesktopServices>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <cstring>

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include <curl/curl.h>
#include <thread>

// Fallbacks in case CMake defs didn't make it in (paranoid but harmless)
#ifndef PLUGIN_NAME_STR
#define PLUGIN_NAME_STR "obs-weather-plugin"
#endif
#ifndef PLUGIN_VERSION_STR
#define PLUGIN_VERSION_STR "0.1.0"
#endif

// Re-arm the background poll timer after settings are saved/changed
extern "C" void weather_rearm_timer_after_settings_change();

// ----------------------------- Helpers -----------------------------

static QStringList listBrowserSources()
{
    QStringList names;
    obs_enum_sources(
        [](void *param, obs_source_t *src) -> bool {
            auto *out = static_cast<QStringList*>(param);
            const char *id = obs_source_get_id(src);
            if (id && std::strcmp(id, "browser_source") == 0) {
                const char *nm = obs_source_get_name(src);
                if (nm && *nm)
                    out->push_back(QString::fromUtf8(nm));
            }
            return true;
        }, &names);
    names.sort(Qt::CaseInsensitive);
    return names;
}

static void populateBrowserSources(QComboBox *box, const QString &currentName)
{
    const auto names = listBrowserSources();
    box->clear();
    for (const auto &n : names)
        box->addItem(n, n);
    int idx = box->findData(currentName);
    if (idx >= 0) box->setCurrentIndex(idx);
    else if (box->count() > 0) box->setCurrentIndex(0);
}

static void populateLanguages(QComboBox *box, const QString &current)
{
    struct Lang { const char* label; const char* code; };
    const Lang langs[] = {
        {"Albanian","sq"},{"Afrikaans","af"},{"Arabic","ar"},{"Azerbaijani","az"},
        {"Basque","eu"},{"Belarusian","be"},{"Bulgarian","bg"},{"Catalan","ca"},
        {"Chinese Simplified","zh_cn"},{"Chinese Traditional","zh_tw"},
        {"Croatian","hr"},{"Czech","cz"},{"Danish","da"},{"Dutch","nl"},
        {"English","en"},{"Finnish","fi"},{"French","fr"},{"Galician","gl"},
        {"German","de"},{"Greek","el"},{"Hebrew","he"},{"Hindi","hi"},
        {"Hungarian","hu"},{"Icelandic","is"},{"Indonesian","id"},
        {"Italian","it"},{"Japanese","ja"},{"Korean","kr"},
        {"Kurmanji (Kurdish)","ku"},{"Latvian","la"},{"Lithuanian","lt"},
        {"Macedonian","mk"},{"Norwegian","no"},{"Persian (Farsi)","fa"},
        {"Polish","pl"},{"Portuguese","pt"},{"Português Brasil","pt_br"},
        {"Romanian","ro"},{"Russian","ru"},{"Serbian","sr"},{"Slovak","sk"},
        {"Slovenian","sl"},{"Spanish","es"},{"Swedish","sv"},{"Thai","th"},
        {"Turkish","tr"},{"Ukrainian","uk"},{"Vietnamese","vi"},{"Zulu","zu"}
    };
    box->clear();
    int currentIdx = -1;
    for (int i = 0; i < (int)(sizeof(langs)/sizeof(langs[0])); ++i) {
        box->addItem(QString("%1 (%2)").arg(langs[i].label).arg(langs[i].code),
                     QString::fromUtf8(langs[i].code));
        if (currentIdx == -1 && current.compare(langs[i].code, Qt::CaseInsensitive) == 0)
            currentIdx = i;
    }
    if (currentIdx == -1) {
        const QString lc = current.toLower();
        if (lc == "sp") currentIdx = box->findData("es");
        if (lc == "se") currentIdx = box->findData("sv");
        if (lc == "ua") currentIdx = box->findData("uk");
    }
    if (currentIdx >= 0) box->setCurrentIndex(currentIdx);
}

static void populateThemes(QComboBox *box, const QString &currentThemeId)
{
    box->clear();
    const auto themes = enumerate_themes();
    int currentIdx = -1;
    for (int i = 0; i < themes.size(); ++i) {
        const auto &t = themes[i];
        const QString label = t.valid
            ? QString("%1 - %3")
                .arg(t.name,
                     t.author.isEmpty() ? QString() : QString("by %1").arg(t.author))
            : QString("%1 (incomplete)").arg(t.id);
        box->addItem(label, t.id);
        if (currentIdx == -1 && t.id == currentThemeId) currentIdx = i;
    }
    if (currentIdx >= 0) box->setCurrentIndex(currentIdx);
}

// Absolute path to a module data file/dir (resolves to full path)
static QString moduleAbs(const QString &relPath)
{
    char *p = obs_module_file(relPath.toUtf8().constData());
    const QString raw = QString::fromUtf8(p ? p : "");
    if (p) bfree(p);
    return QFileInfo(raw).absoluteFilePath();
}

// ---- libcurl helpers ----
static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    auto *buf = static_cast<std::string*>(userdata);
    buf->append(ptr, size * nmemb);
    return size * nmemb;
}

static std::string curl_escape_str(CURL *h, const std::string &s)
{
    char *esc = curl_easy_escape(h, s.c_str(), (int)s.size());
    if (!esc) return {};
    std::string out = esc;
    curl_free(esc);
    return out;
}

// ----------------------------- Dialog -----------------------------

WeatherSettingsDialog::WeatherSettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Weather Settings");
    setAttribute(Qt::WA_DeleteOnClose);

    auto &s = ctx().settings;
    auto *form = new QFormLayout(this);

    // --- City search (Nominatim via curl) ---
    auto *cityRow  = new QWidget(this);
    auto *cityRowL = new QHBoxLayout(cityRow);
    cityRowL->setContentsMargins(0,0,0,0);

    auto *cityEdit   = new QLineEdit(cityRow);
    cityEdit->setPlaceholderText("e.g. New York, Paris, Zalău");
    auto *citySearch = new QPushButton("Search", cityRow);

    auto *cityStatus = new QLabel(this);
    cityStatus->setTextFormat(Qt::PlainText);
    cityStatus->setWordWrap(true);
    cityStatus->setStyleSheet("color:#888; font-size:11px;");

    cityRowL->addWidget(cityEdit, 1);
    cityRowL->addWidget(citySearch, 0);
    form->addRow("City (search)", cityRow);
    form->addRow("", cityStatus);

    // --- API Key with show/hide ---
    auto *apiRow = new QWidget(this);
    auto *apiRowL = new QHBoxLayout(apiRow);
    apiRowL->setContentsMargins(0,0,0,0);

    auto *api   = new QLineEdit(s.apiKey, apiRow);
    api->setEchoMode(QLineEdit::Password);
    auto *toggle = new QToolButton(apiRow);
    toggle->setText("Show");
    toggle->setCheckable(true);

    apiRowL->addWidget(api, 1);
    apiRowL->addWidget(toggle, 0);
    form->addRow("API Key", apiRow);

    auto *apiHelp = new QLabel(this);
    apiHelp->setTextFormat(Qt::RichText);
    apiHelp->setOpenExternalLinks(true);
    apiHelp->setTextInteractionFlags(Qt::TextBrowserInteraction);
    apiHelp->setWordWrap(true);
    apiHelp->setStyleSheet("color:#7a8a9a; font-size:11px;");
    apiHelp->setText(
        tr("Don’t have an API key yet? "
           "<a href=\"https://obsweather.com/how-to-obtain-a-free-openweather-api-key\">"
           "Follow this quick guide</a> to get one for free.")
    );
    form->addRow(QString(), apiHelp);

    QObject::connect(toggle, &QToolButton::toggled, this, [api, toggle](bool on){
        api->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        toggle->setText(on ? "Hide" : "Show");
    });

    // --- Lat/Lon ---
    auto *lat   = new QLineEdit(s.lat, this);    form->addRow("Latitude", lat);
    auto *lon   = new QLineEdit(s.lon, this);    form->addRow("Longitude", lon);

    // --- Auto-location (persisted flag via weather_location.hpp) ---
    auto *autoRow  = new QWidget(this);
    auto *autoRowL = new QHBoxLayout(autoRow);
    autoRowL->setContentsMargins(0,0,0,0);

    auto *autoLocate = new QCheckBox(
    #ifdef _WIN32
        "Auto-detect location (prefer Windows precise location)"
    #else
        "Auto-detect location (via IP)"
    #endif
        , autoRow);
    auto *detectNow  = new QPushButton("Detect now", autoRow);

    autoRowL->addWidget(autoLocate, 1);
    autoRowL->addWidget(detectNow, 0);
    form->addRow("", autoRow);

    // Initialize checkbox from persisted flag
    autoLocate->setChecked(ws_auto_location_enabled());
    auto setLatLonDisabled = [lat, lon](bool disable){ lat->setDisabled(disable); lon->setDisabled(disable); };
    setLatLonDisabled(autoLocate->isChecked());

    QObject::connect(autoLocate, &QCheckBox::toggled, this, [setLatLonDisabled](bool on){
        ws_set_auto_location_enabled(on);
        setLatLonDisabled(on);
    });

    // --- Auto locate ---
    auto doAutoLocate = [this, detectNow, cityStatus, lat, lon]() {
        detectNow->setEnabled(false);
        cityStatus->setText("Detecting current location…");

        std::thread([this, detectNow, cityStatus, lat, lon]{
            QString la, lo, label;
            const bool ok = ws_auto_locate_now(la, lo, &label);

            QTimer::singleShot(0, this, [this, ok, la, lo, label, detectNow, cityStatus, lat, lon]{
                detectNow->setEnabled(true);
                if (!ok) {
                    cityStatus->setText("Could not auto-detect location.");
                    return;
                }
                if (!label.isEmpty())
                    cityStatus->setText(QString("Location: %1\nlat=%2, lon=%3").arg(label, la, lo));
                lat->setText(la);
                lon->setText(lo);
            });
        }).detach();
    };
    QObject::connect(detectNow, &QPushButton::clicked, this, doAutoLocate);

    // --- Units ---
    auto *units = new QComboBox(this);
    units->addItem("Metric (°C, m/s)", "metric");
    units->addItem("Imperial (°F, mph)", "imperial");
    units->addItem("Standard (Kelvin)", "standard");
    int uidx = units->findData(s.units); if (uidx >= 0) units->setCurrentIndex(uidx);
    form->addRow("Units", units);

    // --- Language ---
    auto *lang  = new QComboBox(this);
    populateLanguages(lang, s.lang);
    form->addRow("Language", lang);

    // --- Theme + open folder ---
    auto *themeRow = new QWidget(this);
    auto *themeRowL = new QHBoxLayout(themeRow);
    themeRowL->setContentsMargins(0,0,0,0);

    auto *themeBox  = new QComboBox(themeRow);
    auto *themeOpen = new QToolButton(themeRow);
    themeOpen->setText("Open folder");
    themeOpen->setToolTip("Open this theme’s folder");

    themeRowL->addWidget(themeBox, 1);
    themeRowL->addWidget(themeOpen, 0);

    populateThemes(themeBox, s.themeId);
    form->addRow("Theme", themeRow);

    QObject::connect(themeOpen, &QToolButton::clicked, this, [this, themeBox, &s]{
        const QString themeId = themeBox->currentData().toString();
        const QString dir = moduleAbs(QString("themes/%1").arg(themeId.isEmpty() ? s.themeId : themeId));
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    // --- Interval ---
    auto *interval = new QSpinBox(this);
    interval->setRange(5, 3600);
    interval->setValue(s.intervalSec);
    form->addRow("Poll Interval (sec)", interval);

    // --- Browser Source picker ---
    auto *bsRow = new QWidget(this);
    auto *bsRowL = new QHBoxLayout(bsRow);
    bsRowL->setContentsMargins(0,0,0,0);
    auto *bsCombo   = new QComboBox(bsRow);
    auto *bsRefresh = new QToolButton(bsRow);
    bsRefresh->setText("↻");
    bsRefresh->setToolTip("Refresh list");
    bsRowL->addWidget(bsCombo, 1);
    bsRowL->addWidget(bsRefresh, 0);
    form->addRow("Target Browser Source", bsRow);

    populateBrowserSources(bsCombo, s.browserSourceName);
    QObject::connect(bsRefresh, &QToolButton::clicked, this, [this, bsCombo, &s]{
        const QString keep = bsCombo->currentData().toString();
        populateBrowserSources(bsCombo, keep.isEmpty() ? s.browserSourceName : keep);
    });

    // --- City Search logic (Nominatim) ---
    auto doCitySearch = [this, cityEdit, cityStatus, citySearch, lat, lon]() {
        const QString q = cityEdit->text().trimmed();
        if (q.isEmpty()) { cityStatus->setText("Type a city name first."); return; }
        cityStatus->setText("Searching…");
        citySearch->setEnabled(false);

        std::thread([this, q, cityStatus, citySearch, lat, lon]{
            CURL *h = curl_easy_init();
            if (!h) {
                QTimer::singleShot(0, this, [this, cityStatus, citySearch]{
                    cityStatus->setText("libcurl init failed.");
                    citySearch->setEnabled(true);
                });
                return;
            }

            std::string buf;
            curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, curl_write_cb);
            curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);

            const std::string ua = std::string("obs-weather-plugin/") + PLUGIN_VERSION_STR;
            const std::string qStr = q.toUtf8().constData();
            const std::string esc  = curl_escape_str(h, qStr);
            std::string url = "https://nominatim.openstreetmap.org/search?q=" +
                              esc + "&format=json&limit=1";

            curl_easy_setopt(h, CURLOPT_URL, url.c_str());
            curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(h, CURLOPT_USERAGENT, ua.c_str());
            curl_easy_setopt(h, CURLOPT_TIMEOUT, 8L);

            CURLcode rc = curl_easy_perform(h);
            long code = 0;
            curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
            const std::string bufCopy = buf;
            curl_easy_cleanup(h);

            QTimer::singleShot(0, this, [this, rc, code, bufCopy, cityStatus, citySearch, lat, lon]{
                citySearch->setEnabled(true);

                if (rc != CURLE_OK) {
                    cityStatus->setText(QString("Lookup failed: %1").arg(curl_easy_strerror(rc)));
                    return;
                }
                if (code / 100 != 2) {
                    cityStatus->setText(QString("Lookup failed: HTTP %1").arg(code));
                    return;
                }

                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(bufCopy));
                if (!doc.isArray() || doc.array().isEmpty() || !doc.array().at(0).isObject()) {
                    cityStatus->setText("No results found.");
                    return;
                }
                const QJsonObject obj = doc.array().at(0).toObject();
                const QString latStr = obj.value("lat").toString();
                const QString lonStr = obj.value("lon").toString();
                const QString disp   = obj.value("display_name").toString();

                if (latStr.isEmpty() || lonStr.isEmpty()) {
                    cityStatus->setText("Result missing coordinates.");
                    return;
                }
                cityStatus->setText(QString("Found: %1\nlat=%2, lon=%3").arg(disp, latStr, lonStr));
                lat->setText(latStr);
                lon->setText(lonStr);
            });
        }).detach();
    };

    QObject::connect(cityEdit,   &QLineEdit::returnPressed, this, doCitySearch);
    QObject::connect(citySearch, &QPushButton::clicked,     this, doCitySearch);

    // --- Buttons (Save / Apply) ---
    auto *row = new QWidget(this);
    auto *rowL = new QHBoxLayout(row);
    rowL->setContentsMargins(0,0,0,0);

    auto *statusMsg = new QLabel("", row);
    statusMsg->setStyleSheet("color:#888; font-size:11px;");

    auto *save = new QPushButton("Save", row);

    rowL->addWidget(statusMsg, /*stretch*/0, Qt::AlignVCenter | Qt::AlignLeft);
    rowL->addStretch(1);
    rowL->addWidget(save, 0, Qt::AlignRight);

    form->addRow(row);

    QObject::connect(save, &QPushButton::clicked, this, [this, api, units, lang, themeBox, interval, bsCombo, statusMsg, lat, lon]{
        auto &t = ctx().settings;

        // gather values from the UI
        t.apiKey      = api->text();
        t.lat         = lat->text();
        t.lon         = lon->text();
        t.units       = units->currentData().toString();
        t.lang        = lang->currentData().toString();
        if (t.lang.isEmpty()) t.lang = "en";
        t.themeId     = themeBox->currentData().toString();
        if (t.themeId.isEmpty()) t.themeId = "default";
        t.intervalSec = interval->value();

        t.browserSourceName = bsCombo->currentData().toString();
        if (t.browserSourceName.isEmpty())
            t.browserSourceName = bsCombo->currentText();

        // persist & update timer
        ws_save(t);
        weather_rearm_timer_after_settings_change();

        // update dock label
        if (auto *lbl = ctx().dockTargetLabel.data())
            lbl->setText(QString("Target: %1").arg(t.browserSourceName));

        // point Browser Source at the (possibly new) theme/port immediately
        apply_to_browser_source(t);

        // Immediately regenerate output.json / output.js on a short worker thread
        statusMsg->setText("Saving…");
        std::thread([]{
            weather_tick(ctx().settings);
            QTimer::singleShot(0, ctx().settingsDialog.data(), []{
                if (auto *dlg = ctx().settingsDialog.data()) {
                    auto labels = dlg->findChildren<QLabel*>();
                    for (auto *lab : labels) {
                        if (lab->text().startsWith("Saving…")) {
                            lab->setText("Saved & refreshed!");
                            break;
                        }
                    }
                }
            });
        }).detach();
        // Uncomment to close the dialog upon saving
        // accept();
    });
}
