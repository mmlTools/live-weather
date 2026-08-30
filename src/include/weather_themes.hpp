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

// Enumerate theme subfolders under a user-selected resources directory.
// A theme is valid when it contains both index.html and manifest.ini.
QVector<ThemeInfo> enumerate_themes(const QString &themesRootAbs);

// Bundled themes live at the archive/OBS root on Windows and in the module
// data directory on other platforms.
QString default_themes_root_abs();
