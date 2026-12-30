#ifndef PEARE_WRITER_JFS_VOLUME_UPDATE_H
#define PEARE_WRITER_JFS_VOLUME_UPDATE_H

#include <QString>
#include <QByteArray>
#include <QIODevice>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace peare {
namespace writer {

struct peare_jfs_io {
    void* context;
    std::int64_t size;
    int (*read)(void* context, std::int64_t offset, void* buffer,
                std::int64_t length);
    int (*write)(void* context, std::int64_t offset, const void* buffer,
                 std::int64_t length);
    int (*flush)(void* context);
};

struct JfsVolumeInfo {
    std::uint32_t version = 0;
    std::uint32_t blockSize = 0;
    std::uint32_t flags = 0;
    std::uint32_t state = 0;
    std::uint64_t aggregateBytes = 0;
    bool os2CaseInsensitive = false;
};

struct JfsDirectoryEntry {
    std::string nameUtf8;
    std::uint32_t inode = 0;
    std::uint32_t mode = 0;
    std::uint64_t size = 0;
    bool directory = false;
};

struct JfsBlockRange {
    std::uint64_t startBlock = 0;
    std::uint32_t blockCount = 0;
};

struct JfsBlockMapInfo {
    std::uint64_t blockCount = 0;
    std::uint64_t freeBlocks = 0;
    std::uint32_t blocksPerPage = 0;
    std::uint64_t verifiedFreeBlocks = 0;
    std::uint64_t verifiedPersistentFreeBlocks = 0;
    std::uint64_t verifiedDmapPages = 0;
    std::uint64_t allocationGroupFreeBlocks = 0;
    std::uint64_t allocationGroupSize = 0;
    std::uint64_t allocationGroupBitmapMismatches = 0;
    std::uint64_t dmapSummaryTreeMismatches = 0;
    std::uint64_t firstDmapSummaryMismatchPage = 0;
    std::uint32_t firstDmapSummaryMismatchNode = 0;
    std::int32_t firstDmapSummaryMismatchActual = 0;
    std::int32_t firstDmapSummaryMismatchExpected = 0;
    std::uint64_t dmapControlTreeMismatches = 0;
    std::uint64_t dmapFirstControlTreeMismatch = 0;
    std::uint32_t dmapFirstControlTreeMismatchLevel = 0;
    std::uint32_t allocationGroupCount = 0;
    std::uint32_t highestActiveAllocationGroup = 0;
    std::vector<std::uint64_t> allocationGroupFreeCounts;
    std::vector<std::uint64_t> verifiedAllocationGroupFreeCounts;
};

struct JfsInodeMapInfo {
    std::uint64_t iagCount = 0;
    std::uint64_t reportedBackedInodes = 0;
    std::uint64_t reportedFreeInodes = 0;
    std::uint64_t verifiedFreeInodes = 0;
    std::uint64_t verifiedPersistentFreeInodes = 0;
};

class JfsVolumeUpdate final {
public:
    JfsVolumeUpdate();
    ~JfsVolumeUpdate();

    static bool probe(const peare_jfs_io& io, JfsVolumeInfo* info = nullptr,
                      QString* error = nullptr);
    static bool formatEmpty(const peare_jfs_io& io,
                            QString* error = nullptr);
    bool begin(const peare_jfs_io& io, QString* error = nullptr);
    bool allocateBlocks(std::uint32_t blockCount, JfsBlockRange* range,
                        QString* error = nullptr);
    bool freeBlocks(const JfsBlockRange& range, QString* error = nullptr);
    bool allocateInode(std::uint32_t* inodeNumber, QString* error = nullptr);
    bool freeInode(std::uint32_t inodeNumber, QString* error = nullptr);
    bool replaceFileData(const QByteArray& entryPathUtf8,
                         const QByteArray& payload, QString* error = nullptr);
    bool replaceFileFromDevice(const QByteArray& entryPathUtf8,
                               QIODevice* source, std::uint64_t payloadSize,
                               QString* error = nullptr);
    bool createEmptyFile(const QByteArray& entryPathUtf8,
                         QString* error = nullptr);
    bool createDirectory(const QByteArray& entryPathUtf8,
                         QString* error = nullptr);
    bool renameInlineEntry(const QByteArray& entryPathUtf8,
                           const QByteArray& newNameUtf8,
                           QString* error = nullptr);
    bool removeInlineEntry(const QByteArray& entryPathUtf8, bool recursive,
                           QString* error = nullptr);
    bool rewriteDirectory(const QByteArray& path,
        const std::vector<JfsDirectoryEntry>& entries, QString* error = nullptr);
    bool listDirectory(const QByteArray& path,
                       std::vector<JfsDirectoryEntry>* entries,
                       QString* error = nullptr) const;
    bool blockMapInfo(JfsBlockMapInfo* info, QString* error = nullptr) const;
    bool inodeMapInfo(JfsInodeMapInfo* info, QString* error = nullptr) const;
    void abort();
    bool active() const;

private:
    struct State;
    bool changeBlocks(std::uint64_t startBlock, std::uint32_t blockCount,
                      bool allocate, QString* error);
    std::unique_ptr<State> state_;
};

}  // namespace writer
}  // namespace peare

#endif
