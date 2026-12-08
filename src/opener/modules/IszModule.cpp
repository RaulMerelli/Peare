#include "IszModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/IszReader.h"
#include "../fs/Iso9660Reader.h"
#include "../fs/UdfReader.h"
#include "../fs/QFileByteStore.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace peare {
namespace {

class IszErrorModule final : public IModule {
public:
    IszErrorModule(const QString& sourceName, const QString& error)
    {
        info_.filePath = sourceName;
        info_.format = ModuleFormat::ISZ;
        info_.description = QStringLiteral("ISZ compressed ISO image");
        info_.error = error;
    }

    const ModuleInfo& info() const noexcept override { return info_; }

private:
    ModuleInfo info_;
};

ModulePtr errorModule(const QString& sourceName, const QString& error)
{
    return peare::makeUnique<IszErrorModule>(sourceName, error);
}

QString segmentPath(const QString& firstPath, std::size_t index)
{
    const QFileInfo first(firstPath);
    const QString fileName = first.fileName();
    const int ext = fileName.lastIndexOf('.');
    const QString stem = ext < 0 ? fileName : fileName.left(ext);
    const QRegularExpression partPattern(
        QStringLiteral("^(.*)\\.part([0-9]{2,3})$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch part = partPattern.match(stem);
    if (part.hasMatch()) {
        const int digits = part.captured(2).size();
        return first.dir().filePath(part.captured(1) + QStringLiteral(".part") +
                                    QStringLiteral("%1").arg(static_cast<int>(index + 1), digits, 10,
                                                              QLatin1Char('0')) +
                                    QStringLiteral(".isz"));
    }
    return first.dir().filePath(stem + QStringLiteral(".i%1").arg(index, 2, 10, QLatin1Char('0')));
}

}  // namespace

ModulePtr IszModule::open(const QString& filePath, const QString& password,
                          const QString& subPath)
{
    fs::ByteStorePtr first = std::make_shared<fs::QFileByteStore>(filePath);
    if (!first->validate()) return errorModule(filePath, QStringLiteral("Cannot open ISZ image"));
    std::size_t count = 0;
    std::string error;
    if (!fs::IszImageStore::segmentCount(*first, &count, &error))
        return errorModule(filePath, QString::fromStdString(error));
    std::vector<fs::ByteStorePtr> parts;
    parts.reserve(count);
    parts.push_back(first);
    for (std::size_t i = 1; i < count; ++i) {
        const QString path = segmentPath(filePath, i);
        fs::ByteStorePtr part = std::make_shared<fs::QFileByteStore>(path);
        if (!part->validate())
            return errorModule(filePath, QStringLiteral("Missing ISZ segment: %1").arg(path));
        parts.push_back(std::move(part));
    }
    return open(parts, filePath, subPath, password);
}

ModulePtr IszModule::open(const fs::ByteStorePtr& source, const QString& sourceName,
                          const QString& subPath, const QString& password)
{
    return open(std::vector<fs::ByteStorePtr>(1, source), sourceName, subPath, password);
}

ModulePtr IszModule::openParts(
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
    const QString& password, const QString& subPath)
{
    if (parts.empty() || !parts[0].first) return ModulePtr();
    std::vector<std::pair<std::uint8_t, fs::ByteStorePtr> > ordered;
    ordered.reserve(parts.size());
    for (const auto& part : parts) {
        std::uint8_t number = 0;
        std::string error;
        if (!part.first || !fs::IszImageStore::segmentNumber(*part.first, &number, &error))
            return errorModule(parts[0].second, QString::fromStdString(error));
        ordered.push_back(std::make_pair(number, part.first));
    }
    std::sort(ordered.begin(), ordered.end(), [](
        const std::pair<std::uint8_t, fs::ByteStorePtr>& a,
        const std::pair<std::uint8_t, fs::ByteStorePtr>& b) {
        return a.first < b.first;
    });
    std::vector<fs::ByteStorePtr> stores;
    stores.reserve(ordered.size());
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        if (ordered[i].first != i)
            return errorModule(parts[0].second, QStringLiteral("ISZ segments are missing or duplicated"));
        stores.push_back(ordered[i].second);
    }
    return open(stores, parts[0].second, subPath, password);
}

ModulePtr IszModule::open(const std::vector<fs::ByteStorePtr>& parts,
                          const QString& sourceName, const QString& subPath,
                          const QString& password)
{
    std::string error;
    const QByteArray utf8Password = password.toUtf8();
    const std::shared_ptr<fs::IszImageStore> disc = fs::IszImageStore::open(
        parts, std::string(utf8Password.constData(), std::size_t(utf8Password.size())), &error);
    if (!disc->valid()) return errorModule(sourceName, QString::fromStdString(error));

    auto module = peare::makeUnique<IszModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::ISZ;
    module->info_.description = QStringLiteral("ISZ compressed ISO image");

    fs::ByteStorePtr content = disc;
    if (content->capacity() % 2352 == 0 &&
        (fs::OpticalMode1Store::detectUdf(*content) ||
         fs::OpticalMode1Store::detectIso9660(*content)))
        content = std::make_shared<fs::OpticalMode1Store>(content);
    else if (content->capacity() % 2352 == 0 &&
             (fs::OpticalMode2Store::detectUdf(*content) ||
              fs::OpticalMode2Store::detectIso9660(*content)))
        content = std::make_shared<fs::OpticalMode2Store>(content);

    std::shared_ptr<fs::UdfReader> udf = std::make_shared<fs::UdfReader>(content);
    if (udf->valid()) {
        module->fs_ = udf;
        buildFsLevel(*udf, content, subPath.toStdString(), ModuleFormat::ISZ,
                     QStringLiteral("ISZ_FILE"), QStringLiteral("ISZ_DIR"), module->resources_);
        return ModulePtr(std::move(module));
    }

    std::shared_ptr<fs::Iso9660Reader> iso = std::make_shared<fs::Iso9660Reader>(content);
    if (iso->valid()) {
        module->fs_ = iso;
        buildFsLevel(*iso, content, subPath.toStdString(), ModuleFormat::ISZ,
                     QStringLiteral("ISZ_FILE"), QStringLiteral("ISZ_DIR"), module->resources_);
        return ModulePtr(std::move(module));
    }
    module->info_.error = QStringLiteral("The ISZ payload is not a supported ISO 9660 or UDF image: %1")
        .arg(QString::fromStdString(iso->error()));
    return ModulePtr(std::move(module));
}

}  // namespace peare
