#include "weather_themes.hpp"
#include "weather_common.hpp"
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#if QT_VERSION < QT_VERSION_CHECK(6,0,0)
  #include <QTextCodec>
#endif

QString default_themes_root_abs()
{
#ifdef _WIN32
    const char *binaryPath = obs_get_module_binary_path(obs_current_module());
    if (binaryPath && *binaryPath) {
        QDir dir = QFileInfo(QString::fromUtf8(binaryPath)).absoluteDir(); // obs-plugins/64bit
        if (dir.cdUp() && dir.cdUp()) {                                  // OBS/archive root
            const QString rootThemes = dir.absoluteFilePath("themes");
            if (QFileInfo(rootThemes).isDir())
                return QFileInfo(rootThemes).absoluteFilePath();
        }
    }
#endif

    char *raw = obs_module_file("themes");
    const QString moduleThemes = QString::fromUtf8(raw ? raw : "");
    if (raw)
        bfree(raw);
    return QFileInfo(moduleThemes).absoluteFilePath();
}

QVector<ThemeInfo> enumerate_themes(const QString &themesRootAbs)
{
    QVector<ThemeInfo> out;
    LOGI("[obs-weather] Themes root: %s", themesRootAbs.toUtf8().constData());

    QDir dir(themesRootAbs);
    if (!dir.exists()) return out;

    dir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
    const auto entries = dir.entryInfoList();
    for (const auto &fi : entries) {
        const QString id = fi.fileName();
        const QString base = fi.absoluteFilePath();

        const QFileInfo index(base + "/index.html");
        const QFileInfo manifest(base + "/manifest.ini");

        ThemeInfo ti;
        ti.id = id;

        // Theme is valid ONLY if both index.html and manifest.ini exist.
        if (index.exists() && manifest.exists()) {
            QSettings ini(manifest.absoluteFilePath(), QSettings::IniFormat);
        #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
            ini.setIniCodec(QTextCodec::codecForName("UTF-8"));
        #endif
            ti.name        = ini.value("name", id).toString();
            ti.description = ini.value("description", "").toString();
            ti.author      = ini.value("author", "").toString();
            ti.updated     = ini.value("last_update", "").toString();
            ti.valid = true;
        } else {
            if (!manifest.exists())
                ti.name = id + " (missing manifest.ini)";
            else
                ti.name = id + " (missing index.html)";
            ti.valid = false;
        }
        out.push_back(ti);
    }
    return out;
}
