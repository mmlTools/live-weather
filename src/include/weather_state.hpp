//weather_state.hpp
#pragma once
#include <QString>
#include <QPointer>
#include <QJsonObject>

class QLabel;
class QWidget;
class QComboBox;
class QLineEdit;
class QPushButton;
class QCheckBox;
class QObject;

// Centralized runtime state shared across modules
struct WeatherSettings {
	// ZIP filename (without .zip) of the selected theme.
	QString themeId;

	// Absolute directory path that contains one .zip archive per theme.
	QString resourcesPath;

	// Name of the Browser Source to control (user-selected).
	QString browserSourceName;
	// Location mode: "coords" or "city"
	QString locationMode = "coords";
	// City query used when locationMode == "city" (theme script.js will geocode)
	QString city;
	QString lat;
	QString lon;
	QString units;
	QString lang;
	int intervalSec = 300;

	// Per-theme staged/persisted values. Theme archives remain immutable.
	QJsonObject themeSettingsByTheme;
};

struct WeatherContext {
	WeatherSettings settings;
	QPointer<QWidget> dockWidget;

	// Guard to prevent signal handlers from reacting to programmatic UI updates.
	bool uiUpdating = false;

	// Dock UI hooks (used to keep selectors in sync with OBS)
	QPointer<QComboBox> targetSourceCombo;
	QPointer<QObject> obsSourceWatcher;

	// Dock UI hooks used by auto-location to keep the UI in sync
	QPointer<QLineEdit> latEdit;
	QPointer<QLineEdit> lonEdit;
	QPointer<QLineEdit> cityEdit;
	QPointer<QPushButton> citySearchBtn;
	QPointer<QLabel> cityStatus;
	QPointer<QCheckBox> autoLocate;
};

WeatherContext &ctx();
