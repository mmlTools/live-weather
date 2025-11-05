//weather_themes.hpp
#pragma once
#include <QString>
#include <QVector>

struct ThemeInfo {
    QString id;          // folder name
    QString name;        // manifest: name
    QString description; // manifest: description
    QString author;      // manifest: author
    QString updated;     // manifest: last_update
    bool    valid = false;
};

// Enumerate themes in data/obs-plugins/obs-weather/themes/*
QVector<ThemeInfo> enumerate_themes();
