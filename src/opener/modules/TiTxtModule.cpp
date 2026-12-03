#include "TiTxtModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace peare {
namespace {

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

bool parseAddress(const QByteArray& line, std::uint64_t* address)
{
    if (!address || line.size() < 2 || line.at(0) != '@' || line.size() > 5)
        return false;
    std::uint64_t value = 0;
    for (int i = 1; i < line.size(); ++i) {
        const int digit = hexDigit(line.at(i));
        if (digit < 0) return false;
        value = (value << 4) | std::uint64_t(digit);
    }
    *address = value;
    return true;
}

bool parseDataLine(const QByteArray& line, std::vector<std::uint8_t>* data)
{
    if (!data) return false;
    int position = 0;
    while (position < line.size()) {
        while (position < line.size() &&
               (line.at(position) == ' ' || line.at(position) == '\t'))
            ++position;
        if (position == line.size()) break;
        const int start = position;
        while (position < line.size() &&
               line.at(position) != ' ' && line.at(position) != '\t')
            ++position;
        if (position - start != 2 || data->size() == 16) return false;
        const int high = hexDigit(line.at(start));
        const int low = hexDigit(line.at(start + 1));
        if (high < 0 || low < 0) return false;
        data->push_back(std::uint8_t((high << 4) | low));
    }
    return !data->empty();
}

bool parseFirstRecord(const QByteArray& data)
{
    int position = 0;
    while (position < data.size()) {
        const int end = data.indexOf('\n', position);
        QByteArray line = data.mid(position, end < 0 ? -1 : end - position);
        position = end < 0 ? data.size() : end + 1;
        if (line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);
        line = line.trimmed();
        if (line.isEmpty()) continue;
        if (line.at(0) == '@') {
            std::uint64_t address = 0;
            return parseAddress(line, &address);
        }
        std::vector<std::uint8_t> bytes;
        return parseDataLine(line, &bytes);
    }
    return false;
}

bool insertRecord(std::map<std::uint64_t, Segment>* segments,
                  std::uint64_t address, const std::vector<std::uint8_t>& data)
{
    if (data.empty()) return true;
    const std::uint64_t limit = 0x10000;
    if (address >= limit || data.size() > limit - address) return false;
    const std::uint64_t end = address + data.size();
    auto next = segments->lower_bound(address);
    if (next != segments->begin()) {
        auto previous = std::prev(next);
        const std::uint64_t previousEnd = previous->first + previous->second.data.size();
        if (previousEnd > address) return false;
        if (previousEnd == address) {
            previous->second.data.insert(previous->second.data.end(), data.begin(), data.end());
            if (next != segments->end() && end == next->first) {
                previous->second.data.insert(previous->second.data.end(),
                                             next->second.data.begin(), next->second.data.end());
                segments->erase(next);
            } else if (next != segments->end() && end > next->first) {
                return false;
            }
            return true;
        }
    }
    if (next != segments->end() && end > next->first) return false;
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

bool parseSource(const fs::ByteStorePtr& source, QVector<ResourceEntry>* resources,
                 QString* error)
{
    if (!source || !resources || source->capacity() <= 0) {
        *error = QStringLiteral("Empty or unavailable TI-TXT input");
        return false;
    }

    std::map<std::uint64_t, Segment> segments;
    std::int64_t offset = 0;
    std::uint64_t currentAddress = 0;
    QByteArray line;
    std::vector<std::uint8_t> chunk(64 * 1024);
    bool hasAddress = false;
    bool sawSectionOrData = false;
    bool sawEnd = false;

    auto consumeLine = [&]() -> bool {
        if (line.endsWith('\r')) line.chop(1);
        if (line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);
        const QByteArray trimmed = line.trimmed();
        line.clear();
        if (trimmed.isEmpty()) return true;
        if (sawEnd) return false;
        if ((trimmed.size() == 1) &&
            (trimmed.at(0) == 'q' || trimmed.at(0) == 'Q')) {
            sawEnd = true;
            return true;
        }
        if (trimmed.at(0) == '@') {
            if (!parseAddress(trimmed, &currentAddress)) return false;
            hasAddress = true;
            sawSectionOrData = true;
            return true;
        }

        std::vector<std::uint8_t> data;
        if (!parseDataLine(trimmed, &data)) return false;
        if (!hasAddress) {
            currentAddress = 0;
            hasAddress = true;
        }
        if (!insertRecord(&segments, currentAddress, data)) return false;
        currentAddress += data.size();
        sawSectionOrData = true;
        return true;
    };

    while (offset < source->capacity()) {
        const int request = int(std::min<std::int64_t>(
            std::int64_t(chunk.size()), source->capacity() - offset));
        if (!readExact(*source, offset, chunk.data(), request)) {
            *error = QStringLiteral("Could not read TI-TXT input");
            return false;
        }
        for (int i = 0; i < request; ++i) {
            const char value = char(chunk[std::size_t(i)]);
            if (value == '\n') {
                if (!consumeLine()) {
                    *error = QStringLiteral("Invalid TI-TXT section or overlapping address range");
                    return false;
                }
            } else {
                if (line.size() >= 4096) {
                    *error = QStringLiteral("TI-TXT line exceeds the supported line limit");
                    return false;
                }
                line.append(value);
            }
        }
        offset += request;
    }
    if (!line.isEmpty() && !consumeLine()) {
        *error = QStringLiteral("Invalid final TI-TXT line");
        return false;
    }
    if (!sawEnd || !sawSectionOrData) {
        *error = QStringLiteral("TI-TXT input has no section or mandatory q terminator");
        return false;
    }

    for (const auto& item : segments) {
        ResourceEntry entry;
        entry.type = QStringLiteral("TI_TXT_DATA");
        entry.name = QStringLiteral("0x%1.bin").arg(
            qulonglong(item.first), 4, 16, QLatin1Char('0'));
        entry.dataOffset = item.first;
        entry.dataSize = item.second.data.size();
        entry.format = ModuleFormat::TI_TXT;
        entry.data = QByteArray(reinterpret_cast<const char*>(item.second.data.data()),
                                int(item.second.data.size()));
        entry.isEmbeddedFile = true;
        resources->append(std::move(entry));
    }
    if (segments.empty()) {
        ResourceEntry empty;
        empty.type = QStringLiteral("TI_TXT_DATA");
        empty.name = QStringLiteral("0x0000.bin");
        empty.format = ModuleFormat::TI_TXT;
        empty.isEmbeddedFile = true;
        resources->append(std::move(empty));
    }
    return true;
}

}  // namespace

bool TiTxtModule::hasHeader(const QByteArray& data)
{
    return parseFirstRecord(data);
}

ModulePtr TiTxtModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr TiTxtModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<TiTxtModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::TI_TXT;
    module->info_.description = QStringLiteral("Texas Instruments TI-TXT firmware data");
    if (!file || !file->validate()) {
        module->info_.error = QStringLiteral("Could not read TI-TXT input");
        return ModulePtr(std::move(module));
    }
    if (!parseSource(file, &module->resources_, &module->info_.error))
        module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare
