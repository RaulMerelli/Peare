#include "Base32Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QFileInfo>
#include <limits>
#include <vector>

namespace peare {
namespace {

int decodeDigit(unsigned char value, bool base32Hex)
{
    if (base32Hex) {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'A' && value <= 'V') return value - 'A' + 10;
        if (value >= 'a' && value <= 'v') return value - 'a' + 10;
        return -1;
    }
    if (value >= 'A' && value <= 'Z') return value - 'A';
    if (value >= 'a' && value <= 'z') return value - 'a';
    if (value >= '2' && value <= '7') return value - '2' + 26;
    return -1;
}

bool decode(const QByteArray& input, bool base32Hex, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    quint32 accumulator = 0;
    int bitCount = 0;
    int symbolCount = 0;
    int paddingCount = 0;
    bool paddingStarted = false;

    for (int position = 0; position < input.size(); ++position) {
        const unsigned char value = static_cast<unsigned char>(input.at(position));
        if (value == '=') {
            paddingStarted = true;
            ++paddingCount;
            continue;
        }
        const int digit = decodeDigit(value, base32Hex);
        if (digit < 0 || paddingStarted) {
            *error = QStringLiteral("Invalid character or data after Base32 padding");
            return false;
        }

        accumulator = (accumulator << 5) | quint32(digit);
        bitCount += 5;
        ++symbolCount;
        if (bitCount >= 8) {
            bitCount -= 8;
            if (output->size() == std::numeric_limits<int>::max()) {
                *error = QStringLiteral("Base32 output exceeds the supported size");
                return false;
            }
            output->append(char((accumulator >> bitCount) & 0xff));
            accumulator &= bitCount == 0 ? 0U : ((1U << bitCount) - 1U);
        }
    }

    const int remainder = symbolCount % 8;
    int expectedPadding = 0;
    switch (remainder) {
    case 0: break;
    case 2: expectedPadding = 6; break;
    case 4: expectedPadding = 4; break;
    case 5: expectedPadding = 3; break;
    case 7: expectedPadding = 1; break;
    default:
        *error = QStringLiteral("Invalid Base32 final quantum");
        return false;
    }
    if (paddingCount != 0 &&
        ((remainder + (paddingCount % 8)) % 8 != 0 || paddingCount != expectedPadding)) {
        *error = QStringLiteral("Invalid Base32 padding");
        return false;
    }
    if (accumulator != 0) {
        *error = QStringLiteral("Nonzero unused bits in final Base32 quantum");
        return false;
    }
    return true;
}

}  // namespace

bool Base32Module::hasExtension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("base32"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("base32hex"), Qt::CaseInsensitive) == 0;
}

ModulePtr Base32Module::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr Base32Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Base32Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BASE32;
    module->info_.description = QStringLiteral("Base32 encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Base32 input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    const bool base32Hex = QFileInfo(logicalName).suffix().compare(
        QStringLiteral("base32hex"), Qt::CaseInsensitive) == 0;
    if (!decode(input, base32Hex, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("BASE32_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::BASE32;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
