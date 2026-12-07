#include "ZpaqModule.h"
#include "ZpaqModel.h"
#include "ZpaqCrypto.h"
#include "../fs/QFileByteStore.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QTemporaryFile>
#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <vector>

namespace peare {
namespace {

const QByteArray kLocatorTag = QByteArray::fromHex("376b5374a03183d38cb228b0d3");
const quint32 kMaximumBlocks = 1000000U;
const quint32 kMaximumEntries = 1000000U;
const quint32 kMaximumNameBytes = 65535U;
const quint64 kMaximumMemoryBytes = quint64(256) * 1024 * 1024;
const quint64 kMaximumZpaqlInstructions = quint64(32) * 1024 * 1024;
const int kOutputMemoryThreshold = 1024 * 1024;

class ZpaqOutputStore final : public fs::IByteStore {
public:
    std::int64_t capacity() const override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_;
    }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override
    {
        if (pos < 0 || count <= 0 || !dst) return 0;
        std::lock_guard<std::mutex> lock(mutex_);
        if (pos >= size_) return 0;
        const int length = int(std::min<std::int64_t>(count, size_ - pos));
        if (!spilled_) {
            std::memcpy(dst, memory_.constData() + pos, std::size_t(length));
            return length;
        }
        if (!flushPending() || !file_.seek(pos)) return 0;
        const qint64 got = file_.read(reinterpret_cast<char*>(dst), length);
        return got > 0 ? int(got) : 0;
    }

    bool appendByte(quint8 value)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!spilled_ && size_ < kOutputMemoryThreshold) {
            memory_.append(char(value));
            ++size_;
            return true;
        }
        if (!spilled_ && !spill()) return false;
        pending_.append(char(value));
        ++size_;
        return pending_.size() < 65536 || flushPending();
    }

    bool validate() const override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_ >= 0 && (!spilled_ || file_.isOpen());
    }

private:
    bool spill()
    {
        if (!file_.open()) return false;
        spilled_ = true;
        if (!memory_.isEmpty() && file_.write(memory_.constData(), memory_.size()) != memory_.size())
            return false;
        memory_.clear();
        memory_.squeeze();
        fileWritten_ = size_;
        return true;
    }

    bool flushPending() const
    {
        if (pending_.isEmpty()) return true;
        if (!file_.seek(fileWritten_)) return false;
        const qint64 written = file_.write(pending_.constData(), pending_.size());
        if (written != pending_.size()) return false;
        fileWritten_ += written;
        pending_.clear();
        return true;
    }

    mutable std::mutex mutex_;
    QByteArray memory_;
    mutable QByteArray pending_;
    mutable QTemporaryFile file_;
    std::int64_t size_ = 0;
    mutable std::int64_t fileWritten_ = 0;
    bool spilled_ = false;
};

class ZpaqOutputSink {
public:
    virtual ~ZpaqOutputSink() {}
    virtual bool appendByte(quint8 value) = 0;
};

class ZpaqDiscardSink final : public ZpaqOutputSink {
public:
    bool appendByte(quint8) override { return true; }
};

quint32 readLe32(const char* p)
{
    const unsigned char* b = reinterpret_cast<const unsigned char*>(p);
    return quint32(b[0]) | (quint32(b[1]) << 8) | (quint32(b[2]) << 16) |
           (quint32(b[3]) << 24);
}

quint64 readLe64(const char* p)
{
    return quint64(readLe32(p)) | (quint64(readLe32(p + 4)) << 32);
}

quint32 readBe32(const char* p)
{
    const unsigned char* b = reinterpret_cast<const unsigned char*>(p);
    return (quint32(b[0]) << 24) | (quint32(b[1]) << 16) |
           (quint32(b[2]) << 8) | quint32(b[3]);
}

class Cursor {
public:
    explicit Cursor(fs::ByteStorePtr bytes)
        : bytes_(std::move(bytes)), size_(bytes_ ? bytes_->capacity() : -1), position_(0) {}
    explicit Cursor(const QByteArray& bytes)
        : memory_(&bytes), size_(bytes.size()), position_(0) {}

    std::int64_t position() const { return position_; }
    std::int64_t remaining() const { return size_ - position_; }
    bool seek(std::int64_t position)
    {
        if (position < 0 || position > size_) return false;
        position_ = position;
        return true;
    }
    bool startsWithAtCurrent(const QByteArray& prefix) const
    {
        if (remaining() < prefix.size()) return false;
        std::uint8_t bytes[64];
        if (prefix.size() > int(sizeof(bytes)) ||
            !readAt(position_, bytes, prefix.size())) return false;
        return std::memcmp(bytes, prefix.constData(), std::size_t(prefix.size())) == 0;
    }
    bool takeByte(quint8* value)
    {
        if (!value || remaining() < 1) return false;
        std::uint8_t byte = 0;
        if (!readAt(position_, &byte, 1)) return false;
        *value = byte;
        ++position_;
        return true;
    }
    bool takeLe16(quint16* value)
    {
        if (!value || remaining() < 2) return false;
        std::uint8_t p[2];
        if (!readAt(position_, p, sizeof(p))) return false;
        *value = quint16(p[0]) | (quint16(p[1]) << 8);
        position_ += 2;
        return true;
    }
    bool takeLe32(quint32* value)
    {
        if (!value || remaining() < 4) return false;
        std::uint8_t p[4];
        if (!readAt(position_, p, sizeof(p))) return false;
        *value = readLe32(reinterpret_cast<const char*>(p));
        position_ += 4;
        return true;
    }
    bool takeLe64(quint64* value)
    {
        if (!value || remaining() < 8) return false;
        std::uint8_t p[8];
        if (!readAt(position_, p, sizeof(p))) return false;
        *value = readLe64(reinterpret_cast<const char*>(p));
        position_ += 8;
        return true;
    }
    bool takeBe32(quint32* value)
    {
        if (!value || remaining() < 4) return false;
        std::uint8_t p[4];
        if (!readAt(position_, p, sizeof(p))) return false;
        *value = readBe32(reinterpret_cast<const char*>(p));
        position_ += 4;
        return true;
    }
    bool takeBytes(quint32 count, QByteArray* value)
    {
        if (!value || remaining() < 0 || quint64(count) > quint64(remaining()) ||
            count > quint32(std::numeric_limits<int>::max()))
            return false;
        value->resize(int(count));
        if (count && !readAt(position_, reinterpret_cast<std::uint8_t*>(value->data()), int(count)))
            return false;
        position_ += int(count);
        return true;
    }
    bool takeCString(QByteArray* value, quint32 limit)
    {
        if (!value) return false;
        value->clear();
        while (remaining() > 0 && quint64(value->size()) <= limit) {
            quint8 byte = 0;
            if (!takeByte(&byte)) return false;
            if (!byte) return true;
            value->append(char(byte));
        }
        return false;
    }
    fs::ByteStorePtr slice(std::int64_t start, std::int64_t length) const
    {
        if (start < 0 || length < 0 || start > size_ || length > size_ - start)
            return fs::ByteStorePtr();
        if (bytes_)
            return std::make_shared<fs::SubStore>(bytes_, start, length);
        if (memory_)
            return std::make_shared<fs::MemoryStore>(
                reinterpret_cast<const std::uint8_t*>(memory_->constData() + start),
                std::size_t(length));
        return fs::ByteStorePtr();
    }

private:
    bool readAt(std::int64_t pos, std::uint8_t* dst, int count) const
    {
        if (memory_) {
            if (pos < 0 || pos > size_ || count < 0 || count > size_ - pos) return false;
            if (count) std::memcpy(dst, memory_->constData() + pos, std::size_t(count));
            return true;
        }
        if (!bytes_ || pos < 0 || count < 0 || count > size_ - pos) return false;
        const std::int64_t cacheEnd = cacheStart_ + std::int64_t(cache_.size());
        if (count <= kReadCacheBytes && pos >= cacheStart_ &&
            pos <= cacheEnd && count <= cacheEnd - pos) {
            std::memcpy(dst, cache_.data() + std::size_t(pos - cacheStart_), std::size_t(count));
            return true;
        }
        if (count <= kReadCacheBytes) {
            const std::int64_t start = (pos / kReadCacheBytes) * kReadCacheBytes;
            const int length = int(std::min<std::int64_t>(kReadCacheBytes, size_ - start));
            cache_.resize(std::size_t(length));
            if (!bytes_->readExactlyChecked(start, cache_.data(), length)) {
                cache_.clear();
                cacheStart_ = -1;
                return false;
            }
            cacheStart_ = start;
            if (count <= length - int(pos - start)) {
                std::memcpy(dst, cache_.data() + std::size_t(pos - start), std::size_t(count));
                return true;
            }
        }
        return bytes_->readExactlyChecked(pos, dst, count);
    }

    static const std::int64_t kReadCacheBytes = 64 * 1024;
    fs::ByteStorePtr bytes_;
    const QByteArray* memory_ = nullptr;
    std::int64_t size_;
    std::int64_t position_;
    mutable std::vector<std::uint8_t> cache_;
    mutable std::int64_t cacheStart_ = -1;
};

const std::int64_t Cursor::kReadCacheBytes;

class ZpaqlMachine {
public:
    bool initialize(quint8 hbits, quint8 mbits, QString* error)
    {
        if (hbits > 26 || mbits > 26) {
            if (error) *error = QStringLiteral("ZPAQL memory exponent exceeds the implementation limit");
            return false;
        }
        const quint64 hBytes = (quint64(1) << hbits) * 4;
        const quint64 mBytes = quint64(1) << mbits;
        if (hBytes + mBytes > kMaximumMemoryBytes) {
            if (error) *error = QStringLiteral("ZPAQL memory request exceeds the implementation limit");
            return false;
        }
        h_.fill(0, int(quint64(1) << hbits));
        m_.fill(0, int(mBytes));
        std::fill(r_, r_ + 256, quint32(0));
        b_ = c_ = d_ = 0;
        flag_ = false;
        return true;
    }

    bool run(const QByteArray& program, quint32 input, ZpaqOutputSink* output,
             QString* error)
    {
        if (!output) return false;
        quint32 pc = 0;
        quint32 a = input;
        quint64 steps = 0;
        const QByteArray code = program + QByteArray(2, '\0');
        const quint64 stepLimit = kMaximumZpaqlInstructions;
        while (true) {
            if (pc >= quint32(code.size() - 2)) {
                if (error) *error = QStringLiteral("ZPAQL program counter %1 escaped its %2-byte program")
                    .arg(pc).arg(code.size() - 2);
                return false;
            }
            if (++steps > stepLimit) {
                if (error) *error = QStringLiteral("ZPAQL program exceeded %1 instructions at PC %2")
                    .arg(stepLimit).arg(pc);
                return false;
            }
            quint8 op = quint8(static_cast<unsigned char>(code.at(int(pc++))));
            quint8 immediate = 0;
            if (op == 255) {
                if (pc + 1 >= quint32(code.size())) {
                    if (error) *error = QStringLiteral("Truncated ZPAQL long jump");
                    return false;
                }
                const quint32 target = quint8(static_cast<unsigned char>(code.at(int(pc)))) |
                    (quint32(quint8(static_cast<unsigned char>(code.at(int(pc + 1))))) << 8);
                pc += 2;
                if (target >= quint32(code.size() - 2)) {
                    if (error) *error = QStringLiteral("ZPAQL long jump is out of bounds");
                    return false;
                }
                pc = target;
                continue;
            }
            const quint8 opcodeRow = op & 0xf8;
            const quint8 opcodeColumn = op & 7;
            const bool hasImmediate = opcodeColumn == 7;
            if (hasImmediate) {
                if (pc >= quint32(code.size() - 2)) {
                    if (error) *error = QStringLiteral("Truncated ZPAQL immediate operand");
                    return false;
                }
                immediate = quint8(static_cast<unsigned char>(code.at(int(pc++))));
            }
            if (op < 64) {
                const quint8 row = op & 0xf8;
                const quint8 col = op & 7;
                quint32* reg = row == 0 ? &a : row == 8 ? &b_ : row == 16 ? &c_ :
                    row == 24 ? &d_ : nullptr;
                if (row <= 24) {
                    if (row == 0 && col == 0) {
                        if (error) *error = QStringLiteral("ZPAQL ERROR opcode at %1").arg(pc - 1);
                        return false;
                    }
                    if (col == 0) { const quint32 t = a; a = *reg; *reg = t; }
                    else if (col == 1) *reg += 1;
                    else if (col == 2) *reg -= 1;
                    else if (col == 3) *reg = ~*reg;
                    else if (col == 4) *reg = 0;
                    else if (col == 7 && hasImmediate) *reg = r_[immediate];
                    else if (col <= 4) {}
                    else { if (error) *error = QStringLiteral("Invalid ZPAQL register opcode %1 at %2").arg(op).arg(pc - 1); return false; }
                    continue;
                }
                if (row == 32 || row == 40) {
                    quint8* m = byteMemory(row == 32 ? b_ : c_);
                    if (col == 0) {
                        const quint8 x = quint8(a);
                        a = (a & 0xffffff00U) | *m;
                        *m = x;
                    }
                    else if (col == 1) *m = quint8(*m + 1);
                    else if (col == 2) *m = quint8(*m - 1);
                    else if (col == 3) *m = quint8(~*m);
                    else if (col == 4) *m = 0;
                    else if (hasImmediate && col == 7) {
                        if ((row == 32 && flag_) || (row == 40 && !flag_))
                            pc = jump(pc, immediate);
                    } else { if (error) *error = QStringLiteral("Reserved ZPAQL opcode"); return false; }
                    continue;
                }
                if (row == 48) {
                    quint32* h = historyMemory(d_);
                    if (col == 0) { const quint32 t = a; a = *h; *h = t; }
                    else if (col == 1) *h += 1;
                    else if (col == 2) *h -= 1;
                    else if (col == 3) *h = ~*h;
                    else if (col == 4) *h = 0;
                    else if (col == 7 && hasImmediate) r_[immediate] = a;
                    else { if (error) *error = QStringLiteral("Reserved ZPAQL opcode"); return false; }
                    continue;
                }
                if (row == 56) {
                    if (op == 56) return true;
                    if (op == 57) {
                        if (!output->appendByte(quint8(a & 255))) {
                            if (error) *error = QStringLiteral("Unable to spool ZPAQ output");
                            return false;
                        }
                    }
                    else if (op == 59) a = (a + *byteMemory(b_) + 512U) * 773U;
                    else if (op == 60) *historyMemory(d_) = (*historyMemory(d_) + a + 512U) * 773U;
                    else if (op == 63 && hasImmediate) pc = jump(pc, immediate);
                    else { if (error) *error = QStringLiteral("Reserved ZPAQL opcode"); return false; }
                    continue;
                }
            }
            if (op >= 64 && op < 120) {
                const quint8 row = op & 0xf8;
                const quint8 col = op & 7;
                const quint8 target = quint8((row - 64) / 8);
                quint32* reg = target == 0 ? &a : target == 1 ? &b_ : target == 2 ? &c_ :
                    target == 3 ? &d_ : nullptr;
                if (target < 4) assign(*reg, col, immediate, a);
                else if (target == 4 || target == 5) {
                    quint8* dst = byteMemory(target == 4 ? b_ : c_);
                    *dst = quint8(value(col, immediate, a));
                } else if (target == 6) *historyMemory(d_) = value(col, immediate, a);
                else { if (error) *error = QStringLiteral("Reserved ZPAQL assignment opcode"); return false; }
                continue;
            }
            if (op >= 128 && op <= 247) {
                const quint8 operation = quint8((op - 128) / 8);
                const quint8 operand = op & 7;
                const quint32 y = value(operand, immediate, a);
                if (operation == 0) a += y;
                else if (operation == 1) a -= y;
                else if (operation == 2) a *= y;
                else if (operation == 3) a = y ? a / y : 0;
                else if (operation == 4) a = y ? a % y : 0;
                else if (operation == 5) a &= y;
                else if (operation == 6) a &= ~y;
                else if (operation == 7) a |= y;
                else if (operation == 8) a ^= y;
                else if (operation == 9) a <<= (y & 31);
                else if (operation == 10) a >>= (y & 31);
                else if (operation == 11) flag_ = a == y;
                else if (operation == 12) flag_ = a < y;
                else if (operation == 13) flag_ = a > y;
                else { if (error) *error = QStringLiteral("Reserved ZPAQL arithmetic opcode"); return false; }
                continue;
            }
            if (error) *error = QStringLiteral("Invalid ZPAQL opcode %1 at %2").arg(op).arg(pc - 1);
            return false;
        }
    }

    quint32 historyHash(int index) const
    {
        return h_.isEmpty() ? 0 : h_[index % h_.size()];
    }

private:
    static quint32 jump(quint32 pc, quint8 offset)
    {
        const qint32 signedOffset = offset < 128 ? qint32(offset) : qint32(offset) - 256;
        return quint32(qint64(pc) + signedOffset);
    }
    quint8* byteMemory(quint32 address)
    {
        return m_.isEmpty() ? &zeroByte_ : &m_[int(address % quint32(m_.size()))];
    }
    quint32* historyMemory(quint32 address)
    {
        return h_.isEmpty() ? &zeroWord_ : &h_[int(address % quint32(h_.size()))];
    }
    quint32 value(quint8 operand, quint8 immediate, quint32 accumulator) const
    {
        if (operand == 0) return accumulator;
        if (operand == 1) return b_;
        if (operand == 2) return c_;
        if (operand == 3) return d_;
        if (operand == 4) return m_.isEmpty() ? 0 : m_[int(b_ % quint32(m_.size()))];
        if (operand == 5) return m_.isEmpty() ? 0 : m_[int(c_ % quint32(m_.size()))];
        if (operand == 6) return h_.isEmpty() ? 0 : h_[int(d_ % quint32(h_.size()))];
        return immediate;
    }
    void assign(quint32& target, quint8 operand, quint8 immediate, quint32 accumulator)
    {
        target = value(operand, immediate, accumulator);
    }

    QVector<quint32> h_;
    QVector<quint8> m_;
    quint32 r_[256] = {};
    quint32 b_ = 0;
    quint32 c_ = 0;
    quint32 d_ = 0;
    bool flag_ = false;
    quint8 zeroByte_ = 0;
    quint32 zeroWord_ = 0;
};

class PostProcessor : public ZpaqOutputSink {
public:
    PostProcessor(quint8 ph, quint8 pm, std::shared_ptr<ZpaqOutputStore> output)
        : output_(std::move(output)), segmentStart_(output_ ? output_->capacity() : 0),
          segmentHash_(QCryptographicHash::Sha1)
    {
        initialized_ = machine_.initialize(ph, pm, &error_);
    }
    bool write(quint8 value)
    {
        if (!initialized_ || !error_.isEmpty()) return false;
        if (prefix_.isEmpty()) {
            if (value > 1) {
                error_ = QStringLiteral("Invalid ZPAQ postprocessor mode");
                return false;
            }
            mode_ = value;
            prefix_.append(char(value));
            return true;
        }
        if (mode_ == 0) {
            return appendByte(value);
        }
        if (prefix_.size() < 3) {
            prefix_.append(char(value));
            if (prefix_.size() == 3) {
                const unsigned char* p = reinterpret_cast<const unsigned char*>(prefix_.constData());
                const quint32 length = quint32(p[1]) | (quint32(p[2]) << 8);
                if (length > 65535U) {
                    error_ = QStringLiteral("ZPAQ postprocessor program exceeds its limit");
                    return false;
                }
                expectedProgramSize_ = int(length);
            }
            return true;
        }
        if (program_.size() < expectedProgramSize_) {
            program_.append(char(value));
            return true;
        }
        return machine_.run(program_, value, this, &error_);
    }
    bool finishSegment()
    {
        if (!initialized_ || !error_.isEmpty()) return false;
        if (mode_ == 1) {
            if (prefix_.size() != 3 || program_.size() != expectedProgramSize_) {
                error_ = QStringLiteral("Truncated ZPAQ postprocessor");
                return false;
            }
            if (!machine_.run(program_, std::numeric_limits<quint32>::max(),
                              this, &error_))
                return false;
        }
        return true;
    }
    bool finishBlock()
    {
        if (!initialized_ || !error_.isEmpty()) return false;
        if (mode_ == 1 && (prefix_.size() != 3 || program_.size() != expectedProgramSize_)) {
            error_ = QStringLiteral("Truncated ZPAQ postprocessor");
            return false;
        }
        return true;
    }
    bool appendByte(quint8 value) override
    {
        if (!output_) return false;
        const char byte = char(value);
        if (!output_->appendByte(value)) {
            error_ = QStringLiteral("Unable to spool ZPAQ output");
            return false;
        }
        segmentHash_.addData(&byte, 1);
        return true;
    }
    bool takeOutput(fs::ByteStorePtr* content, QByteArray* digest)
    {
        if (!output_ || !content || !digest) return false;
        const std::int64_t end = output_->capacity();
        if (end < segmentStart_) return false;
        *content = std::make_shared<fs::SubStore>(
            output_, segmentStart_, end - segmentStart_);
        *digest = segmentHash_.result();
        segmentHash_.reset();
        segmentStart_ = end;
        return true;
    }
    const QString& error() const { return error_; }

private:
    ZpaqlMachine machine_;
    QByteArray prefix_;
    QByteArray program_;
    std::shared_ptr<ZpaqOutputStore> output_;
    std::int64_t segmentStart_ = 0;
    QCryptographicHash segmentHash_;
    QString error_;
    int expectedProgramSize_ = 0;
    quint8 mode_ = 0;
    bool initialized_ = false;
};

struct ZpaqSegment {
    QByteArray name;
    QByteArray comment;
    QByteArray digest;
    fs::ByteStorePtr content;
};

struct ZpaqStreamFileVersion {
    quint64 version = 0;
    quint64 date = 0;
    std::vector<fs::ByteStorePtr> segments;
};

struct ZpaqBlock {
    QByteArray name;
    QByteArray comment;
    fs::ByteStorePtr payloadStore;
    quint64 payloadSize = 0;
    quint64 offset = 0;
    quint64 encodedSize = 0;
    quint8 hh = 0;
    quint8 hm = 0;
    quint8 ph = 0;
    quint8 pm = 0;
    quint8 level = 0;
    QVector<ZpaqComponentSpec> components;
    QByteArray hcomp;
};

bool takeSegmentOutput(PostProcessor* post, ZpaqSegment* segment, QString* error)
{
    QByteArray outputDigest;
    if (!post->takeOutput(&segment->content, &outputDigest)) {
        if (error) *error = QStringLiteral("Unable to finalize ZPAQ output segment");
        return false;
    }
    if (!segment->digest.isEmpty() && outputDigest != segment->digest) {
        if (error) *error = QStringLiteral("ZPAQ segment SHA-1 mismatch");
        return false;
    }
    return true;
}

bool validModelFreeEnd(Cursor cursor)
{
    quint8 end = 0;
    if (!cursor.takeByte(&end) || (end != 253 && end != 254)) return false;
    if (end == 253) {
        QByteArray digest;
        if (!cursor.takeBytes(20, &digest)) return false;
    }
    quint8 next = 0;
    if (!cursor.takeByte(&next)) return false;
    if (next == 1) {
        QByteArray name;
        QByteArray comment;
        quint8 reserved = 0;
        return cursor.takeCString(&name, kMaximumNameBytes) &&
            cursor.takeCString(&comment, kMaximumNameBytes) &&
            cursor.takeByte(&reserved) && reserved == 0;
    }
    if (next != 255) return false;
    if (cursor.remaining() == 0 || cursor.startsWithAtCurrent(QByteArrayLiteral("zPQ"))) return true;
    const QByteArray nextBlockPrefix = kLocatorTag + QByteArrayLiteral("zPQ");
    if (cursor.remaining() < nextBlockPrefix.size()) {
        QByteArray partial;
        if (cursor.takeBytes(quint32(cursor.remaining()), &partial) &&
            nextBlockPrefix.startsWith(partial)) return true;
    }
    Cursor locator = cursor;
    if (!locator.startsWithAtCurrent(kLocatorTag) ||
        !locator.seek(locator.position() + kLocatorTag.size())) return false;
    return locator.startsWithAtCurrent(QByteArrayLiteral("zPQ"));
}

struct ModelFreeFraming {
    std::int64_t chunkEnd = 0;
    bool zeroLengthTerminator = false;
};

bool validModelFreeChunks(Cursor cursor, bool bigEndian, ModelFreeFraming* framing)
{
    if (!framing) return false;
    bool haveEndCandidate = false;
    ModelFreeFraming endCandidate;
    quint64 decodedInput = 0;
    while (true) {
        const std::int64_t chunkStart = cursor.position();
        Cursor end = cursor;
        if (validModelFreeEnd(end)) {
            endCandidate.chunkEnd = chunkStart;
            endCandidate.zeroLengthTerminator = false;
            haveEndCandidate = true;
        }
        if (cursor.remaining() < 4) break;
        quint32 chunkSize = 0;
        const bool lengthRead = bigEndian ? cursor.takeBe32(&chunkSize)
                                          : cursor.takeLe32(&chunkSize);
        if (!lengthRead) break;
        if (!chunkSize) {
            if (validModelFreeEnd(cursor)) {
                framing->chunkEnd = chunkStart;
                framing->zeroLengthTerminator = true;
                return true;
            }
            break;
        }
        if (cursor.remaining() < 0 || quint64(chunkSize) > quint64(cursor.remaining()) ||
            decodedInput > std::numeric_limits<quint64>::max() - chunkSize ||
            !cursor.seek(cursor.position() + std::int64_t(chunkSize))) break;
        decodedInput += chunkSize;
    }
    if (!haveEndCandidate) return false;
    *framing = endCandidate;
    return true;
}

bool decodeModelFreeSegment(Cursor* cursor, PostProcessor* post,
                            ZpaqSegment* segment, QString* error)
{
    if (!cursor || !post || !segment) return false;
    ModelFreeFraming littleFraming;
    ModelFreeFraming bigFraming;
    const bool littleEndian = validModelFreeChunks(*cursor, false, &littleFraming);
    const bool bigEndian = !littleEndian &&
        validModelFreeChunks(*cursor, true, &bigFraming);
    if (!littleEndian && !bigEndian) {
        if (error) *error = QStringLiteral("Invalid ZPAQ model-free block lengths");
        return false;
    }
    const ModelFreeFraming framing = littleEndian ? littleFraming : bigFraming;
    quint64 decodedInput = 0;
    while (cursor->position() < framing.chunkEnd) {
        quint32 chunkSize = 0;
        const bool lengthRead = bigEndian ? cursor->takeBe32(&chunkSize)
                                          : cursor->takeLe32(&chunkSize);
        if (!lengthRead) {
            if (error) *error = QStringLiteral("Truncated ZPAQ model-free block length");
            return false;
        }
        if (chunkSize == 0 || cursor->position() > framing.chunkEnd ||
            std::int64_t(chunkSize) > framing.chunkEnd - cursor->position() ||
            cursor->remaining() < 0 || quint64(chunkSize) > quint64(cursor->remaining()) ||
            decodedInput > std::numeric_limits<quint64>::max() - chunkSize) {
            if (error) *error = QStringLiteral("Invalid or oversized ZPAQ model-free block");
            return false;
        }
        quint32 chunkRemaining = chunkSize;
        while (chunkRemaining) {
            const quint32 count = std::min<quint32>(chunkRemaining, 65536U);
            QByteArray bytes;
            if (!cursor->takeBytes(count, &bytes)) return false;
            for (int i = 0; i < bytes.size(); ++i) {
                if (!post->write(quint8(static_cast<unsigned char>(bytes.at(i))))) {
                    if (error) *error = post->error();
                    return false;
                }
            }
            chunkRemaining -= count;
        }
        decodedInput += chunkSize;
    }
    if (cursor->position() != framing.chunkEnd) {
        if (error) *error = QStringLiteral("Invalid ZPAQ model-free chunk boundary");
        return false;
    }
    if (framing.zeroLengthTerminator) {
        quint32 terminator = 0;
        const bool terminatorRead = bigEndian ? cursor->takeBe32(&terminator)
                                              : cursor->takeLe32(&terminator);
        if (!terminatorRead || terminator != 0) {
            if (error) *error = QStringLiteral("Invalid ZPAQ model-free terminator");
            return false;
        }
    }
    quint8 end = 0;
    if (!cursor->takeByte(&end) || (end != 253 && end != 254)) {
        if (error) *error = QStringLiteral("Invalid ZPAQ segment terminator");
        return false;
    }
    if (end == 253) {
        if (!cursor->takeBytes(20, &segment->digest)) {
            if (error) *error = QStringLiteral("Truncated ZPAQ segment SHA-1");
            return false;
        }
    }
    if (!post->finishSegment()) {
        if (error) *error = post->error();
        return false;
    }
    return takeSegmentOutput(post, segment, error);
}

bool takeArithmeticData(Cursor* cursor, fs::ByteStorePtr* encoded, QString* error)
{
    if (!cursor || !encoded) return false;
    const std::int64_t start = cursor->position();
    quint8 zeroRun = 0;
    bool terminatorFound = false;
    while (cursor->remaining() > 0) {
        quint8 value = 0;
        if (!cursor->takeByte(&value)) break;
        if (terminatorFound && value != 0) {
            cursor->seek(cursor->position() - 1);
            break;
        }
        if (value == 0) {
            if (zeroRun < 4 && ++zeroRun == 4) terminatorFound = true;
        } else {
            zeroRun = 0;
        }
    }
    if (!terminatorFound) {
        if (error) *error = QStringLiteral("Truncated ZPAQ entropy stream");
        return false;
    }
    *encoded = cursor->slice(start, cursor->position() - start);
    if (!*encoded || !(*encoded)->validate()) {
        if (error) *error = QStringLiteral("Unable to create ZPAQ entropy input view");
        return false;
    }
    return true;
}

struct ZpaqArithmeticState {
    quint32 low = 1;
    quint32 high = 0xffffffffU;
};

class ZpaqArithmeticDecoder {
public:
    ZpaqArithmeticDecoder(const fs::ByteStorePtr& data, const ZpaqArithmeticState& state)
        : cursor_(data), low_(state.low), high_(state.high), current_(0),
          valid_(true)
    {
        for (int i = 0; i < 4; ++i) {
            quint8 byte = 0;
            if (!nextByte(&byte)) { valid_ = false; break; }
            current_ = (current_ << 8) | byte;
        }
    }

    bool decodeBit(quint32 probability, quint8* bit)
    {
        if (!valid_ || !bit || probability > 65535) return false;
        const quint64 range = quint64(high_) - low_;
        const quint32 middle = low_ + quint32((range * probability) >> 16);
        if (current_ <= middle) {
            *bit = 1;
            high_ = middle;
        } else {
            *bit = 0;
            low_ = middle + 1;
        }
        while ((low_ >> 24) == (high_ >> 24)) {
            low_ <<= 8;
            if (low_ == 0) low_ = 1;
            high_ = (high_ << 8) | 255U;
            quint8 byte = 0;
            if (!nextByte(&byte)) return false;
            current_ = (current_ << 8) | byte;
        }
        return true;
    }

    std::int64_t bytesConsumed() const { return cursor_.position(); }
    void saveState(ZpaqArithmeticState* state) const
    {
        if (!state) return;
        state->low = low_;
        state->high = high_;
    }

private:
    bool nextByte(quint8* byte)
    {
        return cursor_.takeByte(byte);
    }

    Cursor cursor_;
    quint32 low_;
    quint32 high_;
    quint32 current_;
    bool valid_;
};

bool decodeModeledSegment(Cursor* cursor, ZpaqModel* model, ZpaqlMachine* hcomp,
                          const QByteArray& hcompProgram, PostProcessor* post,
                          ZpaqArithmeticState* coderState,
                          ZpaqSegment* segment,
                          QString* error)
{
    fs::ByteStorePtr encoded;
    if (!coderState || !takeArithmeticData(cursor, &encoded, error)) return false;
    ZpaqArithmeticDecoder decoder(encoded, *coderState);
    QVector<qint32> predictions(model->size(), 0);
    ZpaqDiscardSink ignoredOutput;
    QByteArray decodedPrefix;
    quint64 decodedInput = 0;
    while (true) {
        quint8 end = 0;
        const bool endDecoded = decoder.decodeBit(0, &end);
        if (!endDecoded) {
            if (error) *error = QStringLiteral("Invalid ZPAQ arithmetic stream at output byte %1, end marker %2, input %3/%4")
                    .arg(decodedInput).arg(QString::fromLatin1(decodedPrefix.toHex()))
                .arg(decoder.bytesConsumed()).arg(encoded->capacity());
            return false;
        }
        if (end) break;
        for (int i = 0; i < model->size(); ++i) {
            qint32 prediction = 0;
            if (!model->predict(i, hcomp->historyHash(i), 0, predictions, &prediction)) {
                if (error) *error = QStringLiteral("Invalid ZPAQ component state at byte %1, component %2, C8=0")
                    .arg(decodedInput).arg(i);
                return false;
            }
            predictions[i] = prediction;
        }
        quint32 c8 = 1;
        while (c8 < 256) {
            for (int i = 0; i < model->size(); ++i) {
                qint32 prediction = 0;
                if (!model->predict(i, hcomp->historyHash(i), c8, predictions, &prediction)) {
                    if (error) *error = QStringLiteral("Invalid ZPAQ component state at byte %1, component %2, C8=%3")
                        .arg(decodedInput).arg(i).arg(c8);
                    return false;
                }
                predictions[i] = prediction;
            }
            const quint32 p1 = ZpaqModel::squash(predictions.last());
            quint8 bit = 0;
            const quint32 probability = p1 * 2 + 1;
            const bool decoded = decoder.decodeBit(probability, &bit);
            if (!decoded) {
                if (error) *error = QStringLiteral("Invalid ZPAQ arithmetic stream at output byte %1, C8=%2, input %3/%4")
                    .arg(decodedInput).arg(c8).arg(decoder.bytesConsumed()).arg(encoded->capacity());
                return false;
            }
            for (int i = 0; i < model->size(); ++i) {
                if (!model->update(i, hcomp->historyHash(i), c8, predictions, bit)) {
                    if (error) *error = QStringLiteral("Invalid ZPAQ component update");
                    return false;
                }
            }
            c8 = c8 * 2 + bit;
        }
        const quint8 value = quint8(c8 - 256);
        if (!post->write(value)) {
            if (error) *error = post->error();
            return false;
        }
        if (!hcomp->run(hcompProgram, value, &ignoredOutput, error)) {
            return false;
        }
        if (decodedInput == std::numeric_limits<quint64>::max()) {
            if (error) *error = QStringLiteral("ZPAQ decoded segment size overflow");
            return false;
        }
        ++decodedInput;
        if (decodedPrefix.size() < 8) decodedPrefix.append(char(value));
    }
    quint8 end = 0;
    if (!cursor->takeByte(&end) || (end != 253 && end != 254)) {
        if (error) *error = QStringLiteral("Invalid ZPAQ segment terminator");
        return false;
    }
    if (end == 253 && !cursor->takeBytes(20, &segment->digest)) {
        if (error) *error = QStringLiteral("Truncated ZPAQ segment SHA-1");
        return false;
    }
    decoder.saveState(coderState);
    if (!post->finishSegment()) {
        if (error) *error = post->error();
        return false;
    }
    return takeSegmentOutput(post, segment, error);
}

bool parseBlockHeader(Cursor* cursor, ZpaqBlock* block, QString* error)
{
    quint8 level = 0;
    quint8 hprog = 0;
    quint16 headerSize = 0;
    if (!cursor->takeByte(&level) || !cursor->takeByte(&hprog) ||
        !cursor->takeLe16(&headerSize) || (level != 1 && level != 2) || hprog != 1 ||
        headerSize < 7 || cursor->remaining() < 0 ||
        quint64(headerSize) > quint64(cursor->remaining())) {
        if (error) *error = QStringLiteral("Invalid ZPAQ block header");
        return false;
    }
    QByteArray header;
    if (!cursor->takeBytes(headerSize, &header)) return false;
    block->level = level;
    block->hh = quint8(static_cast<unsigned char>(header.at(0)));
    block->hm = quint8(static_cast<unsigned char>(header.at(1)));
    block->ph = quint8(static_cast<unsigned char>(header.at(2)));
    block->pm = quint8(static_cast<unsigned char>(header.at(3)));
    const quint8 components = quint8(static_cast<unsigned char>(header.at(4)));
    int position = 5;
    for (quint16 i = 0; i < components; ++i) {
        if (position >= header.size()) {
            if (error) *error = QStringLiteral("Truncated ZPAQ component list");
            return false;
        }
        ZpaqComponentSpec component;
        component.type = quint8(static_cast<unsigned char>(header.at(position++)));
        quint8 argumentCount = 0;
        switch (component.type) {
        case 1: argumentCount = 1; break;
        case 2: argumentCount = 2; break;
        case 3: argumentCount = 1; break;
        case 4: argumentCount = 2; break;
        case 5: argumentCount = 3; break;
        case 6: argumentCount = 5; break;
        case 7: argumentCount = 5; break;
        case 8: argumentCount = 2; break;
        case 9: argumentCount = 4; break;
        default:
            if (error) *error = QStringLiteral("Unknown ZPAQ component type %1").arg(component.type);
            return false;
        }
        if (argumentCount > header.size() - position) {
            if (error) *error = QStringLiteral("Truncated ZPAQ component parameters");
            return false;
        }
        for (quint8 ai = 0; ai < argumentCount; ++ai)
            component.args.append(quint8(static_cast<unsigned char>(header.at(position++))));
        if (component.type == 9 &&
            component.args.at(2) > quint16(component.args.at(3)) * 4) {
            if (error) *error = QStringLiteral("Invalid ZPAQ SSE start/limit parameters");
            return false;
        }
        block->components.append(component);
    }
    if (level == 1 && components == 0) {
        if (error) *error = QStringLiteral("ZPAQ level 1 requires at least one model component");
        return false;
    }
    if (position >= header.size() || header.at(position++) != '\0') {
        if (error) *error = QStringLiteral("Invalid ZPAQ component-list terminator");
        return false;
    }
    if (position >= header.size() || header.at(header.size() - 1) != '\0') {
        if (error) *error = QStringLiteral("Invalid ZPAQ HCOMP program or header terminator");
        return false;
    }
    block->hcomp = header.mid(position, header.size() - position - 1);
    return true;
}

QString decodedName(const QByteArray& value)
{
    const QString name = QString::fromUtf8(value.constData(), value.size());
    return name.toUtf8() == value ? name : QString::fromLatin1(value);
}

QString normalizedName(const QByteArray& value)
{
    QString name = decodedName(value);
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (name.size() >= 3 && name.at(1) == QLatin1Char(':') &&
        name.at(2) == QLatin1Char('/'))
        name.remove(0, 3);
    while (name.startsWith(QLatin1Char('/'))) name.remove(0, 1);
    return name;
}

quint64 streamingFileDate(const QByteArray& comment)
{
    const int separator = comment.indexOf(' ');
    if (separator < 0) return 0;
    const QString text = QString::fromLatin1(comment.mid(separator + 1).trimmed());
    const QDateTime date = QDateTime::fromString(text, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (!date.isValid()) return 0;
    bool ok = false;
    const quint64 value = date.toString(QStringLiteral("yyyyMMddHHmmss")).toULongLong(&ok);
    return ok ? value : 0;
}

bool isJournalSegment(const QByteArray& name, const QByteArray& comment)
{
    if (name.size() != 28 || !name.startsWith("jDC") || comment.size() < 4 ||
        !comment.endsWith(QByteArrayLiteral(" jDC\x01")) ||
        comment.at(0) < '0' || comment.at(0) > '9')
        return false;
    if (name.at(17) != 'c' && name.at(17) != 'd' &&
        name.at(17) != 'h' && name.at(17) != 'i')
        return false;
    for (int i = 3; i < name.size(); ++i) {
        if (i != 17 && (name.at(i) < '0' || name.at(i) > '9')) return false;
    }
    return true;
}

bool isSafeName(const QString& name)
{
    if (name.isEmpty() || (name.size() >= 2 && name.at(1) == QLatin1Char(':')))
        return false;
    const QStringList parts = name.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts)
        if (part == QStringLiteral("..")) return false;
    return !parts.isEmpty();
}

bool addResource(QVector<ResourceEntry>* resources, const QString& name,
                 const QByteArray& data, const QString& type);
bool addResource(QVector<ResourceEntry>* resources, const QString& name,
                 const fs::ByteStorePtr& content, const QString& type);

bool readStoreLe32(const fs::ByteStorePtr& store, quint64 offset, quint32* value)
{
    if (!store || !value) return false;
    const std::int64_t capacity = store->capacity();
    if (capacity < 0 || offset > quint64(capacity) ||
        quint64(capacity) - offset < 4 || offset > quint64(std::numeric_limits<std::int64_t>::max() - 4))
        return false;
    std::uint8_t bytes[4];
    if (!store->readExactlyChecked(std::int64_t(offset), bytes, 4)) return false;
    *value = quint32(bytes[0]) | (quint32(bytes[1]) << 8) |
             (quint32(bytes[2]) << 16) | (quint32(bytes[3]) << 24);
    return true;
}

QByteArray hashStoreSha1(const fs::ByteStorePtr& store)
{
    if (!store || store->capacity() < 0 || !store->validate()) return QByteArray();
    QCryptographicHash hash(QCryptographicHash::Sha1);
    std::uint8_t buffer[65536];
    std::int64_t offset = 0;
    while (offset < store->capacity()) {
        const int count = int(std::min<std::int64_t>(
            store->capacity() - offset, sizeof(buffer)));
        if (!store->readExactlyChecked(offset, buffer, count)) return QByteArray();
        hash.addData(reinterpret_cast<const char*>(buffer), count);
        offset += count;
    }
    return hash.result();
}

bool parseJournal(const QVector<ZpaqBlock>& blocks,
                  QVector<ResourceEntry>* resources, QString* error)
{
    struct FileVersion {
        quint64 date = 0;
        QVector<quint32> fragments;
        bool deleted = false;
    };
    QMap<quint32, fs::ByteStorePtr> fragments;
    QMap<quint32, QByteArray> hashes;
    QMap<quint32, quint32> fragmentSizes;
    QMap<QString, FileVersion> latest;
    QMap<QString, QVector<FileVersion> > history;
    QMap<QString, quint64> cSizes;
    QMap<QString, quint64> dSizes;
    QMap<QString, QMap<quint32, quint64> > dBlockSizes;
    QMap<QString, QMap<quint32, quint32> > dBlockCounts;
    QMap<QString, QMap<quint32, quint64> > dBlockPayloadSizes;
    QMap<QString, QMap<quint32, fs::ByteStorePtr> > dBlockPayloadStores;
    QSet<QString> iBlocks;
    QByteArray previousName;

    for (int bi = 0; bi < blocks.size(); ++bi) {
        const ZpaqBlock& block = blocks.at(bi);
        const QByteArray& name = block.name;
        const quint64 payloadSize = block.payloadSize;
        if (name.size() != 28 || !name.startsWith("jDC") ||
            (name.at(17) != 'c' && name.at(17) != 'd' &&
             name.at(17) != 'h' && name.at(17) != 'i')) {
            if (error) *error = QStringLiteral("Invalid ZPAQ journal block name");
            return false;
        }
        for (int i = 3; i < name.size(); ++i) {
            if (i != 17 && (name.at(i) < '0' || name.at(i) > '9')) {
                if (error) *error = QStringLiteral("Invalid ZPAQ journal block name");
                return false;
            }
        }
        if (!previousName.isEmpty() && name <= previousName) {
            if (error) *error = QStringLiteral("ZPAQ journal blocks are not in increasing order");
            return false;
        }
        previousName = name;
        const QString timestamp = QString::fromLatin1(name.mid(3, 14));
        const QDateTime date = QDateTime::fromString(timestamp, QStringLiteral("yyyyMMddHHmmss"));
        if (!date.isValid() || date.toString(QStringLiteral("yyyyMMddHHmmss")) != timestamp) {
            if (error) *error = QStringLiteral("Invalid ZPAQ journal timestamp");
            return false;
        }
        const QString txn = timestamp;
        bool sequenceOk = false;
        const quint32 sequence = name.mid(18, 10).toUInt(&sequenceOk);
        if (!sequenceOk || sequence == 0) {
            if (error) *error = QStringLiteral("Invalid ZPAQ journal sequence number");
            return false;
        }
        if (block.comment != QByteArray::number(payloadSize) + QByteArrayLiteral(" jDC\x01")) {
            if (error) *error = QStringLiteral("ZPAQ journal block size comment mismatch");
            return false;
        }
        Cursor data(block.payloadStore);
        if (name.at(17) == 'c') {
            quint64 size = 0;
            if (!data.takeLe64(&size) || data.remaining() || cSizes.contains(txn)) {
                if (error) *error = QStringLiteral("Invalid ZPAQ journal C block");
                return false;
            }
            if (size & (quint64(1) << 63)) break;
            cSizes.insert(txn, size);
        } else if (name.at(17) == 'd') {
            quint32 count = 0;
            if (!block.payloadStore || payloadSize < 8 ||
                !readStoreLe32(block.payloadStore, payloadSize - 4, &count) ||
                count > kMaximumEntries || quint64(count) * 4 + 8 > payloadSize) {
                if (error) *error = QStringLiteral("Invalid ZPAQ journal D block trailer");
                return false;
            }
            quint32 id = 0;
            if (!readStoreLe32(block.payloadStore, payloadSize - 8, &id) ||
                (id != 0 && id != sequence)) {
                if (error) *error = QStringLiteral("Invalid ZPAQ D block fragment ID");
                return false;
            }
            if (!count) {
                dBlockSizes[txn].insert(sequence, block.encodedSize);
                dBlockCounts[txn].insert(sequence, 0);
                dBlockPayloadSizes[txn].insert(sequence, payloadSize - 8);
                dBlockPayloadStores[txn].insert(sequence, block.payloadStore);
                dSizes[txn] += block.encodedSize;
                continue;
            }
            quint64 sizesOffset = payloadSize - 4 - quint64(count) * 4;
            sizesOffset -= 4;
            const quint64 contentEnd = sizesOffset;
            quint64 total = 0;
            QVector<quint32> sizes;
            for (quint32 i = 0; i < count; ++i) {
                quint32 size = 0;
                if (!readStoreLe32(block.payloadStore, sizesOffset + quint64(i) * 4, &size) ||
                    !size || size > 0x7fffffffU || size > contentEnd - total) {
                    if (error) *error = QStringLiteral("Invalid ZPAQ D block fragment size");
                    return false;
                }
                total += size;
                sizes.append(size);
            }
            if (total != quint64(contentEnd)) {
                if (error) *error = QStringLiteral("ZPAQ D block sizes do not cover fragment data");
                return false;
            }
            quint64 offset = 0;
            for (quint32 i = 0; i < count; ++i) {
                const quint64 id64 = quint64(sequence) + i;
                if (id64 > std::numeric_limits<quint32>::max() || fragments.contains(quint32(id64))) {
                    if (error) *error = QStringLiteral("Duplicate or overflowing ZPAQ fragment ID");
                    return false;
                }
                const quint32 id = quint32(id64);
                const fs::ByteStorePtr fragment = std::make_shared<fs::SubStore>(
                    block.payloadStore, std::int64_t(offset),
                    std::int64_t(sizes.at(int(i))));
                fragments.insert(id, fragment);
                offset += sizes.at(int(i));
            }
            dBlockSizes[txn].insert(sequence, block.encodedSize);
            dBlockCounts[txn].insert(sequence, count);
            dBlockPayloadStores[txn].insert(sequence, block.payloadStore);
            dSizes[txn] += block.encodedSize;
        } else if (name.at(17) == 'h') {
            quint32 encodedSize = 0;
            if (!data.takeLe32(&encodedSize) || data.remaining() == 0 || data.remaining() % 24) {
                if (error) *error = QStringLiteral("Invalid ZPAQ journal H block");
                return false;
            }
            const quint32 count = quint32(data.remaining() / 24);
            const quint64 dataBlockSize = dBlockSizes.value(txn).value(
                sequence, std::numeric_limits<quint64>::max());
            const quint32 dataBlockCount = dBlockCounts.value(txn).value(
                sequence, std::numeric_limits<quint32>::max());
            const bool fragile = dataBlockCount == 0;
            if (dataBlockSize != encodedSize ||
                (!fragile && dataBlockCount != count) || (fragile &&
                (!dBlockPayloadSizes.contains(txn) ||
                 !dBlockPayloadSizes.value(txn).contains(sequence) ||
                 !dBlockPayloadStores.value(txn).contains(sequence)))) {
                if (error) *error = QStringLiteral("ZPAQ H block does not match its D block");
                return false;
            }
            quint64 fragmentOffset = 0;
            const quint64 dataBlockPayloadSize = dBlockPayloadSizes.value(txn).value(sequence);
            const fs::ByteStorePtr dataBlockPayload = dBlockPayloadStores.value(txn).value(sequence);
            for (quint32 i = 0; i < count; ++i) {
                QByteArray digest;
                quint32 size = 0;
                if (!data.takeBytes(20, &digest) || !data.takeLe32(&size) || size == 0) {
                    if (error) *error = QStringLiteral("Invalid ZPAQ H block fragment record");
                    return false;
                }
                const quint64 id64 = quint64(sequence) + i;
                if (id64 > std::numeric_limits<quint32>::max() || hashes.contains(quint32(id64))) {
                    if (error) *error = QStringLiteral("Duplicate or overflowing ZPAQ hash ID");
                    return false;
                }
                const quint32 id = quint32(id64);
                if (fragmentSizes.contains(id)) {
                    if (error) *error = QStringLiteral("Duplicate ZPAQ fragment size");
                    return false;
                }
                if (fragile) {
                    if (quint64(size) > dataBlockPayloadSize - fragmentOffset) {
                        if (error) *error = QStringLiteral("ZPAQ fragile D block fragment sizes exceed its data");
                        return false;
                    }
                    fragments.insert(id, std::make_shared<fs::SubStore>(
                        dataBlockPayload, std::int64_t(fragmentOffset),
                        std::int64_t(size)));
                    fragmentOffset += size;
                }
                hashes.insert(id, digest);
                fragmentSizes.insert(id, size);
                if (!fragments.contains(id)) {
                    if (error) *error = QStringLiteral("ZPAQ H block has no matching D fragment");
                    return false;
                }
                const fs::ByteStorePtr fragment = fragments.value(id);
                if (!fragment || quint64(fragment->capacity()) != size ||
                    hashStoreSha1(fragment) != digest) {
                    if (error) *error = QStringLiteral("ZPAQ fragment hash or size mismatch");
                    return false;
                }
            }
            if (fragile && fragmentOffset != dataBlockPayloadSize) {
                if (error) *error = QStringLiteral("ZPAQ fragile D block sizes do not cover its data");
                return false;
            }
        } else {
            if (!cSizes.contains(txn)) {
                if (error) *error = QStringLiteral("ZPAQ I block has no C block");
                return false;
            }
            if (dSizes.value(txn) != cSizes.value(txn)) {
                if (error) *error = QStringLiteral("ZPAQ C block size does not match D blocks");
                return false;
            }
            while (data.remaining()) {
                quint64 fileDate = 0;
                QByteArray pathBytes;
                if (!data.takeLe64(&fileDate) || !data.takeCString(&pathBytes, kMaximumNameBytes) ||
                    pathBytes.isEmpty()) {
                    if (error) *error = QStringLiteral("Invalid ZPAQ I block record");
                    return false;
                }
                const QString path = normalizedName(pathBytes);
                if (!isSafeName(path)) {
                    if (error) *error = QStringLiteral("Unsafe ZPAQ journal path");
                    return false;
                }
                FileVersion version;
                version.date = fileDate;
                version.deleted = fileDate == 0;
                if (!version.deleted) {
                    quint32 attrSize = 0;
                    quint32 fragmentCount = 0;
                    QByteArray attributes;
                    if (!data.takeLe32(&attrSize) || attrSize > 65535U ||
                        !data.takeBytes(attrSize, &attributes) || !data.takeLe32(&fragmentCount) ||
                        fragmentCount > kMaximumEntries || quint64(fragmentCount) * 4 > quint64(data.remaining())) {
                        if (error) *error = QStringLiteral("Invalid ZPAQ I block file metadata");
                        return false;
                    }
                    for (quint32 i = 0; i < fragmentCount; ++i) {
                        quint32 id = 0;
                        if (!data.takeLe32(&id) || !fragments.contains(id) || !hashes.contains(id)) {
                            if (error) *error = QStringLiteral("ZPAQ file references a missing fragment");
                            return false;
                        }
                        version.fragments.append(id);
                    }
                }
                if (latest.contains(path)) history[path].append(latest.value(path));
                latest.insert(path, version);
            }
            iBlocks.insert(txn);
        }
    }

    if (cSizes.size() != iBlocks.size()) {
        if (error) *error = QStringLiteral("Incomplete ZPAQ journal transaction");
        return false;
    }
    for (QMap<QString, FileVersion>::const_iterator it = latest.constBegin();
         it != latest.constEnd(); ++it) {
        QVector<FileVersion> versions = history.value(it.key());
        versions.append(it.value());
        QMap<quint64, int> historicalDateCounts;
        QMap<quint64, int> historicalDateOrdinals;
        for (int vi = 0; vi + 1 < versions.size(); ++vi)
            if (!versions.at(vi).deleted) ++historicalDateCounts[versions.at(vi).date];
        for (int vi = 0; vi < versions.size(); ++vi) {
            const FileVersion& version = versions.at(vi);
            if (version.deleted) continue;
            std::vector<fs::ByteStorePtr> pieces;
            quint64 contentsSize = 0;
            pieces.reserve(std::size_t(version.fragments.size()));
            for (int fi = 0; fi < version.fragments.size(); ++fi) {
                const fs::ByteStorePtr fragment = fragments.value(version.fragments.at(fi));
                if (!fragment || fragment->capacity() < 0 ||
                    quint64(fragment->capacity()) > quint64(std::numeric_limits<std::int64_t>::max()) - contentsSize) {
                    if (error) *error = QStringLiteral("Invalid or oversized ZPAQ file fragments");
                    return false;
                }
                contentsSize += quint64(fragment->capacity());
                pieces.push_back(fragment);
            }
            QString resourceName = it.key();
            if (vi + 1 != versions.size()) {
                const int ordinal = ++historicalDateOrdinals[version.date];
                resourceName += historicalDateCounts.value(version.date) > 1
                    ? QStringLiteral(" [version %1 #%2]").arg(version.date).arg(ordinal)
                    : QStringLiteral(" [version %1]").arg(version.date);
            }
            const fs::ByteStorePtr contents = std::make_shared<fs::ConcatStore>(std::move(pieces));
            if (contents->capacity() < 0 || quint64(contents->capacity()) != contentsSize ||
                !addResource(resources, resourceName, contents, QStringLiteral("ZPAQ_FILE"))) {
                if (error) *error = QStringLiteral("Invalid ZPAQ journal file entry");
                return false;
            }
        }
    }
    return true;
}

bool addResource(QVector<ResourceEntry>* resources, const QString& name,
                 const QByteArray& data, const QString& type)
{
    if (!resources || name.isEmpty()) return false;
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = ModuleFormat::ZPAQ;
    entry.isEmbeddedFile = true;
    entry.data = data;
    entry.dataSize = quint64(data.size());
    resources->append(std::move(entry));
    return true;
}

bool addResource(QVector<ResourceEntry>* resources, const QString& name,
                 const fs::ByteStorePtr& content, const QString& type)
{
    if (!resources || name.isEmpty() || !content || content->capacity() < 0) return false;
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = ModuleFormat::ZPAQ;
    entry.isEmbeddedFile = true;
    entry.dataSize = quint64(content->capacity());
    entry.content = content;
    resources->append(std::move(entry));
    return true;
}

bool findNextBlock(const fs::ByteStorePtr& bytes, std::int64_t from,
                   std::int64_t* blockStart, std::int64_t* payloadStart)
{
    if (!bytes || !blockStart || !payloadStart || from < 0 || from > bytes->capacity())
        return false;
    Cursor cursor(bytes);
    if (!cursor.seek(from)) return false;
    if (cursor.startsWithAtCurrent(QByteArrayLiteral("zPQ"))) {
        *blockStart = from;
        *payloadStart = from;
        return true;
    }
    const std::int64_t size = bytes->capacity();
    const int chunkSize = 64 * 1024;
    for (std::int64_t base = from; base < size;) {
        const std::int64_t available = size - base;
        const int count = int(std::min<std::int64_t>(available, chunkSize + kLocatorTag.size() + 2));
        QByteArray window;
        if (!cursor.seek(base) || !cursor.takeBytes(quint32(count), &window)) return false;
        int locator = window.indexOf(kLocatorTag);
        while (locator >= 0) {
            const std::int64_t signature = base + locator + kLocatorTag.size();
            if (signature + 3 <= size && cursor.seek(signature) &&
                cursor.startsWithAtCurrent(QByteArrayLiteral("zPQ"))) {
                *blockStart = base + locator;
                *payloadStart = signature;
                return true;
            }
            locator = window.indexOf(kLocatorTag, locator + 1);
        }
        base += std::min<std::int64_t>(chunkSize, available);
    }
    return false;
}

bool parseArchive(const fs::ByteStorePtr& bytes, const QString& sourceName,
                  QVector<ResourceEntry>* resources, QString* error)
{
    if (!bytes || bytes->capacity() < 0) return false;
    Cursor cursor(bytes);
    QMap<QString, QVector<ZpaqStreamFileVersion> > streamingFiles;
    quint64 streamingVersion = 0;
    QString previousStreamName;
    QVector<ZpaqBlock> blocks;
    quint32 blockCount = 0;
    const std::shared_ptr<ZpaqOutputStore> outputStore =
        std::make_shared<ZpaqOutputStore>();

    while (cursor.remaining() > 0) {
        std::int64_t blockStart = 0;
        std::int64_t payloadStart = 0;
        if (!findNextBlock(bytes, cursor.position(), &blockStart, &payloadStart)) {
            if (blockCount == 0) {
                if (error) *error = QStringLiteral("ZPAQ block locator not found");
                return false;
            }
            break;
        }
        cursor.seek(payloadStart + 3);
        ZpaqBlock block;
        if (!parseBlockHeader(&cursor, &block, error)) return false;
        block.offset = quint64(payloadStart);
        ZpaqModel model;
        ZpaqlMachine hcomp;
        ZpaqArithmeticState coderState;
        if (!block.components.isEmpty() &&
            (!model.initialize(block.components, error) || !hcomp.initialize(block.hh, block.hm, error)))
            return false;
        PostProcessor post(block.ph, block.pm, outputStore);

        bool blockEnded = false;
        while (!blockEnded) {
            quint8 marker = 0;
            if (!cursor.takeByte(&marker)) {
                if (error) *error = QStringLiteral("Truncated ZPAQ block");
                return false;
            }
            if (marker == 255) {
                blockEnded = true;
                continue;
            }
            if (marker != 1) {
                if (error) *error = QStringLiteral("Invalid ZPAQ segment marker");
                return false;
            }
            ZpaqSegment segment;
            quint8 reserved = 0;
            if (!cursor.takeCString(&segment.name, kMaximumNameBytes) ||
                !cursor.takeCString(&segment.comment, kMaximumNameBytes) ||
                !cursor.takeByte(&reserved) || reserved != 0) {
                if (error) *error = QStringLiteral("Invalid ZPAQ segment header");
                return false;
            }
            if (block.components.isEmpty()) {
                if (!decodeModelFreeSegment(&cursor, &post, &segment, error)) {
                    if (error) *error = QStringLiteral("ZPAQ block %1 at offset %2 segment '%3': %4")
                        .arg(blockCount).arg(blockStart).arg(segment.name, *error);
                    return false;
                }
            } else if (!decodeModeledSegment(&cursor, &model, &hcomp, block.hcomp,
                                              &post, &coderState,
                                              &segment, error)) {
                if (error) *error = QStringLiteral("ZPAQ block %1 at offset %2 segment '%3': %4")
                    .arg(blockCount).arg(blockStart).arg(segment.name, *error);
                return false;
            }

            if (isJournalSegment(segment.name, segment.comment)) {
                block.name = segment.name;
                block.comment = segment.comment;
                if (!segment.content || segment.content->capacity() < 0) {
                    if (error) *error = QStringLiteral("Missing ZPAQ journal block content");
                    return false;
                }
                block.payloadSize = quint64(segment.content->capacity());
                block.payloadStore = segment.content;
            } else {
                const QString filename = segment.name.isEmpty()
                    ? previousStreamName : normalizedName(segment.name);
                if (!filename.isEmpty()) {
                    if (!isSafeName(filename)) {
                        if (error) *error = QStringLiteral("Unsafe ZPAQ streaming path");
                        return false;
                    }
                    previousStreamName = filename;
                    if (!segment.content) {
                        if (error) *error = QStringLiteral("Missing ZPAQ streaming content store");
                        return false;
                    }
                    QVector<ZpaqStreamFileVersion>& versions = streamingFiles[filename];
                    if (!segment.name.isEmpty()) {
                        if (!streamingVersion) streamingVersion = 1;
                        if (!versions.isEmpty() && versions.constLast().version >= streamingVersion)
                            streamingVersion = versions.constLast().version + 1;
                        ZpaqStreamFileVersion version;
                        version.version = streamingVersion;
                        version.date = streamingFileDate(segment.comment);
                        versions.append(version);
                    } else if (versions.isEmpty()) {
                        if (error) *error = QStringLiteral("ZPAQ continuation segment has no named file");
                        return false;
                    }
                    versions.last().segments.push_back(segment.content);
                } else if (segment.content && segment.content->capacity() != 0) {
                    if (error) *error = QStringLiteral("ZPAQ segment has data but no filename");
                    return false;
                }
            }
        }
        if (!post.finishBlock()) {
            if (error) *error = post.error();
            return false;
        }
        block.encodedSize = quint64(cursor.position()) - quint64(blockStart);
        if (block.name.size() == 28 && block.name.startsWith("jDC") &&
            block.name.at(17) == 'c' &&
            block.comment == QByteArray::number(block.payloadSize) + QByteArrayLiteral(" jDC\x01")) {
            Cursor transaction(block.payloadStore);
            quint64 transactionSize = 0;
            if (transaction.takeLe64(&transactionSize) && !transaction.remaining() &&
                (transactionSize & (quint64(1) << 63))) break;
        }
        if (!block.name.isEmpty()) blocks.append(block);
        if (++blockCount > kMaximumBlocks) {
            if (error) *error = QStringLiteral("ZPAQ archive contains too many blocks");
            return false;
        }
        if (cursor.position() <= blockStart) {
            if (error) *error = QStringLiteral("ZPAQ parser made no forward progress");
            return false;
        }
    }

    for (QMap<QString, QVector<ZpaqStreamFileVersion> >::const_iterator it = streamingFiles.constBegin();
         it != streamingFiles.constEnd(); ++it) {
        const QVector<ZpaqStreamFileVersion>& versions = it.value();
        QMap<quint64, int> historicalDateCounts;
        QMap<quint64, int> historicalDateOrdinals;
        for (int vi = 0; vi + 1 < versions.size(); ++vi)
            if (versions.at(vi).date) ++historicalDateCounts[versions.at(vi).date];
        for (int vi = 0; vi < versions.size(); ++vi) {
            const ZpaqStreamFileVersion& version = versions.at(vi);
            QString resourceName = it.key();
            if (vi + 1 != versions.size()) {
                if (!version.date) {
                    resourceName += QStringLiteral(" [version %1]").arg(version.version);
                } else {
                    const int ordinal = ++historicalDateOrdinals[version.date];
                    resourceName += historicalDateCounts.value(version.date) > 1
                        ? QStringLiteral(" [version %1 #%2]").arg(version.date).arg(ordinal)
                        : QStringLiteral(" [version %1]").arg(version.date);
                }
            }
            const fs::ByteStorePtr content =
                std::make_shared<fs::ConcatStore>(version.segments);
            if (!addResource(resources, resourceName, content, QStringLiteral("ZPAQ_FILE"))) {
                if (error) *error = QStringLiteral("Invalid ZPAQ streaming file entry");
                return false;
            }
        }
    }
    if (!blocks.isEmpty() && !parseJournal(blocks, resources, error)) return false;
    if (resources->isEmpty() && blocks.isEmpty()) {
        if (error) *error = QStringLiteral("ZPAQ archive contains no readable files");
        return false;
    }
    Q_UNUSED(sourceName);
    return true;
}

} // namespace

ModulePtr ZpaqModule::open(const QString& path, const QString& password)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path, password);
}

ModulePtr ZpaqModule::open(const QByteArray& data, const QString& name,
                           const QString& password)
{
    const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, name, password);
}

ModulePtr ZpaqModule::open(const fs::ByteStorePtr& data, const QString& name,
                           const QString& password)
{
    std::unique_ptr<ZpaqModule> module(new ZpaqModule());
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::ZPAQ;
    if (!data || !data->validate() || data->capacity() < 0) {
        module->info_.error = QStringLiteral("Invalid ZPAQ input source");
        return ModulePtr(module.release());
    }
    fs::ByteStorePtr archive = data;
    if (!hasHeader(data)) {
        if (password.isEmpty()) {
            module->info_.openError = ModuleOpenError::PasswordRequired;
            module->info_.error = QStringLiteral("A password is required for this encrypted ZPAQ archive");
            return ModulePtr(module.release());
        }
        fs::ByteStorePtr decrypted;
        if (!zpaq::decryptArchive(data, password.toUtf8(), &decrypted)) {
            module->info_.openError = ModuleOpenError::PasswordInvalidOrCorrupt;
            module->info_.error = QStringLiteral("Unable to decrypt or parse the encrypted ZPAQ archive");
            return ModulePtr(module.release());
        }
        if (!hasHeader(decrypted)) {
            module->info_.openError = ModuleOpenError::PasswordInvalidOrCorrupt;
            module->info_.error = QStringLiteral("Unable to decrypt or parse the encrypted ZPAQ archive");
            return ModulePtr(module.release());
        }
        archive = decrypted;
    }
    if (!parseArchive(archive, name, &module->resources_, &module->info_.error)) {
        module->resources_.clear();
    } else
        module->info_.description = QStringLiteral("ZPAQ archive (%1 entries)")
            .arg(module->resources_.size());
    return ModulePtr(module.release());
}

ModulePtr ZpaqModule::openParts(
    const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
    const QString& password)
{
    if (parts.empty() || !parts[0].first) return ModulePtr();
    std::int64_t totalSize = 0;
    std::vector<fs::ByteStorePtr> stores;
    stores.reserve(parts.size());
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::int64_t size = parts[i].first ? parts[i].first->capacity() : -1;
        if (size <= 0 || !parts[i].first->validate() ||
            size > std::numeric_limits<std::int64_t>::max() - totalSize)
            return ModulePtr();
        totalSize += size;
        stores.push_back(parts[i].first);
    }
    const fs::ByteStorePtr source = std::make_shared<fs::ConcatStore>(std::move(stores));
    if (source->capacity() != totalSize) return ModulePtr();
    return open(source, parts[0].second, password);
}

bool ZpaqModule::hasHeader(const fs::ByteStorePtr& source)
{
    if (!source || source->capacity() < 7 || !source->validate()) return false;
    std::int64_t blockStart = 0;
    std::int64_t payloadStart = 0;
    if (!findNextBlock(source, 0, &blockStart, &payloadStart)) return false;
    Cursor cursor(source);
    if (!cursor.seek(payloadStart)) return false;
    quint8 signature[5];
    for (int i = 0; i < 5; ++i)
        if (!cursor.takeByte(&signature[i])) return false;
    return signature[0] == 'z' && signature[1] == 'P' && signature[2] == 'Q' &&
           (signature[3] == 1 || signature[3] == 2) && signature[4] == 1;
}

bool ZpaqModule::hasHeader(const QByteArray& prefix, qint64 sourceSize)
{
    if (sourceSize >= 0 && sourceSize < 7) return false;
    if (prefix.size() >= 7 && prefix.startsWith("zPQ"))
        return (uchar(prefix[3]) == 1 || uchar(prefix[3]) == 2) && uchar(prefix[4]) == 1;
    int locator = prefix.indexOf(kLocatorTag);
    while (locator >= 0) {
        const int signature = locator + kLocatorTag.size();
        if (signature + 5 <= prefix.size() &&
            prefix.mid(signature, 3) == QByteArrayLiteral("zPQ") &&
            (uchar(prefix.at(signature + 3)) == 1 || uchar(prefix.at(signature + 3)) == 2) &&
            uchar(prefix.at(signature + 4)) == 1)
            return true;
        locator = prefix.indexOf(kLocatorTag, locator + 1);
    }
    return false;
}

} // namespace peare
