#pragma once

#include "ModuleFormat.h"
#include "../fs/DiscStore.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>
#include <functional>
#include <mutex>
#include <utility>

namespace peare {

class DeferredContent {
public:
    explicit DeferredContent(std::function<fs::ByteStorePtr()> open) : open_(std::move(open)) {}
    fs::ByteStorePtr resolve() const {
        std::call_once(once_, [this] { content_ = open_(); });
        return content_;
    }
private:
    std::function<fs::ByteStorePtr()> open_;
    mutable std::once_flag once_;
    mutable fs::ByteStorePtr content_;
};

enum class ModuleOpenError {
    None,
    PasswordRequired,
    PasswordInvalidOrCorrupt,
    PrivateKeyRequired,
    PrivateKeyInvalidOrCorrupt,
    PasswordOrPrivateKeyRequired,
    PrivateKeyPassphraseRequired,
    PrivateKeyPassphraseInvalid,
    PrivateKeyKdfLimitExceeded
};

struct ModuleInfo {
    QString filePath;
    ModuleFormat format = ModuleFormat::Unknown;
    QString description;
    quint64 headerOffset = 0;
    QString error;
    ModuleOpenError openError = ModuleOpenError::None;

    bool isValid() const noexcept { return error.isEmpty(); }
};

struct ResourceEntry {
    QString type;
    QString name;
    QString language;
    quint64 dataOffset = 0;
    quint64 dataSize = 0;
    quint32 codePage = 0;
    ModuleFormat format = ModuleFormat::Unknown;
    bool isOs2 = false;
    int baseId = 0;
    QStringList hierarchyPath;
    QByteArray data;
    // True when this resource is a complete embedded file eligible for nesting.
    bool isEmbeddedFile = false;
    // Computed by the session for isEmbeddedFile resources when nested dispatch
    // is recognised or deferred until the consumer expands the resource.
    bool isContainer = false;
    // When set, this lazy store is authoritative; otherwise the flat `data` is used.
    peare::fs::ByteStorePtr content;
    std::shared_ptr<DeferredContent> deferredContent;
    // Directory containers retain the image store and the selected directory path.
    // Navigation reopens the same image at that path.
    bool isDirectory = false;
    QString containerSubPath;
};

class IModule {
public:
    virtual ~IModule() = default;
    virtual const ModuleInfo& info() const noexcept = 0;
    const QStringList& sourceFiles() const { return sourceFiles_; }
    void addSourceFiles(const QStringList& paths) { sourceFiles_.append(paths); }
private:
    QStringList sourceFiles_;
};

class IResourceContainer {
public:
    virtual ~IResourceContainer() = default;
    virtual const QVector<ResourceEntry>& resources() const noexcept = 0;
};

class ISectionContainer {
public:
    virtual ~ISectionContainer() = default;
};

class ISymbolContainer {
public:
    virtual ~ISymbolContainer() = default;
};

using ModulePtr = std::unique_ptr<IModule>;

inline ModulePtr withSourceFiles(ModulePtr module, const QStringList& paths) {
    if (module) module->addSourceFiles(paths);
    return module;
}

} // namespace peare
