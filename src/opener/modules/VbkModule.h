#pragma once

#include "Module.h"

#include <utility>
#include <vector>

namespace peare {

class VbkModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& filePath);
    static ModulePtr open(const fs::ByteStorePtr& file, const QString& sourceName);
    static ModulePtr openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
                               const QString& sourceName, std::uint64_t restorePoint = 0);
    static bool hasHeader(const QByteArray& data);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
