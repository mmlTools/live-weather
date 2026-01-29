// theme_settings.hpp
#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QPointer>
#include <QString>
#include <QVariant>

// Theme settings live in a theme root folder as: theme-settings.json
// Supported field schema:
//   {
//     "someKey": {
//       "type": "color" | "number" | "text" | "string" | "range" | "bool" | "select",
//       "label": "...",
//       "default": <json value>,
//       "value": <json value or null>,
//       // optional extras:
//       "min": <int>, "max": <int>, "step": <int>,
//       "options": {"value1":"Label 1", ...}
//     }
//   }

// Utilities
QString theme_settings_path(const QString &themeDirAbs);
bool theme_has_settings(const QString &themeDirAbs);

// Load/save raw theme-settings.json as a QJsonObject.
bool theme_settings_load(const QString &path, QJsonObject &outRoot, QString *err = nullptr);
bool theme_settings_save(const QString &path, const QJsonObject &root, QString *err = nullptr);

// Build an object of effective values: if "value" is null/empty => use "default".
// Output: { key: <effective json value>, ... }
QJsonObject theme_settings_effective_values(const QJsonObject &root);

// Dialog that dynamically builds editors for fields in theme-settings.json
class ThemeSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ThemeSettingsDialog(const QString &themeDirAbs, QWidget *parent = nullptr);

    // Returns true if a settings file exists and was loaded.
    bool isValid() const { return m_valid; }

private slots:
    void onResetAll();
    void onAccepted();

private:
    struct FieldUI {
        QString key;
        QString type;
        QVariant def;
        QVariant cur;
        QPointer<QWidget> editor; // primary widget
        QPointer<QWidget> extra;  // optional (e.g., value label)
        QJsonObject raw;
    };

    bool load();
    void buildUi();
    void syncUiFromJson();
    void syncJsonFromUi();

    QVariant fieldEffective(const QJsonObject &field) const;
    QVariant jsonToVariant(const QJsonValue &v) const;
    QJsonValue variantToJson(const QVariant &v) const;
    bool isEmptyValueForType(const QString &type, const QVariant &v) const;
    bool equalsJsonDefault(const QVariant &v, const QVariant &def) const;

    QString m_themeDirAbs;
    QString m_path;
    QJsonObject m_root;
    bool m_valid = false;

    QMap<QString, FieldUI> m_fields;
};
