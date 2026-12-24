#include "DmsModule.h"
#include "Compat.h"

#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <algorithm>
#include <array>
#include <cstring>
#include <numeric>
#include <vector>

namespace peare {
namespace {

const std::size_t HeaderSize = 56;
const std::size_t TrackHeaderSize = 20;
const std::size_t MaxTrackSize = 32000;
const std::size_t DiskTrackCount = 80;
const std::size_t RleEscape = 0x90;

quint16 be16(const QByteArray& data, std::size_t offset)
{
    if (offset + 2 > std::size_t(data.size())) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return quint16((quint16(p[0]) << 8) | p[1]);
}

quint32 be24(const QByteArray& data, std::size_t offset)
{
    if (offset + 3 > std::size_t(data.size())) return 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return (quint32(p[0]) << 16) | (quint32(p[1]) << 8) | quint32(p[2]);
}

quint16 crc16(const unsigned char* data, std::size_t size)
{
    quint16 crc = 0;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? quint16((crc >> 1) ^ 0xa001) : quint16(crc >> 1);
    }
    return crc;
}

class BitReader {
public:
    explicit BitReader(const std::vector<unsigned char>& bytes)
        : bytes_(bytes), bit_(0) {}

    bool read(unsigned count, unsigned* value)
    {
        if (count > 16 || bit_ + count > bytes_.size() * 8) return false;
        unsigned result = 0;
        for (unsigned i = 0; i < count; ++i) {
            result = (result << 1) |
                ((bytes_[bit_ >> 3] >> (7 - (bit_ & 7))) & 1U);
            ++bit_;
        }
        *value = result;
        return true;
    }

private:
    const std::vector<unsigned char>& bytes_;
    std::size_t bit_;
};

struct PositionCodeTable {
    unsigned char prefixes[256];
    unsigned char lengths[256];

    PositionCodeTable() : prefixes(), lengths()
    {
        unsigned index = 0;
        unsigned prefixValue = 0;
        static const unsigned counts[] = {1, 3, 8, 12, 24, 16};
        for (unsigned group = 0; group < 6; ++group) {
            const unsigned length = group + 3;
            for (unsigned i = 0; i < counts[group]; ++i, ++prefixValue) {
                const unsigned slotsCount = 1U << (8 - length);
                for (unsigned slot = 0; slot < slotsCount; ++slot, ++index) {
                    prefixes[index] = static_cast<unsigned char>(prefixValue);
                    lengths[index] = static_cast<unsigned char>(length);
                }
            }
        }
    }
};

bool readPositionCode(BitReader& bits, unsigned* prefix, unsigned* low)
{
    static const PositionCodeTable table;
    unsigned lead = 0;
    if (!bits.read(8, &lead)) return false;
    const unsigned length = table.lengths[lead];
    unsigned extra = 0;
    if (!length || !bits.read(length, &extra)) return false;
    *prefix = table.prefixes[lead];
    *low = ((lead << length) | extra) & 0xffU;
    return true;
}

bool readPosition(BitReader& bits, unsigned* position)
{
    unsigned prefix = 0, low = 0;
    if (!readPositionCode(bits, &prefix, &low)) return false;
    *position = (prefix << 8) | low;
    return true;
}

bool readMediumMatch(BitReader& bits, unsigned* length, unsigned* position)
{
    static const PositionCodeTable table;
    unsigned lead = 0;
    if (!bits.read(8, &lead)) return false;
    const unsigned lengthBits = table.lengths[lead];
    unsigned nextBits = 0;
    if (!lengthBits || !bits.read(lengthBits, &nextBits)) return false;
    const unsigned next = ((lead << lengthBits) | nextBits) & 0xffU;
    const unsigned offsetBits = table.lengths[next];
    unsigned offsetLow = 0;
    if (!offsetBits || !bits.read(offsetBits, &offsetLow)) return false;
    const unsigned low = ((next << offsetBits) | offsetLow) & 0xffU;
    *length = unsigned(table.prefixes[lead]) + 3;
    *position = (unsigned(table.prefixes[next]) << 8) | low;
    return true;
}

bool decodeRle(const std::vector<unsigned char>& input, std::size_t expected,
               std::vector<unsigned char>* output)
{
    output->clear();
    output->reserve(expected);
    std::size_t pos = 0;
    while (output->size() < expected) {
        if (pos >= input.size()) return false;
        const unsigned char value = input[pos++];
        if (value != RleEscape) {
            output->push_back(value);
            continue;
        }
        if (pos >= input.size()) return false;
        const unsigned char countByte = input[pos++];
        if (countByte == 0) {
            output->push_back(static_cast<unsigned char>(RleEscape));
            continue;
        }
        if (pos >= input.size()) return false;
        const unsigned char repeated = input[pos++];
        std::size_t count = countByte;
        if (countByte == 0xff) {
            if (pos + 2 > input.size()) return false;
            count = (std::size_t(input[pos]) << 8) | input[pos + 1];
            pos += 2;
        }
        if (!count) return false;
        count = std::min(count, expected - output->size());
        output->insert(output->end(), count, repeated);
    }
    return true;
}

struct CanonicalCode {
    bool constant;
    unsigned constantSymbol;
    std::array<unsigned, 32> counts;
    std::vector<unsigned> symbols;

    CanonicalCode() : constant(false), constantSymbol(0), counts() {}

    bool build(const std::vector<unsigned char>& lengths)
    {
        counts.fill(0);
        symbols.clear();
        constant = false;
        for (std::size_t i = 0; i < lengths.size(); ++i) {
            if (lengths[i] >= counts.size()) return false;
            if (lengths[i]) ++counts[lengths[i]];
        }
        unsigned long long space = 0;
        for (unsigned length = 1; length < counts.size(); ++length)
            space += static_cast<unsigned long long>(counts[length]) << (31 - length);
        if (space != (1ULL << 31)) return false;
        for (unsigned length = 1; length < counts.size(); ++length)
            for (std::size_t symbol = 0; symbol < lengths.size(); ++symbol)
                if (lengths[symbol] == length) symbols.push_back(unsigned(symbol));
        return !symbols.empty();
    }

    bool decode(BitReader& bits, unsigned* symbol) const
    {
        if (constant) {
            *symbol = constantSymbol;
            return true;
        }
        unsigned code = 0, first = 0, index = 0;
        for (unsigned length = 1; length < counts.size(); ++length) {
            unsigned bit = 0;
            if (!bits.read(1, &bit)) return false;
            code = (code << 1) | bit;
            const unsigned count = counts[length];
            if (code >= first && code - first < count) {
                const std::size_t at = std::size_t(index) + code - first;
                if (at >= symbols.size()) return false;
                *symbol = symbols[at];
                return true;
            }
            index += count;
            first = (first + count) << 1;
        }
        return false;
    }
};

class DeepTree {
public:
    DeepTree()
    {
        for (unsigned i = 0; i < Symbols; ++i) {
            freq_[i] = 1;
            child_[i] = static_cast<unsigned short>(Nodes + i);
            parent_[Nodes + i] = static_cast<unsigned short>(i);
        }
        unsigned pair = 0;
        for (unsigned node = Symbols; node < Nodes; ++node, pair += 2) {
            freq_[node] = static_cast<unsigned short>(freq_[pair] + freq_[pair + 1]);
            child_[node] = static_cast<unsigned short>(pair);
            parent_[pair] = parent_[pair + 1] = static_cast<unsigned short>(node);
        }
        freq_[Nodes] = 0xffff;
        parent_[Root] = 0;
    }

    bool decode(BitReader& bits, unsigned* symbol)
    {
        unsigned node = child_[Root];
        while (node < Nodes) {
            unsigned bit = 0;
            if (!bits.read(1, &bit)) return false;
            node = child_[node + bit];
        }
        *symbol = node - Nodes;
        update(*symbol);
        return true;
    }

private:
    enum { Symbols = 314, Nodes = Symbols * 2 - 1, Root = Nodes - 1 };

    void rebuild()
    {
        unsigned leaf = 0;
        for (unsigned node = 0; node < Nodes; ++node) {
            if (child_[node] >= Nodes) {
                freq_[leaf] = static_cast<unsigned short>((freq_[node] + 1) / 2);
                child_[leaf++] = child_[node];
            }
        }
        unsigned pair = 0;
        for (unsigned node = Symbols; node < Nodes; ++node) {
            const unsigned short frequency = static_cast<unsigned short>(freq_[pair] + freq_[pair + 1]);
            unsigned at = node - 1;
            while (frequency < freq_[at]) --at;
            ++at;
            for (unsigned move = node; move > at; --move) {
                freq_[move] = freq_[move - 1];
                child_[move] = child_[move - 1];
            }
            freq_[at] = frequency;
            child_[at] = static_cast<unsigned short>(pair);
            pair += 2;
        }
        for (unsigned node = 0; node < Nodes; ++node) {
            const unsigned child = child_[node];
            parent_[child] = static_cast<unsigned short>(node);
            if (child < Nodes) parent_[child + 1] = static_cast<unsigned short>(node);
        }
    }

    void update(unsigned symbol)
    {
        if (freq_[Root] == 0x8000) rebuild();
        unsigned short node = parent_[symbol + Nodes];
        do {
            const unsigned short frequency = ++freq_[node];
            unsigned short swap = static_cast<unsigned short>(node + 1);
            if (frequency > freq_[swap]) {
                while (frequency > freq_[++swap]) {}
                --swap;
                freq_[node] = freq_[swap];
                freq_[swap] = frequency;
                const unsigned short child = child_[node];
                parent_[child] = swap;
                if (child < Nodes) parent_[child + 1] = swap;
                const unsigned short other = child_[swap];
                child_[swap] = child;
                parent_[other] = node;
                if (other < Nodes) parent_[other + 1] = node;
                child_[node] = other;
                node = swap;
            }
        } while ((node = parent_[node]) != 0);
    }

    std::array<unsigned short, Nodes + 1> freq_;
    std::array<unsigned short, Nodes + Symbols> parent_;
    std::array<unsigned short, Nodes> child_;
};

class DmsUnpacker {
public:
    DmsUnpacker() : history_(16384, 0), quick_(251), medium_(0x3fbe), deep_(0x3fc4),
                    heavy_(0), heavyLast_(0), hasDeep_(false), hasHeavyCodes_(false) {}

    bool unpack(const std::vector<unsigned char>& packed, unsigned mode, unsigned flags,
                std::size_t stageSize, std::size_t outputSize,
                std::vector<unsigned char>* output)
    {
        if (stageSize > MaxTrackSize || outputSize > MaxTrackSize || mode > 6) return false;
        std::vector<unsigned char> stage;
        bool ok = false;
        if (mode == 0) {
            ok = packed.size() >= outputSize;
            if (ok) stage.assign(packed.begin(), packed.begin() + outputSize);
        } else if (mode == 1) {
            ok = decodeRle(packed, outputSize, &stage);
        } else if (mode == 2) {
            ok = quick(packed, stageSize, &stage);
            if (ok) ok = decodeRle(stage, outputSize, output);
        } else if (mode == 3) {
            ok = medium(packed, stageSize, &stage);
            if (ok) ok = decodeRle(stage, outputSize, output);
        } else if (mode == 4) {
            if (!hasDeep_) { deepTree_.reset(new DeepTree()); hasDeep_ = true; }
            ok = deep(packed, stageSize, &stage);
            if (ok) ok = decodeRle(stage, outputSize, output);
        } else {
            ok = heavy(packed, mode == 6, flags, stageSize, &stage);
            if (ok && (flags & 4)) ok = decodeRle(stage, outputSize, output);
            else if (ok) *output = stage;
        }
        if (mode < 2) *output = stage;
        if (ok && output->size() == outputSize) {
            if ((flags & 1) == 0) reset();
            return true;
        }
        return false;
    }

private:
    void reset()
    {
        quick_ = 251;
        medium_ = 0x3fbe;
        heavy_ = 0;
        deep_ = 0x3fc4;
        std::fill(history_.begin(), history_.begin() + 0x3fc8, 0);
        deepTree_.reset();
        hasDeep_ = false;
    }

    void literal(unsigned short* position, unsigned mask, unsigned char byte,
                 std::vector<unsigned char>* output)
    {
        history_[*position & mask] = byte;
        ++*position;
        output->push_back(byte);
    }

    bool match(unsigned short* position, unsigned mask, unsigned from, unsigned length,
               std::size_t limit, std::vector<unsigned char>* output)
    {
        if (length > limit + 256 - output->size()) return false;
        for (unsigned i = 0; i < length; ++i) {
            const unsigned char byte = history_[(from + i) & mask];
            history_[*position & mask] = byte;
            ++*position;
            output->push_back(byte);
        }
        return true;
    }

    bool quick(const std::vector<unsigned char>& input, std::size_t size,
               std::vector<unsigned char>* output)
    {
        BitReader bits(input);
        output->clear();
        output->reserve(size + 8);
        while (output->size() < size) {
            unsigned flag = 0, value = 0;
            if (!bits.read(1, &flag)) return false;
            if (flag) {
                if (!bits.read(8, &value)) return false;
                literal(&quick_, 0xff, static_cast<unsigned char>(value), output);
            } else {
                unsigned length = 0, offset = 0;
                if (!bits.read(2, &length) || !bits.read(8, &offset)) return false;
                if (!match(&quick_, 0xff, unsigned(quick_) - offset - 1,
                           length + 2, size, output)) return false;
            }
        }
        quick_ = static_cast<unsigned short>((quick_ + 5) & 0xff);
        return true;
    }

    bool medium(const std::vector<unsigned char>& input, std::size_t size,
                std::vector<unsigned char>* output)
    {
        BitReader bits(input);
        output->clear();
        output->reserve(size + 80);
        while (output->size() < size) {
            unsigned flag = 0;
            if (!bits.read(1, &flag)) return false;
            if (flag) {
                unsigned byte = 0;
                if (!bits.read(8, &byte)) return false;
                literal(&medium_, 0x3fff, static_cast<unsigned char>(byte), output);
            } else {
                unsigned length = 0, pos = 0;
                if (!readMediumMatch(bits, &length, &pos) ||
                    !match(&medium_, 0x3fff, unsigned(medium_) - pos - 1,
                           length, size, output)) return false;
            }
        }
        medium_ = static_cast<unsigned short>((medium_ + 66) & 0x3fff);
        return true;
    }

    bool deep(const std::vector<unsigned char>& input, std::size_t size,
              std::vector<unsigned char>* output)
    {
        BitReader bits(input);
        output->clear();
        output->reserve(size + 64);
        while (output->size() < size) {
            unsigned symbol = 0;
            if (!deepTree_->decode(bits, &symbol)) return false;
            if (symbol < 256) {
                literal(&deep_, 0x3fff, static_cast<unsigned char>(symbol), output);
            } else {
                unsigned pos = 0;
                if (!readPosition(bits, &pos)) return false;
                if (!match(&deep_, 0x3fff, unsigned(deep_) - pos - 1,
                           symbol - 253, size, output)) return false;
            }
        }
        deep_ = static_cast<unsigned short>((deep_ + 60) & 0x3fff);
        return true;
    }

    bool readHuffman(BitReader& bits, unsigned countBits, unsigned lengthBits,
                     unsigned symbols, unsigned maxCount, CanonicalCode* code)
    {
        unsigned count = 0;
        if (!bits.read(countBits, &count)) return false;
        if (!count) {
            unsigned symbol = 0;
            if (!bits.read(countBits, &symbol) || symbol >= symbols) return false;
            code->constant = true;
            code->constantSymbol = symbol;
            return true;
        }
        if (count > maxCount || count > symbols) return false;
        std::vector<unsigned char> lengths(count, 0);
        for (unsigned i = 0; i < count; ++i) {
            unsigned length = 0;
            if (!bits.read(lengthBits, &length)) return false;
            lengths[i] = static_cast<unsigned char>(length);
        }
        lengths.resize(symbols, 0);
        return code->build(lengths);
    }

    bool heavy(const std::vector<unsigned char>& input, bool heavy2, unsigned flags,
               std::size_t size, std::vector<unsigned char>* output)
    {
        const unsigned positions = heavy2 ? 15 : 14;
        const unsigned mask = heavy2 ? 0x1fff : 0x0fff;
        BitReader bits(input);
        if (flags & 2) {
            if (!readHuffman(bits, 9, 5, 510, 510, &heavyLiterals_) ||
                !readHuffman(bits, 5, 4, positions, 20, &heavyPositions_)) return false;
            hasHeavyCodes_ = true;
        }
        if (!hasHeavyCodes_) return false;
        if (heavyPositions_.constant && heavyPositions_.constantSymbol >= positions) return false;
        output->clear();
        output->reserve(size + 256);
        while (output->size() < size) {
            unsigned symbol = 0;
            if (!heavyLiterals_.decode(bits, &symbol)) return false;
            if (symbol < 256) {
                literal(&heavy_, mask, static_cast<unsigned char>(symbol), output);
                continue;
            }
            unsigned code = 0;
            if (!heavyPositions_.decode(bits, &code) || code >= positions) return false;
            if (code != positions - 1) {
                if (!code) heavyLast_ = 0;
                else {
                    unsigned extra = 0;
                    if (!bits.read(code - 1, &extra)) return false;
                    heavyLast_ = extra | (1U << (code - 1));
                }
            }
            if (!match(&heavy_, mask, unsigned(heavy_) - heavyLast_ - 1,
                       symbol - 253, size, output)) return false;
        }
        return true;
    }

    std::vector<unsigned char> history_;
    unsigned short quick_, medium_, deep_, heavy_, heavyLast_;
    bool hasDeep_, hasHeavyCodes_;
    std::unique_ptr<DeepTree> deepTree_;
    CanonicalCode heavyLiterals_, heavyPositions_;
};

struct Track {
    unsigned number;
    unsigned packedSize;
    unsigned stageSize;
    unsigned outputSize;
    unsigned flags;
    unsigned mode;
    unsigned checksum;
    std::vector<unsigned char> data;
};

bool readTrack(const QByteArray& archive, std::size_t* cursor, Track* track,
               QString* error)
{
    if (*cursor + TrackHeaderSize > std::size_t(archive.size())) return false;
    const unsigned char* header = reinterpret_cast<const unsigned char*>(archive.constData() + *cursor);
    if (header[0] != 'T' || header[1] != 'R') {
        *error = QStringLiteral("Unexpected data between DMS tracks");
        return false;
    }
    if (crc16(header, 18) != be16(archive, *cursor + 18)) {
        *error = QStringLiteral("DMS track header CRC mismatch at offset %1").arg(qulonglong(*cursor));
        return false;
    }
    track->number = be16(archive, *cursor + 2);
    track->packedSize = be16(archive, *cursor + 6);
    track->stageSize = be16(archive, *cursor + 8);
    track->outputSize = be16(archive, *cursor + 10);
    track->flags = header[12];
    track->mode = header[13];
    track->checksum = be16(archive, *cursor + 14);
    if (track->packedSize > MaxTrackSize || track->stageSize > MaxTrackSize ||
        track->outputSize > MaxTrackSize ||
        *cursor + TrackHeaderSize + track->packedSize > std::size_t(archive.size())) {
        *error = QStringLiteral("Invalid or truncated DMS track %1").arg(track->number);
        return false;
    }
    const unsigned char* bytes = header + TrackHeaderSize;
    if (crc16(bytes, track->packedSize) != be16(archive, *cursor + 16)) {
        *error = QStringLiteral("DMS track data CRC mismatch for track %1").arg(track->number);
        return false;
    }
    track->data.assign(bytes, bytes + track->packedSize);
    *cursor += TrackHeaderSize + track->packedSize;
    return true;
}

void decryptTrack(std::vector<unsigned char>* data, quint16* key)
{
    for (std::size_t i = 0; i < data->size(); ++i) {
        const unsigned char encrypted = (*data)[i];
        (*data)[i] ^= static_cast<unsigned char>(*key);
        *key = quint16((*key >> 1) + encrypted);
    }
}

QString modeName(unsigned mode)
{
    static const char* names[] = {"NOCOMP", "SIMPLE", "QUICK", "MEDIUM", "DEEP", "HEAVY1", "HEAVY2"};
    return mode < 7 ? QString::fromLatin1(names[mode]) : QStringLiteral("Unknown");
}

void addPayload(QVector<ResourceEntry>* resources, const QString& type,
                const QString& name, const QByteArray& payload, bool embedded)
{
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.language = QStringLiteral("neutral");
    entry.data = payload;
    entry.dataSize = quint64(payload.size());
    entry.hierarchyPath << name;
    entry.isEmbeddedFile = embedded;
    resources->push_back(std::move(entry));
}

} // namespace

bool DmsModule::hasPrefix(const QByteArray& data)
{
    return data.size() >= 4 && data.startsWith("DMS!");
}

ModulePtr DmsModule::open(const QString& filePath, const QString& password)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        auto module = peare::makeUnique<DmsModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::AMIGA_DMS;
        module->info_.error = file.errorString();
        return ModulePtr(std::move(module));
    }
    return open(file.readAll(), filePath, password);
}

ModulePtr DmsModule::open(const QByteArray& archive, const QString& sourceName,
                          const QString& password)
{
    auto module = peare::makeUnique<DmsModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::AMIGA_DMS;
    module->info_.description = QStringLiteral("Amiga DiskMasher archive");
    if (archive.size() < int(HeaderSize) || !hasPrefix(archive)) {
        module->info_.error = QStringLiteral("Invalid or truncated DMS header");
        return ModulePtr(std::move(module));
    }
    const unsigned char* header = reinterpret_cast<const unsigned char*>(archive.constData());
    if (crc16(header + 4, 50) != be16(archive, 54)) {
        module->info_.error = QStringLiteral("DMS archive header CRC mismatch");
        return ModulePtr(std::move(module));
    }
    const unsigned flags = be16(archive, 10);
    const unsigned diskType = be16(archive, 50);
    if (diskType == 7) {
        module->info_.error = QStringLiteral("DMS FMS file archives are not disk images");
        return ModulePtr(std::move(module));
    }
    const bool encrypted = (flags & 2) != 0;
    if (encrypted && password.isEmpty()) {
        module->info_.openError = ModuleOpenError::PasswordRequired;
        module->info_.error = QStringLiteral("A password is required for this encrypted DMS archive");
        return ModulePtr(std::move(module));
    }
    quint16 key = 0;
    if (encrypted && !password.isEmpty()) {
        const QByteArray passwordBytes = password.toUtf8();
        key = crc16(reinterpret_cast<const unsigned char*>(passwordBytes.constData()),
                    std::size_t(passwordBytes.size()));
    }

    std::size_t cursor = HeaderSize;
    QMap<unsigned, QByteArray> tracks;
    QVector<ResourceEntry> texts;
    DmsUnpacker unpacker;
    QString decodeError;
    bool passwordFailed = false;
    unsigned diskTrackSize = 0;
    unsigned trackCount = 0;
    while (cursor + 2 <= std::size_t(archive.size())) {
        if (archive.mid(int(cursor), 2) != QByteArrayLiteral("TR")) {
            const QByteArray trailing = archive.mid(int(cursor));
            if (trailing.trimmed().isEmpty()) break;
            module->info_.error = QStringLiteral("Unexpected trailing data after DMS tracks");
            return ModulePtr(std::move(module));
        }
        Track track;
        if (!readTrack(archive, &cursor, &track, &decodeError)) {
            module->info_.error = decodeError;
            return ModulePtr(std::move(module));
        }
        const bool fileId = track.number == 80;
        if (encrypted && !fileId && !password.isEmpty()) decryptTrack(&track.data, &key);
        if (track.number == 0xffff || fileId) {
            if (encrypted && !fileId && password.isEmpty()) continue;
            std::vector<unsigned char> decoded;
            if (!unpacker.unpack(track.data, track.mode, track.flags, track.stageSize,
                                 track.outputSize, &decoded)) {
                module->info_.error = encrypted ? QStringLiteral("DMS password is invalid or archive data is corrupt")
                                                : QStringLiteral("Cannot decode DMS text track %1").arg(track.number);
                if (encrypted) module->info_.openError = ModuleOpenError::PasswordInvalidOrCorrupt;
                return ModulePtr(std::move(module));
            }
            const unsigned sum = std::accumulate(decoded.begin(), decoded.end(), 0U,
                [](unsigned total, unsigned char byte) { return total + byte; }) & 0xffffU;
            if (sum != track.checksum) {
                module->info_.error = QStringLiteral("DMS password is invalid or text checksum failed");
                if (encrypted) module->info_.openError = ModuleOpenError::PasswordInvalidOrCorrupt;
                return ModulePtr(std::move(module));
            }
            const QByteArray bytes(reinterpret_cast<const char*>(decoded.data()), int(decoded.size()));
            addPayload(&texts, fileId ? QStringLiteral("DMS_FILE_ID") : QStringLiteral("DMS_BANNER"),
                       fileId ? QStringLiteral("FILE_ID.DIZ") :
                           QStringLiteral("Banner %1.txt").arg(texts.size() + 1), bytes, false);
            continue;
        }
        if (track.number >= DiskTrackCount || track.outputSize < 2048) continue;
        if (encrypted && password.isEmpty()) continue;
        std::vector<unsigned char> decoded;
        if (!unpacker.unpack(track.data, track.mode, track.flags, track.stageSize,
                             track.outputSize, &decoded)) {
            decodeError = QStringLiteral("Cannot decode DMS track %1 using %2")
                              .arg(track.number).arg(modeName(track.mode));
            passwordFailed = encrypted;
            break;
        }
        const unsigned sum = std::accumulate(decoded.begin(), decoded.end(), 0U,
            [](unsigned total, unsigned char byte) { return total + byte; }) & 0xffffU;
        if (sum != track.checksum) {
            decodeError = QStringLiteral("DMS track %1 checksum mismatch").arg(track.number);
            passwordFailed = encrypted;
            break;
        }
        if (diskTrackSize && diskTrackSize != track.outputSize) {
            decodeError = QStringLiteral("DMS disk mixes incompatible track sizes");
            break;
        }
        diskTrackSize = track.outputSize;
        ++trackCount;
        tracks[track.number] = QByteArray(reinterpret_cast<const char*>(decoded.data()),
                                          int(decoded.size()));
    }
    if (!decodeError.isEmpty()) {
        module->info_.error = decodeError;
        if (passwordFailed) module->info_.openError = ModuleOpenError::PasswordInvalidOrCorrupt;
    }

    const bool complete = decodeError.isEmpty() && tracks.size() == int(DiskTrackCount) &&
        tracks.firstKey() == 0 && tracks.lastKey() == DiskTrackCount - 1 &&
        (diskTrackSize == 11 * 1024 || diskTrackSize == 22 * 1024);
    if (complete) {
        QByteArray image;
        image.reserve(int(DiskTrackCount * diskTrackSize));
        for (unsigned number = 0; number < DiskTrackCount; ++number) {
            if (!tracks.contains(number) || tracks[number].size() != int(diskTrackSize)) {
                module->info_.error = QStringLiteral("DMS disk track sequence is incomplete");
                break;
            }
            image.append(tracks[number]);
        }
        if (module->info_.error.isEmpty())
            addPayload(&module->resources_, QStringLiteral("DMS_DISK_IMAGE"),
                       QFileInfo(sourceName).completeBaseName() + QStringLiteral(".adf"), image, true);
    } else {
        for (auto it = tracks.constBegin(); it != tracks.constEnd(); ++it)
            addPayload(&module->resources_, QStringLiteral("DMS_TRACK"),
                       QStringLiteral("Track %1.bin").arg(it.key(), 2, 10, QLatin1Char('0')),
                       it.value(), false);
    }
    for (int i = 0; i < texts.size(); ++i) module->resources_.push_back(texts[i]);
    module->info_.description += QStringLiteral(" — %1 track records, %2 disk tracks decoded")
        .arg(trackCount).arg(tracks.size());
    if (flags & 0x10) module->info_.description += QStringLiteral("; high density");
    if (encrypted) module->info_.description += QStringLiteral("; encrypted");
    return ModulePtr(std::move(module));
}

} // namespace peare
