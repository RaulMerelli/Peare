#include "BlakHoleModule.h"

#include "../compression/Crc32.h"
#include "DeflateDecoder.h"
#include "../compression/peare/LhaDecoder.h"
#include "../fs/QFileByteStore.h"

#include <QFile>
#include <QTextCodec>

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

namespace peare {
namespace {

const std::size_t kHeaderSize = 37;
const std::size_t kMaximumEntries = 1000000;
const std::uint64_t kMaximumMemberSize = UINT64_C(1) << 30;
const std::uint8_t kEncryptedFlag = 0x01;
const std::uint16_t kDirectoryAttribute = 0x10;

std::uint16_t readLe16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t readLe32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

bool readExact(const fs::IByteStore& source, std::int64_t offset,
               std::uint8_t* destination, int size)
{
    return offset >= 0 && size >= 0 && source.readExactlyChecked(offset, destination, size);
}

bool readVector(const fs::IByteStore& source, std::int64_t offset, std::uint64_t size,
                std::vector<std::uint8_t>* output)
{
    if (!output || size > std::uint64_t(std::numeric_limits<int>::max()) ||
        size > output->max_size() || offset < 0 || offset > source.capacity() ||
        size > std::uint64_t(source.capacity() - offset))
        return false;
    output->resize(std::size_t(size));
    return size == 0 || readExact(source, offset, output->data(), int(size));
}

QString decodeName(const std::uint8_t* bytes, std::size_t size)
{
    if (size > std::size_t(std::numeric_limits<int>::max())) return QString();
    return QString::fromLocal8Bit(reinterpret_cast<const char*>(bytes), int(size));
}

QString safeName(QString name)
{
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QString invalid = QStringLiteral("<>:\"|?*");
    QStringList parts;
    const QStringList input = name.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (QString part : input) {
        if (part == QStringLiteral(".")) continue;
        if (part == QStringLiteral("..")) part = QStringLiteral("_");
        for (int i = 0; i < part.size(); ++i)
            if (part.at(i).unicode() < 0x20 || invalid.contains(part.at(i)))
                part[i] = QLatin1Char('_');
        if (!part.isEmpty()) parts.push_back(part);
    }
    return parts.join(QLatin1Char('/'));
}

struct Entry {
    QString name;
    std::int64_t dataOffset = 0;
    std::uint32_t packedSize = 0;
    std::uint32_t unpackedSize = 0;
    std::uint32_t crc = 0;
    std::uint32_t fileDate = 0;
    std::uint8_t flags = 0;
    std::uint8_t method = 0;
    bool directory = false;
};

class ZipCryptoKeys {
public:
    ZipCryptoKeys() : key0_(0x12345678U), key1_(0x23456789U), key2_(0x34567890U) {}

    void update(std::uint8_t value)
    {
        const auto& table = compression::crc32Table();
        key0_ = (key0_ >> 8) ^ table[0][(key0_ ^ value) & 0xffU];
        key1_ = (key1_ + (key0_ & 0xffU)) * 134775813U + 1U;
        key2_ = (key2_ >> 8) ^ table[0][(key2_ ^ (key1_ >> 24)) & 0xffU];
    }

    std::uint8_t decrypt(std::uint8_t value)
    {
        const std::uint32_t temp = key2_ | 2U;
        const std::uint8_t plain = std::uint8_t(value ^ ((temp * (temp ^ 1U)) >> 8));
        update(plain);
        return plain;
    }

private:
    std::uint32_t key0_;
    std::uint32_t key1_;
    std::uint32_t key2_;
};

std::vector<std::vector<std::uint8_t> > passwordCandidates(const QString& password)
{
    std::vector<std::vector<std::uint8_t> > result;
    const auto add = [&result](const QByteArray& bytes) {
        std::vector<std::uint8_t> value(
            reinterpret_cast<const std::uint8_t*>(bytes.constData()),
            reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size());
        if (!value.empty() && std::find(result.begin(), result.end(), value) == result.end())
            result.push_back(std::move(value));
    };
    add(password.toUtf8());
    add(password.toLocal8Bit());
    if (QTextCodec* codec = QTextCodec::codecForName("CP437")) add(codec->fromUnicode(password));
    std::vector<std::uint8_t> lowBytes;
    lowBytes.reserve(std::size_t(password.size()));
    for (QChar c : password) lowBytes.push_back(std::uint8_t(c.unicode() & 0xffU));
    if (!lowBytes.empty() && std::find(result.begin(), result.end(), lowBytes) == result.end())
        result.push_back(std::move(lowBytes));
    return result;
}

bool decodeMember(const Entry& entry, const fs::ByteStorePtr& archive,
                  const QString& password, std::vector<std::uint8_t>* output)
{
    if (!output || entry.unpackedSize > kMaximumMemberSize ||
        entry.unpackedSize > output->max_size()) return false;

    std::vector<std::uint8_t> packed;
    if (!readVector(*archive, entry.dataOffset, entry.packedSize, &packed)) return false;
    const bool encrypted = (entry.flags & kEncryptedFlag) != 0;

    const auto decode = [&entry, output](const std::uint8_t* bytes, std::size_t size) {
        output->clear();
        const std::size_t expected = std::size_t(entry.unpackedSize);
        bool ok = false;
        if (entry.method == 0) {
            if (size == expected) {
                if (size) output->assign(bytes, bytes + size);
                ok = true;
            }
        } else if (entry.method == 2 || entry.method == 8) {
            ok = compression::inflateRawExact(bytes, size, expected, nullptr, output);
        } else if (entry.method == 1) {
            ok = compression::decompressLh("-lh5-", bytes, size, expected, output);
        } else if (entry.method == 3) {
            ok = compression::decompressLh("-lh6-", bytes, size, expected, output);
        }
        return ok && output->size() == expected &&
               compression::crc32(output->data(), output->size()) == entry.crc;
    };

    if (!encrypted) return decode(packed.data(), packed.size());
    if (password.isEmpty() || packed.size() < 12) return false;

    const std::uint8_t crcCheck = std::uint8_t(entry.crc >> 24);
    const std::uint8_t timeCheck = std::uint8_t(entry.fileDate >> 8);
    for (const std::vector<std::uint8_t>& candidate : passwordCandidates(password)) {
        ZipCryptoKeys keys;
        for (std::uint8_t c : candidate) keys.update(c);
        std::vector<std::uint8_t> decrypted;
        decrypted.reserve(packed.size());
        for (std::uint8_t c : packed) decrypted.push_back(keys.decrypt(c));
        if (decrypted[11] != crcCheck && decrypted[11] != timeCheck) continue;
        if (decode(decrypted.data() + 12, decrypted.size() - 12)) return true;
    }
    output->clear();
    return false;
}

class BlakHoleMemberStore final : public fs::IByteStore {
public:
    BlakHoleMemberStore(Entry entry, fs::ByteStorePtr archive, QString password)
        : entry_(std::move(entry)), archive_(std::move(archive)), password_(std::move(password)) {}

    std::int64_t capacity() const override { return std::int64_t(entry_.unpackedSize); }
    bool cheapRandomAccess() const override { return false; }
    int read(std::int64_t offset, std::uint8_t* destination, int count) const override
    {
        if (offset < 0 || count <= 0 || !destination || offset >= capacity() || !validate()) return 0;
        const std::size_t start = std::size_t(offset);
        const std::size_t amount = std::min<std::size_t>(
            decoded_.size() - start, std::size_t(count));
        std::memcpy(destination, decoded_.data() + start, amount);
        return int(amount);
    }
    bool validate() const override
    {
        std::call_once(loadOnce_, [this] {
            try { valid_ = decodeMember(entry_, archive_, password_, &decoded_); }
            catch (...) { decoded_.clear(); valid_ = false; }
        });
        return valid_;
    }

private:
    Entry entry_;
    fs::ByteStorePtr archive_;
    QString password_;
    mutable std::once_flag loadOnce_;
    mutable std::vector<std::uint8_t> decoded_;
    mutable bool valid_ = false;
};

bool parseEntry(const fs::ByteStorePtr& source, std::int64_t offset, Entry* entry,
                std::int64_t* nextOffset, QString* error)
{
    std::uint8_t header[kHeaderSize];
    if (!entry || !nextOffset || !readExact(*source, offset, header, int(kHeaderSize))) {
        if (error) *error = QStringLiteral("Truncated BlakHole record header");
        return false;
    }
    if (std::memcmp(header, "BH\x05\x07", 4) != 0 || readLe16(header + 4) == 0 ||
        header[6] != kHeaderSize) {
        if (error) *error = QStringLiteral("Invalid BlakHole record signature or header size");
        return false;
    }

    const std::uint16_t recordSize = readLe16(header + 4);
    const std::uint16_t nameSize = readLe16(header + 33);
    const std::uint16_t commentSize = readLe16(header + 35);
    if (std::uint64_t(header[6]) + nameSize + commentSize != recordSize ||
        recordSize > std::uint64_t(source->capacity() - offset)) {
        if (error) *error = QStringLiteral("Invalid BlakHole record length");
        return false;
    }
    const std::uint32_t packedSize = readLe32(header + 15);
    const std::uint32_t unpackedSize = readLe32(header + 19);
    const std::int64_t dataOffset = offset + recordSize;
    if (dataOffset < offset || packedSize > std::uint64_t(source->capacity() - dataOffset) ||
        unpackedSize > kMaximumMemberSize) {
        if (error) *error = QStringLiteral("BlakHole record payload is outside the archive");
        return false;
    }
    std::vector<std::uint8_t> name;
    if (!readVector(*source, offset + std::int64_t(kHeaderSize), nameSize, &name)) {
        if (error) *error = QStringLiteral("Cannot read BlakHole filename");
        return false;
    }

    const QString decodedName = decodeName(name.data(), name.size());
    const bool trailingSeparator = decodedName.endsWith(QLatin1Char('/')) ||
                                   decodedName.endsWith(QLatin1Char('\\'));
    entry->name = safeName(decodedName);
    entry->dataOffset = dataOffset;
    entry->packedSize = packedSize;
    entry->unpackedSize = unpackedSize;
    entry->crc = readLe32(header + 23);
    entry->fileDate = readLe32(header + 11);
    entry->flags = header[9];
    entry->method = header[10];
    entry->directory = (readLe16(header + 27) & kDirectoryAttribute) != 0 ||
                       trailingSeparator;
    if (entry->name.isEmpty() || entry->method != 0 && entry->method != 1 &&
        entry->method != 2 && entry->method != 3 && entry->method != 8) {
        if (error) *error = QStringLiteral("Unsupported or empty BlakHole entry");
        return false;
    }
    *nextOffset = dataOffset + packedSize;
    return *nextOffset >= dataOffset;
}

} // namespace

bool BlakHoleModule::hasHeader(const QByteArray& data)
{
    return data.size() >= 4 && data.left(4) == QByteArray::fromHex("42480507");
}

ModulePtr BlakHoleModule::open(const QString& path, const QString& password)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path, password);
}

ModulePtr BlakHoleModule::open(const QByteArray& data, const QString& logicalName,
                               const QString& password)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, logicalName, password);
}

ModulePtr BlakHoleModule::open(const fs::ByteStorePtr& source, const QString& logicalName,
                               const QString& password)
{
    std::unique_ptr<BlakHoleModule> module(new BlakHoleModule());
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BLAKHOLE;
    if (!source || !source->validate() || source->capacity() < std::int64_t(kHeaderSize)) {
        module->info_.error = QStringLiteral("Truncated BlakHole archive");
        return ModulePtr(module.release());
    }

    std::int64_t offset = 0;
    while (offset < source->capacity()) {
        if (module->resources_.size() >= int(kMaximumEntries)) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("BlakHole archive has too many records");
            return ModulePtr(module.release());
        }
        std::uint8_t prefix[4];
        if (source->capacity() - offset < 4 || !readExact(*source, offset, prefix, 4) ||
            std::memcmp(prefix, "BH\x05\x07", 4) != 0)
            break;

        Entry entry;
        std::int64_t nextOffset = 0;
        QString error;
        if (!parseEntry(source, offset, &entry, &nextOffset, &error) || nextOffset <= offset) {
            module->resources_.clear();
            module->info_.error = error.isEmpty()
                ? QStringLiteral("Invalid BlakHole archive record") : error;
            return ModulePtr(module.release());
        }

        ResourceEntry resource;
        resource.type = entry.directory ? QStringLiteral("BLAKHOLE_DIR")
                                        : QStringLiteral("BLAKHOLE_FILE");
        resource.name = entry.name;
        resource.dataOffset = quint64(entry.dataOffset);
        resource.dataSize = entry.unpackedSize;
        resource.format = ModuleFormat::Unknown;
        resource.isEmbeddedFile = !entry.directory;
        resource.content = std::make_shared<BlakHoleMemberStore>(entry, source, password);
        module->resources_.append(std::move(resource));
        offset = nextOffset;
    }

    if (module->resources_.isEmpty()) {
        module->info_.error = QStringLiteral("BlakHole archive contains no records");
        return ModulePtr(module.release());
    }
    module->info_.description = QStringLiteral("BlakHole archive (%1 entries)")
        .arg(module->resources_.size());
    return ModulePtr(module.release());
}

} // namespace peare
