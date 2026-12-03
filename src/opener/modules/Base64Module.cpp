#include "Base64Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QFileInfo>
#include <limits>
#include <vector>

namespace peare {
namespace {

int decodeDigit(unsigned char value, bool* standardAlphabet, bool* urlAlphabet)
{
    if (value >= 'A' && value <= 'Z') return value - 'A';
    if (value >= 'a' && value <= 'z') return value - 'a' + 26;
    if (value >= '0' && value <= '9') return value - '0' + 52;
    if (value == '+') {
        *standardAlphabet = true;
        return 62;
    }
    if (value == '/') {
        *standardAlphabet = true;
        return 63;
    }
    if (value == '-') {
        *urlAlphabet = true;
        return 62;
    }
    if (value == '_') {
        *urlAlphabet = true;
        return 63;
    }
    return -1;
}

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    quint32 accumulator = 0;
    int bitCount = 0;
    int symbolCount = 0;
    int paddingCount = 0;
    bool paddingStarted = false;
    bool standardAlphabet = false;
    bool urlAlphabet = false;

    for (int position = 0; position < input.size(); ++position) {
        const unsigned char value = static_cast<unsigned char>(input.at(position));
        if (value == '=') {
            paddingStarted = true;
            ++paddingCount;
            continue;
        }
        const int digit = decodeDigit(value, &standardAlphabet, &urlAlphabet);
        if (digit < 0 || paddingStarted) {
            *error = QStringLiteral("Invalid character or data after Base64 padding");
            return false;
        }
        if (standardAlphabet && urlAlphabet) {
            *error = QStringLiteral("Base64 alphabets cannot be mixed");
            return false;
        }

        accumulator = (accumulator << 6) | quint32(digit);
        bitCount += 6;
        ++symbolCount;
        if (bitCount >= 8) {
            bitCount -= 8;
            if (output->size() == std::numeric_limits<int>::max()) {
                *error = QStringLiteral("Base64 output exceeds the supported size");
                return false;
            }
            output->append(char((accumulator >> bitCount) & 0xff));
            accumulator &= bitCount == 0 ? 0U : ((1U << bitCount) - 1U);
        }
    }

    const int remainder = symbolCount % 4;
    if (remainder == 1 || (paddingCount != 0 &&
        ((remainder + (paddingCount % 4)) % 4 != 0 ||
         (remainder == 2 && paddingCount != 2) ||
         (remainder == 3 && paddingCount != 1) ||
         remainder == 0))) {
        *error = QStringLiteral("Invalid Base64 padding or final quantum");
        return false;
    }
    if (accumulator != 0) {
        *error = QStringLiteral("Nonzero unused bits in final Base64 quantum");
        return false;
    }
    return true;
}

}  // namespace

bool Base64Module::hasExtension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("base64"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("base64url"), Qt::CaseInsensitive) == 0;
}

ModulePtr Base64Module::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr Base64Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Base64Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BASE64;
    module->info_.description = QStringLiteral("Base64 encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Base64 input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("BASE64_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::BASE64;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
