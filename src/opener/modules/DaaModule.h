#pragma once

#include "Module.h"
#include "../fs/DiscFileSystem.h"

#include <vector>

namespace peare {

namespace fs { class DaaImageStore; }

class DaaModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& filePath, const QString& password = QString(),
                          const QString& subPath = QString());
    static ModulePtr open(const fs::ByteStorePtr& source, const QString& sourceName,
                          const QString& password = QString(),
                          const QString& subPath = QString());
    static ModulePtr openParts(
        const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
        const QString& sourceName, const QString& password = QString(),
        const QString& subPath = QString());

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    static ModulePtr openImage(const std::shared_ptr<fs::DaaImageStore>& image,
                               const QString& sourceName, const QString& subPath);
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
    fs::DiscFileSystemPtr fs_;
};

}  // namespace peare
