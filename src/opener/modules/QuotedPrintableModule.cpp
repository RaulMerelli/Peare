#include "QuotedPrintableModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QFileInfo>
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

bool isLiteral(unsigned char value)
{
    return value == ' ' || value == '\t' ||
           (value >= 33 && value <= 60) || (value >= 62 && value <= 126);
}

bool appendByte(QByteArray* output, char value, QString* error)
{
    if (output->size() == std::numeric_limits<int>::max()) {
        *error = QStringLiteral("Quoted-Printable output exceeds the supported size");
        return false;
    }
    output->append(value);
    return true;
}

bool decode(const QByteArray& input, QByteArray* output, QString* error)
{
    if (!output || !error) return false;
    int lineLength = 0;
    bool trailingWhitespace = false;
    for (int position = 0; position < input.size();) {
        const unsigned char value = static_cast<unsigned char>(input.at(position));
        if (value == '=') {
            if (position + 2 < input.size()) {
                const int high = hexDigit(static_cast<unsigned char>(input.at(position + 1)));
                const int low = hexDigit(static_cast<unsigned char>(input.at(position + 2)));
                if (high >= 0 && low >= 0) {
                    lineLength += 3;
                    if (lineLength > 76) {
                        *error = QStringLiteral("Quoted-Printable line exceeds 76 characters");
                        return false;
                    }
                    trailingWhitespace = false;
                    if (!appendByte(output, char((high << 4) | low), error)) return false;
                    position += 3;
                    continue;
                }
            }
            if (position + 2 < input.size() && input.at(position + 1) == '\r' &&
                input.at(position + 2) == '\n') {
                if (trailingWhitespace || lineLength + 1 > 76) {
                    *error = QStringLiteral("Invalid Quoted-Printable soft line break");
                    return false;
                }
                lineLength = 0;
                trailingWhitespace = false;
                position += 3;
                continue;
            }
            *error = QStringLiteral("Invalid Quoted-Printable escape or soft line break");
            return false;
        }
        if (value == '\r') {
            if (position + 1 >= input.size() || input.at(position + 1) != '\n') {
                *error = QStringLiteral("Quoted-Printable line break must be CRLF");
                return false;
            }
            if (trailingWhitespace || lineLength > 76) {
                *error = QStringLiteral("Invalid Quoted-Printable line ending");
                return false;
            }
            if (!appendByte(output, '\r', error) || !appendByte(output, '\n', error))
                return false;
            lineLength = 0;
            trailingWhitespace = false;
            position += 2;
            continue;
        }
        if (value == '\n' || !isLiteral(value)) {
            *error = QStringLiteral("Invalid literal byte in Quoted-Printable data");
            return false;
        }
        ++lineLength;
        if (lineLength > 76) {
            *error = QStringLiteral("Quoted-Printable line exceeds 76 characters");
            return false;
        }
        trailingWhitespace = value == ' ' || value == '\t';
        if (!appendByte(output, char(value), error)) return false;
        ++position;
    }
    if (trailingWhitespace || lineLength > 76) {
        *error = QStringLiteral("Invalid final Quoted-Printable line");
        return false;
    }
    return true;
}

}  // namespace

bool QuotedPrintableModule::hasExtension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("qp"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("quoted-printable"), Qt::CaseInsensitive) == 0;
}

ModulePtr QuotedPrintableModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr QuotedPrintableModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<QuotedPrintableModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::QUOTED_PRINTABLE;
    module->info_.description = QStringLiteral("MIME Quoted-Printable encoded data");
    if (!file || !file->validate() || file->capacity() > std::numeric_limits<int>::max()) {
        module->info_.error = QStringLiteral("Quoted-Printable input is unavailable or too large");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> bytes = file->readAll();
    const QByteArray input(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
    QByteArray decoded;
    if (!decode(input, &decoded, &module->info_.error))
        return ModulePtr(std::move(module));

    ResourceEntry entry;
    entry.type = QStringLiteral("QUOTED_PRINTABLE_DATA");
    entry.name = QStringLiteral("decoded.bin");
    entry.dataSize = std::size_t(decoded.size());
    entry.format = ModuleFormat::QUOTED_PRINTABLE;
    entry.data = std::move(decoded);
    entry.isEmbeddedFile = true;
    module->resources_.append(std::move(entry));
    return ModulePtr(std::move(module));
}

}  // namespace peare
