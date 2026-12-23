#include "SparseBundleDisk.h"

#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>

#include <map>
#include <limits>

namespace peare {
namespace fs {
namespace {

struct BundleInfo {
    std::int64_t size = 0;
    std::int64_t bandSize = 0;
    std::uint64_t version = 0;
    bool type = false;
};

bool parseNumber(const QString& text, std::int64_t* value) {
    const QString s = text.trimmed();
    if (s.isEmpty()) return false;
    for (QChar c : s) if (c < QLatin1Char('0') || c > QLatin1Char('9')) return false;
    bool ok = false;
    const qlonglong n = s.toLongLong(&ok);
    if (!ok || n <= 0) return false;
    *value = n;
    return true;
}

bool readInfo(const QString& path, BundleInfo* info) {
    const QFileInfo metadata(QDir(path).filePath(QStringLiteral("Info.plist")));
    if (!metadata.isFile() || metadata.isSymLink() || metadata.isJunction() ||
        metadata.size() <= 0 || metadata.size() > 1024 * 1024) return false;
    QFile file(metadata.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) return false;
    QXmlStreamReader xml(&file);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("plist") ||
        !xml.readNextStartElement() || xml.name() != QLatin1String("dict")) return false;
    QStringList seen;
    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("key")) return false;
        const QString key = xml.readElementText();
        if (!xml.readNextStartElement()) return false;
        if (key == QStringLiteral("size") || key == QStringLiteral("band-size") ||
            key == QStringLiteral("bundle-backingstore-version") || key == QStringLiteral("diskimage-bundle-type")) {
            if (seen.contains(key)) return false;
            seen.append(key);
            if (key == QStringLiteral("diskimage-bundle-type")) {
                if (xml.name() != QLatin1String("string")) return false;
                info->type = xml.readElementText() == QStringLiteral("com.apple.diskimage.sparsebundle");
            } else {
                if (xml.name() != QLatin1String("integer") && xml.name() != QLatin1String("string")) return false;
                std::int64_t n = 0;
                if (!parseNumber(xml.readElementText(), &n)) return false;
                if (key == QStringLiteral("size")) info->size = n;
                else if (key == QStringLiteral("band-size")) info->bandSize = n;
                else info->version = std::uint64_t(n);
            }
        } else xml.skipCurrentElement();
    }
    while (!xml.atEnd()) xml.readNext();
    return !xml.hasError() && info->type && info->size > 0 && info->bandSize > 0 && info->version > 0;
}

struct Band {
    QString path;
    std::int64_t size;
    QDateTime modified;
};

class SparseBundleStore final : public IByteStore {
public:
    SparseBundleStore(BundleInfo info, std::map<std::uint64_t, Band> bands, const QString& root)
        : info_(info), bands_(std::move(bands)), root_(root),
          rootModified_(QFileInfo(root).lastModified()),
          bandsModified_(QFileInfo(QDir(root).filePath(QStringLiteral("bands"))).lastModified()),
          infoModified_(QFileInfo(QDir(root).filePath(QStringLiteral("Info.plist"))).lastModified()) {}
    std::int64_t capacity() const override { return info_.size; }
    bool validate() const override {
        const QDir root(root_);
        const QFileInfo directory(root_), bands(root.filePath(QStringLiteral("bands")));
        const QFileInfo metadata(root.filePath(QStringLiteral("Info.plist")));
        return directory.isDir() && directory.lastModified() == rootModified_ &&
               bands.isDir() && !bands.isSymLink() && !bands.isJunction() &&
               bands.lastModified() == bandsModified_ && metadata.isFile() &&
               !metadata.isSymLink() && !metadata.isJunction() && metadata.lastModified() == infoModified_;
    }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= info_.size) return 0;
        if (!validate()) return -1;
        const int wanted = int(std::min<std::int64_t>(count, info_.size - pos));
        int done = 0;
        while (done < wanted) {
            const std::int64_t at = pos + done, within = at % info_.bandSize;
            const int n = int(std::min<std::int64_t>(wanted - done, info_.bandSize - within));
            const auto band = bands_.find(std::uint64_t(at / info_.bandSize));
            int actual = 0;
            if (band != bands_.end()) {
                const QFileInfo current(band->second.path);
                if (!current.isFile() || current.isSymLink() || current.isJunction() ||
                    current.size() != band->second.size || current.lastModified() != band->second.modified)
                    return -1;
            }
            if (band != bands_.end() && within < band->second.size) {
                QFile file(band->second.path);
                const int available = int(std::min<std::int64_t>(n, band->second.size - within));
                if (!file.open(QIODevice::ReadOnly) || !file.seek(within)) return -1;
                while (actual < available) {
                    const qint64 got = file.read(reinterpret_cast<char*>(dst + done + actual), available - actual);
                    if (got <= 0) return -1;
                    actual += int(got);
                }
            }
            std::fill(dst + done + actual, dst + done + n, std::uint8_t(0));
            done += n;
        }
        return done;
    }
private:
    BundleInfo info_;
    std::map<std::uint64_t, Band> bands_;
    QString root_;
    QDateTime rootModified_, bandsModified_, infoModified_;
};

}  // namespace

bool isSparseBundle(const QString& path) {
    BundleInfo info;
    const QFileInfo bands(QDir(path).filePath(QStringLiteral("bands")));
    return QFileInfo(path).isDir() && bands.isDir() && !bands.isSymLink() && !bands.isJunction() &&
           readInfo(path, &info);
}

ByteStorePtr openSparseBundle(const QString& path, QStringList* sources, std::string* error) {
    const auto fail = [error](const char* message) -> ByteStorePtr {
        if (error) *error = message;
        return nullptr;
    };
    BundleInfo info;
    const QDir root(path);
    const QFileInfo bandsInfo(root.filePath(QStringLiteral("bands")));
    if (!bandsInfo.isDir() || bandsInfo.isSymLink() || bandsInfo.isJunction() || !readInfo(path, &info))
        return fail("Invalid sparsebundle metadata");
    if (info.version != 1) return fail("Unsupported sparsebundle backing-store version");
    if (info.size % 512 || info.bandSize % 512) return fail("Invalid sparsebundle geometry");
    const QFileInfo token(root.filePath(QStringLiteral("token")));
    if (token.exists() && (!token.isFile() || token.isSymLink() || token.isJunction() || token.size() != 0))
        return fail("Encrypted sparsebundle is not supported");
    const QDir dir(bandsInfo.absoluteFilePath());
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    std::map<std::uint64_t, Band> bands;
    QStringList paths;
    paths.append(root.filePath(QStringLiteral("Info.plist")));
    if (token.exists()) paths.append(token.absoluteFilePath());
    const QFileInfo backup(root.filePath(QStringLiteral("Info.bckup")));
    if (backup.exists()) paths.append(backup.absoluteFilePath());
    const std::uint64_t count = 1 + std::uint64_t(info.size - 1) / std::uint64_t(info.bandSize);
    for (const QFileInfo& entry : entries) {
        const QString name = entry.fileName();
        bool ok = false;
        const qulonglong index = name.toULongLong(&ok, 16);
        if (!ok || QString::number(index, 16).compare(name, Qt::CaseInsensitive) != 0) continue;
        if (!entry.isFile() || entry.isSymLink() || entry.isJunction() || index >= count ||
            entry.size() < 0 || entry.size() > info.bandSize || bands.count(index))
            return fail("Invalid sparsebundle band");
        bands[index] = Band{entry.absoluteFilePath(), entry.size(), entry.lastModified()};
        paths.append(entry.absoluteFilePath());
    }
    if (sources) *sources = paths;
    return std::make_shared<SparseBundleStore>(info, std::move(bands), root.absolutePath());
}

}  // namespace fs
}  // namespace peare
