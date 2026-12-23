#include "CowModule.h"
#include "Compat.h"
#include "../fs/CowDisk.h"
#include "../fs/PartitionTable.h"
#include "../fs/QFileByteStore.h"
#include "../fs/QcowDisk.h"
#include "../fs/QedDisk.h"
#include "../fs/VdiDisk.h"
#include "../fs/VhdDisk.h"
#include "../fs/VhdxDisk.h"
#include "../fs/VmdkDisk.h"

#include <QDir>
#include <QFileInfo>

#include <cstring>
#include <set>
#include <string>
#include <utility>

namespace peare {
namespace {

bool isLocalName(const QString& name) {
    if (name.isEmpty() || name.startsWith(QStringLiteral("//")) ||
        name.startsWith(QLatin1Char('\\')) || name.contains(QChar::ReplacementCharacter)) return false;
    const int colon = name.indexOf(QLatin1Char(':'));
    return colon < 0 || (colon == 1 && name[0].isLetter() && name.size() > 2 &&
                         (name[2] == QLatin1Char('/') || name[2] == QLatin1Char('\\')));
}

fs::ByteStorePtr openChain(const QString& path, QStringList* paths, std::set<QString>* active,
                           std::string* error) {
    if (path.startsWith(QStringLiteral("//")) || path.startsWith(QStringLiteral("\\\\"))) {
        if (error) *error = "COW backing must be a local file";
        return nullptr;
    }
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!info.isFile() || canonical.isEmpty() || active->size() >= 32) {
        if (error) *error = "Missing COW backing file or excessive chain depth";
        return nullptr;
    }
#ifdef Q_OS_WIN
    const QString key = canonical.toLower();
#else
    const QString key = canonical;
#endif
    if (!active->insert(key).second) {
        if (error) *error = "Circular COW backing chain";
        return nullptr;
    }
    const auto file = std::make_shared<fs::QFileByteStore>(canonical);
    if (!file->validate()) {
        active->erase(key);
        if (error) *error = "Cannot open COW backing file";
        return nullptr;
    }
    paths->append(canonical);
    const auto resolve = [&](const std::string& name, std::string* err) -> fs::ByteStorePtr {
        const QString text = QString::fromUtf8(name.data(), int(name.size()));
        if (!isLocalName(text)) {
            if (err) *err = "COW backing must be a local file";
            return nullptr;
        }
        return openChain(QDir(info.absolutePath()).absoluteFilePath(text), paths, active, err);
    };
    const auto head = file->readRange(0, 68);
    fs::ByteStorePtr disk;
    if (head.size() >= 4 && (std::memcmp(head.data(), "OOOM", 4) == 0 ||
                             std::memcmp(head.data(), "MOOO", 4) == 0))
        disk = fs::openCowDisk(file, resolve, error);
    else if (head.size() >= 4 && std::memcmp(head.data(), "QFI\xfb", 4) == 0)
        disk = fs::openQcowDisk(file, error);
    else if (head.size() >= 4 && std::memcmp(head.data(), "QED\0", 4) == 0) {
        const auto qedResolve = [&](const std::string& name, bool raw, std::string* err) {
            if (!raw) return resolve(name, err);
            const QString text = QString::fromUtf8(name.data(), int(name.size()));
            if (!isLocalName(text)) return fs::ByteStorePtr();
            const QFileInfo base(QDir(info.absolutePath()).absoluteFilePath(text));
            const QString local = base.canonicalFilePath();
            if (!base.isFile() || local.isEmpty()) return fs::ByteStorePtr();
            auto store = std::make_shared<fs::QFileByteStore>(local);
            if (!store->validate()) return fs::ByteStorePtr();
            paths->append(local);
            return fs::ByteStorePtr(store);
        };
        disk = fs::openQedDisk(file, qedResolve, error);
    } else if (head.size() >= 8 && std::memcmp(head.data(), "vhdxfile", 8) == 0)
        disk = fs::openVhdxDisk(file, error);
    else if (head.size() >= 68 && head[64] == 0x7f && head[65] == 0x10 &&
             head[66] == 0xda && head[67] == 0xbe)
        disk = fs::openVdiDisk(file, error);
    else if (head.size() >= 8 && std::memcmp(head.data(), "conectix", 8) == 0) {
        if (head.size() >= 64 && head[60] == 0 && head[61] == 0 && head[62] == 0 && head[63] == 4) {
            if (error) *error = "Differencing VHD backing requires a parent";
        } else disk = fs::openVhdDisk(file, error);
    } else if ((head.size() >= 4 && std::memcmp(head.data(), "KDMV", 4) == 0) ||
               (head.size() >= 21 && std::memcmp(head.data(), "# Disk DescriptorFile", 21) == 0)) {
        const auto extent = [&](const std::string& name) -> fs::ByteStorePtr {
            const QString text = QString::fromUtf8(name.data(), int(name.size()));
            if (!isLocalName(text)) return nullptr;
            const QFileInfo part(QDir(info.absolutePath()).absoluteFilePath(text));
            const QString local = part.canonicalFilePath();
            if (!part.isFile() || local.isEmpty()) return nullptr;
            auto store = std::make_shared<fs::QFileByteStore>(local);
            if (!store->validate()) return nullptr;
            paths->append(local);
            return store;
        };
        disk = fs::openVmdkDisk(file, extent, error);
    } else {
        const auto footer = file->capacity() >= 512 ? file->readRange(file->capacity() - 512, 8)
                                                    : std::vector<std::uint8_t>();
        if (footer.size() == 8 && std::memcmp(footer.data(), "conectix", 8) == 0) {
            const auto type = file->readRange(file->capacity() - 452, 4);
            if (type.size() == 4 && type[0] == 0 && type[1] == 0 && type[2] == 0 && type[3] == 4) {
                if (error) *error = "Differencing VHD backing requires a parent";
            } else disk = fs::openVhdDisk(file, error);
        } else disk = file;
    }
    active->erase(key);
    return disk;
}

}  // namespace

ModulePtr CowModule::build(const fs::ByteStorePtr& disk, const QString& name, const QString& error) {
    auto module = peare::makeUnique<CowModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::COW;
    module->info_.description = QStringLiteral("Legacy QEMU / UML COW disk");
    if (!disk) {
        module->info_.error = error.isEmpty() ? QStringLiteral("Cannot open COW image") : error;
        return ModulePtr(std::move(module));
    }
    const auto parts = fs::readPartitionTable(disk);
    const auto contexts = fs::makePartitionContextStores(disk, parts);
    const auto add = [&](const QString& name, std::int64_t offset, std::int64_t length,
                         const fs::ByteStorePtr& content) {
        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.name = name;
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

ModulePtr CowModule::open(const QString& path) {
    QStringList paths;
    std::set<QString> active;
    std::string error;
    const auto disk = openChain(path, &paths, &active, &error);
    if (!paths.isEmpty()) paths.removeFirst();
    return withSourceFiles(build(disk, path, QString::fromStdString(error)), paths);
}

ModulePtr CowModule::open(const fs::ByteStorePtr& file, const QString& sourceName) {
    std::string error;
    const auto disk = fs::openCowDisk(file, fs::CowBackingResolver(), &error);
    return build(disk, sourceName, QString::fromStdString(error));
}

}  // namespace peare
