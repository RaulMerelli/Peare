#include "DartModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <array>
#include <algorithm>

namespace peare {
namespace {

const int kData = 40 * 512;
const int kTags = 40 * 12;
const int kChunk = kData + kTags;

int be16(const std::uint8_t* p) { return (int(p[0]) << 8) | p[1]; }

struct Header {
    int method = 0;
    int size = 0;
    int length = 0;
    std::array<int, 72> chunks = {};
    std::array<bool, 72> raw = {};
};

bool parseHeader(const std::uint8_t* p, std::size_t n, Header* h)
{
    if (!p || !h || n < 4 || p[0] > 2) return false;
    const int size = be16(p + 2), type = p[1];
    const bool valid = ((type >= 1 && type <= 3) && (size == 400 || size == 800)) ||
        (type == 16 && size == 1440) || (type == 17 && size == 720) ||
        (type == 18 && size == 1440);
    if (!valid) return false;
    const int entries = size <= 800 ? 40 : 72;
    if (n < std::size_t(4 + entries * 2)) return false;
    h->method = p[0];
    h->size = size;
    h->length = 4 + entries * 2;
    for (int i = 0; i < entries; ++i) {
        const int value = be16(p + 4 + i * 2);
        if ((i < size / 20) != (value != 0)) return false;
        if (i < size / 20 && h->method == 2 && value != kChunk && value != 0xffff) return false;
        h->raw[i] = value == 0xffff || h->method == 2;
        h->chunks[i] = h->raw[i] ? kChunk : value * (h->method == 0 ? 2 : 1);
    }
    return true;
}

bool readHeader(const fs::ByteStorePtr& image, Header* h)
{
    if (!image || image->capacity() < 84) return false;
    std::uint8_t buf[148];
    const int n = int(std::min<qint64>(sizeof(buf), image->capacity()));
    if (!image->readExactlyChecked(0, buf, n) || !parseHeader(buf, n, h)) return false;
    qint64 end = h->length;
    for (int i = 0; i < h->size / 20; ++i) end += h->chunks[i];
    return end <= image->capacity();
}

bool unpackRle(const std::vector<std::uint8_t>& input, std::vector<std::uint8_t>* output)
{
    std::size_t in = 0, out = 0;
    while (in < input.size()) {
        if (input.size() - in < 2) return false;
        const int word = be16(&input[in]);
        const int count = word < 0x8000 ? word : word - 0x10000;
        in += 2;
        if (!count) return false;
        const std::size_t bytes = std::size_t(count > 0 ? count : -count) * 2;
        if (bytes > output->size() - out) return false;
        if (count > 0) {
            if (bytes > input.size() - in) return false;
            std::copy(input.begin() + in, input.begin() + in + bytes, output->begin() + out);
            in += bytes;
        } else {
            if (input.size() - in < 2) return false;
            for (std::size_t i = 0; i < bytes; i += 2) {
                (*output)[out + i] = input[in];
                (*output)[out + i + 1] = input[in + 1];
            }
            in += 2;
        }
        out += bytes;
    }
    return out == output->size();
}

class Bits {
public:
    explicit Bits(const std::vector<std::uint8_t>& data) : data_(data) {}
    int get() {
        if (pos_ >= data_.size() * 8) return -1;
        const int value = (data_[pos_ / 8] >> (7 - pos_ % 8)) & 1;
        ++pos_;
        return value;
    }
private:
    const std::vector<std::uint8_t>& data_;
    std::size_t pos_ = 0;
};

class AdaptiveTree {
    enum { Symbols = 314, Nodes = 627, Root = Nodes - 1 };
public:
    AdaptiveTree() {
        for (int i = 0; i < Symbols; ++i) {
            freq_[i] = 1;
            child_[i] = Nodes + i;
            parent_[Nodes + i] = i;
        }
        for (int i = 0, j = Symbols; j < Nodes; i += 2, ++j) {
            freq_[j] = freq_[i] + freq_[i + 1];
            child_[j] = i;
            parent_[i] = parent_[i + 1] = j;
        }
        freq_[Nodes] = 0xffff;
        parent_[Root] = 0;
    }

    int read(Bits& bits) {
        int node = child_[Root];
        while (node < Nodes) {
            const int bit = bits.get();
            if (bit < 0) return -1;
            node = child_[node + bit];
        }
        const int symbol = node - Nodes;
        int index = parent_[node];
        // A DART chunk is shorter than the frequency rescale threshold.
        do {
            const int value = ++freq_[index];
            int next = index + 1;
            if (value > freq_[next]) {
                while (value > freq_[++next]) {}
                --next;
                std::swap(freq_[index], freq_[next]);
                const int a = child_[index], b = child_[next];
                child_[index] = b;
                child_[next] = a;
                parent_[a] = next;
                if (a < Nodes) parent_[a + 1] = next;
                parent_[b] = index;
                if (b < Nodes) parent_[b + 1] = index;
                index = next;
            }
            index = parent_[index];
        } while (index != 0);
        return symbol;
    }
private:
    int freq_[Nodes + 1] = {};
    int child_[Nodes] = {};
    int parent_[Nodes + Symbols] = {};
};

int readPosition(Bits& bits)
{
    const int counts[] = {1, 3, 8, 12, 24, 16};
    int code = 0, first = 0, symbol = 0;
    for (int length = 1; length <= 8; ++length) {
        const int bit = bits.get();
        if (bit < 0) return -1;
        code = (code << 1) | bit;
        const int count = length < 3 ? 0 : counts[length - 3];
        if (code >= first && code < first + count) {
            symbol += code - first;
            int low = 0;
            for (int i = 0; i < 6; ++i) {
                const int b = bits.get();
                if (b < 0) return -1;
                low = (low << 1) | b;
            }
            return (symbol << 6) | low;
        }
        symbol += count;
        first = (first + count) << 1;
    }
    return -1;
}

bool unpackLzh(const std::vector<std::uint8_t>& input, std::vector<std::uint8_t>* output)
{
    Bits bits(input);
    AdaptiveTree tree;
    std::array<std::uint8_t, 4096> window = {};
    int cursor = 4096 - 60;
    std::size_t out = 0;
    while (out < output->size()) {
        const int symbol = tree.read(bits);
        if (symbol < 0) return false;
        if (symbol < 256) {
            (*output)[out++] = window[cursor] = std::uint8_t(symbol);
            cursor = (cursor + 1) & 4095;
        } else {
            const int distance = readPosition(bits), count = symbol - 253;
            if (distance < 0 || std::size_t(count) > output->size() - out) return false;
            int from = (cursor - distance - 1) & 4095;
            for (int i = 0; i < count; ++i) {
                const std::uint8_t value = window[from];
                from = (from + 1) & 4095;
                (*output)[out++] = window[cursor] = value;
                cursor = (cursor + 1) & 4095;
            }
        }
    }
    return true;
}

}  // namespace

bool DartModule::hasPrefix(const QByteArray& data)
{
    Header header;
    return parseHeader(reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()), &header);
}

bool DartModule::hasHeader(const fs::ByteStorePtr& image)
{
    Header header;
    return readHeader(image, &header);
}

ModulePtr DartModule::open(const fs::ByteStorePtr& image, const QString& name)
{
    auto module = peare::makeUnique<DartModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::DART;
    module->info_.description = QStringLiteral("Apple DART disk image");
    Header header;
    if (!readHeader(image, &header)) {
        module->info_.error = QStringLiteral("Invalid or truncated DART image");
        return ModulePtr(std::move(module));
    }
    std::vector<std::uint8_t> disk(header.size * 1024), tags(header.size * 2 * 12), chunk(kChunk);
    qint64 offset = header.length;
    for (int i = 0; i < header.size / 20; ++i) {
        std::vector<std::uint8_t> input(header.chunks[i]);
        if (!image->readExactlyChecked(offset, input.data(), int(input.size()))) {
            module->info_.error = QStringLiteral("Cannot read DART chunk");
            return ModulePtr(std::move(module));
        }
        offset += input.size();
        bool ok = true;
        if (header.raw[i]) chunk = std::move(input);
        else if (header.method == 0) ok = unpackRle(input, &chunk);
        else ok = unpackLzh(input, &chunk);
        if (!ok) {
            module->info_.error = QStringLiteral("Invalid DART compressed chunk");
            return ModulePtr(std::move(module));
        }
        std::copy(chunk.begin(), chunk.begin() + kData, disk.begin() + i * kData);
        std::copy(chunk.begin() + kData, chunk.end(), tags.begin() + i * kTags);
    }
    ResourceEntry data;
    data.type = QStringLiteral("DISK_DATA");
    data.name = QStringLiteral("Disk data");
    data.dataSize = disk.size();
    data.isEmbeddedFile = true;
    data.content = std::make_shared<fs::MemoryStore>(std::move(disk));
    module->resources_.append(data);
    ResourceEntry tag;
    tag.type = QStringLiteral("DART_TAGS");
    tag.name = QStringLiteral("Sector tags");
    tag.dataSize = tags.size();
    tag.content = std::make_shared<fs::MemoryStore>(std::move(tags));
    module->resources_.append(tag);
    return ModulePtr(std::move(module));
}

ModulePtr DartModule::open(const QString& path)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare
