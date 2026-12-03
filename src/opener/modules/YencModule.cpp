#include "YencModule.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../fs/DiscStore.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <vector>

namespace peare {
namespace {

const qsizetype kMaxLineLength = 1024 * 1024;
const quint64 kMaxAdvertisedSize = quint64(std::numeric_limits<std::int64_t>::max());

struct Part {
    QByteArray rawName;
    std::vector<std::uint8_t> bytes;
    quint64 totalSize = 0;
    quint64 begin = 0;
    quint64 end = 0;
    quint64 partNumber = 0;
    quint64 totalParts = 0;
    bool multipart = false;
    bool hasPartCrc = false;
    bool hasFileCrc = false;
    std::uint32_t partCrc = 0;
    std::uint32_t fileCrc = 0;
};

struct Fields {
    std::map<QByteArray, QByteArray> values;
};

bool readLine(const QByteArray& input, qsizetype* position, QByteArray* line)
{
    if (!position || !line || *position >= input.size()) return false;
    const qsizetype start = *position;
    qsizetype end = start;
    while (end < input.size() && input.at(end) != '\r' && input.at(end) != '\n') ++end;
    if (end - start > kMaxLineLength) return false;
    *line = input.mid(start, end - start);
    if (end < input.size() && input.at(end) == '\r') ++end;
    if (end < input.size() && input.at(end) == '\n') ++end;
    *position = end;
    return true;
}

bool parseUnsigned(const QByteArray& text, quint64* value)
{
    if (!value || text.isEmpty()) return false;
    quint64 result = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        const quint64 digit = quint64(ch - '0');
        if (result > (std::numeric_limits<quint64>::max() - digit) / 10) return false;
        result = result * 10 + digit;
    }
    *value = result;
    return true;
}

bool parseHex32(const QByteArray& text, std::uint32_t* value)
{
    if (!value || text.isEmpty() || text.size() > 8) return false;
    std::uint32_t result = 0;
    for (char ch : text) {
        unsigned digit = 0;
        if (ch >= '0' && ch <= '9') digit = unsigned(ch - '0');
        else if (ch >= 'a' && ch <= 'f') digit = unsigned(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') digit = unsigned(ch - 'A' + 10);
        else return false;
        result = (result << 4) | digit;
    }
    *value = result;
    return true;
}

bool parseFields(const QByteArray& line, const QByteArray& keyword, Fields* fields)
{
    if (!fields || !line.startsWith(keyword + ' ')) return false;
    const QList<QByteArray> tokens = line.mid(keyword.size() + 1).split(' ');
    for (const QByteArray& token : tokens) {
        if (token.isEmpty()) continue;
        const qsizetype equal = token.indexOf('=');
        if (equal <= 0 || equal + 1 >= token.size()) return false;
        const QByteArray key = token.left(equal);
        if (fields->values.find(key) != fields->values.end()) return false;
        fields->values[key] = token.mid(equal + 1);
    }
    return true;
}

bool fieldNumber(const Fields& fields, const char* key, quint64* value)
{
    const auto found = fields.values.find(QByteArray(key));
    return found != fields.values.end() && parseUnsigned(found->second, value);
}

bool optionalNumber(const Fields& fields, const char* key, quint64* value, bool* present)
{
    const auto found = fields.values.find(QByteArray(key));
    *present = found != fields.values.end();
    return !*present || parseUnsigned(found->second, value);
}

bool optionalCrc(const Fields& fields, const char* key, std::uint32_t* value, bool* present)
{
    const auto found = fields.values.find(QByteArray(key));
    *present = found != fields.values.end();
    return !*present || parseHex32(found->second, value);
}

bool parseBegin(const QByteArray& line, Part* part)
{
    if (!part || !line.startsWith("=ybegin ")) return false;
    const qsizetype nameAt = line.lastIndexOf(" name=");
    if (nameAt < 8 || nameAt + 6 >= line.size()) return false;
    part->rawName = line.mid(nameAt + 6).trimmed();
    if (part->rawName.isEmpty() || part->rawName.size() > 256) return false;

    Fields fields;
    const QList<QByteArray> tokens = line.mid(8, nameAt - 8).split(' ');
    for (const QByteArray& token : tokens) {
        if (token.isEmpty()) continue;
        const qsizetype equal = token.indexOf('=');
        if (equal <= 0 || equal + 1 >= token.size()) return false;
        const QByteArray key = token.left(equal);
        if (fields.values.find(key) != fields.values.end()) return false;
        fields.values[key] = token.mid(equal + 1);
    }
    quint64 lineLength = 0;
    if (!fieldNumber(fields, "line", &lineLength) || lineLength == 0 ||
        lineLength > quint64(kMaxLineLength) ||
        !fieldNumber(fields, "size", &part->totalSize) ||
        part->totalSize > kMaxAdvertisedSize)
        return false;
    bool hasPart = false;
    bool hasTotal = false;
    if (!optionalNumber(fields, "part", &part->partNumber, &hasPart) ||
        !optionalNumber(fields, "total", &part->totalParts, &hasTotal))
        return false;
    if (hasPart != hasTotal && hasTotal) return false;
    part->multipart = hasPart;
    if (part->multipart && (part->partNumber == 0 ||
        (hasTotal && part->totalParts == 0) ||
        (hasTotal && part->partNumber > part->totalParts)))
        return false;
    return true;
}

bool parseYpart(const QByteArray& line, quint64* begin, quint64* end)
{
    Fields fields;
    if (!parseFields(line, "=ypart", &fields) ||
        !fieldNumber(fields, "begin", begin) || !fieldNumber(fields, "end", end))
        return false;
    return *begin > 0 && *end >= *begin;
}

bool decodeLine(const QByteArray& line, std::vector<std::uint8_t>* output)
{
    if (!output) return false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const unsigned char value = static_cast<unsigned char>(line.at(i));
        if (value == '=') {
            if (++i >= line.size()) return false;
            const unsigned char escaped = static_cast<unsigned char>(line.at(i));
            output->push_back(std::uint8_t(unsigned(escaped) - 106U));
        } else {
            if (value == 0) return false;
            output->push_back(std::uint8_t(unsigned(value) - 42U));
        }
    }
    return true;
}

bool parseBlock(const QByteArray& input, qsizetype* position, Part* part, QString* error)
{
    QByteArray line;
    if (!readLine(input, position, &line) || !parseBegin(line, part)) return false;
    bool sawYpart = false;
    bool sawEnd = false;
    if (*position < input.size()) {
        const qsizetype saved = *position;
        if (readLine(input, position, &line)) {
            if (line.startsWith("=ypart ")) {
                sawYpart = true;
                if (!part->multipart || !parseYpart(line, &part->begin, &part->end)) {
                    *error = QStringLiteral("Invalid yEnc part range");
                    return true;
                }
                if (part->end > part->totalSize) {
                    *error = QStringLiteral("yEnc part range exceeds the original size");
                    return true;
                }
            } else {
                *position = saved;
            }
        }
    }
    if (part->multipart != sawYpart) {
        *error = QStringLiteral("yEnc multipart header and range do not match");
        return true;
    }

    while (readLine(input, position, &line)) {
        if (line.startsWith("=yend ")) {
            Fields fields;
            quint64 endSize = 0;
            quint64 endPart = 0;
            bool hasPart = false;
            if (!parseFields(line, "=yend", &fields)) {
                *error = QStringLiteral("yend fields parse failed: ") + QString::fromLatin1(line);
                return true;
            }
            if (!fieldNumber(fields, "size", &endSize)) {
                *error = QStringLiteral("yend size parse failed");
                return true;
            }
            if (!optionalNumber(fields, "part", &endPart, &hasPart)) {
                *error = QStringLiteral("yend part parse failed");
                return true;
            }
            if (!optionalCrc(fields, "pcrc32", &part->partCrc, &part->hasPartCrc)) {
                *error = QStringLiteral("yend pcrc32 parse failed");
                return true;
            }
            if (!optionalCrc(fields, "crc32", &part->fileCrc, &part->hasFileCrc)) {
                *error = QStringLiteral("yend crc32 parse failed");
                return true;
            }
            if (part->multipart) {
                const quint64 expectedSize = part->end - part->begin + 1;
                if (!hasPart || endPart != part->partNumber || endSize != expectedSize ||
                    endSize != part->bytes.size() ||
                    (part->hasPartCrc && compression::crc32(part->bytes.data(), part->bytes.size()) != part->partCrc)) {
                    *error = QStringLiteral("yEnc part size, number, or CRC does not match");
                    return true;
                }
            } else if (hasPart || endSize != part->totalSize || endSize != part->bytes.size()) {
                *error = QStringLiteral("yEnc size does not match the decoded data");
                return true;
            }
            if (!part->multipart && part->hasPartCrc) {
                *error = QStringLiteral("Unexpected yEnc part CRC in a single-part block");
                return true;
            }
            if (!part->multipart && part->hasFileCrc &&
                compression::crc32(part->bytes.data(), part->bytes.size()) != part->fileCrc) {
                *error = QStringLiteral("yEnc file CRC does not match");
                return true;
            }
            sawEnd = true;
            break;
        }
        if (line.startsWith("=ybegin ")) {
            *error = QStringLiteral("yEnc end line is missing");
            return true;
        }
        if (!decodeLine(line, &part->bytes)) {
            *error = QStringLiteral("Invalid yEnc escape sequence or data line");
            return true;
        }
        if (part->bytes.size() > part->totalSize) {
            *error = QStringLiteral("Decoded yEnc data exceeds the advertised size");
            return true;
        }
    }
    if (!sawEnd) *error = QStringLiteral("yEnc end line is missing");
    return true;
}

QString safeName(const QByteArray& rawName)
{
    const QString decoded = QString::fromLocal8Bit(rawName).replace(QLatin1Char('\\'),
                                                                    QLatin1Char('/'));
    const QString base = QFileInfo(decoded).fileName();
    QString result = base;
    const QString invalid = QStringLiteral("<>:\"|?*");
    for (QChar& ch : result) {
        if (ch.unicode() < 0x20 || invalid.contains(ch)) ch = QLatin1Char('_');
    }
    if (result.isEmpty() || result == QStringLiteral(".") || result == QStringLiteral(".."))
        return QStringLiteral("yenc_payload");
    return result;
}

ResourceEntry makeResource(const QString& name, const std::vector<std::uint8_t>& bytes,
                           bool complete)
{
    ResourceEntry entry;
    entry.name = name;
    entry.type = QStringLiteral("YENC_FILE");
    entry.format = ModuleFormat::YENC;
    entry.isEmbeddedFile = complete;
    entry.dataSize = quint64(bytes.size());
    entry.content = std::make_shared<fs::MemoryStore>(bytes);
    entry.hierarchyPath = QStringList() << name;
    return entry;
}

}  // namespace

bool YencModule::hasHeader(const QByteArray& data)
{
    qsizetype position = 0;
    QByteArray line;
    while (readLine(data, &position, &line)) {
        Part part;
        if (parseBegin(line, &part)) return true;
    }
    return false;
}

ModulePtr YencModule::open(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        auto module = peare::makeUnique<YencModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::YENC;
        module->info_.error = file.errorString();
        return module;
    }
    if (file.size() > std::numeric_limits<int>::max()) {
        auto module = peare::makeUnique<YencModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::YENC;
        module->info_.error = QStringLiteral("yEnc input exceeds the supported in-memory size");
        return module;
    }
    return open(file.readAll(), filePath);
}

ModulePtr YencModule::open(const QByteArray& data, const QString& logicalName)
{
    auto module = peare::makeUnique<YencModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::YENC;
    module->info_.description = QStringLiteral("yEnc encoded data");

    QVector<Part> parts;
    qsizetype position = 0;
    QByteArray line;
    QString error;
    while (position < data.size()) {
        const qsizetype lineStart = position;
        if (!readLine(data, &position, &line)) break;
        if (!line.startsWith("=ybegin ")) continue;
        Part part;
        qsizetype blockPosition = lineStart;
        if (!parseBlock(data, &blockPosition, &part, &error)) continue;
        position = blockPosition;
        if (!error.isEmpty()) {
            module->info_.description = error;
            return module;
        }
        parts.push_back(std::move(part));
    }
    if (parts.isEmpty()) {
        module->info_.error = QStringLiteral("No valid yEnc blocks were found");
        return module;
    }

    QVector<bool> consumed(parts.size(), false);
    for (int i = 0; i < parts.size(); ++i) {
        if (consumed.at(i)) continue;
        Part& first = parts[i];
        if (!first.multipart) {
            module->resources_.push_back(makeResource(
                safeName(first.rawName), first.bytes, true));
            consumed[i] = true;
            continue;
        }

        QVector<int> group;
        for (int j = i; j < parts.size(); ++j) {
            if (!consumed.at(j) && parts[j].multipart && parts[j].rawName == first.rawName &&
                parts[j].totalSize == first.totalSize)
                group.push_back(j);
        }
        std::sort(group.begin(), group.end(), [&parts](int a, int b) {
            return parts[a].begin < parts[b].begin;
        });
        std::vector<std::uint8_t> joined;
        bool complete = !group.isEmpty();
        quint64 nextOffset = 1;
        quint64 nextPartNumber = 1;
        quint64 advertisedParts = 0;
        bool hasWholeCrc = false;
        std::uint32_t wholeCrc = 0;
        for (int index : group) {
            Part& part = parts[index];
            consumed[index] = true;
            if (part.begin != nextOffset || part.partNumber != nextPartNumber) complete = false;
            if (part.totalParts != 0) {
                if (advertisedParts != 0 && advertisedParts != part.totalParts) complete = false;
                advertisedParts = part.totalParts;
            }
            if (part.hasFileCrc) {
                if (hasWholeCrc && wholeCrc != part.fileCrc) complete = false;
                wholeCrc = part.fileCrc;
                hasWholeCrc = true;
            }
            if (part.end >= part.begin && part.end < kMaxAdvertisedSize)
                nextOffset = part.end + 1;
            ++nextPartNumber;
            joined.insert(joined.end(), part.bytes.begin(), part.bytes.end());
        }
        if (nextOffset != first.totalSize + 1 ||
            (advertisedParts != 0 && advertisedParts != quint64(group.size())) ||
            joined.size() != first.totalSize)
            complete = false;
        if (complete && hasWholeCrc && compression::crc32(joined.data(), joined.size()) != wholeCrc)
            complete = false;

        if (complete) {
            module->resources_.push_back(makeResource(safeName(first.rawName), joined, true));
        } else {
            for (int index : group) {
                const Part& part = parts[index];
                const QString name = safeName(part.rawName) +
                    QStringLiteral(".part%1").arg(part.partNumber, 3, 10, QLatin1Char('0'));
                module->resources_.push_back(makeResource(name, part.bytes, false));
            }
        }
    }
    return module;
}

}  // namespace peare
