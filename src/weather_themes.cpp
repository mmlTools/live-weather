#include "weather_themes.hpp"
#include "weather_common.hpp"
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#if QT_VERSION < QT_VERSION_CHECK(6,0,0)
  #include <QTextCodec>
#endif

static QString moduleDirAbs(const QString &relPath)
{
    char *path = obs_module_file(relPath.toUtf8().constData());
    const QString p = QString::fromUtf8(path ? path : "");
    if (path) bfree(path);
    return QFileInfo(p).absoluteFilePath();
}

QVector<ThemeInfo> enumerate_themes()
{
    QVector<ThemeInfo> out;
    const QString themesRoot = moduleDirAbs("themes");
    LOGI("[obs-weather] Themes root: %s", themesRoot.toUtf8().constData());

    QDir dir(themesRoot);
    if (!dir.exists()) return out;

    dir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
    const auto entries = dir.entryInfoList();
    for (const auto &fi : entries) {
        const QString id = fi.fileName();
        const QString base = fi.absoluteFilePath();

        const QFileInfo index(base + "/index.html");
        const QFileInfo style(base + "/style.css");
        const QFileInfo script(base + "/script.js");
        const QFileInfo manifest(base + "/manifest.ini");

        ThemeInfo ti;
        ti.id = id;

        if (index.exists() && style.exists() && script.exists() && manifest.exists()) {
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
            ti.name = id + " (incomplete)";
            ti.valid = false;
        }
        out.push_back(ti);
    }
    return out;
}
