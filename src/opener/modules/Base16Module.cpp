#include "Base16Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QFileInfo>
#include <limits>
#include <vector>

namespace peare {
namespace {

int decodeDigit(unsigned char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    if (input.size() % 2 != 0) {
        *error = QStringLiteral("Base16 input must contain an even number of digits");
        return false;
    }
    for (int position = 0; position < input.size(); position += 2) {
        const int high = decodeDigit(static_cast<unsigned char>(input.at(position)));
        const int low = decodeDigit(static_cast<unsigned char>(input.at(position + 1)));
        if (high < 0 || low < 0) {
            *error = QStringLiteral("Invalid character in Base16 data");
            return false;
        }
        if (output->size() == std::numeric_limits<int>::max()) {
            *error = QStringLiteral("Base16 output exceeds the supported size");
            return false;
        }
        output->append(char((high << 4) | low));
    }
    return true;
}

}  // namespace

bool Base16Module::hasExtension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("base16"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("hexbytes"), Qt::CaseInsensitive) == 0;
}

ModulePtr Base16Module::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr Base16Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Base16Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BASE16;
    module->info_.description = QStringLiteral("Base16 encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Base16 input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("BASE16_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::BASE16;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
