#include "WinCcProjectModule.h"
#include "Compat.h"
#include "OleCompound.h"

#include "../fs/QFileByteStore.h"

#include <QDir>
#include <QFileInfo>

#include <cstring>

namespace peare {
namespace {

class WinCcProjectDirectoryStore final : public fs::IByteStore {
public:
    WinCcProjectDirectoryStore(const QString& root, const QString& descriptor)
        : root_(root), descriptor_(descriptor) {}

    std::int64_t capacity() const override { return 0; }
    int read(std::int64_t, std::uint8_t*, int) const override { return 0; }
    bool validate() const override
    {
        return QFileInfo(root_).isDir() && WinCcProjectModule::hasProjectFile(descriptor_);
    }
    const QString& root() const { return root_; }
    const QString& descriptor() const { return descriptor_; }

private:
    QString root_;
    QString descriptor_;
};

bool isMcpName(const QString& path)
{
    return QFileInfo(path).suffix().compare(QStringLiteral("mcp"), Qt::CaseInsensitive) == 0;
}

bool isInsideRoot(const QString& root, const QString& candidate)
{
    const QString normalizedRoot = QDir::fromNativeSeparators(root);
    const QString normalizedCandidate = QDir::fromNativeSeparators(candidate);
    const QString prefix = normalizedRoot.endsWith(QLatin1Char('/'))
        ? normalizedRoot : normalizedRoot + QLatin1Char('/');
    return normalizedCandidate.compare(normalizedRoot, Qt::CaseInsensitive) == 0 ||
           normalizedCandidate.startsWith(prefix, Qt::CaseInsensitive);
}

bool isValidMcp(const fs::ByteStorePtr& store)
{
    if (!store || !store->validate() || store->capacity() < 512) return false;
    std::uint8_t header[8];
    if (!store->readExactlyChecked(0, header, sizeof(header))) return false;
    static const std::uint8_t magic[8] = {0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
    if (std::memcmp(header, magic, sizeof(magic)) != 0) return false;
    OleCompoundContents compound;
    return enumerateOleCompound(store, &compound);
}

} // namespace

bool WinCcProjectModule::hasProjectFile(const QString& path)
{
    if (!isMcpName(path)) return false;
    return isValidMcp(std::make_shared<fs::QFileByteStore>(path));
}

bool WinCcProjectModule::hasMcpHeader(const QByteArray& prefix,
                                     const QString& sourceName)
{
    static const char magic[] = "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1";
    return isMcpName(sourceName) && prefix.size() >= 8 &&
           std::memcmp(prefix.constData(), magic, 8) == 0;
}

ModulePtr WinCcProjectModule::open(const QString& path)
{
    if (!hasProjectFile(path)) return ModulePtr();
    const QString root = QFileInfo(path).canonicalPath();
    const QString descriptor = QFileInfo(path).canonicalFilePath();
    if (root.isEmpty() || descriptor.isEmpty()) return ModulePtr();
    fs::ByteStorePtr store = std::make_shared<WinCcProjectDirectoryStore>(root, descriptor);
    return openStore(store, path, QString());
}

ModulePtr WinCcProjectModule::openStore(const fs::ByteStorePtr& store,
                                        const QString& sourceName,
                                        const QString& subPath)
{
    const auto projectStore = std::dynamic_pointer_cast<WinCcProjectDirectoryStore>(store);
    if (!projectStore) {
        if (!isMcpName(sourceName) || !isValidMcp(store)) return ModulePtr();
        auto module = peare::makeUnique<WinCcProjectModule>();
        module->info_.filePath = sourceName;
        module->info_.format = ModuleFormat::WINCC_PROJECT;
        OleCompoundContents compound;
        if (!enumerateOleCompound(store, &compound, &module->info_.error))
            return ModulePtr(std::move(module));
        for (const OleCompoundStream& stream : compound.streams) {
            ResourceEntry entry;
            entry.type = QStringLiteral("WINCC_MCP_STREAM");
            entry.name = stream.name;
            entry.language = stream.miniStream
                ? QStringLiteral("OLE mini stream") : QStringLiteral("OLE stream");
            entry.dataSize = stream.size;
            entry.dataOffset = stream.dataOffset;
            entry.format = ModuleFormat::WINCC_PROJECT;
            entry.hierarchyPath = stream.hierarchyPath;
            entry.content = stream.content;
            entry.isEmbeddedFile = stream.size > 0;
            module->resources_.push_back(std::move(entry));
        }
        module->info_.description = QStringLiteral("WinCC Classic MCP structured storage");
        return ModulePtr(std::move(module));
    }

    auto module = peare::makeUnique<WinCcProjectModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::WINCC_PROJECT;
    if (!projectStore->validate()) {
        module->info_.error = QStringLiteral("WinCC project source changed");
        return ModulePtr(std::move(module));
    }
    module->info_.description = QStringLiteral("WinCC Classic project directory");

    const QString relativeDirectory = QDir::fromNativeSeparators(subPath);
    const QString directory = relativeDirectory.isEmpty()
        ? projectStore->root() : QDir(projectStore->root()).filePath(relativeDirectory);
    const QString canonicalDirectory = QFileInfo(directory).canonicalFilePath();
    if (canonicalDirectory.isEmpty() || !QFileInfo(canonicalDirectory).isDir() ||
        !isInsideRoot(projectStore->root(), canonicalDirectory)) {
        module->info_.error = QStringLiteral("Invalid WinCC project directory");
        return ModulePtr(std::move(module));
    }

    const QFileInfoList children = QDir(canonicalDirectory).entryInfoList(
        QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks,
        QDir::Name | QDir::DirsFirst);
    for (const QFileInfo& child : children) {
        if (child.isSymLink()) continue;
        const QString canonical = child.canonicalFilePath();
        if (canonical.isEmpty() || !isInsideRoot(projectStore->root(), canonical)) continue;

        ResourceEntry entry;
        entry.name = child.fileName();
        entry.language = QStringLiteral("neutral");
        entry.format = ModuleFormat::WINCC_PROJECT;
        if (child.isDir()) {
            entry.type = QStringLiteral("WINCC_PROJECT_DIRECTORY");
            entry.isDirectory = true;
            entry.containerSubPath = QDir(projectStore->root()).relativeFilePath(canonical);
            entry.content = projectStore;
        } else if (child.isFile() && child.size() >= 0) {
            entry.type = QStringLiteral("WINCC_PROJECT_FILE");
            entry.dataSize = quint64(child.size());
            entry.isEmbeddedFile = true;
            entry.deferredContent = std::make_shared<DeferredContent>(
                [canonical] { return std::make_shared<fs::QFileByteStore>(canonical); });
        } else {
            continue;
        }
        module->resources_.push_back(std::move(entry));
        if (child.isFile()) module->addSourceFiles(QStringList(canonical));
    }

    return ModulePtr(std::move(module));
}

} // namespace peare
