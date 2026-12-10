#include "SymbianSisModule.h"

#include "../fs/QFileByteStore.h"
#include "../../common/compression/DeflateDecoder.h"

#include <QCryptographicHash>
#include <QFileInfo>

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace peare {
namespace {

const quint32 kModernUid1 = 0x10201a7aU;
const quint32 kLegacyUid2R3R5 = 0x1000006dU;
const quint32 kLegacyUid2R6 = 0x10003a12U;
const quint32 kLegacyUid3 = 0x10000419U;
const quint64 kMaximumPackageSize = 1024ull * 1024ull * 1024ull;
const quint64 kMaximumInflatedSize = 512ull * 1024ull * 1024ull;
const int kMaximumArrayEntries = 100000;
const int kMaximumControllerDepth = 8;

struct SisField {
    quint32 type = 0;
    quint64 start = 0;
    quint64 headerSize = 0;
    quint64 value = 0;
    quint64 size = 0;
    quint64 next = 0;
};

quint32 readLe32(const QByteArray& bytes, quint64 offset)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes.constData() + offset);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

quint64 readLe64(const QByteArray& bytes, quint64 offset)
{
    return quint64(readLe32(bytes, offset)) | (quint64(readLe32(bytes, offset + 4)) << 32);
}

quint16 readLe16(const QByteArray& bytes, quint64 offset)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes.constData() + offset);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint16 crc16(const char* data, quint64 size)
{
    quint16 crc = 0;
    for (quint64 i = 0; i < size; ++i) {
        crc ^= quint16(static_cast<unsigned char>(data[i])) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000) ? quint16((crc << 1) ^ 0x1021) : quint16(crc << 1);
    }
    return crc;
}

bool validUidChecksum(const QByteArray& bytes)
{
    if (bytes.size() < 16) return false;
    QByteArray even;
    QByteArray odd;
    even.reserve(6);
    odd.reserve(6);
    for (int i = 0; i < 12; ++i)
        (i & 1 ? odd : even).append(bytes.at(i));
    const quint32 expected = quint32(crc16(odd.constData(), quint64(odd.size()))) << 16 |
                             crc16(even.constData(), quint64(even.size()));
    return readLe32(bytes, 12) == expected;
}

bool readField(const QByteArray& bytes, quint64 offset, quint64 limit, SisField* field)
{
    if (!field || offset > limit || limit - offset < 8) return false;
    const quint32 type = readLe32(bytes, offset);
    const quint32 encoded = readLe32(bytes, offset + 4);
    quint64 headerSize = 8;
    quint64 length = encoded & 0x7fffffffU;
    if (encoded & 0x80000000U) {
        if (limit - offset < 12) return false;
        length = (length << 32) | readLe32(bytes, offset + 8);
        headerSize = 12;
    }
    const quint64 value = offset + headerSize;
    if (length > limit - value) return false;
    const quint64 end = value + length;
    if (end > std::numeric_limits<quint64>::max() - 3) return false;
    const quint64 next = (end + 3) & ~quint64(3);
    if (next > limit) return false;
    field->type = type;
    field->start = offset;
    field->headerSize = headerSize;
    field->value = value;
    field->size = length;
    field->next = next;
    return true;
}

bool readArray(const QByteArray& bytes, const SisField& field,
               QVector<SisField>* elements)
{
    if (!elements || field.type != 2 || field.size < 4) return false;
    elements->clear();
    const quint32 elementType = readLe32(bytes, field.value);
    quint64 pos = field.value + 4;
    const quint64 end = field.value + field.size;
    while (pos < end) {
        if (elements->size() >= kMaximumArrayEntries || end - pos < 4) return false;
        const quint32 encoded = readLe32(bytes, pos);
        quint64 headerSize = 4;
        quint64 length = encoded & 0x7fffffffU;
        if (encoded & 0x80000000U) {
            if (end - pos < 8) return false;
            length = (length << 32) | readLe32(bytes, pos + 4);
            headerSize = 8;
        }
        const quint64 value = pos + headerSize;
        if (length > end - value || value + length > std::numeric_limits<quint64>::max() - 3)
            return false;
        const quint64 next = (value + length + 3) & ~quint64(3);
        if (next > end) return false;
        SisField item;
        item.type = elementType;
        item.start = pos;
        item.headerSize = headerSize;
        item.value = value;
        item.size = length;
        item.next = next;
        elements->push_back(item);
        pos = next;
    }
    return pos == end;
}

bool findChild(const QByteArray& bytes, quint64 begin, quint64 end, quint32 type,
               SisField* result)
{
    quint64 pos = begin;
    while (pos < end) {
        SisField field;
        if (!readField(bytes, pos, end, &field)) return false;
        if (field.type == type) {
            if (result) *result = field;
            return true;
        }
        pos = field.next;
    }
    return false;
}

bool decodeString(const QByteArray& bytes, const SisField& field, QString* value)
{
    if (!value || field.type != 1 || (field.size & 1) ||
        field.size > quint64(std::numeric_limits<int>::max())) return false;
    const ushort* chars = reinterpret_cast<const ushort*>(bytes.constData() + field.value);
    *value = QString::fromUtf16(chars, int(field.size / 2));
    return true;
}

QString cleanTarget(QString path)
{
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.startsWith(QLatin1String("!:/"))) path.remove(0, 3);
    else if (path.size() >= 2 && path.at(1) == QLatin1Char(':')) path.remove(0, 2);
    while (path.startsWith(QLatin1Char('/'))) path.remove(0, 1);
    QStringList parts;
    const QStringList input = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (const QString& part : input) {
        if (part.isEmpty() || part == QLatin1String(".")) continue;
        if (part == QLatin1String("..") || part.contains(QLatin1Char(':'))) return QString();
        parts.push_back(part);
    }
    return parts.join(QLatin1Char('/'));
}

bool inflateSisCompressed(const QByteArray& bytes, const SisField& field,
                          QByteArray* output, QString* error)
{
    if (!output || field.type != 3 || field.size < 12) return false;
    const quint32 algorithm = readLe32(bytes, field.value);
    const quint64 outputSize = readLe64(bytes, field.value + 4);
    if (outputSize > kMaximumInflatedSize || outputSize > quint64(std::numeric_limits<int>::max())) {
        if (error) *error = QStringLiteral("Invalid SIS compressed field bounds");
        return false;
    }
    const quint64 compressedSize = field.size - 12;
    if (compressedSize > quint64(std::numeric_limits<int>::max())) {
        if (error) *error = QStringLiteral("SIS compressed field is too large");
        return false;
    }
    const unsigned char* source = reinterpret_cast<const unsigned char*>(
        bytes.constData() + field.value + 12);
    std::vector<std::uint8_t> decoded;
    std::string decodeError;
    bool ok = false;
    if (algorithm == 0) {
        if (compressedSize == outputSize) {
            decoded.assign(source, source + std::size_t(compressedSize));
            ok = true;
        }
    } else if (algorithm == 1) {
        ok = compression::inflateZlibExact(source, std::size_t(compressedSize),
                                            std::size_t(outputSize), &decoded, &decodeError);
        if (!ok) {
            decodeError.clear();
            ok = compression::inflateRawExact(source, std::size_t(compressedSize),
                                               std::size_t(outputSize), nullptr, &decoded, &decodeError);
        }
    }
    if (!ok) {
        if (error) *error = QStringLiteral("Unsupported or invalid SIS compression: %1")
            .arg(QString::fromStdString(decodeError));
        return false;
    }
    output->resize(int(decoded.size()));
    if (!decoded.empty()) std::memcpy(output->data(), decoded.data(), decoded.size());
    return true;
}

bool parseDataUnits(const QByteArray& bytes, const SisField& dataField,
                    QVector<QVector<SisField> >* units)
{
    if (!units || dataField.type != 30) return false;
    SisField unitArray;
    if (!findChild(bytes, dataField.value, dataField.value + dataField.size, 2, &unitArray))
        return false;
    QVector<SisField> unitItems;
    if (!readArray(bytes, unitArray, &unitItems) || unitArray.type != 2 ||
        unitArray.size < 4 || readLe32(bytes, unitArray.value) != 31) return false;
    units->clear();
    for (const SisField& unit : unitItems) {
        SisField fileArray;
        if (!findChild(bytes, unit.value, unit.value + unit.size, 2, &fileArray)) return false;
        QVector<SisField> files;
        if (!readArray(bytes, fileArray, &files) || readLe32(bytes, fileArray.value) != 32)
            return false;
        units->push_back(files);
    }
    return true;
}

bool parseFileDescription(const QByteArray& controller, const SisField& description,
                          QString* target, quint64* compressedLength,
                          quint64* uncompressedLength, quint32* fileIndex,
                          quint32* operation, QByteArray* sha1)
{
    if (description.type != 24 || !target || !compressedLength ||
        !uncompressedLength || !fileIndex || !operation || !sha1) return false;
    quint64 pos = description.value;
    const quint64 end = description.value + description.size;
    int stringCount = 0;
    bool hashSeen = false;
    while (pos < end) {
        SisField child;
        if (!readField(controller, pos, end, &child)) break;
        if (child.type == 1) {
            QString decoded;
            if (!decodeString(controller, child, &decoded)) return false;
            if (stringCount == 0) *target = decoded;
            ++stringCount;
        } else if (child.type == 25) {
            if (hashSeen || child.size < 4 || readLe32(controller, child.value) != 1)
                return false;
            SisField blob;
            if (!readField(controller, child.value + 4, child.value + child.size, &blob) ||
                blob.type != 37 || blob.next != child.value + child.size || blob.size != 20)
                return false;
            *sha1 = controller.mid(int(blob.value), int(blob.size));
            hashSeen = true;
        } else if (child.type != 41) {
            break;
        }
        pos = child.next;
    }
    if (stringCount < 2 || !hashSeen || pos > end) return false;
    const quint64 tailSize = end - pos;
    if (tailSize == 28) {
        *operation = readLe32(controller, pos);
        if (*operation != 1 && *operation != 2 && *operation != 4 && *operation != 8)
            return false;
        *compressedLength = readLe64(controller, pos + 8);
        *uncompressedLength = readLe64(controller, pos + 16);
        *fileIndex = readLe32(controller, pos + 24);
    } else if (tailSize == 20) {
        *operation = 1;
        *compressedLength = readLe64(controller, pos);
        *uncompressedLength = readLe64(controller, pos + 8);
        *fileIndex = readLe32(controller, pos + 16);
    } else {
        return false;
    }
    return true;
}

void appendEntry(const QString& target, quint32 fileIndex, quint32 dataUnit,
                 const QVector<QVector<SisField> >& units, const QByteArray& package,
                 quint64 compressedLength, quint64 uncompressedLength,
                 const QByteArray& expectedSha1,
                 QVector<ResourceEntry>* resources, QString* error)
{
    if (dataUnit >= quint32(units.size()) || fileIndex >= quint32(units.at(int(dataUnit)).size())) {
        if (error) *error = QStringLiteral("SIS file description references missing data");
        return;
    }
    QString name = cleanTarget(target);
    if (name.isEmpty()) name = QStringLiteral("file_%1").arg(fileIndex);
    const SisField& fileData = units.at(int(dataUnit)).at(int(fileIndex));
    SisField compressed;
    if (fileData.type != 32 || !findChild(package, fileData.value,
            fileData.value + fileData.size, 3, &compressed)) {
        if (error) *error = QStringLiteral("Malformed SIS file-data record");
        return;
    }
    QByteArray payload;
    if (!inflateSisCompressed(package, compressed, &payload, error)) return;
    if (compressed.size < 12 || compressed.size - 12 != compressedLength ||
        quint64(payload.size()) != uncompressedLength ||
        QCryptographicHash::hash(payload, QCryptographicHash::Sha1) != expectedSha1) {
        if (error) *error = QStringLiteral("SIS file-data length or SHA-1 does not match its description");
        return;
    }

    ResourceEntry entry;
    entry.type = QStringLiteral("SYMBIAN_SIS_FILE");
    entry.name = name.section(QLatin1Char('/'), -1);
    entry.hierarchyPath = name.section(QLatin1Char('/'), 0, -2)
        .split(QLatin1Char('/'), Qt::SkipEmptyParts);
    entry.language = QStringLiteral("neutral");
    entry.dataSize = quint64(payload.size());
    entry.isEmbeddedFile = true;
    entry.content = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(payload.constData()), std::size_t(payload.size()));
    resources->push_back(std::move(entry));
}

void appendDescription(const QByteArray& controller, const SisField& description,
                       quint32 dataUnit, const QVector<QVector<SisField> >& units,
                       const QByteArray& package, QVector<ResourceEntry>* resources,
                       QString* error)
{
    QString target;
    quint64 compressedLength = 0;
    quint64 uncompressedLength = 0;
    quint32 fileIndex = 0;
    quint32 operation = 0;
    QByteArray sha1;
    if (!parseFileDescription(controller, description, &target, &compressedLength,
                              &uncompressedLength, &fileIndex, &operation, &sha1)) {
        if (error) *error = QStringLiteral("Malformed SIS file description");
        return;
    }
    if (operation == 8) return;
    appendEntry(target, fileIndex, dataUnit, units, package, compressedLength,
                uncompressedLength, sha1, resources, error);
}

bool legacyString(const QByteArray& bytes, quint32 length, quint32 offset,
                  bool unicode, QString* value)
{
    if (!value || offset > quint32(bytes.size()) || length > quint32(bytes.size()) - offset)
        return false;
    if (unicode) {
        if (length & 1) return false;
        const ushort* chars = reinterpret_cast<const ushort*>(bytes.constData() + offset);
        *value = QString::fromUtf16(chars, int(length / 2));
    } else {
        *value = QString::fromLatin1(bytes.constData() + offset, int(length));
    }
    return true;
}

bool appendLegacyFile(const QByteArray& package, quint32 offset, quint32 storedLength,
                      quint32 originalLength, quint32 fileType, quint32 fileNumber,
                      quint16 language, bool compressed, QVector<ResourceEntry>* resources,
                      QString* error)
{
    if (!resources || offset > quint32(package.size()) ||
        storedLength > quint32(package.size()) - offset ||
        originalLength > kMaximumInflatedSize) {
        if (error) *error = QStringLiteral("Legacy SIS file range is invalid");
        return false;
    }
    if (fileType == 4) return true;

    QByteArray payload;
    if (compressed && storedLength) {
        std::vector<std::uint8_t> decoded;
        std::string decodeError;
        const unsigned char* source = reinterpret_cast<const unsigned char*>(
            package.constData() + offset);
        if (!compression::inflateZlibExact(source, storedLength, originalLength,
                                            &decoded, &decodeError)) {
            if (error) *error = QStringLiteral("Invalid EPOC R6 compressed member: %1")
                .arg(QString::fromStdString(decodeError));
            return false;
        }
        payload.resize(int(decoded.size()));
        if (!decoded.empty()) std::memcpy(payload.data(), decoded.data(), decoded.size());
    } else {
        if (storedLength != originalLength) {
            if (error) *error = QStringLiteral("Legacy SIS member size is inconsistent");
            return false;
        }
        payload = package.mid(int(offset), int(storedLength));
    }

    ResourceEntry entry;
    entry.type = QStringLiteral("SYMBIAN_SIS_FILE");
    entry.name = QStringLiteral("file_%1").arg(fileNumber);
    entry.language = QStringLiteral("EPOC language %1").arg(language);
    entry.dataSize = quint64(payload.size());
    entry.isEmbeddedFile = true;
    entry.content = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(payload.constData()), std::size_t(payload.size()));
    resources->push_back(std::move(entry));
    return true;
}

bool parseLegacySis(const QByteArray& package, QVector<ResourceEntry>* resources,
                    QString* error)
{
    if (!resources || package.size() < 68 || !validUidChecksum(package)) return false;
    const quint32 uid2 = readLe32(package, 4);
    const bool release6 = uid2 == kLegacyUid2R6;
    if ((!release6 && uid2 != kLegacyUid2R3R5) || readLe32(package, 8) != kLegacyUid3)
        return false;
    const quint32 headerSize = release6 ? 88 : 68;
    if (quint32(package.size()) < headerSize) {
        if (error) *error = QStringLiteral("Truncated legacy SIS header");
        return false;
    }
    const quint16 languageCount = readLe16(package, 18);
    const quint16 recordCount = readLe16(package, 20);
    const quint32 languageOffset = readLe32(package, 48);
    const quint32 recordsOffset = readLe32(package, 52);
    const quint32 options = readLe16(package, 36);
    if (languageCount == 0 || languageCount > 128 || recordCount > 10000 ||
        languageOffset > quint32(package.size()) ||
        quint64(languageCount) * 2 > quint64(package.size()) - languageOffset ||
        (recordCount && (recordsOffset < headerSize || recordsOffset >= quint32(package.size())))) {
        if (error) *error = QStringLiteral("Invalid legacy SIS table bounds");
        return false;
    }

    QVector<quint16> languages;
    languages.reserve(languageCount);
    for (quint32 i = 0; i < languageCount; ++i)
        languages.push_back(readLe16(package, languageOffset + quint64(i) * 2));

    const bool unicode = (options & 1) != 0;
    const bool compressed = release6 && (options & 8) == 0;
    quint64 pos = recordsOffset;
    for (quint32 record = 0; record < recordCount; ++record) {
        if (pos > quint64(package.size()) || quint64(package.size()) - pos < 4) {
            if (error) *error = QStringLiteral("Truncated legacy SIS file record");
            return false;
        }
        const quint32 type = readLe32(package, pos);
        if (type <= 1) {
            if (quint64(package.size()) - pos < 28) {
                if (error) *error = QStringLiteral("Truncated legacy SIS member record");
                return false;
            }
            const quint32 fileType = readLe32(package, pos + 4);
            const quint32 sourceLength = readLe32(package, pos + 12);
            const quint32 sourceOffset = readLe32(package, pos + 16);
            const quint32 targetLength = readLe32(package, pos + 20);
            const quint32 targetOffset = readLe32(package, pos + 24);
            const quint32 variants = type == 1 ? languageCount : 1;
            quint64 cursor = pos + 28;
            const quint64 arraysSize = quint64(variants) * (release6 ? 12 : 8);
            const quint64 mimeSize = release6 ? 8 : 0;
            if (arraysSize > quint64(package.size()) - cursor ||
                mimeSize > quint64(package.size()) - cursor - arraysSize) {
                if (error) *error = QStringLiteral("Truncated legacy SIS file arrays");
                return false;
            }
            QVector<quint32> sizes;
            QVector<quint32> pointers;
            QVector<quint32> originalSizes;
            for (quint32 i = 0; i < variants; ++i) {
                sizes.push_back(readLe32(package, cursor + quint64(i) * 4));
            }
            cursor += quint64(variants) * 4;
            for (quint32 i = 0; i < variants; ++i) {
                pointers.push_back(readLe32(package, cursor + quint64(i) * 4));
            }
            cursor += quint64(variants) * 4;
            if (release6) {
                for (quint32 i = 0; i < variants; ++i)
                    originalSizes.push_back(readLe32(package, cursor + quint64(i) * 4));
                cursor += quint64(variants) * 4;
                const quint32 mimeLength = readLe32(package, cursor);
                const quint32 mimeOffset = readLe32(package, cursor + 4);
                if (mimeLength && (mimeOffset > quint32(package.size()) ||
                    mimeLength > quint32(package.size()) - mimeOffset)) {
                    if (error) *error = QStringLiteral("Invalid legacy SIS MIME string");
                    return false;
                }
                cursor += 8;
            }
            QString sourceName;
            QString targetName;
            if (!legacyString(package, sourceLength, sourceOffset, unicode, &sourceName) ||
                !legacyString(package, targetLength, targetOffset, unicode, &targetName)) {
                if (error) *error = QStringLiteral("Invalid legacy SIS file name");
                return false;
            }
            QString cleanName = cleanTarget(targetName);
            if (cleanName.isEmpty()) cleanName = cleanTarget(sourceName);
            if (cleanName.isEmpty()) cleanName = QStringLiteral("file_%1").arg(record);
            if (fileType == 4) {
                pos = cursor;
                continue;
            }
            for (quint32 variant = 0; variant < variants; ++variant) {
                const quint32 originalSize = release6 ? originalSizes.at(int(variant)) : sizes.at(int(variant));
                if (!appendLegacyFile(package, pointers.at(int(variant)), sizes.at(int(variant)),
                                      originalSize, fileType, record,
                                      languages.at(int(type == 1 ? variant : 0)), compressed,
                                      resources, error)) return false;
                ResourceEntry& entry = resources->last();
                entry.name = cleanName.section(QLatin1Char('/'), -1);
                entry.hierarchyPath = cleanName.section(QLatin1Char('/'), 0, -2)
                    .split(QLatin1Char('/'), Qt::SkipEmptyParts);
                if (type == 1 && variants > 1)
                    entry.name += QStringLiteral(" [language %1]").arg(languages.at(int(variant)));
            }
            pos = cursor;
        } else if (type == 2) {
            if (quint64(package.size()) - pos < 8) {
                if (error) *error = QStringLiteral("Truncated legacy SIS options record");
                return false;
            }
            const quint32 count = readLe32(package, pos + 4);
            if (count > 128) {
                if (error) *error = QStringLiteral("Legacy SIS option count exceeds the limit");
                return false;
            }
            const quint64 bytes = 8 + quint64(count) * languageCount * 8 + 16;
            if (bytes > quint64(package.size()) - pos) {
                if (error) *error = QStringLiteral("Truncated legacy SIS options table");
                return false;
            }
            pos += bytes;
        } else if (type == 3 || type == 4) {
            if (quint64(package.size()) - pos < 8) {
                if (error) *error = QStringLiteral("Truncated legacy SIS condition record");
                return false;
            }
            const quint32 expressionSize = readLe32(package, pos + 4);
            if (expressionSize > quint64(package.size()) - pos - 8) {
                if (error) *error = QStringLiteral("Invalid legacy SIS condition size");
                return false;
            }
            pos += 8 + expressionSize;
        } else if (type == 5 || type == 6) {
            pos += 4;
        } else {
            if (error) *error = QStringLiteral("Unknown legacy SIS file record type");
            return false;
        }
    }
    return true;
}

void parseInstallBlock(const QByteArray& controller, const SisField& block,
                       quint32 dataUnit, const QVector<QVector<SisField> >& units,
                       const QByteArray& package, QVector<ResourceEntry>* resources,
                       QString* error, int depth);

void parseController(const QByteArray& controller, const SisField& controllerField,
                     quint32 dataUnit, const QVector<QVector<SisField> >& units,
                     const QByteArray& package, QVector<ResourceEntry>* resources,
                     QString* error, int depth)
{
    if (depth > kMaximumControllerDepth) {
        if (error) *error = QStringLiteral("SIS controller nesting exceeds the limit");
        return;
    }
    SisField logo;
    if (findChild(controller, controllerField.value,
                  controllerField.value + controllerField.size, 23, &logo)) {
        SisField description;
        if (!findChild(controller, logo.value, logo.value + logo.size, 24, &description)) {
            if (error) *error = QStringLiteral("Malformed SIS logo description");
            return;
        }
        appendDescription(controller, description, dataUnit, units, package, resources, error);
        if (error && !error->isEmpty()) return;
    }
    SisField installBlock;
    if (!findChild(controller, controllerField.value,
                   controllerField.value + controllerField.size, 28, &installBlock)) {
        if (error) *error = QStringLiteral("SIS controller has no install block");
        return;
    }
    parseInstallBlock(controller, installBlock, dataUnit, units, package,
                      resources, error, depth);
}

void parseIfBlock(const QByteArray& controller, const SisField& conditional,
                  quint32 dataUnit, const QVector<QVector<SisField> >& units,
                  const QByteArray& package, QVector<ResourceEntry>* resources,
                  QString* error, int depth)
{
    if (depth > kMaximumControllerDepth) {
        if (error) *error = QStringLiteral("SIS conditional nesting exceeds the limit");
        return;
    }
    quint64 pos = conditional.value;
    const quint64 end = conditional.value + conditional.size;
    while (pos < end) {
        SisField child;
        if (!readField(controller, pos, end, &child)) {
            if (error) *error = QStringLiteral("Malformed SIS conditional block");
            return;
        }
        if (child.type == 28) {
            parseInstallBlock(controller, child, dataUnit, units, package, resources, error, depth + 1);
            if (error && !error->isEmpty()) return;
        } else if (child.type == 2) {
            QVector<SisField> alternatives;
            if (!readArray(controller, child, &alternatives)) {
                if (error) *error = QStringLiteral("Malformed SIS conditional alternatives");
                return;
            }
            for (const SisField& alternative : alternatives) {
                SisField nested;
                if (alternative.type != 27 ||
                    !findChild(controller, alternative.value, alternative.value + alternative.size,
                               28, &nested)) {
                    if (error) *error = QStringLiteral("Malformed SIS alternative install block");
                    return;
                }
                parseInstallBlock(controller, nested, dataUnit, units, package, resources,
                                  error, depth + 1);
                if (error && !error->isEmpty()) return;
            }
        }
        pos = child.next;
    }
}

void parseInstallBlock(const QByteArray& controller, const SisField& block,
                       quint32 dataUnit, const QVector<QVector<SisField> >& units,
                       const QByteArray& package, QVector<ResourceEntry>* resources,
                       QString* error, int depth)
{
    if (depth > kMaximumControllerDepth) {
        if (error) *error = QStringLiteral("SIS install nesting exceeds the limit");
        return;
    }
    quint64 pos = block.value;
    const quint64 end = block.value + block.size;
    while (pos < end) {
        SisField child;
        if (!readField(controller, pos, end, &child)) {
            if (error) *error = QStringLiteral("Malformed SIS install block");
            return;
        }
        if (child.type == 2) {
            QVector<SisField> elements;
            if (!readArray(controller, child, &elements)) {
                if (error) *error = QStringLiteral("Malformed SIS install array");
                return;
            }
            const quint32 elementType = readLe32(controller, child.value);
            if (elementType == 24) {
                for (const SisField& description : elements) {
                    appendDescription(controller, description, dataUnit, units, package,
                                      resources, error);
                    if (error && !error->isEmpty()) return;
                }
            } else if (elementType == 13) {
                for (const SisField& embedded : elements) {
                    quint64 index = dataUnit;
                    SisField relative;
                    if (findChild(controller, embedded.value, embedded.value + embedded.size,
                                  40, &relative) && relative.size == 4)
                        index += readLe32(controller, relative.value);
                    parseController(controller, embedded, quint32(index), units, package,
                                    resources, error, depth + 1);
                    if (error && !error->isEmpty()) return;
                }
            } else if (elementType == 26) {
                for (const SisField& conditional : elements) {
                    parseIfBlock(controller, conditional, dataUnit, units, package, resources,
                                 error, depth + 1);
                    if (error && !error->isEmpty()) return;
                }
            }
        }
        pos = child.next;
    }
}

} // namespace

bool SymbianSisModule::hasHeader(const QByteArray& data)
{
    if (data.size() < 16) return false;
    const quint32 uid1 = readLe32(data, 0);
    if (uid1 == kModernUid1) return true;
    return readLe32(data, 4) == kLegacyUid2R3R5 || readLe32(data, 4) == kLegacyUid2R6
        ? readLe32(data, 8) == kLegacyUid3 : false;
}

ModulePtr SymbianSisModule::open(const QString& filePath)
{
    return open(filePath, QFileInfo(filePath).fileName());
}

ModulePtr SymbianSisModule::open(const QString& filePath, const QString& logicalName)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), logicalName);
}

ModulePtr SymbianSisModule::open(const QByteArray& data, const QString& logicalName)
{
    const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, logicalName);
}

ModulePtr SymbianSisModule::open(const fs::ByteStorePtr& file, const QString& sourceName)
{
    std::unique_ptr<SymbianSisModule> module(new SymbianSisModule());
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::SYMBIAN_SIS;
    module->info_.description = QStringLiteral("Symbian installation package");
    const auto fail = [&module](const QString& error) -> ModulePtr {
        module->info_.error = error;
        module->resources_.clear();
        return ModulePtr(module.release());
    };
    QString error;
    if (!file || file->capacity() < 16 || quint64(file->capacity()) > kMaximumPackageSize ||
        file->capacity() > std::numeric_limits<int>::max())
        return fail(QStringLiteral("Invalid or oversized SIS package"));
    const std::vector<std::uint8_t> bytes = file->readRange(0, file->capacity());
    if (bytes.size() != std::size_t(file->capacity()))
        return fail(QStringLiteral("Could not read the complete SIS package"));
    const QByteArray package(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    if (!hasHeader(package)) return fail(QStringLiteral("Invalid Symbian SIS header"));
    if (!validUidChecksum(package))
        return fail(QStringLiteral("Invalid Symbian SIS UID checksum"));
    if (readLe32(package, 0) != kModernUid1) {
        if (!parseLegacySis(package, &module->resources_, &error))
            return fail(error.isEmpty() ? QStringLiteral("Malformed legacy EPOC SIS package") : error);
        module->info_.description = readLe32(package, 4) == kLegacyUid2R6
            ? QStringLiteral("EPOC Release 6 SIS package")
            : QStringLiteral("EPOC Release 3-5 SIS package");
        return ModulePtr(module.release());
    }

    SisField contents;
    if (!readField(package, 16, quint64(package.size()), &contents) || contents.type != 12 ||
        contents.next != quint64(package.size()))
        return fail(QStringLiteral("Malformed SIS v9+ contents field"));
    SisField controllerField;
    SisField dataField;
    if (!findChild(package, contents.value, contents.value + contents.size, 3, &controllerField) ||
        !findChild(package, contents.value, contents.value + contents.size, 30, &dataField))
        return fail(QStringLiteral("SIS contents do not contain controller and data fields"));
    SisField controllerChecksum;
    SisField dataChecksum;
    if (findChild(package, contents.value, contents.value + contents.size, 34, &controllerChecksum)) {
        if (controllerChecksum.size != 2 ||
            readLe16(package, controllerChecksum.value) !=
                crc16(package.constData() + controllerField.start,
                      controllerField.next - controllerField.start))
            return fail(QStringLiteral("Invalid SIS controller checksum"));
    }
    if (findChild(package, contents.value, contents.value + contents.size, 35, &dataChecksum)) {
        if (dataChecksum.size != 2 ||
            readLe16(package, dataChecksum.value) !=
                crc16(package.constData() + dataField.start,
                      dataField.next - dataField.start))
            return fail(QStringLiteral("Invalid SIS data checksum"));
    }
    QByteArray controller;
    if (!inflateSisCompressed(package, controllerField, &controller, &error)) return fail(error);
    SisField controllerRoot;
    if (!readField(controller, 0, quint64(controller.size()), &controllerRoot) ||
        controllerRoot.type != 13 || controllerRoot.next != quint64(controller.size()))
        return fail(QStringLiteral("Malformed SIS controller"));
    QVector<QVector<SisField> > units;
    if (!parseDataUnits(package, dataField, &units))
        return fail(QStringLiteral("Malformed SIS data-unit array"));

    SisField dataIndex;
    quint32 index = 0;
    if (findChild(controller, controllerRoot.value, controllerRoot.value + controllerRoot.size,
                  40, &dataIndex)) {
        if (dataIndex.size != 4) return fail(QStringLiteral("Invalid SIS data index"));
        index = readLe32(controller, dataIndex.value);
    }
    parseController(controller, controllerRoot, index, units, package,
                    &module->resources_, &error, 0);
    if (!error.isEmpty()) return fail(error);
    module->info_.description = QStringLiteral("Symbian OS v9+ SIS/SISX package");
    return ModulePtr(module.release());
}

} // namespace peare
