#include "weather_dock.hpp"
#include "weather_common.hpp"
#include "weather_state.hpp"
#include "weather_config.hpp"
#include "weather_apply.hpp"
#include "weather_settings_dialog.hpp"
#include "server.hpp"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <QFrame>
#include <QDesktopServices>
#include <QUrl>

#include <obs-frontend-api.h>
#include "httplib.h" // same stack as server

void open_weather_settings_dialog(QWidget *parent);

// ---------- helpers ----------
static QString resolve_doc_root_from_index()
{
    char *idxC = obs_module_file("themes/default/index.html");
    QString indexAbs = QString::fromUtf8(idxC ? idxC : "");
    if (idxC) bfree(idxC);

    QString docRoot;
    if (QFileInfo(indexAbs).exists()) {
        QDir dir = QFileInfo(indexAbs).dir(); // .../themes/default
        dir.cdUp();                           // .../themes
        dir.cdUp();                           // <docRoot>
        docRoot = dir.absolutePath();
    } else {
        char *rootC = obs_module_file("");
        docRoot = QString::fromUtf8(rootC ? rootC : "");
        if (rootC) bfree(rootC);
    }
    return docRoot;
}

static void set_status_ui(QLabel *dot, QLabel *text, bool ok, int port)
{
    dot->setFixedSize(12, 12);
    dot->setStyleSheet(QString(
        "border-radius:6px;"
        "background-color:%1;"
        "border:1px solid rgba(0,0,0,0.25);"
    ).arg(ok ? "#39d353" : "#ff6b6b"));

    if (ok) text->setText(QString("Running on :%1").arg(port));
    else    text->setText(QString("Stopped (:%1)").arg(port > 0 ? port : 0));
}

static bool health_ok_http(int port, int timeout_ms = 500)
{
    if (port <= 0) return false;

    httplib::Client cli("127.0.0.1", port);
    cli.set_keep_alive(false);
    cli.set_connection_timeout(0, timeout_ms * 1000); // sec,usec
    cli.set_read_timeout(0, timeout_ms * 1000);
    cli.set_write_timeout(0, timeout_ms * 1000);

    if (auto res = cli.Get("/__ow/health")) {
        return res->status == 200;
    }
    return false;
}

// ---------- dock ----------
void open_weather_settings_dialog(QWidget *parent)
{
    auto &state = ctx();
    if (state.settingsDialog) {
        state.settingsDialog->raise();
        state.settingsDialog->activateWindow();
        state.settingsDialog->showNormal();
        return;
    }
    if (!parent) parent = (QWidget*)obs_frontend_get_main_window();
    auto *dlg = new WeatherSettingsDialog(parent);
    state.settingsDialog = dlg;
    QObject::connect(dlg, &QObject::destroyed, [](QObject*) { ctx().settingsDialog = nullptr; });
    dlg->show();
}

void create_weather_dock()
{
    auto &state = ctx();

    QWidget *page = new QWidget((QWidget*)obs_frontend_get_main_window());
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(8, 8, 8, 8);
    v->setSpacing(8);

    auto *lblTarget = new QLabel(QString("Target: %1").arg(state.settings.browserSourceName), page);

    // Status row
    auto *statusRow  = new QWidget(page);
    auto *statusLay  = new QHBoxLayout(statusRow);
    statusLay->setContentsMargins(0,0,0,0);
    statusLay->setSpacing(6);
    auto *statusDot  = new QLabel(statusRow);
    auto *statusText = new QLabel("Stopped", statusRow);
    statusLay->addWidget(new QLabel("Server:", statusRow));
    statusLay->addWidget(statusDot);
    statusLay->addWidget(statusText);
    statusLay->addStretch(1);
    statusRow->setLayout(statusLay);

    // Port row
    auto *portRow  = new QWidget(page);
    auto *portLay  = new QHBoxLayout(portRow);
    portLay->setContentsMargins(0,0,0,0);
    portLay->setSpacing(6);
    auto *portLbl  = new QLabel("Web server port:", portRow);
    auto *portSpin = new QSpinBox(portRow);
    portSpin->setRange(1024, 65535);
    portSpin->setValue(state.settings.webPort > 0 ? state.settings.webPort : 8085);
    auto *btnRestart = new QPushButton("Restart Server", portRow);
    portLay->addWidget(portLbl);
    portLay->addWidget(portSpin, 1);
    portLay->addWidget(btnRestart);
    portRow->setLayout(portLay);

    // Actions
    auto *btnSettings = new QPushButton("Open Settings…", page);
    auto *btnApply    = new QPushButton("Refresh Overlay URL", page);

    // --- Ko-fi support card ---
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
    kofiText->setText(
        "<b>Enjoying this plugin?</b><br>"
        "You can support development on Ko-fi."
    );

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

    // subtle card look
    kofiCard->setStyleSheet(
        "#kofiCard {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0,"
        "    stop:0 #2a2d30, stop:1 #1e2124);"
        "  border:1px solid #3a3d40;"
        "  border-radius:10px;"
        "  padding:6px;"
        "}"
        "#kofiCard QLabel {"
        "  color:#ffffff;"
        "}"
    );

    // Layout
    v->addWidget(lblTarget);
    v->addWidget(statusRow);
    v->addWidget(portRow);
    v->addWidget(btnSettings);
    v->addWidget(btnApply);
    v->addSpacing(6);
    v->addWidget(kofiCard);
    v->addStretch(1);
    page->setLayout(v);

    // ---- Add dock (platform-specific) ----
    #if defined(HAVE_OBS_DOCK_BY_ID)
        obs_frontend_add_dock_by_id(DOCK_ID, "Weather", page);
    #else
        #if defined(__clang__)
        #pragma clang diagnostic push
        #pragma clang diagnostic ignored "-Wdeprecated-declarations"
        #endif
        obs_frontend_add_dock(page);
        #if defined(__clang__)
        #pragma clang diagnostic pop
        #endif
    #endif

    state.dockWidget      = page;
    state.dockTargetLabel = lblTarget;

    // Initial status
    {
        const int p = weather_server_port();
        set_status_ui(statusDot, statusText, health_ok_http(p), p);
    }

    // Poll health every 2s
    auto *statusTimer = new QTimer(page);
    QObject::connect(statusTimer, &QTimer::timeout, [statusDot, statusText]{
        const int p = weather_server_port();
        const bool ok = health_ok_http(p, 400);
        set_status_ui(statusDot, statusText, ok, p);
    });
    statusTimer->start(2000);

    // Open settings
    QObject::connect(btnSettings, &QPushButton::clicked, []{
        open_weather_settings_dialog(nullptr);
    });

    // Apply overlay URL
    QObject::connect(btnApply, &QPushButton::clicked, [statusDot, statusText]{
        apply_to_browser_source(ctx().settings);
        LOGI("[obs-weather] Apply: refreshed Browser Source URL.");
        const int p = weather_server_port();
        set_status_ui(statusDot, statusText, health_ok_http(p), p);
    });

    // Restart on chosen port
    QObject::connect(btnRestart, &QPushButton::clicked, [portSpin, statusDot, statusText]{
        auto &s = ctx().settings;
        s.webPort = portSpin->value();
        ws_save(s);
        LOGI("[obs-weather] Restart requested on port %d", s.webPort);

        if (weather_server_port() > 0) {
            LOGI("[obs-weather] Stopping current server on :%d", weather_server_port());
        }
        weather_server_stop();

        const QString docRoot = resolve_doc_root_from_index();
        const int bound = weather_server_start(docRoot, s.webPort);

        if (!bound) {
            LOGW("[obs-weather] Could not start server on requested port %d", s.webPort);
        } else if (bound != s.webPort) {
            LOGI("[obs-weather] Port adjusted to %d (requested %d)", bound, s.webPort);
            s.webPort = bound; ws_save(s); portSpin->setValue(bound);
        } else {
            LOGI("[obs-weather] Server running on :%d (docRoot=%s)", bound, docRoot.toUtf8().constData());
        }

        apply_to_browser_source(s);

        const int p = weather_server_port();
        set_status_ui(statusDot, statusText, health_ok_http(p), p);
    });

    // Ko-fi button
    QObject::connect(kofiBtn, &QPushButton::clicked, []{
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://ko-fi.com/mmltech")));
        LOGI("[obs-weather] Ko-fi clicked");
    });
}

void destroy_weather_dock()
{
    if (ctx().settingsDialog) {
        ctx().settingsDialog->close();
        ctx().settingsDialog = nullptr;
    }

    if (ctx().dockWidget) {
    #if defined(HAVE_OBS_DOCK_BY_ID)
        // New API (Win/macOS in your build): remove by dock id
        obs_frontend_remove_dock(DOCK_ID);
    #elif defined(__linux__)
        // Some Linux headers don’t declare obs_frontend_remove_dock(QWidget*).
        // Fall back to detaching and deleting the widget to remove the dock.
        QWidget *w = ctx().dockWidget;
        w->setParent(nullptr);
        w->hide();
        w->deleteLater();
    #else
        // Legacy API: remove by widget* (where available)
        #if defined(__clang__)
        #pragma clang diagnostic push
        #pragma clang diagnostic ignored "-Wdeprecated-declarations"
        #endif
        obs_frontend_remove_dock(ctx().dockWidget);
        #if defined(__clang__)
        #pragma clang diagnostic pop
        #endif
    #endif

        ctx().dockTargetLabel = nullptr;
        ctx().dockWidget = nullptr;
    }
}

