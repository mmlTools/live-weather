#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
#undef CPPHTTPLIB_OPENSSL_SUPPORT
#endif

#include "server.hpp"
#include "weather_common.hpp"

#include <thread>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <cstring>

#include <QString>
#include <QFileInfo>

#include "httplib.h"

// -------------------- Globals --------------------
static std::unique_ptr<httplib::Server> g_srv;
static std::thread g_thread;
static std::atomic<int> g_port{0};
static std::string g_doc_root;
static std::string g_bind_host = "127.0.0.1";

// -------------------- Routing --------------------
static void register_routes(httplib::Server &srv) {
    // Per-request logs
    srv.set_logger([](const httplib::Request& req, const httplib::Response& res) {
        LOGI("[obs-weather] %s %s -> %d", req.method.c_str(), req.path.c_str(), res.status);
    });
    srv.set_error_handler([](const httplib::Request& req, httplib::Response& res) {
        LOGW("[obs-weather] ERROR %d for %s %s", res.status, req.method.c_str(), req.path.c_str());
    });

    // Health check (exact path)
    srv.Get("/__ow/health", [](const httplib::Request&, httplib::Response &res) {
        res.set_content("ok", "text/plain; charset=utf-8");
    });

    // Serve doc root at "/"
    if (!srv.set_mount_point("/", g_doc_root.c_str())) {
        LOGE("[obs-weather] Failed to mount docRoot at '/': %s", g_doc_root.c_str());
    }

    // Cache policy: no-store for .js/.json
    srv.set_post_routing_handler([](const httplib::Request& req, httplib::Response& res) {
        const auto &p = req.path;
        auto ends = [&](const char* s){ size_t n=strlen(s); return p.size()>=n && p.compare(p.size()-n,n,s)==0; };
        if (ends(".js") || ends(".json")) res.set_header("Cache-Control","no-store, must-revalidate");
        else res.set_header("Cache-Control","no-cache");
    });
}

// -------------------- API --------------------
int weather_server_start(const QString &doc_root_q, int preferred_port) {
    if (g_srv) return g_port.load();

    g_doc_root = QFileInfo(doc_root_q).absoluteFilePath().toStdString();
    LOGI("[obs-weather] server docRoot: %s", g_doc_root.c_str());

    auto srv = std::make_unique<httplib::Server>();

    // IMPORTANT: don't zero out keep-alives; use timeouts instead
    srv->set_tcp_nodelay(true);
    srv->set_read_timeout(5, 0);   // 5s read
    srv->set_write_timeout(5, 0);  // 5s write

    register_routes(*srv);

    // Bind to 127.0.0.1, else 0.0.0.0 (try preferred_port..preferred_port+9)
    const char* hosts[] = { "127.0.0.1", "0.0.0.0" };
    int port = 0;
    std::string host_bound;

    for (auto host : hosts) {
        for (int p = preferred_port; p < preferred_port + 10; ++p) {
            if (srv->bind_to_port(host, p)) { port = p; host_bound = host; break; }
        }
        if (port) break;
    }

    if (!port) {
        LOGW("[obs-weather] HTTP server failed to bind any port in [%d..%d] on 127.0.0.1/0.0.0.0",
             preferred_port, preferred_port + 9);
        return 0;
    }

    g_port = port;
    g_srv  = std::move(srv);

    // Launch listener
    g_thread = std::thread([host_bound]() {
        LOGI("[obs-weather] Web server START on http://%s:%d (doc_root=%s)",
             host_bound.c_str(), g_port.load(), g_doc_root.c_str());
        g_srv->listen_after_bind();
        LOGI("[obs-weather] Web server LOOP ended (port %d)", g_port.load());
    });

    // ---- SELF-TEST: ensure it's actually reachable ----
    // Try for up to ~1s total (10 tries x 100ms)
    bool ok = false;
    for (int i = 0; i < 10; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        httplib::Client cli("127.0.0.1", g_port.load());
        cli.set_keep_alive(false);
        cli.set_connection_timeout(0, 200 * 1000); // 200ms
        cli.set_read_timeout(0, 200 * 1000);
        cli.set_write_timeout(0, 200 * 1000);
        if (auto res = cli.Get("/__ow/health")) {
            if (res->status == 200) { ok = true; break; }
        }
    }
    if (!ok) {
        LOGW("[obs-weather] Self-test: cannot reach http://127.0.0.1:%d/__ow/health right after start", g_port.load());
    } else {
        LOGI("[obs-weather] Self-test OK on :%d", g_port.load());
    }

    return port;
}

void weather_server_stop() {
    if (!g_srv) return;
    LOGI("[obs-weather] Web server STOP requested (port %d)", g_port.load());
    g_srv->stop();
    if (g_thread.joinable()) g_thread.join();
    g_srv.reset();
    g_port = 0;
}

int weather_server_port() {
    return g_port.load();
}

// NEW: expose running state (uses httplib API)
bool weather_server_is_running() {
    return g_srv && g_srv->is_running();
}
