#pragma once

#include "Module.h"

namespace peare {

class BlakHoleModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const QByteArray& data);
    static ModulePtr open(const QString& path, const QString& password = QString());
    static ModulePtr open(const QByteArray& data, const QString& logicalName,
                          const QString& password = QString());
    static ModulePtr open(const fs::ByteStorePtr& source, const QString& logicalName,
                          const QString& password = QString());

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
