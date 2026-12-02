#pragma once

#include "Module.h"

namespace peare {

class QuakePakModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const QByteArray& data, qint64 sourceSize = -1);
    static ModulePtr open(const QString& path);
    static ModulePtr open(const QByteArray& data, const QString& name);
    static ModulePtr open(const fs::ByteStorePtr& source, const QString& name);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
