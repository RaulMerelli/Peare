#include "Ascii85Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <cstdint>
#include <limits>
#include <vector>

namespace peare {
namespace {

bool isWhitespace(char value)
{
    return value == 0 || value == '\t' || value == '\n' || value == '\f' ||
           value == '\r' || value == ' ';
}

bool hasAdobePrefix(const QByteArray& input, int* start)
{
    if (!start) return false;
    int position = 0;
    while (position < input.size() && isWhitespace(input.at(position))) ++position;
    if (position + 2 > input.size() || input.at(position) != '<' ||
        input.at(position + 1) != '~')
        return false;
    *start = position + 2;
    return true;
}

bool appendWord(QByteArray* output, std::uint64_t word, int count)
{
    if (!output || count < 0 || output->size() >
            std::numeric_limits<int>::max() - count)
        return false;
    for (int i = 0; i < count; ++i) {
        const int shift = 24 - 8 * i;
        output->append(char((word >> shift) & 0xff));
    }
    return true;
}

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    int position = 0;
    while (position < input.size() && isWhitespace(input.at(position))) ++position;
    if (position + 1 < input.size() && input.at(position) == '<' &&
        input.at(position + 1) == '~')
        position += 2;

    std::uint64_t word = 0;
    int digits = 0;
    bool terminated = false;
    for (; position < input.size(); ++position) {
        const unsigned char value = static_cast<unsigned char>(input.at(position));
        if (isWhitespace(char(value))) continue;
        if (value == '~') {
            if (position + 1 >= input.size() || input.at(position + 1) != '>') {
                *error = QStringLiteral("Invalid Adobe ASCII85 end marker");
                return false;
            }
            position += 2;
            terminated = true;
            break;
        }
        if (value == 'z') {
            if (digits != 0 || !appendWord(output, 0, 4)) {
                *error = QStringLiteral("Invalid Adobe ASCII85 zero abbreviation");
                return false;
            }
            continue;
        }
        if (value < '!' || value > 'u') {
            *error = QStringLiteral("Invalid character in Adobe ASCII85 data");
            return false;
        }

        word = word * 85 + (value - '!');
        if (++digits == 5) {
            if (word > 0xffffffffULL || !appendWord(output, word, 4)) {
                *error = QStringLiteral("Adobe ASCII85 tuple exceeds 32 bits");
                return false;
            }
            word = 0;
            digits = 0;
        }
    }

    if (!terminated) {
        *error = QStringLiteral("Adobe ASCII85 end marker is missing");
        return false;
    }
    for (; position < input.size(); ++position) {
        if (!isWhitespace(input.at(position))) {
            *error = QStringLiteral("Unexpected data after Adobe ASCII85 end marker");
            return false;
        }
    }

    if (digits == 1) {
        *error = QStringLiteral("Adobe ASCII85 final tuple has one digit");
        return false;
    }
    if (digits > 1) {
        const int outputCount = digits - 1;
        while (digits < 5) {
            word = word * 85 + 84;
            ++digits;
        }
        if (word > 0xffffffffULL || !appendWord(output, word, outputCount)) {
            *error = QStringLiteral("Adobe ASCII85 final tuple exceeds 32 bits");
            return false;
        }
    }
    return true;
}

}  // namespace

bool Ascii85Module::hasHeader(const QByteArray& data)
{
    int start = 0;
    return hasAdobePrefix(data, &start);
}

ModulePtr Ascii85Module::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr Ascii85Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Ascii85Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::ASCII85;
    module->info_.description = QStringLiteral("Adobe ASCII85 encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Adobe ASCII85 input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("ASCII85_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::ASCII85;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
