#include "UnrealPakModule.h"
#include "Compat.h"
#include "GzipModule.h"
#include "../compression/Lz4Block.h"
#include "../compression/third_party/zstd/zstd.h"
#include "../compression/third_party/lzma/Aes.h"
#include "../../common/compression/AesInitialization.h"
#include "../../common/compression/DeflateDecoder.h"
#include "../fs/QFileByteStore.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QHash>
#include <QProcessEnvironment>
#include <QSet>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

namespace peare {
namespace {

const quint32 kPakMagic = 0x5a6f12e1U;
const quint32 kFlatDirectoryIndexMagic = 0x50464451U;
const quint32 kMaxPakEntries = 1000000U;
const quint32 kMaxIndexBytes = 512U * 1024U * 1024U;

typedef qint64 (*OodleDecompressFunction)(const void*, qint64, void*, qint64,
    int, int, int, void*, qint64, void*, void*, void*, qint64, int);

OodleDecompressFunction oodleDecompressFunction()
{
    struct Runtime {
        QLibrary library;
        OodleDecompressFunction decompress = nullptr;

        Runtime()
        {
            QStringList candidates;
            const QString configured = QProcessEnvironment::systemEnvironment()
                .value(QStringLiteral("PEARE_OODLE_LIBRARY"));
            if (!configured.isEmpty() && QFileInfo(configured).isAbsolute())
                candidates.push_back(configured);
            const QStringList names = QStringList()
                << QStringLiteral("oo2core_9_win64")
                << QStringLiteral("oo2core_8_win64")
                << QStringLiteral("oo2core_7_win64")
                << QStringLiteral("oo2core_6_win64")
                << QStringLiteral("oo2core_5_win64")
                << QStringLiteral("oo2core_4_win64")
                << QStringLiteral("oo2core_3_win64")
                << QStringLiteral("oo2core_2_win64")
                << QStringLiteral("oo2core_9_win32")
                << QStringLiteral("oo2core_8_win32")
                << QStringLiteral("oo2core_7_win32")
                << QStringLiteral("oo2core_6_win32")
                << QStringLiteral("oo2core_5_win32")
                << QStringLiteral("oo2core_4_win32")
                << QStringLiteral("oo2core_3_win32")
                << QStringLiteral("oo2core_2_win32")
                << QStringLiteral("oo2core")
                << QStringLiteral("liboo2corelinux64.so");
            const QDir applicationDir(QCoreApplication::applicationDirPath());
            for (const QString& name : names) {
                const QString path = applicationDir.filePath(name +
#ifdef Q_OS_WIN
                    QStringLiteral(".dll")
#elif defined(Q_OS_MACOS)
                    QStringLiteral(".dylib")
#else
                    QStringLiteral(".so")
#endif
                );
                if (QFileInfo::exists(path)) candidates.push_back(path);
            }
            for (const QString& candidate : candidates) {
                library.setFileName(candidate);
                if (!library.load()) continue;
                decompress = reinterpret_cast<OodleDecompressFunction>(
                    library.resolve("OodleLZ_Decompress"));
                if (decompress) return;
                library.unload();
            }
        }
    };
    static Runtime runtime;
    return runtime.decompress;
}


quint32 le32(const std::uint8_t* p)
{
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

quint64 le64(const std::uint8_t* p)
{
    return quint64(le32(p)) | (quint64(le32(p + 4)) << 32);
}

bool readExact(const fs::IByteStore& store, std::int64_t offset,
               std::uint8_t* output, std::size_t count)
{
    if (offset < 0 || count > std::size_t(std::numeric_limits<int>::max()) ||
        std::uint64_t(offset) > std::uint64_t(store.capacity()) ||
        count > std::uint64_t(store.capacity()) - std::uint64_t(offset)) return false;
    std::size_t done = 0;
    while (done < count) {
        const int request = static_cast<int>(std::min<std::size_t>(count - done, 4U * 1024U * 1024U));
        const int got = store.read(offset + std::int64_t(done), output + done, request);
        if (got <= 0 || got > request) return false;
        done += std::size_t(got);
    }
    return true;
}

class Cursor {
public:
    explicit Cursor(const QByteArray& bytes) : bytes_(bytes), position_(0) {}

    bool take32(quint32* value)
    {
        if (!value || remaining() < 4) return false;
        *value = le32(reinterpret_cast<const std::uint8_t*>(bytes_.constData() + position_));
        position_ += 4;
        return true;
    }

    bool take64(quint64* value)
    {
        if (!value || remaining() < 8) return false;
        *value = le64(reinterpret_cast<const std::uint8_t*>(bytes_.constData() + position_));
        position_ += 8;
        return true;
    }

    bool takeBytes(std::size_t count, QByteArray* value)
    {
        if (!value || count > std::size_t(remaining())) return false;
        *value = bytes_.mid(position_, int(count));
        position_ += int(count);
        return true;
    }

    bool takeString(QString* value)
    {
        quint32 rawLength = 0;
        if (!value || !take32(&rawLength)) return false;
        const qint32 length = static_cast<qint32>(rawLength);
        if (length == 0 || length == std::numeric_limits<qint32>::min()) return false;
        if (length > 0) {
            if (length > 16 * 1024 * 1024 || remaining() < length) return false;
            QByteArray text = bytes_.mid(position_, length);
            position_ += length;
            if (text.isEmpty() || text.at(text.size() - 1) != '\0') return false;
            text.chop(1);
            *value = QString::fromUtf8(text.constData(), text.size());
            return !value->contains(QChar(0));
        }
        const qint64 units = -qint64(length);
        if (units > 8 * 1024 * 1024 || units * 2 > remaining()) return false;
        QVector<ushort> text;
        text.reserve(int(units));
        for (qint64 i = 0; i < units; ++i) {
            const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(bytes_.constData() + position_);
            text.push_back(ushort(p[0]) | (ushort(p[1]) << 8));
            position_ += 2;
        }
        if (text.isEmpty() || text.last() != 0) return false;
        text.removeLast();
        *value = QString::fromUtf16(text.constData(), text.size());
        return !value->contains(QChar(0));
    }

    bool takeUtf8String(QString* value)
    {
        quint32 length = 0;
        if (!value || !take32(&length) || length > 16U * 1024U * 1024U ||
            length > quint32(remaining())) return false;
        const QByteArray text = bytes_.mid(position_, int(length));
        position_ += int(length);
        *value = QString::fromUtf8(text.constData(), text.size());
        return value->toUtf8() == text && !value->contains(QChar(0));
    }

    int position() const { return position_; }
    int remaining() const { return bytes_.size() - position_; }

private:
    QByteArray bytes_;
    int position_;
};

bool validIndexPadding(const Cursor& cursor, bool encrypted)
{
    return cursor.remaining() == 0 || (encrypted && cursor.remaining() < AES_BLOCK_SIZE);
}

struct Footer {
    quint32 version = 0;
    quint64 indexOffset = 0;
    quint64 indexSize = 0;
    QByteArray indexHash;
    QByteArray compressionMethods;
    bool encryptedIndex = false;
    bool frozenIndex = false;
    bool found = false;
};

bool parseAesKey(const QString& text, std::array<std::uint8_t, 32>* key)
{
    if (!key || !text.startsWith(QLatin1String("aes:"), Qt::CaseInsensitive)) return false;
    const QByteArray encoded = text.mid(4).toLatin1();
    QByteArray decoded;
    if (encoded.size() == 64) {
        bool isHex = true;
        for (char c : encoded)
            isHex = isHex && std::isxdigit(static_cast<unsigned char>(c));
        if (isHex) decoded = QByteArray::fromHex(encoded);
    }
    if (decoded.isEmpty()) {
        decoded = QByteArray::fromBase64(encoded);
        if (decoded.toBase64() != encoded) return false;
    }
    if (decoded.size() != 32) return false;
    std::copy(decoded.cbegin(), decoded.cend(), key->begin());
    return true;
}

bool decryptAesEcb(QByteArray* bytes, const std::array<std::uint8_t, 32>& key)
{
    if (!bytes || (bytes->size() % AES_BLOCK_SIZE) != 0) return false;
    compression::initializeAesTables();
    alignas(16) UInt32 schedule[AES_NUM_IVMRK_WORDS] = {};
    const std::array<std::uint8_t, AES_BLOCK_SIZE> zeroIv = {};
    Aes_SetKey_Dec(schedule + 4, key.data(), unsigned(key.size()));
    for (int offset = 0; offset < bytes->size(); offset += AES_BLOCK_SIZE) {
        alignas(16) Byte block[AES_BLOCK_SIZE];
        std::memcpy(block, bytes->constData() + offset, AES_BLOCK_SIZE);
        AesCbc_Init(schedule, zeroIv.data());
        AesCbc_Decode(schedule, block, 1);
        std::memcpy(bytes->data() + offset, block, AES_BLOCK_SIZE);
    }
    std::memset(schedule, 0, sizeof(schedule));
    return true;
}

quint64 aligned16(quint64 size)
{
    return size > std::numeric_limits<quint64>::max() - 15U
        ? std::numeric_limits<quint64>::max() : (size + 15U) & ~quint64(15U);
}

bool parseFooter(const fs::IByteStore& file, Footer* footer)
{
    if (!footer || file.capacity() < 44) return false;
    const std::size_t tailSize = std::size_t(std::min<std::int64_t>(file.capacity(), 256));
    std::vector<std::uint8_t> tail(tailSize);
    if (!readExact(file, file.capacity() - std::int64_t(tailSize), tail.data(), tail.size())) return false;
    for (std::size_t i = 0; i + 44 <= tail.size(); ++i) {
        if (le32(tail.data() + i) != kPakMagic) continue;
        const quint32 version = le32(tail.data() + i + 4);
        if (version > 13) continue;
        const std::size_t before = (version >= 7 ? 16U : 0U) + (version >= 4 ? 1U : 0U);
        const std::size_t methodBytes = version == 8 ? 128U :
            (version >= 8 ? 160U : 0U);
        const std::size_t frozenBytes = version == 9 ? 1U : 0U;
        if (i < before) continue;
        const std::size_t after = 44U + frozenBytes + methodBytes;
        const bool version8A = version == 8 && i + 44U + 128U == tail.size();
        const bool version8B = version == 8 && i + 44U + 160U == tail.size();
        if ((version == 8 && !version8A && !version8B) ||
            (version != 8 && i + after != tail.size())) continue;
        const std::size_t actualMethodBytes = version8B ? 160U : methodBytes;
        const std::uint8_t encrypted = version >= 4 ? tail[i - 1] : 0;
        if (encrypted > 1) continue;
        Footer candidate;
        candidate.version = version;
        candidate.encryptedIndex = encrypted != 0;
        candidate.indexOffset = le64(tail.data() + i + 8);
        candidate.indexSize = le64(tail.data() + i + 16);
        candidate.indexHash = QByteArray(reinterpret_cast<const char*>(tail.data() + i + 24), 20);
        candidate.found = true;
        if (version == 9 && tail[i + 44] > 1) continue;
        candidate.frozenIndex = version == 9 && tail[i + 44] != 0;
        if (version >= 8) {
            const std::size_t methodsOffset = i + 44U + frozenBytes;
            candidate.compressionMethods = QByteArray(
                reinterpret_cast<const char*>(tail.data() + methodsOffset), int(actualMethodBytes));
        }
        if (candidate.indexSize == 0 || candidate.indexSize > kMaxIndexBytes ||
            candidate.indexOffset > quint64(file.capacity()) ||
            candidate.indexSize > quint64(file.capacity()) - candidate.indexOffset ||
            candidate.indexOffset + candidate.indexSize >
                quint64(file.capacity() - std::int64_t(tailSize) + i - before)) continue;
        *footer = candidate;
        return true;
    }
    return false;
}

bool verifySha1(const QByteArray& bytes, const QByteArray& expected)
{
    return expected.size() == 20 &&
           QCryptographicHash::hash(bytes, QCryptographicHash::Sha1) == expected;
}

bool readIndexRegion(const fs::IByteStore& file, quint64 offset, quint64 size,
                     bool encrypted, const std::array<std::uint8_t, 32>& key,
                     const QByteArray& expected, QByteArray* output)
{
    if (!output || size > kMaxIndexBytes || size > quint64(std::numeric_limits<int>::max()) ||
        offset > quint64(file.capacity()) || size > quint64(file.capacity()) - offset ||
        (encrypted && (size % AES_BLOCK_SIZE) != 0)) return false;
    QByteArray bytes(int(size), Qt::Uninitialized);
    if (!readExact(file, std::int64_t(offset), reinterpret_cast<std::uint8_t*>(bytes.data()),
                   std::size_t(size)) || (encrypted && !decryptAesEcb(&bytes, key)) ||
        !verifySha1(bytes, expected)) return false;
    *output = bytes;
    return true;
}

struct Entry {
    QString path;
    quint64 offset = 0;
    quint64 size = 0;
    quint64 uncompressedSize = 0;
    quint32 methodIndex = 0;
    quint32 blockCount = 0;
    quint32 blockSize = 0;
    bool encrypted = false;
    bool deleted = false;
    std::vector<quint32> compressedBlockSizes;
    std::vector<quint64> blockStarts;
    std::vector<quint64> blockEnds;
    QByteArray hash;
    QString method;
    quint64 payloadOffset = 0;
};

quint64 storedSpan(const Entry& entry)
{
    if (entry.methodIndex == 0) return entry.encrypted ? aligned16(entry.size) : entry.size;
    if (!entry.encrypted) return entry.size;
    quint64 total = 0;
    for (quint32 blockSize : entry.compressedBlockSizes) {
        const quint64 aligned = aligned16(blockSize);
        if (aligned == std::numeric_limits<quint64>::max() ||
            total > std::numeric_limits<quint64>::max() - aligned)
            return std::numeric_limits<quint64>::max();
        total += aligned;
    }
    return total;
}

bool parseLegacyEntry(Cursor* cursor, quint32 version, bool version8A, Entry* entry)
{
    if (!cursor || !entry) return false;
    quint64 value64 = 0;
    quint32 value32 = 0;
    if (!cursor->take64(&entry->offset) || !cursor->take64(&entry->size) ||
        !cursor->take64(&entry->uncompressedSize)) return false;
    if (version == 8 && version8A) {
        QByteArray methodByte;
        if (!cursor->takeBytes(1, &methodByte)) return false;
        entry->methodIndex = std::uint8_t(methodByte.at(0));
    } else {
        if (!cursor->take32(&entry->methodIndex)) return false;
    }
    if (version == 1 && !cursor->take64(&value64)) return false;
    if (!cursor->takeBytes(20, &entry->hash)) return false;
    if (version >= 3) {
        if (entry->methodIndex != 0) {
            if (!cursor->take32(&value32) || value32 > 65535) return false;
            entry->blockCount = value32;
            entry->blockStarts.reserve(value32);
            entry->blockEnds.reserve(value32);
            for (quint32 i = 0; i < value32; ++i) {
                quint64 start = 0, end = 0;
                if (!cursor->take64(&start) || !cursor->take64(&end)) return false;
                entry->blockStarts.push_back(start);
                entry->blockEnds.push_back(end);
            }
        }
        QByteArray flags;
        if (!cursor->takeBytes(1, &flags) || !cursor->take32(&entry->blockSize)) return false;
        const std::uint8_t flagValue = std::uint8_t(flags.at(0));
        if ((flagValue & ~std::uint8_t(3)) != 0) return false;
        entry->encrypted = (flagValue & 1U) != 0;
        entry->deleted = (flagValue & 2U) != 0;
    }
    if (entry->methodIndex > 5 || entry->offset > quint64(std::numeric_limits<std::int64_t>::max()) ||
        entry->size > quint64(std::numeric_limits<std::int64_t>::max()) ||
        entry->uncompressedSize > quint64(std::numeric_limits<std::int64_t>::max()) ||
        (entry->methodIndex == 0 && entry->size != entry->uncompressedSize) ||
        (entry->methodIndex != 0 && (version < 3 || entry->blockCount == 0))) return false;
    return true;
}

bool safePath(QString* path)
{
    if (!path || path->isEmpty()) return false;
    path->replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (path->startsWith(QLatin1Char('/'))) path->remove(0, 1);
    const QStringList parts = path->split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const QString& part : parts)
        if (part == QLatin1String(".") || part == QLatin1String("..")) return false;
    *path = parts.join(QLatin1String("/"));
    return !path->contains(QChar(0));
}

QString compressionName(const QByteArray& table, quint32 index, quint32 version)
{
    if (index == 0) return QStringLiteral("None");
    if (version < 8) {
        if (index == 1) return QStringLiteral("Zlib");
        if (index == 2) return QStringLiteral("Gzip");
        if (index == 3) return QStringLiteral("Oodle");
        return QString();
    }
    const int methodCount = version == 8 ? 4 : 5;
    if (index > quint32(methodCount)) return QString();
    QByteArray name = table.mid(int(index - 1) * 32, 32);
    const int zero = name.indexOf('\0');
    if (zero >= 0) name.truncate(zero);
    return QString::fromLatin1(name);
}

bool parseEncodedEntry(const QByteArray& blob, int location, quint32 version,
                       Entry* entry)
{
    if (!entry || location < 0 || location > blob.size() - 4) return false;
    Cursor cursor(blob.mid(location));
    quint32 flags = 0;
    if (!cursor.take32(&flags)) return false;
    const bool offset32 = (flags & 0x80000000U) != 0;
    const bool uncompressed32 = (flags & 0x40000000U) != 0;
    const bool size32 = (flags & 0x20000000U) != 0;
    entry->methodIndex = (flags >> 23) & 0x3fU;
    entry->encrypted = (flags & 0x00400000U) != 0;
    entry->blockCount = (flags >> 6) & 0xffffU;
    entry->blockSize = flags & 0x3fU;
    quint32 value32 = 0;
    quint64 value64 = 0;
    if (entry->blockSize == 0x3fU) {
        if (!cursor.take32(&entry->blockSize)) return false;
    } else {
        entry->blockSize <<= 11;
    }
    if (offset32) {
        if (!cursor.take32(&value32)) return false;
        entry->offset = value32;
    } else if (cursor.take64(&value64)) entry->offset = value64;
    else return false;
    if (uncompressed32) {
        if (!cursor.take32(&value32)) return false;
        entry->uncompressedSize = value32;
    } else if (cursor.take64(&value64)) entry->uncompressedSize = value64;
    else return false;
    if (entry->methodIndex != 0) {
        if (size32) {
            if (!cursor.take32(&value32)) return false;
            entry->size = value32;
        } else if (cursor.take64(&value64)) entry->size = value64;
        else return false;
    } else {
        entry->size = entry->uncompressedSize;
    }
    if (entry->blockCount > 0 && (entry->blockCount > 1 || entry->encrypted)) {
        if (entry->blockCount > 65535) return false;
        entry->compressedBlockSizes.reserve(entry->blockCount);
        for (quint32 i = 0; i < entry->blockCount; ++i) {
            if (!cursor.take32(&value32)) return false;
            entry->compressedBlockSizes.push_back(value32);
        }
    }
    if (entry->uncompressedSize > quint64(std::numeric_limits<std::int64_t>::max()) ||
        entry->size > quint64(std::numeric_limits<std::int64_t>::max()) ||
        (entry->methodIndex == 0 && entry->blockCount != 0) ||
        (entry->methodIndex != 0 && entry->blockCount == 0)) return false;
    Q_UNUSED(version);
    return true;
}

class PakPayloadStore final : public fs::IByteStore {
public:
    PakPayloadStore(fs::ByteStorePtr file, Entry entry, std::array<std::uint8_t, 32> key,
                    bool hasKey)
        : file_(std::move(file)), entry_(std::move(entry)), key_(key), hasKey_(hasKey) {}

    std::int64_t capacity() const override
    {
        return entry_.uncompressedSize <= quint64(std::numeric_limits<std::int64_t>::max())
            ? std::int64_t(entry_.uncompressedSize) : -1;
    }

    bool validate() const override
    {
        return file_ && (!entry_.encrypted || hasKey_) && supportedMethod() && capacity() >= 0;
    }

    int read(std::int64_t position, std::uint8_t* output, int count) const override
    {
        if (!output || count <= 0 || position < 0 || position >= capacity() || !validate()) return 0;
        const int wanted = int(std::min<std::int64_t>(count, capacity() - position));
        if (entry_.methodIndex == 0) {
            if (!entry_.encrypted)
                return file_->read(std::int64_t(entry_.payloadOffset) + position, output, wanted);
            const quint64 logicalStart = quint64(position);
            const quint64 alignedStart = logicalStart & ~quint64(AES_BLOCK_SIZE - 1);
            const quint64 inBlock = logicalStart - alignedStart;
            const quint64 readSize = aligned16(inBlock + quint64(wanted));
            if (readSize == std::numeric_limits<quint64>::max() ||
                alignedStart > entry_.size || readSize > aligned16(entry_.size) - alignedStart ||
                entry_.payloadOffset + alignedStart > quint64(file_->capacity()) ||
                readSize > quint64(file_->capacity()) - entry_.payloadOffset - alignedStart ||
                readSize > quint64(std::numeric_limits<int>::max())) return 0;
            QByteArray decrypted(int(readSize), Qt::Uninitialized);
            if (!readExact(*file_, std::int64_t(entry_.payloadOffset + alignedStart),
                           reinterpret_cast<std::uint8_t*>(decrypted.data()), std::size_t(readSize)) ||
                !decryptAesEcb(&decrypted, key_)) return 0;
            std::memcpy(output, decrypted.constData() + inBlock, std::size_t(wanted));
            return wanted;
        }
        if (entry_.blockSize == 0 || entry_.blockStarts.size() != entry_.blockEnds.size()) return 0;
        int done = 0;
        while (done < wanted) {
            const quint64 logical = quint64(position + done);
            const quint64 blockIndex = logical / entry_.blockSize;
            if (blockIndex >= entry_.blockStarts.size() || !loadBlock(std::size_t(blockIndex))) return 0;
            const std::vector<std::uint8_t>& block = blocks_[std::size_t(blockIndex)];
            const std::size_t inBlock = std::size_t(logical % entry_.blockSize);
            if (inBlock >= block.size()) return 0;
            const int copied = int(std::min<std::size_t>(std::size_t(wanted - done), block.size() - inBlock));
            std::copy(block.begin() + std::ptrdiff_t(inBlock),
                      block.begin() + std::ptrdiff_t(inBlock + copied), output + done);
            done += copied;
        }
        return done;
    }

private:
    bool supportedMethod() const
    {
        return entry_.methodIndex == 0 || entry_.method.compare(QStringLiteral("Zlib"), Qt::CaseInsensitive) == 0 ||
               entry_.method.compare(QStringLiteral("Gzip"), Qt::CaseInsensitive) == 0 ||
               entry_.method.compare(QStringLiteral("LZ4"), Qt::CaseInsensitive) == 0 ||
               entry_.method.compare(QStringLiteral("Zstd"), Qt::CaseInsensitive) == 0 ||
               (entry_.method.compare(QStringLiteral("Oodle"), Qt::CaseInsensitive) == 0 &&
                oodleDecompressFunction() != nullptr);
    }

    bool loadBlock(std::size_t index) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (index >= entry_.blockStarts.size()) return false;
        if (blocks_.size() < entry_.blockStarts.size()) blocks_.resize(entry_.blockStarts.size());
        if (loaded_.size() < entry_.blockStarts.size()) loaded_.resize(entry_.blockStarts.size(), false);
        if (loaded_[index]) return !blocks_[index].empty() ||
            (entry_.uncompressedSize == 0 && entry_.blockCount == 0);
        loaded_[index] = true;
        const quint64 start = entry_.blockStarts[index];
        const quint64 end = entry_.blockEnds[index];
        if (end < start || end - start > quint64(std::numeric_limits<int>::max()) ||
            start > quint64(file_->capacity()) || end > quint64(file_->capacity())) return false;
        const quint64 expected = std::min<quint64>(entry_.blockSize,
            entry_.uncompressedSize - quint64(index) * entry_.blockSize);
        const quint64 logicalPackedSize = end - start;
        const quint64 physicalPackedSize = entry_.encrypted ? aligned16(logicalPackedSize) : logicalPackedSize;
        if (physicalPackedSize == std::numeric_limits<quint64>::max() ||
            physicalPackedSize > quint64(std::numeric_limits<int>::max()) ||
            start > quint64(file_->capacity()) || physicalPackedSize > quint64(file_->capacity()) - start ||
            expected > quint64(std::numeric_limits<std::size_t>::max())) return false;
        std::vector<std::uint8_t> packed = file_->readRange(std::int64_t(start), physicalPackedSize);
        if (packed.size() != physicalPackedSize) return false;
        if (entry_.encrypted) {
            QByteArray encrypted(reinterpret_cast<const char*>(packed.data()), int(packed.size()));
            if (!decryptAesEcb(&encrypted, key_)) return false;
            encrypted.truncate(int(logicalPackedSize));
            packed.assign(reinterpret_cast<const std::uint8_t*>(encrypted.constData()),
                          reinterpret_cast<const std::uint8_t*>(encrypted.constData()) + encrypted.size());
        }
        std::string error;
        if (entry_.method.compare(QStringLiteral("Zlib"), Qt::CaseInsensitive) == 0) {
            if (!compression::inflateZlibExact(packed.data(), packed.size(), std::size_t(expected),
                                               &blocks_[index], &error)) return false;
        } else if (entry_.method.compare(QStringLiteral("Gzip"), Qt::CaseInsensitive) == 0) {
            std::vector<std::uint8_t> member(packed.begin(), packed.end());
            if (member.size() < 18 || member[0] != 0x1f || member[1] != 0x8b) return false;
            const std::unique_ptr<GzipModule> gzip = GzipModule::open(std::move(member), QString());
            if (!gzip || !gzip->info().error.isEmpty() || gzip->resources().size() != 1) return false;
            const fs::ByteStorePtr content = gzip->resources().first().content;
            if (!content || content->capacity() != std::int64_t(expected)) return false;
            blocks_[index] = content->readRange(0, expected);
            if (blocks_[index].size() != expected) return false;
        } else if (entry_.method.compare(QStringLiteral("LZ4"), Qt::CaseInsensitive) == 0) {
            if (!decompressLz4Block(packed.data(), packed.size(), &blocks_[index], std::size_t(expected)))
                return false;
        } else if (entry_.method.compare(QStringLiteral("Zstd"), Qt::CaseInsensitive) == 0) {
            blocks_[index].resize(std::size_t(expected));
            const std::size_t result = ZSTD_decompress(blocks_[index].data(), blocks_[index].size(),
                                                       packed.data(), packed.size());
            if (ZSTD_isError(result) || result != blocks_[index].size()) {
                blocks_[index].clear();
                return false;
            }
        } else if (entry_.method.compare(QStringLiteral("Oodle"), Qt::CaseInsensitive) == 0) {
            const OodleDecompressFunction decompress = oodleDecompressFunction();
            if (!decompress || packed.size() > std::size_t(std::numeric_limits<qint64>::max()) ||
                expected > std::size_t(std::numeric_limits<qint64>::max())) return false;
            blocks_[index].resize(std::size_t(expected));
            const qint64 result = decompress(packed.data(), qint64(packed.size()),
                blocks_[index].data(), qint64(expected), 1, 0, 0,
                nullptr, 0, nullptr, nullptr, nullptr, 0, 0);
            if (result != qint64(expected)) {
                blocks_[index].clear();
                return false;
            }
        } else return false;
        return true;
    }

    fs::ByteStorePtr file_;
    Entry entry_;
    std::array<std::uint8_t, 32> key_;
    bool hasKey_;
    mutable std::mutex mutex_;
    mutable std::vector<std::vector<std::uint8_t> > blocks_;
    mutable std::vector<bool> loaded_;
};

fs::ByteStorePtr storeForFile(const QString& path)
{
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::ReadOnly)) return nullptr;
    const qint64 size = file->size();
    uchar* mapped = size > 0 ? file->map(0, size) : nullptr;
    if (mapped)
        return std::make_shared<fs::ExternalStore>(reinterpret_cast<const std::uint8_t*>(mapped),
            size, std::static_pointer_cast<void>(file));
    auto source = std::make_shared<fs::QFileByteStore>(path);
    return source->validate() ? source : fs::ByteStorePtr();
}

bool parseEntryHeader(const fs::IByteStore& file, Entry* entry)
{
    if (!entry || entry->offset > quint64(file.capacity())) return false;
    const std::size_t headerBytes = std::size_t(std::min<quint64>(
        quint64(file.capacity()) - entry->offset, 1024U * 1024U));
    if (headerBytes < 48) return false;
    const std::vector<std::uint8_t> raw = file.readRange(std::int64_t(entry->offset), headerBytes);
    if (raw.size() != headerBytes) return false;
    Cursor cursor(QByteArray(reinterpret_cast<const char*>(raw.data()), int(raw.size())));
    quint64 localOffset = 0;
    quint64 localSize = 0;
    quint64 localUncompressed = 0;
    quint32 localMethod = 0;
    if (!cursor.take64(&localOffset) || !cursor.take64(&localSize) ||
        !cursor.take64(&localUncompressed) || !cursor.take32(&localMethod)) return false;
    QByteArray localHash;
    if (!cursor.takeBytes(20, &localHash)) return false;
    quint32 localBlocks = 0;
    if (entry->methodIndex != 0) {
        if (!cursor.take32(&localBlocks) || localBlocks > 65535) return false;
        entry->blockStarts.reserve(localBlocks);
        entry->blockEnds.reserve(localBlocks);
        for (quint32 i = 0; i < localBlocks; ++i) {
            quint64 start = 0, end = 0;
            if (!cursor.take64(&start) || !cursor.take64(&end)) return false;
            if (start > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset ||
                end > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset) return false;
            entry->blockStarts.push_back(entry->offset + start);
            entry->blockEnds.push_back(entry->offset + end);
        }
    }
    const int flagOffset = cursor.position();
    if (cursor.remaining() < 5) return false;
    const std::vector<std::uint8_t>& bytes = raw;
    const std::uint8_t headerFlags = bytes[std::size_t(flagOffset)];
    if ((headerFlags & ~std::uint8_t(3)) != 0 || localOffset != 0 || localSize != entry->size ||
        localUncompressed != entry->uncompressedSize || localMethod != entry->methodIndex ||
        (headerFlags & 0x01U) != (entry->encrypted ? 0x01U : 0U) ||
        (headerFlags & 0x02U) != (entry->deleted ? 0x02U : 0U))
        return false;
    const quint32 blockSize = le32(bytes.data() + flagOffset + 1);
    if (entry->methodIndex != 0) {
        if (localBlocks != entry->blockCount || entry->blockStarts.size() != localBlocks) return false;
        if (blockSize == 0 || entry->blockSize == 0) return false;
        entry->blockSize = blockSize;
        if (entry->compressedBlockSizes.empty() && localBlocks == 1)
            entry->compressedBlockSizes.push_back(quint32(entry->size));
        if (entry->compressedBlockSizes.size() != localBlocks) return false;
        quint64 compressedTotal = 0;
        for (quint32 size : entry->compressedBlockSizes) compressedTotal += size;
        const quint64 storedTotal = storedSpan(*entry);
        if ((entry->encrypted ? storedTotal : compressedTotal) != entry->size) return false;
    }
    entry->payloadOffset = entry->offset + quint64(cursor.position()) + 5U;
    if (entry->methodIndex == 0) {
        const quint64 span = storedSpan(*entry);
        if (entry->payloadOffset > quint64(file.capacity()) ||
            span == std::numeric_limits<quint64>::max() ||
            span > quint64(file.capacity()) - entry->payloadOffset) return false;
    } else {
        quint64 expectedStart = entry->payloadOffset;
        for (std::size_t i = 0; i < entry->blockStarts.size(); ++i) {
            const quint64 logicalSize = entry->compressedBlockSizes[i];
            const quint64 physicalSize = entry->encrypted ? aligned16(logicalSize) : logicalSize;
            if (entry->blockEnds[i] < entry->blockStarts[i] ||
                entry->blockEnds[i] - entry->blockStarts[i] != logicalSize ||
                entry->blockStarts[i] != expectedStart ||
                physicalSize == std::numeric_limits<quint64>::max() ||
                physicalSize > quint64(file.capacity()) - expectedStart) return false;
            expectedStart += physicalSize;
        }
    }
    entry->hash = localHash;
    return true;
}

bool parseLegacyPayloadHeader(const fs::IByteStore& file, quint32 version,
                              bool version8A, Entry* entry)
{
    if (!entry || entry->offset > quint64(file.capacity())) return false;
    const std::size_t headerBytes = std::size_t(std::min<quint64>(
        quint64(file.capacity()) - entry->offset, 1024U * 1024U));
    if (headerBytes < 48) return false;
    const std::vector<std::uint8_t> raw = file.readRange(std::int64_t(entry->offset), headerBytes);
    if (raw.size() != headerBytes) return false;
    Cursor cursor(QByteArray(reinterpret_cast<const char*>(raw.data()), int(raw.size())));
    Entry local;
    if (!parseLegacyEntry(&cursor, version, version8A, &local) || local.offset != 0 ||
        local.size != entry->size || local.uncompressedSize != entry->uncompressedSize ||
        local.methodIndex != entry->methodIndex || local.hash != entry->hash ||
        local.blockCount != entry->blockCount || local.blockSize != entry->blockSize ||
        local.encrypted != entry->encrypted || local.deleted != entry->deleted ||
        local.blockStarts.size() != entry->blockStarts.size()) return false;
    const quint64 headerEnd = quint64(cursor.position());
    entry->payloadOffset = entry->offset + headerEnd;
    if (entry->methodIndex == 0) {
        const quint64 span = storedSpan(*entry);
        return entry->payloadOffset <= quint64(file.capacity()) &&
               span != std::numeric_limits<quint64>::max() &&
               span <= quint64(file.capacity()) - entry->payloadOffset;
    }
    quint64 compressedTotal = 0;
    quint64 storedTotal = 0;
    quint64 expectedStart = entry->payloadOffset;
    if (entry->compressedBlockSizes.empty()) {
        entry->compressedBlockSizes.reserve(local.blockStarts.size());
        for (std::size_t i = 0; i < local.blockStarts.size(); ++i) {
            if (local.blockEnds[i] < local.blockStarts[i] ||
                local.blockEnds[i] - local.blockStarts[i] > std::numeric_limits<quint32>::max())
                return false;
            entry->compressedBlockSizes.push_back(
                quint32(local.blockEnds[i] - local.blockStarts[i]));
        }
    }
    if (entry->compressedBlockSizes.size() != local.blockStarts.size()) return false;
    for (std::size_t i = 0; i < entry->blockStarts.size(); ++i) {
        quint64 start = local.blockStarts[i];
        quint64 end = local.blockEnds[i];
        if (version >= 5) {
            if (start > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset ||
                end > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset) return false;
            start += entry->offset;
            end += entry->offset;
        }
        const quint64 logicalSize = entry->compressedBlockSizes[i];
        const quint64 physicalSize = entry->encrypted ? aligned16(logicalSize) : logicalSize;
        if (start != entry->blockStarts[i] || end != entry->blockEnds[i] || end < start ||
            end - start != logicalSize || start != expectedStart ||
            physicalSize == std::numeric_limits<quint64>::max() ||
            physicalSize > quint64(file.capacity()) - expectedStart) return false;
        compressedTotal += end - start;
        if (storedTotal > std::numeric_limits<quint64>::max() - physicalSize) return false;
        storedTotal += physicalSize;
        expectedStart += physicalSize;
    }
    return (entry->encrypted ? storedTotal : compressedTotal) == entry->size;
}

class FrozenCursor {
public:
    explicit FrozenCursor(const QByteArray& bytes) : bytes_(bytes), position_(0) {}

    int position() const { return position_; }
    int size() const { return bytes_.size(); }

    bool seek(qint64 position)
    {
        if (position < 0 || position > bytes_.size()) return false;
        position_ = int(position);
        return true;
    }

    bool take8(quint8* value)
    {
        if (!value || remaining() < 1) return false;
        *value = quint8(bytes_.at(position_++));
        return true;
    }

    bool takeBytes(int count, QByteArray* value)
    {
        if (!value || count < 0 || count > remaining()) return false;
        *value = bytes_.mid(position_, count);
        position_ += count;
        return true;
    }

    bool take32(quint32* value)
    {
        if (!value || remaining() < 4) return false;
        *value = le32(reinterpret_cast<const std::uint8_t*>(bytes_.constData() + position_));
        position_ += 4;
        return true;
    }

    bool take64(quint64* value)
    {
        if (!value || remaining() < 8) return false;
        *value = le64(reinterpret_cast<const std::uint8_t*>(bytes_.constData() + position_));
        position_ += 8;
        return true;
    }

    bool takeString(QString* value)
    {
        const int pointerPosition = position_;
        quint64 pointer = 0;
        quint32 count = 0, maximum = 0;
        if (!take64(&pointer) || !take32(&count) || !take32(&maximum) ||
            count > maximum || maximum > 8U * 1024U * 1024U) return false;
        if (count == 0) {
            if (value) value->clear();
            return true;
        }
        qint64 dataPosition = 0;
        if (count != maximum || !pointerTarget(pointerPosition, pointer, &dataPosition) ||
            quint64(count) * 2U > quint64(bytes_.size()) - quint64(dataPosition)) return false;
        QVector<ushort> text;
        text.reserve(int(count));
        for (quint32 i = 0; i < count; ++i) {
            const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(
                bytes_.constData() + dataPosition + qint64(i) * 2);
            text.push_back(ushort(p[0]) | (ushort(p[1]) << 8));
        }
        if (text.isEmpty() || text.last() != 0) return false;
        text.removeLast();
        if (value) *value = QString::fromUtf16(text.constData(), text.size());
        return !value || !value->contains(QChar(0));
    }

    bool takeArrayHeader(qint64* dataPosition, quint32* count)
    {
        const int pointerPosition = position_;
        quint64 pointer = 0;
        quint32 maximum = 0;
        if (!take64(&pointer) || !take32(count) || !take32(&maximum) ||
            *count > maximum || maximum > kMaxPakEntries) return false;
        if (*count == 0) {
            *dataPosition = 0;
            return true;
        }
        return *count == maximum && pointerTarget(pointerPosition, pointer, dataPosition);
    }

    bool takeSparseHeader(qint64* dataPosition, quint32* slotCount,
                          std::vector<bool>* allocated)
    {
        if (!dataPosition || !slotCount || !allocated) return false;
        const int sparsePosition = position_;
        quint64 pointer = 0;
        quint32 maximum = 0;
        if (!take64(&pointer) || !take32(slotCount) || !take32(&maximum) ||
            *slotCount > maximum || maximum > kMaxPakEntries) return false;
        const int bitArrayPosition = position_;
        quint64 bitsPointer = 0;
        quint32 bitCount = 0, bitMaximum = 0;
        if (!take64(&bitsPointer) || !take32(&bitCount) || !take32(&bitMaximum) ||
            bitCount > bitMaximum || bitMaximum > kMaxPakEntries || bitCount < *slotCount)
            return false;
        allocated->assign(*slotCount, false);
        if (bitCount != 0) {
            qint64 bitsPosition = 0;
            if (!pointerTarget(bitArrayPosition, bitsPointer, &bitsPosition)) return false;
            const quint64 wordCount = (quint64(bitCount) + 31U) / 32U;
            if (wordCount * 4U > quint64(bytes_.size()) - quint64(bitsPosition)) return false;
            for (quint32 i = 0; i < *slotCount; ++i) {
                const std::uint8_t* word = reinterpret_cast<const std::uint8_t*>(
                    bytes_.constData() + bitsPosition + qint64(i / 32U) * 4);
                (*allocated)[i] = (le32(word) & (1U << (i % 32U))) != 0;
            }
        }
        quint32 unused = 0;
        if (!take32(&unused) || !take32(&unused)) return false;
        if (*slotCount == 0) {
            *dataPosition = 0;
            return true;
        }
        if (!pointerTarget(sparsePosition, pointer, dataPosition)) return false;
        return true;
    }

private:
    int remaining() const { return bytes_.size() - position_; }

    bool pointerTarget(int pointerPosition, quint64 pointer, qint64* target) const
    {
        if (!target || (pointer & 1U) == 0) return false;
        const qint64 relative = static_cast<qint64>(pointer) >> 1;
        if ((relative > 0 && relative > std::numeric_limits<qint64>::max() - pointerPosition) ||
            (relative < 0 && relative < -qint64(pointerPosition))) return false;
        const qint64 absolute = qint64(pointerPosition) + relative;
        if (absolute < 0 || absolute > bytes_.size()) return false;
        *target = absolute;
        return true;
    }

    const QByteArray& bytes_;
    int position_;
};

bool parseFrozenEntry(FrozenCursor* cursor, quint32 version, const QByteArray& methods,
                      Entry* entry)
{
    if (!cursor || !entry) return false;
    quint64 size = 0, uncompressed = 0;
    QByteArray hash;
    if (!cursor->take64(&entry->offset) || !cursor->take64(&size) ||
        !cursor->take64(&uncompressed)) return false;
    entry->size = size;
    entry->uncompressedSize = uncompressed;
    if (!cursor->takeBytes(20, &hash) || !cursor->seek(cursor->position() + 4)) return false;
    entry->hash = hash;
    qint64 blockData = 0;
    quint32 blockCount = 0;
    if (!cursor->takeArrayHeader(&blockData, &blockCount) || blockCount > 65535) return false;
    quint32 blockSize = 0, method = 0;
    quint8 flags = 0;
    if (!cursor->take32(&blockSize) || !cursor->take32(&method) || !cursor->take8(&flags) ||
        (flags & ~quint8(3)) != 0 || method > 5 ||
        entry->offset > quint64(std::numeric_limits<std::int64_t>::max()) ||
        entry->size > quint64(std::numeric_limits<std::int64_t>::max()) ||
        entry->uncompressedSize > quint64(std::numeric_limits<std::int64_t>::max())) return false;
    entry->methodIndex = method;
    entry->method = compressionName(methods, method, version);
    if (entry->method.isEmpty()) return false;
    entry->blockCount = blockCount;
    entry->blockSize = blockSize;
    entry->encrypted = (flags & 1U) != 0;
    entry->deleted = (flags & 2U) != 0;
    if ((method == 0 && (blockCount != 0 || size != uncompressed)) ||
        (method != 0 && (blockCount == 0 || blockSize == 0))) return false;
    if (blockCount != 0) {
        if (quint64(blockCount) * 16U > quint64(cursor->size()) - quint64(blockData)) return false;
        for (quint32 i = 0; i < blockCount; ++i) {
            if (!cursor->seek(blockData + qint64(i) * 16)) return false;
            quint64 start = 0, end = 0;
            if (!cursor->take64(&start) || !cursor->take64(&end)) return false;
            if (version >= 5) {
                if (start > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset ||
                    end > quint64(std::numeric_limits<std::int64_t>::max()) - entry->offset) return false;
                start += entry->offset;
                end += entry->offset;
            }
            entry->blockStarts.push_back(start);
            entry->blockEnds.push_back(end);
        }
    }
    return true;
}

bool parseFrozenIndex(const fs::ByteStorePtr& file, const Footer& footer,
                      const std::array<std::uint8_t, 32>& key, bool hasKey,
                      QVector<Entry>* entries, QString* error)
{
    if (!entries || footer.version != 9 || !footer.frozenIndex) return false;
    if (footer.encryptedIndex && !hasKey) {
        if (error) *error = QStringLiteral("Encrypted Unreal PAK index requires an AES key");
        return false;
    }
    QByteArray index;
    if (!readIndexRegion(*file, footer.indexOffset, footer.indexSize, footer.encryptedIndex,
                         key, footer.indexHash, &index)) {
        if (error) *error = QStringLiteral("Unreal PAK frozen index is truncated or has an invalid hash");
        return false;
    }
    FrozenCursor cursor(index);
    QString mountPoint;
    qint64 entryData = 0;
    quint32 entryCount = 0;
    if (!cursor.takeString(&mountPoint) || mountPoint.contains(QChar(0)) ||
        !cursor.takeArrayHeader(&entryData, &entryCount)) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK frozen index header");
        return false;
    }
    const int entriesHeaderEnd = cursor.position();
    QVector<Entry> frozenEntries;
    frozenEntries.reserve(int(entryCount));
    qint64 position = entryData;
    for (quint32 i = 0; i < entryCount; ++i) {
        if (!cursor.seek(position)) return false;
        Entry entry;
        if (!parseFrozenEntry(&cursor, footer.version, footer.compressionMethods, &entry)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK frozen entry");
            return false;
        }
        position = (cursor.position() + 7) & ~qint64(7);
        if (position > cursor.size()) return false;
        frozenEntries.push_back(entry);
    }
    if (!cursor.seek(entriesHeaderEnd)) return false;

    qint64 outerData = 0;
    quint32 outerSlots = 0;
    std::vector<bool> outerAllocated;
    if (!cursor.takeSparseHeader(&outerData, &outerSlots, &outerAllocated)) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK frozen directory map");
        return false;
    }
    const qint64 outerControlEnd = cursor.position();
    QSet<QString> paths;
    entries->clear();
    for (quint32 i = 0; i < outerSlots; ++i) {
        if (!outerAllocated[i]) continue;
        const qint64 slot = outerData + qint64(i) * 80;
        if (!cursor.seek(slot)) return false;
        QString directory;
        if (!cursor.takeString(&directory) || directory.contains(QChar(0))) return false;
        qint64 innerData = 0;
        quint32 innerSlots = 0;
        std::vector<bool> innerAllocated;
        if (!cursor.takeSparseHeader(&innerData, &innerSlots, &innerAllocated)) return false;
        const qint64 innerControlEnd = cursor.position();
        for (quint32 n = 0; n < innerSlots; ++n) {
            if (!innerAllocated[n]) continue;
            if (!cursor.seek(innerData + qint64(n) * 32)) return false;
            QString leaf;
            quint32 rawLocation = 0;
            if (!cursor.takeString(&leaf) || !cursor.take32(&rawLocation)) return false;
            QString path = directory;
            if (path.endsWith(QLatin1Char('/')) && leaf.startsWith(QLatin1Char('/')))
                leaf.remove(0, 1);
            if (!path.isEmpty() && !path.endsWith(QLatin1Char('/')) && !leaf.isEmpty())
                path.append(QLatin1Char('/'));
            path += leaf;
            if (!safePath(&path) || paths.contains(path) || rawLocation >= frozenEntries.size()) return false;
            paths.insert(path);
            Entry entry = frozenEntries.at(int(rawLocation));
            entry.path = path;
            if (!parseLegacyPayloadHeader(*file, footer.version, false, &entry)) {
                if (error) *error = QStringLiteral("Invalid Unreal PAK frozen payload header: %1").arg(path);
                return false;
            }
            const quint64 span = storedSpan(entry);
            if (entry.offset >= footer.indexOffset || entry.payloadOffset > footer.indexOffset ||
                span == std::numeric_limits<quint64>::max() ||
                span > footer.indexOffset - entry.payloadOffset) return false;
            if (!entry.deleted) entries->push_back(entry);
        }
        if (!cursor.seek(innerControlEnd + 12)) return false;
    }
    if (!cursor.seek(outerControlEnd + 12)) return false;
    return true;
}

bool parseLegacyIndex(const fs::ByteStorePtr& file, const Footer& footer,
                      const std::array<std::uint8_t, 32>& key, bool hasKey,
                      QVector<Entry>* entries, QString* error)
{
    if (footer.encryptedIndex && !hasKey) {
        if (error) *error = QStringLiteral("Encrypted Unreal PAK index requires an AES key (password format: aes:<64 hex digits> or aes:<base64>)");
        return false;
    }
    QByteArray index;
    if (!readIndexRegion(*file, footer.indexOffset, footer.indexSize, footer.encryptedIndex,
                         key, footer.indexHash, &index)) {
        if (error) *error = QStringLiteral("Unreal PAK index is truncated");
        return false;
    }
    Cursor cursor(index);
    QString mountPoint;
    quint32 count = 0;
    if (!cursor.takeString(&mountPoint) || !cursor.take32(&count) || count > kMaxPakEntries) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK legacy index header");
        return false;
    }
    entries->clear();
    const bool version8A = footer.version == 8 && footer.compressionMethods.size() == 128;
    for (quint32 i = 0; i < count; ++i) {
        Entry entry;
        if (!cursor.takeString(&entry.path) || !safePath(&entry.path) ||
            !parseLegacyEntry(&cursor, footer.version, version8A, &entry)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK legacy entry");
            return false;
        }
        entry.method = compressionName(footer.compressionMethods, entry.methodIndex, footer.version);
        if (entry.method.isEmpty()) {
            if (error) *error = QStringLiteral("Unreal PAK uses an unknown compression method");
            return false;
        }
        if (entry.offset >= footer.indexOffset || entry.offset >= quint64(file->capacity())) return false;
        if (footer.version >= 5) {
            for (std::size_t block = 0; block < entry.blockStarts.size(); ++block) {
                if (entry.blockStarts[block] > quint64(std::numeric_limits<std::int64_t>::max()) - entry.offset ||
                    entry.blockEnds[block] > quint64(std::numeric_limits<std::int64_t>::max()) - entry.offset)
                    return false;
                entry.blockStarts[block] += entry.offset;
                entry.blockEnds[block] += entry.offset;
            }
        }
        if (!parseLegacyPayloadHeader(*file, footer.version, version8A, &entry)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK entry header: %1").arg(entry.path);
            return false;
        }
        const quint64 span = storedSpan(entry);
        if (entry.payloadOffset > footer.indexOffset || span == std::numeric_limits<quint64>::max() ||
            span > footer.indexOffset - entry.payloadOffset)
            return false;
        if (!entry.deleted) entries->push_back(entry);
    }
    if (!validIndexPadding(cursor, footer.encryptedIndex)) {
        if (error) *error = QStringLiteral("Unexpected data after Unreal PAK legacy index");
        return false;
    }
    return true;
}

bool parsePathHashOnlyIndex(const fs::ByteStorePtr& file, const Footer& footer,
                            const std::array<std::uint8_t, 32>& key,
                            const QByteArray& pathHashBytes, const QByteArray& encoded,
                            const QVector<Entry>& nonEncodedEntries, quint32 count,
                            QVector<Entry>* entries, QString* error)
{
    Cursor hashes(pathHashBytes);
    quint32 hashCount = 0;
    if (!hashes.take32(&hashCount) || hashCount != count ||
        quint64(hashCount) * 12U > quint64(hashes.remaining())) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK path-hash index");
        return false;
    }
    struct PathLocation { quint64 hash; qint32 location; };
    QVector<PathLocation> pathLocations;
    pathLocations.reserve(int(hashCount));
    QSet<quint64> seenHashes;
    for (quint32 i = 0; i < hashCount; ++i) {
        quint64 hash = 0;
        quint32 rawLocation = 0;
        if (!hashes.take64(&hash) || !hashes.take32(&rawLocation) || seenHashes.contains(hash)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK path-hash entry");
            return false;
        }
        seenHashes.insert(hash);
        pathLocations.push_back(PathLocation{hash, static_cast<qint32>(rawLocation)});
    }

    QHash<qint32, QString> pathsByLocation;
    quint32 directoryCount = 0;
    if (!hashes.take32(&directoryCount) || directoryCount > kMaxPakEntries) return false;
    quint32 indexedEntryCount = 0;
    for (quint32 d = 0; d < directoryCount; ++d) {
        QString directory;
        quint32 fileCount = 0;
        if (!hashes.takeString(&directory) || !hashes.take32(&fileCount) ||
            fileCount > kMaxPakEntries || indexedEntryCount > count ||
            fileCount > count - indexedEntryCount) return false;
        if (directory != QLatin1String("/") && !safePath(&directory)) return false;
        for (quint32 f = 0; f < fileCount; ++f) {
            QString leaf;
            quint32 rawLocation = 0;
            if (!(footer.version >= 12 ? hashes.takeUtf8String(&leaf) : hashes.takeString(&leaf)) ||
                !hashes.take32(&rawLocation)) return false;
            ++indexedEntryCount;
            const qint32 location = static_cast<qint32>(rawLocation);
            if (location == std::numeric_limits<qint32>::min()) continue;
            if (!safePath(&leaf) || leaf.contains(QLatin1Char('/'))) return false;
            QString path = directory == QLatin1String("/") ? leaf : directory + QLatin1Char('/') + leaf;
            if (!safePath(&path) || pathsByLocation.contains(location)) return false;
            pathsByLocation.insert(location, path);
        }
    }
    if (!validIndexPadding(hashes, footer.encryptedIndex)) return false;

    QSet<int> seenLocations;
    entries->clear();
    for (const PathLocation& pathLocation : pathLocations) {
        const qint32 location = pathLocation.location;
        if (location == std::numeric_limits<qint32>::min()) continue;
        Entry entry;
        entry.path = pathsByLocation.value(location,
            QStringLiteral("path-hash-") +
                QString::number(pathLocation.hash, 16).rightJustified(16, QLatin1Char('0')));
        if (location >= 0) {
            if (seenLocations.contains(location) ||
                !parseEncodedEntry(encoded, location, footer.version, &entry)) return false;
            entry.path = pathsByLocation.value(location,
                QStringLiteral("path-hash-") +
                    QString::number(pathLocation.hash, 16).rightJustified(16, QLatin1Char('0')));
            entry.method = compressionName(footer.compressionMethods, entry.methodIndex, footer.version);
            if (entry.method.isEmpty() || entry.offset >= footer.indexOffset ||
                !parseEntryHeader(*file, &entry)) return false;
            seenLocations.insert(location);
        } else {
            const qint64 entryIndex = -qint64(location) - 1;
            if (entryIndex < 0 || entryIndex >= nonEncodedEntries.size()) return false;
            entry = nonEncodedEntries.at(int(entryIndex));
            entry.path = pathsByLocation.value(location,
                QStringLiteral("path-hash-") +
                    QString::number(pathLocation.hash, 16).rightJustified(16, QLatin1Char('0')));
        }
        const quint64 span = storedSpan(entry);
        if (entry.payloadOffset > footer.indexOffset ||
            span == std::numeric_limits<quint64>::max() ||
            span > footer.indexOffset - entry.payloadOffset) return false;
        if (!entry.deleted) entries->push_back(entry);
    }
    return true;
}

bool parseModernIndex(const fs::ByteStorePtr& file, const Footer& footer,
                      const std::array<std::uint8_t, 32>& key, bool hasKey,
                      QVector<Entry>* entries, QString* error)
{
    if (footer.encryptedIndex && !hasKey) {
        if (error) *error = QStringLiteral("Encrypted Unreal PAK index requires an AES key (password format: aes:<64 hex digits> or aes:<base64>)");
        return false;
    }
    QByteArray index;
    if (!readIndexRegion(*file, footer.indexOffset, footer.indexSize, footer.encryptedIndex,
                         key, footer.indexHash, &index)) {
        if (error) *error = QStringLiteral("Unreal PAK index is truncated");
        return false;
    }
    Cursor cursor(index);
    QString mountPoint;
    quint32 count = 0;
    quint64 pathHashSeed = 0;
    if (!cursor.takeString(&mountPoint) || !cursor.take32(&count) || count > kMaxPakEntries ||
        !cursor.take64(&pathHashSeed)) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK primary index header");
        return false;
    }
    Q_UNUSED(pathHashSeed);
    struct IndexRegion { quint64 offset = 0; quint64 size = 0; QByteArray hash; bool present = false; };
    IndexRegion pathIndex, directoryIndex;
    quint32 present = 0;
    if (!cursor.take32(&present) || present > 1) return false;
    pathIndex.present = present != 0;
    if (pathIndex.present) {
        if (!cursor.take64(&pathIndex.offset) || !cursor.take64(&pathIndex.size) ||
            !cursor.takeBytes(20, &pathIndex.hash)) return false;
    }
    if (!cursor.take32(&present) || present > 1) return false;
    directoryIndex.present = present != 0;
    if (directoryIndex.present) {
        if (!cursor.take64(&directoryIndex.offset) || !cursor.take64(&directoryIndex.size) ||
            !cursor.takeBytes(20, &directoryIndex.hash)) return false;
    }
    quint32 encodedSize = 0;
    QByteArray encoded;
    if (!cursor.take32(&encodedSize) || encodedSize > kMaxIndexBytes ||
        !cursor.takeBytes(encodedSize, &encoded)) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK encoded-entry table");
        return false;
    }
    quint32 nonEncodedCount = 0;
    if (!cursor.take32(&nonEncodedCount) || nonEncodedCount > kMaxPakEntries ||
        nonEncodedCount > count) {
        if (error) *error = QStringLiteral("Invalid Unreal PAK non-encoded entry table");
        return false;
    }
    QVector<Entry> nonEncodedEntries;
    nonEncodedEntries.reserve(int(nonEncodedCount));
    for (quint32 i = 0; i < nonEncodedCount; ++i) {
        Entry entry;
        if (!parseLegacyEntry(&cursor, footer.version, false, &entry)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK non-encoded entry");
            return false;
        }
        entry.method = compressionName(footer.compressionMethods, entry.methodIndex, footer.version);
        if (entry.method.isEmpty()) return false;
        if (footer.version >= 5) {
            for (std::size_t block = 0; block < entry.blockStarts.size(); ++block) {
                if (entry.blockStarts[block] > quint64(std::numeric_limits<std::int64_t>::max()) - entry.offset ||
                    entry.blockEnds[block] > quint64(std::numeric_limits<std::int64_t>::max()) - entry.offset)
                    return false;
                entry.blockStarts[block] += entry.offset;
                entry.blockEnds[block] += entry.offset;
            }
        }
        if (entry.offset >= footer.indexOffset || !parseEntryHeader(*file, &entry)) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK non-encoded entry header");
            return false;
        }
        nonEncodedEntries.push_back(entry);
    }
    if (!validIndexPadding(cursor, footer.encryptedIndex)) {
        if (error) *error = QStringLiteral("Unexpected data after Unreal PAK entry tables");
        return false;
    }
    QByteArray pathIndexBytes, directoryIndexBytes;
    if ((count != 0 && !pathIndex.present && !directoryIndex.present) ||
        (pathIndex.present && !readIndexRegion(*file, pathIndex.offset, pathIndex.size,
            footer.encryptedIndex, key, pathIndex.hash, &pathIndexBytes)) ||
        (directoryIndex.present && !readIndexRegion(*file, directoryIndex.offset, directoryIndex.size,
            footer.encryptedIndex, key, directoryIndex.hash, &directoryIndexBytes))) {
        if (error) *error = QStringLiteral("Unreal PAK secondary index is missing or has an invalid SHA-1");
        return false;
    }
    const bool prunedDirectoryIndex = directoryIndex.present && directoryIndexBytes.size() == 4 &&
        le32(reinterpret_cast<const std::uint8_t*>(directoryIndexBytes.constData())) == 0;
    if (!directoryIndex.present || prunedDirectoryIndex) {
        if (count == 0 && !pathIndex.present) {
            entries->clear();
            return true;
        }
        if (!pathIndex.present) {
            if (error) *error = QStringLiteral("Unreal PAK has no full directory or path-hash index");
            return false;
        }
        return parsePathHashOnlyIndex(file, footer, key, pathIndexBytes,
            encoded, nonEncodedEntries, count, entries, error);
    }
    const QByteArray& directoryBytes = directoryIndexBytes;
    Cursor dirs(directoryBytes);
    quint32 directoryMagic = 0;
    if (footer.version >= 13 && directoryBytes.size() >= 4) {
        Cursor probe(directoryBytes);
        if (!probe.take32(&directoryMagic)) return false;
    }
    if (directoryMagic == kFlatDirectoryIndexMagic) {
        quint32 numDirsRaw = 0, numFilesRaw = 0, restartIntervalRaw = 0;
        quint32 dirBlobBytesRaw = 0, fileBlobBytesRaw = 0, numPathHashesRaw = 0, padding = 0;
        if (!dirs.take32(&directoryMagic) || !dirs.take32(&numDirsRaw) ||
            !dirs.take32(&numFilesRaw) || !dirs.take32(&restartIntervalRaw) ||
            !dirs.take32(&dirBlobBytesRaw) || !dirs.take32(&fileBlobBytesRaw) ||
            !dirs.take32(&numPathHashesRaw) || !dirs.take32(&padding)) {
            if (error) *error = QStringLiteral("Truncated Unreal PAK flat-directory header");
            return false;
        }
        const quint32 numDirs = numDirsRaw;
        const quint32 numFiles = numFilesRaw;
        const quint32 restartInterval = restartIntervalRaw;
        const quint32 dirBlobBytes = dirBlobBytesRaw;
        const quint32 fileBlobBytes = fileBlobBytesRaw;
        const quint32 numPathHashes = numPathHashesRaw;
        Q_UNUSED(padding);
        if (numDirs > kMaxPakEntries || numFiles > count || restartInterval == 0 ||
            dirBlobBytes > quint32(kMaxIndexBytes) || fileBlobBytes > quint32(kMaxIndexBytes) ||
            numPathHashes > kMaxPakEntries) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK flat-directory dimensions");
            return false;
        }
        const quint64 anchors = (quint64(numDirs) + restartInterval - 1) / restartInterval + 1;
        const quint64 skipped = quint64(numPathHashes) * 12 + anchors * 4;
        if (skipped > quint64(dirs.remaining())) {
            if (error) *error = QStringLiteral("Truncated Unreal PAK flat-directory lookup tables");
            return false;
        }
        QByteArray ignored;
        if (!dirs.takeBytes(std::size_t(skipped), &ignored)) return false;
        std::vector<quint32> dirFileStart(std::size_t(numDirs) + 1);
        std::vector<quint32> fileNameOffsets(std::size_t(numFiles) + 1);
        std::vector<quint32> fileLocations(std::size_t(numFiles), 0);
        for (quint32& value : dirFileStart) if (!dirs.take32(&value)) return false;
        for (quint32& value : fileNameOffsets) if (!dirs.take32(&value)) return false;
        for (quint32& value : fileLocations) if (!dirs.take32(&value)) return false;
        QByteArray dirBlob, fileBlob;
        if (!dirs.takeBytes(dirBlobBytes, &dirBlob) || !dirs.takeBytes(fileBlobBytes, &fileBlob) ||
            !validIndexPadding(dirs, footer.encryptedIndex) ||
            dirFileStart.front() != 0 || dirFileStart.back() != numFiles ||
            fileNameOffsets.front() != 0 || fileNameOffsets.back() != fileBlobBytes) {
            if (error) *error = QStringLiteral("Invalid Unreal PAK flat-directory arrays");
            return false;
        }
        for (quint32 i = 0; i < numDirs; ++i)
            if (dirFileStart[i] > dirFileStart[i + 1]) return false;
        for (quint32 i = 0; i < numFiles; ++i)
            if (fileNameOffsets[i] > fileNameOffsets[i + 1]) return false;

        QSet<int> seenLocations;
        QSet<QString> seenPaths;
        entries->clear();
        QByteArray previousDirectory;
        int dirPosition = 0;
        for (quint32 d = 0; d < numDirs; ++d) {
            if (dirPosition > dirBlob.size() - 8) return false;
            const qint32 shared = static_cast<qint32>(le32(
                reinterpret_cast<const std::uint8_t*>(dirBlob.constData() + dirPosition)));
            const qint32 suffix = static_cast<qint32>(le32(
                reinterpret_cast<const std::uint8_t*>(dirBlob.constData() + dirPosition + 4)));
            dirPosition += 8;
            if (shared < 0 || suffix < 0 || shared > previousDirectory.size() ||
                suffix > dirBlob.size() - dirPosition) return false;
            QByteArray directoryBytes = previousDirectory.left(shared) +
                dirBlob.mid(dirPosition, suffix);
            dirPosition += suffix;
            previousDirectory = directoryBytes;
            QString directory = QString::fromUtf8(directoryBytes.constData(), directoryBytes.size());
            if (directory.contains(QChar(0)) || directory.toUtf8() != directoryBytes) return false;
            while (directory.startsWith(QLatin1Char('/'))) directory.remove(0, 1);
            while (directory.endsWith(QLatin1Char('/'))) directory.chop(1);
            if (!directory.isEmpty() && !safePath(&directory)) return false;
            for (quint32 f = dirFileStart[d]; f < dirFileStart[d + 1]; ++f) {
                const qint32 location = static_cast<qint32>(fileLocations[f]);
                if (location == std::numeric_limits<qint32>::min()) continue;
                const quint32 nameStart = fileNameOffsets[f];
                const quint32 nameLength = fileNameOffsets[f + 1] - nameStart;
                const QByteArray nameBytes = fileBlob.mid(int(nameStart), int(nameLength));
                QString leaf = QString::fromUtf8(nameBytes.constData(), nameBytes.size());
                if (leaf.contains(QChar(0)) || leaf.toUtf8() != nameBytes ||
                    !safePath(&leaf) || leaf.contains(QLatin1Char('/'))) return false;
                QString path = directory.isEmpty() ? leaf : directory + QLatin1Char('/') + leaf;
                if (seenPaths.contains(path)) return false;
                seenPaths.insert(path);
                Entry entry;
                entry.path = path;
                if (location >= 0) {
                    if (seenLocations.contains(location) ||
                        !parseEncodedEntry(encoded, location, footer.version, &entry)) return false;
                    entry.method = compressionName(footer.compressionMethods, entry.methodIndex, footer.version);
                    if (entry.method.isEmpty() || entry.offset >= footer.indexOffset ||
                        !parseEntryHeader(*file, &entry)) return false;
                    seenLocations.insert(location);
                } else {
                    const qint64 entryIndex = -qint64(location) - 1;
                    if (entryIndex < 0 || entryIndex >= nonEncodedEntries.size()) return false;
                    entry = nonEncodedEntries.at(int(entryIndex));
                    entry.path = path;
                }
                const quint64 span = storedSpan(entry);
                if (entry.payloadOffset > footer.indexOffset ||
                    span == std::numeric_limits<quint64>::max() ||
                    span > footer.indexOffset - entry.payloadOffset) return false;
                if (!entry.deleted) entries->push_back(entry);
            }
        }
        if (dirPosition != dirBlob.size() || numFiles != count) {
            if (error) *error = QStringLiteral("Inconsistent Unreal PAK flat-directory data");
            return false;
        }
        return true;
    }
    quint32 dirCount = 0;
    if (!dirs.take32(&dirCount) || dirCount > kMaxPakEntries) return false;
    QSet<int> seenLocations;
    entries->clear();
    quint32 indexedEntryCount = 0;
    for (quint32 d = 0; d < dirCount; ++d) {
        QString directory;
        quint32 fileCount = 0;
        if (!dirs.takeString(&directory) || !dirs.take32(&fileCount) ||
            fileCount > kMaxPakEntries || indexedEntryCount > count ||
            fileCount > count - indexedEntryCount) return false;
        if (directory != QLatin1String("/") && !safePath(&directory)) return false;
        for (quint32 f = 0; f < fileCount; ++f) {
            QString leaf;
            quint32 rawLocation = 0;
            if (!(footer.version >= 12 ? dirs.takeUtf8String(&leaf) : dirs.takeString(&leaf)) ||
                !dirs.take32(&rawLocation)) return false;
            ++indexedEntryCount;
            const qint32 location = static_cast<qint32>(rawLocation);
            if (location == std::numeric_limits<qint32>::min()) continue;
            QString path = directory == QLatin1String("/") ? leaf : directory + QLatin1Char('/') + leaf;
            if (!safePath(&path)) return false;
            Entry entry;
            entry.path = path;
            bool encodedLocation = location >= 0;
            if (encodedLocation) {
                if (seenLocations.contains(location) ||
                    !parseEncodedEntry(encoded, int(location), footer.version, &entry)) return false;
                entry.method = compressionName(footer.compressionMethods, entry.methodIndex, footer.version);
                if (entry.method.isEmpty()) {
                    if (error) *error = QStringLiteral("Unreal PAK uses an unknown compression method");
                    return false;
                }
                if (entry.offset >= footer.indexOffset || entry.offset >= quint64(file->capacity())) return false;
                if (!parseEntryHeader(*file, &entry)) {
                    if (error) *error = QStringLiteral("Invalid Unreal PAK entry header: %1").arg(path);
                    return false;
                }
                seenLocations.insert(location);
            } else {
                const qint64 entryIndex = -qint64(location) - 1;
                if (entryIndex < 0 || entryIndex >= nonEncodedEntries.size()) return false;
                entry = nonEncodedEntries.at(int(entryIndex));
                entry.path = path;
            }
            const quint64 span = storedSpan(entry);
            if (entry.payloadOffset > footer.indexOffset ||
                span == std::numeric_limits<quint64>::max() ||
                span > footer.indexOffset - entry.payloadOffset) return false;
            if (!entry.deleted) entries->push_back(entry);
        }
    }
    return validIndexPadding(dirs, footer.encryptedIndex) && indexedEntryCount == count;
}

} // namespace

ModulePtr UnrealPakModule::open(const QString& path, const QString& keyText)
{
    return open(storeForFile(path), path, keyText);
}

bool UnrealPakModule::hasFooter(const fs::IByteStore& file, int* version)
{
    Footer footer;
    if (!parseFooter(file, &footer)) return false;
    if (version) *version = int(footer.version);
    return true;
}

ModulePtr UnrealPakModule::open(const fs::ByteStorePtr& file, const QString& name,
                               const QString& keyText)
{
    auto module = peare::makeUnique<UnrealPakModule>();
    module->file_ = file;
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::UNREAL_PAK;
    module->info_.description = QStringLiteral("Unreal Engine PAK archive");
    Footer footer;
    if (!file || !parseFooter(*file, &footer)) {
        module->info_.error = QStringLiteral("Unreal PAK footer is missing or unsupported");
        return ModulePtr(std::move(module));
    }
    std::array<std::uint8_t, 32> key = {};
    const bool hasKey = parseAesKey(keyText, &key);
    if (!keyText.isEmpty() && !hasKey) {
        module->info_.error = QStringLiteral("Unreal PAK AES key must use aes:<64 hexadecimal digits> or aes:<base64>");
        return ModulePtr(std::move(module));
    }
    QVector<Entry> entries;
    QString error;
    bool parsed = false;
    if (footer.frozenIndex) {
        parsed = parseFrozenIndex(file, footer, key, hasKey, &entries, &error);
    } else if (footer.version < 10) {
        parsed = parseLegacyIndex(file, footer, key, hasKey, &entries, &error);
    } else {
        parsed = parseModernIndex(file, footer, key, hasKey, &entries, &error);
    }
    if (!parsed) {
        module->info_.error = error.isEmpty() ? QStringLiteral("Invalid Unreal PAK index") : error;
        return ModulePtr(std::move(module));
    }
    module->info_.description = QStringLiteral("Unreal Engine PAK v%1 (%2 files)")
        .arg(footer.version).arg(entries.size());
    for (const Entry& source : entries) {
        ResourceEntry entry;
        entry.type = QStringLiteral("UNREAL_PAK_FILE");
        entry.name = source.path.section(QLatin1Char('/'), -1);
        entry.hierarchyPath = source.path.section(QLatin1Char('/'), 0, -2)
            .split(QLatin1Char('/'), Qt::SkipEmptyParts);
        entry.dataOffset = source.payloadOffset;
        entry.dataSize = source.uncompressedSize;
        entry.isEmbeddedFile = true;
        entry.content = std::make_shared<PakPayloadStore>(file, source, key, hasKey);
        module->resources_.push_back(std::move(entry));
    }
    std::fill(key.begin(), key.end(), 0);
    return ModulePtr(std::move(module));
}

} // namespace peare
