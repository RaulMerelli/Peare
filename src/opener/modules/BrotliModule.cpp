#include "BrotliModule.h"
#include "Compat.h"

#include "../fs/DiscStore.h"
#include "../fs/QFileByteStore.h"
#include "../../decoder/font/third_party/brotli/c/include/brotli/decode.h"

#include <QFileInfo>

#include <algorithm>
#include <limits>
#include <memory>
#include <vector>

namespace peare {
namespace {

QString payloadName(const QString& logicalName)
{
    QString name = QFileInfo(logicalName).fileName();
    if (name.endsWith(QStringLiteral(".br"), Qt::CaseInsensitive)) name.chop(3);
    return name.isEmpty() ? QStringLiteral("brotli_payload") : name;
}

bool decompress(const std::vector<std::uint8_t>& input,
                std::vector<std::uint8_t>* output)
{
    if (!output || input.empty()) return false;
    std::unique_ptr<BrotliDecoderState, void (*)(BrotliDecoderState*)> state(
        BrotliDecoderCreateInstance(nullptr, nullptr, nullptr),
        BrotliDecoderDestroyInstance);
    if (!state) return false;

    std::size_t availableInput = input.size();
    const std::uint8_t* nextInput = input.data();
    std::size_t totalOutput = 0;
    std::vector<std::uint8_t> decoded;
    std::vector<std::uint8_t> chunk(64 * 1024);
    bool valid = false;

    for (;;) {
        std::size_t availableOutput = chunk.size();
        std::uint8_t* nextOutput = chunk.data();
        const std::size_t oldInput = availableInput;
        const std::size_t oldOutput = totalOutput;
        const BrotliDecoderResult result = BrotliDecoderDecompressStream(
            state.get(), &availableInput, &nextInput, &availableOutput, &nextOutput,
            &totalOutput);
        const std::size_t produced = chunk.size() - availableOutput;
        if (produced > decoded.max_size() - decoded.size()) break;
        decoded.insert(decoded.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(produced));

        if (result == BROTLI_DECODER_RESULT_SUCCESS) {
            valid = availableInput == 0;
            break;
        }
        if (result == BROTLI_DECODER_RESULT_ERROR ||
            (result == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT && availableInput == 0) ||
            (oldInput == availableInput && oldOutput == totalOutput))
            break;
    }

    if (!valid) return false;
    output->swap(decoded);
    return true;
}

} // namespace

bool BrotliModule::hasSupportedExtension(const QString& name)
{
    return QFileInfo(name).suffix().compare(QStringLiteral("br"), Qt::CaseInsensitive) == 0;
}

std::unique_ptr<BrotliModule> BrotliModule::open(const QString& filePath)
{
    const fs::ByteStorePtr source = std::make_shared<fs::QFileByteStore>(filePath);
    if (!source->validate()) {
        auto module = peare::makeUnique<BrotliModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::BROTLI;
        module->info_.error = QStringLiteral("Could not read Brotli input");
        return module;
    }
    return open(source, filePath);
}

std::unique_ptr<BrotliModule> BrotliModule::open(const fs::ByteStorePtr& source,
                                                 const QString& logicalName)
{
    if (!source || source->capacity() < 0 ||
        std::uint64_t(source->capacity()) > std::numeric_limits<std::size_t>::max()) {
        auto module = peare::makeUnique<BrotliModule>();
        module->info_.filePath = logicalName;
        module->info_.format = ModuleFormat::BROTLI;
        module->info_.error = QStringLiteral("Invalid Brotli byte source");
        return module;
    }
    return open(source->readAll(), logicalName);
}

std::unique_ptr<BrotliModule> BrotliModule::open(const QByteArray& data,
                                                 const QString& logicalName)
{
    const auto* begin = reinterpret_cast<const std::uint8_t*>(data.constData());
    return open(std::vector<std::uint8_t>(begin, begin + data.size()), logicalName);
}

std::unique_ptr<BrotliModule> BrotliModule::open(std::vector<std::uint8_t> data,
                                                 const QString& logicalName)
{
    auto module = peare::makeUnique<BrotliModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::BROTLI;
    module->info_.description = QStringLiteral("Brotli compressed stream");

    std::vector<std::uint8_t> decoded;
    if (!decompress(data, &decoded)) {
        module->info_.error = QStringLiteral("Invalid, truncated, or trailing Brotli data");
        return module;
    }

    ResourceEntry entry;
    entry.type = QStringLiteral("BROTLI_FILE");
    entry.name = payloadName(logicalName);
    entry.language = QStringLiteral("neutral");
    entry.dataSize = quint64(decoded.size());
    entry.format = ModuleFormat::BROTLI;
    entry.hierarchyPath = QStringList() << entry.name;
    entry.isEmbeddedFile = true;
    entry.content = std::make_shared<fs::MemoryStore>(std::move(decoded));
    module->resources_.push_back(std::move(entry));
    return module;
}

} // namespace peare
