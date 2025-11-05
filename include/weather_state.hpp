//weather_state.hpp
#pragma once
#include <QString>
#include <QPointer>

class QLabel;
class QWidget;
class WeatherSettingsDialog; // forward declare to hold a pointer safely

// Centralized runtime state shared across modules
struct WeatherSettings {
    QString themeId;
    QString browserSourceName;
    QString apiKey;
    QString lat;
    QString lon;
    QString units;
    QString lang;
    int     intervalSec = 15;
    int     webPort = 8085;
};


struct WeatherContext {
    WeatherSettings settings;
    QPointer<QWidget> dockWidget;
    QPointer<QLabel>  dockTargetLabel;

    // Keep a single settings dialog instance at a time
    QPointer<WeatherSettingsDialog> settingsDialog;
};

WeatherContext& ctx();
