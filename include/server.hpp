#pragma once
#include <QString>

int  weather_server_start(const QString &doc_root, int preferred_port);
void weather_server_stop();
int  weather_server_port();

// NEW
bool weather_server_is_running();
