#include "WadModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"
#include <QFile>
#include <QSet>
#include <array>
#include <cstring>
namespace peare {
namespace {
struct NamespaceMarker {
    bool valid = false;
    bool starts = false;
    QString key;
};

struct NamespaceRange {
    int start = 0;
    int end = -1;
    QString key;

    NamespaceRange(int rangeStart, int rangeEnd, const QString& rangeKey)
        : start(rangeStart), end(rangeEnd), key(rangeKey) {}
};

fs::ByteStorePtr storeForFile(const QString& path) {
    auto holder = std::make_shared<QFile>(path);
    if (!holder->open(QIODevice::ReadOnly)) return nullptr;
    const qint64 size = holder->size();
    uchar* mapped = size > 0 ? holder->map(0, size) : nullptr;
    if (mapped)
        return std::make_shared<fs::ExternalStore>(reinterpret_cast<const std::uint8_t*>(mapped),
                                                   std::int64_t(size),
                                                   std::static_pointer_cast<void>(holder));
    auto source = std::make_shared<fs::QFileByteStore>(path);
    return source->validate() ? source : fs::ByteStorePtr();
}
quint32 le32(const std::uint8_t* p) {
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
}
quint32 be32(const std::uint8_t* p) {
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
}
quint32 wad32(const std::uint8_t* p, bool bigEndian) {
    return bigEndian ? be32(p) : le32(p);
}
bool validDoomDirectory(const fs::ByteStorePtr& file, quint32 count, quint32 dir) {
    if (count > 1000000 || dir > quint64(file->capacity())) return false;
    const quint64 bytes = quint64(count) * 16u;
    return bytes <= quint64(file->capacity()) - dir;
}
bool decodeJaguarLzss(const std::vector<std::uint8_t>& input, quint32 expectedSize,
                      std::vector<std::uint8_t>* output) {
    output->clear();
    output->reserve(expectedSize);
    std::size_t inputPos = 0;
    std::uint8_t flags = 0;
    int bitsRemaining = 0;
    bool ended = false;
    while (inputPos < input.size()) {
        if (bitsRemaining == 0) {
            flags = input[inputPos++];
            bitsRemaining = 8;
        }
        const bool match = (flags & 1u) != 0;
        flags >>= 1;
        --bitsRemaining;
        if (!match) {
            if (inputPos >= input.size() || output->size() >= expectedSize) return false;
            output->push_back(input[inputPos++]);
            continue;
        }
        if (input.size() - inputPos < 2) return false;
        const std::uint8_t high = input[inputPos++];
        const std::uint8_t low = input[inputPos++];
        const std::size_t distance = (std::size_t(high) << 4) | (low >> 4);
        const std::size_t length = std::size_t(low & 0x0fu) + 1u;
        if (length == 1) {
            ended = true;
            break;
        }
        if (distance + 1u > output->size() || length > expectedSize - output->size()) return false;
        for (std::size_t i = 0; i < length; ++i)
            output->push_back(output->at(output->size() - distance - 1u));
    }
    return ended && output->size() == expectedSize;
}

class D64BitReader {
public:
    explicit D64BitReader(const std::vector<std::uint8_t>& bytes)
        : bytes_(bytes), position_(0), remaining_(0), current_(0) {}

    bool readBit(unsigned int* bit) {
        if (remaining_ == 0) {
            if (position_ >= bytes_.size()) return false;
            current_ = bytes_[position_++];
            remaining_ = 8;
        }
        *bit = (current_ & 0x80u) != 0 ? 1u : 0u;
        current_ = static_cast<std::uint8_t>(current_ << 1);
        --remaining_;
        return true;
    }

    bool readLowBits(unsigned int count, unsigned int* value) {
        *value = 0;
        for (unsigned int i = 0; i < count; ++i) {
            unsigned int bit = 0;
            if (!readBit(&bit)) return false;
            *value |= bit << i;
        }
        return true;
    }

private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t position_;
    unsigned int remaining_;
    std::uint8_t current_;
};

class D64HuffmanTree {
public:
    D64HuffmanTree() {
        table_.fill(0);
        weight_.fill(0);
        short* left = &table_[0];
        short* right = &table_[629];
        short* parent = &table_[1258];
        for (int node = 2; node < kNodeCount; ++node) {
            parent[node] = static_cast<short>(node / 2);
            weight_[node] = 1;
        }
        for (int node = 1; node < kLeafBase; ++node) {
            left[node] = static_cast<short>(node * 2);
            right[node] = static_cast<short>(node * 2 + 1);
        }
    }

    bool decode(D64BitReader* reader, unsigned int* symbol) {
        int node = 1;
        short* left = &table_[0];
        short* right = &table_[629];
        int steps = 0;
        while (node < kLeafBase) {
            unsigned int bit = 0;
            if (!reader->readBit(&bit)) return false;
            node = bit ? right[node] : left[node];
            if (node <= 0 || node >= kNodeCount || ++steps > kLeafBase) return false;
        }
        *symbol = static_cast<unsigned int>(node - kLeafBase);
        update(node);
        return true;
    }

private:
    static const int kLeafBase = 0x275;
    static const int kNodeCount = 0x4ea;

    void checkPath(int current, int sibling) {
        short* left = &table_[0];
        short* right = &table_[629];
        short* parent = &table_[1258];
        do {
            const int next = parent[current];
            weight_[next] = weight_[sibling] + weight_[current];
            current = next;
            if (next != 1) {
                const int grandparent = parent[next];
                sibling = left[grandparent];
                if (current == sibling) sibling = right[grandparent];
            }
        } while (current != 1);
        if (weight_[1] == 0x7d0) {
            for (int i = 1; i < kNodeCount; ++i) weight_[i] >>= 1;
        }
    }

    void update(int current) {
        short* left = &table_[0];
        short* right = &table_[629];
        short* parent = &table_[1258];
        ++weight_[current];
        if (parent[current] != 1) {
            short* parentSlot = &parent[current];
            int currentParent = parent[current];
            if (current == left[currentParent]) checkPath(current, right[currentParent]);
            else checkPath(current, left[currentParent]);

            do {
                const int grandparent = parent[currentParent];
                const int evenChild = left[grandparent];
                const int sibling = currentParent == evenChild ? right[grandparent]
                                                                 : evenChild;
                if (weight_[sibling] < weight_[current]) {
                    if (currentParent == evenChild) right[grandparent] = static_cast<short>(current);
                    else left[grandparent] = static_cast<short>(current);
                    const int evenVal = left[currentParent];
                    int retainedSibling = 0;
                    if (current == evenVal) {
                        retainedSibling = right[currentParent];
                        left[currentParent] = static_cast<short>(sibling);
                    } else {
                        retainedSibling = evenVal;
                        right[currentParent] = static_cast<short>(sibling);
                    }
                    parent[sibling] = static_cast<short>(currentParent);
                    *parentSlot = static_cast<short>(grandparent);
                    checkPath(sibling, retainedSibling);
                    parentSlot = &parent[sibling];
                }
                current = *parentSlot;
                parentSlot = &parent[current];
                currentParent = *parentSlot;
            } while (currentParent != 1);
        }
    }

    std::array<short, 2516> table_;
    std::array<unsigned int, kNodeCount> weight_;
};

bool decodeD64(const std::vector<std::uint8_t>& input, quint32 expectedSize,
               std::vector<std::uint8_t>* output) {
    static const unsigned int shifts[] = {4, 6, 8, 10, 12, 14};
    static const unsigned int bases[] = {0, 16, 80, 336, 1360, 5456};
    static const std::size_t windowSize = 21902;
    output->clear();
    output->reserve(expectedSize);

    D64BitReader reader(input);
    D64HuffmanTree tree;
    std::vector<std::uint8_t> window(windowSize, 0);
    std::size_t writePos = 0;
    bool ended = false;
    while (!ended) {
        unsigned int symbol = 0;
        if (!tree.decode(&reader, &symbol)) return false;
        if (symbol == 256) {
            ended = true;
            break;
        }
        if (symbol < 256) {
            if (output->size() >= expectedSize) return false;
            const std::uint8_t value = static_cast<std::uint8_t>(symbol);
            output->push_back(value);
            window[writePos] = value;
            writePos = (writePos + 1) % windowSize;
            continue;
        }

        const unsigned int shift = (symbol - 257) / 62;
        if (shift >= sizeof(shifts) / sizeof(shifts[0])) return false;
        const std::size_t copySize = symbol - shift * 62 - 254;
        unsigned int extra = 0;
        if (!reader.readLowBits(shifts[shift], &extra)) return false;
        const std::size_t distance = bases[shift] + extra + copySize;
        if (distance == 0 || distance > windowSize || copySize > expectedSize - output->size())
            return false;
        std::size_t copyPos = (writePos + windowSize - (distance % windowSize)) % windowSize;
        for (std::size_t i = 0; i < copySize; ++i) {
            const std::uint8_t value = window[copyPos];
            output->push_back(value);
            window[writePos] = value;
            copyPos = (copyPos + 1) % windowSize;
            writePos = (writePos + 1) % windowSize;
        }
    }
    return ended && output->size() == expectedSize;
}
QString lumpName(const std::uint8_t* p) {
    QByteArray a(reinterpret_cast<const char*>(p), 8);
    int z = a.indexOf('\0');
    if (z >= 0) a.truncate(z);
    return QString::fromLatin1(a).trimmed();
}
QString wad2LumpName(const std::uint8_t* p) {
    QByteArray a(reinterpret_cast<const char*>(p), 16);
    int z = a.indexOf('\0');
    if (z >= 0) a.truncate(z);
    return QString::fromLatin1(a).trimmed();
}
NamespaceMarker namespaceMarker(const QString& name) {
    NamespaceMarker marker;
    const QString upperName = name.toUpper();
    if (upperName.endsWith(QLatin1String("_START"))) marker.starts = true;
    else if (upperName.endsWith(QLatin1String("_END"))) marker.starts = false;
    else return marker;
    QString prefix = upperName.left(upperName.indexOf(QLatin1Char('_')));
    if (prefix == QLatin1String("PP") || prefix == QLatin1String("SS") ||
        prefix == QLatin1String("FF") || prefix == QLatin1String("TT"))
        prefix.remove(1, 1);
    marker.key = prefix;
    marker.valid = !prefix.isEmpty();
    return marker;
}

bool isMapLump(const QString& name, const QString& mapName) {
    static const QSet<QString> names = {
        QStringLiteral("THINGS"), QStringLiteral("VERTEXES"), QStringLiteral("LINEDEFS"),
        QStringLiteral("SIDEDEFS"), QStringLiteral("SECTORS"), QStringLiteral("SEGS"),
        QStringLiteral("SSECTORS"), QStringLiteral("NODES"), QStringLiteral("BLOCKMAP"),
        QStringLiteral("REJECT"), QStringLiteral("SCRIPTS"), QStringLiteral("BEHAVIOR"),
        QStringLiteral("LEAFS"), QStringLiteral("LIGHTS"), QStringLiteral("MACROS"),
        QStringLiteral("GL_MAP01"),
        QStringLiteral("GL_VERT"), QStringLiteral("GL_SEGS"), QStringLiteral("GL_SSECT"),
        QStringLiteral("GL_NODES"), QStringLiteral("GL_PVS"), QStringLiteral("TEXTMAP"),
        QStringLiteral("ENDMAP"), QStringLiteral("ZNODES")
    };
    return names.contains(name) || name == QStringLiteral("GL_") + mapName;
}
} // namespace
ModulePtr WadModule::open(const QString& path) {
    return open(storeForFile(path), path);
}
ModulePtr WadModule::open(const QByteArray& d, const QString& n) {
    return open(std::make_shared<fs::MemoryStore>(
                    reinterpret_cast<const std::uint8_t*>(d.constData()), std::size_t(d.size())),
                n);
}
ModulePtr WadModule::open(const fs::ByteStorePtr& f, const QString& n) {
    auto m = peare::makeUnique<WadModule>();
    m->file_ = f;
    m->info_.filePath = n;
    m->info_.format = ModuleFormat::WAD;
    if (!f || f->capacity() < 12) {
        m->info_.error = "Truncated WAD header";
        return ModulePtr(std::move(m));
    }
    auto h = f->readRange(0, 12);
    if (h.size() != 12) {
        m->info_.error = "Truncated WAD header";
        return ModulePtr(std::move(m));
    }
    const bool wad2 = std::memcmp(h.data(), "WAD2", 4) == 0;
    const bool wad3 = std::memcmp(h.data(), "WAD3", 4) == 0;
    const bool quakeWad = wad2 || wad3;
    if (!quakeWad && std::memcmp(h.data(), "IWAD", 4) && std::memcmp(h.data(), "PWAD", 4)) {
        m->info_.error = "Invalid WAD signature";
        return ModulePtr(std::move(m));
    }
    const quint32 countLe = le32(h.data() + 4), dirLe = le32(h.data() + 8);
    const quint32 countBe = be32(h.data() + 4), dirBe = be32(h.data() + 8);
    const bool validLe = validDoomDirectory(f, countLe, dirLe);
    const bool validBe = !quakeWad && validDoomDirectory(f, countBe, dirBe);
    if (!quakeWad && !validLe && !validBe) {
        m->info_.error = "Invalid WAD directory";
        return ModulePtr(std::move(m));
    }
    const bool bigEndian = !quakeWad && !validLe && validBe;
    const quint32 count = bigEndian ? countBe : countLe;
    const quint32 dir = bigEndian ? dirBe : dirLe;
    const quint32 entrySize = quakeWad ? 32u : 16u;
    quint64 bytes = quint64(count) * entrySize;
    if (count > 1000000 || dir > quint64(f->capacity()) || bytes > quint64(f->capacity()) - dir) {
        m->info_.error = "Invalid WAD directory";
        return ModulePtr(std::move(m));
    }
    auto table = f->readRange(dir, bytes);
    if (table.size() != bytes) {
        m->info_.error = "Truncated WAD directory";
        return ModulePtr(std::move(m));
    }
    QVector<QString> names;
    QVector<QString> upperNames;
    QVector<quint32> offsets;
    QVector<quint32> sizes;
    QVector<quint8> compressed;
    names.reserve(int(count));
    upperNames.reserve(int(count));
    offsets.reserve(int(count));
    sizes.reserve(int(count));
    compressed.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        const auto* e = table.data() + i * entrySize;
        quint32 off = wad32(e, bigEndian), sz = wad32(e + 4, bigEndian);
        bool isCompressed = false;
        if (quakeWad) {
            const quint32 unpackedSize = le32(e + 8);
            const std::uint8_t compression = e[13];
            if (off > quint64(f->capacity()) || sz > quint64(f->capacity()) - off ||
                unpackedSize > quint64(f->capacity()) || compression > 1 ||
                (compression == 0 && unpackedSize != sz)) {
                m->info_.error = QStringLiteral("Invalid Quake WAD lump %1").arg(i);
                m->resources_.clear();
                return ModulePtr(std::move(m));
            }
            names.push_back(wad2LumpName(e + 16));
        } else {
            if (off > quint64(f->capacity())) {
                m->info_.error = QStringLiteral("Invalid WAD lump %1").arg(i);
                return ModulePtr(std::move(m));
            }
            const std::uint8_t* rawName = e + 8;
            isCompressed = (rawName[0] & 0x80u) != 0;
            if (isCompressed) {
                std::uint8_t cleanName[8];
                std::memcpy(cleanName, rawName, sizeof(cleanName));
                cleanName[0] &= 0x7fu;
                names.push_back(lumpName(cleanName));
            } else {
                if (sz > quint64(f->capacity()) - off) {
                    m->info_.error = QStringLiteral("Invalid WAD lump %1").arg(i);
                    return ModulePtr(std::move(m));
                }
                names.push_back(lumpName(rawName));
            }
        }
        upperNames.push_back(names.last().toUpper());
        offsets.push_back(off);
        sizes.push_back(sz);
        compressed.push_back(isCompressed ? 1 : 0);
    }

    QVector<NamespaceRange> namespaces;
    for (int i = 0; i < upperNames.size(); ++i) {
        const NamespaceMarker marker = namespaceMarker(upperNames.at(i));
        if (!marker.valid) continue;
        if (marker.starts) {
            namespaces.push_back({i, -1, marker.key});
            continue;
        }
        bool matched = false;
        for (int range = 0; range < namespaces.size(); ++range) {
            if (namespaces.at(range).key != marker.key || namespaces.at(range).end >= 0)
                continue;
            namespaces[range].end = i;
            matched = true;
            break;
        }
        if (!matched && marker.key == QLatin1String("F"))
            namespaces.push_back({0, i, marker.key});
    }

    QVector<int> mapRoles(static_cast<int>(count), -1);
    for (int i = 0; i < names.size(); ++i) {
        const QString mapName = upperNames.at(i);
        if (i + 1 >= names.size()) continue;
        int mapEnd = -1;
        if (upperNames.at(i + 1) == QLatin1String("TEXTMAP")) {
            for (int j = i + 2; j < names.size(); ++j) {
                if (upperNames.at(j) == QLatin1String("ENDMAP")) {
                    mapEnd = j;
                    break;
                }
            }
        } else {
            QSet<QString> found;
            int j = i + 1;
            while (j < names.size() && isMapLump(upperNames.at(j), mapName)) {
                found.insert(upperNames.at(j));
                ++j;
            }
            const bool complete = found.contains(QLatin1String("THINGS")) &&
                found.contains(QLatin1String("LINEDEFS")) &&
                found.contains(QLatin1String("SIDEDEFS")) &&
                found.contains(QLatin1String("VERTEXES")) &&
                found.contains(QLatin1String("SECTORS"));
            if (complete) mapEnd = j - 1;
        }
        if (mapEnd < i + 1) continue;
        mapRoles[i] = 0;
        for (int j = i + 1; j <= mapEnd; ++j) {
            mapRoles[j] = 1;
        }
        i = mapEnd;
    }

    for (quint32 i = 0; i < count; ++i) {
        ResourceEntry r;
        r.name = names.at(int(i));
        if (quakeWad) {
            const auto* e = table.data() + i * entrySize;
            const std::uint8_t type = e[12];
            const std::uint8_t compression = e[13];
            const QString prefix = wad2 ? QStringLiteral("WAD2") : QStringLiteral("WAD3");
            r.type = prefix + (compression == 1 ? QStringLiteral("_LZSS_LUMP")
                                                 : QStringLiteral("_LUMP"));
            r.type += QStringLiteral("_TYPE_%1").arg(type);
            r.dataOffset = offsets.at(int(i));
            r.dataSize = sizes.at(int(i));
            r.baseId = int(i);
            r.format = ModuleFormat::WAD;
            r.isEmbeddedFile = r.dataSize > 0;
            r.content = std::make_shared<fs::SubStore>(f, r.dataOffset, r.dataSize);
            m->resources_.push_back(std::move(r));
            continue;
        }
        const QString& upperName = upperNames.at(int(i));
        const NamespaceMarker marker = namespaceMarker(upperName);
        QString detectedNamespace;
        for (const NamespaceRange& range : namespaces) {
            if (range.end >= 0 && range.start <= int(i) && int(i) <= range.end) {
                detectedNamespace = range.key;
                break;
            }
        }
        r.type = "WAD_LUMP";
        if (marker.valid) r.type = "WAD_MARKER";
        else if (mapRoles.at(int(i)) == 0) r.type = "WAD_MAP_HEADER";
        else if (mapRoles.at(int(i)) == 1) r.type = "WAD_MAP_LUMP";
        else if (upperName == QLatin1String("PLAYPAL")) r.type = "WAD_PALETTE";
        else if (upperName == QLatin1String("PNAMES")) r.type = "WAD_PNAMES";
        else if (upperName == QLatin1String("TEXTURE1") || upperName == QLatin1String("TEXTURE2"))
            r.type = "WAD_TEXTUREX";
        else if (detectedNamespace == QLatin1String("P")) r.type = "WAD_DOOM_PATCH";
        else if (detectedNamespace == QLatin1String("S")) r.type = "WAD_DOOM_SPRITE";
        if (r.name.isEmpty()) r.name = QStringLiteral("LUMP_%1").arg(i);
        r.dataOffset = offsets.at(int(i));
        r.dataSize = sizes.at(int(i));
        r.baseId = int(i);
        r.format = ModuleFormat::WAD;
        r.isEmbeddedFile = r.dataSize > 0 && r.type == QLatin1String("WAD_LUMP");
        if (!quakeWad && compressed.at(int(i))) {
            quint64 packedEnd = dir;
            for (quint32 candidate : offsets) {
                if (candidate > offsets.at(int(i)) && candidate < packedEnd)
                    packedEnd = candidate;
            }
            if (packedEnd < offsets.at(int(i))) {
                m->info_.error = QStringLiteral("Invalid compressed WAD lump %1").arg(i);
                m->resources_.clear();
                return ModulePtr(std::move(m));
            }
            const std::vector<std::uint8_t> packed = f->readRange(
                offsets.at(int(i)), static_cast<std::int64_t>(packedEnd - offsets.at(int(i))));
            std::vector<std::uint8_t> unpacked;
            const bool d64Lump = upperName.startsWith(QLatin1String("MAP")) ||
                upperName.startsWith(QLatin1String("DEMO")) ||
                mapRoles.at(int(i)) >= 0 || detectedNamespace == QLatin1String("T");
            bool decoded = d64Lump && decodeD64(packed, sizes.at(int(i)), &unpacked);
            if (!decoded) decoded = decodeJaguarLzss(packed, sizes.at(int(i)), &unpacked);
            if (!decoded) {
                m->info_.error = QStringLiteral("Invalid compressed WAD lump %1").arg(i);
                m->resources_.clear();
                return ModulePtr(std::move(m));
            }
            r.content = std::make_shared<fs::MemoryStore>(std::move(unpacked));
        } else {
            r.content = std::make_shared<fs::SubStore>(f, r.dataOffset, r.dataSize);
        }
        m->resources_.push_back(std::move(r));
    }
    if (quakeWad) {
        m->info_.description = QStringLiteral("Quake WAD%1 archive — %2 lumps")
            .arg(wad2 ? 2 : 3).arg(count);
    } else if (bigEndian) {
        m->info_.description = QStringLiteral("Atari Jaguar Doom WAD — %1 lumps").arg(count);
    } else {
        m->info_.description = QStringLiteral("%1 — %2 lumps")
            .arg(std::memcmp(h.data(), "IWAD", 4) ? "Doom patch WAD (PWAD)"
                                                  : "Doom internal WAD (IWAD)")
            .arg(count);
    }
    return ModulePtr(std::move(m));
}
} // namespace peare
