#include "AlzModule.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../compression/peare/Bzip2Decoder.h"
#include "../fs/QFileByteStore.h"
#include "../../common/compression/DeflateDecoder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextCodec>

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

namespace peare {
namespace {

const std::size_t kMaxEntries = 1000000;
const unsigned kMaxVolumes = 1000;
const std::uint32_t kAlzSignature = UINT32_C(0x015a4c41);
const std::uint32_t kLocalSignature = UINT32_C(0x015a4c42);
const std::uint32_t kTrailerSignature = UINT32_C(0x015a4c43);
const std::uint32_t kDlzBlockSignature = UINT32_C(0x444c5a01);

struct AlzEntry {
    QStringList path;
    std::uint64_t dataOffset = 0;
    std::uint64_t packedSize = 0;
    std::uint64_t unpackedSize = 0;
    std::uint32_t crc = 0;
    std::uint32_t dosTime = 0;
    std::uint8_t attributes = 0;
    std::uint8_t method = 0;
    bool directory = false;
    bool encrypted = false;
    bool dataDescriptor = false;
};

std::uint16_t read16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t read32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t read64(const std::uint8_t* p)
{
    return std::uint64_t(read32(p)) | (std::uint64_t(read32(p + 4)) << 32);
}

fs::ByteStorePtr storeForFile(const QString& path)
{
    auto store = std::make_shared<fs::QFileByteStore>(path);
    return store->validate() ? store : fs::ByteStorePtr();
}

bool readVector(const fs::ByteStorePtr& source, std::uint64_t offset,
                std::uint64_t size, std::vector<std::uint8_t>* output)
{
    if (!source || !output || offset > std::uint64_t(source->capacity()) ||
        size > std::uint64_t(source->capacity()) - offset ||
        size > output->max_size()) return false;
    output->resize(static_cast<std::size_t>(size));
    std::size_t done = 0;
    while (done < output->size()) {
        const int request = static_cast<int>(std::min<std::size_t>(
            output->size() - done, 4U * 1024U * 1024U));
        const int count = source->read(static_cast<std::int64_t>(offset + done),
                                       output->data() + done, request);
        if (count <= 0 || count > request) return false;
        done += static_cast<std::size_t>(count);
    }
    return true;
}

QString decodeName(const std::uint8_t* bytes, std::size_t size)
{
    QTextCodec* utf8 = QTextCodec::codecForName("UTF-8");
    if (utf8) {
        QTextCodec::ConverterState state;
        const QString candidate = utf8->toUnicode(
            reinterpret_cast<const char*>(bytes), int(size), &state);
        if (state.invalidChars == 0 && candidate.toUtf8() ==
            QByteArray(reinterpret_cast<const char*>(bytes), int(size)))
            return candidate;
    }
    QTextCodec* cp949 = QTextCodec::codecForName("CP949");
    if (!cp949) cp949 = QTextCodec::codecForName("EUC-KR");
    return cp949 ? cp949->toUnicode(reinterpret_cast<const char*>(bytes), int(size))
                 : QString::fromLocal8Bit(reinterpret_cast<const char*>(bytes), int(size));
}

QStringList safePath(const QString& input)
{
    QString path = input;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char(':'))) return {};
    QStringList result;
    const QString forbidden = QStringLiteral("<>:\"|?*");
    for (QString part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (part == QStringLiteral(".")) continue;
        if (part == QStringLiteral("..")) return {};
        for (QChar& c : part)
            if (c.unicode() < 0x20 || forbidden.contains(c)) c = QLatin1Char('_');
        if (!part.isEmpty()) result.push_back(part);
    }
    return result;
}

bool validTrailer(const fs::ByteStorePtr& store, std::uint64_t offset,
                  std::uint8_t* marker)
{
    if (!store || !marker || offset > std::uint64_t(store->capacity()) ||
        std::uint64_t(store->capacity()) - offset < 16) return false;
    const std::vector<std::uint8_t> trailer = store->readRange(
        static_cast<std::int64_t>(offset), 16);
    if (trailer.size() != 16 || read32(trailer.data()) != kTrailerSignature ||
        read32(trailer.data() + 12) != UINT32_C(0x025a4c43) &&
        read32(trailer.data() + 12) != UINT32_C(0x035a4c43)) return false;
    *marker = trailer[15];
    return true;
}

QString nextVolumePath(const QString& firstPath, unsigned volume)
{
    if (volume >= 1000) return QString();
    const QFileInfo info(firstPath);
    const unsigned letter = volume / 100;
    const unsigned index = volume % 100;
    const QChar suffix(QChar(QLatin1Char('a').unicode() + int(letter)));
    return info.dir().filePath(info.completeBaseName() + QLatin1Char('.') + suffix +
                               QStringLiteral("%1").arg(index, 2, 10, QLatin1Char('0')));
}

fs::ByteStorePtr assembleVolumes(const QString& firstPath, const fs::ByteStorePtr& firstStore,
                                 QString* error)
{
    QString archivePath = firstPath;
    fs::ByteStorePtr archiveStore = firstStore;
    const QFileInfo openedInfo(firstPath);
    const QString openedSuffix = openedInfo.suffix().toLower();
    if (openedSuffix.size() == 3 && openedSuffix.at(0) >= QLatin1Char('a') &&
        openedSuffix.at(0) <= QLatin1Char('j') &&
        openedSuffix.at(1).isDigit() && openedSuffix.at(2).isDigit()) {
        archivePath = openedInfo.dir().filePath(openedInfo.completeBaseName() +
                                                QStringLiteral(".alz"));
        if (!QFileInfo::exists(archivePath)) {
            if (error) *error = QStringLiteral("ALZ first volume is missing: %1")
                .arg(QFileInfo(archivePath).fileName());
            return nullptr;
        }
        archiveStore = storeForFile(archivePath);
    }
    std::vector<fs::ByteStorePtr> parts;
    fs::ByteStorePtr current = archiveStore;
    for (unsigned volume = 0; volume < kMaxVolumes; ++volume) {
        if (!current || current->capacity() < 8) {
            if (error) *error = QStringLiteral("Truncated ALZ volume");
            return nullptr;
        }
        std::uint64_t prefix = 0;
        if (volume == 0) {
            const std::vector<std::uint8_t> first = current->readRange(0, 4);
            if (first.size() != 4 || read32(first.data()) != kAlzSignature) {
                if (error) *error = QStringLiteral("Invalid ALZ first-volume signature");
                return nullptr;
            }
        } else {
            const std::vector<std::uint8_t> head = current->readRange(0, 8);
            if (head.size() == 8 && read32(head.data()) == kAlzSignature) prefix = 8;
        }
        const std::uint64_t length = std::uint64_t(current->capacity());
        std::uint8_t marker = 0;
        const bool hasTrailer = length >= 16 && validTrailer(current, length - 16, &marker);
        if (hasTrailer && length - 16 < prefix) {
            if (error) *error = QStringLiteral("Invalid ALZ volume trailer");
            return nullptr;
        }
        if (hasTrailer && marker == 2) {
            parts.push_back(std::make_shared<fs::SubStore>(
                current, static_cast<std::int64_t>(prefix),
                static_cast<std::int64_t>(length - prefix)));
            return std::make_shared<fs::ConcatStore>(std::move(parts));
        }
        if (!hasTrailer) {
            const QString following = volume + 1 < kMaxVolumes
                ? nextVolumePath(archivePath, volume) : QString();
            if (!following.isEmpty() && QFileInfo::exists(following)) {
                if (error) *error = QStringLiteral("ALZ volume is missing its continuation marker");
                return nullptr;
            }
            parts.push_back(std::make_shared<fs::SubStore>(
                current, static_cast<std::int64_t>(prefix),
                static_cast<std::int64_t>(length - prefix)));
            return std::make_shared<fs::ConcatStore>(std::move(parts));
        }
        const std::uint64_t trailerOffset = length - 16;
        if (trailerOffset > prefix)
            parts.push_back(std::make_shared<fs::SubStore>(
                current, static_cast<std::int64_t>(prefix),
                static_cast<std::int64_t>(trailerOffset - prefix)));
        if (volume + 1 >= kMaxVolumes) break;
        const QString path = nextVolumePath(archivePath, volume);
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            if (error) *error = QStringLiteral("ALZ split archive is missing volume %1")
                .arg(QFileInfo(path).fileName());
            return nullptr;
        }
        current = storeForFile(path);
    }
    if (error) *error = QStringLiteral("ALZ split archive exceeds the supported volume sequence");
    return nullptr;
}

bool parseArchive(const fs::ByteStorePtr& file, std::vector<AlzEntry>* entries,
                  QString* error)
{
    if (!file || !entries || file->capacity() < 8) return false;
    const std::vector<std::uint8_t> signature = file->readRange(0, 8);
    if (signature.size() != 8 || read32(signature.data()) != kAlzSignature) return false;
    std::uint64_t offset = 8;
    const std::uint64_t capacity = static_cast<std::uint64_t>(file->capacity());
    while (offset < capacity) {
        if (capacity - offset < 4) return false;
        const std::vector<std::uint8_t> magic = file->readRange(
            static_cast<std::int64_t>(offset), 4);
        if (magic.size() != 4) return false;
        if (read32(magic.data()) == kTrailerSignature) {
            std::uint8_t marker = 0;
            if (validTrailer(file, offset, &marker) && marker == 2 && offset + 16 == capacity)
                return true;
            if (error) *error = QStringLiteral("Invalid ALZ archive ending");
            return false;
        }
        if (read32(magic.data()) == UINT32_C(0x015a4c45)) {
            if (capacity < 16 || offset > capacity - 16) return false;
            const std::uint64_t tailOffset = capacity - 16;
            std::uint8_t marker = 0;
            if (!validTrailer(file, tailOffset, &marker) || marker != 2) return false;
            const std::vector<std::uint8_t> tail = file->readRange(
                static_cast<std::int64_t>(tailOffset), 16);
            if (tail.size() != 16) return false;
            const std::uint32_t commentSize = read32(tail.data() + 4);
            if (commentSize < 4 || commentSize > tailOffset - offset) return false;
            offset += commentSize;
            continue;
        }
        if (capacity - offset >= 16) {
            const std::uint8_t first = magic[0];
            if (first == 'C' && magic[1] == 'L' && magic[2] == 'Z' && magic[3] == 1) {
                std::uint8_t marker = 0;
                if (validTrailer(file, offset, &marker) && marker == 2 &&
                    offset + 16 == capacity) return true;
                if (error) *error = QStringLiteral("Invalid ALZ archive ending");
                return false;
            }
        }
        if (read32(magic.data()) != kLocalSignature || entries->size() >= kMaxEntries ||
            capacity - offset < 13) return false;
        offset += 4;
        std::vector<std::uint8_t> fixed = file->readRange(
            static_cast<std::int64_t>(offset), 9);
        if (fixed.size() != 9) return false;
        const std::uint16_t nameSize = read16(fixed.data());
        const std::uint8_t attributes = fixed[2];
        const std::uint32_t dosTime = read32(fixed.data() + 3);
        const std::uint8_t descriptor = fixed[7];
        offset += 9;
        const unsigned widthCode = (descriptor & 0xf0U) >> 4;
        unsigned width = 0;
        if (widthCode == 1) width = 1;
        else if (widthCode == 2) width = 2;
        else if (widthCode == 4) width = 4;
        else if (widthCode == 8) width = 8;
        else if (widthCode != 0) return false;
        AlzEntry entry;
        entry.attributes = attributes;
        entry.dosTime = dosTime;
        entry.directory = (attributes & 0x10U) != 0;
        entry.encrypted = (descriptor & 0x01U) != 0;
        entry.dataDescriptor = (descriptor & 0x08U) != 0;
        if (width) {
            const std::size_t fieldsSize = 6U + 2U * width;
            if (fieldsSize > capacity - offset) return false;
            const std::vector<std::uint8_t> fields = file->readRange(
                static_cast<std::int64_t>(offset), static_cast<std::int64_t>(fieldsSize));
            if (fields.size() != fieldsSize) return false;
            entry.method = fields[0];
            entry.crc = read32(fields.data() + 2);
            if (width == 1) {
                entry.packedSize = fields[6];
                entry.unpackedSize = fields[7];
            } else if (width == 2) {
                entry.packedSize = read16(fields.data() + 6);
                entry.unpackedSize = read16(fields.data() + 8);
            } else if (width == 4) {
                entry.packedSize = read32(fields.data() + 6);
                entry.unpackedSize = read32(fields.data() + 10);
            } else {
                entry.packedSize = read64(fields.data() + 6);
                entry.unpackedSize = read64(fields.data() + 14);
            }
            offset += fieldsSize;
        }
        if (nameSize > capacity - offset) return false;
        const std::vector<std::uint8_t> rawName = file->readRange(
            static_cast<std::int64_t>(offset), nameSize);
        if (rawName.size() != nameSize) return false;
        entry.path = safePath(decodeName(rawName.data(), rawName.size()));
        if (entry.path.isEmpty()) return false;
        offset += nameSize;
        if (entry.encrypted) {
            if (capacity - offset < 12) return false;
            entry.dataOffset = offset + 12;
            offset += 12;
        } else {
            entry.dataOffset = offset;
        }
        if (entry.packedSize > capacity - offset ||
            entry.unpackedSize > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
            entry.packedSize > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            return false;
        if (entry.directory && entry.unpackedSize != 0) return false;
        if (width == 0 && !entry.directory) {
            entry.method = 0;
            entry.crc = compression::crc32(nullptr, 0);
        }
        if (entry.method > 3) {
            if (error) *error = QStringLiteral("Unsupported ALZ compression method %1")
                .arg(entry.method);
            return false;
        }
        entries->push_back(std::move(entry));
        offset += entries->back().packedSize;
    }
    return offset == capacity;
}

struct ZipCryptoKeys {
    std::uint32_t key0 = UINT32_C(0x12345678);
    std::uint32_t key1 = UINT32_C(0x23456789);
    std::uint32_t key2 = UINT32_C(0x34567890);

    void update(std::uint8_t value) {
        const auto& table = compression::crc32Table();
        key0 = (key0 >> 8) ^ table[0][(key0 ^ value) & 0xffU];
        key1 = (key1 + (key0 & 0xffU)) * UINT32_C(134775813) + 1U;
        key2 = (key2 >> 8) ^ table[0][(key2 ^ (key1 >> 24)) & 0xffU];
    }

    std::uint8_t decrypt(std::uint8_t value) {
        const std::uint32_t temp = key2 | 2U;
        const std::uint8_t plain = std::uint8_t(value ^ ((temp * (temp ^ 1U)) >> 8));
        update(plain);
        return plain;
    }
};

std::vector<std::vector<std::uint8_t> > passwordCandidates(const QString& password)
{
    std::vector<std::vector<std::uint8_t> > result;
    const auto add = [&result](const QByteArray& bytes) {
        if (bytes.isEmpty()) return;
        std::vector<std::uint8_t> candidate(
            reinterpret_cast<const std::uint8_t*>(bytes.constData()),
            reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size());
        if (std::find(result.begin(), result.end(), candidate) == result.end())
            result.push_back(std::move(candidate));
    };
    add(password.toUtf8());
    add(password.toLocal8Bit());
    if (QTextCodec* codec = QTextCodec::codecForName("CP949"))
        add(codec->fromUnicode(password));
    std::vector<std::uint8_t> lowBytes;
    lowBytes.reserve(std::size_t(password.size()));
    for (QChar c : password) lowBytes.push_back(std::uint8_t(c.unicode() & 0xffU));
    if (std::find(result.begin(), result.end(), lowBytes) == result.end())
        result.push_back(std::move(lowBytes));
    return result;
}

bool decodePayload(const AlzEntry& entry, const fs::ByteStorePtr& archive,
                   const QString& password, std::vector<std::uint8_t>* output)
{
    if (!output || entry.unpackedSize > output->max_size() ||
        entry.packedSize > output->max_size()) return false;
    std::vector<std::uint8_t> packed;
    if (!readVector(archive, entry.dataOffset, entry.packedSize, &packed)) return false;
    const auto decode = [&entry, output](const std::uint8_t* data, std::size_t size) {
        output->clear();
        if (entry.unpackedSize > std::numeric_limits<std::size_t>::max()) return false;
        const std::size_t expected = static_cast<std::size_t>(entry.unpackedSize);
        bool ok = false;
        if (entry.method == 0) {
            if (size == expected) {
                if (size) output->assign(data, data + size);
                ok = true;
            }
        } else if (entry.method == 2) {
            ok = compression::inflateRawExact(data, size, expected, nullptr, output);
        } else if (entry.method == 3) {
            ok = compression::inflateRawAlzObfuscatedExact(data, size, expected, output);
        } else if (entry.method == 1) {
            if (size >= 4 && std::memcmp(data, "DLZ\x01", 4) == 0) {
                ok = compression::decompressAlzDlzBzip2(data, size, expected, output);
            } else if (size >= 2 && data[0] == 'h' && data[1] >= '1' && data[1] <= '9') {
                std::vector<std::uint8_t> prefixed;
                prefixed.reserve(size + 2);
                prefixed.push_back('B');
                prefixed.push_back('Z');
                prefixed.insert(prefixed.end(), data, data + size);
                ok = compression::decompressBzip2(prefixed.data(), prefixed.size(),
                                                   expected, true, output);
            } else {
                ok = compression::decompressBzip2(data, size, expected, true, output);
            }
            ok = ok && output->size() == expected;
        }
        return ok && output->size() == expected &&
            compression::crc32(output->data(), output->size()) == entry.crc;
    };
    if (!entry.encrypted) return decode(packed.data(), packed.size());
    if (password.isNull() || password.isEmpty()) return false;
    std::vector<std::uint8_t> header;
    if (!readVector(archive, entry.dataOffset - 12, 12, &header)) return false;
    const std::uint8_t expectedCheck = entry.dataDescriptor
        ? std::uint8_t(entry.dosTime >> 8) : std::uint8_t(entry.crc >> 24);
    for (const std::vector<std::uint8_t>& candidate : passwordCandidates(password)) {
        if (candidate.empty()) continue;
        ZipCryptoKeys keys;
        for (std::uint8_t c : candidate) keys.update(c);
        std::vector<std::uint8_t> check;
        check.reserve(12);
        for (std::uint8_t c : header) check.push_back(keys.decrypt(c));
        if (check[11] != expectedCheck) continue;
        std::vector<std::uint8_t> decrypted;
        decrypted.reserve(packed.size());
        for (std::uint8_t c : packed) decrypted.push_back(keys.decrypt(c));
        if (decode(decrypted.data(), decrypted.size())) return true;
    }
    output->clear();
    return false;
}

class AlzMemberStore final : public fs::IByteStore {
public:
    AlzMemberStore(AlzEntry entry, fs::ByteStorePtr archive, QString password)
        : entry_(std::move(entry)), archive_(std::move(archive)), password_(std::move(password)) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(entry_.unpackedSize); }
    bool cheapRandomAccess() const override { return false; }
    int read(std::int64_t offset, std::uint8_t* destination, int count) const override
    {
        if (offset < 0 || count <= 0 || !destination || offset >= capacity() || !validate()) return 0;
        const std::size_t start = static_cast<std::size_t>(offset);
        const std::size_t amount = std::min<std::size_t>(
            data_.size() - start, static_cast<std::size_t>(count));
        std::memcpy(destination, data_.data() + start, amount);
        return static_cast<int>(amount);
    }
    bool validate() const override
    {
        std::call_once(loadOnce_, [this] {
            try { valid_ = decodePayload(entry_, archive_, password_, &data_); }
            catch (...) { data_.clear(); valid_ = false; }
        });
        return valid_;
    }

private:
    AlzEntry entry_;
    fs::ByteStorePtr archive_;
    QString password_;
    mutable std::once_flag loadOnce_;
    mutable std::vector<std::uint8_t> data_;
    mutable bool valid_ = false;
};

} // namespace

ModulePtr AlzModule::open(const QString& filePath, const QString& password)
{
    return open(filePath, filePath, password);
}

ModulePtr AlzModule::open(const QString& filePath, const QString& sourceName,
                          const QString& password)
{
    const fs::ByteStorePtr physical = storeForFile(filePath);
    if (!physical) return open(physical, sourceName, password);
    QString error;
    fs::ByteStorePtr archive = assembleVolumes(filePath, physical, &error);
    if (!archive) {
        auto module = peare::makeUnique<AlzModule>();
        module->info_.filePath = sourceName;
        module->info_.format = ModuleFormat::ALZ;
        module->info_.description = QStringLiteral("ALZ archive");
        module->info_.error = error;
        return ModulePtr(std::move(module));
    }
    return open(archive, sourceName, password);
}

ModulePtr AlzModule::open(const QByteArray& data, const QString& logicalName,
                          const QString& password)
{
    return open(std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()),
        static_cast<std::size_t>(data.size())), logicalName, password);
}

ModulePtr AlzModule::open(const fs::ByteStorePtr& file, const QString& sourceName,
                          const QString& password)
{
    auto module = peare::makeUnique<AlzModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::ALZ;
    module->info_.description = QStringLiteral("ALZ archive");
    std::vector<AlzEntry> entries;
    QString error;
    if (!parseArchive(file, &entries, &error)) {
        module->info_.error = error.isEmpty()
            ? QStringLiteral("Invalid or damaged ALZ archive") : error;
        return ModulePtr(std::move(module));
    }
    bool encrypted = false;
    for (const AlzEntry& item : entries) {
        if (item.encrypted) encrypted = true;
        ResourceEntry entry;
        entry.type = item.directory ? QStringLiteral("ALZ_DIR") : QStringLiteral("ALZ_FILE");
        entry.name = item.path.last();
        entry.hierarchyPath = item.path.mid(0, item.path.size() - 1);
        entry.dataSize = item.unpackedSize;
        entry.isDirectory = item.directory;
        entry.isEmbeddedFile = !item.directory;
        entry.format = ModuleFormat::ALZ;
        if (!item.directory)
            entry.content = std::make_shared<AlzMemberStore>(item, file, password);
        module->resources_.push_back(std::move(entry));
    }
    if (encrypted && password.isEmpty())
        module->info_.openError = ModuleOpenError::PasswordRequired;
    module->info_.description = QStringLiteral("ALZ archive (%1 files)").arg(entries.size());
    return ModulePtr(std::move(module));
}

} // namespace peare
