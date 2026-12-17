#include "LittleFsModule.h"
#include "Compat.h"
#include "../fs/LittleFsReader.h"
#include "../fs/QFileByteStore.h"

#include <QFile>
#include <cstring>
#include <utility>

namespace peare {
namespace {

class FileView final : public fs::IByteStore {
public:
    explicit FileView(QFile& file) : file_(file) {}
    std::int64_t capacity() const override { return file_.size(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || count <= 0 || !dst || !file_.seek(pos)) return 0;
        return static_cast<int>(std::max<qint64>(0, file_.read(reinterpret_cast<char*>(dst), count)));
    }
private:
    QFile& file_;
};

}  // namespace

bool LittleFsModule::hasHeader(const QByteArray& data) {
    std::uint32_t blockSize = 0, blockCount = 0;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.constData());
    return fs::LittleFsReader::findLegacySuperblock(bytes, std::size_t(data.size()), &blockSize, &blockCount) ||
        fs::LittleFsReader::findSuperblock(
            bytes, std::size_t(data.size()), &blockSize, &blockCount);
}

bool LittleFsModule::hasAlternateHeader(const fs::ByteStorePtr& disc) {
    std::uint32_t blockSize = 0, blockCount = 0;
    return fs::LittleFsReader::findAlternateSuperblock(disc, &blockSize, &blockCount);
}

bool LittleFsModule::hasFileHeader(QFile& file) {
    const QByteArray prefix = file.peek(16);
    if (prefix.size() < 16) return false;
    const qint64 position = file.pos();
    const auto view = std::make_shared<FileView>(file);
    std::uint32_t blockSize = 0, blockCount = 0;
    const bool found = fs::LittleFsReader::findAlternateSuperblock(view, &blockSize, &blockCount);
    file.seek(position);
    return found;
}

ModulePtr LittleFsModule::open(const fs::ByteStorePtr& disc, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<LittleFsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::LITTLEFS;
    module->info_.description = QStringLiteral("LittleFS volume");
    auto reader = std::make_shared<fs::LittleFsReader>(disc);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    std::vector<fs::DiscEntry> entries;
    std::vector<fs::ByteStorePtr> contents;
    if (!reader->listWithContent(subPath.toStdString(), &entries, &contents)) {
        module->info_.error = QStringLiteral("Invalid LittleFS directory");
        return ModulePtr(std::move(module));
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const fs::DiscEntry& item = entries[i];
        ResourceEntry entry;
        entry.name = QString::fromUtf8(item.name.c_str());
        entry.language = QStringLiteral("neutral");
        entry.format = ModuleFormat::LITTLEFS;
        if (item.isDirectory) {
            entry.type = QStringLiteral("LITTLEFS_DIR");
            entry.isDirectory = true;
            entry.containerSubPath = subPath.isEmpty() ? entry.name : subPath + QLatin1Char('/') + entry.name;
            entry.content = disc;
        } else {
            entry.type = QStringLiteral("LITTLEFS_FILE");
            entry.isEmbeddedFile = true;
            entry.dataSize = quint64(item.length);
            entry.content = contents[i];
            if (!entry.content) {
                module->info_.error = QStringLiteral("Invalid LittleFS file data");
                module->resources_.clear();
                return ModulePtr(std::move(module));
            }
        }
        module->resources_.push_back(std::move(entry));
    }
    return ModulePtr(std::move(module));
}

ModulePtr LittleFsModule::open(const QString& path) {
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::ReadOnly)) {
        auto module = peare::makeUnique<LittleFsModule>();
        module->info_.filePath = path;
        module->info_.format = ModuleFormat::LITTLEFS;
        module->info_.error = file->errorString();
        return ModulePtr(std::move(module));
    }
    const qint64 size = file->size();
    uchar* mapped = size > 0 ? file->map(0, size) : nullptr;
    fs::ByteStorePtr disc;
    if (mapped) {
        disc = std::make_shared<fs::ExternalStore>(mapped, size, std::static_pointer_cast<void>(file));
    } else {
        disc = std::make_shared<fs::QFileByteStore>(path);
    }
    return open(disc, path);
}

}  // namespace peare
