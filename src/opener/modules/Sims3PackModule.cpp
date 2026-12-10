#include "Sims3PackModule.h"

#include "../fs/QFileByteStore.h"

#include <QFileInfo>
#include <QXmlStreamReader>

#include <cstring>
#include <limits>
#include <vector>

namespace peare {
namespace {

const std::uint64_t kHeaderSize = 17;
const std::uint64_t kMaxManifestSize = 64ull * 1024ull * 1024ull;
const int kMaxPackagedFiles = 100000;

std::uint32_t readLe32(const std::uint8_t* data)
{
    return std::uint32_t(data[0]) | (std::uint32_t(data[1]) << 8) |
           (std::uint32_t(data[2]) << 16) | (std::uint32_t(data[3]) << 24);
}

std::uint16_t readLe16(const std::uint8_t* data)
{
    return std::uint16_t(data[0]) | (std::uint16_t(data[1]) << 8);
}

bool parseUnsigned(const QString& text, std::uint64_t* value)
{
    if (!value) return false;
    bool ok = false;
    const QString trimmed = text.trimmed();
    qulonglong parsed = trimmed.toULongLong(&ok, 0);
    if (!ok) parsed = trimmed.toULongLong(&ok, 10);
    if (!ok) return false;
    *value = std::uint64_t(parsed);
    return true;
}

QString cleanResourceName(QString name)
{
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (name.isEmpty() || name.startsWith(QLatin1Char('/')) ||
        (name.size() >= 2 && name.at(1) == QLatin1Char(':'))) return QString();

    QStringList parts;
    const QStringList input = name.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (const QString& part : input) {
        if (part.isEmpty() || part == QLatin1String(".")) continue;
        if (part == QLatin1String("..")) return QString();
        parts.push_back(part);
    }
    return parts.join(QLatin1Char('/'));
}

struct PackagedFile {
    QString name;
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
};

bool parsePackagedFile(QXmlStreamReader& xml, PackagedFile* file)
{
    bool haveName = false;
    bool haveOffset = false;
    bool haveLength = false;
    while (xml.readNextStartElement()) {
        const auto element = xml.name();
        if (element == QLatin1String("Name")) {
            file->name = xml.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            haveName = !file->name.isEmpty();
        } else if (element == QLatin1String("Offset")) {
            haveOffset = parseUnsigned(xml.readElementText(), &file->offset);
        } else if (element == QLatin1String("Length")) {
            haveLength = parseUnsigned(xml.readElementText(), &file->length);
        } else {
            xml.skipCurrentElement();
        }
        if (xml.hasError()) return false;
    }
    return haveName && haveOffset && haveLength;
}

bool parseManifest(const QByteArray& bytes, QVector<PackagedFile>* files)
{
    QXmlStreamReader xml(bytes);
    bool foundRoot = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        if (!foundRoot) {
            if (xml.name() != QLatin1String("Sims3Package")) return false;
            foundRoot = true;
            continue;
        }
        if (xml.name() != QLatin1String("PackagedFile")) {
            xml.skipCurrentElement();
            continue;
        }
        if (files->size() >= kMaxPackagedFiles) return false;
        PackagedFile file;
        if (!parsePackagedFile(xml, &file)) return false;
        file.name = cleanResourceName(file.name);
        if (file.name.isEmpty()) return false;
        files->push_back(file);
    }
    return foundRoot && !xml.hasError();
}

} // namespace

bool Sims3PackModule::hasHeader(const QByteArray& data)
{
    return data.size() >= int(kHeaderSize) && readLe32(
        reinterpret_cast<const std::uint8_t*>(data.constData())) == 7 &&
        data.mid(4, 7) == QByteArrayLiteral("TS3Pack");
}

ModulePtr Sims3PackModule::open(const QString& filePath)
{
    return open(filePath, QFileInfo(filePath).fileName());
}

ModulePtr Sims3PackModule::open(const QString& filePath, const QString& logicalName)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), logicalName);
}

ModulePtr Sims3PackModule::open(const QByteArray& data, const QString& logicalName)
{
    const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, logicalName);
}

ModulePtr Sims3PackModule::open(const fs::ByteStorePtr& file, const QString& sourceName)
{
    std::unique_ptr<Sims3PackModule> module(new Sims3PackModule());
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::SIMS3PACK;
    module->info_.description = QStringLiteral("The Sims 3 package");
    const auto fail = [&module](const QString& error) -> ModulePtr {
        module->info_.error = error;
        module->resources_.clear();
        return ModulePtr(module.release());
    };

    if (!file || file->capacity() < std::int64_t(kHeaderSize))
        return fail(QStringLiteral("Truncated Sims3Pack header"));
    const std::vector<std::uint8_t> header = file->readRange(0, std::int64_t(kHeaderSize));
    if (header.size() != kHeaderSize || readLe32(header.data()) != 7 ||
        std::memcmp(header.data() + 4, "TS3Pack", 7) != 0)
        return fail(QStringLiteral("Invalid Sims3Pack signature"));

    const std::uint16_t version = readLe16(header.data() + 11);
    const std::uint32_t manifestSize = readLe32(header.data() + 13);
    const std::uint64_t fileSize = std::uint64_t(file->capacity());
    if (version == 0 || manifestSize > kMaxManifestSize ||
        manifestSize > fileSize - kHeaderSize)
        return fail(QStringLiteral("Invalid Sims3Pack header lengths"));

    const std::uint64_t archiveStart = kHeaderSize + manifestSize;
    const std::vector<std::uint8_t> manifest = file->readRange(
        std::int64_t(kHeaderSize), std::int64_t(manifestSize));
    if (manifest.size() != manifestSize)
        return fail(QStringLiteral("Truncated Sims3Pack manifest"));
    const QByteArray manifestBytes(reinterpret_cast<const char*>(manifest.data()), int(manifest.size()));
    QVector<PackagedFile> packagedFiles;
    if (!parseManifest(manifestBytes, &packagedFiles))
        return fail(QStringLiteral("Malformed Sims3Pack manifest"));

    const std::uint64_t archiveSize = fileSize - archiveStart;
    for (const PackagedFile& packaged : packagedFiles) {
        if (packaged.offset > archiveSize || packaged.length > archiveSize - packaged.offset ||
            packaged.length > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
            archiveStart + packaged.offset > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            return fail(QStringLiteral("Sims3Pack member lies outside the archive section"));
        if (packaged.length > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            return fail(QStringLiteral("Sims3Pack member is too large"));

        ResourceEntry entry;
        entry.type = QStringLiteral("SIMS3PACK_FILE");
        entry.name = packaged.name.section(QLatin1Char('/'), -1);
        entry.hierarchyPath = packaged.name.section(QLatin1Char('/'), 0, -2)
            .split(QLatin1Char('/'), Qt::SkipEmptyParts);
        entry.language = QStringLiteral("neutral");
        entry.dataOffset = archiveStart + packaged.offset;
        entry.dataSize = packaged.length;
        entry.format = ModuleFormat::SIMS3PACK;
        entry.isEmbeddedFile = true;
        entry.content = std::make_shared<fs::SubStore>(
            file, std::int64_t(entry.dataOffset), std::int64_t(entry.dataSize));
        module->resources_.push_back(std::move(entry));
    }

    module->info_.headerOffset = 0;
    return ModulePtr(module.release());
}

} // namespace peare
