#pragma once

#include "Module.h"

namespace peare {

class BochsModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& path);
    static ModulePtr open(const fs::ByteStorePtr& file, const QString& sourceName);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    static ModulePtr build(const fs::ByteStorePtr& disk, const QString& name,
                           const QString& error);
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

}  // namespace peare
