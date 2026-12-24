#pragma once

#include "Module.h"

namespace peare {

class DmsModule final : public IModule, public IResourceContainer {
public:
    static bool hasPrefix(const QByteArray& data);
    static ModulePtr open(const QString& filePath, const QString& password = QString());
    static ModulePtr open(const QByteArray& data, const QString& sourceName,
                          const QString& password = QString());

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
