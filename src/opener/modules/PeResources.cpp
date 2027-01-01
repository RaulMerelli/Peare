#include "PeResources.h"

#include <QByteArray>
#include <QFile>
#include <QHash>

#include <functional>

namespace peare {
namespace {

quint16 u16(const QByteArray& d, qsizetype o)
{
    if (o < 0 || o + 2 > d.size()) return 0;
    const auto* p = reinterpret_cast<const uchar*>(d.constData() + o);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint32 u32(const QByteArray& d, qsizetype o)
{
    if (o < 0 || o + 4 > d.size()) return 0;
    const auto* p = reinterpret_cast<const uchar*>(d.constData() + o);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
}

QString typeName(quint32 id)
{
    static const QHash<quint32, QString> names = {
        {1,"RT_CURSOR"},{2,"RT_BITMAP"},{3,"RT_ICON"},{4,"RT_MENU"},{5,"RT_DIALOG"},
        {6,"RT_STRING"},{7,"RT_FONTDIR"},{8,"RT_FONT"},{9,"RT_ACCELERATOR"},{10,"RT_RCDATA"},
        {11,"RT_MESSAGETABLE"},{12,"RT_GROUP_CURSOR"},{14,"RT_GROUP_ICON"},{16,"RT_VERSION"},
        {17,"RT_DLGINCLUDE"},{19,"RT_PLUGPLAY"},{20,"RT_VXD"},{21,"RT_ANICURSOR"},
        {22,"RT_ANIICON"},{23,"RT_HTML"},{24,"RT_MANIFEST"}
    };
    return names.value(id, QStringLiteral("#%1").arg(id));
}

struct Section { quint32 va=0, raw=0, rawSize=0, virtualSize=0; };

qsizetype rvaToOffset(quint32 rva, const QVector<Section>& sections, PeStorageLayout layout, qsizetype dataSize)
{
    if (layout == PeStorageLayout::LoadedImage)
        return quint64(rva) < quint64(dataSize) ? qsizetype(rva) : -1;
    for (const auto& s : sections) {
        const quint32 span = qMax(s.rawSize, s.virtualSize);
        if (rva >= s.va && rva < s.va + span)
            return qsizetype(s.raw) + qsizetype(rva - s.va);
    }
    return -1;
}

bool checkedSlice(const QByteArray& data, quint64 offset, quint64 length, quint64 limit)
{
    return offset <= limit && length <= limit - offset && limit <= quint64(data.size());
}

quint16 read16(const QByteArray& data, quint64 offset)
{
    return u16(data, qsizetype(offset));
}

quint32 read32(const QByteArray& data, quint64 offset)
{
    return u32(data, qsizetype(offset));
}

quint64 read64(const QByteArray& data, quint64 offset)
{
    return quint64(read32(data, offset)) | (quint64(read32(data, offset + 4)) << 32);
}

quint32 tableIndexSize(const quint32* rows, int table)
{
    return rows[table] < 65536 ? 2 : 4;
}

quint32 codedIndexSize(const quint32* rows, const int* tables, int tableCount,
                       int tagBits)
{
    quint32 largest = 0;
    for (int i = 0; i < tableCount; ++i) largest = qMax(largest, rows[tables[i]]);
    return largest < (quint32(1) << (16 - tagBits)) ? 2 : 4;
}

quint32 metadataRowSize(int table, const quint32* rows, quint8 heapSizes)
{
    const quint32 str = (heapSizes & 1) != 0 ? 4 : 2;
    const quint32 guid = (heapSizes & 2) != 0 ? 4 : 2;
    const quint32 blob = (heapSizes & 4) != 0 ? 4 : 2;
    static const int resolutionScope[] = {0, 26, 35, 1};
    static const int typeDefOrRef[] = {2, 1, 27};
    static const int hasConstant[] = {4, 8, 23};
    static const int hasCustomAttribute[] = {
        6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39,
        40, 42, 44, 43
    };
    static const int customAttributeType[] = {6, 10};
    static const int hasFieldMarshal[] = {4, 8};
    static const int hasDeclSecurity[] = {2, 6, 32};
    static const int memberRefParent[] = {2, 1, 26, 6, 27};
    static const int hasSemantics[] = {20, 23};
    static const int methodDefOrRef[] = {6, 10};
    static const int memberForwarded[] = {4, 6};
    static const int implementation[] = {38, 35, 39};
    static const int typeOrMethodDef[] = {2, 6};
    switch (table) {
    case 0: return 2 + str + guid * 3;
    case 1: return codedIndexSize(rows, resolutionScope, 4, 2) + str * 2;
    case 2: return 4 + str * 2 + codedIndexSize(rows, typeDefOrRef, 3, 2) +
                   tableIndexSize(rows, 4) + tableIndexSize(rows, 6);
    case 3: return tableIndexSize(rows, 4);
    case 4: return 2 + str + blob;
    case 5: return tableIndexSize(rows, 6);
    case 6: return 8 + str + blob + tableIndexSize(rows, 8);
    case 7: return tableIndexSize(rows, 8);
    case 8: return 4 + str;
    case 9: return tableIndexSize(rows, 2) + codedIndexSize(rows, typeDefOrRef, 3, 2);
    case 10: return codedIndexSize(rows, memberRefParent, 5, 3) + str + blob;
    case 11: return 2 + codedIndexSize(rows, hasConstant, 3, 2) + blob;
    case 12: return codedIndexSize(rows, hasCustomAttribute, 22, 5) +
                    codedIndexSize(rows, customAttributeType, 2, 3) + blob;
    case 13: return codedIndexSize(rows, hasFieldMarshal, 2, 1) + blob;
    case 14: return 2 + codedIndexSize(rows, hasDeclSecurity, 3, 2) + blob;
    case 15: return 6 + tableIndexSize(rows, 2);
    case 16: return 4 + tableIndexSize(rows, 4);
    case 17: return blob;
    case 18: return tableIndexSize(rows, 2) + tableIndexSize(rows, 20);
    case 19: return tableIndexSize(rows, 20);
    case 20: return 2 + str + codedIndexSize(rows, typeDefOrRef, 3, 2);
    case 21: return tableIndexSize(rows, 2) + tableIndexSize(rows, 23);
    case 22: return tableIndexSize(rows, 23);
    case 23: return 2 + str + blob;
    case 24: return 2 + tableIndexSize(rows, 6) + codedIndexSize(rows, hasSemantics, 2, 1);
    case 25: return tableIndexSize(rows, 2) + codedIndexSize(rows, methodDefOrRef, 2, 1) * 2;
    case 26: return str;
    case 27: return blob;
    case 28: return 2 + codedIndexSize(rows, memberForwarded, 2, 1) + str + tableIndexSize(rows, 26);
    case 29: return 4 + tableIndexSize(rows, 4);
    case 30: return 8;
    case 31: return 4;
    case 32: return 16 + blob + str * 2;
    case 33: return 4;
    case 34: return 12;
    case 35: return 12 + blob * 2 + str * 2;
    case 36: return 4 + tableIndexSize(rows, 35);
    case 37: return 12 + tableIndexSize(rows, 35);
    case 38: return 4 + str + blob;
    case 39: return 8 + str * 2 + codedIndexSize(rows, implementation, 3, 2);
    case 40: return 8 + str + codedIndexSize(rows, implementation, 3, 2);
    case 41: return tableIndexSize(rows, 2) * 2;
    case 42: return 4 + codedIndexSize(rows, typeOrMethodDef, 2, 1) + str;
    case 43: return codedIndexSize(rows, methodDefOrRef, 2, 1) + blob;
    case 44: return tableIndexSize(rows, 42) + codedIndexSize(rows, typeDefOrRef, 3, 2);
    default: return 0;
    }
}

bool readHeapString(const QByteArray& data, quint64 stringsOffset, quint64 stringsSize,
                    quint32 index, QString* value)
{
    if (index >= stringsSize) return false;
    const quint64 start = stringsOffset + index;
    quint64 end = start;
    const quint64 limit = stringsOffset + stringsSize;
    while (end < limit && data.at(int(end)) != '\0') ++end;
    if (end == limit) return false;
    *value = QString::fromUtf8(data.constData() + int(start), int(end - start));
    return true;
}

struct MetadataStream {
    QString name;
    quint32 offset = 0;
    quint32 size = 0;
};

bool appendCliManifestResources(const QByteArray& data, const QVector<Section>& sections,
                                PeStorageLayout layout, QVector<PeResourceEntry>* entries,
                                QString* error)
{
    const quint32 pe = u32(data, 0x3c);
    const quint64 optional = quint64(pe) + 24;
    const quint16 magic = u16(data, optional);
    const quint64 directories = optional + (magic == 0x20b ? 112 : 96);
    const quint32 directoryCount = u32(data, optional + (magic == 0x20b ? 108 : 92));
    if ((magic != 0x10b && magic != 0x20b) || directoryCount <= 14) return true;
    const quint32 cliRva = read32(data, directories + 14 * 8);
    const quint32 cliSize = read32(data, directories + 14 * 8 + 4);
    if (cliRva == 0 || cliSize == 0) return true;
    const qsizetype cliOffset = rvaToOffset(cliRva, sections, layout, data.size());
    if (cliOffset < 0 || quint64(cliOffset) + 72 > quint64(data.size()) || cliSize < 72) {
        *error = QStringLiteral("Invalid CLR header location");
        return false;
    }
    const quint32 metadataRva = read32(data, cliOffset + 8);
    const quint32 metadataSize = read32(data, cliOffset + 12);
    const quint32 resourcesRva = read32(data, cliOffset + 24);
    const quint32 resourcesSize = read32(data, cliOffset + 28);
    const qsizetype metadataOffset = rvaToOffset(metadataRva, sections, layout, data.size());
    if (metadataOffset < 0 || quint64(metadataOffset) + metadataSize > quint64(data.size()) ||
        metadataSize < 20 || read32(data, metadataOffset) != 0x424a5342U) {
        *error = QStringLiteral("Invalid CLR metadata location or signature");
        return false;
    }
    const quint64 metadataEnd = quint64(metadataOffset) + metadataSize;
    quint64 cursor = quint64(metadataOffset) + 12;
    const quint32 versionLength = read32(data, cursor);
    cursor += 4;
    if (!checkedSlice(data, cursor, versionLength, metadataEnd)) {
        *error = QStringLiteral("Invalid CLR metadata version string");
        return false;
    }
    cursor = (cursor + versionLength + 3) & ~quint64(3);
    if (!checkedSlice(data, cursor, 4, metadataEnd)) {
        *error = QStringLiteral("Truncated CLR metadata stream list");
        return false;
    }
    cursor += 2;
    const quint16 streamCount = read16(data, cursor);
    cursor += 2;
    QVector<MetadataStream> streams;
    streams.reserve(streamCount);
    for (quint16 i = 0; i < streamCount; ++i) {
        if (!checkedSlice(data, cursor, 8, metadataEnd)) {
            *error = QStringLiteral("Truncated CLR metadata stream header");
            return false;
        }
        MetadataStream stream;
        stream.offset = read32(data, cursor);
        stream.size = read32(data, cursor + 4);
        cursor += 8;
        const quint64 nameStart = cursor;
        while (cursor < metadataEnd && data.at(int(cursor)) != '\0' && cursor - nameStart < 32) ++cursor;
        if (cursor >= metadataEnd || cursor - nameStart >= 32) {
            *error = QStringLiteral("Invalid CLR metadata stream name");
            return false;
        }
        stream.name = QString::fromLatin1(data.constData() + int(nameStart), int(cursor - nameStart));
        cursor = (cursor + 4) & ~quint64(3);
        if (stream.offset > metadataSize || stream.size > metadataSize - stream.offset) {
            *error = QStringLiteral("CLR metadata stream exceeds metadata bounds");
            return false;
        }
        streams.push_back(stream);
    }
    const MetadataStream* tables = nullptr;
    const MetadataStream* strings = nullptr;
    for (const MetadataStream& stream : streams) {
        if (stream.name == QStringLiteral("#~") || stream.name == QStringLiteral("#-")) tables = &stream;
        else if (stream.name == QStringLiteral("#Strings")) strings = &stream;
    }
    if (!tables || !strings || tables->size < 24) {
        *error = QStringLiteral("CLR metadata lacks tables or string heap");
        return false;
    }
    const quint64 tablesOffset = quint64(metadataOffset) + tables->offset;
    const quint8 heapSizes = quint8(data.at(int(tablesOffset + 6)));
    const quint64 valid = read64(data, tablesOffset + 8);
    quint32 rows[64] = {};
    quint64 rowCursor = tablesOffset + 24;
    for (int table = 0; table < 64; ++table) {
        if ((valid & (quint64(1) << table)) == 0) continue;
        if (!checkedSlice(data, rowCursor, 4, tablesOffset + tables->size)) {
            *error = QStringLiteral("Truncated CLR metadata row counts");
            return false;
        }
        rows[table] = read32(data, rowCursor);
        rowCursor += 4;
    }
    const quint64 stringsOffset = quint64(metadataOffset) + strings->offset;
    quint64 tableOffset = rowCursor;
    for (int table = 0; table <= 40; ++table) {
        if ((valid & (quint64(1) << table)) == 0) continue;
        const quint32 rowSize = metadataRowSize(table, rows, heapSizes);
        const quint64 tablesEnd = tablesOffset + tables->size;
        if (rowSize == 0 || tableOffset > tablesEnd ||
            quint64(rows[table]) * rowSize > tablesEnd - tableOffset) {
            *error = QStringLiteral("Invalid CLR metadata table layout");
            return false;
        }
        if (table != 40) {
            tableOffset += quint64(rows[table]) * rowSize;
            continue;
        }
        const quint32 strSize = (heapSizes & 1) != 0 ? 4 : 2;
        const quint32 implementationSize = rowSize - 8 - strSize;
        const qsizetype resourceDataOffset = resourcesRva
            ? rvaToOffset(resourcesRva, sections, layout, data.size()) : -1;
        if (rows[40] != 0 && (resourceDataOffset < 0 || resourcesSize == 0)) {
            *error = QStringLiteral("CLR manifest resources have no resource data section");
            return false;
        }
        for (quint32 row = 0; row < rows[40]; ++row) {
            const quint64 entryOffset = tableOffset + quint64(row) * rowSize;
            const quint32 offset = read32(data, entryOffset);
            const quint32 flags = read32(data, entryOffset + 4);
            const quint32 nameIndex = strSize == 2 ? read16(data, entryOffset + 8)
                                                   : read32(data, entryOffset + 8);
            const quint64 implOffset = entryOffset + 8 + strSize;
            const quint32 implementation = implementationSize == 2
                ? read16(data, implOffset) : read32(data, implOffset);
            if (implementation != 0) continue;
            if ((flags & ~7U) != 0 || offset > resourcesSize || resourcesSize - offset < 4 ||
                quint64(resourceDataOffset) + offset + 4 > quint64(data.size())) {
                *error = QStringLiteral("Invalid embedded CLR manifest resource");
                return false;
            }
            const quint32 size = read32(data, quint64(resourceDataOffset) + offset);
            if (size > resourcesSize - offset - 4 ||
                quint64(resourceDataOffset) + offset + 4 + size > quint64(data.size())) {
                *error = QStringLiteral("CLR manifest resource payload exceeds its section");
                return false;
            }
            QString name;
            if (!readHeapString(data, stringsOffset, strings->size, nameIndex, &name)) {
                *error = QStringLiteral("Invalid CLR manifest resource name");
                return false;
            }
            PeResourceEntry resource;
            resource.type = QStringLiteral("CLR_MANIFEST_RESOURCE");
            resource.name = name;
            resource.language = QStringLiteral("neutral");
            resource.hierarchyPath = QStringList() << QStringLiteral(".clr")
                << QStringLiteral("ManifestResource") << name;
            resource.dataRva = resourcesRva + offset + 4;
            resource.size = size;
            resource.data = data.mid(resourceDataOffset + qsizetype(offset) + 4, qsizetype(size));
            entries->push_back(resource);
        }
        break;
    }
    return true;
}

QString readName(const QByteArray& d, qsizetype base, quint32 raw)
{
    if ((raw & 0x80000000u) == 0) return QStringLiteral("#%1").arg(raw & 0xffffu);
    const qsizetype off = base + qsizetype(raw & 0x7fffffffu);
    const quint16 len = u16(d, off);
    if (off + 2 + qsizetype(len) * 2 > d.size()) return QStringLiteral("<invalid>");
    QString out;
    out.reserve(len);
    for (quint16 i = 0; i < len; ++i) out.append(QChar(u16(d, off + 2 + i * 2)));
    return out;
}

} // namespace

PeResourceResult PeResources::listFile(const QString& filePath)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return {{}, f.errorString()};
    return list(f.readAll(), PeStorageLayout::File);
}

PeResourceResult PeResources::listFile(const QByteArray& data)
{
    return list(data, PeStorageLayout::File);
}

PeResourceResult PeResources::listImage(const QByteArray& image)
{
    return list(image, PeStorageLayout::LoadedImage);
}

PeResourceResult PeResources::list(const QByteArray& d, PeStorageLayout layout)
{

    if (d.size() < 0x100 || u16(d,0) != 0x5a4d) return {{}, QStringLiteral("Invalid MZ header")};

    const quint32 pe = u32(d,0x3c);
    if (pe + 24 > quint32(d.size()) || u32(d,pe) != 0x00004550) return {{}, QStringLiteral("Not a PE file")};

    const quint16 sectionCount = u16(d, pe + 6);
    const quint16 optionalSize = u16(d, pe + 20);
    const qsizetype opt = pe + 24;
    const quint16 magic = u16(d,opt);
    const qsizetype dataDir = opt + (magic == 0x20b ? 112 : 96);
    if (magic != 0x10b && magic != 0x20b) return {{}, QStringLiteral("Unsupported PE optional header")};

    const quint32 resourceRva = u32(d, dataDir + 2 * 8);
    const quint32 resourceSize = u32(d, dataDir + 2 * 8 + 4);

    QVector<Section> sections;
    const qsizetype secBase = opt + optionalSize;
    for (quint16 i=0; i<sectionCount; ++i) {
        const qsizetype o = secBase + i * 40;
        if (o + 40 > d.size()) return {{}, QStringLiteral("Truncated section table")};
        Section section;
        section.va = u32(d, o + 12);
        section.raw = u32(d, o + 20);
        section.rawSize = u32(d, o + 16);
        section.virtualSize = u32(d, o + 8);
        sections.push_back(section);
    }

    PeResourceResult result;
    if (!resourceRva || !resourceSize) {
        if (!appendCliManifestResources(d, sections, layout, &result.entries, &result.error))
            result.entries.clear();
        return result;
    }

    const qsizetype base = rvaToOffset(resourceRva, sections, layout, d.size());
    if (base < 0 || base + 16 > d.size()) return {{}, QStringLiteral("Invalid resource directory RVA")};

    const quint32 limit = qMin<quint32>(resourceSize, quint32(d.size() - base));

    typedef std::function<void(qsizetype)> ResourceEntryCallback;
    const std::function<bool(quint32, const ResourceEntryCallback&)> readDir =
        [&](quint32 rel, const ResourceEntryCallback& callback) -> bool {
        if (rel + 16 > limit) return false;
        const qsizetype o = base + rel;
        const quint32 count = quint32(u16(d,o+12)) + quint32(u16(d,o+14));
        if (rel + 16 + count * 8 > limit) return false;
        for (quint32 i=0;i<count;++i) callback(o + 16 + i*8);
        return true;
    };

    const bool ok = readDir(0, [&](qsizetype typeEntry){
        const quint32 typeRaw = u32(d,typeEntry);
        const quint32 typeTarget = u32(d,typeEntry+4);
        if ((typeTarget & 0x80000000u) == 0) return;
        const QString type = (typeRaw & 0x80000000u) ? readName(d,base,typeRaw) : typeName(typeRaw & 0xffffu);
        readDir(typeTarget & 0x7fffffffu, [&](qsizetype nameEntry){
            const quint32 nameRaw = u32(d,nameEntry);
            const quint32 nameTarget = u32(d,nameEntry+4);
            if ((nameTarget & 0x80000000u) == 0) return;
            const QString name = readName(d,base,nameRaw);
            readDir(nameTarget & 0x7fffffffu, [&](qsizetype langEntry){
                const quint32 langRaw = u32(d,langEntry);
                const quint32 dataTarget = u32(d,langEntry+4);
                if (dataTarget & 0x80000000u) return;
                if (dataTarget + 16 > limit) return;
                const qsizetype de = base + dataTarget;
                const quint32 dataRva = u32(d,de);
                const quint32 size = u32(d,de+4);
                const qsizetype fileOffset = rvaToOffset(dataRva, sections, layout, d.size());
                QByteArray raw;
                if (fileOffset >= 0 && fileOffset + qsizetype(size) <= d.size())
                    raw = d.mid(fileOffset, size);
                PeResourceEntry entry;
                entry.type = type;
                entry.name = name;
                entry.language = QStringLiteral("#%1").arg(langRaw & 0xffffu);
                entry.dataRva = dataRva;
                entry.size = size;
                entry.codePage = u32(d, de + 8);
                entry.data = raw;
                result.entries.push_back(entry);
            });
        });
    });

    if (!ok) {
        result.error = QStringLiteral("Corrupt PE resource directory");
        return result;
    }
    if (!appendCliManifestResources(d, sections, layout, &result.entries, &result.error))
        result.entries.clear();
    return result;
}

} // namespace peare
