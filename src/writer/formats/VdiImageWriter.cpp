#include "VdiImageWriter.h"

#include <QByteArray>
#include <QFileInfo>
#include <QUuid>
#include <QtEndian>

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace peare {
namespace writer {
namespace {

const quint32 kVdiSignature = 0xbeda107fU;
const quint32 kBlockFree = 0xffffffffU;
const quint32 kBlockZero = 0xfffffffeU;
const qint64 kVdiBlockSize = 1024 * 1024;
const qint64 kVdiDataAlignment = 1024 * 1024;
const qint64 kVdiHeaderStart = 72;
const qint64 kVdiHeaderSize = 400;

qint64 aligned(qint64 value, qint64 alignment) {
    if (value < 0 || alignment <= 0 || value > (std::numeric_limits<qint64>::max)() - alignment)
        return -1;
    return ((value + alignment - 1) / alignment) * alignment;
}

bool writeExact(QFile* file, qint64 offset, const char* data, qint64 length) {
    if (!file || offset < 0 || length < 0 || !file->seek(offset)) return false;
    qint64 done = 0;
    while (done < length) {
        const qint64 count = file->write(data + done, length - done);
        if (count <= 0) return false;
        done += count;
    }
    return true;
}

QByteArray storedUuid() {
    QByteArray bytes = QUuid::createUuid().toRfc4122();
    std::reverse(bytes.begin(), bytes.begin() + 4);
    std::reverse(bytes.begin() + 4, bytes.begin() + 6);
    std::reverse(bytes.begin() + 6, bytes.begin() + 8);
    return bytes;
}

}  // namespace

VdiImageWriter::VdiImageWriter(QFile* file, bool writable, QString* error)
    : file_(file), writable_(writable) {
    valid_ = parse(error);
}

bool VdiImageWriter::readFile(qint64 offset, char* data, qint64 length) const {
    if (!file_ || offset < 0 || length < 0 || offset > file_->size() ||
        length > file_->size() - offset || !file_->seek(offset)) return false;
    qint64 done = 0;
    while (done < length) {
        const qint64 count = file_->read(data + done, length - done);
        if (count <= 0) return false;
        done += count;
    }
    return true;
}

bool VdiImageWriter::writeFile(qint64 offset, const char* data, qint64 length) {
    return writable_ && writeExact(file_, offset, data, length);
}

qint64 VdiImageWriter::blockFileOffset(quint32 physicalBlock) const {
    const qint64 stride = blockSize_ + blockExtraSize_;
    if (physicalBlock > quint64((std::numeric_limits<qint64>::max)() - dataOffset_) /
            quint64(stride)) return -1;
    return dataOffset_ + qint64(physicalBlock) * stride + blockExtraSize_;
}

bool VdiImageWriter::parse(QString* error) {
    auto fail = [&](const QString& message) {
        if (error) *error = message;
        return false;
    };
    if (!file_ || !file_->isOpen() || file_->size() < kVdiHeaderStart + 4)
        return fail(QStringLiteral("Truncated VDI image."));
    QByteArray preheader(72, Qt::Uninitialized);
    if (!readFile(0, preheader.data(), preheader.size()) ||
        qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(preheader.constData() + 64)) !=
            kVdiSignature)
        return fail(QStringLiteral("Invalid VDI signature."));
    const quint32 version = qFromLittleEndian<quint32>(
        reinterpret_cast<const uchar*>(preheader.constData() + 68));
    const quint32 major = version >> 16;
    const quint32 minor = version & 0xffffU;
    QByteArray header;
    quint32 imageType = 0;
    quint32 blockCount = 0;
    quint32 storedAllocated = 0;
    qint64 minimumBlocksOffset = 0;
    if (version == 0x00000002U) {
        if (file_->size() < kVdiHeaderStart + 348)
            return fail(QStringLiteral("Truncated VDI version 0 header."));
        header.resize(348);
        if (!readFile(kVdiHeaderStart, header.data(), header.size()))
            return fail(QStringLiteral("Cannot read VDI version 0 header."));
        imageType = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData()));
        diskSize_ = qint64(qFromLittleEndian<quint64>(
            reinterpret_cast<const uchar*>(header.constData() + 280)));
        blockSize_ = qint64(qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 288)));
        blockCount = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 292));
        storedAllocated = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 296));
        blocksOffset_ = kVdiHeaderStart + 348;
        dataOffset_ = blocksOffset_ + qint64(blockCount) * 4;
        minimumBlocksOffset = kVdiHeaderStart + 348;
        versionOne_ = false;
    } else if (major == 1 && minor == 1) {
        QByteArray sizeBytes(4, Qt::Uninitialized);
        if (!readFile(kVdiHeaderStart, sizeBytes.data(), sizeBytes.size()))
            return fail(QStringLiteral("Truncated VDI version 1 header."));
        const quint32 headerSize = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(sizeBytes.constData()));
        if (headerSize < 384 || headerSize > 4096 ||
            kVdiHeaderStart + headerSize > file_->size())
            return fail(QStringLiteral("Invalid VDI header size."));
        header.resize(int(headerSize));
        if (!readFile(kVdiHeaderStart, header.data(), header.size()))
            return fail(QStringLiteral("Cannot read VDI version 1 header."));
        imageType = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 4));
        blocksOffset_ = qint64(qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 268)));
        dataOffset_ = qint64(qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 272)));
        diskSize_ = qint64(qFromLittleEndian<quint64>(
            reinterpret_cast<const uchar*>(header.constData() + 296)));
        blockSize_ = qint64(qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 304)));
        blockExtraSize_ = qint64(qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 308)));
        blockCount = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 312));
        storedAllocated = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(header.constData() + 316));
        minimumBlocksOffset = kVdiHeaderStart + headerSize;
        versionOne_ = true;
    } else {
        return fail(QStringLiteral("Unsupported VDI version."));
    }
    if ((imageType != 1 && imageType != 2) || diskSize_ <= 0 || diskSize_ % 512 ||
        blockSize_ < 512 || (blockSize_ & (blockSize_ - 1)) ||
        !blockCount || blockCount != quint64((diskSize_ - 1) / blockSize_ + 1) ||
        blockCount > quint32((std::numeric_limits<int>::max)() / 4) ||
        blocksOffset_ < minimumBlocksOffset || dataOffset_ <= 0 ||
        blocksOffset_ > file_->size() || qint64(blockCount) * 4 > file_->size() - blocksOffset_ ||
        dataOffset_ < blocksOffset_ + qint64(blockCount) * 4 || dataOffset_ > file_->size())
        return fail(QStringLiteral("Invalid VDI geometry or block-map range."));
    fixed_ = imageType == 2;
    QByteArray table(int(blockCount) * 4, Qt::Uninitialized);
    if (!readFile(blocksOffset_, table.data(), table.size()))
        return fail(QStringLiteral("Cannot read VDI block map."));
    blockMap_.resize(int(blockCount));
    std::vector<unsigned char> physicalSeen(blockCount, 0);
    quint32 inferredAllocated = 0;
    for (quint32 i = 0; i < blockCount; ++i) {
        const quint32 physical = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar*>(table.constData() + qint64(i) * 4));
        blockMap_[int(i)] = physical;
        if (physical == kBlockFree || physical == kBlockZero) {
            if (fixed_) return fail(QStringLiteral("Fixed VDI contains an unallocated block."));
            continue;
        }
        if (physical == kBlockFree - 1 || physical >= blockCount)
            return fail(QStringLiteral("VDI block map contains an invalid block index."));
        if (physicalSeen[physical])
            return fail(QStringLiteral("VDI block map reuses a physical block."));
        physicalSeen[physical] = 1;
        inferredAllocated = qMax(inferredAllocated, physical + 1);
    }
    allocatedBlocks_ = storedAllocated;
    if (allocatedBlocks_ > blockCount || inferredAllocated > allocatedBlocks_ ||
        (fixed_ && allocatedBlocks_ != blockCount))
        return fail(QStringLiteral("VDI allocated-block count is inconsistent."));
    for (quint32 physical = 0; physical < allocatedBlocks_; ++physical) {
        const qint64 offset = blockFileOffset(physical);
        if (offset < dataOffset_ || offset > file_->size() ||
            blockSize_ > file_->size() - offset)
            return fail(QStringLiteral("VDI allocated block is outside the image."));
    }
    valid_ = true;
    return true;
}

bool VdiImageWriter::create(QFile* file, qint64 diskSize, bool fixed,
                            bool versionOne, QString* error) {
    auto fail = [&](const QString& message) {
        if (error) *error = message;
        return false;
    };
    if (!file || !file->isOpen() || !file->isWritable() || diskSize <= 0 ||
        diskSize % 512)
        return fail(QStringLiteral("Invalid VDI creation target or disk size."));
    const qint64 blockCount64 = (diskSize - 1) / kVdiBlockSize + 1;
    const qint64 headerSize = versionOne ? kVdiHeaderSize : 348;
    const qint64 blocksOffset = versionOne
        ? aligned(kVdiHeaderStart + headerSize, 512)
        : kVdiHeaderStart + headerSize;
    const qint64 tableEnd = blocksOffset + blockCount64 * 4;
    const qint64 dataOffset = versionOne
        ? aligned(tableEnd, kVdiDataAlignment) : tableEnd;
    if (blockCount64 <= 0 ||
        blockCount64 > qint64((std::numeric_limits<int>::max)() / 4) ||
        blocksOffset < 0 || dataOffset < 0 ||
        dataOffset > (std::numeric_limits<quint32>::max)())
        return fail(QStringLiteral("VDI disk size exceeds the format limits."));
    QByteArray header(int(headerSize), char(0));
    if (versionOne) {
        qToLittleEndian<quint32>(quint32(kVdiHeaderSize),
            reinterpret_cast<uchar*>(header.data()));
        qToLittleEndian<quint32>(fixed ? 2U : 1U,
            reinterpret_cast<uchar*>(header.data() + 4));
        qToLittleEndian<quint32>(quint32(blocksOffset),
            reinterpret_cast<uchar*>(header.data() + 268));
        qToLittleEndian<quint32>(quint32(dataOffset),
            reinterpret_cast<uchar*>(header.data() + 272));
        qToLittleEndian<quint64>(quint64(diskSize),
            reinterpret_cast<uchar*>(header.data() + 296));
        qToLittleEndian<quint32>(quint32(kVdiBlockSize),
            reinterpret_cast<uchar*>(header.data() + 304));
        qToLittleEndian<quint32>(0U, reinterpret_cast<uchar*>(header.data() + 308));
        qToLittleEndian<quint32>(quint32(blockCount64),
            reinterpret_cast<uchar*>(header.data() + 312));
        qToLittleEndian<quint32>(fixed ? quint32(blockCount64) : 0U,
            reinterpret_cast<uchar*>(header.data() + 316));
    } else {
        qToLittleEndian<quint32>(fixed ? 2U : 1U,
            reinterpret_cast<uchar*>(header.data()));
        qToLittleEndian<quint64>(quint64(diskSize),
            reinterpret_cast<uchar*>(header.data() + 280));
        qToLittleEndian<quint32>(quint32(kVdiBlockSize),
            reinterpret_cast<uchar*>(header.data() + 288));
        qToLittleEndian<quint32>(quint32(blockCount64),
            reinterpret_cast<uchar*>(header.data() + 292));
        qToLittleEndian<quint32>(fixed ? quint32(blockCount64) : 0U,
            reinterpret_cast<uchar*>(header.data() + 296));
    }
    const QByteArray creationUuid = storedUuid();
    const QByteArray modificationUuid = storedUuid();
    const int creationUuidOffset = versionOne ? 320 : 300;
    const int modificationUuidOffset = versionOne ? 336 : 316;
    std::memcpy(header.data() + creationUuidOffset, creationUuid.constData(), 16);
    std::memcpy(header.data() + modificationUuidOffset,
                modificationUuid.constData(), 16);

    QByteArray preheader(72, char(0));
    const QByteArray banner("<<< Sun xVM VirtualBox Disk Image >>>\n");
    std::memcpy(preheader.data(), banner.constData(), size_t(banner.size()));
    qToLittleEndian<quint32>(kVdiSignature,
        reinterpret_cast<uchar*>(preheader.data() + 64));
    qToLittleEndian<quint32>(versionOne ? 0x00010001U : 0x00000002U,
        reinterpret_cast<uchar*>(preheader.data() + 68));
    if (!writeExact(file, 0, preheader.constData(), preheader.size()) ||
        !writeExact(file, kVdiHeaderStart, header.constData(), header.size()))
        return fail(file->errorString());

    const qint64 mapBytes = blockCount64 * 4;
    if (!file->resize(dataOffset)) return fail(file->errorString());
    QByteArray map(int(mapBytes), char(0));
    for (qint64 i = 0; i < blockCount64; ++i) {
        const quint32 entry = fixed ? quint32(i) : kBlockFree;
        qToLittleEndian<quint32>(entry,
            reinterpret_cast<uchar*>(map.data() + i * 4));
    }
    if (!writeExact(file, blocksOffset, map.constData(), map.size()))
        return fail(file->errorString());
    if (fixed) {
        const qint64 lastBlock = dataOffset + (blockCount64 - 1) * kVdiBlockSize;
        if (lastBlock < dataOffset || kVdiBlockSize >
                (std::numeric_limits<qint64>::max)() - lastBlock ||
            !file->resize(lastBlock + kVdiBlockSize))
            return fail(file->errorString());
    }
    return file->flush() || fail(file->errorString());
}

bool VdiImageWriter::read(qint64 offset, char* data, qint64 length) const {
    if (!valid_ || !data || offset < 0 || length < 0 || offset > diskSize_ ||
        length > diskSize_ - offset) return false;
    qint64 done = 0;
    while (done < length) {
        const qint64 logical = offset + done;
        const qint64 block = logical / blockSize_;
        const qint64 inBlock = logical % blockSize_;
        const qint64 count = qMin(length - done, blockSize_ - inBlock);
        const quint32 physical = blockMap_.at(int(block));
        if (physical == kBlockFree || physical == kBlockZero) {
            std::memset(data + done, 0, size_t(count));
        } else {
            const qint64 fileOffset = blockFileOffset(physical) + inBlock;
            if (!readFile(fileOffset, data + done, count)) return false;
        }
        done += count;
    }
    return true;
}

bool VdiImageWriter::write(qint64 offset, const char* data, qint64 length) {
    if (!valid_ || !writable_ || !data || offset < 0 || length < 0 ||
        offset > diskSize_ || length > diskSize_ - offset) return false;
    qint64 done = 0;
    while (done < length) {
        const qint64 logical = offset + done;
        const qint64 block = logical / blockSize_;
        const qint64 inBlock = logical % blockSize_;
        const qint64 count = qMin(length - done, blockSize_ - inBlock);
        quint32 physical = blockMap_[int(block)];
        if (!fixed_ && (physical == kBlockFree || physical == kBlockZero)) {
            if (allocatedBlocks_ >= quint32(blockMap_.size())) return false;
            physical = allocatedBlocks_++;
            blockMap_[int(block)] = physical;
            const qint64 blockOffset = blockFileOffset(physical);
            if (blockOffset < 0 || blockSize_ >
                    (std::numeric_limits<qint64>::max)() - blockOffset ||
                !file_->resize(blockOffset + blockSize_)) return false;
            const QByteArray zeroChunk(64 * 1024, char(0));
            for (qint64 zeroed = 0; zeroed < blockSize_;) {
                const qint64 zeroCount = qMin(qint64(zeroChunk.size()),
                                               blockSize_ - zeroed);
                if (!writeFile(blockOffset + zeroed, zeroChunk.constData(),
                               zeroCount)) return false;
                zeroed += zeroCount;
            }
        }
        const qint64 fileOffset = blockFileOffset(physical) + inBlock;
        if (fileOffset < 0 || !writeFile(fileOffset, data + done, count)) return false;
        done += count;
    }
    return true;
}

bool VdiImageWriter::finish(QString* error) {
    if (!valid_ || !writable_) {
        if (error) *error = QStringLiteral("VDI writer is not active.");
        return false;
    }
    QByteArray table(blockMap_.size() * 4, Qt::Uninitialized);
    for (int i = 0; i < blockMap_.size(); ++i)
        qToLittleEndian<quint32>(blockMap_.at(i),
            reinterpret_cast<uchar*>(table.data() + qint64(i) * 4));
    if (!writeFile(blocksOffset_, table.constData(), table.size())) {
        if (error) *error = file_ ? file_->errorString() : QStringLiteral("Cannot update VDI block map.");
        return false;
    }
    QByteArray allocated(4, Qt::Uninitialized);
    qToLittleEndian<quint32>(allocatedBlocks_,
        reinterpret_cast<uchar*>(allocated.data()));
    const qint64 allocatedOffset = kVdiHeaderStart + (versionOne_ ? 316 : 296);
    const qint64 modificationUuidOffset = kVdiHeaderStart +
        (versionOne_ ? 336 : 316);
    if (!writeFile(allocatedOffset, allocated.constData(), allocated.size())) {
        if (error) *error = file_ ? file_->errorString() : QStringLiteral("Cannot update VDI header.");
        return false;
    }
    const QByteArray modificationUuid = storedUuid();
    if (!writeFile(modificationUuidOffset,
                   modificationUuid.constData(), modificationUuid.size())) {
        if (error) *error = file_ ? file_->errorString() : QStringLiteral("Cannot update VDI UUID.");
        return false;
    }
    if (!file_->flush()) {
        if (error) *error = file_->errorString();
        return false;
    }
    writable_ = false;
    return true;
}

}  // namespace writer
}  // namespace peare
