#include "MfsReader.h"
#include "MacRoman.h"

#include <algorithm>
#include <set>

namespace peare {
namespace fs {
namespace {

std::uint16_t word(const std::uint8_t* p) {
    return (std::uint16_t(p[0]) << 8) | p[1];
}

std::uint32_t longWord(const std::uint8_t* p) {
    return (std::uint32_t(word(p)) << 16) | word(p + 2);
}

}  // namespace

bool MfsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size < 1088) return false;
    const std::uint8_t* m = data + 1024;
    const std::uint32_t block = longWord(m + 20);
    const unsigned count = word(m + 18);
    const unsigned directory = word(m + 14);
    const unsigned first = word(m + 28);
    return word(m) == 0xd2d7 && directory >= 4 && first >= 4 && word(m + 16) > 0 &&
           count > 0 && count <= 4093 && block >= 512 && block % 512 == 0 &&
           m[36] > 0 && m[36] <= 27 &&
           (count * 12 + 7) / 8 + 64 <= (std::min(directory, first) - 2u) * 512u;
}

MfsReader::MfsReader(ByteStorePtr image) : image_(std::move(image)) {
    valid_ = initialize();
    if (!valid_) error_ = "Invalid or unsupported Macintosh MFS volume";
}

bool MfsReader::initialize() {
    std::uint8_t header[1088];
    if (!image_ || !image_->readExactlyChecked(0, header, sizeof(header)) ||
        !hasPrefix(header, sizeof(header)) || image_->capacity() < 0) return false;
    const std::uint8_t* m = header + 1024;
    const std::uint16_t dirStart = word(m + 14);
    const std::uint16_t dirBlocks = word(m + 16);
    directoryStart_ = dirStart;
    directoryBlocks_ = dirBlocks;
    blockCount_ = word(m + 18);
    blockSize_ = longWord(m + 20);
    firstBlock_ = word(m + 28);
    const std::uint64_t dirEnd = (std::uint64_t(dirStart) + dirBlocks) * 512;
    const std::uint64_t dataEnd = std::uint64_t(firstBlock_) * 512 +
                                  std::uint64_t(blockCount_) * blockSize_;
    if (dirEnd > std::uint64_t(image_->capacity()) || dataEnd > std::uint64_t(image_->capacity()))
        return false;
    map_.resize((unsigned(blockCount_) * 12 + 7) / 8);
    if (!image_->readExactlyChecked(1088, map_.data(), map_.size())) return false;
    unsigned files = 0;
    for (unsigned sector = 0; sector < dirBlocks; ++sector) {
        std::uint8_t data[512];
        if (!image_->readExactlyChecked(std::int64_t(dirStart + sector) * 512, data, sizeof(data)))
            return false;
        for (unsigned pos = 0; pos < 512 && (data[pos] & 0x80);) {
            if (pos + 51 > 512) return false;
            const unsigned length = data[pos + 50];
            const unsigned record = (51 + length + 1) & ~1u;
            if (!length || record > 512 - pos) return false;
            std::string name = macRomanName(data + pos + 51, length, true);
            if (name.empty()) return false;
            if (name == ".") name = "%2E";
            if (name == "..") name = "%2E%2E";
            if (data[pos + 1]) {
                static const char hex[] = "0123456789ABCDEF";
                name += "%v";
                name += hex[data[pos + 1] >> 4];
                name += hex[data[pos + 1] & 15];
            }
            Entry entry = {};
            entry.data = {word(data + pos + 22), longWord(data + pos + 24), longWord(data + pos + 28)};
            entry.resource = {word(data + pos + 32), longWord(data + pos + 34), longWord(data + pos + 38)};
            if (!entries_.emplace(name, entry).second) return false;
            ++files;
            pos += record;
        }
    }
    return files == word(m + 12);
}

std::uint16_t MfsReader::nextBlock(std::uint16_t block) const {
    const unsigned index = unsigned(block - 2);
    const unsigned offset = index * 3 / 2;
    if ((index & 1) == 0) return (std::uint16_t(map_[offset]) << 4) | (map_[offset + 1] >> 4);
    return (std::uint16_t(map_[offset] & 15) << 8) | map_[offset + 1];
}

ByteStorePtr MfsReader::forkStore(const Fork& fork) const {
    if (!fork.length && !fork.allocated)
        return std::make_shared<MemoryStore>(std::vector<std::uint8_t>());
    if (fork.allocated < fork.length || fork.allocated % blockSize_ != 0 ||
        fork.allocated / blockSize_ > blockCount_) return {};
    const unsigned count = fork.allocated / blockSize_;
    std::uint16_t block = fork.first;
    std::set<std::uint16_t> seen;
    std::vector<ByteStorePtr> parts;
    for (unsigned i = 0; i < count; ++i) {
        if (block < 2 || block == 0xfff || unsigned(block - 2) >= blockCount_ ||
            !seen.insert(block).second) return {};
        const std::uint64_t offset = std::uint64_t(firstBlock_) * 512 +
                                     std::uint64_t(block - 2) * blockSize_;
        const std::uint64_t directory = std::uint64_t(directoryStart_) * 512;
        const std::uint64_t directoryEnd = directory + std::uint64_t(directoryBlocks_) * 512;
        if (offset < directoryEnd && directory < offset + blockSize_) return {};
        parts.push_back(std::make_shared<SubStore>(image_, std::int64_t(offset), blockSize_));
        block = nextBlock(block);
    }
    if (block != 1) return {};
    ByteStorePtr joined = std::make_shared<ConcatStore>(std::move(parts));
    return std::make_shared<SubStore>(joined, 0, fork.length);
}

std::vector<DiscEntry> MfsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_) return result;
    if (path.empty() || path == "/") {
        for (const auto& pair : entries_) {
            const bool dual = pair.second.resource.length != 0;
            result.push_back(DiscEntry(pair.first, dual, dual ? 0 : pair.second.data.length));
        }
    } else {
        const std::string name = path[0] == '/' ? path.substr(1) : path;
        const auto found = entries_.find(name);
        if (found != entries_.end() && found->second.resource.length) {
            result.push_back(DiscEntry("Data Fork", false, found->second.data.length));
            result.push_back(DiscEntry("Resource Fork", false, found->second.resource.length));
        }
    }
    return result;
}

ByteStorePtr MfsReader::openFile(const std::string& path) const {
    if (!valid_) return {};
    const std::string key = !path.empty() && path[0] == '/' ? path.substr(1) : path;
    const std::size_t slash = key.find('/');
    const auto found = entries_.find(key.substr(0, slash));
    if (found == entries_.end()) return {};
    if (slash == std::string::npos)
        return found->second.resource.length ? ByteStorePtr() : forkStore(found->second.data);
    const std::string fork = key.substr(slash + 1);
    if (fork == "Data Fork") return forkStore(found->second.data);
    if (fork == "Resource Fork") return forkStore(found->second.resource);
    return {};
}

}  // namespace fs
}  // namespace peare
