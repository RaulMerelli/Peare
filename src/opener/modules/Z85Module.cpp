#include "Z85Module.h"
#include "Compat.h"

#include <QFileInfo>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace peare {
namespace {

const char alphabet[] =
    "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/*?&<>()[]{}@%$#";

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (input.size() % 5 != 0) {
        *error = QStringLiteral("Z85 input length must be divisible by five");
        return false;
    }
    unsigned char digits[256];
    std::memset(digits, 0xff, sizeof(digits));
    for (int i = 0; i < 85; ++i)
        digits[static_cast<unsigned char>(alphabet[i])] = static_cast<unsigned char>(i);
    output->reserve(input.size() / 5 * 4);
    for (int position = 0; position < input.size(); position += 5) {
        std::uint64_t word = 0;
        for (int i = 0; i < 5; ++i) {
            const unsigned char digit = digits[static_cast<unsigned char>(input.at(position + i))];
            if (digit == 0xff) {
                *error = QStringLiteral("Invalid character in Z85 data");
                return false;
            }
            word = word * 85 + digit;
        }
        if (word > 0xffffffffULL) {
            *error = QStringLiteral("Z85 tuple exceeds 32 bits");
            return false;
        }
        for (int shift = 24; shift >= 0; shift -= 8)
            output->append(char((word >> shift) & 255));
    }
    return true;
}

}  // namespace

bool Z85Module::hasExtension(const QString& sourceName)
{
    return QFileInfo(sourceName).suffix().compare(QStringLiteral("z85"), Qt::CaseInsensitive) == 0;
}

ModulePtr Z85Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Z85Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::Z85;
    module->info_.description = QStringLiteral("ZeroMQ Z85 encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Z85 input is unavailable or too large");
        return ModulePtr(std::move(module));
    }
    const std::vector<std::uint8_t> bytes = file->readAll();
    if (bytes.size() != file->capacity()) {
        module->info_.error = QStringLiteral("Unable to read Z85 input");
        return ModulePtr(std::move(module));
    }
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("Z85_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::Z85;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
