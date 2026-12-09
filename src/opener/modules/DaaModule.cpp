#include "DaaModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/DaaImageStore.h"
#include "../fs/Iso9660Reader.h"
#include "../fs/UdfReader.h"
#include "../fs/QFileByteStore.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace peare {
namespace {

class DaaErrorModule final : public IModule {
public:
    DaaErrorModule(const QString& path, const QString& error)
    {
        info_.filePath = path;
        info_.format = ModuleFormat::DAA;
        info_.description = QStringLiteral("PowerISO Direct Access Archive 1.0");
        info_.error = error;
    }

    const ModuleInfo& info() const noexcept override { return info_; }

private:
    ModuleInfo info_;
};

ModulePtr errorModule(const QString& path, const QString& error)
{
    return peare::makeUnique<DaaErrorModule>(path, error);
}

QString paddedVolumePath(const QFileInfo& first, const QString& stem,
                         const QString& marker, int digits, int number,
                         const QString& suffix)
{
    const QString name = stem + marker + QStringLiteral("%1").arg(number, digits, 10,
                                                                    QLatin1Char('0')) + suffix;
    return first.dir().filePath(name);
}

std::vector<std::pair<fs::ByteStorePtr, QString> > siblingVolumes(const QString& filePath)
{
    const QFileInfo first(filePath);
    const QString name = first.fileName();
    QRegularExpressionMatch match = QRegularExpression(
        QStringLiteral("^(.*)\\.part([0-9]{2,3})\\.daa$"),
        QRegularExpression::CaseInsensitiveOption).match(name);
    QString stem;
    QString marker;
    QString suffix;
    int digits = 0;
    int number = 0;
    if (match.hasMatch()) {
        stem = match.captured(1);
        marker = QStringLiteral(".part");
        suffix = QStringLiteral(".daa");
        digits = match.captured(2).size();
        number = match.captured(2).toInt();
    } else {
        match = QRegularExpression(QStringLiteral("^(.*)\\.([0-9]{2,3})\\.daa$"),
            QRegularExpression::CaseInsensitiveOption).match(name);
        if (match.hasMatch()) {
            stem = match.captured(1);
            marker = QStringLiteral(".");
            suffix = QStringLiteral(".daa");
            digits = match.captured(2).size();
            number = match.captured(2).toInt();
        }
    }

    QString nextPath;
    if (digits > 0) {
        if (number != 1) return std::vector<std::pair<fs::ByteStorePtr, QString> >();
        nextPath = paddedVolumePath(first, stem, marker, digits, number + 1, suffix);
    } else if (name.endsWith(QStringLiteral(".daa"), Qt::CaseInsensitive)) {
        stem = name.left(name.size() - 4);
        marker = QStringLiteral(".d");
        digits = 2;
        suffix.clear();
        number = 1;
        nextPath = first.dir().filePath(stem + QStringLiteral(".d01"));
    } else {
        return std::vector<std::pair<fs::ByteStorePtr, QString> >();
    }

    std::vector<std::pair<fs::ByteStorePtr, QString> > parts;
    fs::ByteStorePtr initial = std::make_shared<fs::QFileByteStore>(filePath);
    if (!initial->validate()) return parts;
    parts.push_back(std::make_pair(initial, filePath));
    if (digits == 0) {
        while (QFileInfo::exists(nextPath)) {
            fs::ByteStorePtr source = std::make_shared<fs::QFileByteStore>(nextPath);
            if (!source->validate()) break;
            parts.push_back(std::make_pair(source, nextPath));
            ++number;
            nextPath = first.dir().filePath(stem + QStringLiteral(".d%1").arg(
                number, 2, 10, QLatin1Char('0')));
        }
        return parts;
    }
    while (QFileInfo::exists(nextPath)) {
        fs::ByteStorePtr source = std::make_shared<fs::QFileByteStore>(nextPath);
        if (!source->validate()) break;
        parts.push_back(std::make_pair(source, nextPath));
        ++number;
        nextPath = paddedVolumePath(first, stem, marker, digits, number + 1, suffix);
    }
    return parts;
}

}  // namespace

ModulePtr DaaModule::openImage(const std::shared_ptr<fs::DaaImageStore>& image,
                               const QString& sourceName, const QString& subPath)
{
    if (!image || !image->valid())
        return errorModule(sourceName, image ? QString::fromStdString(image->error())
                                             : QStringLiteral("Cannot open DAA image"));

    auto module = peare::makeUnique<DaaModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::DAA;
    module->info_.description = QStringLiteral("PowerISO Direct Access Archive 1.0");

    fs::ByteStorePtr content = image;
    std::shared_ptr<fs::UdfReader> udf = std::make_shared<fs::UdfReader>(content);
    if (udf->valid()) {
        module->fs_ = udf;
        buildFsLevel(*udf, content, subPath.toStdString(), ModuleFormat::DAA,
                     QStringLiteral("DAA_FILE"), QStringLiteral("DAA_DIR"), module->resources_);
        return ModulePtr(std::move(module));
    }

    std::shared_ptr<fs::Iso9660Reader> iso = std::make_shared<fs::Iso9660Reader>(content);
    if (iso->valid()) {
        module->fs_ = iso;
        buildFsLevel(*iso, content, subPath.toStdString(), ModuleFormat::DAA,
                     QStringLiteral("DAA_FILE"), QStringLiteral("DAA_DIR"), module->resources_);
        return ModulePtr(std::move(module));
    }
    module->info_.error = QStringLiteral("DAA payload is not a supported ISO 9660 or UDF image: %1")
        .arg(QString::fromStdString(iso->error()));
    return ModulePtr(std::move(module));
}

ModulePtr DaaModule::open(const QString& filePath, const QString& password,
                          const QString& subPath)
{
    std::vector<std::pair<fs::ByteStorePtr, QString> > parts = siblingVolumes(filePath);
    if (parts.empty()) {
        fs::ByteStorePtr source = std::make_shared<fs::QFileByteStore>(filePath);
        if (!source->validate()) return errorModule(filePath, QStringLiteral("Cannot open DAA image"));
        parts.push_back(std::make_pair(source, filePath));
    }
    return openParts(parts, filePath, password, subPath);
}

ModulePtr DaaModule::open(const fs::ByteStorePtr& source, const QString& sourceName,
                          const QString& password, const QString& subPath)
{
    std::string error;
    const std::string utf8Password = password.toUtf8().toStdString();
    const std::shared_ptr<fs::DaaImageStore> image =
        fs::DaaImageStore::open(source, utf8Password, &error);
    return openImage(image, sourceName, subPath);
}

ModulePtr DaaModule::openParts(
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
    const QString& sourceName, const QString& password, const QString& subPath)
{
    std::vector<fs::ByteStorePtr> sources;
    sources.reserve(parts.size());
    for (const auto& part : parts) sources.push_back(part.first);
    const std::string utf8Password = password.toUtf8().toStdString();
    std::string error;
    const std::shared_ptr<fs::DaaImageStore> image =
        fs::DaaImageStore::open(sources, utf8Password, &error);
    return openImage(image, sourceName, subPath);
}

}  // namespace peare
