#include "AppleForkModule.h"

#include "../fs/QFileByteStore.h"

#include <QFile>
#include <QHash>
#include <limits>
#include <memory>

namespace peare {
namespace {

const quint32 kAppleSingleMagic = 0x00051600;
const quint32 kAppleDoubleMagic = 0x00051607;
const quint32 kVersion1 = 0x00010000;
const quint32 kVersion2 = 0x00020000;
const quint64 kHeaderSize = 26;
const quint64 kDescriptorSize = 12;

quint32 readBe32(const QByteArray& data, int offset)
{
    return (quint32(uchar(data.at(offset))) << 24) |
           (quint32(uchar(data.at(offset + 1))) << 16) |
           (quint32(uchar(data.at(offset + 2))) << 8) |
           quint32(uchar(data.at(offset + 3)));
}

bool readExact(const fs::IByteStore& source, qint64 offset, char* destination, int size)
{
    return offset >= 0 && size >= 0 && source.readExactlyChecked(
        offset, reinterpret_cast<std::uint8_t*>(destination), size);
}

QString entryName(quint32 id, quint32 version, bool appleDouble)
{
    if (appleDouble && id == 1) return QStringLiteral("External Data Fork (empty marker)");
    if (appleDouble && version == kVersion1 && id == 100)
        return QStringLiteral("Data Fork Pathname");
    if (id == 1) return QStringLiteral("Data Fork");
    if (id == 2) return QStringLiteral("Resource Fork");
    if (id == 3) return QStringLiteral("Real Name");
    if (id == 4) return QStringLiteral("Comment");
    if (id == 5) return QStringLiteral("Icon (B&W)");
    if (id == 6) return QStringLiteral("Icon (Color)");
    if (id == 7 && version == kVersion1) return QStringLiteral("File Info");
    if (version == kVersion2) {
        if (id == 8) return QStringLiteral("File Dates Info");
        if (id == 9) return QStringLiteral("Finder Info");
        if (id == 10) return QStringLiteral("Macintosh File Info");
        if (id == 11) return QStringLiteral("ProDOS File Info");
        if (id == 12) return QStringLiteral("MS-DOS File Info");
        if (id == 13) return QStringLiteral("AFP Short Name");
        if (id == 14) return QStringLiteral("AFP File Info");
        if (id == 15) return QStringLiteral("AFP Directory ID");
    }
    return QStringLiteral("Entry %1").arg(id, 8, 16, QLatin1Char('0')).toUpper();
}

bool parseHeader(const fs::ByteStorePtr& source, quint32* version, bool* appleDouble,
                 QVector<ResourceEntry>* resources)
{
    if (!source || !version || !appleDouble || !resources || !source->validate() ||
        source->capacity() < qint64(kHeaderSize))
        return false;

    QByteArray header(int(kHeaderSize), '\0');
    if (!readExact(*source, 0, header.data(), header.size()))
        return false;

    const quint32 magic = readBe32(header, 0);
    if (magic != kAppleSingleMagic && magic != kAppleDoubleMagic)
        return false;
    *appleDouble = magic == kAppleDoubleMagic;

    *version = readBe32(header, 4);
    if (*version != kVersion1 && *version != kVersion2)
        return false;

    const quint16 entryCount = (quint16(uchar(header.at(24))) << 8) |
                               quint16(uchar(header.at(25)));
    const quint64 tableEnd = kHeaderSize + quint64(entryCount) * kDescriptorSize;
    const quint64 capacity = quint64(source->capacity());
    if (tableEnd > capacity)
        return false;

    QByteArray descriptors(int(quint64(entryCount) * kDescriptorSize), '\0');
    if (!descriptors.isEmpty() &&
        !readExact(*source, qint64(kHeaderSize), descriptors.data(), descriptors.size()))
        return false;

    QVector<ResourceEntry> parsed;
    parsed.reserve(entryCount);
    QHash<quint32, quint32> nameCounts;
    for (quint32 index = 0; index < entryCount; ++index) {
        const int position = int(index * kDescriptorSize);
        const quint32 id = readBe32(descriptors, position);
        const quint32 offset = readBe32(descriptors, position + 4);
        const quint32 length = readBe32(descriptors, position + 8);
        const quint64 end = quint64(offset) + quint64(length);
        if (id == 0 || (id == 1 && *appleDouble && length != 0) || end > capacity ||
            (length != 0 && quint64(offset) < tableEnd))
            return false;

        ResourceEntry entry;
        entry.type = *appleDouble ? QStringLiteral("APPLE_DOUBLE_ENTRY")
                                  : QStringLiteral("APPLE_SINGLE_ENTRY");
        entry.name = entryName(id, *version, *appleDouble);
        const quint32 occurrence = ++nameCounts[id];
        if (occurrence > 1)
            entry.name += QStringLiteral(" (%1)").arg(occurrence);
        entry.baseId = id <= quint32(std::numeric_limits<int>::max()) ? int(id) : -1;
        entry.dataOffset = offset;
        entry.dataSize = length;
        entry.format = ModuleFormat::Unknown;
        entry.isEmbeddedFile = id == 2 || (!*appleDouble && id == 1);
        entry.content = std::make_shared<fs::SubStore>(source, offset, length);
        parsed.append(std::move(entry));
    }

    *resources = std::move(parsed);
    return true;
}

} // namespace

bool AppleForkModule::hasHeader(const QByteArray& data)
{
    if (data.size() < int(kHeaderSize) || readBe32(data, 0) != kAppleSingleMagic)
        return false;
    const quint32 version = readBe32(data, 4);
    return version == kVersion1 || version == kVersion2;
}

bool AppleForkModule::hasDoubleHeader(const QByteArray& data)
{
    if (data.size() < int(kHeaderSize) || readBe32(data, 0) != kAppleDoubleMagic)
        return false;
    const quint32 version = readBe32(data, 4);
    return version == kVersion1 || version == kVersion2;
}

ModulePtr AppleForkModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr AppleForkModule::open(const QByteArray& data, const QString& sourceName)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, sourceName);
}

ModulePtr AppleForkModule::open(const fs::ByteStorePtr& source, const QString& sourceName)
{
    std::unique_ptr<AppleForkModule> module(new AppleForkModule());
    module->info_.filePath = sourceName;
    quint32 version = 0;
    bool appleDouble = false;
    if (!parseHeader(source, &version, &appleDouble, &module->resources_)) {
        module->info_.error = QStringLiteral("Invalid or unsupported AppleSingle/AppleDouble file");
        return ModulePtr(module.release());
    }
    module->info_.format = appleDouble ? ModuleFormat::APPLE_DOUBLE : ModuleFormat::APPLE_SINGLE;
    module->info_.description = QStringLiteral("Apple%1 version %2; %3 entr%4")
        .arg(appleDouble ? QStringLiteral("Double") : QStringLiteral("Single"))
        .arg(version == kVersion1 ? QStringLiteral("1") : QStringLiteral("2"))
        .arg(module->resources_.size())
        .arg(module->resources_.size() == 1 ? QStringLiteral("y") : QStringLiteral("ies"));
    return ModulePtr(module.release());
}

} // namespace peare
