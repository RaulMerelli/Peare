#pragma once

#include "Module.h"

namespace peare {

class PeaModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const QByteArray& data);
    static ModulePtr open(const QString& filePath, const QString& password = QString());
    static ModulePtr open(const QByteArray& data, const QString& logicalName,
                          const QString& password = QString());

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    static ModulePtr invalid(const QString& path, const QString& error);
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
