#include "BtoaModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <cstdint>
#include <limits>

namespace peare {
namespace {

bool number(const QByteArray& text, int base, std::uint64_t* value)
{
    if (text.isEmpty() || !value) return false;
    std::uint64_t n = 0;
    for (char c : text) {
        int digit = c >= '0' && c <= '9' ? c - '0' :
                    c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                    c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0 || digit >= base ||
            n > (std::numeric_limits<std::uint64_t>::max() - digit) / base) return false;
        n = n * base + digit;
    }
    *value = n;
    return true;
}

QByteArray nextLine(const QByteArray& data, int* position)
{
    const int start = *position;
    int end = data.indexOf('\n', start);
    if (end < 0) end = data.size();
    *position = end < data.size() ? end + 1 : end;
    int length = end - start;
    if (length && data.at(end - 1) == '\r') --length;
    return data.mid(start, length);
}

struct Header {
    bool modern = false;
    int width = 0;
    QByteArray name;
};

bool parseHeader(const QByteArray& line, Header* header)
{
    if (line == "xbtoa Begin") {
        *header = Header();
        return true;
    }
    if (!line.startsWith("xbtoa5 ") || !line.endsWith(" Begin")) return false;
    const int separator = line.indexOf(' ', 7);
    if (separator < 0 || separator + 1 >= line.size() - 6) return false;
    std::uint64_t width = 0;
    if (!number(line.mid(7, separator - 7), 10, &width) || width < 2 ||
        width > std::uint64_t(std::numeric_limits<int>::max())) return false;
    header->modern = true;
    header->width = int(width);
    header->name = line.mid(separator + 1, line.size() - separator - 7);
    return true;
}

bool findHeader(const QByteArray& data, int* position, Header* header)
{
    *position = 0;
    while (*position < data.size() && *position < 64 * 1024) {
        const int start = *position;
        const QByteArray line = nextLine(data, position);
        if (*position > 64 * 1024) return false;
        if (parseHeader(line, header)) return true;
        for (char c : line) {
            const unsigned char b = static_cast<unsigned char>(c);
            if (b < 32 && b != '\t') return false;
        }
        if (*position == start) break;
    }
    return false;
}

struct Checksum {
    std::uint32_t e = 0;
    std::uint32_t s = 0;
    std::uint32_t r = 0;

    void add(unsigned char byte)
    {
        e ^= byte;
        s += std::uint32_t(byte) + 1;
        r = ((r << 1) | (r >> 31)) + byte;
    }
};

bool decode(const QByteArray& data, QByteArray* output, QString* name, QString* error)
{
    Header header;
    int position = 0;
    if (!findHeader(data, &position, &header)) {
        *error = QStringLiteral("btoa header is missing");
        return false;
    }
    *name = QStringLiteral("decoded.bin");
    if (header.modern && header.name != "-") {
        bool safe = header.name != "." && header.name != "..";
        for (char c : header.name) {
            const unsigned char b = static_cast<unsigned char>(c);
            if (b < 32 || b >= 127 || c == '/' || c == '\\' || c == ':') safe = false;
        }
        if (safe) *name = QString::fromLatin1(header.name);
    }

    Checksum checksum;
    std::uint64_t word = 0;
    int digits = 0;
    bool shortLine = false;
    while (position < data.size()) {
        const QByteArray line = nextLine(data, &position);
        if (line.startsWith("xbtoa End ")) {
            const QList<QByteArray> fields = line.simplified().split(' ');
            std::uint64_t size = 0, hexSize = 0, e = 0, s = 0, r = 0;
            if (fields.size() != 11 || fields[2] != "N" || fields[5] != "E" ||
                fields[7] != "S" || fields[9] != "R" ||
                !number(fields[3], 10, &size) || !number(fields[4], 16, &hexSize) ||
                !number(fields[6], 16, &e) || !number(fields[8], 16, &s) ||
                !number(fields[10], 16, &r) || size != hexSize || digits != 0 ||
                e != checksum.e || s != checksum.s || r != checksum.r ||
                size > std::uint64_t(output->size()) ||
                std::uint64_t(output->size()) - size > 3) {
                *error = QStringLiteral("Invalid btoa footer, size or checksum");
                return false;
            }
            for (int i = int(size); i < output->size(); ++i) {
                if (output->at(i) != 0) {
                    *error = QStringLiteral("Invalid btoa padding");
                    return false;
                }
            }
            output->truncate(int(size));
            return true;
        }
        int count = line.size();
        if (header.modern) {
            if (count < 2 || count > header.width || shortLine) {
                *error = QStringLiteral("Invalid btoa line length");
                return false;
            }
            shortLine = count < header.width;
            --count;
        }
        for (int i = 0; i < count; ++i) {
            const unsigned char c = static_cast<unsigned char>(line.at(i));
            if (header.modern) checksum.add(c);
            if ((c == 'z' || (header.modern && c == 'y')) && digits == 0) {
                word = c == 'z' ? 0 : 0x20202020ULL;
            } else if (c >= '!' && c <= 'u') {
                word = word * 85 + (c - '!');
                if (++digits < 5) continue;
                if (word > 0xffffffffULL) {
                    *error = QStringLiteral("btoa tuple exceeds 32 bits");
                    return false;
                }
            } else {
                *error = QStringLiteral("Invalid btoa character or abbreviation");
                return false;
            }
            if (output->size() > std::numeric_limits<int>::max() - 4) {
                *error = QStringLiteral("Decoded btoa data is too large");
                return false;
            }
            for (int shift = 24; shift >= 0; shift -= 8) {
                const unsigned char byte = static_cast<unsigned char>((word >> shift) & 255);
                output->append(char(byte));
                if (!header.modern) checksum.add(byte);
            }
            word = 0;
            digits = 0;
        }
        if (header.modern && static_cast<unsigned char>(line.at(count)) !=
            static_cast<unsigned char>('!' + checksum.s % 85)) {
            *error = QStringLiteral("Invalid btoa line checksum");
            return false;
        }
    }
    *error = QStringLiteral("btoa footer is missing");
    return false;
}

}  // namespace

bool BtoaModule::hasHeader(const QByteArray& data)
{
    int position = 0;
    Header header;
    return findHeader(data, &position, &header);
}

ModulePtr BtoaModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr BtoaModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<BtoaModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BTOA;
    module->info_.description = QStringLiteral("btoa encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("btoa input is unavailable or too large");
        return ModulePtr(std::move(module));
    }
    const std::vector<std::uint8_t> bytes = file->readAll();
    if (bytes.size() != file->capacity()) {
        module->info_.error = QStringLiteral("Unable to read btoa input");
        return ModulePtr(std::move(module));
    }
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    QString name;
    if (!decode(input, &decoded, &name, &module->info_.error))
        return ModulePtr(std::move(module));
    ResourceEntry entry;
    entry.type = QStringLiteral("BTOA_DATA");
    entry.name = name;
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::BTOA;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
