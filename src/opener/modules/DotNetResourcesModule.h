#pragma once

#include "Module.h"

namespace peare {

class DotNetResourcesModule final : public IModule, public IResourceContainer {
public:
    static std::unique_ptr<DotNetResourcesModule> open(const QString& filePath);
    static std::unique_ptr<DotNetResourcesModule> open(const QByteArray& data,
                                                       const QString& logicalName);
    static bool hasCandidateHeader(const QByteArray& data);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
