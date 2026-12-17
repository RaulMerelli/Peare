#pragma once

#include "Module.h"
#include "../fs/DiscFileSystem.h"

class QFile;

namespace peare {

class LittleFsModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& filePath);
    static ModulePtr open(const fs::ByteStorePtr& disc, const QString& name, const QString& subPath = {});
    static bool hasHeader(const QByteArray& data);
    static bool hasAlternateHeader(const fs::ByteStorePtr& disc);
    static bool hasFileHeader(QFile& file);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
    fs::DiscFileSystemPtr fs_;
};

}  // namespace peare
