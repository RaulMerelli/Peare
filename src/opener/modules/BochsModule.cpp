#include "BochsModule.h"
#include "Compat.h"
#include "../fs/BochsDisk.h"
#include "../fs/PartitionTable.h"
#include "../fs/QFileByteStore.h"
#include "../fs/QcowDisk.h"
#include "../fs/VdiDisk.h"
#include "../fs/VhdDisk.h"
#include "../fs/VhdxDisk.h"
#include "../fs/VmdkDisk.h"

#include <QDir>
#include <QFileInfo>
#include <cstring>
#include <set>
#include <utility>

namespace peare {
namespace {

fs::ByteStorePtr openBase(const QString& path, const fs::ByteStorePtr& file,
                          QStringList* paths, std::string* error) {
    const auto head = file->readRange(0, 68);
    const auto starts = [&](const char* magic, std::size_t length) {
        return head.size() >= length && std::memcmp(head.data(), magic, length) == 0;
    };
    if (starts("QFI\xfb", 4)) return fs::openQcowDisk(file, error);
    if (starts("vhdxfile", 8)) return fs::openVhdxDisk(file, error);
    if (head.size() >= 68 && head[64] == 0x7f && head[65] == 0x10 &&
        head[66] == 0xda && head[67] == 0xbe) return fs::openVdiDisk(file, error);
    if (starts("KDMV", 4) || starts("# Disk DescriptorFile", 21)) {
        const auto extent = [&](const std::string& name) -> fs::ByteStorePtr {
            const QString text = QString::fromUtf8(name.data(), int(name.size()));
            if (text.isEmpty() || text.startsWith(QStringLiteral("//")) ||
                text.startsWith(QStringLiteral("\\\\")) || text.contains(QStringLiteral("://")))
                return nullptr;
            const QString sibling = QDir(QFileInfo(path).absolutePath()).absoluteFilePath(text);
            const QString canonical = QFileInfo(sibling).canonicalFilePath();
            if (canonical.isEmpty() || canonical == path) return nullptr;
            auto part = std::make_shared<fs::QFileByteStore>(canonical);
            if (!part->validate()) return nullptr;
            paths->append(canonical);
            return part;
        };
        return fs::openVmdkDisk(file, extent, error);
    }
    auto footer = file->capacity() >= 512 ? file->readRange(file->capacity() - 512, 512)
                                          : std::vector<std::uint8_t>();
    if (!starts("conectix", 8) &&
        (footer.size() < 8 || std::memcmp(footer.data(), "conectix", 8) != 0)) return file;
    if (footer.size() < 64 || std::memcmp(footer.data(), "conectix", 8) != 0)
        footer = file->readRange(0, 512);
    if (footer.size() >= 64 && footer[60] == 0 && footer[61] == 0 &&
        footer[62] == 0 && footer[63] == 4) {
        if (error) *error = "Differencing VHD Bochs base requires a parent";
        return nullptr;
    }
    return fs::openVhdDisk(file, error);
}

fs::ByteStorePtr openChain(const QString& path, QStringList* paths, std::set<QString>* active,
                           std::string* error) {
    const QString canonical = QFileInfo(path).canonicalFilePath();
#ifdef Q_OS_WIN
    const QString key = canonical.toLower();
#else
    const QString key = canonical;
#endif
    if (canonical.isEmpty() || active->size() >= 32 || !active->insert(key).second) {
        if (error) *error = "Missing or circular Bochs parent";
        return nullptr;
    }
    auto file = std::make_shared<fs::QFileByteStore>(canonical);
    fs::ByteStorePtr parent, disk;
    if (!file->validate()) {
        if (error) *error = "Cannot open Bochs image";
    } else {
        paths->append(canonical);
        const bool sparse = fs::isBochsSparse(file);
        const bool journal = fs::isBochsJournal(file);
        QString parentPath;
        if (sparse && !canonical.isEmpty() && canonical.back().isDigit()) {
            QString candidate = canonical;
            candidate[candidate.size() - 1] = QChar(candidate.back().unicode() - 1);
            if (QFileInfo::exists(candidate)) parentPath = candidate;
        } else if (fs::isBochsOverlay(file) &&
                   canonical.endsWith(QStringLiteral(".redolog"), Qt::CaseInsensitive)) {
            parentPath = canonical.left(canonical.size() - 8);
        }
        if (!parentPath.isEmpty()) {
            auto parentFile = std::make_shared<fs::QFileByteStore>(parentPath);
            if (parentFile->validate() &&
                (fs::isBochsSparse(parentFile) || fs::isBochsJournal(parentFile))) {
                parent = openChain(parentPath, paths, active, error);
            } else if (parentFile->validate() && journal) {
                const QString base = QFileInfo(parentPath).canonicalFilePath();
                paths->append(base);
                parent = openBase(base, parentFile, paths, error);
            }
            if (!parent && error && error->empty()) *error = "Invalid Bochs parent";
        }
        if ((parentPath.isEmpty() || parent) && (sparse || journal))
            disk = fs::openBochsDisk(file, parent, error);
        else if (!sparse && !journal && error) *error = "Invalid Bochs image";
    }
    active->erase(key);
    return disk;
}

}  // namespace

ModulePtr BochsModule::build(const fs::ByteStorePtr& disk, const QString& name,
                             const QString& error) {
    auto module = peare::makeUnique<BochsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::BOCHS;
    module->info_.description = QStringLiteral("Bochs disk image");
    if (!disk) {
        module->info_.error = error.isEmpty() ? QStringLiteral("Cannot open Bochs image") : error;
        return ModulePtr(std::move(module));
    }
    const auto parts = fs::readPartitionTable(disk);
    const auto contexts = fs::makePartitionContextStores(disk, parts);
    const auto add = [&](const QString& label, std::int64_t offset, std::int64_t length,
                         const fs::ByteStorePtr& content) {
        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.name = label;
        entry.language = QStringLiteral("neutral");
        entry.isEmbeddedFile = true;
        entry.dataOffset = quint64(offset);
        entry.dataSize = quint64(length);
        entry.content = content ? content : std::make_shared<fs::SubStore>(disk, offset, length);
        module->resources_.push_back(std::move(entry));
    };
    if (parts.empty()) add(QStringLiteral("Whole disk"), 0, disk->capacity(), nullptr);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& p = parts[i];
        const QString label = p.typeName.empty() ? QStringLiteral("Partition %1").arg(i + 1)
            : QStringLiteral("Partition %1 - %2").arg(i + 1).arg(QString::fromStdString(p.typeName));
        add(label, p.offset, p.length, p.content ? p.content : contexts[i]);
    }
    return ModulePtr(std::move(module));
}

ModulePtr BochsModule::open(const QString& path) {
    QStringList paths;
    std::set<QString> active;
    std::string error;
    const auto disk = openChain(path, &paths, &active, &error);
    if (!paths.isEmpty()) paths.removeFirst();
    return withSourceFiles(build(disk, path, QString::fromStdString(error)), paths);
}

ModulePtr BochsModule::open(const fs::ByteStorePtr& file, const QString& sourceName) {
    std::string error;
    const auto disk = fs::openBochsDisk(file, nullptr, &error);
    return build(disk, sourceName, QString::fromStdString(error));
}

}  // namespace peare
