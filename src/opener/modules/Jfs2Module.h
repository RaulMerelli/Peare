#pragma once

#include "Module.h"

namespace peare {

class Jfs2Module final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const fs::ByteStorePtr& volume, const QString& sourceName,
                          const QString& subPath = QString());
    static ModulePtr openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

}  // namespace peare
