#include "weather_common.hpp"
#include "weather_apply.hpp"
#include "weather_config.hpp"
#include "weather_themes.hpp"
#include "theme_settings.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

// No local HTTP server.
// Browser Source uses OBS native local file loading.
// Weather fetch + presentation logic is owned by the theme's script.js.

// -----------------------------------------------------------------------------
// Browser Source refresh (equivalent to clicking "Refresh cache of current page").
// OBS exposes this as a button property named "refreshnocache" on Browser Sources.
// -----------------------------------------------------------------------------
static void refresh_browser_source(obs_source_t *src)
{
	if (!src)
		return;

	obs_properties_t *props = obs_source_properties(src);
	if (!props)
		return;

	obs_property_t *btn = obs_properties_get(props, "refreshnocache");
	if (btn) {
		// This triggers the property button callback for the source.
		// (Same technique used by common "refresh browser sources" scripts.)
		obs_property_button_clicked(btn, src);
	}

	obs_properties_destroy(props);
}

// Atomic write (write tmp then rename)
static bool write_atomic_file(const QString &destPath, const QByteArray &bytes)
{
	const QString dir = QFileInfo(destPath).absolutePath();
	QDir().mkpath(dir);

	const QString tmp = destPath + ".tmp";
	QFile f(tmp);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		LOGW("[obs-weather] Cannot open tmp for write: %s", tmp.toUtf8().constData());
		return false;
	}
	if (f.write(bytes) != bytes.size()) {
		LOGW("[obs-weather] Short write to: %s", tmp.toUtf8().constData());
		f.close();
		QFile::remove(tmp);
		return false;
	}
	f.flush();
	f.close();

	QFile::remove(destPath); // Windows sometimes needs explicit remove before rename
	if (!QFile::rename(tmp, destPath)) {
		LOGW("[obs-weather] Rename failed: %s", destPath.toUtf8().constData());
		QFile::remove(tmp);
		return false;
	}
	return true;
}

// Resolve themes root: user-selected folder or module data "themes" folder.
static QString resolve_themes_root_abs(const WeatherSettings &s)
{
	if (!s.resourcesPath.trimmed().isEmpty()) {
		const QString p = QFileInfo(s.resourcesPath.trimmed()).absoluteFilePath();
		if (QFileInfo(p).isDir())
			return p;
	}
	return default_themes_root_abs();
}

static QString resolve_theme_dir_abs(const WeatherSettings &s)
{
	const QString root = resolve_themes_root_abs(s);
	QString error;
	const QString runtime = resolve_theme_runtime_dir(root, s.themeId, &error);
	if (runtime.isEmpty())
		LOGW("[obs-weather] Cannot load theme archive '%s': %s", s.themeId.toUtf8().constData(),
		     error.toUtf8().constData());
	return runtime;
}

static QString resolve_theme_index_abs(const WeatherSettings &s)
{
	const QString dir = resolve_theme_dir_abs(s);
	return dir.isEmpty() ? QString() : QDir(dir).absoluteFilePath("index.html");
}

static QString resolve_theme_manifest_abs(const WeatherSettings &s)
{
	const QString dir = resolve_theme_dir_abs(s);
	return dir.isEmpty() ? QString() : QDir(dir).absoluteFilePath("manifest.ini");
}

static QString resolve_theme_config_abs(const WeatherSettings &s)
{
	const QString dir = resolve_theme_dir_abs(s);
	return dir.isEmpty() ? QString() : QDir(dir).absoluteFilePath("config.json");
}

bool write_theme_config_json(const WeatherSettings &s)
{
	QJsonObject cfg;
	cfg["schema_version"] = 2;
	cfg["provider"] = "open-meteo";
	cfg["location_mode"] = s.locationMode;
	cfg["city"] = s.city;
	cfg["lat"] = s.lat;
	cfg["lon"] = s.lon;
	cfg["units"] = s.units;
	cfg["lang"] = s.lang;
	cfg["interval"] = s.intervalSec;
	cfg["updated_at"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

	// Optional: merge theme-defined settings (theme-settings.json) as effective values.
	// Theme JS can read them from config.json under the "theme" object.
	{
		const QString themeDir = resolve_theme_dir_abs(s);
		const QString tsPath = theme_settings_path(themeDir);
		QJsonObject tsRoot;
		QString err;
		theme_settings_load(tsPath, tsRoot, &err);
		const QJsonObject saved = s.themeSettingsByTheme.value(s.themeId).toObject();
		for (auto it = saved.begin(); it != saved.end(); ++it) {
			if (!it.value().isObject() || !tsRoot.value(it.key()).isObject())
				continue;
			const QJsonObject savedField = it.value().toObject();
			if (!savedField.contains("value"))
				continue;
			QJsonObject field = tsRoot.value(it.key()).toObject();
			field.insert("value", savedField.value("value"));
			tsRoot.insert(it.key(), field);
		}
		if (!tsRoot.isEmpty()) {
			const QJsonObject eff = theme_settings_effective_values(tsRoot);
			if (!eff.isEmpty())
				cfg.insert("theme", eff);
		}
	}

	const QJsonDocument doc(cfg);
	const QByteArray bytes = doc.toJson(QJsonDocument::Compact);

	const QString dest = resolve_theme_config_abs(s);
	if (dest.isEmpty())
		return false;
	if (!write_atomic_file(dest, bytes)) {
		LOGW("[obs-weather] Failed to write theme config.json (resources path must be writable): %s",
		     dest.toUtf8().constData());
		return false;
	}
	return true;
}

bool apply_to_browser_source(WeatherSettings &s)
{
	if (s.browserSourceName.isEmpty()) {
		LOGW("[obs-weather] No Browser Source name set");
		return false;
	}

	obs_source_t *src = obs_get_source_by_name(s.browserSourceName.toUtf8().constData());
	if (!src) {
		LOGW("[obs-weather] Browser Source '%s' not found", s.browserSourceName.toUtf8().constData());
		return false;
	}

	const char *sid = obs_source_get_id(src);
	if (strcmp(sid, "browser_source") != 0) {
		LOGW("[obs-weather] Source '%s' is not a Browser Source (id=%s)",
		     s.browserSourceName.toUtf8().constData(), sid);
		obs_source_release(src);
		return false;
	}

	const QString indexAbs = resolve_theme_index_abs(s);
	const QString manifestAbs = resolve_theme_manifest_abs(s);
	if (!QFileInfo(indexAbs).exists()) {
		LOGW("[obs-weather] Theme index.html not found: %s", indexAbs.toUtf8().constData());
		obs_source_release(src);
		return false;
	}
	if (!QFileInfo(manifestAbs).exists()) {
		LOGW("[obs-weather] Theme manifest.ini not found (theme is invalid by spec): %s",
		     manifestAbs.toUtf8().constData());
		obs_source_release(src);
		return false;
	}

	// Theme owns styling + weather fetch. We only write config.json.
	if (!write_theme_config_json(s)) {
		obs_source_release(src);
		return false;
	}

	// Give every managed source a predictable, unique name. The first is
	// "Live Weather Source", followed by "Live Weather Source (2)", etc.
	const QRegularExpression managedName(R"(^Live Weather Source(?: \([2-9][0-9]*\))?$)");
	if (!managedName.match(QString::fromUtf8(obs_source_get_name(src))).hasMatch()) {
		QString newName = "Live Weather Source";
		for (int n = 2;; ++n) {
			obs_source_t *existing = obs_get_source_by_name(newName.toUtf8().constData());
			if (!existing)
				break;
			const bool same = existing == src;
			obs_source_release(existing);
			if (same)
				break;
			newName = QString("Live Weather Source (%1)").arg(n);
		}
		obs_source_set_name(src, newName.toUtf8().constData());
		s.browserSourceName = newName;
	}

	obs_data_t *settings = obs_source_get_settings(src);
	obs_data_set_bool(settings, "is_local_file", true);
	obs_data_set_string(settings, "local_file", indexAbs.toUtf8().constData());
	// Clear URL to avoid confusion (Browser Source ignores it when local file is enabled)
	obs_data_set_string(settings, "url", "");
	obs_source_update(src, settings);
	obs_data_release(settings);

	// Force immediate reload so the new local file + config is visible right away.
	refresh_browser_source(src);
	obs_source_release(src);

	LOGI("[obs-weather] Browser Source '%s' -> local file: %s", s.browserSourceName.toUtf8().constData(),
	     indexAbs.toUtf8().constData());
	return true;
}

bool save_and_apply(WeatherSettings &s)
{
	if (!apply_to_browser_source(s))
		return false;
	ws_save(s);
	return true;
}
