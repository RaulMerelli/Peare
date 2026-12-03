#include "TekHexModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QSet>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <vector>

namespace peare {
namespace {

struct TekHexRecord {
    char type = 0;
    std::uint64_t address = 0;
    std::vector<std::uint8_t> data;
    QString section;
    QVector<ResourceEntry> metadata;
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

int tekCharacterValue(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'Z') return value - 'A' + 10;
    if (value == '$') return 36;
    if (value == '%') return 37;
    if (value == '.') return 38;
    if (value == '_') return 39;
    if (value >= 'a' && value <= 'z') return value - 'a' + 40;
    if (value == '*') return 0;
    return -1;
}

bool parseHexValue(const QByteArray& text, int* position, std::uint64_t* value)
{
    if (!position || !value || *position >= text.size()) return false;
    const int digits = hexDigit(text.at(*position));
    if (digits < 0) return false;
    ++*position;
    const int count = digits == 0 ? 16 : digits;
    if (count > text.size() - *position) return false;

    std::uint64_t parsed = 0;
    for (int i = 0; i < count; ++i) {
        const int digit = hexDigit(text.at(*position + i));
        if (digit < 0) return false;
        parsed = (parsed << 4) | std::uint64_t(digit);
    }
    *position += count;
    *value = parsed;
    return true;
}

bool parseSizedText(const QByteArray& text, int* position, QByteArray* value)
{
    if (!position || !value || *position >= text.size()) return false;
    const int digits = hexDigit(text.at(*position));
    if (digits < 0) return false;
    ++*position;
    const int count = digits == 0 ? 16 : digits;
    if (count > text.size() - *position) return false;

    for (int i = 0; i < count; ++i) {
        if (tekCharacterValue(text.at(*position + i)) < 0) return false;
    }
    *value = text.mid(*position, count);
    *position += count;
    return true;
}

bool parseSymbolRecord(const QByteArray& line, TekHexRecord* record)
{
    int position = 6;
    QByteArray section;
    if (!parseSizedText(line, &position, &section)) return false;
    record->section = QString::fromLatin1(section);

    bool hasSectionRange = false;
    while (position < line.size()) {
        const char kind = line.at(position++);
        if ((kind == '0' || kind == '1') && !(kind == '1' && hasSectionRange)) {
            const int fieldPosition = position;
            std::uint64_t begin = 0;
            std::uint64_t end = 0;
            if (parseHexValue(line, &position, &begin) &&
                parseHexValue(line, &position, &end) && end >= begin) {
                hasSectionRange = true;
                ResourceEntry entry;
                entry.type = QStringLiteral("TEKHEX_SECTION_RANGE");
                entry.name = record->section;
                entry.dataOffset = begin;
                entry.dataSize = end - begin;
                entry.format = ModuleFormat::TEKTRONIX_HEX;
                record->metadata.append(std::move(entry));
                continue;
            }
            position = fieldPosition;
        }

        if (kind != '0' && kind != '1' && kind != '2' && kind != '3' && kind != '4' &&
            kind != '5' && kind != '6' && kind != '7' && kind != '8')
            return false;

        QByteArray symbol;
        std::uint64_t value = 0;
        if (!parseSizedText(line, &position, &symbol) ||
            !parseHexValue(line, &position, &value))
            return false;

        const QString classification = kind == '2' || kind == '6'
            ? QStringLiteral("scalar")
            : kind == '3' || kind == '7'
                ? QStringLiteral("code address")
                : kind == '4' || kind == '8'
                    ? QStringLiteral("data address") : QStringLiteral("address");
        ResourceEntry entry;
        entry.type = QStringLiteral("TEKHEX_SYMBOL");
        entry.name = QStringLiteral("%1::%2 (%3)").arg(
            record->section, QString::fromLatin1(symbol), classification);
        entry.dataOffset = value;
        entry.format = ModuleFormat::TEKTRONIX_HEX;
        record->metadata.append(std::move(entry));
    }
    return position == line.size();
}

bool parseRecord(QByteArray line, TekHexRecord* record)
{
    if (!record) return false;
    if (line.endsWith('\r')) line.chop(1);
    if (line.size() < 8 || line.size() > 256 || line.at(0) != '%') return false;

    const int highLength = hexDigit(line.at(1));
    const int lowLength = hexDigit(line.at(2));
    const int checksumHigh = hexDigit(line.at(4));
    const int checksumLow = hexDigit(line.at(5));
    if (highLength < 0 || lowLength < 0 || checksumHigh < 0 || checksumLow < 0)
        return false;
    const int declaredLength = (highLength << 4) | lowLength;
    if (declaredLength != line.size() - 1) return false;

    unsigned sum = 0;
    for (int i = 1; i < line.size(); ++i) {
        if (i == 4 || i == 5) continue;
        const int value = tekCharacterValue(line.at(i));
        if (value < 0) return false;
        sum += unsigned(value);
    }
    if ((sum & 0xff) != unsigned((checksumHigh << 4) | checksumLow)) return false;

    record->type = line.at(3);
    if (record->type != '3' && record->type != '6' && record->type != '8') return false;

    if (record->type == '3') return parseSymbolRecord(line, record);

    int position = 6;
    if (!parseHexValue(line, &position, &record->address)) return false;
    if (record->type == '8') return position == line.size();
    if (position == line.size() || ((line.size() - position) & 1)) return false;

    record->data.reserve(std::size_t((line.size() - position) / 2));
    for (; position < line.size(); position += 2) {
        const int high = hexDigit(line.at(position));
        const int low = hexDigit(line.at(position + 1));
        if (high < 0 || low < 0) return false;
        record->data.push_back(std::uint8_t((high << 4) | low));
    }
    return !record->data.empty();
}

bool insertRecord(std::map<std::uint64_t, Segment>* segments,
                  std::uint64_t address, const std::vector<std::uint8_t>& data)
{
    if (data.empty() || data.size() - 1 >
            std::numeric_limits<std::uint64_t>::max() - address)
        return false;
    const std::uint64_t last = address + data.size() - 1;
    auto next = segments->lower_bound(address);
    if (next != segments->end() && next->first <= last) return false;

    auto previous = next;
    if (previous != segments->begin()) {
        --previous;
        const std::uint64_t previousLast = previous->first + previous->second.data.size() - 1;
        if (previousLast >= address) return false;
        if (previousLast != std::numeric_limits<std::uint64_t>::max() &&
            previousLast + 1 == address) {
            previous->second.data.insert(previous->second.data.end(), data.begin(), data.end());
            if (next != segments->end()) {
                const std::uint64_t mergedLast = previous->first +
                    previous->second.data.size() - 1;
                if (mergedLast != std::numeric_limits<std::uint64_t>::max() &&
                    mergedLast + 1 == next->first) {
                    previous->second.data.insert(previous->second.data.end(),
                                                 next->second.data.begin(), next->second.data.end());
                    segments->erase(next);
                }
            }
            return true;
        }
    }

    Segment segment;
    segment.data = data;
    if (next != segments->end() && last != std::numeric_limits<std::uint64_t>::max() &&
        last + 1 == next->first) {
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

bool parseFirstRecord(const QByteArray& data)
{
    int position = 0;
    while (position < data.size()) {
        const int end = data.indexOf('\n', position);
        QByteArray line = data.mid(position, end < 0 ? -1 : end - position);
        position = end < 0 ? data.size() : end + 1;
        if (line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);
        if (line.trimmed().isEmpty()) continue;
        TekHexRecord record;
        return parseRecord(line, &record);
    }
    return false;
}

bool parseSource(const fs::ByteStorePtr& source, QVector<ResourceEntry>* resources,
                 QString* error)
{
    if (!source || !resources || source->capacity() <= 0) {
        *error = QStringLiteral("Empty or unavailable Tektronix Extended HEX input");
        return false;
    }

    std::map<std::uint64_t, Segment> segments;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> sectionRanges;
    std::int64_t offset = 0;
    QByteArray line;
    std::vector<std::uint8_t> chunk(64 * 1024);
    bool sawRecord = false;
    bool sawData = false;
    bool sawTerminator = false;

    auto consumeLine = [&]() -> bool {
        if (line.endsWith('\r')) line.chop(1);
        if (line.startsWith("\xEF\xBB\xBF")) line.remove(0, 3);
        const QByteArray trimmed = line.trimmed();
        line.clear();
        if (trimmed.isEmpty()) return true;
        if (sawTerminator) return false;

        TekHexRecord record;
        if (!parseRecord(trimmed, &record)) return false;
        sawRecord = true;
        if (record.type == '3') {
            for (ResourceEntry& entry : record.metadata) {
                if (entry.type == QStringLiteral("TEKHEX_SECTION_RANGE") && entry.dataSize) {
                    const std::uint64_t begin = entry.dataOffset;
                    const std::uint64_t length = entry.dataSize;
                    if (length <= std::numeric_limits<std::uint64_t>::max() - begin)
                        sectionRanges.emplace_back(begin, begin + length);
                }
                resources->append(std::move(entry));
            }
            ResourceEntry raw;
            raw.type = QStringLiteral("TEKHEX_SYMBOL_BLOCK");
            raw.name = record.section;
            raw.dataSize = std::size_t(trimmed.size());
            raw.format = ModuleFormat::TEKTRONIX_HEX;
            raw.data = trimmed;
            resources->append(std::move(raw));
            return true;
        }
        if (record.type == '6') {
            if (!insertRecord(&segments, record.address, record.data)) return false;
            sawData = true;
            return true;
        }

        sawTerminator = true;
        ResourceEntry entry;
        entry.type = QStringLiteral("TEKHEX_START_ADDRESS");
        entry.name = QStringLiteral("0x%1").arg(
            qulonglong(record.address), 16, 16, QLatin1Char('0'));
        entry.dataOffset = record.address;
        entry.format = ModuleFormat::TEKTRONIX_HEX;
        resources->append(std::move(entry));
        return true;
    };

    while (offset < source->capacity()) {
        const int request = int(std::min<std::int64_t>(
            std::int64_t(chunk.size()), source->capacity() - offset));
        if (!readExact(*source, offset, chunk.data(), request)) {
            *error = QStringLiteral("Could not read Tektronix Extended HEX input");
            return false;
        }
        for (int i = 0; i < request; ++i) {
            const char value = char(chunk[std::size_t(i)]);
            if (value == '\n') {
                if (!consumeLine()) {
                    *error = QStringLiteral("Invalid Tektronix Extended HEX record or address overlap");
                    return false;
                }
            } else {
                if (line.size() >= 257) {
                    *error = QStringLiteral("Tektronix Extended HEX record exceeds 255 characters");
                    return false;
                }
                line.append(value);
            }
        }
        offset += request;
    }
    if (!line.isEmpty() && !consumeLine()) {
        *error = QStringLiteral("Invalid final Tektronix Extended HEX record");
        return false;
    }
    if (!sawRecord || !sawTerminator) {
        *error = QStringLiteral("Tektronix Extended HEX input has no termination record");
        return false;
    }

    const std::size_t maxEntrySize = 256 * 1024 * 1024;
    for (const auto& item : segments) {
        std::size_t segmentLength = item.second.data.size();
        const std::uint64_t addressLast = item.first + segmentLength - 1;
        std::uint64_t declaredEnd = 0;
        bool rangeCoversEnd = false;
        for (const auto& range : sectionRanges) {
            if (range.first > item.first || range.second <= item.first) continue;
            if (range.second - 1 >= addressLast) {
                rangeCoversEnd = true;
                break;
            }
            declaredEnd = std::max(declaredEnd, range.second);
        }
        if (!rangeCoversEnd && declaredEnd > item.first)
            segmentLength = std::size_t(declaredEnd - item.first);

        for (std::size_t pos = 0; pos < segmentLength; pos += maxEntrySize) {
            const std::size_t length = std::min(maxEntrySize, segmentLength - pos);
            const std::uint64_t address = item.first + pos;
            ResourceEntry entry;
            entry.type = QStringLiteral("TEKHEX_DATA");
            entry.name = QStringLiteral("0x%1.bin").arg(
                qulonglong(address), 16, 16, QLatin1Char('0'));
            entry.dataOffset = address;
            entry.dataSize = length;
            entry.format = ModuleFormat::TEKTRONIX_HEX;
            entry.data = QByteArray(
                reinterpret_cast<const char*>(item.second.data.data() + pos), int(length));
            entry.isEmbeddedFile = true;
            resources->append(std::move(entry));
        }
    }
    if (sawData && segments.empty()) {
        *error = QStringLiteral("Tektronix Extended HEX data records contain no payload");
        return false;
    }

    QSet<QString> names;
    for (ResourceEntry& entry : *resources) {
        const QString baseName = entry.name;
        if (!names.contains(baseName)) {
            names.insert(baseName);
            continue;
        }
        int suffix = 2;
        QString uniqueName;
        do {
            uniqueName = QStringLiteral("%1 (%2)").arg(baseName).arg(suffix++);
        } while (names.contains(uniqueName));
        entry.name = uniqueName;
        names.insert(uniqueName);
    }
    return true;
}

}  // namespace

bool TekHexModule::hasHeader(const QByteArray& data)
{
    return parseFirstRecord(data);
}

ModulePtr TekHexModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr TekHexModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<TekHexModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::TEKTRONIX_HEX;
    module->info_.description = QStringLiteral("Tektronix Extended HEX firmware records");
    if (!file || !file->validate()) {
        module->info_.error = QStringLiteral("Could not read Tektronix Extended HEX input");
        return ModulePtr(std::move(module));
    }
    if (!parseSource(file, &module->resources_, &module->info_.error))
        module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare
