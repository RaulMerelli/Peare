#include "VbkModule.h"
#include "Compat.h"
#include "../compression/Blake3.h"
#include "../compression/Crc32.h"
#include "../compression/Lz4Block.h"
#include "../../common/compression/DeflateDecoder.h"
#include "../compression/third_party/zstd/zstd.h"
#include "../fs/QFileByteStore.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace peare {
namespace {

const std::uint64_t kPageSize = 4096;
const std::uint64_t kMaxEntries = 1000000;
const std::uint64_t kMaxPages = 1000000;
const std::uint64_t kMaxMetadataBlobBytes = 256ULL * 1024 * 1024;
const std::uint64_t kFibBlocksPerTable = 1088;
const std::uint64_t kIncrementBlockSize = 1024ULL * 1024;
const std::size_t kIncrementRecordSize = 53;
const std::uint32_t kLz4BlockMagic = 0xF800000FU;
const std::uint16_t kBankFlagEncrypted = 0x0002;

std::uint16_t le16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t le64(const std::uint8_t* p)
{
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}

std::int64_t sle64(const std::uint8_t* p)
{
    const std::uint64_t value = le64(p);
    if (value <= std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return static_cast<std::int64_t>(value);
    return -1 - static_cast<std::int64_t>(~value);
}

bool readExact(const fs::IByteStore& store, std::uint64_t offset,
               std::uint8_t* out, std::size_t size)
{
    if (offset > std::uint64_t(store.capacity()) ||
        size > std::uint64_t(store.capacity()) - offset ||
        size > std::size_t(std::numeric_limits<int>::max())) return false;
    std::size_t done = 0;
    while (done < size) {
        const int n = store.read(static_cast<std::int64_t>(offset + done), out + done,
                                 static_cast<int>(size - done));
        if (n <= 0) return false;
        done += std::size_t(n);
    }
    return true;
}

std::uint32_t crcUpdate(std::uint32_t crc, const std::uint8_t* data,
                        std::size_t size, std::uint32_t polynomial)
{
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (polynomial & (0U - (crc & 1U)));
    }
    return crc;
}

std::uint32_t crc32c(const std::uint8_t* data, std::size_t size)
{
    return ~crcUpdate(0xFFFFFFFFU, data, size, 0x82F63B78U);
}

bool validVersion(std::uint32_t version)
{
    return version == 7 || version == 0x10008 || (version >= 9 && version <= 13);
}

bool plausibleHeader(const std::uint8_t* p, std::size_t size)
{
    if (!p || size < 0x110) return false;
    const std::uint32_t version = le32(p);
    const std::uint32_t digestLength = le32(p + 8);
    const std::uint32_t slotFormat = le32(p + 0x107);
    const std::uint32_t blockSize = le32(p + 0x10B);
    if (!validVersion(version) || le32(p + 4) != 1 || digestLength == 0 ||
        digestLength > 251 || slotFormat > 9 || blockSize < 65536 ||
        blockSize > 16U * 1024U * 1024U || (blockSize & (blockSize - 1U))) return false;
    for (std::uint32_t i = 0; i < digestLength; ++i) {
        const std::uint8_t c = p[12 + i];
        if (c < 0x21 || c > 0x7E) return false;
    }
    return true;
}

struct VbmPoint {
    VbmPoint() : number(0), type(-1) {}
    VbmPoint(double pointNumber, int pointType, const QString& parentId)
        : number(pointNumber), type(pointType), linkId(parentId) {}

    double number = 0;
    int type = -1;
    QString linkId;
};

struct VbmOib {
    QString id;
    QString linkId;
    QString objectId;
    QString pointId;
    QString storageId;
};

struct VbmObjectFile {
    VbmOib oib;
    VbmPoint point;
    QString fileName;
};

QString normalizedFileName(QString path)
{
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return path.section(QLatin1Char('/'), -1).toCaseFolded();
}

struct EmbeddedPoint {
    QString backupId;
    QString pointId;
    QString pointLink;
    QString oibId;
    QString oibLink;
    QString objectId;
    QString storageId;
    int type = -1;
    int oibType = -1;
};

bool readEmbeddedPoint(const fs::ByteStorePtr& source, EmbeddedPoint* point,
                       const QString& requestedOib = QString())
{
    if (!source || !point || source->capacity() <= 0) return false;
    const std::uint64_t limit = std::min<std::uint64_t>(
        std::uint64_t(source->capacity()), 32ULL * 1024 * 1024);
    std::uint64_t size = std::min<std::uint64_t>(limit, 64ULL * 1024);
    QByteArray tail;
    int start = -1;
    for (;;) {
        tail.resize(int(size));
        if (!readExact(*source, std::uint64_t(source->capacity()) - size,
                       reinterpret_cast<std::uint8_t*>(tail.data()), std::size_t(size))) return false;
        start = tail.lastIndexOf("<OibSummary>");
        if (start >= 0) break;
        if (size == limit) return false;
        size = std::min(limit, size * 2);
    }
    const int end = tail.indexOf("</OibSummary>", start);
    if (end < 0) return false;
    QXmlStreamReader xml(tail.mid(start, end - start + int(sizeof("</OibSummary>") - 1)));
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("OibSummary")) return false;
    QString storageId;
    QString oibStorageId;
    QString oibPointId;
    while (xml.readNextStartElement()) {
        const QXmlStreamAttributes attributes = xml.attributes();
        const auto value = [&attributes](const char* name) {
            return attributes.value(QLatin1String(name)).toString().toCaseFolded();
        };
        const QString tag = xml.name().toString();
        if (tag == QLatin1String("Backup")) point->backupId = value("Id");
        else if (tag == QLatin1String("Point")) {
            if (!point->pointId.isEmpty()) return false;
            point->pointId = value("Id");
            point->pointLink = value("LinkId");
            bool ok = false;
            point->type = value("Type").toInt(&ok);
            if (!ok) return false;
        } else if (tag == QLatin1String("Storage")) storageId = value("Id");
        else if (tag == QLatin1String("OIB")) {
            if (!requestedOib.isEmpty() && value("Id") != requestedOib) {
                xml.skipCurrentElement();
                continue;
            }
            if (!point->oibId.isEmpty()) return false;
            point->oibId = value("Id");
            point->oibLink = value("LinkId");
            point->objectId = value("ObjectId");
            bool ok = false;
            point->oibType = value("Type").toInt(&ok);
            if (!ok) return false;
            oibStorageId = value("StorageId");
            oibPointId = value("PointId");
        }
        xml.skipCurrentElement();
    }
    point->storageId = storageId;
    return !xml.hasError() && !point->backupId.isEmpty() && !point->pointId.isEmpty() &&
        !point->pointLink.isEmpty() && !point->oibId.isEmpty() && !point->oibLink.isEmpty() &&
        !point->objectId.isEmpty() && !storageId.isEmpty() && storageId == oibStorageId &&
        point->pointId == oibPointId;
}

bool validateEmbeddedForwardChain(
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts, QString* error)
{
    EmbeddedPoint previous;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        EmbeddedPoint current;
        if (!readEmbeddedPoint(parts[i].first, &current) || current.type != (i ? 1 : 0)) {
            if (error) *error = QStringLiteral("Cannot validate embedded Veeam chain metadata");
            return false;
        }
        if (i && (current.backupId != previous.backupId || current.objectId != previous.objectId ||
                  current.pointLink != previous.pointId || current.oibLink != previous.oibId)) {
            if (error) *error = QStringLiteral("Veeam incremental storage has a missing or incorrect parent");
            return false;
        }
        previous = current;
    }
    return true;
}

bool validateEmbeddedReverseChain(
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts, QString* error)
{
    EmbeddedPoint newer;
    if (!readEmbeddedPoint(parts.back().first, &newer) || newer.oibType != 0) {
        if (error) *error = QStringLiteral("Cannot validate embedded Veeam full metadata");
        return false;
    }
    for (std::size_t i = parts.size() - 1; i > 0; --i) {
        EmbeddedPoint older;
        if (!readEmbeddedPoint(parts[i - 1].first, &older) || older.oibType != 1 ||
            older.backupId != newer.backupId || older.objectId != newer.objectId ||
            older.pointLink != newer.pointId || older.oibLink != newer.oibId) {
            if (error) *error = QStringLiteral("Veeam rollback storage has a missing or incorrect link");
            return false;
        }
        newer = older;
    }
    return true;
}

bool orderFromVbm(const fs::ByteStorePtr& source,
                  const std::vector<std::pair<fs::ByteStorePtr, QString> >& input,
                  std::uint64_t restorePoint,
                  std::vector<std::pair<fs::ByteStorePtr, QString> >* ordered,
                  std::vector<int>* orderedTypes,
                  std::vector<std::uint64_t>* orderedNumbers,
                  QString* error)
{
    if (!source || !ordered || !orderedTypes || !orderedNumbers || source->capacity() <= 0 ||
        std::uint64_t(source->capacity()) > 32ULL * 1024 * 1024) {
        if (error) *error = QStringLiteral("Veeam manifest exceeds safe limits");
        return false;
    }
    std::vector<std::uint8_t> bytes(std::size_t(source->capacity()));
    if (!readExact(*source, 0, bytes.data(), bytes.size())) {
        if (error) *error = QStringLiteral("Cannot read Veeam chain manifest");
        return false;
    }

    std::map<QString, VbmPoint> points;
    std::map<QString, QString> storages;
    std::vector<VbmOib> oibs;
    QXmlStreamReader xml(QByteArray(reinterpret_cast<const char*>(bytes.data()),
                                    int(bytes.size())));
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        const QXmlStreamAttributes attributes = xml.attributes();
        const QString tag = xml.name().toString();
        if (tag == QLatin1String("Point")) {
            const QString id = attributes.value(QLatin1String("Id")).toString().toCaseFolded();
            bool numberOk = false;
            bool typeOk = false;
            const double number = attributes.value(QLatin1String("Num")).toString().toDouble(&numberOk);
            const int type = attributes.value(QLatin1String("Type")).toInt(&typeOk);
            const QString linkId = attributes.value(QLatin1String("LinkId")).toString().toCaseFolded();
            if (id.isEmpty() || !numberOk || !std::isfinite(number) || number < 0 || number > 1.0e9 ||
                !typeOk || type < 0 || linkId.isEmpty() || points.count(id)) {
                if (error) *error = QStringLiteral("Invalid or duplicate Veeam restore point");
                return false;
            }
            points[id] = VbmPoint{number, type, linkId};
        } else if (tag == QLatin1String("Storage")) {
            const QString id = attributes.value(QLatin1String("Id")).toString().toCaseFolded();
            const QString path = attributes.value(QLatin1String("FilePath")).toString();
            if (id.isEmpty() || path.isEmpty() || storages.count(id)) {
                if (error) *error = QStringLiteral("Invalid or duplicate Veeam storage entry");
                return false;
            }
            storages[id] = path;
        } else if (tag == QLatin1String("OIB")) {
            VbmOib oib;
            oib.id = attributes.value(QLatin1String("Id")).toString().toCaseFolded();
            oib.linkId = attributes.value(QLatin1String("LinkId")).toString().toCaseFolded();
            oib.objectId = attributes.value(QLatin1String("ObjectId")).toString().toCaseFolded();
            oib.pointId = attributes.value(QLatin1String("PointId")).toString().toCaseFolded();
            oib.storageId = attributes.value(QLatin1String("StorageId")).toString().toCaseFolded();
            if (oib.id.isEmpty() || oib.linkId.isEmpty() || oib.objectId.isEmpty() ||
                oib.pointId.isEmpty() || oib.storageId.isEmpty()) {
                if (error) *error = QStringLiteral("Invalid Veeam object-in-backup link");
                return false;
            }
            oibs.push_back(oib);
        }
    }
    if (xml.hasError() || points.empty() || storages.empty() || oibs.empty()) {
        if (error) *error = QStringLiteral("Invalid or incomplete Veeam chain manifest");
        return false;
    }

    std::map<QString, std::map<QString, VbmObjectFile> > objectFiles;
    std::set<QString> oibIds;
    for (const VbmOib& oib : oibs) {
        const auto point = points.find(oib.pointId);
        const auto storage = storages.find(oib.storageId);
        if (point == points.end() || storage == storages.end() ||
            !oibIds.insert(oib.id).second) {
            if (error) *error = QStringLiteral("Veeam manifest contains a dangling object link");
            return false;
        }
        const QString fileName = normalizedFileName(storage->second);
        std::map<QString, VbmObjectFile>& files = objectFiles[oib.objectId];
        VbmObjectFile record;
        record.oib = oib;
        record.point = point->second;
        record.fileName = fileName;
        if (!files.emplace(oib.id, record).second) {
            if (error) *error = QStringLiteral("Veeam object has duplicate object-in-backup identifiers");
            return false;
        }
    }

    struct OrderedPart {
        OrderedPart(const VbmPoint& restorePoint,
                    const std::pair<fs::ByteStorePtr, QString>& source)
            : point(restorePoint), part(source) {}

        VbmPoint point;
        std::pair<fs::ByteStorePtr, QString> part;
    };
    std::set<QString> consumed;
    for (const auto& part : input) {
        const QString name = normalizedFileName(part.second);
        if (!consumed.insert(name).second) {
            if (error) *error = QStringLiteral("Veeam manifest does not uniquely identify every chain file");
            return false;
        }
    }

    const QString noLink = QStringLiteral("00000000-0000-0000-0000-000000000000");
    const std::map<QString, VbmObjectFile>* selectedObjectFiles = nullptr;
    std::map<QString, QString> selectedOibByName;
    for (const auto& object : objectFiles) {
        std::map<QString, QString> oibByName;
        bool matchesObject = true;
        for (const QString& name : consumed) {
            QString foundId;
            for (const auto& record : object.second) {
                if (record.second.fileName != name) continue;
                if (!foundId.isEmpty()) {
                    matchesObject = false;
                    break;
                }
                foundId = record.first;
            }
            if (!matchesObject || foundId.isEmpty()) {
                matchesObject = false;
                break;
            }
            oibByName[name] = foundId;
        }
        if (!matchesObject) continue;
        if (selectedObjectFiles) {
            bool sameMapping = true;
            for (const auto& mapping : oibByName) {
                const VbmObjectFile& left = selectedObjectFiles->at(selectedOibByName.at(mapping.first));
                const VbmObjectFile& right = object.second.at(mapping.second);
                if (left.point.number != right.point.number ||
                    left.point.type != right.point.type ||
                    left.point.linkId != right.point.linkId) {
                    sameMapping = false;
                    break;
                }
                const auto parentFileName = [](const std::map<QString, VbmObjectFile>& records,
                                               const VbmObjectFile& record,
                                               const QString& noLink) -> QString {
                    QString parentId = record.oib.linkId;
                    if (parentId == noLink) {
                        if (record.point.linkId == noLink) return noLink;
                        for (const auto& candidate : records) {
                            if (candidate.second.oib.pointId == record.point.linkId)
                                return candidate.second.fileName;
                        }
                        return QString();
                    }
                    const auto parent = records.find(parentId);
                    return parent == records.end() ? QString() : parent->second.fileName;
                };
                if (parentFileName(*selectedObjectFiles, left, noLink) !=
                    parentFileName(object.second, right, noLink)) {
                    sameMapping = false;
                    break;
                }
            }
            if (!sameMapping) {
                if (error) *error = QStringLiteral("Veeam objects have ambiguous storage-chain mappings");
                return false;
            }
        } else {
            selectedObjectFiles = &object.second;
            selectedOibByName = oibByName;
        }
    }
    if (!selectedObjectFiles) {
        if (error) *error = QStringLiteral("Veeam manifest does not identify a complete object chain");
        return false;
    }

    // Reverse points can have fractional numbers. Expose their chronological
    // positions through the integer ABI without rounding distinct points together.
    std::map<double, std::uint64_t> pointNumbers;
    bool fractional = false;
    for (const auto& record : *selectedObjectFiles) {
        const double number = record.second.point.number;
        fractional = fractional || number == 0 || number != std::floor(number);
        pointNumbers.emplace(number, 0);
    }
    std::uint64_t ordinal = 0;
    for (auto& entry : pointNumbers)
        entry.second = fractional ? ++ordinal : static_cast<std::uint64_t>(entry.first);
    const auto publicNumber = [&pointNumbers](double number) { return pointNumbers.at(number); };

    std::map<QString, QString> oibIdByPointId;
    for (const auto& record : *selectedObjectFiles) {
        if (!oibIdByPointId.emplace(record.second.oib.pointId, record.first).second) {
            if (error) *error = QStringLiteral("Veeam object has duplicate restore-point identifiers");
            return false;
        }
    }
    std::map<QString, QString> parentByOibId;
    for (const auto& record : *selectedObjectFiles) {
        const QString& oibParentId = record.second.oib.linkId;
        const QString& pointParentId = record.second.point.linkId;
        const bool hasOibParent = oibParentId != noLink;
        const bool hasPointParent = pointParentId != noLink;
        QString pointParentOibId;
        if (hasOibParent && !selectedObjectFiles->count(oibParentId)) {
            if (error) *error = QStringLiteral("Veeam OIB chain has a missing parent");
            return false;
        }
        if (hasPointParent) {
            const auto parent = oibIdByPointId.find(pointParentId);
            if (parent == oibIdByPointId.end()) {
                if (error) *error = QStringLiteral("Veeam restore-point chain has a missing parent");
                return false;
            }
            pointParentOibId = parent->second;
        }
        if (hasOibParent && hasPointParent &&
            selectedObjectFiles->at(oibParentId).oib.pointId != pointParentId) {
            if (error) *error = QStringLiteral("Veeam OIB and restore-point links disagree");
            return false;
        }
        parentByOibId[record.first] = hasOibParent ? oibParentId : pointParentOibId;
    }

    std::map<QString, OrderedPart> partsByOibId;
    std::set<QString> suppliedOibIds;
    for (const auto& part : input) {
        const QString name = normalizedFileName(part.second);
        const QString id = selectedOibByName.at(name);
        const VbmObjectFile& record = selectedObjectFiles->at(id);
        partsByOibId.emplace(id, OrderedPart{record.point, part});
        suppliedOibIds.insert(id);
    }
    std::set<QString> suppliedParents;
    for (const QString& id : suppliedOibIds) {
        const QString parent = parentByOibId.at(id);
        if (suppliedOibIds.count(parent)) suppliedParents.insert(parent);
    }
    std::vector<QString> tails;
    for (const QString& id : suppliedOibIds)
        if (!suppliedParents.count(id)) tails.push_back(id);
    QString requestedPointId;
    if (restorePoint) {
        for (const QString& id : suppliedOibIds) {
            if (publicNumber(selectedObjectFiles->at(id).point.number) != restorePoint) continue;
            if (!requestedPointId.isEmpty()) {
                if (error) *error = QStringLiteral("Veeam restore-point number is ambiguous");
                return false;
            }
            requestedPointId = id;
        }
        if (requestedPointId.isEmpty()) {
            if (error) *error = QStringLiteral("Requested Veeam restore point is not supplied");
            return false;
        }
        const QString suffix = QFileInfo(selectedObjectFiles->at(requestedPointId).fileName).suffix().toCaseFolded();
        if ((suffix == QLatin1String("vbk") || suffix == QLatin1String("vib")) &&
            std::find(tails.begin(), tails.end(), requestedPointId) == tails.end())
            tails.push_back(requestedPointId);
    }
    const auto suffixFor = [selectedObjectFiles](const QString& id) {
        return QFileInfo(selectedObjectFiles->at(id).fileName).suffix().toCaseFolded();
    };
    struct ChainCandidate {
        std::vector<QString> ids;
        double number;
    };
    std::vector<ChainCandidate> candidates;
    std::set<QString> covered;
    bool reverseInput = false;
    for (const QString& id : suppliedOibIds)
        if (suffixFor(id) == QLatin1String("vrb")) reverseInput = true;
    if (reverseInput) {
        QString full;
        for (const QString& id : suppliedOibIds) {
            if (suffixFor(id) == QLatin1String("vbk") && full.isEmpty()) full = id;
            else if (suffixFor(id) != QLatin1String("vrb")) {
                if (error) *error = QStringLiteral("Veeam reverse chain must contain one full and only rollback files");
                return false;
            }
        }
        if (full.isEmpty()) {
            if (error) *error = QStringLiteral("Veeam reverse chain has no full backup");
            return false;
        }
        std::vector<QString> chainIds(1, full);
        covered.insert(full);
        QString current = full;
        while (covered.size() < suppliedOibIds.size()) {
            QString older;
            for (const QString& id : suppliedOibIds) {
                if (parentByOibId.at(id) != current) continue;
                if (!older.isEmpty() || suffixFor(id) != QLatin1String("vrb") ||
                    selectedObjectFiles->at(id).point.number >= selectedObjectFiles->at(current).point.number) {
                    if (error) *error = QStringLiteral("Veeam reverse chain has ambiguous or invalid links");
                    return false;
                }
                older = id;
            }
            if (older.isEmpty() || !covered.insert(older).second) {
                if (error) *error = QStringLiteral("Veeam reverse chain is missing an intermediate storage file");
                return false;
            }
            chainIds.push_back(older);
            current = older;
        }
        std::reverse(chainIds.begin(), chainIds.end());
        candidates.push_back(ChainCandidate{chainIds, selectedObjectFiles->at(full).point.number});
    }
    for (const QString& tail : tails) {
        if (reverseInput) break;
        std::vector<QString> lineage;
        std::set<QString> visited;
        QString current = tail;
        while (!current.isEmpty()) {
            if (!visited.insert(current).second) {
                if (error) *error = QStringLiteral("Veeam object chain contains a cycle");
                return false;
            }
            lineage.push_back(current);
            const QString parent = parentByOibId.at(current);
            if (parent.isEmpty() || parent == noLink) break;
            current = parent;
        }
        for (const QString& id : suppliedOibIds) {
            if (visited.count(id)) covered.insert(id);
        }
        std::vector<QString> chainIds;
        if (suffixFor(tail) == QLatin1String("vib")) {
            std::size_t fullIndex = lineage.size();
            for (std::size_t i = 0; i < lineage.size(); ++i) {
                if (suffixFor(lineage[i]) == QLatin1String("vbk")) {
                    fullIndex = i;
                    break;
                }
                if (suffixFor(lineage[i]) != QLatin1String("vib")) break;
            }
            if (fullIndex == lineage.size()) {
                if (error) *error = QStringLiteral("Veeam forward chain has no full backup");
                return false;
            }
            for (std::size_t i = 0; i <= fullIndex; ++i) chainIds.push_back(lineage[i]);
        } else if (suffixFor(tail) == QLatin1String("vbk")) {
            chainIds.push_back(tail);
        } else {
            if (error) *error = QStringLiteral("Veeam chain must end at a VIB restore point or VBK");
            return false;
        }
        std::reverse(chainIds.begin(), chainIds.end());
        double previousNumber = -1;
        for (const QString& id : chainIds) {
            if (!suppliedOibIds.count(id)) {
                if (error) *error = QStringLiteral("Veeam chain is missing a required storage file");
                return false;
            }
            const double number = selectedObjectFiles->at(id).point.number;
            if (number <= previousNumber) {
                if (error) *error = QStringLiteral("Veeam restore-point links conflict with restore-point numbering");
                return false;
            }
            previousNumber = number;
        }
        candidates.push_back(ChainCandidate{chainIds, selectedObjectFiles->at(tail).point.number});
    }

    if (covered.size() != suppliedOibIds.size()) {
        if (error) *error = QStringLiteral("Veeam supplied files include a disconnected restore point");
        return false;
    }
    const ChainCandidate* selectedChain = nullptr;
    for (const ChainCandidate& candidate : candidates) {
        if (!requestedPointId.isEmpty() &&
            std::find(candidate.ids.begin(), candidate.ids.end(), requestedPointId) == candidate.ids.end())
            continue;
        if (!selectedChain || candidate.number > selectedChain->number) {
            selectedChain = &candidate;
        } else if (candidate.number == selectedChain->number &&
                   candidate.ids != selectedChain->ids) {
            if (error) *error = QStringLiteral("Veeam has multiple restore chains at the same point number");
            return false;
        }
    }
    if (!selectedChain) {
        if (error) *error = QStringLiteral("Veeam manifest contains no complete restore chain");
        return false;
    }
    ordered->clear();
    orderedTypes->clear();
    orderedNumbers->clear();
    double previousNumber = -1;
    QString backupId;
    bool validateStorage = false;
    for (const QString& id : selectedChain->ids)
        if (suffixFor(id) == QLatin1String("vib") || suffixFor(id) == QLatin1String("vrb"))
            validateStorage = true;
    for (const QString& id : selectedChain->ids) {
        const auto part = partsByOibId.find(id);
        if (part == partsByOibId.end()) {
            if (error) *error = QStringLiteral("Veeam chain is missing a selected storage file");
            return false;
        }
        const VbmPoint& point = part->second.point;
        if (point.number <= previousNumber) {
            if (error) *error = QStringLiteral("Veeam restore-point links conflict with restore-point numbering");
            return false;
        }
        previousNumber = point.number;
        const QString suffix = QFileInfo(part->second.part.second).suffix().toCaseFolded();
        const bool fullStorage = suffix == QLatin1String("vbk");
        const bool incrementalStorage = suffix == QLatin1String("vib") ||
                                        suffix == QLatin1String("vrb");
        if ((!fullStorage && !incrementalStorage) || point.type > 1 ||
            (!reverseInput && ((point.type == 0) != fullStorage))) {
            if (error) *error = QStringLiteral("Veeam restore-point type conflicts with its linked storage file");
            return false;
        }
        // A filename alone cannot establish that a storage belongs to this manifest.
        if (validateStorage) {
            const VbmOib& expected = selectedObjectFiles->at(id).oib;
            EmbeddedPoint embedded;
            if (!readEmbeddedPoint(part->second.part.first, &embedded, expected.id) ||
                embedded.pointId != expected.pointId || embedded.oibId != expected.id ||
                embedded.oibLink != expected.linkId || embedded.objectId != expected.objectId ||
                embedded.storageId != expected.storageId ||
                embedded.pointLink != point.linkId || embedded.type != point.type ||
                (!backupId.isEmpty() && embedded.backupId != backupId)) {
                if (error) *error = QStringLiteral("Veeam storage metadata conflicts with its manifest");
                return false;
            }
            backupId = embedded.backupId;
        }
        ordered->push_back(part->second.part);
        orderedTypes->push_back(fullStorage ? 0 : 1);
        orderedNumbers->push_back(publicNumber(point.number));
    }
    return true;
}

struct Bank {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t pages = 0;
};

struct StorageBlock {
    bool inUse = false;
    bool encrypted = false;
    std::uint64_t offset = 0;
    std::uint32_t allocatedSize = 0;
    std::uint32_t compressedSize = 0;
    std::uint32_t sourceSize = 0;
    std::uint8_t compression = 255;
    std::uint8_t digestEngine = 0;
    std::array<std::uint8_t, 16> digest = {};
};

struct FibBlock {
    std::uint32_t size = 0;
    std::uint8_t type = 0;
    std::uint64_t id = 0;
};

bool matchesStorage(const std::uint8_t* record, const StorageBlock& stored,
                    std::uint32_t size)
{
    return stored.inUse && stored.sourceSize == size &&
        (record[4] >> 4) == stored.digestEngine &&
        std::equal(stored.digest.begin(), stored.digest.end(), record + 5);
}

class VbkContext : public std::enable_shared_from_this<VbkContext> {
public:
    explicit VbkContext(fs::ByteStorePtr source) : source_(std::move(source)) {}

    bool parse(QString* error)
    {
        if (!source_ || source_->capacity() < std::int64_t(2 * kPageSize))
            return fail(error, QStringLiteral("VBK file is truncated"));
        std::uint8_t header[0x110];
        if (!readExact(*source_, 0, header, sizeof(header)) || !plausibleHeader(header, sizeof(header)))
            return fail(error, QStringLiteral("Invalid or unsupported VBK storage header"));
        version_ = le32(header);
        slotFormat_ = le32(header + 0x107);
        blockSize_ = le32(header + 0x10B);
        const std::uint64_t storageEof = std::uint64_t(source_->capacity());

        const std::uint32_t maxBanksAllowed = slotFormat_ == 0 ? 0xF8U : 0x7F00U;
        std::uint64_t slotOffset = kPageSize;
        std::vector<Slot> snapshotSlots;
        for (unsigned i = 0; i < 2; ++i) {
            Slot slot;
            if (!readSlot(slotOffset, maxBanksAllowed, storageEof, &slot, error)) return false;
            snapshotSlots.push_back(slot);
            slotOffset = slot.end;
        }
        const Slot* active = nullptr;
        for (const Slot& slot : snapshotSlots) {
            if (slot.present && (!active || slot.version > active->version)) active = &slot;
        }
        if (!active) return fail(error, QStringLiteral("VBK has no valid snapshot metadata slot"));
        banks_ = active->banks;
        rootPage_ = active->directoryRoot;
        rootCount_ = active->directoryCount;
        if (!readStorageBlocks(active->blockRoot, active->blockCount, error)) return false;
        return true;
    }

    std::uint32_t version() const { return version_; }
    std::uint32_t blockSize() const { return blockSize_; }

    bool readPage(std::uint64_t pageNumber, std::uint8_t* out) const
    {
        const std::uint64_t bankIndex = pageNumber >> 32;
        const std::uint64_t bankPage = pageNumber & 0xFFFFFFFFULL;
        if (bankIndex >= banks_.size() || bankPage >= banks_[std::size_t(bankIndex)].pages) return false;
        const Bank& bank = banks_[std::size_t(bankIndex)];
        return readExact(*source_, bank.offset + kPageSize + bankPage * kPageSize, out,
                         std::size_t(kPageSize));
    }

    bool vectorItem(std::uint64_t root, std::uint64_t count, std::size_t entrySize,
                    std::uint64_t index, std::vector<std::uint8_t>* out, QString* error) const
    {
        if (!out || !entrySize || index >= count || count > kMaxEntries)
            return fail(error, QStringLiteral("Invalid VBK metadata vector bounds"));
        const std::uint64_t entriesPerPage = kPageSize / entrySize;
        if (!entriesPerPage) return fail(error, QStringLiteral("VBK metadata record is too large"));
        const std::uint64_t vectorPageIndex = index / entriesPerPage;
        std::uint64_t dataPage = 0;
        std::uint64_t dataOffset = (index % entriesPerPage) * entrySize;
        if (isVector2()) {
            std::shared_ptr<const std::vector<std::uint8_t> > table;
            if (!metaBlob(root, &table, error)) return false;
            std::uint64_t pageIndex = 0;
            if (!vector2Page(*table, vectorPageIndex, &pageIndex) || pageIndex == UINT64_MAX)
                return fail(error, QStringLiteral("Invalid VBK metadata page index"));
            dataPage = pageIndex;
        } else {
            std::vector<std::uint64_t> pages;
            if (!metaPages(root, &pages, error)) return false;
            if (vectorPageIndex >= pages.size())
                return fail(error, QStringLiteral("VBK metadata vector is truncated"));
            dataPage = pages[std::size_t(vectorPageIndex)];
            dataOffset += 8;
        }
        std::uint8_t page[4096];
        if (!readPage(dataPage, page) || dataOffset + entrySize > kPageSize)
            return fail(error, QStringLiteral("Cannot read VBK metadata vector page"));
        out->assign(page + dataOffset, page + dataOffset + entrySize);
        return true;
    }

    bool readDirectory(std::uint64_t rootPage, std::uint64_t count, const QStringList& parent,
                       QVector<ResourceEntry>* resources, std::set<std::uint64_t>* seen,
                       int depth, QString* error, std::set<QString>* directories) const
    {
        if (!resources || !seen || depth > 128 || count > kMaxEntries ||
            resources->size() > int(kMaxEntries - count))
            return fail(error, QStringLiteral("VBK directory exceeds safe limits"));
        if (seen->count(rootPage))
            return fail(error, QStringLiteral("VBK directory metadata contains a cycle"));
        seen->insert(rootPage);
        if (directories) directories->insert(parent.join(QLatin1Char('/')));
        for (std::uint64_t i = 0; i < count; ++i) {
            std::vector<std::uint8_t> raw;
            if (!vectorItem(rootPage, count, 0xC0, i, &raw, error)) return false;
            const std::uint32_t type = le32(raw.data());
            const std::uint32_t nameLength = le32(raw.data() + 4);
            if (!nameLength || nameLength > 128)
                return fail(error, QStringLiteral("Invalid VBK directory item name"));
            const QString name = QString::fromUtf8(reinterpret_cast<const char*>(raw.data() + 8),
                                                   int(nameLength));
            if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..") ||
                name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
                name.contains(QChar(0)))
                return fail(error, QStringLiteral("Unsafe VBK directory item name"));
            if (type == 1) {
                const std::uint64_t childRoot = le64(raw.data() + 0x94);
                const std::uint32_t childCount = le32(raw.data() + 0x9C);
                QStringList childPath = parent;
                childPath.append(name);
                if (!readDirectory(childRoot, childCount, childPath, resources,
                                    seen, depth + 1, error, directories)) return false;
            } else if (type == 3) {
                const std::uint64_t fibRoot = le64(raw.data() + 0x98);
                const std::uint64_t fibCount = le64(raw.data() + 0xA0);
                const std::uint64_t fileSize = le64(raw.data() + 0xA8);
                std::shared_ptr<VbkFileStore> content = fileStore(fibRoot, fibCount, fileSize, error);
                if (!content) return false;
                ResourceEntry entry;
                entry.type = QStringLiteral("VEEAM_VBK_FILE");
                entry.name = name;
                entry.dataSize = fileSize;
                entry.hierarchyPath = parent;
                entry.isEmbeddedFile = true;
                entry.content = content;
                resources->push_back(std::move(entry));
            } else if (type == 4 || type == 5) {
                const std::uint64_t incrementRoot = le64(raw.data() + 0x98);
                const std::uint64_t incrementCount = le64(raw.data() + 0xA0);
                const std::uint64_t fileSize = le64(raw.data() + 0xA8);
                std::shared_ptr<VbkFileStore> content = incrementFileStore(
                    incrementRoot, incrementCount, fileSize, error);
                if (!content) return false;
                ResourceEntry entry;
                entry.type = type == 4
                    ? QStringLiteral("VEEAM_VBK_PATCH_FILE")
                    : QStringLiteral("VEEAM_VBK_INCREMENT_FILE");
                entry.name = name;
                entry.dataSize = fileSize;
                entry.hierarchyPath = parent;
                entry.isEmbeddedFile = true;
                entry.content = content;
                resources->push_back(std::move(entry));
            } else if (type == 2) {
                return fail(error, QStringLiteral("VBK external file references are not supported"));
            } else {
                return fail(error, QStringLiteral("Unknown VBK directory record type"));
            }
        }
        seen->erase(rootPage);
        return true;
    }

    class VbkFileStore final : public fs::IByteStore {
    public:
        VbkFileStore(std::shared_ptr<const VbkContext> context, std::uint64_t size,
                     std::vector<FibBlock> blocks)
            : context_(std::move(context)), size_(size), blocks_(std::move(blocks)),
              incremental_(false) {}

        VbkFileStore(std::shared_ptr<const VbkContext> context, std::uint64_t size,
                     std::map<std::uint64_t, FibBlock> incrementalBlocks)
            : context_(std::move(context)), size_(size),
              incrementalBlocks_(std::move(incrementalBlocks)), incremental_(true) {}

        std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
        bool validate() const override { return context_ && size_ <= std::uint64_t(std::numeric_limits<std::int64_t>::max()); }
        int read(std::int64_t position, std::uint8_t* dst, int count) const override
        {
            if (!dst || position < 0 || count <= 0 || std::uint64_t(position) >= size_) return 0;
            const std::uint64_t available = size_ - std::uint64_t(position);
            const std::size_t wanted = std::size_t(std::min<std::uint64_t>(available, std::uint64_t(count)));
            std::size_t done = 0;
            while (done < wanted) {
                const std::uint64_t at = std::uint64_t(position) + done;
                const std::uint64_t blockIndex = at / context_->blockSize_;
                const std::size_t inBlock = std::size_t(at % context_->blockSize_);
                const std::size_t amount = std::min<std::size_t>(wanted - done,
                    std::size_t(context_->blockSize_) - inBlock);
                FibBlock fib;
                if (!blockAt(blockIndex, &fib)) return int(done);
                if (fib.type == 1) {
                    std::fill(dst + done, dst + done + amount, 0);
                } else if (fib.type == 0 && fib.id < context_->storageBlocks_.size()) {
                    const auto decoded = context_->decodedBlock(fib.id);
                    if (!decoded || inBlock > decoded->size() || amount > decoded->size() - inBlock)
                        return int(done);
                    std::copy(decoded->begin() + std::ptrdiff_t(inBlock),
                              decoded->begin() + std::ptrdiff_t(inBlock + amount), dst + done);
                } else {
                    return int(done);
                }
                done += amount;
            }
            return int(done);
        }

        bool incremental() const { return incremental_; }
        const std::shared_ptr<const VbkContext>& context() const { return context_; }
        const std::map<std::uint64_t, FibBlock>& incrementalBlocks() const
        {
            return incrementalBlocks_;
        }
        bool blockAt(std::uint64_t index, FibBlock* block) const
        {
            if (!block) return false;
            if (incremental_) {
                const auto found = incrementalBlocks_.find(index);
                if (found == incrementalBlocks_.end()) return false;
                *block = found->second;
                return true;
            }
            if (index >= blocks_.size()) return false;
            *block = blocks_[std::size_t(index)];
            return true;
        }

    private:
        std::shared_ptr<const VbkContext> context_;
        std::uint64_t size_;
        std::vector<FibBlock> blocks_;
        std::map<std::uint64_t, FibBlock> incrementalBlocks_;
        bool incremental_;
    };

    class VbkOverlayFileStore final : public fs::IByteStore {
    public:
        VbkOverlayFileStore(fs::ByteStorePtr base, std::shared_ptr<VbkFileStore> patch,
                            std::uint64_t size)
            : base_(std::move(base)), patch_(std::move(patch)), size_(size) {}

        std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
        bool validate() const override
        {
            if (!patch_ || !patch_->validate() ||
                size_ > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
                return false;
            if (base_ && (!base_->validate() || base_->capacity() < 0)) return false;

            const std::uint64_t blockSize = patch_->context()->blockSize_;
            if (!blockSize) return false;
            const std::uint64_t baseSize = base_ ? std::uint64_t(base_->capacity()) : 0;
            std::uint64_t coveredThrough = std::min(baseSize, size_);
            const std::uint64_t totalBlocks = size_ / blockSize +
                (size_ % blockSize != 0 ? 1 : 0);
            for (const auto& changed : patch_->incrementalBlocks()) {
                const std::uint64_t index = changed.first;
                if (index >= totalBlocks) return false;
                const std::uint64_t offset = index * blockSize;
                if (offset > coveredThrough) return false;
                coveredThrough = std::max(coveredThrough,
                    std::min(size_, offset + changed.second.size));
            }
            return coveredThrough == size_ || (base_ && baseSize >= size_);
        }
        int read(std::int64_t position, std::uint8_t* dst, int count) const override
        {
            if (!dst || position < 0 || count <= 0 || std::uint64_t(position) >= size_) return 0;
            const std::uint64_t available = size_ - std::uint64_t(position);
            const std::size_t wanted = std::size_t(std::min<std::uint64_t>(
                available, std::uint64_t(count)));
            std::size_t done = 0;
            const std::uint64_t blockSize = patch_->context()->blockSize_;
            while (done < wanted) {
                const std::uint64_t at = std::uint64_t(position) + done;
                const std::uint64_t blockIndex = at / blockSize;
                const std::size_t inBlock = std::size_t(at % blockSize);
                const std::size_t amount = std::min<std::size_t>(wanted - done,
                    std::size_t(blockSize) - inBlock);
                FibBlock changed;
                if (patch_->blockAt(blockIndex, &changed)) {
                    const int n = patch_->read(static_cast<std::int64_t>(at), dst + done,
                                               static_cast<int>(amount));
                    if (n != int(amount)) return int(done) + std::max(0, n);
                } else if (base_ && at < std::uint64_t(base_->capacity())) {
                    const int n = base_->read(static_cast<std::int64_t>(at), dst + done,
                                              static_cast<int>(amount));
                    if (n <= 0) return int(done);
                    if (n < int(amount)) return int(done) + n;
                } else {
                    return int(done);
                }
                done += amount;
            }
            return int(done);
        }

    private:
        fs::ByteStorePtr base_;
        std::shared_ptr<VbkFileStore> patch_;
        std::uint64_t size_;
    };

private:
    struct Slot {
        bool present = false;
        std::uint64_t end = 0;
        std::uint64_t version = 0;
        std::uint64_t directoryRoot = 0;
        std::uint64_t directoryCount = 0;
        std::uint64_t blockRoot = 0;
        std::uint64_t blockCount = 0;
        std::vector<Bank> banks;
    };

    bool fail(QString* error, const QString& message) const
    {
        if (error) *error = message;
        return false;
    }

    bool isVector2() const { return version_ >= 12 && version_ != 0x10008; }

    bool readSlot(std::uint64_t offset, std::uint32_t maxBanksAllowed,
                  std::uint64_t storageEof, Slot* out, QString* error) const
    {
        std::uint8_t fixed[124];
        if (!out || !readExact(*source_, offset, fixed, sizeof(fixed)))
            return fail(error, QStringLiteral("VBK snapshot slot is truncated"));
        const std::uint32_t expectedCrc = le32(fixed);
        const bool present = le32(fixed + 4) != 0;
        const std::uint32_t descriptorBanks = present ? le32(fixed + 24) : 0;
        const std::uint32_t maxBanks = present ? le32(fixed + 116) : maxBanksAllowed;
        const std::uint32_t storedBanks = present ? le32(fixed + 120) : 0;
        if (maxBanks > maxBanksAllowed || storedBanks > maxBanks ||
            descriptorBanks != storedBanks)
            return fail(error, QStringLiteral("VBK snapshot slot has invalid bank counts"));
        std::uint64_t used = 124ULL + std::uint64_t(maxBanks) * 16ULL;
        const std::uint64_t slotSize = (used + kPageSize - 1) & ~(kPageSize - 1);
        if (offset > storageEof || slotSize > storageEof - offset)
            return fail(error, QStringLiteral("VBK snapshot slot exceeds the file"));
        out->present = present;
        out->end = offset + slotSize;
        if (!present) return true;

        std::vector<std::uint8_t> crcBytes(std::size_t(used - 4));
        if (!readExact(*source_, offset + 4, crcBytes.data(), crcBytes.size()))
            return fail(error, QStringLiteral("Cannot read VBK snapshot slot checksum"));
        if (slotFormat_ > 5 && crc32c(crcBytes.data(), crcBytes.size()) != expectedCrc)
            return fail(error, QStringLiteral("VBK snapshot slot CRC32C mismatch"));
        if (slotFormat_ <= 5 && compression::crc32(crcBytes.data(), crcBytes.size()) != expectedCrc)
            return fail(error, QStringLiteral("VBK snapshot slot CRC32 mismatch"));

        out->version = le64(fixed + 8);
        const std::uint64_t declaredEof = le64(fixed + 16);
        if (declaredEof < offset + kPageSize || declaredEof > storageEof)
            return fail(error, QStringLiteral("VBK snapshot length exceeds the file"));
        out->directoryRoot = le64(fixed + 28);
        out->directoryCount = le64(fixed + 36);
        out->blockRoot = le64(fixed + 44);
        out->blockCount = le64(fixed + 52);
        if (out->directoryCount > kMaxEntries || out->blockCount > kMaxEntries)
            return fail(error, QStringLiteral("VBK metadata count exceeds safe limits"));

        const std::uint64_t bankStart = offset + 124;
        for (std::uint32_t i = 0; i < storedBanks; ++i) {
            std::uint8_t desc[16];
            if (!readExact(*source_, bankStart + std::uint64_t(i) * 16, desc, sizeof(desc)))
                return fail(error, QStringLiteral("VBK bank descriptor is truncated"));
            Bank bank;
            bank.offset = le64(desc + 4);
            bank.size = le32(desc + 12);
            if (bank.offset > storageEof || bank.size < kPageSize || bank.size > storageEof - bank.offset)
                return fail(error, QStringLiteral("VBK bank lies outside the file"));
            std::uint8_t bankHeader[4];
            if (!readExact(*source_, bank.offset, bankHeader, sizeof(bankHeader)))
                return fail(error, QStringLiteral("VBK bank header is truncated"));
            if ((version_ == 7 || version_ == 0x10008) &&
                (le16(bankHeader + 2) & kBankFlagEncrypted))
                return fail(error, QStringLiteral("Encrypted VBK banks are not supported"));
            bank.pages = le16(bankHeader);
            if (!bank.pages || std::uint64_t(bank.pages) * kPageSize > bank.size - kPageSize)
                return fail(error, QStringLiteral("VBK bank page count is invalid"));
            out->banks.push_back(bank);
        }
        if (out->banks.size() != storedBanks)
            return fail(error, QStringLiteral("VBK snapshot bank list is incomplete"));
        return true;
    }

    bool metaPages(std::uint64_t root, std::vector<std::uint64_t>* pages,
                   QString* error) const
    {
        if (!pages) return fail(error, QStringLiteral("Invalid VBK metadata page list"));
        {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            const auto cached = metadataPages_.find(root);
            if (cached != metadataPages_.end()) {
                *pages = cached->second;
                return true;
            }
        }
        pages->clear();
        std::set<std::uint64_t> seen;
        std::uint64_t pageNumber = root;
        while (true) {
            if (pageNumber == UINT64_MAX) {
                std::lock_guard<std::mutex> lock(metadataMutex_);
                const std::uint64_t bytes = std::uint64_t(pages->size()) * sizeof(std::uint64_t);
                if (bytes <= kMaxMetadataBlobBytes - metadataPageCacheBytes_) {
                    const auto inserted = metadataPages_.emplace(root, *pages);
                    if (inserted.second) metadataPageCacheBytes_ += bytes;
                }
                return true;
            }
            if (pages->size() >= kMaxPages ||
                (pages->size() + 1) * kPageSize > kMaxMetadataBlobBytes ||
                !seen.insert(pageNumber).second)
                return fail(error, QStringLiteral("VBK metadata page chain is cyclic or too long"));
            std::uint8_t page[4096];
            if (!readPage(pageNumber, page))
                return fail(error, QStringLiteral("VBK metadata page is outside its bank"));
            pages->push_back(pageNumber);
            pageNumber = std::uint64_t(sle64(page));
        }
    }

    bool metaBlob(std::uint64_t root,
                  std::shared_ptr<const std::vector<std::uint8_t> >* data,
                  QString* error) const
    {
        if (!data) return fail(error, QStringLiteral("Invalid VBK metadata blob"));
        {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            const auto cached = metadataBlobs_.find(root);
            if (cached != metadataBlobs_.end()) {
                *data = cached->second;
                return true;
            }
        }
        std::vector<std::uint64_t> pages;
        if (!metaPages(root, &pages, error)) return false;
        if (pages.size() > kMaxMetadataBlobBytes / kPageSize ||
            pages.size() > std::numeric_limits<std::size_t>::max() / kPageSize)
            return fail(error, QStringLiteral("VBK metadata blob is too large"));
        std::shared_ptr<std::vector<std::uint8_t> > blob(new std::vector<std::uint8_t>());
        blob->reserve(pages.size() * std::size_t(kPageSize));
        for (std::uint64_t pageNumber : pages) {
            std::uint8_t page[4096];
            if (!readPage(pageNumber, page))
                return fail(error, QStringLiteral("Cannot read VBK metadata blob page"));
            blob->insert(blob->end(), page, page + sizeof(page));
        }
        if (blob->size() <= kMaxMetadataBlobBytes) {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            if (blob->size() <= kMaxMetadataBlobBytes - metadataBlobCacheBytes_) {
                const auto inserted = metadataBlobs_.emplace(root, blob);
                if (inserted.second) metadataBlobCacheBytes_ += blob->size();
                *data = inserted.first->second;
            } else {
                *data = blob;
            }
        } else {
            *data = blob;
        }
        return true;
    }

    bool vector2Page(const std::vector<std::uint8_t>& table, std::uint64_t index,
                     std::uint64_t* page) const
    {
        if (!page || index > kMaxPages || table.size() < 24) return false;
        const std::size_t count = table.size() / 8;
        std::uint64_t tableIndex = 0;
        if (index < 510) {
            tableIndex = index + 2;
        } else {
            index -= 510;
            std::uint64_t node = 1;
            for (;;) {
                const std::uint64_t mod = node % 3;
                const std::uint64_t capacity = mod == 1 ? 508 : 511;
                if (index < capacity) {
                    tableIndex = node * 512 + (512 - capacity) + index;
                    break;
                }
                index -= capacity;
                if (++node > kMaxPages) return false;
            }
        }
        if (tableIndex >= count) return false;
        const std::int64_t value = sle64(table.data() + tableIndex * 8);
        if (value < 0) return false;
        *page = std::uint64_t(value);
        return true;
    }

    bool readStorageBlocks(std::uint64_t root, std::uint64_t count, QString* error)
    {
        if (count > kMaxEntries) return fail(error, QStringLiteral("VBK block store is too large"));
        const std::size_t entrySize = version_ == 7 || version_ == 0x10008 || version_ >= 9 ? 60 : 44;
        storageBlocks_.reserve(std::size_t(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            std::vector<std::uint8_t> raw;
            if (!vectorItem(root, count, entrySize, i, &raw, error)) return false;
            StorageBlock block;
            block.inUse = le32(raw.data() + 1) != 0;
            block.offset = le64(raw.data() + 5);
            block.allocatedSize = le32(raw.data() + 13);
            std::copy(raw.begin() + 18, raw.begin() + 34, block.digest.begin());
            block.compression = raw[34];
            block.digestEngine = raw[35];
            block.compressedSize = le32(raw.data() + 36);
            block.sourceSize = le32(raw.data() + 40);
            if (entrySize == 60)
                block.encrypted = std::any_of(raw.begin() + 44, raw.end(),
                    [](std::uint8_t value) { return value != 0; });
            if (block.inUse && (!block.sourceSize || block.sourceSize > blockSize_ ||
                !block.compressedSize || block.compressedSize > block.allocatedSize ||
                block.offset > std::uint64_t(source_->capacity()) ||
                block.compressedSize > std::uint64_t(source_->capacity()) - block.offset))
                return fail(error, QStringLiteral("VBK storage block has an invalid range"));
            storageBlocks_.push_back(block);
        }
        return true;
    }

    std::shared_ptr<VbkFileStore> fileStore(std::uint64_t root, std::uint64_t count,
                                             std::uint64_t size, QString* error) const
    {
        if (count > kMaxEntries || size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) {
            fail(error, QStringLiteral("VBK file stream exceeds safe limits"));
            return nullptr;
        }
        std::vector<FibBlock> blocks;
        blocks.reserve(std::size_t(count));
        const std::uint64_t tableCount = (count + kFibBlocksPerTable - 1) / kFibBlocksPerTable;
        for (std::uint64_t tableIndex = 0; tableIndex < tableCount; ++tableIndex) {
            std::vector<std::uint8_t> tableRaw;
            if (!vectorItem(root, tableCount, 24, tableIndex, &tableRaw, error)) return nullptr;
            const std::uint64_t tableRoot = le64(tableRaw.data());
            const std::uint64_t tableEntries = le64(tableRaw.data() + 16);
            const std::uint64_t expected = std::min<std::uint64_t>(kFibBlocksPerTable,
                                                                   count - tableIndex * kFibBlocksPerTable);
            if (tableRoot == UINT64_MAX) {
                FibBlock zeroBlock;
                zeroBlock.size = blockSize_;
                zeroBlock.type = 1;
                for (std::uint64_t i = 0; i < expected; ++i)
                    blocks.push_back(zeroBlock);
                continue;
            }
            if (tableEntries < expected || tableEntries > kMaxEntries) {
                fail(error, QStringLiteral("Invalid VBK file block table size"));
                return nullptr;
            }
            const std::size_t descSize = 46;
            for (std::uint64_t i = 0; i < expected; ++i) {
                std::vector<std::uint8_t> raw;
                if (!vectorItem(tableRoot, tableEntries, descSize, i, &raw, error)) return nullptr;
                FibBlock block;
                block.size = le32(raw.data());
                block.type = raw[4] & 0x0F;
                block.id = le64(raw.data() + 21);
                if (!block.size || block.size > blockSize_) {
                    fail(error, QStringLiteral("Invalid VBK file block descriptor"));
                    return nullptr;
                }
                if (block.type == 0 && (block.id >= storageBlocks_.size() ||
                    !matchesStorage(raw.data(), storageBlocks_[std::size_t(block.id)], block.size))) {
                    fail(error, QStringLiteral("VBK file block does not match its storage block"));
                    return nullptr;
                }
                if (block.type != 0 && block.type != 1) {
                    fail(error, QStringLiteral("VBK file block location type is not supported"));
                    return nullptr;
                }
                blocks.push_back(block);
            }
        }
        const std::uint64_t expectedBlocks = (size + blockSize_ - 1) / blockSize_;
        if (expectedBlocks > blocks.size()) {
            fail(error, QStringLiteral("VBK file block map does not cover its declared size"));
            return nullptr;
        }
        blocks.resize(std::size_t(expectedBlocks));
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            const std::uint64_t offset = std::uint64_t(i) * blockSize_;
            const std::uint64_t expected = std::min<std::uint64_t>(blockSize_, size - offset);
            if (blocks[i].size != expected) {
                fail(error, QStringLiteral("VBK file block size does not match its position"));
                return nullptr;
            }
        }
        return std::make_shared<VbkFileStore>(shared_from_this(), size, std::move(blocks));
    }

    std::shared_ptr<VbkFileStore> incrementFileStore(std::uint64_t root, std::uint64_t count,
                                                      std::uint64_t size, QString* error) const
    {
        if (count > kMaxEntries || size > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
            blockSize_ != kIncrementBlockSize) {
            fail(error, QStringLiteral("Unsupported VBK incremental file geometry"));
            return nullptr;
        }
        const std::uint64_t totalBlocks = size / kIncrementBlockSize +
            (size % kIncrementBlockSize != 0 ? 1 : 0);
        if (count > totalBlocks) {
            fail(error, QStringLiteral("VBK incremental map exceeds its file size"));
            return nullptr;
        }

        if (!count)
            return std::make_shared<VbkFileStore>(shared_from_this(), size,
                                                   std::map<std::uint64_t, FibBlock>());

        std::uint64_t previousIndex = 0;
        bool havePrevious = false;
        std::map<std::uint64_t, FibBlock> blocks;
        for (std::uint64_t recordIndex = 0; recordIndex < count; ++recordIndex) {
                std::vector<std::uint8_t> record;
                if (!vectorItem(root, count, kIncrementRecordSize, recordIndex, &record, error))
                    return nullptr;
                const std::uint8_t* raw = record.data();
                const std::uint32_t rawSize = le32(raw);
                const std::uint8_t kind = raw[4] & 0x0F;
                const std::uint64_t blockId = le64(raw + 0x15);
                const std::uint64_t blockIndex = le64(raw + 0x1D);
                if (blockIndex >= totalBlocks ||
                    (havePrevious && blockIndex <= previousIndex)) {
                    fail(error, QStringLiteral("Invalid VBK incremental block position"));
                    return nullptr;
                }
                const std::uint64_t expectedSize = std::min<std::uint64_t>(
                    kIncrementBlockSize, size - blockIndex * kIncrementBlockSize);
                if (rawSize != expectedSize) {
                    fail(error, QStringLiteral("Invalid VBK incremental block size"));
                    return nullptr;
                }
                FibBlock block;
                block.size = rawSize;
                block.type = kind;
                block.id = blockId;
                if (kind == 0) {
                    if (blockId >= storageBlocks_.size()) {
                        fail(error, QStringLiteral("VBK incremental block references unknown data"));
                        return nullptr;
                    }
                    const StorageBlock& stored = storageBlocks_[std::size_t(blockId)];
                    if (!matchesStorage(raw, stored, rawSize)) {
                        fail(error, QStringLiteral("VBK incremental block descriptor mismatch"));
                        return nullptr;
                    }
                } else if (kind != 1) {
                    fail(error, QStringLiteral("Unsupported VBK incremental block reference"));
                    return nullptr;
                }
                blocks[blockIndex] = block;
                previousIndex = blockIndex;
                havePrevious = true;
        }
        return std::make_shared<VbkFileStore>(shared_from_this(), size, std::move(blocks));
    }

    bool decodeStorageBlock(const StorageBlock& block, std::vector<std::uint8_t>* out) const
    {
        if (!out || !block.inUse || block.encrypted || block.compressedSize > 64U * 1024U * 1024U ||
            block.sourceSize > 64U * 1024U * 1024U) return false;
        std::vector<std::uint8_t> bytes(block.compressedSize);
        if (!readExact(*source_, block.offset, bytes.data(), bytes.size())) return false;
        if (block.compression == 0 || block.compression == 255) {
            if (bytes.size() != block.sourceSize) return false;
            *out = std::move(bytes);
        } else if (block.compression == 7) {
            if (bytes.size() < 12 || le32(bytes.data()) != kLz4BlockMagic ||
                le32(bytes.data() + 8) != block.sourceSize ||
                !decompressLz4Block(bytes.data() + 12, bytes.size() - 12,
                                    out, block.sourceSize) ||
                crc32c(out->data(), out->size()) != le32(bytes.data() + 4)) return false;
        } else {
            const bool framed = bytes.size() >= 16 && le64(bytes.data()) == block.sourceSize &&
                le64(bytes.data() + 8) == bytes.size() - 16;
            const bool rle = block.compression == 1 ||
                (block.compression == 2 && !framed && bytes.size() >= 4 &&
                 le32(bytes.data()) == block.sourceSize);
            const bool rawZstd = (block.compression == 5 || block.compression == 8 ||
                block.compression == 9) && bytes.size() >= 4 && le32(bytes.data()) == 0xFD2FB528U;
            if (!rle && !framed && !rawZstd) return false;
            const std::size_t skip = framed ? 16 : 0;
            const std::uint8_t* payload = bytes.data() + skip;
            const std::size_t length = bytes.size() - skip;
            if (rle) {
                if (length < 4 || le32(payload) != block.sourceSize) return false;
                out->clear();
                for (std::size_t i = 4; i < length;) {
                    const std::uint8_t value = payload[i++];
                    std::size_t run = 1;
                    if (i < length && payload[i] == value) {
                        if (length - i < 2 || payload[i + 1] < 2) return false;
                        run = payload[i + 1];
                        i += 2;
                    }
                    if (run > block.sourceSize - out->size()) return false;
                    out->insert(out->end(), run, value);
                }
                if (out->size() != block.sourceSize) return false;
            } else if (block.compression == 2 || block.compression == 3) {
                if (!compression::inflateZlibExact(payload, length, block.sourceSize, out)) return false;
            } else if (block.compression == 4) {
                if (!decompressLz4Block(payload, length, out, block.sourceSize)) return false;
            } else if (block.compression == 5 || block.compression == 8 || block.compression == 9) {
                out->resize(block.sourceSize);
                const std::size_t decoded = ZSTD_decompress(out->data(), out->size(), payload, length);
                if (ZSTD_isError(decoded) || decoded != block.sourceSize) return false;
            } else return false;
        }
        if (block.digestEngine > 1) return false;
        if (std::all_of(block.digest.begin(), block.digest.end(),
                        [](std::uint8_t value) { return value == 0; })) return true;
        if (block.digestEngine == 1) {
            const auto actual = blake3_128(out->data(), out->size());
            if (actual != block.digest) return false;
        } else if (block.digestEngine == 0) {
            const QByteArray actual = QCryptographicHash::hash(
                QByteArray(reinterpret_cast<const char*>(out->data()), int(out->size())),
                QCryptographicHash::Md5);
            if (actual.size() != int(block.digest.size()) ||
                !std::equal(block.digest.begin(), block.digest.end(),
                            reinterpret_cast<const std::uint8_t*>(actual.constData())))
                return false;
        } else return false;
        return true;
    }

    std::shared_ptr<const std::vector<std::uint8_t> > decodedBlock(std::uint64_t id) const
    {
        typedef std::shared_ptr<const std::vector<std::uint8_t> > Data;
        if (id >= storageBlocks_.size()) return Data();
        {
            std::lock_guard<std::mutex> lock(blockCacheMutex_);
            const auto found = blockCache_.find(id);
            if (found != blockCache_.end()) {
                blockCacheOrder_.splice(blockCacheOrder_.begin(), blockCacheOrder_, found->second.second);
                return found->second.first;
            }
        }
        auto decoded = std::make_shared<std::vector<std::uint8_t> >();
        if (!decodeStorageBlock(storageBlocks_[std::size_t(id)], decoded.get())) return Data();
        const std::uint64_t limit = 32ULL * 1024 * 1024;
        if (decoded->size() > limit) return decoded;
        std::lock_guard<std::mutex> lock(blockCacheMutex_);
        const auto found = blockCache_.find(id);
        if (found != blockCache_.end()) return found->second.first;
        while (!blockCacheOrder_.empty() && blockCacheBytes_ + decoded->size() > limit) {
            const auto old = blockCache_.find(blockCacheOrder_.back());
            blockCacheBytes_ -= old->second.first->size();
            blockCache_.erase(old);
            blockCacheOrder_.pop_back();
        }
        blockCacheOrder_.push_front(id);
        blockCache_[id] = std::make_pair(decoded, blockCacheOrder_.begin());
        blockCacheBytes_ += decoded->size();
        return decoded;
    }

    fs::ByteStorePtr source_;
    std::uint32_t version_ = 0;
    std::uint32_t slotFormat_ = 0;
    std::uint32_t blockSize_ = 0;
    std::vector<Bank> banks_;
    std::vector<StorageBlock> storageBlocks_;
    std::uint64_t rootPage_ = 0;
    std::uint64_t rootCount_ = 0;
    mutable std::mutex metadataMutex_;
    mutable std::map<std::uint64_t, std::vector<std::uint64_t> > metadataPages_;
    mutable std::map<std::uint64_t,
                      std::shared_ptr<const std::vector<std::uint8_t> > > metadataBlobs_;
    mutable std::uint64_t metadataPageCacheBytes_ = 0;
    mutable std::uint64_t metadataBlobCacheBytes_ = 0;
    mutable std::mutex blockCacheMutex_;
    mutable std::list<std::uint64_t> blockCacheOrder_;
    mutable std::map<std::uint64_t, std::pair<
        std::shared_ptr<const std::vector<std::uint8_t> >, std::list<std::uint64_t>::iterator> > blockCache_;
    mutable std::uint64_t blockCacheBytes_ = 0;

public:
    bool enumerate(QVector<ResourceEntry>* resources, QString* error,
                   std::set<QString>* directories = nullptr) const
    {
        std::set<std::uint64_t> seen;
        return readDirectory(rootPage_, rootCount_, QStringList(), resources, &seen, 0, error,
                             directories);
    }

    static bool header(const QByteArray& data)
    {
        return plausibleHeader(reinterpret_cast<const std::uint8_t*>(data.constData()),
                               std::size_t(data.size()));
    }
};

} // namespace

bool VbkModule::hasHeader(const QByteArray& data)
{
    return VbkContext::header(data);
}

ModulePtr VbkModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr VbkModule::open(const fs::ByteStorePtr& file, const QString& sourceName)
{
    auto module = peare::makeUnique<VbkModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::VEEAM_VBK;
    module->info_.description = QStringLiteral("Veeam full backup (VBK)");
    if (!file || !file->validate()) {
        module->info_.error = QStringLiteral("Cannot open VBK source");
        return ModulePtr(module.release());
    }
    std::shared_ptr<VbkContext> context = std::make_shared<VbkContext>(file);
    if (!context->parse(&module->info_.error)) {
        return ModulePtr(module.release());
    }
    if (!context->enumerate(&module->resources_, &module->info_.error)) {
        module->resources_.clear();
    } else {
        for (const ResourceEntry& entry : module->resources_) {
            if (entry.type == QStringLiteral("VEEAM_VBK_INCREMENT_FILE") ||
                entry.type == QStringLiteral("VEEAM_VBK_PATCH_FILE")) {
                module->resources_.clear();
                module->info_.error = QStringLiteral("Veeam incremental storage requires its parent chain");
                break;
            }
        }
    }
    return ModulePtr(module.release());
}

ModulePtr VbkModule::openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
                               const QString& sourceName, std::uint64_t restorePoint)
{
    auto module = peare::makeUnique<VbkModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::VEEAM_VBK;
    module->info_.description = QStringLiteral("Veeam backup chain");
    std::vector<std::pair<fs::ByteStorePtr, QString> > manifestOrdered;
    std::vector<std::pair<fs::ByteStorePtr, QString> > storageParts;
    std::vector<int> manifestTypes;
    std::vector<std::uint64_t> manifestNumbers;
    const std::vector<std::pair<fs::ByteStorePtr, QString> >* chainParts = &parts;
    int manifestIndex = -1;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (QFileInfo(parts[i].second).suffix().compare(
                QStringLiteral("vbm"), Qt::CaseInsensitive) == 0) {
            if (manifestIndex >= 0) {
                module->info_.error = QStringLiteral("A Veeam chain can contain only one VBM manifest");
                return ModulePtr(module.release());
            }
            manifestIndex = int(i);
        }
    }
    if (manifestIndex >= 0) {
        for (std::size_t i = 0; i < parts.size(); ++i)
            if (int(i) != manifestIndex) storageParts.push_back(parts[i]);
        if (storageParts.empty() ||
            !orderFromVbm(parts[std::size_t(manifestIndex)].first, storageParts, restorePoint,
                          &manifestOrdered, &manifestTypes, &manifestNumbers,
                          &module->info_.error))
            return ModulePtr(module.release());
        std::size_t chainStart = manifestTypes.size();
        const std::size_t latest = manifestTypes.size() - 1;
        if (manifestTypes[latest] == 1) {
            for (std::size_t i = latest + 1; i > 0; --i) {
                if (manifestTypes[i - 1] == 0) {
                    chainStart = i - 1;
                    break;
                }
            }
            if (chainStart == manifestTypes.size()) {
                module->info_.error = QStringLiteral("Veeam forward chain has no full restore point");
                return ModulePtr(module.release());
            }
            for (std::size_t i = chainStart + 1; i < manifestTypes.size(); ++i) {
                if (manifestTypes[i] != 1) {
                    module->info_.error = QStringLiteral("Veeam forward chain contains a non-forward restore point");
                    return ModulePtr(module.release());
                }
            }
        } else if (manifestTypes[latest] == 0) {
            chainStart = latest;
            std::size_t reverseStart = latest;
            while (reverseStart > 0 && manifestTypes[reverseStart - 1] == 1 &&
                   QFileInfo(manifestOrdered[reverseStart - 1].second).suffix().compare(
                       QStringLiteral("vrb"), Qt::CaseInsensitive) == 0)
                --reverseStart;
            if (reverseStart < latest) {
                chainStart = reverseStart;
            }
        } else {
            module->info_.error = QStringLiteral("Veeam manifest ends with an unanchored reverse increment");
            return ModulePtr(module.release());
        }
        std::size_t chainEnd = manifestTypes.size();
        if (restorePoint) {
            const auto selected = std::find(manifestNumbers.begin(), manifestNumbers.end(), restorePoint);
            if (selected == manifestNumbers.end() || std::size_t(selected - manifestNumbers.begin()) < chainStart) {
                module->info_.error = QStringLiteral("Requested Veeam restore point is not in the selected chain");
                return ModulePtr(module.release());
            }
            const std::size_t index = std::size_t(selected - manifestNumbers.begin());
            if (manifestTypes[latest] == 0) chainStart = index;
            else chainEnd = index + 1;
        }
        manifestOrdered.erase(manifestOrdered.begin() + std::ptrdiff_t(chainEnd), manifestOrdered.end());
        manifestTypes.erase(manifestTypes.begin() + std::ptrdiff_t(chainEnd), manifestTypes.end());
        manifestOrdered.erase(manifestOrdered.begin(),
                              manifestOrdered.begin() + std::ptrdiff_t(chainStart));
        manifestTypes.erase(manifestTypes.begin(),
                            manifestTypes.begin() + std::ptrdiff_t(chainStart));
        if (manifestOrdered.size() == 1 && manifestTypes[0] == 0)
            return VbkModule::open(manifestOrdered[0].first, manifestOrdered[0].second);
        chainParts = &manifestOrdered;
    } else if (restorePoint) {
        module->info_.error = QStringLiteral("Selecting a Veeam restore point requires a VBM manifest");
        return ModulePtr(module.release());
    }
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& chain = *chainParts;
    if (chain.size() < 2) {
        module->info_.error = QStringLiteral("A Veeam chain needs a full backup and an increment");
        return ModulePtr(module.release());
    }

    struct Layer {
        QVector<ResourceEntry> resources;
        std::set<QString> directories;
        bool isFull = false;
        bool hasRegularFiles = false;
        bool hasIncrement = false;
    };
    std::vector<Layer> layers(chain.size());
    std::uint32_t blockSize = 0;
    std::size_t fullLayers = 0;
    for (std::size_t partIndex = 0; partIndex < chain.size(); ++partIndex) {
        if (!chain[partIndex].first || !chain[partIndex].first->validate()) {
            module->info_.error = QStringLiteral("Cannot read a Veeam chain source");
            return ModulePtr(module.release());
        }
        std::shared_ptr<VbkContext> context = std::make_shared<VbkContext>(chain[partIndex].first);
        if (!context->parse(&module->info_.error)) return ModulePtr(module.release());
        if (partIndex == 0) {
            blockSize = context->blockSize();
        } else if (context->blockSize() != blockSize) {
            module->info_.error = QStringLiteral("Veeam chain block sizes do not match");
            return ModulePtr(module.release());
        }

        Layer& layer = layers[partIndex];
        if (!context->enumerate(&layer.resources, &module->info_.error, &layer.directories))
            return ModulePtr(module.release());
        for (const ResourceEntry& entry : layer.resources) {
            if (entry.type == QStringLiteral("VEEAM_VBK_INCREMENT_FILE") ||
                entry.type == QStringLiteral("VEEAM_VBK_PATCH_FILE"))
                layer.hasIncrement = true;
            else if (entry.type == QStringLiteral("VEEAM_VBK_FILE"))
                layer.hasRegularFiles = true;
            else {
                module->info_.error = QStringLiteral("Unsupported Veeam chain item");
                return ModulePtr(module.release());
            }
        }
        if (!manifestTypes.empty()) {
            const int pointType = manifestTypes[partIndex];
            if (pointType == 0 && layer.hasIncrement) {
                module->info_.error = QStringLiteral("Veeam manifest restore-point type does not match storage records");
                return ModulePtr(module.release());
            }
            layer.isFull = pointType == 0;
        } else {
            EmbeddedPoint embedded;
            if (!readEmbeddedPoint(chain[partIndex].first, &embedded) ||
                embedded.oibType < 0 || embedded.oibType > 2) {
                module->info_.error = QStringLiteral("Cannot identify Veeam chain storage type");
                return ModulePtr(module.release());
            }
            layer.isFull = embedded.oibType == 0;
        }
        if (layer.isFull) ++fullLayers;
    }
    if (fullLayers != 1) {
        module->info_.error = QStringLiteral("Veeam chain must contain exactly one full backup");
        return ModulePtr(module.release());
    }

    const bool forward = layers.front().isFull;
    const bool reverse = layers.back().isFull;
    if (forward == reverse) {
        module->info_.error = QStringLiteral("Veeam chain order is ambiguous or incomplete");
        return ModulePtr(module.release());
    }
    if (manifestTypes.empty() && forward &&
        !validateEmbeddedForwardChain(chain, &module->info_.error))
        return ModulePtr(module.release());
    if (manifestTypes.empty() && reverse &&
        !validateEmbeddedReverseChain(chain, &module->info_.error)) {
        return ModulePtr(module.release());
    }
    if (!manifestTypes.empty()) {
        for (std::size_t i = 0; i < manifestTypes.size(); ++i) {
            const int expected = i == (forward ? 0 : manifestTypes.size() - 1)
                ? 0 : 1;
            if (manifestTypes[i] != expected) {
                module->info_.error = QStringLiteral("Veeam manifest mixes backup methods or has incomplete restore points");
                return ModulePtr(module.release());
            }
            if (i != (forward ? 0 : manifestTypes.size() - 1)) {
                const QString expectedExtension = forward
                    ? QStringLiteral("vib") : QStringLiteral("vrb");
                if (QFileInfo(chain[i].second).suffix().compare(
                        expectedExtension, Qt::CaseInsensitive) != 0) {
                    module->info_.error = QStringLiteral("Veeam manifest restore-point type conflicts with storage extension");
                    return ModulePtr(module.release());
                }
            }
        }
    }

    const std::size_t baseIndex = forward ? 0 : chain.size() - 1;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i == baseIndex) continue;
        if (manifestTypes.empty() && !layers[i].hasIncrement) {
            module->info_.error = QStringLiteral("Every Veeam incremental layer must contain changed blocks");
            return ModulePtr(module.release());
        }
    }

    std::map<QString, ResourceEntry> files;
    for (ResourceEntry& entry : layers[baseIndex].resources) {
        if (entry.type != QStringLiteral("VEEAM_VBK_FILE")) {
            module->info_.error = QStringLiteral("Veeam chain base contains incremental data");
            return ModulePtr(module.release());
        }
        QStringList path = entry.hierarchyPath;
        path.append(entry.name);
        const QString key = path.join(QLatin1Char('/'));
        files[key] = std::move(entry);
    }

    for (std::size_t step = 0; step + 1 < chain.size(); ++step) {
        const std::size_t layerIndex = forward ? step + 1 : chain.size() - 2 - step;
        // A directory record lists its current children. Directories absent from
        // this layer retain their parent contents, as do unchanged disk streams.
        std::set<QString> present;
        for (const ResourceEntry& entry : layers[layerIndex].resources) {
            QStringList path = entry.hierarchyPath;
            path.append(entry.name);
            present.insert(path.join(QLatin1Char('/')));
        }
        for (auto it = files.begin(); it != files.end();) {
            QString child = it->first;
            bool removed = false;
            for (;;) {
                const int slash = child.lastIndexOf(QLatin1Char('/'));
                const QString parent = slash < 0 ? QString() : child.left(slash);
                if (layers[layerIndex].directories.count(parent) &&
                    !layers[layerIndex].directories.count(child) && !present.count(child)) {
                    removed = true;
                    break;
                }
                if (slash < 0) break;
                child = parent;
            }
            if (removed)
                it = files.erase(it);
            else
                ++it;
        }
        for (unsigned phase = 0; phase < 2; ++phase) {
            for (ResourceEntry& entry : layers[layerIndex].resources) {
                const bool incremental = entry.type == QStringLiteral("VEEAM_VBK_INCREMENT_FILE") ||
                                         entry.type == QStringLiteral("VEEAM_VBK_PATCH_FILE");
                if (incremental != (phase == 1)) continue;
                QStringList path = entry.hierarchyPath;
                path.append(entry.name);
                const QString key = path.join(QLatin1Char('/'));
                if (!incremental) {
                    files[key] = std::move(entry);
                    continue;
                }
                const auto patch = std::dynamic_pointer_cast<VbkContext::VbkFileStore>(entry.content);
                if (!patch || !patch->incremental()) {
                    module->info_.error = QStringLiteral("Invalid Veeam incremental file map");
                    return ModulePtr(module.release());
                }
                const auto base = files.find(key);
                fs::ByteStorePtr baseContent = base == files.end() ? fs::ByteStorePtr() : base->second.content;
                auto overlay = std::make_shared<VbkContext::VbkOverlayFileStore>(
                    baseContent, patch, entry.dataSize);
                if (!overlay->validate()) {
                    module->info_.error = QStringLiteral("Veeam incremental file has missing parent blocks");
                    return ModulePtr(module.release());
                }
                entry.content = overlay;
                entry.type = QStringLiteral("VEEAM_VBK_FILE");
                files[key] = std::move(entry);
            }
        }
    }
    module->resources_.reserve(int(files.size()));
    for (auto& item : files) module->resources_.push_back(std::move(item.second));
    if (module->resources_.isEmpty())
        module->info_.error = QStringLiteral("Veeam chain contains no files");
    return ModulePtr(module.release());
}

} // namespace peare
