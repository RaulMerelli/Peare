#pragma once

#include "Module.h"

namespace peare {

class UnrealPakModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& path, const QString& key = QString());
    static ModulePtr open(const fs::ByteStorePtr& file, const QString& name,
                          const QString& key = QString());
    static bool hasFooter(const fs::IByteStore& file, int* version = nullptr);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
    fs::ByteStorePtr file_;
};

} // namespace peare
