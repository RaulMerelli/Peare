#include "DmgDisk.h"

#include "../compression/peare/Bzip2Decoder.h"
#include "../compression/Crc32.h"
#include "../compression/LzfseDecoder.h"
#include "../modules/DeflateDecoder.h"
#include "../modules/XzModule.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kRunZeros = 0x00000000U;
const std::uint32_t kRunRaw = 0x00000001U;
const std::uint32_t kRunIgnore = 0x00000002U;
const std::uint32_t kRunAdc = 0x80000004U;
const std::uint32_t kRunZlib = 0x80000005U;
const std::uint32_t kRunBzip2 = 0x80000006U;
const std::uint32_t kRunLzfse = 0x80000007U;
const std::uint32_t kRunLzma = 0x80000008U;
const std::uint32_t kRunComment = 0x7ffffffeU;
const std::uint32_t kRunTerminator = 0xffffffffU;

bool runHasPayload(std::uint32_t type) {
    return type == kRunRaw || type == kRunAdc || type == kRunZlib ||
           type == kRunBzip2 || type == kRunLzfse || type == kRunLzma;
}

std::vector<std::uint8_t> inflateDmgZlib(const std::vector<std::uint8_t>& data,
                                         std::size_t expected) {
    std::vector<std::uint8_t> out;
    if (!compression::inflateZlibExact(data, expected, &out))
        out.clear();
    return out;
}

bool inflateDmgAdc(const std::vector<std::uint8_t>& input, std::size_t expected,
                   std::vector<std::uint8_t>* output) {
    std::vector<std::uint8_t> decoded;
    decoded.reserve(expected);
    std::size_t cursor = 0;
    while (cursor < input.size() && decoded.size() < expected) {
        const std::uint8_t control = input[cursor++];
        if (control & 0x80) {
            const std::size_t length = (control & 0x7f) + 1;
            if (length > input.size() - cursor || length > expected - decoded.size()) return false;
            decoded.insert(decoded.end(), input.begin() + cursor,
                           input.begin() + cursor + length);
            cursor += length;
            continue;
        }

        std::size_t length = 0;
        std::size_t distance = 0;
        if (control & 0x40) {
            if (cursor + 2 > input.size()) return false;
            length = (control & 0x3f) + 4;
            distance = (std::size_t(input[cursor]) << 8) | input[cursor + 1];
            cursor += 2;
        } else {
            if (cursor >= input.size()) return false;
            length = ((control >> 2) & 0x0f) + 3;
            distance = (std::size_t(control & 3) << 8) | input[cursor++];
        }
        ++distance;
        if (distance > decoded.size() || length > expected - decoded.size()) return false;
        for (std::size_t i = 0; i < length; ++i)
            decoded.push_back(decoded[decoded.size() - distance]);
    }
    if (cursor != input.size() || decoded.size() != expected) return false;
    output->swap(decoded);
    return true;
}

}  // namespace

DmgRunStore::DmgRunStore(ByteStorePtr source, std::int64_t sectorCount,
                         std::vector<DmgRun> runs)
    : source_(std::move(source)), sectorCount_(sectorCount), runs_(std::move(runs)) {
    if (!source_) {
        error_ = "Null DMG source";
        return;
    }
    if (sectorCount_ < 0 || sectorCount_ > std::numeric_limits<std::int64_t>::max() / 512) {
        error_ = "Invalid DMG sector count";
        return;
    }
    for (const DmgRun& run : runs_) {
        if (run.type == kRunComment || run.type == kRunTerminator) continue;
        if (run.sectorStart < 0 || run.sectorCount < 0 ||
            run.sectorStart > sectorCount_ || run.sectorCount > sectorCount_ - run.sectorStart) {
            error_ = "DMG run is outside its declared bounds";
            return;
        }
        if (run.type != kRunZeros && run.type != kRunRaw && run.type != kRunIgnore &&
            run.type != kRunAdc && run.type != kRunZlib && run.type != kRunBzip2 &&
            run.type != kRunLzfse && run.type != kRunLzma) {
            error_ = "Unsupported DMG run type";
            return;
        }
        if (runHasPayload(run.type) &&
            (run.compOffset < 0 || run.compLength < 0 ||
             run.compOffset > source_->capacity() ||
             run.compLength > source_->capacity() - run.compOffset)) {
            error_ = "DMG run payload is outside the source bounds";
            return;
        }
        if (run.type == kRunRaw && run.compLength < run.sectorCount * 512) {
            error_ = "DMG raw run is shorter than its sector range";
            return;
        }
        if ((run.type == kRunZlib || run.type == kRunBzip2 || run.type == kRunLzfse ||
             run.type == kRunAdc || run.type == kRunLzma) &&
            (!run.compLength || !run.sectorCount)) {
            error_ = "DMG compressed run has an empty range";
            return;
        }
    }
    std::sort(runs_.begin(), runs_.end(), [](const DmgRun& left, const DmgRun& right) {
        return left.sectorStart < right.sectorStart;
    });
    std::int64_t previousEnd = 0;
    bool havePrevious = false;
    for (const DmgRun& run : runs_) {
        if (run.type == kRunComment || run.type == kRunTerminator || run.sectorCount == 0) continue;
        if (havePrevious && run.sectorStart < previousEnd) {
            error_ = "Overlapping DMG run ranges";
            return;
        }
        previousEnd = run.sectorStart + run.sectorCount;
        havePrevious = true;
    }
    valid_ = true;
}

int DmgRunStore::read(std::int64_t pos, std::uint8_t* dst, int count) const {
    if (!valid_ || pos < 0 || count <= 0 || pos >= capacity()) return 0;
    std::int64_t want64 = capacity() - pos;
    if (want64 > count) want64 = count;
    int produced = 0;
    while (want64 > 0) {
        const std::int64_t absSector = (pos + produced) / 512;
        bool matched = false;
        for (std::size_t i = 0; i < runs_.size(); ++i) {
            const DmgRun& r = runs_[i];
            if (r.type == kRunComment || r.type == kRunTerminator)
                continue;
            if (absSector < r.sectorStart || absSector >= r.sectorStart + r.sectorCount)
                continue;
            const std::int64_t runOffset = (pos + produced) - r.sectorStart * 512;
            const std::int64_t leftInRun = r.sectorCount * 512 - runOffset;
            const int toCopy =
                leftInRun < want64 ? static_cast<int>(leftInRun) : static_cast<int>(want64);

            if (r.type == kRunZeros || r.type == kRunIgnore) {
                std::fill(dst + produced, dst + produced + toCopy, std::uint8_t(0));
            } else if (r.type == kRunRaw) {
                const int n = source_->read(r.compOffset + runOffset, dst + produced, toCopy);
                if (n <= 0) return produced;
                produced += n;
                want64 -= n;
                matched = true;
                break;
            } else if (r.type == kRunZlib || r.type == kRunBzip2 || r.type == kRunLzfse ||
                       r.type == kRunAdc || r.type == kRunLzma) {
                if (!loadRun(i)) return produced;
                const std::vector<std::uint8_t>& inflated = cache_.find(i)->second;
                std::copy(inflated.begin() + static_cast<std::ptrdiff_t>(runOffset),
                          inflated.begin() + static_cast<std::ptrdiff_t>(runOffset + toCopy),
                          dst + produced);
            } else {
                return produced;
            }

            if (r.type != kRunRaw) {
                produced += toCopy;
                want64 -= toCopy;
            }
            matched = true;
            break;
        }
        if (!matched) {
            std::int64_t nextRun = capacity();
            const std::int64_t current = pos + produced;
            for (const DmgRun& r : runs_) {
                if (r.type == kRunComment || r.type == kRunTerminator || r.sectorCount == 0)
                    continue;
                if (r.sectorStart > current / 512) {
                    nextRun = r.sectorStart * 512;
                    break;
                }
            }
            const std::int64_t gap = std::min(want64, nextRun - current);
            if (gap <= 0) return produced;
            const int toZero = static_cast<int>(gap);
            std::fill(dst + produced, dst + produced + toZero, std::uint8_t(0));
            produced += toZero;
            want64 -= toZero;
        }
    }
    return produced;
}

bool DmgRunStore::verifyChecksum(std::uint32_t expected) const {
    if (!valid_) return false;
    const auto& table = compression::crc32Table();
    std::uint32_t crc = 0xffffffffU;
    const std::size_t chunkSize = 1024U * 1024U;
    for (std::size_t i = 0; i < runs_.size(); ++i) {
        const DmgRun& run = runs_[i];
        if (!runHasPayload(run.type)) continue;
        if (run.type == kRunRaw) {
            std::vector<std::uint8_t> buffer(chunkSize);
            std::int64_t remaining = run.sectorCount * 512;
            std::int64_t offset = run.compOffset;
            while (remaining > 0) {
                const int amount = static_cast<int>(
                    std::min<std::int64_t>(remaining, buffer.size()));
                if (source_->read(offset, buffer.data(), amount) != amount) return false;
                for (int j = 0; j < amount; ++j)
                    crc = (crc >> 8) ^ table[0][(crc ^ buffer[static_cast<std::size_t>(j)]) & 0xffU];
                offset += amount;
                remaining -= amount;
            }
            continue;
        }
        if (!loadRun(i)) return false;
        const std::vector<std::uint8_t>& decoded = cache_.find(i)->second;
        for (std::uint8_t byte : decoded)
            crc = (crc >> 8) ^ table[0][(crc ^ byte) & 0xffU];
    }
    return ~crc == expected;
}

bool DmgRunStore::loadRun(std::size_t index) const {
    if (cache_.find(index) != cache_.end()) return true;
    if (index >= runs_.size()) return false;
    const DmgRun& r = runs_[index];
    if (r.compLength <= 0 || r.sectorCount <= 0) return false;
    if (r.compLength > std::numeric_limits<int>::max()) return false;
    std::vector<std::uint8_t> compressed = source_->readRange(r.compOffset, r.compLength);
    if (compressed.size() != static_cast<std::size_t>(r.compLength)) return false;
    if (std::uint64_t(r.sectorCount) >
        std::numeric_limits<std::size_t>::max() / 512) return false;
    const std::size_t expected = static_cast<std::size_t>(r.sectorCount) * 512;
    std::vector<std::uint8_t> inflated;
    bool ok = false;
    if (r.type == kRunZlib) {
        inflated = inflateDmgZlib(compressed, expected);
        ok = inflated.size() == expected;
    } else if (r.type == kRunBzip2) {
        ok = compression::decompressBzip2(compressed.data(), compressed.size(), expected,
                                           false, &inflated);
    } else if (r.type == kRunAdc) {
        ok = inflateDmgAdc(compressed, expected, &inflated);
    } else if (r.type == kRunLzma) {
        ok = XzModule::decodePayload(compressed, &inflated, expected) &&
             inflated.size() == expected;
    } else if (r.type == kRunLzfse) {
        ok = compression::decodeLzfse(compressed, expected, &inflated) &&
             inflated.size() == expected;
    }
    if (!ok || inflated.size() != expected) return false;
    if (inflated.empty() && expected != 0) return false;
    const std::size_t cacheLimit = 64U * 1024U * 1024U;
    if (inflated.size() > cacheLimit) {
        cache_.clear();
        cacheOrder_.clear();
        cacheBytes_ = 0;
    } else {
        while (cacheBytes_ > cacheLimit - inflated.size() && !cacheOrder_.empty()) {
            const std::size_t oldest = cacheOrder_.front();
            cacheOrder_.pop_front();
            std::map<std::size_t, std::vector<std::uint8_t> >::iterator cached =
                cache_.find(oldest);
            if (cached != cache_.end()) {
                cacheBytes_ -= cached->second.size();
                cache_.erase(cached);
            }
        }
    }
    cacheBytes_ += inflated.size();
    cache_[index] = inflated;
    cacheOrder_.push_back(index);
    return true;
}

}  // namespace fs
}  // namespace peare
