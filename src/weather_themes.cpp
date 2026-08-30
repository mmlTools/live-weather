#include "weather_themes.hpp"
#include "weather_common.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <limits>
#include <zlib.h>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <QTextCodec>
#endif

namespace {
constexpr quint64 MaxArchive = 128ull * 1024 * 1024;
constexpr quint64 MaxFile = 64ull * 1024 * 1024;
constexpr quint64 MaxExpanded = 256ull * 1024 * 1024;
constexpr int MaxEntries = 1024;

quint16 le16(const QByteArray &b, qsizetype p)
{
	return quint16(quint8(b[p])) | (quint16(quint8(b[p + 1])) << 8);
}
quint32 le32(const QByteArray &b, qsizetype p)
{
	return quint32(quint8(b[p])) | (quint32(quint8(b[p + 1])) << 8) |
	       (quint32(quint8(b[p + 2])) << 16) | (quint32(quint8(b[p + 3])) << 24);
}
bool inRange(qsizetype offset, quint64 length, qsizetype size)
{
	return offset >= 0 && quint64(offset) <= quint64(size) && length <= quint64(size) - quint64(offset);
}

QString cacheRoot()
{
	char *raw = obs_module_config_path("theme-cache");
	QString path = QString::fromUtf8(raw ? raw : "");
	if (raw)
		bfree(raw);
	if (path.isEmpty())
		path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
			       .absoluteFilePath("live-weather/theme-cache");
	return QFileInfo(path).absoluteFilePath();
}

QString findThemeRoot(const QString &root)
{
	auto valid = [](const QString &p) {
		return QFileInfo(QDir(p).absoluteFilePath("index.html")).isFile() &&
		       QFileInfo(QDir(p).absoluteFilePath("manifest.ini")).isFile();
	};
	if (valid(root))
		return root;
	QString found;
	for (const QFileInfo &entry : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		if (!valid(entry.absoluteFilePath()))
			continue;
		if (!found.isEmpty())
			return {};
		found = entry.absoluteFilePath();
	}
	return found;
}

bool safePath(const QString &raw, QString &clean, bool &directory)
{
	clean = raw;
	clean.replace('\\', '/');
	directory = clean.endsWith('/');
	while (clean.endsWith('/'))
		clean.chop(1);
	if (clean.isEmpty())
		return directory;
	if (clean.startsWith('/') || clean.contains(':'))
		return false;
	for (const QString &part : clean.split('/', Qt::KeepEmptyParts)) {
		if (part.isEmpty() || part == "." || part == "..")
			return false;
	}
	return true;
}

bool inflateRaw(const char *input, quint32 inputSize, QByteArray &output, quint32 outputSize)
{
	output.resize(qsizetype(outputSize));
	if (outputSize == 0)
		return true;
	z_stream stream{};
	stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input));
	stream.avail_in = inputSize;
	stream.next_out = reinterpret_cast<Bytef *>(output.data());
	stream.avail_out = outputSize;
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
		return false;
	const int rc = inflate(&stream, Z_FINISH);
	const bool ok = rc == Z_STREAM_END && stream.total_out == outputSize;
	inflateEnd(&stream);
	return ok;
}

bool extractZip(const QByteArray &zip, const QString &destination, QString *error)
{
	auto fail = [error](const QString &message) {
		if (error)
			*error = message;
		return false;
	};
	if (zip.size() < 22 || quint64(zip.size()) > MaxArchive)
		return fail("Archive is empty or exceeds the 128 MiB limit.");
	const qsizetype start = qMax<qsizetype>(0, zip.size() - 65557);
	qsizetype eocd = -1;
	for (qsizetype p = zip.size() - 22; p >= start; --p) {
		if (le32(zip, p) == 0x06054b50u) {
			eocd = p;
			break;
		}
	}
	if (eocd < 0)
		return fail("ZIP end-of-directory record is missing.");
	const quint16 entries = le16(zip, eocd + 10);
	const quint32 centralSize = le32(zip, eocd + 12);
	const quint32 centralOffset = le32(zip, eocd + 16);
	if (le16(zip, eocd + 4) || le16(zip, eocd + 6) || !entries || entries > MaxEntries || entries == 0xffff ||
	    centralSize == 0xffffffffu || centralOffset == 0xffffffffu)
		return fail("Multi-disk, ZIP64, empty, or oversized archives are unsupported.");
	if (!inRange(centralOffset, centralSize, zip.size()))
		return fail("ZIP central directory is outside the archive.");

	QDir().mkpath(destination);
	quint64 expanded = 0;
	qsizetype cursor = centralOffset;
	for (int i = 0; i < entries; ++i) {
		if (!inRange(cursor, 46, zip.size()) || le32(zip, cursor) != 0x02014b50u)
			return fail("ZIP central directory is malformed.");
		const quint16 flags = le16(zip, cursor + 8);
		const quint16 method = le16(zip, cursor + 10);
		const quint32 expectedCrc = le32(zip, cursor + 16);
		const quint32 compressedSize = le32(zip, cursor + 20);
		const quint32 uncompressedSize = le32(zip, cursor + 24);
		const quint16 nameLen = le16(zip, cursor + 28);
		const quint16 extraLen = le16(zip, cursor + 30);
		const quint16 commentLen = le16(zip, cursor + 32);
		const quint32 externalAttributes = le32(zip, cursor + 38);
		const quint32 localOffset = le32(zip, cursor + 42);
		const quint64 recordSize = 46ull + nameLen + extraLen + commentLen;
		if (!inRange(cursor, recordSize, zip.size()))
			return fail("ZIP entry metadata is truncated.");
		if (flags & 0x1)
			return fail("Encrypted theme archives are unsupported.");
		if (method != 0 && method != 8)
			return fail(QString("Unsupported ZIP compression method %1.").arg(method));
		if (compressedSize == 0xffffffffu || uncompressedSize == 0xffffffffu || uncompressedSize > MaxFile ||
		    expanded + uncompressedSize > MaxExpanded)
			return fail("Theme archive exceeds safe extraction limits.");
		const quint32 unixMode = externalAttributes >> 16;
		if ((unixMode & 0170000u) == 0120000u)
			return fail("Symbolic links are not allowed in theme archives.");

		const QByteArray nameBytes = zip.mid(cursor + 46, nameLen);
		const QString rawName = (flags & 0x800) ? QString::fromUtf8(nameBytes) : QString::fromLocal8Bit(nameBytes);
		QString relative;
		bool directory = false;
		if (!safePath(rawName, relative, directory))
			return fail(QString("Unsafe archive path: %1").arg(rawName));
		cursor += qsizetype(recordSize);
		if (relative.isEmpty())
			continue;
		const QString outputPath = QDir(destination).absoluteFilePath(relative);
		if (directory) {
			if (!QDir().mkpath(outputPath))
				return fail(QString("Cannot create directory: %1").arg(relative));
			continue;
		}
		if (!inRange(localOffset, 30, zip.size()) || le32(zip, localOffset) != 0x04034b50u)
			return fail("ZIP local entry header is malformed.");
		const quint64 dataOffset = quint64(localOffset) + 30ull + le16(zip, localOffset + 26) +
					 le16(zip, localOffset + 28);
		if (dataOffset > quint64(std::numeric_limits<qsizetype>::max()) ||
		    !inRange(qsizetype(dataOffset), compressedSize, zip.size()))
			return fail("ZIP entry data is truncated.");

		QByteArray content;
		const char *input = zip.constData() + qsizetype(dataOffset);
		if (method == 0) {
			if (compressedSize != uncompressedSize)
				return fail("Stored ZIP entry has inconsistent sizes.");
			content = QByteArray(input, qsizetype(uncompressedSize));
		} else if (!inflateRaw(input, compressedSize, content, uncompressedSize)) {
			return fail(QString("Could not inflate archive entry: %1").arg(relative));
		}
		const uLong actualCrc = crc32(crc32(0L, Z_NULL, 0), reinterpret_cast<const Bytef *>(content.constData()),
					      uInt(content.size()));
		if (quint32(actualCrc) != expectedCrc)
			return fail(QString("CRC check failed for archive entry: %1").arg(relative));
		if (!QDir().mkpath(QFileInfo(outputPath).absolutePath()))
			return fail(QString("Cannot create parent directory for: %1").arg(relative));
		QFile output(outputPath);
		if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate) || output.write(content) != content.size())
			return fail(QString("Cannot write extracted file: %1").arg(relative));
		expanded += uncompressedSize;
	}
	return true;
}

QString materialize(const QString &archivePath, QString *error)
{
	QFile archive(archivePath);
	if (!archive.open(QIODevice::ReadOnly)) {
		if (error)
			*error = "Cannot open theme archive.";
		return {};
	}
	const QByteArray bytes = archive.readAll();
	const QByteArray fingerprint = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
	const QByteArray key = QCryptographicHash::hash(QFileInfo(archivePath).absoluteFilePath().toUtf8(),
							QCryptographicHash::Sha256)
				       .left(10)
				       .toHex();
	const QString cache = cacheRoot();
	QDir().mkpath(cache);
	const QString finalDir = QDir(cache).absoluteFilePath(QString::fromLatin1(key));
	QFile marker(QDir(finalDir).absoluteFilePath(".archive-sha256"));
	if (marker.open(QIODevice::ReadOnly) && marker.readAll().trimmed() == fingerprint) {
		const QString existing = findThemeRoot(finalDir);
		if (!existing.isEmpty())
			return existing;
	}

	const QString staging = finalDir + QString(".staging-%1").arg(QRandomGenerator::global()->generate64(), 0, 16);
	QString reason;
	if (!extractZip(bytes, staging, &reason)) {
		QDir(staging).removeRecursively();
		if (error)
			*error = reason;
		return {};
	}
	const QString stagedTheme = findThemeRoot(staging);
	if (stagedTheme.isEmpty()) {
		QDir(staging).removeRecursively();
		if (error)
			*error = "Archive must contain exactly one theme with index.html and manifest.ini.";
		return {};
	}
	const QString relativeTheme = QDir(staging).relativeFilePath(stagedTheme);
	QFile stagedMarker(QDir(staging).absoluteFilePath(".archive-sha256"));
	if (!stagedMarker.open(QIODevice::WriteOnly | QIODevice::Truncate) || stagedMarker.write(fingerprint) != fingerprint.size()) {
		QDir(staging).removeRecursively();
		if (error)
			*error = "Cannot write theme cache metadata.";
		return {};
	}
	stagedMarker.close();
	if ((QDir(finalDir).exists() && !QDir(finalDir).removeRecursively()) || !QDir().rename(staging, finalDir)) {
		QDir(staging).removeRecursively();
		if (error)
			*error = "Cannot activate the extracted theme cache.";
		return {};
	}
	return relativeTheme == "." ? finalDir : QDir(finalDir).absoluteFilePath(relativeTheme);
}
} // namespace

QString default_themes_root_abs()
{
#ifdef _WIN32
	const char *binaryPath = obs_get_module_binary_path(obs_current_module());
	if (binaryPath && *binaryPath) {
		QDir dir = QFileInfo(QString::fromUtf8(binaryPath)).absoluteDir();
		if (dir.cdUp() && dir.cdUp()) {
			const QString themes = dir.absoluteFilePath("themes");
			if (QFileInfo(themes).isDir())
				return QFileInfo(themes).absoluteFilePath();
		}
	}
#endif
	char *raw = obs_module_file("themes");
	const QString themes = QString::fromUtf8(raw ? raw : "");
	if (raw)
		bfree(raw);
	return QFileInfo(themes).absoluteFilePath();
}

QVector<ThemeInfo> enumerate_themes(const QString &themesRootAbs)
{
	QVector<ThemeInfo> out;
	LOGI("[obs-weather] Theme archive root: %s", themesRootAbs.toUtf8().constData());
	QDir dir(themesRootAbs);
	if (!dir.exists())
		return out;
	for (const QFileInfo &archive : dir.entryInfoList({"*.zip"}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
		ThemeInfo theme;
		theme.id = archive.completeBaseName();
		theme.archivePath = archive.absoluteFilePath();
		theme.runtimeDir = materialize(theme.archivePath, &theme.error);
		if (!theme.runtimeDir.isEmpty()) {
			QSettings ini(QDir(theme.runtimeDir).absoluteFilePath("manifest.ini"), QSettings::IniFormat);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
			ini.setIniCodec(QTextCodec::codecForName("UTF-8"));
#endif
			theme.name = ini.value("name", theme.id).toString();
			theme.description = ini.value("description").toString();
			theme.author = ini.value("author").toString();
			theme.updated = ini.value("last_update").toString();
			theme.valid = true;
		} else {
			theme.name = theme.id + " (invalid ZIP)";
			LOGW("[obs-weather] Invalid theme archive '%s': %s", theme.archivePath.toUtf8().constData(),
			     theme.error.toUtf8().constData());
		}
		out.push_back(theme);
	}
	return out;
}

QString resolve_theme_runtime_dir(const QString &themesRootAbs, const QString &themeId, QString *error)
{
	for (const ThemeInfo &theme : enumerate_themes(themesRootAbs)) {
		if (theme.id.compare(themeId, Qt::CaseInsensitive) == 0) {
			if (error)
				*error = theme.error;
			return theme.valid ? theme.runtimeDir : QString();
		}
	}
	if (error)
		*error = QString("Theme archive '%1.zip' was not found.").arg(themeId);
	return {};
}
