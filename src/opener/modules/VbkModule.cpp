#include "VbkModule.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../compression/Lz4Block.h"
#include "../fs/QFileByteStore.h"

#include <QCryptographicHash>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

namespace peare {
namespace {

const std::uint64_t kPageSize = 4096;
const std::uint64_t kMaxEntries = 1000000;
const std::uint64_t kMaxPages = 1000000;
const std::uint64_t kMaxMetadataBlobBytes = 256ULL * 1024 * 1024;
const std::uint64_t kFibBlocksPerTable = 1088;
const std::uint32_t kLz4BlockMagic = 0xF800000FU;
const std::uint16_t kBankFlagEncrypted = 0x0002;

std::uint16_t le16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t le64(const std::uint8_t* p)
{
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}

std::int64_t sle64(const std::uint8_t* p)
{
    const std::uint64_t value = le64(p);
    if (value <= std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return static_cast<std::int64_t>(value);
    return -1 - static_cast<std::int64_t>(~value);
}

std::int8_t signedByte(std::uint8_t value)
{
    if (value <= 0x7F) return static_cast<std::int8_t>(value);
    return static_cast<std::int8_t>(-1 - int(0xFF - value));
}

bool readExact(const fs::IByteStore& store, std::uint64_t offset,
               std::uint8_t* out, std::size_t size)
{
    if (offset > std::uint64_t(store.capacity()) ||
        size > std::uint64_t(store.capacity()) - offset ||
        size > std::size_t(std::numeric_limits<int>::max())) return false;
    std::size_t done = 0;
    while (done < size) {
        const int n = store.read(static_cast<std::int64_t>(offset + done), out + done,
                                 static_cast<int>(size - done));
        if (n <= 0) return false;
        done += std::size_t(n);
    }
    return true;
}

std::uint32_t crcUpdate(std::uint32_t crc, const std::uint8_t* data,
                        std::size_t size, std::uint32_t polynomial)
{
    while (size--) {
        crc ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (polynomial & (0U - (crc & 1U)));
    }
    return crc;
}

std::uint32_t crc32c(const std::uint8_t* data, std::size_t size)
{
    return ~crcUpdate(0xFFFFFFFFU, data, size, 0x82F63B78U);
}

bool validVersion(std::uint32_t version)
{
    return version == 7 || version == 0x10008 || (version >= 9 && version <= 13);
}

bool plausibleHeader(const std::uint8_t* p, std::size_t size)
{
    if (!p || size < 0x110) return false;
    const std::uint32_t version = le32(p);
    const std::uint32_t digestLength = le32(p + 8);
    const std::uint32_t slotFormat = le32(p + 0x107);
    const std::uint32_t blockSize = le32(p + 0x10B);
    if (!validVersion(version) || le32(p + 4) != 1 || digestLength == 0 ||
        digestLength > 251 || slotFormat > 9 || blockSize < 65536 ||
        blockSize > 16U * 1024U * 1024U || (blockSize & (blockSize - 1U))) return false;
    for (std::uint32_t i = 0; i < digestLength; ++i) {
        const std::uint8_t c = p[12 + i];
        if (c < 0x21 || c > 0x7E) return false;
    }
    return true;
}

struct Bank {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t pages = 0;
};

struct StorageBlock {
    std::uint64_t offset = 0;
    std::uint32_t allocatedSize = 0;
    std::uint32_t compressedSize = 0;
    std::uint32_t sourceSize = 0;
    std::int8_t compression = -1;
    std::array<std::uint8_t, 16> digest = {};
};

struct FibBlock {
    std::uint32_t size = 0;
    std::uint8_t type = 0;
    std::uint64_t id = 0;
};

class VbkContext : public std::enable_shared_from_this<VbkContext> {
public:
    explicit VbkContext(fs::ByteStorePtr source) : source_(std::move(source)) {}

    bool parse(QString* error)
    {
        if (!source_ || source_->capacity() < std::int64_t(2 * kPageSize))
            return fail(error, QStringLiteral("VBK file is truncated"));
        std::uint8_t header[0x110];
        if (!readExact(*source_, 0, header, sizeof(header)) || !plausibleHeader(header, sizeof(header)))
            return fail(error, QStringLiteral("Invalid or unsupported VBK storage header"));
        version_ = le32(header);
        digestType_ = QByteArray(reinterpret_cast<const char*>(header + 12),
                                 int(le32(header + 8)));
        slotFormat_ = le32(header + 0x107);
        blockSize_ = le32(header + 0x10B);
        const std::uint64_t storageEof = std::uint64_t(source_->capacity());

        const std::uint32_t maxBanksAllowed = slotFormat_ == 0 ? 0xF8U : 0x7F00U;
        std::uint64_t slotOffset = kPageSize;
        std::vector<Slot> snapshotSlots;
        for (unsigned i = 0; i < 2; ++i) {
            Slot slot;
            if (!readSlot(slotOffset, maxBanksAllowed, storageEof, &slot, error)) return false;
            snapshotSlots.push_back(slot);
            slotOffset = slot.end;
        }
        const Slot* active = nullptr;
        for (const Slot& slot : snapshotSlots) {
            if (slot.present && (!active || slot.version > active->version)) active = &slot;
        }
        if (!active) return fail(error, QStringLiteral("VBK has no valid snapshot metadata slot"));
        banks_ = active->banks;
        rootPage_ = active->directoryRoot;
        rootCount_ = active->directoryCount;
        if (!readStorageBlocks(active->blockRoot, active->blockCount, error)) return false;
        return true;
    }

    std::uint32_t version() const { return version_; }
    std::uint32_t blockSize() const { return blockSize_; }

    bool readPage(std::uint64_t pageNumber, std::uint8_t* out) const
    {
        const std::uint64_t bankIndex = pageNumber >> 32;
        const std::uint64_t bankPage = pageNumber & 0xFFFFFFFFULL;
        if (bankIndex >= banks_.size() || bankPage >= banks_[std::size_t(bankIndex)].pages) return false;
        const Bank& bank = banks_[std::size_t(bankIndex)];
        return readExact(*source_, bank.offset + kPageSize + bankPage * kPageSize, out,
                         std::size_t(kPageSize));
    }

    bool vectorItem(std::uint64_t root, std::uint64_t count, std::size_t entrySize,
                    std::uint64_t index, std::vector<std::uint8_t>* out, QString* error) const
    {
        if (!out || !entrySize || index >= count || count > kMaxEntries)
            return fail(error, QStringLiteral("Invalid VBK metadata vector bounds"));
        const std::uint64_t entriesPerPage = kPageSize / entrySize;
        if (!entriesPerPage) return fail(error, QStringLiteral("VBK metadata record is too large"));
        const std::uint64_t vectorPageIndex = index / entriesPerPage;
        std::uint64_t dataPage = 0;
        std::uint64_t dataOffset = (index % entriesPerPage) * entrySize;
        if (isVector2()) {
            std::shared_ptr<const std::vector<std::uint8_t> > table;
            if (!metaBlob(root, &table, error)) return false;
            std::uint64_t pageIndex = 0;
            if (!vector2Page(*table, vectorPageIndex, &pageIndex) || pageIndex == UINT64_MAX)
                return fail(error, QStringLiteral("Invalid VBK metadata page index"));
            dataPage = pageIndex;
        } else {
            std::vector<std::uint64_t> pages;
            if (!metaPages(root, &pages, error)) return false;
            if (vectorPageIndex >= pages.size())
                return fail(error, QStringLiteral("VBK metadata vector is truncated"));
            dataPage = pages[std::size_t(vectorPageIndex)];
            dataOffset += 8;
        }
        std::uint8_t page[4096];
        if (!readPage(dataPage, page) || dataOffset + entrySize > kPageSize)
            return fail(error, QStringLiteral("Cannot read VBK metadata vector page"));
        out->assign(page + dataOffset, page + dataOffset + entrySize);
        return true;
    }

    bool readDirectory(std::uint64_t rootPage, std::uint64_t count, const QStringList& parent,
                       QVector<ResourceEntry>* resources, std::set<std::uint64_t>* seen,
                       int depth, QString* error) const
    {
        if (!resources || !seen || depth > 128 || count > kMaxEntries ||
            resources->size() > int(kMaxEntries - count))
            return fail(error, QStringLiteral("VBK directory exceeds safe limits"));
        if (seen->count(rootPage))
            return fail(error, QStringLiteral("VBK directory metadata contains a cycle"));
        seen->insert(rootPage);
        for (std::uint64_t i = 0; i < count; ++i) {
            std::vector<std::uint8_t> raw;
            if (!vectorItem(rootPage, count, 0xC0, i, &raw, error)) return false;
            const std::uint32_t type = le32(raw.data());
            const std::uint32_t nameLength = le32(raw.data() + 4);
            if (!nameLength || nameLength > 128)
                return fail(error, QStringLiteral("Invalid VBK directory item name"));
            const QString name = QString::fromUtf8(reinterpret_cast<const char*>(raw.data() + 8),
                                                   int(nameLength));
            if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..") ||
                name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
                name.contains(QChar(0)))
                return fail(error, QStringLiteral("Unsafe VBK directory item name"));
            if (type == 1) {
                const std::uint64_t childRoot = le64(raw.data() + 0x94);
                const std::uint32_t childCount = le32(raw.data() + 0x9C);
                QStringList childPath = parent;
                childPath.append(name);
                if (!readDirectory(childRoot, childCount, childPath, resources,
                                    seen, depth + 1, error)) return false;
            } else if (type == 3) {
                const std::uint64_t fibRoot = le64(raw.data() + 0x98);
                const std::uint64_t fibCount = le64(raw.data() + 0xA0);
                const std::uint64_t fileSize = le64(raw.data() + 0xA8);
                std::shared_ptr<VbkFileStore> content = fileStore(fibRoot, fibCount, fileSize, error);
                if (!content) return false;
                ResourceEntry entry;
                entry.type = QStringLiteral("VEEAM_VBK_FILE");
                entry.name = name;
                entry.dataSize = fileSize;
                entry.hierarchyPath = parent;
                entry.isEmbeddedFile = true;
                entry.content = content;
                resources->push_back(std::move(entry));
            } else if (type == 2 || type == 4 || type == 5) {
                return fail(error, QStringLiteral("VBK external, patch, or increment entry is not supported"));
            } else {
                return fail(error, QStringLiteral("Unknown VBK directory record type"));
            }
        }
        seen->erase(rootPage);
        return true;
    }

    class VbkFileStore final : public fs::IByteStore {
    public:
        VbkFileStore(std::shared_ptr<const VbkContext> context, std::uint64_t size,
                     std::vector<FibBlock> blocks)
            : context_(std::move(context)), size_(size), blocks_(std::move(blocks)) {}

        std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
        bool validate() const override { return context_ && size_ <= std::uint64_t(std::numeric_limits<std::int64_t>::max()); }
        int read(std::int64_t position, std::uint8_t* dst, int count) const override
        {
            if (!dst || position < 0 || count <= 0 || std::uint64_t(position) >= size_) return 0;
            const std::uint64_t available = size_ - std::uint64_t(position);
            const std::size_t wanted = std::size_t(std::min<std::uint64_t>(available, std::uint64_t(count)));
            std::size_t done = 0;
            while (done < wanted) {
                const std::uint64_t at = std::uint64_t(position) + done;
                const std::uint64_t blockIndex = at / context_->blockSize_;
                const std::size_t inBlock = std::size_t(at % context_->blockSize_);
                const std::size_t amount = std::min<std::size_t>(wanted - done,
                    std::size_t(context_->blockSize_) - inBlock);
                if (blockIndex >= blocks_.size()) return int(done);
                const FibBlock& fib = blocks_[std::size_t(blockIndex)];
                if (fib.type == 1) {
                    std::fill(dst + done, dst + done + amount, 0);
                } else if (fib.type == 0 && fib.id < context_->storageBlocks_.size()) {
                    std::vector<std::uint8_t> decoded;
                    if (!context_->decodeStorageBlock(context_->storageBlocks_[std::size_t(fib.id)],
                                                      &decoded)) return int(done);
                    if (inBlock > decoded.size() || amount > decoded.size() - inBlock)
                        return int(done);
                    std::copy(decoded.begin() + std::ptrdiff_t(inBlock),
                              decoded.begin() + std::ptrdiff_t(inBlock + amount), dst + done);
                } else {
                    return int(done);
                }
                done += amount;
            }
            return int(done);
        }

    private:
        std::shared_ptr<const VbkContext> context_;
        std::uint64_t size_;
        std::vector<FibBlock> blocks_;
    };

private:
    struct Slot {
        bool present = false;
        std::uint64_t end = 0;
        std::uint64_t version = 0;
        std::uint64_t directoryRoot = 0;
        std::uint64_t directoryCount = 0;
        std::uint64_t blockRoot = 0;
        std::uint64_t blockCount = 0;
        std::vector<Bank> banks;
    };

    bool fail(QString* error, const QString& message) const
    {
        if (error) *error = message;
        return false;
    }

    bool isVector2() const { return version_ >= 12 && version_ != 0x10008; }

    bool readSlot(std::uint64_t offset, std::uint32_t maxBanksAllowed,
                  std::uint64_t storageEof, Slot* out, QString* error) const
    {
        std::uint8_t fixed[124];
        if (!out || !readExact(*source_, offset, fixed, sizeof(fixed)))
            return fail(error, QStringLiteral("VBK snapshot slot is truncated"));
        const std::uint32_t expectedCrc = le32(fixed);
        const bool present = le32(fixed + 4) != 0;
        const std::uint32_t descriptorBanks = present ? le32(fixed + 24) : 0;
        const std::uint32_t maxBanks = present ? le32(fixed + 116) : maxBanksAllowed;
        const std::uint32_t storedBanks = present ? le32(fixed + 120) : 0;
        if (maxBanks > maxBanksAllowed || storedBanks > maxBanks ||
            descriptorBanks != storedBanks)
            return fail(error, QStringLiteral("VBK snapshot slot has invalid bank counts"));
        std::uint64_t used = 124ULL + std::uint64_t(maxBanks) * 16ULL;
        const std::uint64_t slotSize = (used + kPageSize - 1) & ~(kPageSize - 1);
        if (offset > storageEof || slotSize > storageEof - offset)
            return fail(error, QStringLiteral("VBK snapshot slot exceeds the file"));
        out->present = present;
        out->end = offset + slotSize;
        if (!present) return true;

        std::vector<std::uint8_t> crcBytes(std::size_t(used - 4));
        if (!readExact(*source_, offset + 4, crcBytes.data(), crcBytes.size()))
            return fail(error, QStringLiteral("Cannot read VBK snapshot slot checksum"));
        if (slotFormat_ > 5 && crc32c(crcBytes.data(), crcBytes.size()) != expectedCrc)
            return fail(error, QStringLiteral("VBK snapshot slot CRC32C mismatch"));
        if (slotFormat_ <= 5 && compression::crc32(crcBytes.data(), crcBytes.size()) != expectedCrc)
            return fail(error, QStringLiteral("VBK snapshot slot CRC32 mismatch"));

        out->version = le64(fixed + 8);
        const std::uint64_t declaredEof = le64(fixed + 16);
        if (declaredEof < offset + kPageSize || declaredEof > storageEof)
            return fail(error, QStringLiteral("VBK snapshot length exceeds the file"));
        out->directoryRoot = le64(fixed + 28);
        out->directoryCount = le64(fixed + 36);
        out->blockRoot = le64(fixed + 44);
        out->blockCount = le64(fixed + 52);
        if (out->directoryCount > kMaxEntries || out->blockCount > kMaxEntries)
            return fail(error, QStringLiteral("VBK metadata count exceeds safe limits"));

        const std::uint64_t bankStart = offset + 124;
        for (std::uint32_t i = 0; i < storedBanks; ++i) {
            std::uint8_t desc[16];
            if (!readExact(*source_, bankStart + std::uint64_t(i) * 16, desc, sizeof(desc)))
                return fail(error, QStringLiteral("VBK bank descriptor is truncated"));
            Bank bank;
            bank.offset = le64(desc + 4);
            bank.size = le32(desc + 12);
            if (bank.offset > storageEof || bank.size < kPageSize || bank.size > storageEof - bank.offset)
                return fail(error, QStringLiteral("VBK bank lies outside the file"));
            std::uint8_t bankHeader[4];
            if (!readExact(*source_, bank.offset, bankHeader, sizeof(bankHeader)))
                return fail(error, QStringLiteral("VBK bank header is truncated"));
            if ((version_ == 7 || version_ == 0x10008) &&
                (le16(bankHeader + 2) & kBankFlagEncrypted))
                return fail(error, QStringLiteral("Encrypted VBK banks are not supported"));
            bank.pages = le16(bankHeader);
            if (!bank.pages || std::uint64_t(bank.pages) * kPageSize > bank.size - kPageSize)
                return fail(error, QStringLiteral("VBK bank page count is invalid"));
            out->banks.push_back(bank);
        }
        if (out->banks.size() != storedBanks)
            return fail(error, QStringLiteral("VBK snapshot bank list is incomplete"));
        return true;
    }

    bool metaPages(std::uint64_t root, std::vector<std::uint64_t>* pages,
                   QString* error) const
    {
        if (!pages) return fail(error, QStringLiteral("Invalid VBK metadata page list"));
        {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            const auto cached = metadataPages_.find(root);
            if (cached != metadataPages_.end()) {
                *pages = cached->second;
                return true;
            }
        }
        pages->clear();
        std::set<std::uint64_t> seen;
        std::uint64_t pageNumber = root;
        while (true) {
            if (pageNumber == UINT64_MAX) {
                std::lock_guard<std::mutex> lock(metadataMutex_);
                const std::uint64_t bytes = std::uint64_t(pages->size()) * sizeof(std::uint64_t);
                if (bytes <= kMaxMetadataBlobBytes - metadataPageCacheBytes_) {
                    const auto inserted = metadataPages_.emplace(root, *pages);
                    if (inserted.second) metadataPageCacheBytes_ += bytes;
                }
                return true;
            }
            if (pages->size() >= kMaxPages ||
                (pages->size() + 1) * kPageSize > kMaxMetadataBlobBytes ||
                !seen.insert(pageNumber).second)
                return fail(error, QStringLiteral("VBK metadata page chain is cyclic or too long"));
            std::uint8_t page[4096];
            if (!readPage(pageNumber, page))
                return fail(error, QStringLiteral("VBK metadata page is outside its bank"));
            pages->push_back(pageNumber);
            pageNumber = std::uint64_t(sle64(page));
        }
    }

    bool metaBlob(std::uint64_t root,
                  std::shared_ptr<const std::vector<std::uint8_t> >* data,
                  QString* error) const
    {
        if (!data) return fail(error, QStringLiteral("Invalid VBK metadata blob"));
        {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            const auto cached = metadataBlobs_.find(root);
            if (cached != metadataBlobs_.end()) {
                *data = cached->second;
                return true;
            }
        }
        std::vector<std::uint64_t> pages;
        if (!metaPages(root, &pages, error)) return false;
        if (pages.size() > kMaxMetadataBlobBytes / kPageSize ||
            pages.size() > std::numeric_limits<std::size_t>::max() / kPageSize)
            return fail(error, QStringLiteral("VBK metadata blob is too large"));
        std::shared_ptr<std::vector<std::uint8_t> > blob(new std::vector<std::uint8_t>());
        blob->reserve(pages.size() * std::size_t(kPageSize));
        for (std::uint64_t pageNumber : pages) {
            std::uint8_t page[4096];
            if (!readPage(pageNumber, page))
                return fail(error, QStringLiteral("Cannot read VBK metadata blob page"));
            blob->insert(blob->end(), page, page + sizeof(page));
        }
        if (blob->size() <= kMaxMetadataBlobBytes) {
            std::lock_guard<std::mutex> lock(metadataMutex_);
            if (blob->size() <= kMaxMetadataBlobBytes - metadataBlobCacheBytes_) {
                const auto inserted = metadataBlobs_.emplace(root, blob);
                if (inserted.second) metadataBlobCacheBytes_ += blob->size();
                *data = inserted.first->second;
            } else {
                *data = blob;
            }
        } else {
            *data = blob;
        }
        return true;
    }

    bool vector2Page(const std::vector<std::uint8_t>& table, std::uint64_t index,
                     std::uint64_t* page) const
    {
        if (!page || index > kMaxPages || table.size() < 24) return false;
        const std::size_t count = table.size() / 8;
        std::uint64_t tableIndex = 0;
        if (index < 510) {
            tableIndex = index + 2;
        } else {
            index -= 510;
            std::uint64_t node = 1;
            for (;;) {
                const std::uint64_t mod = node % 3;
                const std::uint64_t capacity = mod == 1 ? 508 : 511;
                if (index < capacity) {
                    tableIndex = node * 512 + (512 - capacity) + index;
                    break;
                }
                index -= capacity;
                if (++node > kMaxPages) return false;
            }
        }
        if (tableIndex >= count) return false;
        const std::int64_t value = sle64(table.data() + tableIndex * 8);
        if (value < 0) return false;
        *page = std::uint64_t(value);
        return true;
    }

    bool readStorageBlocks(std::uint64_t root, std::uint64_t count, QString* error)
    {
        if (count > kMaxEntries) return fail(error, QStringLiteral("VBK block store is too large"));
        const std::size_t entrySize = version_ == 7 || version_ == 0x10008 || version_ >= 9 ? 60 : 44;
        storageBlocks_.reserve(std::size_t(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            std::vector<std::uint8_t> raw;
            if (!vectorItem(root, count, entrySize, i, &raw, error)) return false;
            StorageBlock block;
            block.offset = le64(raw.data() + 5);
            block.allocatedSize = le32(raw.data() + 13);
            std::copy(raw.begin() + 18, raw.begin() + 34, block.digest.begin());
            block.compression = signedByte(raw[34]);
            block.compressedSize = le32(raw.data() + 36);
            block.sourceSize = le32(raw.data() + 40);
            if (!block.sourceSize || block.sourceSize > blockSize_ ||
                !block.compressedSize || block.compressedSize > block.allocatedSize ||
                block.offset > std::uint64_t(source_->capacity()) ||
                block.compressedSize > std::uint64_t(source_->capacity()) - block.offset)
                return fail(error, QStringLiteral("VBK storage block has an invalid range"));
            storageBlocks_.push_back(block);
        }
        return true;
    }

    std::shared_ptr<VbkFileStore> fileStore(std::uint64_t root, std::uint64_t count,
                                             std::uint64_t size, QString* error) const
    {
        if (count > kMaxEntries || size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) {
            fail(error, QStringLiteral("VBK file stream exceeds safe limits"));
            return nullptr;
        }
        std::vector<FibBlock> blocks;
        blocks.reserve(std::size_t(count));
        const std::uint64_t tableCount = (count + kFibBlocksPerTable - 1) / kFibBlocksPerTable;
        for (std::uint64_t tableIndex = 0; tableIndex < tableCount; ++tableIndex) {
            std::vector<std::uint8_t> tableRaw;
            if (!vectorItem(root, tableCount, 24, tableIndex, &tableRaw, error)) return nullptr;
            const std::uint64_t tableRoot = le64(tableRaw.data());
            const std::uint64_t tableEntries = le64(tableRaw.data() + 16);
            const std::uint64_t expected = std::min<std::uint64_t>(kFibBlocksPerTable,
                                                                   count - tableIndex * kFibBlocksPerTable);
            if (tableRoot == UINT64_MAX) {
                FibBlock zeroBlock;
                zeroBlock.size = blockSize_;
                zeroBlock.type = 1;
                for (std::uint64_t i = 0; i < expected; ++i)
                    blocks.push_back(zeroBlock);
                continue;
            }
            if (tableEntries < expected || tableEntries > kMaxEntries) {
                fail(error, QStringLiteral("Invalid VBK file block table size"));
                return nullptr;
            }
            const std::size_t descSize = 46;
            for (std::uint64_t i = 0; i < expected; ++i) {
                std::vector<std::uint8_t> raw;
                if (!vectorItem(tableRoot, tableEntries, descSize, i, &raw, error)) return nullptr;
                FibBlock block;
                block.size = le32(raw.data());
                block.type = raw[4];
                block.id = le64(raw.data() + 21);
                if (!block.size || block.size > blockSize_) {
                    fail(error, QStringLiteral("Invalid VBK file block descriptor"));
                    return nullptr;
                }
                if (block.type == 0 && block.id >= storageBlocks_.size()) {
                    fail(error, QStringLiteral("VBK file block references an unknown storage block"));
                    return nullptr;
                }
                if (block.type != 0 && block.type != 1) {
                    fail(error, QStringLiteral("VBK file block location type is not supported"));
                    return nullptr;
                }
                blocks.push_back(block);
            }
        }
        const std::uint64_t expectedBlocks = (size + blockSize_ - 1) / blockSize_;
        if (expectedBlocks > blocks.size()) {
            fail(error, QStringLiteral("VBK file block map does not cover its declared size"));
            return nullptr;
        }
        blocks.resize(std::size_t(expectedBlocks));
        return std::make_shared<VbkFileStore>(shared_from_this(), size, std::move(blocks));
    }

    bool decodeStorageBlock(const StorageBlock& block, std::vector<std::uint8_t>* out) const
    {
        if (!out || block.compressedSize > 64U * 1024U * 1024U ||
            block.sourceSize > 64U * 1024U * 1024U) return false;
        std::vector<std::uint8_t> bytes(block.compressedSize);
        if (!readExact(*source_, block.offset, bytes.data(), bytes.size())) return false;
        if (block.compression == -1) {
            if (bytes.size() < block.sourceSize) return false;
            out->assign(bytes.begin(), bytes.begin() + block.sourceSize);
        } else {
            if (block.compression != 7 || bytes.size() < 12 ||
                le32(bytes.data()) != kLz4BlockMagic ||
                le32(bytes.data() + 8) != block.sourceSize ||
                !decompressLz4Block(bytes.data() + 12, bytes.size() - 12,
                                    out, block.sourceSize) ||
                crc32c(out->data(), out->size()) != le32(bytes.data() + 4))
                return false;
        }
        if (digestType_ == QByteArrayLiteral("md5")) {
            const QByteArray actual = QCryptographicHash::hash(
                QByteArray(reinterpret_cast<const char*>(out->data()), int(out->size())),
                QCryptographicHash::Md5);
            if (actual.size() != int(block.digest.size()) ||
                !std::equal(block.digest.begin(), block.digest.end(),
                            reinterpret_cast<const std::uint8_t*>(actual.constData())))
                return false;
        }
        return true;
    }

    fs::ByteStorePtr source_;
    std::uint32_t version_ = 0;
    QByteArray digestType_;
    std::uint32_t slotFormat_ = 0;
    std::uint32_t blockSize_ = 0;
    std::vector<Bank> banks_;
    std::vector<StorageBlock> storageBlocks_;
    std::uint64_t rootPage_ = 0;
    std::uint64_t rootCount_ = 0;
    mutable std::mutex metadataMutex_;
    mutable std::map<std::uint64_t, std::vector<std::uint64_t> > metadataPages_;
    mutable std::map<std::uint64_t,
                      std::shared_ptr<const std::vector<std::uint8_t> > > metadataBlobs_;
    mutable std::uint64_t metadataPageCacheBytes_ = 0;
    mutable std::uint64_t metadataBlobCacheBytes_ = 0;

public:
    bool enumerate(QVector<ResourceEntry>* resources, QString* error) const
    {
        std::set<std::uint64_t> seen;
        return readDirectory(rootPage_, rootCount_, QStringList(), resources, &seen, 0, error);
    }

    static bool header(const QByteArray& data)
    {
        return plausibleHeader(reinterpret_cast<const std::uint8_t*>(data.constData()),
                               std::size_t(data.size()));
    }
};

} // namespace

bool VbkModule::hasHeader(const QByteArray& data)
{
    return VbkContext::header(data);
}

ModulePtr VbkModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr VbkModule::open(const fs::ByteStorePtr& file, const QString& sourceName)
{
    auto module = peare::makeUnique<VbkModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::VEEAM_VBK;
    module->info_.description = QStringLiteral("Veeam full backup (VBK)");
    if (!file || !file->validate()) {
        module->info_.error = QStringLiteral("Cannot open VBK source");
        return ModulePtr(module.release());
    }
    std::shared_ptr<VbkContext> context = std::make_shared<VbkContext>(file);
    if (!context->parse(&module->info_.error)) {
        return ModulePtr(module.release());
    }
    if (!context->enumerate(&module->resources_, &module->info_.error)) {
        module->resources_.clear();
    }
    return ModulePtr(module.release());
}

} // namespace peare
