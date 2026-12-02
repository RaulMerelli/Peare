#pragma once

#include "Module.h"
#include "../fs/DiscStore.h"

namespace peare {

class AppleForkModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const QByteArray& data);
    static bool hasDoubleHeader(const QByteArray& data);
    static ModulePtr open(const QString& filePath);
    static ModulePtr open(const QByteArray& data, const QString& sourceName);
    static ModulePtr open(const fs::ByteStorePtr& source, const QString& sourceName);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
