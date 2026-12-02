#include "QuakePakModule.h"

#include "../fs/QFileByteStore.h"

#include <QFile>
#include <limits>

namespace peare {
namespace {

const quint64 kHeaderSize = 12;
const quint64 kDirectoryEntrySize = 64;

quint32 readLe32(const char* data)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

bool readExact(const fs::IByteStore& source, qint64 offset, char* destination, int size)
{
    return offset >= 0 && size >= 0 && source.readExactlyChecked(
        offset, reinterpret_cast<std::uint8_t*>(destination), size);
}

bool directoryBounds(const QByteArray& header, quint64 sourceSize,
                     quint32* directoryOffset, quint32* directorySize)
{
    if (header.size() < int(kHeaderSize) || header.left(4) != QByteArrayLiteral("PACK"))
        return false;

    const quint32 offset = readLe32(header.constData() + 4);
    const quint32 size = readLe32(header.constData() + 8);
    if (size % kDirectoryEntrySize != 0 || offset > sourceSize ||
        quint64(size) > sourceSize - offset)
        return false;

    if (directoryOffset) *directoryOffset = offset;
    if (directorySize) *directorySize = size;
    return true;
}

QString entryName(const char* bytes)
{
    int length = 0;
    while (length < 56 && bytes[length] != '\0') ++length;
    return QString::fromLatin1(bytes, length);
}

} // namespace

bool QuakePakModule::hasHeader(const QByteArray& data, qint64 sourceSize)
{
    if (data.size() < int(kHeaderSize)) return false;
    const quint64 size = sourceSize >= 0 ? quint64(sourceSize) : quint64(data.size());
    return directoryBounds(data, size, nullptr, nullptr);
}

ModulePtr QuakePakModule::open(const QString& path)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

ModulePtr QuakePakModule::open(const QByteArray& data, const QString& name)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, name);
}

ModulePtr QuakePakModule::open(const fs::ByteStorePtr& source, const QString& name)
{
    std::unique_ptr<QuakePakModule> module(new QuakePakModule());
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::QUAKE_PAK;

    if (!source || !source->validate() || source->capacity() < qint64(kHeaderSize)) {
        module->info_.error = QStringLiteral("Truncated Quake PAK header");
        return ModulePtr(module.release());
    }

    QByteArray header(int(kHeaderSize), '\0');
    quint32 directoryOffset = 0;
    quint32 directorySize = 0;
    if (!readExact(*source, 0, header.data(), header.size()) ||
        !directoryBounds(header, quint64(source->capacity()), &directoryOffset, &directorySize)) {
        module->info_.error = QStringLiteral("Invalid Quake PAK directory bounds");
        return ModulePtr(module.release());
    }

    const quint32 count = directorySize / quint32(kDirectoryEntrySize);
    if (directorySize > quint32(std::numeric_limits<int>::max()) ||
        count > quint32(std::numeric_limits<int>::max())) {
        module->info_.error = QStringLiteral("Quake PAK directory has too many entries");
        return ModulePtr(module.release());
    }

    QByteArray directory(int(directorySize), '\0');
    if (directorySize != 0 && !readExact(*source, directoryOffset, directory.data(),
                                         directory.size())) {
        module->info_.error = QStringLiteral("Truncated Quake PAK directory");
        return ModulePtr(module.release());
    }

    for (quint32 i = 0; i < count; ++i) {
        const char* record = directory.constData() + quint64(i) * kDirectoryEntrySize;
        const QString path = entryName(record);
        const quint32 offset = readLe32(record + 56);
        const quint32 size = readLe32(record + 60);
        if (path.isEmpty() || offset > quint64(source->capacity()) ||
            quint64(size) > quint64(source->capacity()) - offset ||
            (size != 0 && (offset < kHeaderSize ||
             (quint64(offset) < quint64(directoryOffset) + directorySize &&
              quint64(offset) + size > directoryOffset)))) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("Invalid Quake PAK entry %1").arg(i);
            return ModulePtr(module.release());
        }

        ResourceEntry entry;
        entry.type = QStringLiteral("QUAKE_PAK_ENTRY");
        entry.name = path;
        entry.dataOffset = offset;
        entry.dataSize = size;
        entry.format = ModuleFormat::Unknown;
        entry.isEmbeddedFile = true;
        entry.content = std::make_shared<fs::SubStore>(source, qint64(offset), qint64(size));
        module->resources_.append(std::move(entry));
    }

    module->info_.description = QStringLiteral("Quake PAK archive (%1 files)").arg(count);
    return ModulePtr(module.release());
}

} // namespace peare
