#include "SrecModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace peare {
namespace {

struct SrecRecord {
    std::uint8_t type = 0;
    std::uint64_t address = 0;
    std::vector<std::uint8_t> data;
};

struct Segment {
    std::vector<std::uint8_t> data;
};

int hexDigit(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

int addressBytes(std::uint8_t type)
{
    switch (type) {
    case 0: case 1: case 5: case 9: return 2;
    case 2: case 6: case 8: return 3;
    case 3: case 7: return 4;
    default: return 0;
    }
}

bool parseRecord(QByteArray line, SrecRecord* record)
{
    if (!record) return false;
    if (line.endsWith('\r')) line.chop(1);
    if (line.size() < 10 || line.at(0) != 'S' ||
        (line.at(1) < '0' || line.at(1) > '9') || ((line.size() - 4) & 1))
        return false;

    const std::uint8_t type = std::uint8_t(line.at(1) - '0');
    const int addressLength = addressBytes(type);
    if (addressLength == 0) return false;

    std::vector<std::uint8_t> bytes;
    bytes.reserve(std::size_t((line.size() - 4) / 2));
    for (int i = 2; i < line.size(); i += 2) {
        const int high = hexDigit(line.at(i));
        const int low = hexDigit(line.at(i + 1));
        if (high < 0 || low < 0) return false;
        bytes.push_back(std::uint8_t((high << 4) | low));
    }
    if (bytes.empty() || bytes[0] != bytes.size() - 1 ||
        bytes[0] < addressLength + 1)
        return false;

    unsigned sum = 0;
    for (std::uint8_t value : bytes) sum += value;
    if ((sum & 0xff) != 0xff) return false;

    std::uint64_t address = 0;
    for (int i = 0; i < addressLength; ++i)
        address = (address << 8) | bytes[std::size_t(i + 1)];

    record->type = type;
    record->address = address;
    record->data.assign(bytes.begin() + addressLength + 1, bytes.end() - 1);
    return true;
}

bool parseFirstRecord(const QByteArray& data, SrecRecord* record)
{
    int position = 0;
    while (position < data.size()) {
        const int end = data.indexOf('\n', position);
        QByteArray line = data.mid(position, end < 0 ? -1 : end - position);
        position = end < 0 ? data.size() : end + 1;
        line = line.trimmed();
        if (line.isEmpty()) continue;
        return parseRecord(line, record);
    }
    return false;
}

bool insertRecord(std::map<std::uint64_t, Segment>* segments,
                  std::uint64_t address, const std::vector<std::uint8_t>& data)
{
    if (data.empty()) return true;
    const std::uint64_t limit = std::uint64_t(1) << 32;
    if (address >= limit || data.size() > limit - address) return false;
    const std::uint64_t end = address + data.size();
    auto next = segments->lower_bound(address);
    auto previous = next;
    const bool hasPrevious = next != segments->begin();
    if (hasPrevious) --previous;

    if (hasPrevious && previous->first + previous->second.data.size() > address)
        return false;
    if (next != segments->end() && end > next->first) return false;

    if (hasPrevious && previous->first + previous->second.data.size() == address) {
        previous->second.data.insert(previous->second.data.end(), data.begin(), data.end());
        if (next != segments->end() && end == next->first) {
            previous->second.data.insert(previous->second.data.end(),
                                         next->second.data.begin(), next->second.data.end());
            segments->erase(next);
        }
        return true;
    }

    Segment segment;
    segment.data = data;
    if (next != segments->end() && end == next->first) {
        segment.data.insert(segment.data.end(), next->second.data.begin(), next->second.data.end());
        segments->erase(next);
    }
    segments->emplace(address, std::move(segment));
    return true;
}

bool readExact(const fs::IByteStore& source, std::int64_t offset,
               std::uint8_t* buffer, int count)
{
    int done = 0;
    while (done < count) {
        const int received = source.read(offset + done, buffer + done, count - done);
        if (received <= 0 || received > count - done) return false;
        done += received;
    }
    return true;
}

void appendMetadata(QVector<ResourceEntry>* resources, ModuleFormat format,
                    const QString& type, const QString& name,
                    std::uint64_t value, int width)
{
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = format;
    entry.dataSize = std::uint64_t(width);
    entry.data.resize(width);
    for (int i = 0; i < width; ++i)
        entry.data[i] = char(value >> ((width - i - 1) * 8));
    resources->append(std::move(entry));
}

bool parseSource(const fs::ByteStorePtr& source, QVector<ResourceEntry>* resources,
                 QString* error)
{
    if (!source || !resources || source->capacity() <= 0) {
        *error = QStringLiteral("Empty or unavailable Motorola S-Record input");
        return false;
    }

    std::map<std::uint64_t, Segment> segments;
    std::int64_t offset = 0;
    QByteArray line;
    std::vector<std::uint8_t> chunk(64 * 1024);
    std::uint64_t blockDataRecords = 0;
    std::uint64_t expectedDataRecords = 0;
    std::uint64_t blockNumber = 1;
    bool sawRecord = false;
    bool blockOpen = true;
    bool blockHasHeader = false;
    bool blockHasData = false;
    bool blockHasCount = false;
    bool sawStart = false;
    int blockDataType = -1;

    auto consumeLine = [&]() -> bool {
        if (line.endsWith('\r')) line.chop(1);
        line = line.trimmed();
        if (line.isEmpty()) {
            line.clear();
            return true;
        }
        if (!blockOpen) {
            if (line.at(0) != 'S' || line.size() < 2 || line.at(1) != '0')
                return false;
            blockOpen = true;
            blockHasHeader = false;
            blockHasData = false;
            blockHasCount = false;
            blockDataRecords = 0;
            expectedDataRecords = 0;
            sawStart = false;
            blockDataType = -1;
            ++blockNumber;
        }

        SrecRecord record;
        if (!parseRecord(line, &record)) return false;
        sawRecord = true;
        switch (record.type) {
        case 0: {
            if (blockHasHeader || blockHasData || blockHasCount || sawStart) return false;
            blockHasHeader = true;
            ResourceEntry entry;
            entry.type = QStringLiteral("SREC_HEADER");
            entry.name = QStringLiteral("header-%1.bin").arg(qulonglong(blockNumber));
            entry.dataSize = record.data.size();
            entry.format = ModuleFormat::MOTOROLA_SREC;
            if (!record.data.empty())
                entry.data = QByteArray(reinterpret_cast<const char*>(record.data.data()),
                                        int(record.data.size()));
            resources->append(std::move(entry));
            return true;
        }
        case 1: case 2: case 3:
            if (blockHasCount || sawStart || blockDataRecords == UINT64_MAX) return false;
            if (blockDataType != -1 && blockDataType != record.type) return false;
            blockDataType = record.type;
            if (!insertRecord(&segments, record.address, record.data)) return false;
            ++blockDataRecords;
            blockHasData = true;
            return true;
        case 5: case 6:
            if (blockHasCount || sawStart || !record.data.empty()) return false;
            expectedDataRecords = record.address;
            blockHasCount = true;
            appendMetadata(resources, ModuleFormat::MOTOROLA_SREC,
                           QStringLiteral("SREC_RECORD_COUNT"),
                           QStringLiteral("S%1 count %2 (block %3)")
                               .arg(record.type)
                               .arg(qulonglong(record.address))
                               .arg(qulonglong(blockNumber)),
                           record.address, addressBytes(record.type));
            return true;
        case 7: case 8: case 9: {
            if (!record.data.empty() || sawStart) return false;
            if (blockDataType != -1 && record.type != 10 - blockDataType) return false;
            if (blockHasCount && expectedDataRecords != blockDataRecords) return false;
            appendMetadata(resources, ModuleFormat::MOTOROLA_SREC,
                           QStringLiteral("SREC_START_ADDRESS"),
                           QStringLiteral("S%1 entry point 0x%2")
                               .arg(record.type)
                               .arg(qulonglong(record.address), 8, 16, QLatin1Char('0')),
                           record.address, addressBytes(record.type));
            sawStart = true;
            blockOpen = false;
            return true;
        }
        default:
            return false;
        }
    };

    while (offset < source->capacity()) {
        const int request = int(std::min<std::int64_t>(
            std::int64_t(chunk.size()), source->capacity() - offset));
        if (!readExact(*source, offset, chunk.data(), request)) {
            *error = QStringLiteral("Could not read Motorola S-Record input");
            return false;
        }
        for (int i = 0; i < request; ++i) {
            const char value = char(chunk[std::size_t(i)]);
            if (value == '\n') {
                if (!consumeLine()) {
                    *error = QStringLiteral("Invalid Motorola S-Record or overlapping address range");
                    return false;
                }
                line.clear();
            } else {
                if (line.size() >= 514) {
                    *error = QStringLiteral("Motorola S-Record line exceeds its maximum length");
                    return false;
                }
                line.append(value);
            }
        }
        offset += request;
    }
    if (!line.isEmpty() && !consumeLine()) {
        *error = QStringLiteral("Invalid final Motorola S-Record");
        return false;
    }
    if (!sawRecord || blockOpen) {
        *error = QStringLiteral("Motorola S-Record input has no complete termination record");
        return false;
    }
    const std::size_t maxEntrySize = 256 * 1024 * 1024;
    for (const auto& item : segments) {
        for (std::size_t pos = 0; pos < item.second.data.size(); pos += maxEntrySize) {
            const std::size_t length = std::min(maxEntrySize, item.second.data.size() - pos);
            const std::uint64_t address = item.first + pos;
            ResourceEntry entry;
            entry.type = QStringLiteral("SREC_DATA");
            entry.name = QStringLiteral("0x%1.bin").arg(
                qulonglong(address), 8, 16, QLatin1Char('0'));
            entry.dataOffset = address;
            entry.dataSize = length;
            entry.format = ModuleFormat::MOTOROLA_SREC;
            entry.data = QByteArray(
                reinterpret_cast<const char*>(item.second.data.data() + pos), int(length));
            entry.isEmbeddedFile = true;
            resources->append(std::move(entry));
        }
    }
    return true;
}

}  // namespace

bool SrecModule::hasHeader(const QByteArray& data)
{
    SrecRecord record;
    return parseFirstRecord(data, &record);
}

ModulePtr SrecModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr SrecModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<SrecModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::MOTOROLA_SREC;
    module->info_.description = QStringLiteral("Motorola S-Record firmware records");
    if (!file || !file->validate()) {
        module->info_.error = QStringLiteral("Could not read Motorola S-Record input");
        return ModulePtr(std::move(module));
    }
    if (!parseSource(file, &module->resources_, &module->info_.error))
        module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare
