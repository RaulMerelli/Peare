#pragma once

#include "Module.h"

namespace peare {

class ZpaqModule final : public IModule, public IResourceContainer {
public:
    static ModulePtr open(const QString& path, const QString& password = QString());
    static ModulePtr open(const fs::ByteStorePtr& data, const QString& name,
                          const QString& password = QString());
    static ModulePtr open(const QByteArray& data, const QString& name,
                          const QString& password = QString());
    static ModulePtr openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
                               const QString& password = QString());
    static bool hasHeader(const fs::ByteStorePtr& source);
    static bool hasHeader(const QByteArray& prefix, qint64 sourceSize = -1);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
