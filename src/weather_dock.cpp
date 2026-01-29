#include "weather_dock.hpp"
#include "weather_common.hpp"
#include "weather_state.hpp"
#include "weather_apply.hpp"
#include "weather_config.hpp"
#include "weather_themes.hpp"
#include "theme_settings.hpp"
#include "weather_location.hpp"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QToolButton>
#include <QCheckBox>
#include <QFileDialog>
#include <QFrame>
#include <QDesktopServices>
#include <QUrl>
#include <QStandardItemModel>
#include <QSignalBlocker>
#include <QTimer>
#include <QMessageBox>

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include <curl/curl.h>

#include <thread>

#include <obs-frontend-api.h>

#include <obs.h>

#include <algorithm>
#include <limits>
#include <cmath>

static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    const size_t n = size * nmemb;
    auto *s = static_cast<std::string *>(userdata);
    s->append(ptr, n);
    return n;
}

static std::string curl_escape_str(CURL *h, const std::string &in)
{
    char *esc = curl_easy_escape(h, in.c_str(), (int)in.size());
    if (!esc)
        return {};
    std::string out = esc;
    curl_free(esc);
    return out;
}

// Optional auto-location timer (plugin-side). No OpenWeather polling in plugin.
extern "C" void weather_update_autoloc_timer();

struct SourceEntry {
    QString name;
    QString id;
};

static QVector<SourceEntry> listAllSources()
{
    QVector<SourceEntry> out;
    obs_enum_sources(
        [](void *param, obs_source_t *src) -> bool {
            auto *vec = static_cast<QVector<SourceEntry> *>(param);
            const char *sid = obs_source_get_id(src);
            const char *nm = obs_source_get_name(src);
            if (!sid || !nm || !*nm)
                return true;
            SourceEntry e;
            e.name = QString::fromUtf8(nm);
            e.id = QString::fromUtf8(sid);
            vec->push_back(e);
            return true;
        },
        &out);

    std::sort(out.begin(), out.end(), [](const SourceEntry &a, const SourceEntry &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    return out;
}

static void populateTargetSources(QComboBox *box, const QString &currentName)
{
    box->clear();

    const auto all = listAllSources();
    QVector<SourceEntry> browsers;
    QVector<SourceEntry> others;
    for (const auto &e : all) {
        if (e.id == "browser_source")
            browsers.push_back(e);
        else
            others.push_back(e);
    }

    auto addGroup = [&](const QString &title, const QVector<SourceEntry> &items, bool enabled) {
        if (items.isEmpty())
            return;

        box->addItem(title);
        int groupRow = box->count() - 1;
        if (auto *m = qobject_cast<QStandardItemModel *>(box->model())) {
            auto *it = m->item(groupRow);
            if (it) {
                it->setEnabled(false);
                it->setSelectable(false);
            }
        }

        for (const auto &e : items) {
            const QString label = enabled ? QString::fromUtf8("🌐 ") + e.name
                                          : QString::fromUtf8("• ") + e.name + QString("  (%1)").arg(e.id);
            box->addItem(label, e.name);
            int row = box->count() - 1;
            if (auto *m = qobject_cast<QStandardItemModel *>(box->model())) {
                auto *it = m->item(row);
                if (it)
                    it->setEnabled(enabled);
            }
        }
    };

    addGroup("Browser Sources", browsers, true);
    addGroup("Other Sources", others, false);

    int idx = box->findData(currentName);
    if (idx >= 0) {
        box->setCurrentIndex(idx);
        return;
    }

    // Select first enabled item (skip group label)
    for (int i = 0; i < box->count(); ++i) {
        if (auto *m = qobject_cast<QStandardItemModel *>(box->model())) {
            auto *it = m->item(i);
            if (it && it->isEnabled()) {
                box->setCurrentIndex(i);
                return;
            }
        }
    }
}

// Watches OBS global source lifecycle events and keeps the source selector in sync
// (sources can be created/removed/renamed after the dock is already open).
class ObsSourceWatcher final : public QObject {
public:
    ObsSourceWatcher(QComboBox *combo, WeatherSettings *settings, QObject *parent = nullptr)
        : QObject(parent), combo_(combo), settings_(settings)
    {
        // Coalesce rapid source events (create/destroy) into one refresh.
        refreshTimer_ = new QTimer(this);
        refreshTimer_->setSingleShot(true);
        refreshTimer_->setInterval(100);
        connect(refreshTimer_, &QTimer::timeout, this, [this] { refreshNow(); });

        signal_handler_t *sh = obs_get_signal_handler();
        if (sh) {
            signal_handler_connect(sh, "source_create", &ObsSourceWatcher::on_any_source_event, this);
            signal_handler_connect(sh, "source_destroy", &ObsSourceWatcher::on_any_source_event, this);
            signal_handler_connect(sh, "source_rename", &ObsSourceWatcher::on_any_source_event, this);
        }
    }

    ~ObsSourceWatcher() override
    {
        signal_handler_t *sh = obs_get_signal_handler();
        if (sh) {
            signal_handler_disconnect(sh, "source_create", &ObsSourceWatcher::on_any_source_event, this);
            signal_handler_disconnect(sh, "source_destroy", &ObsSourceWatcher::on_any_source_event, this);
            signal_handler_disconnect(sh, "source_rename", &ObsSourceWatcher::on_any_source_event, this);
        }
    }

    void scheduleRefresh()
    {
        if (!refreshTimer_)
            return;
        refreshTimer_->start();
    }

private:
    static void on_any_source_event(void *data, calldata_t * /*cd*/)
    {
        auto *self = static_cast<ObsSourceWatcher *>(data);
        if (!self)
            return;

        // Ensure UI work happens on Qt thread.
        QMetaObject::invokeMethod(self, [self] { self->scheduleRefresh(); }, Qt::QueuedConnection);
    }

    void refreshNow()
    {
        if (!combo_ || !settings_)
            return;

        const QString prev = settings_->browserSourceName;
        populateTargetSources(combo_, prev);

        // Keep settings in sync with what is actually selected.
        const QString selected = combo_->currentData().toString();
        if (!selected.isEmpty() && selected != settings_->browserSourceName) {
            settings_->browserSourceName = selected;
            ws_save(*settings_);
        }
    }

private:
    QPointer<QComboBox> combo_;
    WeatherSettings *settings_ = nullptr;
    QTimer *refreshTimer_ = nullptr;
};

// OBS loads plugins before the frontend has fully constructed the source list.
// Re-try population a few times shortly after startup so the combo is not empty.
static void populateTargetSourcesWithRetries(QComboBox *box, WeatherSettings &s)
{
    // Try immediately first.
    populateTargetSources(box, s.browserSourceName);

    // If we already have at least one enabled Browser Source entry, stop.
    auto hasEnabledChoice = [box]() -> bool {
        if (box->count() <= 0)
            return false;
        auto *m = qobject_cast<QStandardItemModel *>(box->model());
        if (!m)
            return box->count() > 1; // best-effort

        for (int i = 0; i < box->count(); ++i) {
            auto *it = m->item(i);
            if (it && it->isEnabled())
                return true;
        }
        return false;
    };

    if (hasEnabledChoice())
        return;

    // Retry a few times because sources are often created after module load.
    int *tries = new int(0);
    QTimer *t = new QTimer(box);
    t->setInterval(400);
    QObject::connect(t, &QTimer::timeout, box, [box, &s, t, tries, hasEnabledChoice]() mutable {
        (*tries)++;
        populateTargetSources(box, s.browserSourceName);
        if (hasEnabledChoice() || *tries >= 15) {
            t->stop();
            t->deleteLater();
            delete tries;
        }
    });
    t->start();
}

static void populateLanguages(QComboBox *box, const QString &current)
{
    struct Lang {
        const char *label;
        const char *code;
    };
    const Lang langs[] = {
        {"Albanian", "sq"}, {"Afrikaans", "af"}, {"Arabic", "ar"}, {"Azerbaijani", "az"},
        {"Basque", "eu"}, {"Belarusian", "be"}, {"Bulgarian", "bg"}, {"Catalan", "ca"},
        {"Chinese Simplified", "zh_cn"}, {"Chinese Traditional", "zh_tw"},
        {"Croatian", "hr"}, {"Czech", "cz"}, {"Danish", "da"}, {"Dutch", "nl"},
        {"English", "en"}, {"Finnish", "fi"}, {"French", "fr"}, {"Galician", "gl"},
        {"German", "de"}, {"Greek", "el"}, {"Hebrew", "he"}, {"Hindi", "hi"},
        {"Hungarian", "hu"}, {"Icelandic", "is"}, {"Indonesian", "id"},
        {"Italian", "it"}, {"Japanese", "ja"}, {"Korean", "kr"},
        {"Kurmanji (Kurdish)", "ku"}, {"Latvian", "la"}, {"Lithuanian", "lt"},
        {"Macedonian", "mk"}, {"Norwegian", "no"}, {"Persian (Farsi)", "fa"},
        {"Polish", "pl"}, {"Portuguese", "pt"}, {"Português Brasil", "pt_br"},
        {"Romanian", "ro"}, {"Russian", "ru"}, {"Serbian", "sr"}, {"Slovak", "sk"},
        {"Slovenian", "sl"}, {"Spanish", "es"}, {"Swedish", "sv"}, {"Thai", "th"},
        {"Turkish", "tr"}, {"Ukrainian", "uk"}, {"Vietnamese", "vi"}, {"Zulu", "zu"}};

    box->clear();
    int currentIdx = -1;
    for (int i = 0; i < (int)(sizeof(langs) / sizeof(langs[0])); ++i) {
        box->addItem(QString("%1 (%2)").arg(langs[i].label).arg(langs[i].code),
                     QString::fromUtf8(langs[i].code));
        if (currentIdx == -1 && current.compare(langs[i].code, Qt::CaseInsensitive) == 0)
            currentIdx = i;
    }

    if (currentIdx >= 0)
        box->setCurrentIndex(currentIdx);
}

static void populateThemes(QComboBox *box, const QString &themesRootAbs, const QString &currentThemeId)
{
    box->clear();
    const auto themes = enumerate_themes(themesRootAbs);

    int currentIdx = -1;
    for (int i = 0; i < themes.size(); ++i) {
        const auto &t = themes[i];
        if (!t.valid)
            continue; // spec: manifest missing => theme invalid

        QString label = t.name;
        if (!t.author.isEmpty())
            label += QString(" (by %1)").arg(t.author);

        box->addItem(label, t.id);
        const int idx = box->count() - 1;
        box->setItemData(idx, t.description, Qt::ToolTipRole);

        if (currentIdx == -1 && t.id == currentThemeId)
            currentIdx = idx;
    }

    if (currentIdx >= 0)
        box->setCurrentIndex(currentIdx);
    else if (box->count() > 0)
        box->setCurrentIndex(0);
}

static QString resolvedThemesRootAbs(const WeatherSettings &s)
{
    const QString p = s.resourcesPath.trimmed();
    if (!p.isEmpty()) {
        const QString abs = QFileInfo(p).absoluteFilePath();
        if (QFileInfo(abs).isDir())
            return abs;
    }

    char *raw = obs_module_file("themes");
    const QString r = QString::fromUtf8(raw ? raw : "");
    if (raw)
        bfree(raw);
    return QFileInfo(r).absoluteFilePath();
}

static void persist_only(WeatherSettings &s)
{
    ws_save(s);
}

void create_weather_dock()
{
    auto &state = ctx();
    auto &s = state.settings;

    QWidget *page = new QWidget((QWidget *)obs_frontend_get_main_window());
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(10);

    auto *formWrap = new QWidget(page);
    auto *form = new QFormLayout(formWrap);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);

    auto *targetRow = new QWidget(formWrap);
    auto *targetLay = new QHBoxLayout(targetRow);
    targetLay->setContentsMargins(0, 0, 0, 0);

    auto *targetCombo = new QComboBox(targetRow);

    auto *btnSaveApply = new QPushButton("Save & Apply", targetRow);
    btnSaveApply->setToolTip("Save configuration and apply the selected theme to the selected Browser Source");

    targetLay->addWidget(targetCombo, 1);
    targetLay->addWidget(btnSaveApply, 0);

    form->addRow("Browser Source", targetRow);

    state.targetSourceCombo = targetCombo;
    if (state.obsSourceWatcher)
        state.obsSourceWatcher->deleteLater();
    state.obsSourceWatcher = new ObsSourceWatcher(targetCombo, &s, page);

    auto *resRow = new QWidget(formWrap);
    auto *resLay = new QHBoxLayout(resRow);
    resLay->setContentsMargins(0, 0, 0, 0);

    auto *resPath = new QLineEdit(resRow);
    resPath->setText(s.resourcesPath);
    resPath->setReadOnly(true);
    resPath->setPlaceholderText("Select a folder containing theme subfolders…");

    auto *resBrowse = new QPushButton("Browse…", resRow);

    resLay->addWidget(resPath, 1);
    resLay->addWidget(resBrowse, 0);

    form->addRow("Resources Path", resRow);

    auto *themeRow = new QWidget(formWrap);
    auto *themeLay = new QHBoxLayout(themeRow);
    themeLay->setContentsMargins(0, 0, 0, 0);

    auto *themeCombo = new QComboBox(themeRow);
    auto *themeSettings = new QPushButton(themeRow);
    themeSettings->setText(QString::fromUtf8("⚙"));
    themeSettings->setToolTip("Theme settings");
    themeSettings->setCursor(Qt::PointingHandCursor);
    themeSettings->setVisible(false);

    auto *themesRefresh = new QPushButton(themeRow);
    themesRefresh->setText(QString::fromUtf8("⟳"));
    themesRefresh->setToolTip("Re-scan themes in the Resources Path");
    themesRefresh->setCursor(Qt::PointingHandCursor);

    themeLay->addWidget(themeSettings, 0);
    themeLay->addWidget(themeCombo, 1);
    themeLay->addWidget(themesRefresh, 0);
    form->addRow("Theme", themeRow);

    auto *apiRow = new QWidget(formWrap);
    auto *apiLay = new QHBoxLayout(apiRow);
    apiLay->setContentsMargins(0, 0, 0, 0);

    auto *apiEdit = new QLineEdit(apiRow);
    apiEdit->setText(s.apiKey);
    apiEdit->setEchoMode(QLineEdit::Password);

    auto *apiToggle = new QPushButton(apiRow);
    apiToggle->setText("Show");
    apiToggle->setCheckable(true);

    apiLay->addWidget(apiEdit, 1);
    apiLay->addWidget(apiToggle, 0);
    form->addRow("OpenWeather API Key", apiRow);

    auto *apiHelp = new QLabel(formWrap);
    apiHelp->setTextFormat(Qt::RichText);
    apiHelp->setOpenExternalLinks(true);
    apiHelp->setTextInteractionFlags(Qt::TextBrowserInteraction);
    apiHelp->setWordWrap(true);
    apiHelp->setStyleSheet("color:#7a8a9a; font-size:11px;");
    apiHelp->setText(
        "Need an API key? "
        "<a href=\"https://streamrsc.com/article/how-to-obtain-a-free-openweather-api-key\">"
        "Get a free OpenWeather API key</a>."
    );
    form->addRow(QString(), apiHelp);

    auto *cityRow = new QWidget(formWrap);
    auto *cityLay = new QHBoxLayout(cityRow);
    cityLay->setContentsMargins(0, 0, 0, 0);

    auto *cityEdit = new QLineEdit(cityRow);
    cityEdit->setText(s.city);
    cityEdit->setPlaceholderText("e.g., London,UK or Zalău,RO");

    auto *citySearch = new QPushButton("Search", cityRow);
    citySearch->setMinimumHeight(26);

    cityLay->addWidget(cityEdit, 1);
    cityLay->addWidget(citySearch, 0);
    form->addRow("City", cityRow);

    auto *cityStatus = new QLabel(formWrap);
    cityStatus->setWordWrap(true);
    cityStatus->setStyleSheet("color:#7a8a9a; font-size:11px;");
    cityStatus->setText("Tip: search uses OpenStreetMap Nominatim to resolve city → latitude/longitude.");
    form->addRow(QString(), cityStatus);

    auto *latEdit = new QLineEdit(formWrap);
    latEdit->setText(s.lat);
    form->addRow("Latitude", latEdit);

    auto *lonEdit = new QLineEdit(formWrap);
    lonEdit->setText(s.lon);
    form->addRow("Longitude", lonEdit);

    auto *autoRow = new QWidget(formWrap);
    auto *autoLay = new QHBoxLayout(autoRow);
    autoLay->setContentsMargins(0, 0, 0, 0);

    auto *autoLocate = new QCheckBox("Auto-detect location", autoRow);
    auto *detectNow = new QPushButton("Detect now", autoRow);

    autoLay->addWidget(autoLocate, 1);
    autoLay->addWidget(detectNow, 0);
    form->addRow(QString(), autoRow);

    // Units
    auto *unitsCombo = new QComboBox(formWrap);
    unitsCombo->addItem("Metric (°C)", "metric");
    unitsCombo->addItem("Imperial (°F)", "imperial");
    unitsCombo->addItem("Standard (K)", "standard");
    {
        const int idx = unitsCombo->findData(s.units);
        if (idx >= 0) unitsCombo->setCurrentIndex(idx);
    }
    form->addRow("Units", unitsCombo);

    auto *langCombo = new QComboBox(formWrap);
    populateLanguages(langCombo, s.lang);
    form->addRow("Language", langCombo);

    auto *interval = new QSpinBox(formWrap);
    interval->setRange(5, 3600);
    interval->setValue(std::clamp(s.intervalSec, 5, 3600));
    interval->setSuffix(" sec");
    form->addRow("Update interval", interval);

    root->addWidget(formWrap);

    auto *kofiCard = new QFrame(page);
    kofiCard->setObjectName("kofiCard");
    kofiCard->setFrameShape(QFrame::NoFrame);
    auto *kofiLay = new QHBoxLayout(kofiCard);
    kofiLay->setContentsMargins(12, 10, 12, 10);
    kofiLay->setSpacing(10);

    auto *kofiIcon = new QLabel(kofiCard);
    kofiIcon->setText(QString::fromUtf8("☕"));
    kofiIcon->setStyleSheet("font-size:20px;");

    auto *kofiText = new QLabel(kofiCard);
    kofiText->setTextFormat(Qt::RichText);
    kofiText->setOpenExternalLinks(true);
    kofiText->setTextInteractionFlags(Qt::TextBrowserInteraction);
    kofiText->setWordWrap(true);
    kofiText->setText("<b>Enjoying this plugin?</b><br>You can support development on Ko-fi.");

    auto *kofiBtn = new QPushButton("Support on Ko-fi", kofiCard);
    kofiBtn->setCursor(Qt::PointingHandCursor);
    kofiBtn->setMinimumHeight(28);
    kofiBtn->setStyleSheet(
        "QPushButton {"
        "  background:#29abe0; color:white; border:none; border-radius:6px; padding:6px 10px;"
        "  font-weight:600;"
        "}"
        "QPushButton:hover { background:#1e97c6; }"
        "QPushButton:pressed { background:#1984ac; }"
    );

    kofiLay->addWidget(kofiIcon, 0, Qt::AlignTop);
    kofiLay->addWidget(kofiText, 1);
    kofiLay->addWidget(kofiBtn, 0, Qt::AlignVCenter);

    kofiCard->setStyleSheet(
        "#kofiCard {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0,"
        "    stop:0 #2a2d30, stop:1 #1e2124);"
        "  border:1px solid #3a3d40;"
        "  border-radius:10px;"
        "}"
        "#kofiCard QLabel { color:#d7dde3; }"
    );

    root->addWidget(kofiCard);
    root->addStretch(1);

    populateTargetSourcesWithRetries(targetCombo, s);

    auto updateThemeSettingsBtn = [themeSettingsPtr = QPointer<QPushButton>(themeSettings),
                                   themeComboPtr = QPointer<QComboBox>(themeCombo),
                                   sp = &s]() {
        if (!themeSettingsPtr || !themeComboPtr)
            return;
        const QString id = themeComboPtr->currentData().toString();
        if (id.isEmpty()) {
            themeSettingsPtr->setVisible(false);
            return;
        }
        const QString rootAbs = resolvedThemesRootAbs(*sp);
        const QString themeDir = QDir(rootAbs).absoluteFilePath(id);
        themeSettingsPtr->setVisible(theme_has_settings(themeDir));
    };

    auto refreshThemes = [themeComboPtr = QPointer<QComboBox>(themeCombo), sp = &s, updateThemeSettingsBtn]() {
        if (!themeComboPtr)
            return;

        const QSignalBlocker blocker(themeComboPtr);
        const QString rootAbs = resolvedThemesRootAbs(*sp);
        populateThemes(themeComboPtr, rootAbs, sp->themeId);
        updateThemeSettingsBtn();
    };

    refreshThemes();
    updateThemeSettingsBtn();

    QObject::connect(targetCombo, &QComboBox::currentIndexChanged, page, [targetCombo, &s](int) {
        const QString name = targetCombo->currentData().toString();
        if (name.isEmpty())
            return;
        s.browserSourceName = name;
        ws_save(s);
    });

    QObject::connect(resBrowse, &QPushButton::clicked, page, [&s, resPath, refreshThemes] {
        const QString start = !s.resourcesPath.isEmpty() ? s.resourcesPath : QDir::homePath();
        const QString dir = QFileDialog::getExistingDirectory(nullptr, "Select Resources Path", start);
        if (dir.isEmpty())
            return;
        s.resourcesPath = dir;
        resPath->setText(dir);
        ws_save(s);
        refreshThemes();
    });

    QObject::connect(themesRefresh, &QToolButton::clicked, page, [refreshThemes] {
        refreshThemes();
    });

    QObject::connect(themeCombo, &QComboBox::currentIndexChanged, page, [&s, themeCombo, updateThemeSettingsBtn] {
        const QString id = themeCombo->currentData().toString();
        if (id.isEmpty())
            return;
        s.themeId = id;
        updateThemeSettingsBtn();
        save_and_apply(s);
        weather_update_autoloc_timer();
    });

    QObject::connect(themeSettings, &QPushButton::clicked, page, [&s, themeCombo, updateThemeSettingsBtn] {
        const QString id = themeCombo->currentData().toString();
        if (id.isEmpty())
            return;

        const QString rootAbs = resolvedThemesRootAbs(s);
        const QString themeDir = QDir(rootAbs).absoluteFilePath(id);
        if (!theme_has_settings(themeDir)) {
            updateThemeSettingsBtn();
            return;
        }

        ThemeSettingsDialog dlg(themeDir, (QWidget *)obs_frontend_get_main_window());
        if (!dlg.isValid()) {
            updateThemeSettingsBtn();
            return;
        }

        if (dlg.exec() == QDialog::Accepted) {
            apply_to_browser_source(s);
        }
    });

    QObject::connect(apiToggle, &QToolButton::toggled, page, [apiEdit, apiToggle](bool on) {
        apiEdit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        apiToggle->setText(on ? "Hide" : "Show");
    });

    QObject::connect(apiEdit, &QLineEdit::textChanged, page, [&s](const QString &v) {
        if (ctx().uiUpdating)
            return;
        s.apiKey = v;
    });
    QObject::connect(cityEdit, &QLineEdit::textChanged, page, [&s](const QString &v) {
        if (ctx().uiUpdating)
            return;
        s.city = v;
    });
    QObject::connect(latEdit, &QLineEdit::textChanged, page, [&s](const QString &v) {
        if (ctx().uiUpdating)
            return;
        s.lat = v;
    });
    QObject::connect(lonEdit, &QLineEdit::textChanged, page, [&s](const QString &v) {
        if (ctx().uiUpdating)
            return;
        s.lon = v;
    });

    auto doCitySearch = [page,
                         cityEditPtr = QPointer<QLineEdit>(cityEdit),
                         cityStatusPtr = QPointer<QLabel>(cityStatus),
                         citySearchPtr = QPointer<QPushButton>(citySearch),
                         latEditPtr  = QPointer<QLineEdit>(latEdit),
                         lonEditPtr  = QPointer<QLineEdit>(lonEdit),
                         autoLocatePtr = QPointer<QCheckBox>(autoLocate),
                         detectNowPtr  = QPointer<QPushButton>(detectNow),
                         &s]() {
        if (!cityEditPtr || !citySearchPtr || !latEditPtr || !lonEditPtr)
            return;

        const QString q = cityEditPtr->text().trimmed();
        if (q.isEmpty()) {
            if (cityStatusPtr)
                cityStatusPtr->setText("Type a city name first.");
            return;
        }

        if (cityStatusPtr)
            cityStatusPtr->setText("Searching…");
        citySearchPtr->setEnabled(false);

        if (ws_auto_location_enabled()) {
            ws_set_auto_location_enabled(false);
            if (autoLocatePtr)
                autoLocatePtr->setChecked(false);
            if (detectNowPtr)
                detectNowPtr->setEnabled(true);
            weather_update_autoloc_timer();
        }

        const std::string qStr = q.toUtf8().constData();
        std::thread([page, qStr, cityStatusPtr, citySearchPtr, latEditPtr, lonEditPtr, &s] {
            CURL *h = curl_easy_init();
            if (!h) {
                QTimer::singleShot(0, page, [cityStatusPtr, citySearchPtr] {
                    if (cityStatusPtr)
                        cityStatusPtr->setText("libcurl init failed.");
                    if (citySearchPtr)
                        citySearchPtr->setEnabled(true);
                });
                return;
            }

            std::string buf;
            curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, curl_write_cb);
            curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);

            const std::string ua = std::string("live-weather/") + PLUGIN_VERSION_STR;
            const std::string esc = curl_escape_str(h, qStr);
            std::string url = "https://nominatim.openstreetmap.org/search?q=" + esc + "&format=json&limit=1";

            curl_easy_setopt(h, CURLOPT_URL, url.c_str());
            curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(h, CURLOPT_USERAGENT, ua.c_str());
            curl_easy_setopt(h, CURLOPT_TIMEOUT, 8L);

            CURLcode rc = curl_easy_perform(h);
            long code = 0;
            curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
            const std::string bufCopy = buf;
            curl_easy_cleanup(h);

            QTimer::singleShot(0, page, [rc, code, bufCopy, cityStatusPtr, citySearchPtr, latEditPtr, lonEditPtr, &s] {
                if (citySearchPtr)
                    citySearchPtr->setEnabled(true);

                if (rc != CURLE_OK) {
                    if (cityStatusPtr)
                        cityStatusPtr->setText(QString("Lookup failed: %1").arg(curl_easy_strerror(rc)));
                    return;
                }
                if (code / 100 != 2) {
                    if (cityStatusPtr)
                        cityStatusPtr->setText(QString("Lookup failed: HTTP %1").arg(code));
                    return;
                }

                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(bufCopy));
                if (!doc.isArray() || doc.array().isEmpty() || !doc.array().at(0).isObject()) {
                    if (cityStatusPtr)
                        cityStatusPtr->setText("No results found.");
                    return;
                }

                const QJsonObject obj = doc.array().at(0).toObject();
                const QString latStr = obj.value("lat").toString();
                const QString lonStr = obj.value("lon").toString();
                const QString disp = obj.value("display_name").toString();

                if (latStr.isEmpty() || lonStr.isEmpty()) {
                    if (cityStatusPtr)
                        cityStatusPtr->setText("Result missing coordinates.");
                    return;
                }

                if (cityStatusPtr)
                    cityStatusPtr->setText(QString("Found: %1\nlat=%2, lon=%3").arg(disp, latStr, lonStr));

                if (latEditPtr)
                    latEditPtr->setText(latStr);
                if (lonEditPtr)
                    lonEditPtr->setText(lonStr);

                s.lat = latStr;
                s.lon = lonStr;
                ws_save(s);
            });
        }).detach();
    };

    QObject::connect(citySearch, &QPushButton::clicked, page, doCitySearch);

    // Auto-location controls
    auto setLatLonDisabled = [latEdit, lonEdit](bool disable) {
        latEdit->setDisabled(disable);
        lonEdit->setDisabled(disable);
    };
    auto setCitySearchDisabled = [cityEdit, citySearch](bool disable) {
        cityEdit->setDisabled(disable);
        citySearch->setDisabled(disable);
    };

    autoLocate->setChecked(ws_auto_location_enabled());
    setLatLonDisabled(ws_auto_location_enabled());
    setCitySearchDisabled(ws_auto_location_enabled());
    detectNow->setEnabled(!ws_auto_location_enabled());

    QObject::connect(autoLocate, &QCheckBox::toggled, page,
                     [page, &s, autoLocate, detectNow, cityEdit, citySearch, cityStatus, latEdit, lonEdit, setLatLonDisabled, setCitySearchDisabled](bool on) {
        ws_set_auto_location_enabled(on);
        setLatLonDisabled(on);
        setCitySearchDisabled(on);
        detectNow->setEnabled(!on);

        if (on) {
            ws_save(s);
            write_theme_config_json(s);

            if (cityStatus)
                cityStatus->setText("Auto-detect: detecting…");

            std::thread([page, &s, cityStatus, latEdit, lonEdit, cityEdit, citySearch] {
                QString la, lo, label;
                const bool ok = ws_auto_locate_now(la, lo, &label);

                QTimer::singleShot(0, page, [page, &s, ok, la, lo, label, cityStatus, latEdit, lonEdit, cityEdit, citySearch] {
                    if (!ws_auto_location_enabled())
                        return;

                    auto &c = ctx();
                    c.uiUpdating = true;
                    if (ok) {
                        if (latEdit) { QSignalBlocker b(*latEdit); latEdit->setText(la); }
                        if (lonEdit) { QSignalBlocker b(*lonEdit); lonEdit->setText(lo); }
                        if (cityEdit) { QSignalBlocker b(*cityEdit); cityEdit->setText(label); }
                        if (cityStatus)
                            cityStatus->setText(QString("Auto-detect: %1\nlat=%2, lon=%3").arg(label, la, lo));

                        // Persist + rewrite config.json again with the fresh coords.
                        s.locationMode = "coords";
                        s.city = label;
                        s.lat = la;
                        s.lon = lo;
                        ws_save(s);
                        write_theme_config_json(s);
                    } else {
                        if (cityStatus)
                            cityStatus->setText("Auto-detect failed.");
                    }
                    c.uiUpdating = false;
                });
            }).detach();
        } else {
            if (cityStatus)
                cityStatus->clear();
        }

        // Start/stop the auto-location loop based on interval (-5 sec) and run only when enabled.
        weather_update_autoloc_timer();
    });

    QObject::connect(detectNow, &QPushButton::clicked, page, [page, detectNow, latEdit, lonEdit] {
        detectNow->setEnabled(false);
        std::thread([page, detectNow, latEdit, lonEdit] {
            QString la, lo, label;
            const bool ok = ws_auto_locate_now(la, lo, &label);
            QTimer::singleShot(0, page, [detectNow, latEdit, lonEdit, ok, la, lo] {
                if (ok) {
                    auto &c = ctx();
                    c.uiUpdating = true;
                    if (latEdit) { QSignalBlocker b(*latEdit); latEdit->setText(la); }
                    if (lonEdit) { QSignalBlocker b(*lonEdit); lonEdit->setText(lo); }
                    c.uiUpdating = false;
                }
                detectNow->setEnabled(true);
            });
        }).detach();
    });

    QObject::connect(unitsCombo, &QComboBox::currentIndexChanged, page, [&s, unitsCombo](int) {
        s.units = unitsCombo->currentData().toString();
    });

    QObject::connect(langCombo, &QComboBox::currentIndexChanged, page, [&s, langCombo](int) {
        s.lang = langCombo->currentData().toString();
    });

    QObject::connect(interval, &QSpinBox::valueChanged, page, [&s](int v) {
        s.intervalSec = v;
        // If auto-location is enabled, re-arm its timer.
        if (ws_auto_location_enabled())
            weather_update_autoloc_timer();
    });

    QObject::connect(btnSaveApply, &QPushButton::clicked, page, [&s] {
        // Single action: persist + apply (per UX request)
        save_and_apply(s);
    });

    QObject::connect(kofiBtn, &QPushButton::clicked, page, [] {
        QDesktopServices::openUrl(QUrl("https://ko-fi.com/mmltech"));
    });

#ifdef HAVE_OBS_DOCK_BY_ID
    obs_frontend_add_dock_by_id("obs-weather-dock", "Weather", (QWidget *)page);
#else
    obs_frontend_add_dock((QWidget *)page);
#endif

    // Expose key widgets to the shared context so timer-driven auto-location
    // can keep the dock UI consistent.
    state.latEdit = latEdit;
    state.lonEdit = lonEdit;
    state.cityEdit = cityEdit;
    state.citySearchBtn = citySearch;
    state.cityStatus = cityStatus;
    state.autoLocate = autoLocate;

    state.dockWidget = page;
}

void destroy_weather_dock()
{
    auto &state = ctx();
    if (state.obsSourceWatcher) {
        state.obsSourceWatcher->deleteLater();
        state.obsSourceWatcher = nullptr;
    }
    state.targetSourceCombo = nullptr;
    state.latEdit = nullptr;
    state.lonEdit = nullptr;
    state.cityEdit = nullptr;
    state.citySearchBtn = nullptr;
    state.cityStatus = nullptr;
    state.autoLocate = nullptr;
    if (state.dockWidget) {
#ifdef HAVE_OBS_DOCK_BY_ID
        obs_frontend_remove_dock("obs-weather-dock");
#endif
        state.dockWidget->deleteLater();
    }
    state.dockWidget = nullptr;
}
