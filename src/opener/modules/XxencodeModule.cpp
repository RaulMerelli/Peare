#include "XxencodeModule.h"
#include "Compat.h"

#include <QBuffer>
#include <QFile>
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

namespace peare {
namespace {

const char kAlphabet[] = "+-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
const qsizetype kMaxLineLength = 64 * 1024;

class TextLineReader {
public:
    explicit TextLineReader(QIODevice& input)
        : input_(input), position_(0), endOfInput_(false), skipLf_(false) {}

    bool readLine(QByteArray* line)
    {
        if (!line) return false;
        line->clear();
        for (;;) {
            if (position_ == buffer_.size()) {
                if (endOfInput_) return !line->isEmpty();
                buffer_ = input_.read(64 * 1024);
                position_ = 0;
                if (buffer_.isEmpty()) {
                    endOfInput_ = true;
                    continue;
                }
                if (skipLf_ && buffer_.at(0) == '\n') position_ = 1;
                skipLf_ = false;
            }

            const qsizetype cr = buffer_.indexOf('\r', position_);
            const qsizetype lf = buffer_.indexOf('\n', position_);
            qsizetype delimiter = -1;
            if (cr >= 0 && lf >= 0) delimiter = qMin(cr, lf);
            else delimiter = qMax(cr, lf);
            if (delimiter >= 0) {
                const qsizetype count = delimiter - position_;
                if (line->size() + count > kMaxLineLength) return false;
                line->append(buffer_.constData() + position_, count);
                const char newline = buffer_.at(delimiter);
                position_ = delimiter + 1;
                if (newline == '\r') {
                    if (position_ < buffer_.size()) {
                        if (buffer_.at(position_) == '\n') ++position_;
                    } else {
                        skipLf_ = true;
                    }
                }
                return true;
            }

            const qsizetype count = buffer_.size() - position_;
            if (line->size() + count > kMaxLineLength) return false;
            line->append(buffer_.constData() + position_, count);
            position_ = buffer_.size();
        }
    }

private:
    QIODevice& input_;
    QByteArray buffer_;
    qsizetype position_;
    bool endOfInput_;
    bool skipLf_;
};

bool readLine(TextLineReader& input, QByteArray* line)
{
    return input.readLine(line);
}

QString cleanName(const QByteArray& encodedName)
{
    QByteArray name = encodedName.mid(std::max(encodedName.lastIndexOf('/'),
                                                encodedName.lastIndexOf('\\')) + 1).trimmed();
    QString result = QString::fromLocal8Bit(name);
    const QString invalid = QStringLiteral("<>:\"|?*");
    for (QChar& character : result) {
        if (character.unicode() < 0x20 || invalid.contains(character))
            character = QLatin1Char('_');
    }
    if (result.isEmpty() || result == QStringLiteral(".") || result == QStringLiteral(".."))
        return QStringLiteral("xxe_payload");
    return result;
}

bool parseHeader(const QByteArray& line, QByteArray* name)
{
    if (!name || !line.startsWith("begin ")) return false;
    const qsizetype modeStart = 6;
    const qsizetype modeEnd = line.indexOf(' ', modeStart);
    if (modeEnd - modeStart < 3 || modeEnd - modeStart > 4 || modeEnd + 1 >= line.size())
        return false;
    for (qsizetype i = modeStart; i < modeEnd; ++i)
        if (line.at(i) < '0' || line.at(i) > '7') return false;
    *name = line.mid(modeEnd + 1).trimmed();
    return !name->isEmpty();
}

bool readAlphabet(TextLineReader& input, QByteArray* alphabet)
{
    if (!alphabet) return false;
    QByteArray first;
    QByteArray second;
    if (!readLine(input, &first) || !readLine(input, &second) ||
        first.size() != 32 || second.size() != 32)
        return false;
    *alphabet = first + second;
    std::array<bool, 256> seen{};
    for (char value : *alphabet) {
        const unsigned char byte = static_cast<unsigned char>(value);
        if (byte < 0x20 || byte > 0x7e || seen[byte]) return false;
        seen[byte] = true;
    }
    return true;
}

int decodeValue(unsigned char value, const QByteArray& alphabet)
{
    const qsizetype index = alphabet.indexOf(char(value));
    return index < 0 ? -1 : int(index);
}

bool decodeLine(const QByteArray& line, const QByteArray& alphabet, QByteArray* output,
                bool* distinctive)
{
    if (!output || !distinctive || line.isEmpty()) return false;
    const int count = decodeValue(static_cast<unsigned char>(line.at(0)), alphabet);
    if (count < 0 || count > 45) return false;
    const qsizetype encodedSize = 1 + 4 * ((count + 2) / 3);
    if (line.size() != encodedSize) return false;
    for (char value : line) {
        if (decodeValue(static_cast<unsigned char>(value), alphabet) < 0) return false;
        if (value >= 'a' && value <= 'z') *distinctive = true;
    }
    if (count == 0) return true;

    int decoded = 0;
    for (qsizetype offset = 1; offset < line.size(); offset += 4) {
        int v[4];
        for (int i = 0; i < 4; ++i)
            v[i] = decodeValue(static_cast<unsigned char>(line.at(offset + i)), alphabet);
        output->append(char((v[0] << 2) | (v[1] >> 4)));
        if (decoded + 1 < count)
            output->append(char((v[1] << 4) | (v[2] >> 2)));
        if (decoded + 2 < count)
            output->append(char((v[2] << 6) | v[3]));
        decoded += std::min(3, count - decoded);
        if (decoded == count) {
            const int remainder = count % 3;
            if ((remainder == 1 && (v[1] & 0x0f) != 0) ||
                (remainder == 2 && (v[2] & 0x03) != 0))
                return false;
        }
    }
    return decoded == count;
}

bool findHeader(TextLineReader& input, QByteArray* name, QByteArray* alphabet, bool* sawTable)
{
    if (!name || !alphabet || !sawTable) return false;
    *sawTable = false;
    QByteArray line;
    while (readLine(input, &line)) {
        if (line == "table") {
            if (!readAlphabet(input, alphabet)) return false;
            *sawTable = true;
            continue;
        }
        if (parseHeader(line, name)) return true;
    }
    return false;
}

}  // namespace

ModulePtr XxencodeModule::failure(const QString& path, const QString& message)
{
    auto module = peare::makeUnique<XxencodeModule>();
    module->info_.filePath = path;
    module->info_.format = ModuleFormat::XXE;
    module->info_.description = QStringLiteral("XXencoded file");
    module->info_.error = message;
    return module;
}

bool XxencodeModule::hasHeader(const QByteArray& data, bool requireDistinctive)
{
    QBuffer input;
    input.setData(data);
    if (!input.open(QIODevice::ReadOnly)) return false;
    TextLineReader lines(input);
    QByteArray name;
    QByteArray alphabet = QByteArray(kAlphabet, 64);
    bool sawTable = false;
    if (!findHeader(lines, &name, &alphabet, &sawTable)) return false;
    QByteArray line;
    QByteArray decoded;
    bool distinctive = sawTable;
    while (readLine(lines, &line)) {
        if (line == "end") return !requireDistinctive || distinctive;
        if (!decodeLine(line, alphabet, &decoded, &distinctive)) return false;
        if (line.size() == 1 && line.at(0) == '+' &&
            alphabet == QByteArray(kAlphabet, 64)) {
            distinctive = true;
            return !requireDistinctive || distinctive;
        }
        if (requireDistinctive && distinctive) return true;
        if (!requireDistinctive && line.size() > 1) return true;
    }
    return false;
}

ModulePtr XxencodeModule::open(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return failure(filePath, file.errorString());

    auto module = peare::makeUnique<XxencodeModule>();
    module->info_.filePath = filePath;
    module->info_.format = ModuleFormat::XXE;
    module->info_.description = QStringLiteral("XXencoded file");

    TextLineReader lines(file);
    QByteArray alphabet = QByteArray(kAlphabet, 64);
    QByteArray line;
    bool foundBlock = false;
    while (readLine(lines, &line)) {
        QByteArray name;
        if (line == "table") {
            if (!readAlphabet(lines, &alphabet)) {
                module->info_.error = QStringLiteral("Invalid XXencode translation table");
                return module;
            }
            continue;
        }
        if (!parseHeader(line, &name)) continue;
        foundBlock = true;

        QByteArray payload;
        bool sawTerminator = false;
        while (readLine(lines, &line)) {
            if (line == "end") {
                sawTerminator = true;
                break;
            }
            bool distinctive = false;
            QByteArray decoded;
            if (!decodeLine(line, alphabet, &decoded, &distinctive)) {
                module->info_.error = QStringLiteral("Invalid XXencode data line");
                return module;
            }
            if (line.size() == 1 && decodeValue(static_cast<unsigned char>(line.at(0)), alphabet) == 0)
            {
                QByteArray endLine;
                sawTerminator = readLine(lines, &endLine) && endLine == "end";
                break;
            }
            payload += decoded;
        }
        if (!sawTerminator) {
            module->info_.error = QStringLiteral("XXencode end marker is missing");
            return module;
        }

        ResourceEntry entry;
        entry.name = cleanName(name);
        entry.type = QStringLiteral("XXE_FILE");
        entry.format = ModuleFormat::XXE;
        entry.isEmbeddedFile = true;
        entry.dataSize = quint64(payload.size());
        entry.content = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(payload.constData()),
            std::size_t(payload.size()));
        entry.hierarchyPath = QStringList() << entry.name;
        module->resources_.push_back(std::move(entry));
    }
    if (!foundBlock)
        module->info_.error = QStringLiteral("Invalid XXencode begin header");
    return module;
}

ModulePtr XxencodeModule::open(const QByteArray& data, const QString& logicalName)
{
    QBuffer input;
    input.setData(data);
    if (!input.open(QIODevice::ReadOnly)) return failure(logicalName, input.errorString());

    auto module = peare::makeUnique<XxencodeModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::XXE;
    module->info_.description = QStringLiteral("XXencoded file");

    TextLineReader lines(input);
    QByteArray alphabet = QByteArray(kAlphabet, 64);
    QByteArray line;
    bool foundBlock = false;
    while (readLine(lines, &line)) {
        QByteArray name;
        if (line == "table") {
            if (!readAlphabet(lines, &alphabet)) {
                module->info_.error = QStringLiteral("Invalid XXencode translation table");
                return module;
            }
            continue;
        }
        if (!parseHeader(line, &name)) continue;
        foundBlock = true;
        QByteArray payload;
        bool sawTerminator = false;
        while (readLine(lines, &line)) {
            if (line == "end") {
                sawTerminator = true;
                break;
            }
            bool distinctive = false;
            QByteArray decoded;
            if (!decodeLine(line, alphabet, &decoded, &distinctive)) {
                module->info_.error = QStringLiteral("Invalid XXencode data line");
                return module;
            }
            if (line.size() == 1 && decodeValue(static_cast<unsigned char>(line.at(0)), alphabet) == 0)
            {
                QByteArray endLine;
                sawTerminator = readLine(lines, &endLine) && endLine == "end";
                break;
            }
            payload += decoded;
        }
        if (!sawTerminator) {
            module->info_.error = QStringLiteral("XXencode end marker is missing");
            return module;
        }
        ResourceEntry entry;
        entry.name = cleanName(name);
        entry.type = QStringLiteral("XXE_FILE");
        entry.format = ModuleFormat::XXE;
        entry.isEmbeddedFile = true;
        entry.dataSize = quint64(payload.size());
        entry.content = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(payload.constData()),
            std::size_t(payload.size()));
        entry.hierarchyPath = QStringList() << entry.name;
        module->resources_.push_back(std::move(entry));
    }
    if (!foundBlock)
        module->info_.error = QStringLiteral("Invalid XXencode begin header");
    return module;
}

}  // namespace peare
