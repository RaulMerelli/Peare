#pragma once

#include "Module.h"
#include "../fs/DiscFileSystem.h"

namespace peare {

class CpmModule final : public IModule, public IResourceContainer {
public:
    static bool hasHeader(const fs::ByteStorePtr& image);
    static bool hasImage(const QByteArray& data);
    static bool hasPrefix(const QByteArray& data, qint64 imageSize);
    static ModulePtr open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath = {});
    static ModulePtr open(const QString& path);
    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }
private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
    fs::DiscFileSystemPtr fs_;
};

}  // namespace peare
