#pragma once

#include "Module.h"
#include "../fs/DiscFileSystem.h"

namespace peare {

class F2fsModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const fs::ByteStorePtr& image);
    static bool hasPrefix(const QByteArray& data);
    static ModulePtr open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath = {});
    static ModulePtr open(const QString& path);
    static ModulePtr openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts);
    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }
private:
    static ModulePtr openVolume(const fs::ByteStorePtr& image, const QString& name, const QString& subPath,
                                const std::vector<fs::ByteStorePtr>& devices);
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
    fs::DiscFileSystemPtr fs_;
};

}  // namespace peare
