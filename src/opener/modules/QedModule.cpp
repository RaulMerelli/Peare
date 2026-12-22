#include "QedModule.h"
#include "Compat.h"
#include "../fs/PartitionTable.h"
#include "../fs/QedDisk.h"
#include "../fs/QFileByteStore.h"
#include "../fs/QcowDisk.h"
#include "../fs/VdiDisk.h"
#include "../fs/VhdDisk.h"
#include "../fs/VhdxDisk.h"
#include "../fs/VmdkDisk.h"

#include <QDir>
#include <QFileInfo>

#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <utility>

namespace peare {
namespace {

fs::ByteStorePtr standaloneVhd(const fs::ByteStorePtr& file, std::string* error) {
    auto footer = file->readRange(file->capacity() - 512, 512);
    if (footer.size() != 512 || std::memcmp(footer.data(), "conectix", 8) != 0)
        footer = file->readRange(0, 512);
    if (footer.size() == 512 && footer[60] == 0 && footer[61] == 0 &&
        footer[62] == 0 && footer[63] == 4) {
        if (error) *error = "Differencing VHD QED backing requires a parent";
        return nullptr;
    }
    return fs::openVhdDisk(file, error);
}

fs::ByteStorePtr localFile(const QString& path) {
    auto file = std::make_shared<fs::QFileByteStore>(path);
    return file->validate() ? file : nullptr;
}

fs::ByteStorePtr openChain(const QString& path, QStringList* paths, std::set<QString>* active,
                           std::string* error) {
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty() || active->size() >= 32) {
        if (error) *error = "Missing QED backing file or excessive chain depth";
        return nullptr;
    }
#ifdef Q_OS_WIN
    const QString key = canonical.toLower();
#else
    const QString key = canonical;
#endif
    if (!active->insert(key).second) {
        if (error) *error = "Circular QED backing chain";
        return nullptr;
    }
    const auto file = localFile(canonical);
    if (!file) {
        active->erase(key);
        if (error) *error = "Cannot open QED backing file";
        return nullptr;
    }
    paths->append(canonical);
    const auto resolve = [&](const std::string& name, bool raw, std::string* err) -> fs::ByteStorePtr {
        const QString text = QString::fromUtf8(name.data(), int(name.size()));
        if (text.isEmpty() || text.startsWith(QStringLiteral("//")) ||
            text.startsWith(QStringLiteral("\\\\")) || text.contains(QStringLiteral("://"))) {
            if (err) *err = "QED backing must be a local file";
            return nullptr;
        }
        const QString sibling = QDir(info.absolutePath()).absoluteFilePath(text);
        if (!raw) return openChain(sibling, paths, active, err);
        const QFileInfo base(sibling);
        const auto store = localFile(sibling);
        if (store) paths->append(base.canonicalFilePath());
        else if (err) *err = "Cannot open raw QED backing file";
        return store;
    };
    const std::vector<std::uint8_t> head = file->readRange(0, 72);
    fs::ByteStorePtr disk;
    if (head.size() >= 4 && std::memcmp(head.data(), "QED\0", 4) == 0)
        disk = fs::openQedDisk(file, resolve, error);
    else if (head.size() >= 4 && std::memcmp(head.data(), "QFI\xfb", 4) == 0)
        disk = fs::openQcowDisk(file, error);
    else if (head.size() >= 8 && std::memcmp(head.data(), "conectix", 8) == 0)
        disk = standaloneVhd(file, error);
    else if (head.size() >= 8 && std::memcmp(head.data(), "vhdxfile", 8) == 0)
        disk = fs::openVhdxDisk(file, error);
    else if (head.size() >= 68 && head[64] == 0x7f && head[65] == 0x10 &&
             head[66] == 0xda && head[67] == 0xbe)
        disk = fs::openVdiDisk(file, error);
    else if ((head.size() >= 4 && std::memcmp(head.data(), "KDMV", 4) == 0) ||
             (head.size() >= 21 && std::memcmp(head.data(), "# Disk DescriptorFile", 21) == 0)) {
        const auto extent = [&](const std::string& name) -> fs::ByteStorePtr {
            const QString text = QString::fromUtf8(name.data(), int(name.size()));
            if (text.startsWith(QStringLiteral("//")) || text.startsWith(QStringLiteral("\\\\")) ||
                text.contains(QStringLiteral("://"))) return nullptr;
            const QString sibling = QDir(info.absolutePath()).absoluteFilePath(text);
            const auto part = localFile(sibling);
            if (part) paths->append(QFileInfo(sibling).canonicalFilePath());
            return part;
        };
        disk = fs::openVmdkDisk(file, extent, error);
    } else if (file->capacity() >= 512) {
        const auto footer = file->readRange(file->capacity() - 512, 8);
        disk = footer.size() == 8 && std::memcmp(footer.data(), "conectix", 8) == 0
            ? standaloneVhd(file, error) : file;
    } else disk = file;
    active->erase(key);
    return disk;
}

}  // namespace

ModulePtr QedModule::build(const fs::ByteStorePtr& disk, const QString& name,
                           const QString& error) {
    auto module = peare::makeUnique<QedModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::QED;
    module->info_.description = QStringLiteral("QEMU Enhanced Disk");
    if (!disk) {
        module->info_.error = error.isEmpty() ? QStringLiteral("Cannot open QED image") : error;
        return ModulePtr(std::move(module));
    }
    const std::vector<fs::PartitionInfo> parts = fs::readPartitionTable(disk);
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
        const fs::PartitionInfo& p = parts[i];
        const QString label = p.typeName.empty() ? QStringLiteral("Partition %1").arg(i + 1)
            : QStringLiteral("Partition %1 - %2").arg(i + 1).arg(QString::fromStdString(p.typeName));
        add(label, p.offset, p.length, p.content ? p.content : contexts[i]);
    }
    return ModulePtr(std::move(module));
}

ModulePtr QedModule::open(const QString& path) {
    QStringList paths;
    std::set<QString> active;
    std::string error;
    const auto disk = openChain(path, &paths, &active, &error);
    if (!paths.isEmpty()) paths.removeFirst();
    return withSourceFiles(build(disk, path, QString::fromStdString(error)), paths);
}

ModulePtr QedModule::open(const fs::ByteStorePtr& file, const QString& sourceName) {
    std::string error;
    const auto disk = fs::openQedDisk(file, fs::QedBackingResolver(), &error);
    return build(disk, sourceName, QString::fromStdString(error));
}

}  // namespace peare
