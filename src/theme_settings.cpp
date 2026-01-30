#include "theme_settings.hpp"
#include "weather_common.hpp" // LOGI/LOGW

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

static QByteArray read_all(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

static bool write_atomic(const QString &destPath, const QByteArray &bytes, QString *err)
{
    const QString dir = QFileInfo(destPath).absolutePath();
    QDir().mkpath(dir);

    const QString tmp = destPath + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = QString("Cannot open for write: %1").arg(tmp);
        return false;
    }
    if (f.write(bytes) != bytes.size()) {
        if (err) *err = QString("Short write: %1").arg(tmp);
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.flush();
    f.close();

    QFile::remove(destPath);
    if (!QFile::rename(tmp, destPath)) {
        if (err) *err = QString("Rename failed: %1").arg(destPath);
        QFile::remove(tmp);
        return false;
    }
    return true;
}

// Small helper button with inline color preview.
class ColorPickButton final : public QPushButton {
public:
    explicit ColorPickButton(QWidget *parent = nullptr) : QPushButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setText("Pick…");
        setMinimumWidth(84);
        updateSwatch();
    }

    void setColor(const QColor &c)
    {
        m_color = c;
        updateSwatch();
    }
    QColor color() const { return m_color; }

private:
    void updateSwatch()
    {
        // Visual swatch via stylesheet background.
        const QString rgba = QString("rgba(%1,%2,%3,%4)")
                                 .arg(m_color.red())
                                 .arg(m_color.green())
                                 .arg(m_color.blue())
                                 .arg(m_color.alphaF());
        setStyleSheet(QString(
            "QPushButton{padding:4px 10px;border-radius:6px;border:1px solid rgba(0,0,0,0.20);}" 
            "QPushButton{background:%1;}" 
            "QPushButton:hover{border-color:rgba(0,0,0,0.35);}"
        ).arg(rgba));
    }

    QColor m_color{0, 0, 0, 0};
};

QString theme_settings_path(const QString &themeDirAbs)
{
    return QDir(themeDirAbs).absoluteFilePath("theme-settings.json");
}

bool theme_has_settings(const QString &themeDirAbs)
{
    return QFileInfo(theme_settings_path(themeDirAbs)).exists();
}

bool theme_settings_load(const QString &path, QJsonObject &outRoot, QString *err)
{
    outRoot = {};
    const QByteArray bytes = read_all(path);
    if (bytes.isEmpty()) {
        if (err) *err = QString("Cannot read: %1").arg(path);
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (doc.isNull() || !doc.isObject()) {
        if (err) *err = QString("Invalid JSON (%1 at %2)")
                            .arg(pe.errorString())
                            .arg(pe.offset);
        return false;
    }
    outRoot = doc.object();
    return true;
}

bool theme_settings_save(const QString &path, const QJsonObject &root, QString *err)
{
    const QJsonDocument doc(root);
    const QByteArray bytes = doc.toJson(QJsonDocument::Indented);
    return write_atomic(path, bytes, err);
}

static QVariant effective_value_for_field(const QJsonObject &field)
{
    const QJsonValue v = field.value("value");
    const QJsonValue d = field.value("default");

    auto isNullish = [](const QJsonValue &j) {
        return j.isNull() || j.isUndefined();
    };

    if (!isNullish(v)) {
        // Some types treat empty string as unset.
        if (v.isString() && v.toString().trimmed().isEmpty()) {
            // fallthrough to default
        } else {
            return v.toVariant();
        }
    }

    if (!isNullish(d))
        return d.toVariant();

    return QVariant();
}

QJsonObject theme_settings_effective_values(const QJsonObject &root)
{
    QJsonObject out;
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject f = it.value().toObject();
        const QVariant eff = effective_value_for_field(f);
        out.insert(it.key(), QJsonValue::fromVariant(eff));
    }
    return out;
}

// --------------------------- ThemeSettingsDialog -----------------------------

ThemeSettingsDialog::ThemeSettingsDialog(const QString &themeDirAbs, QWidget *parent)
    : QDialog(parent), m_themeDirAbs(themeDirAbs)
{
    setWindowTitle("Theme Settings");
    setModal(true);
    resize(520, 520);

    m_path = theme_settings_path(m_themeDirAbs);
    m_valid = load();
    buildUi();
    if (m_valid)
        syncUiFromJson();
}

bool ThemeSettingsDialog::load()
{
    if (!QFileInfo(m_path).exists())
        return false;

    QString err;
    if (!theme_settings_load(m_path, m_root, &err)) {
        LOGW("[obs-weather] Failed to load theme-settings.json: %s (%s)",
             m_path.toUtf8().constData(), err.toUtf8().constData());
        return false;
    }
    return true;
}

QVariant ThemeSettingsDialog::jsonToVariant(const QJsonValue &v) const
{
    if (v.isUndefined() || v.isNull())
        return QVariant();
    return v.toVariant();
}

QJsonValue ThemeSettingsDialog::variantToJson(const QVariant &v) const
{
    if (!v.isValid())
        return QJsonValue(QJsonValue::Null);
    return QJsonValue::fromVariant(v);
}

QVariant ThemeSettingsDialog::fieldEffective(const QJsonObject &field) const
{
    const QVariant vv = jsonToVariant(field.value("value"));
    const QString type = field.value("type").toString().trimmed().toLower();
    if (vv.isValid()) {
        if ((type == "text" || type == "string") && vv.toString().trimmed().isEmpty())
            ;
        else
            return vv;
    }
    return jsonToVariant(field.value("default"));
}

bool ThemeSettingsDialog::isEmptyValueForType(const QString &type, const QVariant &v) const
{
    if (!v.isValid())
        return true;
    if (type == "text" || type == "string")
        return v.toString().trimmed().isEmpty();
    return false;
}

bool ThemeSettingsDialog::equalsJsonDefault(const QVariant &v, const QVariant &def) const
{
    // Conservative equality: compare as string for colors, as double for numbers.
    if (!def.isValid())
        return false;

    if (v.typeId() == QMetaType::QString || def.typeId() == QMetaType::QString)
        return v.toString() == def.toString();

    if (v.canConvert<double>() && def.canConvert<double>())
        return qFuzzyCompare(v.toDouble() + 1.0, def.toDouble() + 1.0);

    return v == def;
}

void ThemeSettingsDialog::buildUi()
{
    auto *rootLay = new QVBoxLayout(this);
    rootLay->setContentsMargins(10, 10, 10, 10);

    if (!m_valid) {
        auto *lbl = new QLabel(this);
        lbl->setWordWrap(true);
        lbl->setText("This theme does not provide a theme-settings.json file.");
        rootLay->addWidget(lbl);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
        rootLay->addWidget(bb);
        return;
    }

    // Scroll area to handle lots of fields.
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    rootLay->addWidget(scroll, 1);

    auto *wrap = new QWidget(scroll);
    auto *wrapLay = new QVBoxLayout(wrap);
    wrapLay->setContentsMargins(6, 6, 6, 6);

    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignLeft);
    form->setFormAlignment(Qt::AlignTop);
    form->setVerticalSpacing(10);
    wrapLay->addLayout(form);
    wrapLay->addStretch(1);

    // Build fields
    for (auto it = m_root.begin(); it != m_root.end(); ++it) {
        if (!it.value().isObject())
            continue;

        const QString key = it.key();
        const QJsonObject f = it.value().toObject();
        const QString type = f.value("type").toString().trimmed().toLower();
        const QString label = f.value("label").toString().trimmed();

        FieldUI ui;
        ui.key = key;
        ui.type = type;
        ui.raw = f;
        ui.def = jsonToVariant(f.value("default"));
        ui.cur = fieldEffective(f);

        QWidget *editor = nullptr;

        if (type == "color") {
            auto *row = new QWidget(wrap);
            auto *hl = new QHBoxLayout(row);
            hl->setContentsMargins(0, 0, 0, 0);

            auto *btn = new ColorPickButton(row);
            btn->setToolTip("Pick a color (supports alpha).");

            auto *le = new QLineEdit(row);
            le->setPlaceholderText(ui.def.toString());
            le->setClearButtonEnabled(true);

            // Accept: #RGB, #RGBA, #RRGGBB, #RRGGBBAA, #AARRGGBB (Qt HexArgb)
            // We keep the user's text while typing; normalize on editingFinished.
            le->setMaxLength(12);
            le->setInputMethodHints(Qt::ImhPreferLatin | Qt::ImhNoPredictiveText);

            // Helpers: apply preview + basic validation feedback
            auto applyPreview = [btn, le]() {
                const QString raw = le->text().trimmed();

                if (raw.isEmpty()) {
                    // Empty means "use default"
                    le->setStyleSheet(QString());
                    le->setToolTip(QString());
                    btn->setColor(QColor(0, 0, 0, 0));
                    return;
                }

                // Accept: #RGB, #RGBA, #RRGGBB, #AARRGGBB (Qt), and #RRGGBBAA (converted)
                QColor c;
                c.setNamedColor(raw);

                if (!c.isValid()) {
                    // Try converting #RRGGBBAA -> #AARRGGBB
                    QString h = raw;
                    if (h.startsWith('#'))
                        h = h.mid(1);

                    if (h.size() == 8) {
                        const QString rr = h.mid(0, 2);
                        const QString gg = h.mid(2, 2);
                        const QString bb = h.mid(4, 2);
                        const QString aa = h.mid(6, 2);
                        c.setNamedColor("#" + aa + rr + gg + bb);
                    }
                }

                if (!c.isValid()) {
                    le->setStyleSheet("border:1px solid #fb7185; border-radius:6px;");
                    le->setToolTip("Invalid hex color. Examples: #RRGGBB, #AARRGGBB, #RRGGBBAA");
                    return;
                }

                le->setStyleSheet(QString());
                le->setToolTip(QString());

                // NOTE: background color (bgcolor) is often stored as fully transparent (#00RRGGBB)
                // because opacity is controlled separately (bgopacity). If alpha==0, preview would look
                // unchanged/invisible, so force preview alpha to opaque while keeping the text value intact.
                QColor preview = c;
                if (preview.alpha() == 0)
                    preview.setAlpha(255);

                btn->setColor(preview);
            };

            // Init from current effective value
            {
                const QString cur = ui.cur.toString().trimmed();
                if (!cur.isEmpty()) le->setText(cur);
                applyPreview();
            }

            // Live update preview while typing
            connect(le, &QLineEdit::textChanged, row, [applyPreview]() mutable {
                applyPreview();
            });

            // Normalize on finish (store canonical HexArgb uppercase when valid)
            connect(le, &QLineEdit::editingFinished, row, [le, applyPreview]() mutable {
                const QString raw = le->text().trimmed();
                if (raw.isEmpty()) {
                    le->setText(QString());
                    applyPreview();
                    return;
                }
                const QColor c(raw);
                if (!c.isValid()) {
                    applyPreview();
                    return;
                }
                le->setText(c.name(QColor::HexArgb).toUpper());
                applyPreview();
            });

            // Color picker dialog -> writes into input (which updates preview)
            connect(btn, &QPushButton::clicked, row, [this, btn, le, applyPreview]() mutable {
                const QColor base = QColor(le->text().trimmed()).isValid() ? QColor(le->text().trimmed()) : btn->color();
                const QColor picked = QColorDialog::getColor(base, this, "Select Color",
                                                             QColorDialog::ShowAlphaChannel);
                if (!picked.isValid())
                    return;
                le->setText(picked.name(QColor::HexArgb).toUpper());
                applyPreview();
            });

            hl->addWidget(btn, 0);
            hl->addWidget(le, 1);

            editor = row;
            ui.editor = btn;
            ui.extra = le;
        } else if (type == "bool") {
            auto *cb = new QCheckBox(wrap);
            cb->setChecked(ui.cur.toBool());
            editor = cb;
            ui.editor = cb;
        } else if (type == "select") {
            auto *combo = new QComboBox(wrap);
            const QJsonObject opts = f.value("options").toObject();
            for (auto oit = opts.begin(); oit != opts.end(); ++oit) {
                combo->addItem(oit.value().toString(), oit.key());
            }
            const int idx = combo->findData(ui.cur.toString());
            if (idx >= 0) combo->setCurrentIndex(idx);
            editor = combo;
            ui.editor = combo;
        } else if (type == "range") {
            const int minv = f.value("min").toInt(0);
            const int maxv = f.value("max").toInt(100);
            const int step = qMax(1, f.value("step").toInt(1));
            const int curv = ui.cur.isValid() ? ui.cur.toInt() : f.value("default").toInt(minv);

            auto *row = new QWidget(wrap);
            auto *hl = new QHBoxLayout(row);
            hl->setContentsMargins(0, 0, 0, 0);

            auto *slider = new QSlider(Qt::Horizontal, row);
            slider->setRange(minv, maxv);
            slider->setSingleStep(step);
            slider->setPageStep(step);
            slider->setValue(qBound(minv, curv, maxv));

            auto *spin = new QSpinBox(row);
            spin->setRange(minv, maxv);
            spin->setSingleStep(step);
            spin->setValue(slider->value());
            spin->setMaximumWidth(90);

            connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
            connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), slider, &QSlider::setValue);

            hl->addWidget(slider, 1);
            hl->addWidget(spin, 0);
            editor = row;
            ui.editor = slider;
            ui.extra = spin;
        } else if (type == "number") {
            // Use integer if default looks like int, else double.
            const bool useDouble = ui.def.isValid() && (ui.def.typeId() == QMetaType::Double || ui.def.toString().contains('.'));
            if (useDouble) {
                auto *sb = new QDoubleSpinBox(wrap);
                sb->setRange(-1e9, 1e9);
                sb->setDecimals(3);
                sb->setValue(ui.cur.toDouble());
                editor = sb;
                ui.editor = sb;
            } else {
                auto *sb = new QSpinBox(wrap);
                sb->setRange(-1000000000, 1000000000);
                sb->setValue(ui.cur.toInt());
                editor = sb;
                ui.editor = sb;
            }
        } else {
            // text/string fallback
            auto *le = new QLineEdit(wrap);
            le->setText(ui.cur.toString());
            if (ui.def.isValid())
                le->setPlaceholderText(ui.def.toString());
            editor = le;
            ui.editor = le;
        }

        const QString shownLabel = label.isEmpty() ? key : label;
        form->addRow(shownLabel, editor);
        m_fields.insert(key, ui);
    }

    scroll->setWidget(wrap);

    // Buttons
    auto *btnRow = new QHBoxLayout();
    rootLay->addLayout(btnRow);

    auto *reset = new QPushButton("Reset all", this);
    reset->setToolTip("Reset all fields to their defaults");
    reset->setCursor(Qt::PointingHandCursor);
    connect(reset, &QPushButton::clicked, this, &ThemeSettingsDialog::onResetAll);
    btnRow->addWidget(reset, 0);
    btnRow->addStretch(1);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bb, &QDialogButtonBox::accepted, this, &ThemeSettingsDialog::onAccepted);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    btnRow->addWidget(bb, 0);
}

void ThemeSettingsDialog::syncUiFromJson()
{
    for (auto it = m_fields.begin(); it != m_fields.end(); ++it) {
        auto &ui = it.value();
        const QVariant eff = fieldEffective(ui.raw);
        ui.cur = eff;

        if (ui.type == "color") {
            auto *btn = dynamic_cast<ColorPickButton *>(ui.editor.data());
            auto *val = qobject_cast<QLineEdit *>(ui.extra.data());
            if (btn && val) {
                const QColor c(eff.toString());
                btn->setColor(c.isValid() ? c : QColor(0, 0, 0, 0));
                val->setText(eff.toString().trimmed());
                // Trigger preview update for the paired button
                QMetaObject::invokeMethod(val, "editingFinished", Qt::QueuedConnection);
            }
        } else if (ui.type == "bool") {
            auto *cb = qobject_cast<QCheckBox *>(ui.editor.data());
            if (cb) cb->setChecked(eff.toBool());
        } else if (ui.type == "select") {
            auto *combo = qobject_cast<QComboBox *>(ui.editor.data());
            if (combo) {
                const int idx = combo->findData(eff.toString());
                if (idx >= 0) combo->setCurrentIndex(idx);
            }
        } else if (ui.type == "range") {
            auto *slider = qobject_cast<QSlider *>(ui.editor.data());
            if (slider) slider->setValue(eff.toInt());
        } else if (ui.type == "number") {
            if (auto *sb = qobject_cast<QSpinBox *>(ui.editor.data()))
                sb->setValue(eff.toInt());
            if (auto *dsb = qobject_cast<QDoubleSpinBox *>(ui.editor.data()))
                dsb->setValue(eff.toDouble());
        } else {
            auto *le = qobject_cast<QLineEdit *>(ui.editor.data());
            if (le) le->setText(eff.toString());
        }
    }
}

void ThemeSettingsDialog::syncJsonFromUi()
{
    // Update "value" for each field. To keep configs clean:
    // - if user value is empty/nullish => set value = null
    // - if user value equals default => set value = null
    // - else set actual value
    for (auto it = m_fields.begin(); it != m_fields.end(); ++it) {
        auto &ui = it.value();
        QVariant v;

        if (ui.type == "color") {
            auto *val = qobject_cast<QLineEdit *>(ui.extra.data());
            QString s = val ? val->text().trimmed() : QString();
            if (!s.isEmpty()) {
                const QColor c(s);
                if (c.isValid())
                    s = c.name(QColor::HexArgb).toUpper();
            }
            v = s.isEmpty() ? QVariant() : QVariant(s);
        } else if (ui.type == "bool") {
            auto *cb = qobject_cast<QCheckBox *>(ui.editor.data());
            v = cb ? QVariant(cb->isChecked()) : QVariant();
        } else if (ui.type == "select") {
            auto *combo = qobject_cast<QComboBox *>(ui.editor.data());
            v = combo ? combo->currentData() : QVariant();
        } else if (ui.type == "range") {
            auto *slider = qobject_cast<QSlider *>(ui.editor.data());
            v = slider ? QVariant(slider->value()) : QVariant();
        } else if (ui.type == "number") {
            if (auto *sb = qobject_cast<QSpinBox *>(ui.editor.data()))
                v = sb->value();
            else if (auto *dsb = qobject_cast<QDoubleSpinBox *>(ui.editor.data()))
                v = dsb->value();
        } else {
            auto *le = qobject_cast<QLineEdit *>(ui.editor.data());
            v = le ? QVariant(le->text()) : QVariant();
        }

        const bool empty = isEmptyValueForType(ui.type, v);
        const bool sameAsDef = equalsJsonDefault(v, ui.def);

        QJsonObject f = ui.raw;
        if (empty || sameAsDef) {
            f.insert("value", QJsonValue(QJsonValue::Null));
        } else {
            f.insert("value", variantToJson(v));
        }
        ui.raw = f;
        m_root.insert(ui.key, f);
    }
}

void ThemeSettingsDialog::onResetAll()
{
    // Reset UI to defaults
    for (auto it = m_fields.begin(); it != m_fields.end(); ++it) {
        auto &ui = it.value();
        const QVariant def = ui.def;
        ui.cur = def;

        if (ui.type == "color") {
            auto *btn = dynamic_cast<ColorPickButton *>(ui.editor.data());
            auto *val = qobject_cast<QLineEdit *>(ui.extra.data());
            const QColor c(def.toString());
            if (btn) btn->setColor(c.isValid() ? c : QColor(0, 0, 0, 0));
            if (val) {
                val->setText(def.toString().trimmed());
                QMetaObject::invokeMethod(val, "editingFinished", Qt::QueuedConnection);
            }
        } else if (ui.type == "bool") {
            if (auto *cb = qobject_cast<QCheckBox *>(ui.editor.data()))
                cb->setChecked(def.toBool());
        } else if (ui.type == "select") {
            if (auto *combo = qobject_cast<QComboBox *>(ui.editor.data())) {
                const int idx = combo->findData(def.toString());
                if (idx >= 0) combo->setCurrentIndex(idx);
            }
        } else if (ui.type == "range") {
            if (auto *slider = qobject_cast<QSlider *>(ui.editor.data()))
                slider->setValue(def.toInt());
        } else if (ui.type == "number") {
            if (auto *sb = qobject_cast<QSpinBox *>(ui.editor.data()))
                sb->setValue(def.toInt());
            if (auto *dsb = qobject_cast<QDoubleSpinBox *>(ui.editor.data()))
                dsb->setValue(def.toDouble());
        } else {
            if (auto *le = qobject_cast<QLineEdit *>(ui.editor.data()))
                le->setText(def.toString());
        }
    }
}

void ThemeSettingsDialog::onAccepted()
{
    syncJsonFromUi();

    QString err;
    if (!theme_settings_save(m_path, m_root, &err)) {
        QMessageBox::warning(this, "Save failed",
                             QString("Could not write theme-settings.json.\n\n%1\n\n%2")
                                 .arg(m_path)
                                 .arg(err));
        return;
    }

    accept();
}

