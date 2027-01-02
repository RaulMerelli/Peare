#include "TiaProjectModule.h"
#include "Compat.h"

#include "../fs/QFileByteStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QXmlStreamReader>

namespace peare {
namespace {

class TiaProjectDirectoryStore : public fs::IByteStore {
public:
    TiaProjectDirectoryStore(const QString& root, const QString& descriptor)
        : root_(root), descriptor_(descriptor) {}

    std::int64_t capacity() const override { return 0; }
    int read(std::int64_t, std::uint8_t*, int) const override { return 0; }
    bool validate() const override
    {
        return QFileInfo(root_).isDir() && QFileInfo(descriptor_).isFile();
    }
    const QString& root() const { return root_; }
    const QString& descriptor() const { return descriptor_; }

private:
    QString root_;
    QString descriptor_;
};

bool readProjectInfo(const QString& path, QString* version, QString* name)
{
    const QFileInfo fileInfo(path);
    const QRegularExpression suffix(QStringLiteral("^ap([0-9]{2})(?:_([0-9]+))?$"),
                                    QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = suffix.match(fileInfo.suffix());
    if (!fileInfo.isFile() || !match.hasMatch()) return false;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return false;
    QXmlStreamReader xml(&file);
    if (!xml.readNextStartElement() || xml.name() != QStringLiteral("Data")) return false;
    const auto attributes = xml.attributes();
    const QString compatibility = attributes.value(QStringLiteral("ProjectCompatibilityVersion")).toString();
    const QString projectName = attributes.value(QStringLiteral("Name")).toString();
    if (attributes.value(QStringLiteral("Type")) != QStringLiteral("Project") ||
        compatibility.isEmpty() || projectName.isEmpty()) return false;

    const QRegularExpression versionPattern(QStringLiteral("^([0-9]{2})\\.([0-9]+)\\.[0-9]+\\.[0-9]+$"));
    const QRegularExpressionMatch versionMatch = versionPattern.match(compatibility);
    const QString suffixMinor = match.captured(2);
    const QString expectedMinor = suffixMinor.isEmpty() ? QStringLiteral("0") : suffixMinor;
    if (!versionMatch.hasMatch() || versionMatch.captured(1) != match.captured(1) ||
        versionMatch.captured(2) != expectedMinor) return false;
    while (!xml.atEnd()) xml.readNext();
    if (xml.hasError()) return false;

    if (version) *version = match.captured(1);
    if (name) *name = projectName;
    return true;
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

} // namespace

bool TiaProjectModule::hasProjectFile(const QString& path)
{
    return readProjectInfo(path, nullptr, nullptr);
}

ModulePtr TiaProjectModule::open(const QString& path)
{
    QString version;
    QString projectName;
    if (!readProjectInfo(path, &version, &projectName)) return ModulePtr();
    const QString root = QFileInfo(path).canonicalPath();
    if (root.isEmpty()) return ModulePtr();
    fs::ByteStorePtr store = std::make_shared<TiaProjectDirectoryStore>(root, path);
    return openStore(store, path, QString());
}

ModulePtr TiaProjectModule::openStore(const fs::ByteStorePtr& store, const QString& sourceName,
                                      const QString& subPath)
{
    const std::shared_ptr<TiaProjectDirectoryStore> projectStore =
        std::dynamic_pointer_cast<TiaProjectDirectoryStore>(store);
    if (!projectStore) return ModulePtr();

    auto projectModule = peare::makeUnique<TiaProjectModule>();
    projectModule->info_.filePath = sourceName;
    projectModule->info_.format = ModuleFormat::TIA_PROJECT;
    QString version;
    QString projectName;
    if (!readProjectInfo(projectStore->descriptor(), &version, &projectName) ||
        !projectStore->validate()) {
        projectModule->info_.error = QStringLiteral("TIA Portal project source changed");
        return ModulePtr(std::move(projectModule));
    }
    projectModule->info_.description = QStringLiteral("TIA Portal V%1 project: %2").arg(version, projectName);

    const QString relativeDirectory = QDir::fromNativeSeparators(subPath);
    const QString directory = relativeDirectory.isEmpty()
        ? projectStore->root() : QDir(projectStore->root()).filePath(relativeDirectory);
    const QString canonicalDirectory = QFileInfo(directory).canonicalFilePath();
    if (canonicalDirectory.isEmpty() || !QFileInfo(canonicalDirectory).isDir() ||
        !isInsideRoot(projectStore->root(), canonicalDirectory)) {
        projectModule->info_.error = QStringLiteral("Invalid TIA Portal project directory");
        return ModulePtr(std::move(projectModule));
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
        entry.format = ModuleFormat::TIA_PROJECT;
        if (child.isDir()) {
            entry.type = QStringLiteral("TIA_PROJECT_DIRECTORY");
            entry.isDirectory = true;
            entry.containerSubPath = QDir(projectStore->root()).relativeFilePath(canonical);
            entry.content = projectStore;
        } else if (child.isFile() && child.size() >= 0) {
            entry.type = QStringLiteral("TIA_PROJECT_FILE");
            entry.dataSize = quint64(child.size());
            entry.isEmbeddedFile = true;
            entry.deferredContent = std::make_shared<DeferredContent>(
                [canonical] { return std::make_shared<fs::QFileByteStore>(canonical); });
        } else {
            continue;
        }
        projectModule->resources_.push_back(std::move(entry));
        if (child.isFile()) projectModule->addSourceFiles(QStringList(canonical));
    }

    return ModulePtr(std::move(projectModule));
}

} // namespace peare
