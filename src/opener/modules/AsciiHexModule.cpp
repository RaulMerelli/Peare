#include "AsciiHexModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <limits>
#include <vector>

namespace peare {
namespace {

int hexDigit(unsigned char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

bool isWhitespace(unsigned char value)
{
    return value == 0 || value == '\t' || value == '\n' || value == '\f' ||
           value == '\r' || value == ' ';
}

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    int high = -1;
    int position = 0;
    bool terminated = false;
    for (; position < input.size(); ++position) {
        const unsigned char value = static_cast<unsigned char>(input.at(position));
        if (isWhitespace(value)) continue;
        if (value == '>') {
            if (high >= 0) {
                if (output->size() == std::numeric_limits<int>::max()) {
                    *error = QStringLiteral("Adobe ASCIIHex output exceeds the supported size");
                    return false;
                }
                output->append(char(high << 4));
            }
            terminated = true;
            ++position;
            break;
        }
        const int nibble = hexDigit(value);
        if (nibble < 0) {
            *error = QStringLiteral("Invalid character in Adobe ASCIIHex data");
            return false;
        }
        if (high < 0) {
            high = nibble;
        } else {
            if (output->size() == std::numeric_limits<int>::max()) {
                *error = QStringLiteral("Adobe ASCIIHex output exceeds the supported size");
                return false;
            }
            output->append(char((high << 4) | nibble));
            high = -1;
        }
    }
    if (!terminated) {
        *error = QStringLiteral("Adobe ASCIIHex end marker is missing");
        return false;
    }
    for (; position < input.size(); ++position) {
        if (!isWhitespace(static_cast<unsigned char>(input.at(position)))) {
            *error = QStringLiteral("Unexpected data after Adobe ASCIIHex end marker");
            return false;
        }
    }
    return true;
}

}  // namespace

ModulePtr AsciiHexModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr AsciiHexModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<AsciiHexModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::ASCIIHEX;
    module->info_.description = QStringLiteral("Adobe ASCIIHex encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Adobe ASCIIHex input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("ASCIIHEX_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::ASCIIHEX;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
