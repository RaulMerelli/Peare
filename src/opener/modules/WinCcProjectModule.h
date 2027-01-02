#pragma once

#include "Module.h"

#include "../fs/DiscStore.h"

namespace peare {

class WinCcProjectModule final : public IModule, public IResourceContainer {
public:
    static bool hasProjectFile(const QString& path);
    static bool hasMcpHeader(const QByteArray& prefix, const QString& sourceName);
    static ModulePtr open(const QString& path);
    static ModulePtr openStore(const fs::ByteStorePtr& store, const QString& sourceName,
                               const QString& subPath);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
