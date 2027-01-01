#include "DotNetResourcesModule.h"

#include <QFile>
#include <QFileInfo>
#include <algorithm>

namespace peare {
namespace {

const quint32 kMagic = 0xbeefcaceU;
const qint64 kMaxFileSize = qint64(512) * 1024 * 1024;
const quint32 kMaxResources = 1000000;
const quint32 kMaxTypes = 65536;

quint32 readLe32(const QByteArray& data, quint64 offset)
{
    return quint32(uchar(data.at(int(offset)))) |
           (quint32(uchar(data.at(int(offset + 1)))) << 8) |
           (quint32(uchar(data.at(int(offset + 2)))) << 16) |
           (quint32(uchar(data.at(int(offset + 3)))) << 24);
}

bool rangeFits(quint64 offset, quint64 length, quint64 total)
{
    return offset <= total && length <= total - offset;
}

bool read7Bit(const QByteArray& data, quint64* cursor, quint64 limit, quint32* value)
{
    quint32 result = 0;
    for (int i = 0; i < 5; ++i) {
        if (*cursor >= limit) return false;
        const quint8 byte = quint8(data.at(int((*cursor)++)));
        if (i == 4 && (byte & 0xf0) != 0) return false;
        result |= quint32(byte & 0x7f) << (i * 7);
        if ((byte & 0x80) == 0) {
            *value = result;
            return true;
        }
    }
    return false;
}

bool readString(const QByteArray& data, quint64* cursor, quint64 limit, QString* value)
{
    quint32 length = 0;
    if (!read7Bit(data, cursor, limit, &length) || length > 16 * 1024 * 1024 ||
        !rangeFits(*cursor, length, limit)) return false;
    *value = QString::fromUtf8(data.constData() + int(*cursor), int(length));
    *cursor += length;
    return true;
}

QString typeName(quint32 code, const QStringList& userTypes)
{
    static const char* names[] = {
        "Null", "String", "Boolean", "Char", "Byte", "SByte", "Int16", "UInt16",
        "Int32", "UInt32", "Int64", "UInt64", "Single", "Double", "Decimal",
        "DateTime", "TimeSpan"
    };
    if (code < sizeof(names) / sizeof(names[0])) return QString::fromLatin1(names[code]);
    if (code == 32) return QStringLiteral("ByteArray");
    if (code == 33) return QStringLiteral("Stream");
    const quint32 index = code - 64;
    if (code >= 64 && index < quint32(userTypes.size())) return userTypes.at(int(index));
    return QStringLiteral("UnknownType(%1)").arg(code);
}

bool fixedPayloadSize(quint32 code, quint32* size)
{
    switch (code) {
    case 0: *size = 0; return true;
    case 2: case 4: case 5: *size = 1; return true;
    case 3: case 6: case 7: *size = 2; return true;
    case 8: case 9: case 12: *size = 4; return true;
    case 10: case 11: case 13: case 15: case 16: *size = 8; return true;
    case 14: *size = 16; return true;
    default: return false;
    }
}

int legacyTypeCode(const QString& name)
{
    const QString type = name.section(QLatin1Char(','), 0, 0).trimmed();
    if (type == QStringLiteral("System.String")) return 1;
    if (type == QStringLiteral("System.Byte")) return 4;
    if (type == QStringLiteral("System.SByte")) return 5;
    if (type == QStringLiteral("System.Int16")) return 6;
    if (type == QStringLiteral("System.UInt16")) return 7;
    if (type == QStringLiteral("System.Int32")) return 8;
    if (type == QStringLiteral("System.UInt32")) return 9;
    if (type == QStringLiteral("System.Int64")) return 10;
    if (type == QStringLiteral("System.UInt64")) return 11;
    if (type == QStringLiteral("System.Single")) return 12;
    if (type == QStringLiteral("System.Double")) return 13;
    if (type == QStringLiteral("System.Decimal")) return 14;
    if (type == QStringLiteral("System.DateTime")) return 15;
    if (type == QStringLiteral("System.TimeSpan")) return 16;
    return -1;
}

bool decodeName(const QByteArray& data, quint64 nameSection, quint64 nameLimit,
                quint32 position, QString* name, quint32* dataOffset)
{
    quint64 cursor = nameSection + position;
    if (cursor < nameSection || cursor >= nameLimit) return false;
    quint32 byteLength = 0;
    if (!read7Bit(data, &cursor, nameLimit, &byteLength) ||
        (byteLength & 1) != 0 || !rangeFits(cursor, quint64(byteLength) + 4, nameLimit))
        return false;
    QString decoded;
    decoded.reserve(int(byteLength / 2));
    for (quint32 i = 0; i < byteLength; i += 2) {
        const quint8 lo = quint8(data.at(int(cursor + i)));
        const quint8 hi = quint8(data.at(int(cursor + i + 1)));
        decoded.append(QChar(ushort(lo | (quint16(hi) << 8))));
    }
    cursor += byteLength;
    *dataOffset = readLe32(data, cursor);
    *name = decoded;
    return true;
}

bool decodeValue(const QByteArray& data, quint64 dataSection, quint64 dataLimit,
                 quint32 relativeOffset, quint32 version,
                 const QStringList& userTypes, ResourceEntry* entry)
{
    quint64 cursor = dataSection + relativeOffset;
    if (cursor < dataSection || cursor >= dataLimit) return false;
    quint32 code = 0;
    if (!read7Bit(data, &cursor, dataLimit, &code)) return false;
    QString declaredType;
    if (version == 1) {
        if (code == 0xffffffffU) {
            entry->type = QStringLiteral("DOTNET_RESOURCES_VALUE (Null)");
            entry->data.clear();
            entry->dataSize = 0;
            entry->format = ModuleFormat::DOTNET_RESOURCES;
            entry->hierarchyPath = QStringList() << QStringLiteral("Data");
            return true;
        }
        if (code >= quint32(userTypes.size())) return false;
        declaredType = userTypes.at(int(code));
        const int legacyCode = legacyTypeCode(declaredType);
        if (legacyCode >= 0) code = quint32(legacyCode);
        else {
            entry->data = data.mid(int(cursor), int(dataLimit - cursor));
            entry->type = QStringLiteral("DOTNET_RESOURCES_SERIALIZED_OBJECT (%1)")
                .arg(declaredType);
            entry->dataSize = quint64(entry->data.size());
            entry->format = ModuleFormat::DOTNET_RESOURCES;
            entry->hierarchyPath = QStringList() << QStringLiteral("Data");
            return true;
        }
    }
    quint32 fixedSize = 0;
    if (fixedPayloadSize(code, &fixedSize)) {
        if (!rangeFits(cursor, fixedSize, dataLimit)) return false;
        entry->data = data.mid(int(cursor), int(fixedSize));
    } else if (code == 1) {
        quint32 length = 0;
        if (!read7Bit(data, &cursor, dataLimit, &length) ||
            !rangeFits(cursor, length, dataLimit)) return false;
        entry->data = data.mid(int(cursor), int(length));
    } else if (code == 32 || code == 33) {
        if (!rangeFits(cursor, 4, dataLimit)) return false;
        const quint32 length = readLe32(data, cursor);
        cursor += 4;
        if (!rangeFits(cursor, length, dataLimit)) return false;
        entry->data = data.mid(int(cursor), int(length));
        entry->isEmbeddedFile = code == 32 || code == 33;
        entry->type = code == 32 ? QStringLiteral("DOTNET_RESOURCES_BYTE_ARRAY")
                                 : QStringLiteral("DOTNET_RESOURCES_STREAM");
    } else if (code >= 64) {
        if (version != 2) return false;
        if (code - 64 >= quint32(userTypes.size()) || cursor > dataLimit) return false;
        entry->data = data.mid(int(cursor), int(dataLimit - cursor));
        entry->type = QStringLiteral("DOTNET_RESOURCES_SERIALIZED_OBJECT");
    } else {
        return false;
    }
    if (entry->type.isEmpty()) entry->type = QStringLiteral("DOTNET_RESOURCES_VALUE");
    entry->type += QStringLiteral(" (%1)").arg(version == 1 ? declaredType : typeName(code, userTypes));
    entry->dataSize = quint64(entry->data.size());
    entry->format = ModuleFormat::DOTNET_RESOURCES;
    entry->hierarchyPath = QStringList() << QStringLiteral("Data");
    return true;
}

bool parseResources(const QByteArray& data, QVector<ResourceEntry>* output, QString* error)
{
    if (data.size() < 16 || qint64(data.size()) > kMaxFileSize ||
        readLe32(data, 0) != kMagic) {
        *error = QStringLiteral("Invalid .resources signature or size");
        return false;
    }
    quint64 cursor = 4;
    const quint32 headerVersion = readLe32(data, cursor);
    cursor += 4;
    const quint32 headerSize = readLe32(data, cursor);
    cursor += 4;
    if (!rangeFits(cursor, headerSize, quint64(data.size()))) {
        *error = QStringLiteral("Unsupported .resources header version or header length");
        return false;
    }
    const quint64 headerEnd = cursor + headerSize;
    if (headerVersion == 1) {
        QString readerType;
        QString resourceSetType;
        if (!readString(data, &cursor, headerEnd, &readerType) ||
            !readString(data, &cursor, headerEnd, &resourceSetType) || cursor > headerEnd) {
            *error = QStringLiteral("Invalid .resources reader header");
            return false;
        }
    }
    cursor = headerEnd;
    if (!rangeFits(cursor, 12, quint64(data.size()))) {
        *error = QStringLiteral("Truncated .resources directory");
        return false;
    }
    const quint32 version = readLe32(data, cursor); cursor += 4;
    const quint32 count = readLe32(data, cursor); cursor += 4;
    const quint32 typeCount = readLe32(data, cursor); cursor += 4;
    if ((version != 1 && version != 2) || count > kMaxResources || typeCount > kMaxTypes) {
        *error = QStringLiteral("Unsupported .resources version or table size");
        return false;
    }
    QStringList userTypes;
    for (quint32 i = 0; i < typeCount; ++i) {
        QString type;
        if (!readString(data, &cursor, quint64(data.size()), &type)) {
            *error = QStringLiteral("Invalid .resources user type table");
            return false;
        }
        userTypes.append(type);
    }
    const quint64 aligned = (cursor + 7) & ~quint64(7);
    if (aligned < cursor || !rangeFits(aligned, quint64(count) * 8 + 4, quint64(data.size()))) {
        *error = QStringLiteral("Truncated .resources hash and name tables");
        return false;
    }
    cursor = aligned;
    cursor += quint64(count) * 4;
    QVector<quint32> namePositions;
    namePositions.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        namePositions.append(readLe32(data, cursor));
        cursor += 4;
    }
    const quint32 dataOffset = readLe32(data, cursor);
    cursor += 4;
    const quint64 nameSection = cursor;
    if (dataOffset < nameSection || dataOffset > quint32(data.size())) {
        *error = QStringLiteral("Invalid .resources data section offset");
        return false;
    }

    QVector<ResourceEntry> parsed;
    parsed.reserve(int(count));
    QVector<QString> names;
    QVector<quint32> valueOffsets;
    names.reserve(int(count));
    valueOffsets.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        QString name;
        quint32 valueOffset = 0;
        if (!decodeName(data, nameSection, dataOffset, namePositions.at(int(i)),
                        &name, &valueOffset) || valueOffset >= quint32(data.size()) - dataOffset) {
            *error = QStringLiteral("Invalid .resources name record");
            return false;
        }
        names.append(name);
        valueOffsets.append(valueOffset);
    }
    QVector<quint32> sortedOffsets = valueOffsets;
    std::sort(sortedOffsets.begin(), sortedOffsets.end());
    for (quint32 i = 0; i < count; ++i) {
        quint32 valueLimit = quint32(data.size()) - dataOffset;
        const QVector<quint32>::const_iterator next = std::upper_bound(
            sortedOffsets.constBegin(), sortedOffsets.constEnd(), valueOffsets.at(int(i)));
        if (next != sortedOffsets.constEnd() && *next < valueLimit) valueLimit = *next;
        ResourceEntry entry;
        entry.name = names.at(int(i));
        entry.language = QStringLiteral("neutral");
        if (!decodeValue(data, dataOffset, quint64(dataOffset + valueLimit),
                         valueOffsets.at(int(i)), version, userTypes, &entry)) {
            *error = QStringLiteral("Invalid .resources value for '%1'").arg(entry.name);
            return false;
        }
        parsed.append(std::move(entry));
    }
    *output = std::move(parsed);
    return true;
}

} // namespace

bool DotNetResourcesModule::hasCandidateHeader(const QByteArray& data)
{
    return data.size() >= 12 && readLe32(data, 0) == kMagic;
}

std::unique_ptr<DotNetResourcesModule> DotNetResourcesModule::open(const QString& filePath)
{
    QFile file(filePath);
    auto module = std::unique_ptr<DotNetResourcesModule>(new DotNetResourcesModule());
    module->info_.filePath = filePath;
    module->info_.format = ModuleFormat::DOTNET_RESOURCES;
    module->info_.description = QStringLiteral(".NET binary resources");
    if (!file.open(QIODevice::ReadOnly)) {
        module->info_.error = file.errorString();
        return module;
    }
    if (file.size() > kMaxFileSize) {
        module->info_.error = QStringLiteral(".resources input exceeds the 512 MiB limit");
        return module;
    }
    QString error;
    if (!parseResources(file.readAll(), &module->resources_, &error))
        module->info_.error = error;
    return module;
}

std::unique_ptr<DotNetResourcesModule> DotNetResourcesModule::open(const QByteArray& data,
                                                                    const QString& logicalName)
{
    auto module = std::unique_ptr<DotNetResourcesModule>(new DotNetResourcesModule());
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::DOTNET_RESOURCES;
    module->info_.description = QStringLiteral(".NET binary resources");
    QString error;
    if (!parseResources(data, &module->resources_, &error)) module->info_.error = error;
    return module;
}

} // namespace peare
