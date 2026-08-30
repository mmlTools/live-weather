//weather_themes.hpp
#pragma once
#include <QString>
#include <QVector>

struct ThemeInfo {
	QString id;          // ZIP filename without .zip
	QString name;        // manifest: name
	QString description; // manifest: description
	QString author;      // manifest: author
	QString updated;     // manifest: last_update
	QString archivePath; // source ZIP
	QString runtimeDir;  // validated per-user extracted directory
	QString error;
	bool valid = false;
};

// Enumerate *.zip theme packages under a user-selected resources directory.
// Archives are safely materialized into a writable per-user runtime cache.
QVector<ThemeInfo> enumerate_themes(const QString &themesRootAbs);

// Resolve and materialize one archive by its stable ID. Empty means invalid.
QString resolve_theme_runtime_dir(const QString &themesRootAbs, const QString &themeId, QString *error = nullptr);

// Bundled themes live at the archive/OBS root on Windows and in the module
// data directory on other platforms.
QString default_themes_root_abs();
