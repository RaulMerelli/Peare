#pragma once

#include "Module.h"

namespace peare {

class ResxModule final : public IModule, public IResourceContainer {
public:
    static std::unique_ptr<ResxModule> open(const QString& filePath);
    static std::unique_ptr<ResxModule> open(const QByteArray& data, const QString& logicalName);

    const ModuleInfo& info() const noexcept override { return info_; }
    const QVector<ResourceEntry>& resources() const noexcept override { return resources_; }

private:
    static std::unique_ptr<ResxModule> open(const QByteArray& data,
                                            const QString& logicalName,
                                            const QString& baseDirectory);

    ModuleInfo info_;
    QVector<ResourceEntry> resources_;
};

} // namespace peare
