//weather_sesstings_dialog.hpp
#pragma once
#include <QDialog>

class WeatherSettingsDialog : public QDialog {
  Q_OBJECT
public:
  explicit WeatherSettingsDialog(QWidget* parent = nullptr);

signals:
  void foundCityCoordinates(const QString& lat, const QString& lon);
};
