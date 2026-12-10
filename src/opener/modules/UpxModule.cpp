#include "UpxModule.h"

#include "../compression/LzmaDecoder.h"
#include "../compression/UpxNrvDecoder.h"

#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace peare {
namespace {

const std::size_t kMaxUpxBuffer = std::size_t(512) * 1024 * 1024;

std::uint16_t le16(const QByteArray& data, std::size_t offset)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const QByteArray& data, std::size_t offset)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint32_t le32(const std::vector<std::uint8_t>& data, std::size_t offset)
{
    return std::uint32_t(data[offset]) | (std::uint32_t(data[offset + 1]) << 8) |
           (std::uint32_t(data[offset + 2]) << 16) | (std::uint32_t(data[offset + 3]) << 24);
}

std::uint32_t adler32(const unsigned char* data, std::size_t size)
{
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (std::size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

struct PeLayout {
    struct Section {
        std::uint32_t virtualAddress = 0;
        std::uint32_t rawSize = 0;
        std::uint32_t rawOffset = 0;
    };
    std::size_t peOffset = 0;
    std::size_t optionalOffset = 0;
    std::size_t sectionsOffset = 0;
    std::uint16_t sectionCount = 0;
    std::uint16_t optionalSize = 0;
    std::uint16_t optionalMagic = 0;
    std::uint32_t formatId = 0;
    std::size_t upxHeaderOffset = 0;
    std::size_t upxSectionEnd = 0;
    std::vector<Section> sections;
};

bool parsePeLayout(const QByteArray& data, PeLayout* layout)
{
    if (!layout || data.size() < 0x40 || data.left(2) != QByteArrayLiteral("MZ")) return false;
    const std::uint32_t peOffset = le32(data, 0x3c);
    if (peOffset > std::uint32_t(data.size()) || std::uint64_t(peOffset) + 24 > std::uint64_t(data.size()) ||
        le32(data, peOffset) != 0x00004550u) return false;
    const std::uint16_t machine = le16(data, peOffset + 4);
    const std::uint16_t sectionCount = le16(data, peOffset + 6);
    const std::uint16_t optionalSize = le16(data, peOffset + 20);
    const std::size_t optionalOffset = std::size_t(peOffset) + 24;
    const std::size_t sectionsOffset = optionalOffset + optionalSize;
    if (!sectionCount || sectionCount > 96 || sectionsOffset > std::size_t(data.size()) ||
        std::uint64_t(sectionsOffset) + std::uint64_t(sectionCount) * 40 > std::uint64_t(data.size()) ||
        optionalSize < 64) return false;
    const std::uint16_t magic = le16(data, optionalOffset);
    if ((magic == 0x10b && machine != 0x014c) ||
        (magic == 0x20b && machine != 0x8664) ||
        (magic != 0x10b && magic != 0x20b)) return false;

    layout->peOffset = peOffset;
    layout->optionalOffset = optionalOffset;
    layout->sectionsOffset = sectionsOffset;
    layout->sectionCount = sectionCount;
    layout->optionalSize = optionalSize;
    layout->optionalMagic = magic;
    layout->formatId = magic == 0x10b ? 9 : 36;
    layout->sections.clear();
    layout->sections.reserve(sectionCount);
    bool foundUpx = false;

    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = sectionsOffset + std::size_t(i) * 40;
        PeLayout::Section parsed;
        parsed.virtualAddress = le32(data, section + 12);
        parsed.rawSize = le32(data, section + 16);
        parsed.rawOffset = le32(data, section + 20);
        layout->sections.push_back(parsed);
        if (foundUpx || std::memcmp(data.constData() + section, "UPX1", 4) != 0) continue;
        const std::uint32_t rawSize = parsed.rawSize;
        const std::uint32_t rawOffset = parsed.rawOffset;
        if (std::uint64_t(rawOffset) + rawSize > std::uint64_t(data.size())) return false;
        const std::size_t scanStart = rawOffset >= 64 ? rawOffset - 64 : rawOffset;
        const std::size_t sectionEnd = std::size_t(rawOffset) + rawSize;
        const int signature = data.indexOf(QByteArrayLiteral("UPX!"), int(scanStart));
        if (signature < 0 || std::size_t(signature) >= sectionEnd) continue;
        layout->upxHeaderOffset = std::size_t(signature);
        layout->upxSectionEnd = std::size_t(rawOffset) + rawSize;
        foundUpx = true;
    }
    return foundUpx;
}

bool decodeCompactLzma(const unsigned char* input, std::size_t inputSize,
                       std::size_t outputSize, std::vector<std::uint8_t>* output)
{
    if (!input || inputSize < 2) return false;
    const unsigned pb = input[0] & 7u;
    const unsigned lcLpSum = input[0] >> 3;
    const unsigned lc = input[1] & 15u;
    const unsigned lp = input[1] >> 4;
    if (pb > 4 || lc > 8 || lp > 4 || lc + lp != lcLpSum) return false;
    const unsigned property = lc + 9u * lp + 45u * pb;
    if (property >= 225u) return false;

    const std::uint32_t dictionary = std::uint32_t(std::max<std::size_t>(1u << 20, outputSize));
    const unsigned char properties[5] = {
        static_cast<unsigned char>(property),
        static_cast<unsigned char>(dictionary),
        static_cast<unsigned char>(dictionary >> 8),
        static_cast<unsigned char>(dictionary >> 16),
        static_cast<unsigned char>(dictionary >> 24)
    };
    return compression::decodeLzmaRaw(input + 2, inputSize - 2, properties,
                                      sizeof(properties), outputSize, output);
}

bool applyFilter49(std::vector<std::uint8_t>* image, std::size_t codeOffset,
                   std::size_t codeSize, unsigned cto)
{
    if (!image || cto > 255 || codeOffset > image->size() ||
        codeSize > image->size() - codeOffset) return false;
    const std::uint32_t marker = std::uint32_t(cto) << 24;
    std::size_t i = codeOffset;
    const std::size_t end = codeOffset + codeSize;
    while (i < end) {
        std::size_t operand = 0;
        if (((*image)[i] == 0xe8 || (*image)[i] == 0xe9) && i + 5 <= end &&
            (*image)[i + 1] == cto) {
            operand = i + 1;
        } else if ((*image)[i] == 0x0f && i + 6 <= end &&
                   ((*image)[i + 1] & 0xf0) == 0x80 && (*image)[i + 2] == cto) {
            operand = i + 2;
        }
        if (operand) {
            const std::uint32_t encoded = (std::uint32_t((*image)[operand]) << 24) |
                (std::uint32_t((*image)[operand + 1]) << 16) |
                (std::uint32_t((*image)[operand + 2]) << 8) |
                std::uint32_t((*image)[operand + 3]);
            const std::uint32_t decoded = encoded - marker - std::uint32_t(operand - codeOffset);
            (*image)[operand] = static_cast<std::uint8_t>(decoded);
            (*image)[operand + 1] = static_cast<std::uint8_t>(decoded >> 8);
            (*image)[operand + 2] = static_cast<std::uint8_t>(decoded >> 16);
            (*image)[operand + 3] = static_cast<std::uint8_t>(decoded >> 24);
        }
        ++i;
    }
    return true;
}

bool imageOffsetForRva(std::uint32_t rva, std::uint32_t firstRva,
                       std::size_t length, std::size_t imageSize,
                       std::size_t* offset)
{
    if (!offset || rva < firstRva) return false;
    const std::uint64_t position = std::uint64_t(rva) - firstRva;
    if (position > imageSize || length > imageSize - std::size_t(position)) return false;
    *offset = std::size_t(position);
    return true;
}

void put16(std::vector<std::uint8_t>* data, std::size_t offset, std::uint16_t value)
{
    (*data)[offset] = static_cast<std::uint8_t>(value);
    (*data)[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put32(std::vector<std::uint8_t>* data, std::size_t offset, std::uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        (*data)[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
}

bool readBoundedString(const std::vector<std::uint8_t>& data, std::size_t offset,
                       std::size_t limit, std::string* value)
{
    if (!value || offset >= data.size() || limit > data.size()) return false;
    const std::size_t end = std::min(limit, data.size());
    std::size_t cursor = offset;
    while (cursor < end && data[cursor]) ++cursor;
    if (cursor == end) return false;
    value->assign(reinterpret_cast<const char*>(data.data() + offset), cursor - offset);
    return true;
}

bool readBoundedString(const QByteArray& data, std::size_t offset,
                       std::size_t limit, std::string* value)
{
    if (!value || offset >= std::size_t(data.size()) || limit > std::size_t(data.size())) return false;
    std::size_t end = std::min(limit, std::size_t(data.size()));
    std::size_t cursor = offset;
    while (cursor < end && data.at(int(cursor))) ++cursor;
    if (cursor == end) return false;
    value->assign(data.constData() + offset, cursor - offset);
    return true;
}

struct ImportedFunction {
    unsigned kind = 0;
    std::uint16_t ordinal = 0;
    std::uint32_t sourceThunkOffset = 0;
    std::string name;
};

struct ImportedLibrary {
    std::string name;
    std::uint32_t thunkRva = 0;
    std::uint32_t nameRva = 0;
    std::vector<ImportedFunction> functions;
};

bool restoreImports(const QByteArray& packed, const PeLayout& layout,
                    std::vector<std::uint8_t>* image, std::uint32_t firstRva,
                    std::size_t savedOptionalOffset, std::uint16_t optionalSize,
                    std::size_t savedSectionsEnd, QString* error)
{
    const std::size_t directoryOffset = layout.optionalMagic == 0x10b ? 96 : 112;
    if (directoryOffset + 16 > optionalSize) return true;
    const std::uint32_t importRva =
        std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 8]) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 9]) << 8) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 10]) << 16) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 11]) << 24);
    const std::uint32_t importSize =
        std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 12]) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 13]) << 8) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 14]) << 16) |
        (std::uint32_t((*image)[savedOptionalOffset + directoryOffset + 15]) << 24);
    if (!importRva || importSize <= 20) return true;
    if (layout.sections.size() < 3) return true;
    if (savedSectionsEnd > image->size() ||
        image->size() - savedSectionsEnd < 8) {
        *error = QStringLiteral("UPX import metadata is truncated");
        return false;
    }

    const std::uint32_t importDataOffset = le32(*image, savedSectionsEnd);
    const std::uint32_t namesRva = le32(*image, savedSectionsEnd + 4);
    const PeLayout::Section& packedImportSection = layout.sections[2];
    const std::uint32_t packedImportRva = le32(packed, layout.optionalOffset + directoryOffset + 8);
    if (packedImportRva < packedImportSection.virtualAddress ||
        std::uint64_t(packedImportRva - packedImportSection.virtualAddress) > packedImportSection.rawSize ||
        std::uint64_t(packedImportSection.rawOffset) + packedImportSection.rawSize > std::uint64_t(packed.size())) {
        *error = QStringLiteral("UPX packed import section is invalid");
        return false;
    }

    const std::size_t packedImportBase = packedImportSection.rawOffset +
        (packedImportRva - packedImportSection.virtualAddress);
    const std::size_t importData = importDataOffset;
    if (importData > image->size() || image->size() - importData < 4) {
        *error = QStringLiteral("UPX compact import table is invalid");
        return false;
    }

    std::vector<ImportedLibrary> libraries;
    std::size_t cursor = importData;
    std::size_t dllBytes = 0;
    while (cursor <= image->size() && image->size() - cursor >= 4 && le32(*image, cursor) != 0) {
        if (libraries.size() == 65535 || image->size() - cursor < 8) {
            *error = QStringLiteral("UPX compact import descriptor is truncated");
            return false;
        }
        const std::uint32_t dllOffset = le32(*image, cursor);
        ImportedLibrary library;
        library.thunkRva = le32(*image, cursor + 4) + firstRva;
        const std::uint64_t dllPosition = std::uint64_t(packedImportBase) + dllOffset;
        const std::size_t packedSectionEnd = std::size_t(packedImportSection.rawOffset) + packedImportSection.rawSize;
        if (dllPosition > packedSectionEnd ||
            !readBoundedString(packed, std::size_t(dllPosition), packedSectionEnd, &library.name)) {
            *error = QStringLiteral("UPX imported DLL name is outside its packed section");
            return false;
        }
        dllBytes += library.name.size() + 1;
        cursor += 8;
        bool terminated = false;
        while (cursor < image->size()) {
            const unsigned tag = (*image)[cursor++];
            if (!tag) { terminated = true; break; }
            ImportedFunction function;
            function.kind = tag;
            if (tag == 1) {
                if (!readBoundedString(*image, cursor, image->size(), &function.name)) {
                    *error = QStringLiteral("UPX imported function name is unterminated");
                    return false;
                }
                cursor += function.name.size() + 1;
            } else if (tag == 0xff) {
                if (image->size() - cursor < 2) {
                    *error = QStringLiteral("UPX imported ordinal is truncated");
                    return false;
                }
                function.ordinal = std::uint16_t((*image)[cursor]) |
                    (std::uint16_t((*image)[cursor + 1]) << 8);
                cursor += 2;
            } else {
                if (image->size() - cursor < 4) {
                    *error = QStringLiteral("UPX imported thunk reference is truncated");
                    return false;
                }
                function.sourceThunkOffset = le32(*image, cursor);
                cursor += 4;
            }
            library.functions.push_back(std::move(function));
            if (library.functions.size() > 65535) {
                *error = QStringLiteral("UPX imported function table exceeds its limit");
                return false;
            }
        }
        if (!terminated) {
            *error = QStringLiteral("UPX compact import table has no descriptor terminator");
            return false;
        }
        libraries.push_back(std::move(library));
    }
    if (cursor > image->size() || image->size() - cursor < 4 || libraries.empty()) {
        *error = QStringLiteral("UPX compact import table has no terminator");
        return false;
    }

    const std::size_t descriptorCount = libraries.size();
    const std::size_t descriptorTableSize = (descriptorCount + 1) * 20;
    std::size_t descriptors = 0;
    if (!imageOffsetForRva(importRva, firstRva, descriptorTableSize, image->size(), &descriptors)) {
        *error = QStringLiteral("UPX restored import directory is outside the image");
        return false;
    }
    std::size_t dllCursor = 0;
    std::size_t namesCursor = 0;
    std::size_t namesBase = 0;
    const bool separateNames = namesRva != 0;
    if (separateNames) {
        dllBytes = (dllBytes + 1) & ~std::size_t(1);
        std::size_t namesEnd = 0;
        if (!imageOffsetForRva(namesRva, firstRva, dllBytes, image->size(), &namesBase)) {
            *error = QStringLiteral("UPX restored import names exceed the image");
            return false;
        }
        namesCursor = namesBase + dllBytes;
        namesEnd = namesCursor;
        for (const ImportedLibrary& library : libraries)
            for (const ImportedFunction& function : library.functions)
                if (function.kind == 1) {
                    if (namesEnd & 1) ++namesEnd;
                    if (namesEnd > image->size() || image->size() - namesEnd < 2 ||
                        function.name.size() + 1 > image->size() - namesEnd - 2) {
                        *error = QStringLiteral("UPX restored function names exceed the image");
                        return false;
                    }
                    namesEnd += 2 + function.name.size() + 1;
                }
        if (namesEnd > image->size()) {
            *error = QStringLiteral("UPX restored import names exceed the image");
            return false;
        }
    }

    const std::uint64_t ordinalMask = layout.optionalMagic == 0x10b
        ? UINT64_C(0x80000000) : UINT64_C(0x8000000000000000);
    const std::size_t thunkWidth = layout.optionalMagic == 0x10b ? 4 : 8;
    for (std::size_t i = 0; i < libraries.size(); ++i) {
        ImportedLibrary& library = libraries[i];
        const std::size_t descriptor = descriptors + i * 20;
        std::size_t thunk = 0;
        if (!imageOffsetForRva(library.thunkRva, firstRva,
                               (library.functions.size() + 1) * thunkWidth,
                               image->size(), &thunk)) {
            *error = QStringLiteral("UPX restored import address table exceeds the image");
            return false;
        }
        if (separateNames) {
            const std::size_t dllOffset = namesBase + dllCursor;
            std::memcpy(image->data() + dllOffset, library.name.c_str(), library.name.size() + 1);
            library.nameRva = namesRva + static_cast<std::uint32_t>(dllCursor);
        } else {
            const std::uint32_t oldNameRva = le32(*image, descriptor + 12);
            std::size_t nameOffset = 0;
            if (!imageOffsetForRva(oldNameRva, firstRva, library.name.size() + 1,
                                   image->size(), &nameOffset)) {
                *error = QStringLiteral("UPX original DLL name location is invalid");
                return false;
            }
            std::memcpy(image->data() + nameOffset, library.name.c_str(), library.name.size() + 1);
            library.nameRva = oldNameRva;
        }
        dllCursor += library.name.size() + 1;
        put32(image, descriptor + 12, library.nameRva);
        put32(image, descriptor + 16, library.thunkRva);
        for (std::size_t j = 0; j < library.functions.size(); ++j) {
            const ImportedFunction& function = library.functions[j];
            const std::size_t thunkOffset = thunk + j * thunkWidth;
            std::uint64_t value = 0;
            if (function.kind == 1) {
                if (separateNames) {
                    if (namesCursor & 1) ++namesCursor;
                    value = std::uint64_t(firstRva) + namesCursor;
                    put16(image, namesCursor, 0);
                    std::memcpy(image->data() + namesCursor + 2, function.name.c_str(), function.name.size() + 1);
                    namesCursor += 2 + function.name.size() + 1;
                } else {
                    value = thunkWidth == 4 ? le32(*image, thunkOffset) :
                        (std::uint64_t(le32(*image, thunkOffset)) |
                         (std::uint64_t(le32(*image, thunkOffset + 4)) << 32));
                    std::size_t nameOffset = 0;
                    if (!imageOffsetForRva(std::uint32_t(value), firstRva,
                            function.name.size() + 3, image->size(), &nameOffset)) {
                        *error = QStringLiteral("UPX original function name location is invalid");
                        return false;
                    }
                    put16(image, nameOffset, 0);
                    std::memcpy(image->data() + nameOffset + 2, function.name.c_str(), function.name.size() + 1);
                }
            } else if (function.kind == 0xff) {
                value = ordinalMask | function.ordinal;
            } else {
                const std::size_t inputEnd = std::size_t(packedImportSection.rawOffset) + packedImportSection.rawSize;
                const std::uint64_t inputThunk = std::uint64_t(packedImportBase) + function.sourceThunkOffset;
                if (inputThunk > inputEnd || thunkWidth > inputEnd - inputThunk) {
                    *error = QStringLiteral("UPX original thunk reference exceeds its packed section");
                    return false;
                }
                value = thunkWidth == 4
                    ? le32(packed, std::size_t(inputThunk))
                    : (std::uint64_t(le32(packed, std::size_t(inputThunk))) |
                       (std::uint64_t(le32(packed, std::size_t(inputThunk + 4))) << 32));
            }
            if (thunkWidth == 4) {
                if (value > UINT32_MAX) {
                    *error = QStringLiteral("UPX x86 import value exceeds 32 bits");
                    return false;
                }
                put32(image, thunkOffset, static_cast<std::uint32_t>(value));
            } else {
                put32(image, thunkOffset, static_cast<std::uint32_t>(value));
                put32(image, thunkOffset + 4, static_cast<std::uint32_t>(value >> 32));
            }
        }
        std::fill(image->begin() + thunk + library.functions.size() * thunkWidth,
                  image->begin() + thunk + (library.functions.size() + 1) * thunkWidth, 0);
    }
    return true;
}

bool restoreRelocations(std::vector<std::uint8_t>* image,
                        std::size_t savedOptionalOffset, std::uint16_t optionalSize,
                        std::size_t metadataOffset, std::uint32_t firstRva,
                        std::uint16_t optionalMagic, QString* error)
{
    const std::size_t directoryOffset = optionalMagic == 0x10b ? 96 : 112;
    const std::size_t imageBaseOffset = optionalMagic == 0x10b ? 28 : 24;
    if (directoryOffset + 48 > optionalSize || imageBaseOffset + (optionalMagic == 0x10b ? 4 : 8) > optionalSize)
        return true;
    const std::uint32_t relocRva = le32(*image, savedOptionalOffset + directoryOffset + 5 * 8);
    const std::uint32_t relocSize = le32(*image, savedOptionalOffset + directoryOffset + 5 * 8 + 4);
    const std::uint16_t characteristics = std::uint16_t((*image)[savedOptionalOffset - 2]) |
        (std::uint16_t((*image)[savedOptionalOffset - 1]) << 8);
    if (!relocRva || !relocSize || (characteristics & 1u)) return true;
    if (metadataOffset > image->size() || image->size() - metadataOffset < 4) {
        *error = QStringLiteral("UPX relocation metadata is truncated");
        return false;
    }
    const std::uint32_t relocData = le32(*image, metadataOffset);
    if (!relocData) return true;
    if (relocData >= image->size()) {
        *error = QStringLiteral("UPX compressed relocation table is outside the image");
        return false;
    }
    const std::uint64_t imageBase = optionalMagic == 0x10b
        ? le32(*image, savedOptionalOffset + imageBaseOffset)
        : (std::uint64_t(le32(*image, savedOptionalOffset + imageBaseOffset)) |
           (std::uint64_t(le32(*image, savedOptionalOffset + imageBaseOffset + 4)) << 32));
    const std::size_t width = optionalMagic == 0x10b ? 4 : 8;
    const std::uint64_t relocationBase = imageBase + firstRva;
    std::size_t cursor = relocData;
    std::uint32_t position = UINT32_MAX - 3u;
    std::size_t count = 0;
    std::vector<std::uint32_t> relocationOffsets;
    while (cursor < image->size() && (*image)[cursor]) {
        const unsigned lead = (*image)[cursor++];
        std::uint32_t delta = 0;
        if (lead < 0xf0) {
            delta = lead;
        } else {
            if (image->size() - cursor < 2) {
                *error = QStringLiteral("UPX compressed relocation delta is truncated");
                return false;
            }
            delta = ((lead & 0x0fu) << 16) |
                (std::uint32_t((*image)[cursor]) | (std::uint32_t((*image)[cursor + 1]) << 8));
            cursor += 2;
            if (!delta) {
                if (image->size() - cursor < 4) {
                    *error = QStringLiteral("UPX extended relocation delta is truncated");
                    return false;
                }
                delta = le32(*image, cursor);
                cursor += 4;
            }
        }
        if (delta < 4 || (count && delta > UINT32_MAX - position)) {
            *error = QStringLiteral("UPX compressed relocation delta is invalid");
            return false;
        }
        position += delta;
        if (position > image->size() || width > image->size() - position || ++count > image->size() / 4) {
            *error = QStringLiteral("UPX relocation target exceeds the decompressed image");
            return false;
        }
        std::reverse(image->begin() + position, image->begin() + position + width);
        std::uint64_t value = le32(*image, position);
        if (width == 8) value |= std::uint64_t(le32(*image, position + 4)) << 32;
        value += relocationBase;
        put32(image, position, static_cast<std::uint32_t>(value));
        if (width == 8) put32(image, position + 4, static_cast<std::uint32_t>(value >> 32));
        relocationOffsets.push_back(position);
    }
    if (cursor >= image->size() || (*image)[cursor] != 0) {
        *error = QStringLiteral("UPX compressed relocation table has no terminator");
        return false;
    }

    std::size_t relocationDirectory = 0;
    if (!imageOffsetForRva(relocRva, firstRva, relocSize, image->size(), &relocationDirectory)) {
        *error = QStringLiteral("UPX restored relocation directory exceeds the image");
        return false;
    }
    std::fill(image->begin() + relocationDirectory,
              image->begin() + relocationDirectory + relocSize, 0);
    const unsigned relocationType = width == 4 ? 3 : 10;
    std::size_t output = relocationDirectory;
    for (std::size_t i = 0; i < relocationOffsets.size();) {
        const std::uint64_t firstTarget = std::uint64_t(firstRva) + relocationOffsets[i];
        if (firstTarget > UINT32_MAX) {
            *error = QStringLiteral("UPX relocation RVA exceeds 32 bits");
            return false;
        }
        const std::uint32_t page = static_cast<std::uint32_t>(firstTarget) & ~0xfffu;
        std::size_t end = i;
        while (end < relocationOffsets.size() &&
               ((std::uint64_t(firstRva) + relocationOffsets[end]) & ~UINT64_C(0xfff)) == page)
            ++end;
        const std::size_t entries = end - i;
        const std::size_t blockSize = 8 + ((entries + (entries & 1u)) * 2);
        if (output > relocationDirectory + relocSize ||
            blockSize > relocationDirectory + relocSize - output) {
            *error = QStringLiteral("UPX rebuilt relocation directory exceeds its section");
            return false;
        }
        put32(image, output, page);
        put32(image, output + 4, static_cast<std::uint32_t>(blockSize));
        for (std::size_t j = i; j < end; ++j) {
            const std::uint32_t target = firstRva + relocationOffsets[j];
            put16(image, output + 8 + (j - i) * 2,
                  static_cast<std::uint16_t>((relocationType << 12) | (target & 0xfffu)));
        }
        output += blockSize;
        i = end;
    }
    const std::uint32_t restoredSize = static_cast<std::uint32_t>(output - relocationDirectory);
    put32(image, savedOptionalOffset + directoryOffset + 5 * 8 + 4, restoredSize);
    return true;
}

bool packedRvaToFileOffset(const PeLayout& layout, std::uint32_t rva,
                           std::size_t length, std::size_t fileSize,
                           std::size_t* offset)
{
    for (const PeLayout::Section& section : layout.sections) {
        if (rva < section.virtualAddress) continue;
        const std::uint64_t delta = std::uint64_t(rva) - section.virtualAddress;
        if (delta > section.rawSize || length > section.rawSize - std::size_t(delta)) continue;
        const std::uint64_t position = std::uint64_t(section.rawOffset) + delta;
        if (position > fileSize || length > fileSize - std::size_t(position)) return false;
        *offset = std::size_t(position);
        return true;
    }
    return false;
}

bool savedRvaToFileOffset(const std::vector<std::uint8_t>& decoded,
                          std::size_t sectionTable, std::uint16_t sectionCount,
                          std::uint32_t rva, std::size_t length,
                          std::size_t imageSize, std::size_t* offset)
{
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = sectionTable + std::size_t(i) * 40;
        const std::uint32_t virtualSize = le32(decoded, section + 8);
        const std::uint32_t sectionRva = le32(decoded, section + 12);
        const std::uint32_t rawSize = le32(decoded, section + 16);
        const std::uint32_t rawOffset = le32(decoded, section + 20);
        if (rva < sectionRva) continue;
        const std::uint64_t delta = std::uint64_t(rva) - sectionRva;
        if (delta > rawSize || length > rawSize - std::size_t(delta) ||
            delta > std::max(virtualSize, rawSize)) continue;
        const std::uint64_t position = std::uint64_t(rawOffset) + delta;
        if (position > imageSize || length > imageSize - std::size_t(position)) return false;
        *offset = std::size_t(position);
        return true;
    }
    return false;
}

bool restoreExports(const QByteArray& packed, const PeLayout& layout,
                    std::size_t savedOptionalOffset, std::uint16_t optionalSize,
                    std::uint16_t sectionCount,
                    std::vector<std::uint8_t>* image, QString* error)
{
    const std::size_t directories = layout.optionalMagic == 0x10b ? 96 : 112;
    if (directories + 8 > optionalSize) return true;
    const std::uint32_t exportRva = le32(*image, savedOptionalOffset + directories);
    const std::uint32_t exportSize = le32(*image, savedOptionalOffset + directories + 4);
    if (!exportRva || !exportSize) return true;
    const std::uint32_t packedRva = le32(packed, layout.optionalOffset + directories);
    const std::uint32_t packedSize = le32(packed, layout.optionalOffset + directories + 4);
    if (!packedRva || packedSize < 40) {
        *error = QStringLiteral("UPX packed export directory is missing or truncated");
        return false;
    }

    std::size_t packedHeader = 0;
    if (!packedRvaToFileOffset(layout, packedRva, 40, packed.size(), &packedHeader)) {
        *error = QStringLiteral("UPX packed export directory is outside its section");
        return false;
    }
    std::size_t packedStart = 0;
    std::size_t packedLimit = 0;
    bool foundSection = false;
    for (const PeLayout::Section& section : layout.sections) {
        if (packedRva < section.virtualAddress) continue;
        const std::uint64_t delta = std::uint64_t(packedRva) - section.virtualAddress;
        if (delta >= section.rawSize) continue;
        packedStart = section.rawOffset;
        packedLimit = std::size_t(section.rawOffset) + section.rawSize;
        foundSection = true;
        break;
    }
    if (!foundSection || packedHeader > packedLimit || packedHeader < packedStart ||
        packedSize > packedLimit - packedHeader) {
        *error = QStringLiteral("UPX packed export directory exceeds its section");
        return false;
    }

    const std::uint32_t functionCount = le32(packed, packedHeader + 20);
    const std::uint32_t nameCount = le32(packed, packedHeader + 24);
    const std::uint32_t functionsRva = le32(packed, packedHeader + 28);
    const std::uint32_t namesRva = le32(packed, packedHeader + 32);
    const std::uint32_t ordinalsRva = le32(packed, packedHeader + 36);
    if (functionCount > 1000000u || nameCount > functionCount ||
        std::uint64_t(functionCount) * 4 > packedSize ||
        std::uint64_t(nameCount) * 4 > packedSize ||
        std::uint64_t(nameCount) * 2 > packedSize) {
        *error = QStringLiteral("UPX packed export table dimensions are invalid");
        return false;
    }

    const auto packedOffset = [&](std::uint32_t rva, std::size_t length,
                                  std::size_t* offset) -> bool {
        if (!packedRvaToFileOffset(layout, rva, length, packed.size(), offset)) return false;
        return *offset >= packedStart && *offset <= packedLimit &&
               length <= packedLimit - *offset;
    };
    std::size_t functionsOffset = 0;
    std::size_t namesOffset = 0;
    std::size_t ordinalsOffset = 0;
    if ((functionCount && (!functionsRva || !packedOffset(functionsRva,
            std::size_t(functionCount) * 4, &functionsOffset))) ||
        (nameCount && (!namesRva || !ordinalsRva ||
            !packedOffset(namesRva, std::size_t(nameCount) * 4, &namesOffset) ||
            !packedOffset(ordinalsRva, std::size_t(nameCount) * 2, &ordinalsOffset)))) {
        *error = QStringLiteral("UPX packed export tables are outside their section");
        return false;
    }

    std::string libraryName;
    const std::uint32_t packedNameRva = le32(packed, packedHeader + 12);
    std::size_t libraryNameOffset = 0;
    if (!packedNameRva || !packedOffset(packedNameRva, 1, &libraryNameOffset) ||
        !readBoundedString(packed, libraryNameOffset, packedLimit, &libraryName)) {
        *error = QStringLiteral("UPX packed export module name is invalid");
        return false;
    }

    std::vector<std::uint32_t> functions(functionCount);
    std::vector<std::uint16_t> ordinals(nameCount);
    std::vector<std::string> names(nameCount);
    std::vector<std::string> forwarders(functionCount);
    const std::uint64_t packedEnd = std::uint64_t(packedRva) + packedSize;
    for (std::uint32_t i = 0; i < functionCount; ++i) {
        functions[i] = le32(packed, functionsOffset + std::size_t(i) * 4);
        if (functions[i] >= packedRva && std::uint64_t(functions[i]) < packedEnd) {
            std::size_t forwardOffset = 0;
            if (!packedOffset(functions[i], 1, &forwardOffset) ||
                !readBoundedString(packed, forwardOffset, packedLimit, &forwarders[i])) {
                *error = QStringLiteral("UPX packed export forwarder is invalid");
                return false;
            }
        }
    }
    for (std::uint32_t i = 0; i < nameCount; ++i) {
        ordinals[i] = le16(packed, ordinalsOffset + std::size_t(i) * 2);
        if (ordinals[i] >= functionCount) {
            *error = QStringLiteral("UPX packed export ordinal is invalid");
            return false;
        }
        const std::uint32_t nameRva = le32(packed, namesOffset + std::size_t(i) * 4);
        std::size_t nameOffset = 0;
        if (!packedOffset(nameRva, 1, &nameOffset) ||
            !readBoundedString(packed, nameOffset, packedLimit, &names[i])) {
            *error = QStringLiteral("UPX packed export name is invalid");
            return false;
        }
    }

    std::vector<std::uint8_t> rebuilt(40, 0);
    std::memcpy(rebuilt.data(), packed.constData() + packedHeader, 40);
    const auto append32 = [&](std::size_t field, const std::vector<std::uint8_t>& bytes) -> bool {
        if (rebuilt.size() > UINT32_MAX - exportRva ||
            bytes.size() > UINT32_MAX - exportRva - rebuilt.size()) return false;
        put32(&rebuilt, field, exportRva + static_cast<std::uint32_t>(rebuilt.size()));
        rebuilt.insert(rebuilt.end(), bytes.begin(), bytes.end());
        return true;
    };
    std::vector<std::uint8_t> table;
    table.resize(std::size_t(functionCount) * 4);
    if (!append32(28, table)) {
        *error = QStringLiteral("UPX restored export directory exceeds its address space");
        return false;
    }
    table.assign(std::size_t(nameCount) * 4, 0);
    if (!append32(32, table)) {
        *error = QStringLiteral("UPX restored export directory exceeds its address space");
        return false;
    }
    table.assign(std::size_t(nameCount) * 2, 0);
    if (!append32(36, table)) {
        *error = QStringLiteral("UPX restored export directory exceeds its address space");
        return false;
    }
    put32(&rebuilt, 12, exportRva + static_cast<std::uint32_t>(rebuilt.size()));
    rebuilt.insert(rebuilt.end(), libraryName.begin(), libraryName.end());
    rebuilt.push_back(0);
    std::vector<std::uint32_t> rebuiltNames(nameCount);
    for (std::uint32_t i = 0; i < nameCount; ++i) {
        if (rebuilt.size() > UINT32_MAX - exportRva) {
            *error = QStringLiteral("UPX restored export directory exceeds its address space");
            return false;
        }
        rebuiltNames[i] = exportRva + static_cast<std::uint32_t>(rebuilt.size());
        rebuilt.insert(rebuilt.end(), names[i].begin(), names[i].end());
        rebuilt.push_back(0);
    }
    std::vector<std::uint32_t> rebuiltForwarders(functionCount, 0);
    for (std::uint32_t i = 0; i < functionCount; ++i) {
        if (forwarders[i].empty()) continue;
        if (rebuilt.size() > UINT32_MAX - exportRva) {
            *error = QStringLiteral("UPX restored export directory exceeds its address space");
            return false;
        }
        rebuiltForwarders[i] = exportRva + static_cast<std::uint32_t>(rebuilt.size());
        rebuilt.insert(rebuilt.end(), forwarders[i].begin(), forwarders[i].end());
        rebuilt.push_back(0);
    }
    {
        std::size_t cursor = 40;
        for (std::uint32_t i = 0; i < functionCount; ++i, cursor += 4)
            put32(&rebuilt, cursor, rebuiltForwarders[i] ? rebuiltForwarders[i] : functions[i]);
        for (std::uint32_t i = 0; i < nameCount; ++i, cursor += 4)
            put32(&rebuilt, cursor, rebuiltNames[i]);
        for (std::uint32_t i = 0; i < nameCount; ++i, cursor += 2)
            put16(&rebuilt, cursor, ordinals[i]);
    }
    {
        std::size_t outputOffset = 0;
        if (!savedRvaToFileOffset(*image, layout.sectionsOffset, sectionCount,
                exportRva, rebuilt.size(), image->size(), &outputOffset)) {
            *error = QStringLiteral("UPX restored export directory exceeds its PE section");
            return false;
        }
        std::memcpy(image->data() + outputOffset, rebuilt.data(), rebuilt.size());
        put32(image, savedOptionalOffset + directories + 4,
              static_cast<std::uint32_t>(rebuilt.size()));
    }
    return true;
}

bool restoreResources(const QByteArray& packed, const PeLayout& layout,
                      const std::vector<std::uint8_t>& decoded,
                      std::size_t savedOptionalOffset, std::uint16_t optionalSize,
                      std::size_t savedSections, std::uint16_t sectionCount,
                      std::uint32_t firstRva, std::vector<std::uint8_t>* image,
                      QString* error)
{
    const std::size_t directories = layout.optionalMagic == 0x10b ? 96 : 112;
    if (directories + 24 > optionalSize || layout.sections.size() < 3) return true;
    const std::uint32_t packedRva = le32(packed, layout.optionalOffset + directories + 16);
    const std::uint32_t packedSize = le32(packed, layout.optionalOffset + directories + 20);
    if (!packedRva || !packedSize) return true;
    std::size_t packedRoot = 0;
    if (!packedRvaToFileOffset(layout, packedRva, 16, packed.size(), &packedRoot) ||
        packedSize > std::size_t(packed.size()) - packedRoot) {
        *error = QStringLiteral("UPX packed resource directory is outside its section");
        return false;
    }

    const std::uint32_t outputRva = le32(decoded, savedOptionalOffset + directories + 16);
    std::size_t outputRoot = 0;
    if (!outputRva || !savedRvaToFileOffset(decoded, savedSections, sectionCount,
            outputRva, packedSize, image->size(), &outputRoot)) {
        *error = QStringLiteral("UPX restored resource directory exceeds its PE section");
        return false;
    }
    std::memcpy(image->data() + outputRoot, packed.constData() + packedRoot, packedSize);

    struct DirectoryRef {
        std::uint32_t offset;
        unsigned depth;
    };
    std::vector<DirectoryRef> pending;
    pending.push_back({0, 0});
    std::size_t visited = 0;
    while (!pending.empty()) {
        const DirectoryRef directory = pending.back();
        pending.pop_back();
        if (++visited > 65536 || directory.depth > 8 ||
            directory.offset > packedSize || packedSize - directory.offset < 16) {
            *error = QStringLiteral("UPX resource directory tree is invalid");
            return false;
        }
        const std::size_t header = packedRoot + directory.offset;
        const std::uint32_t entries = std::uint32_t(le16(packed, header + 12)) +
            le16(packed, header + 14);
        if (entries > (packedSize - directory.offset - 16) / 8) {
            *error = QStringLiteral("UPX resource directory entries exceed their bounds");
            return false;
        }
        for (std::uint32_t i = 0; i < entries; ++i) {
            const std::size_t entry = header + 16 + std::size_t(i) * 8;
            const std::uint32_t target = le32(packed, entry + 4);
            if (target & 0x80000000u) {
                pending.push_back({target & 0x7fffffffu, directory.depth + 1});
                continue;
            }
            const std::uint32_t dataOffset = target & 0x7fffffffu;
            if (dataOffset > packedSize || packedSize - dataOffset < 16) {
                *error = QStringLiteral("UPX resource data entry exceeds its bounds");
                return false;
            }
            const std::size_t dataEntry = packedRoot + dataOffset;
            const std::uint32_t dataRva = le32(packed, dataEntry);
            const std::uint32_t dataSize = le32(packed, dataEntry + 4);
            std::size_t dataFileOffset = 0;
            if (dataRva < 4 || !packedRvaToFileOffset(layout, dataRva - 4,
                    std::size_t(dataSize) + 4, packed.size(), &dataFileOffset)) {
                *error = QStringLiteral("UPX resource payload source is outside its section");
                return false;
            }
            const std::uint32_t originalRva = le32(packed, dataFileOffset);
            std::size_t originalOffset = 0;
            if (!savedRvaToFileOffset(decoded, savedSections, sectionCount, originalRva,
                    dataSize, image->size(), &originalOffset)) {
                *error = QStringLiteral("UPX original resource payload location is invalid");
                return false;
            }
            if (dataSize)
                std::memcpy(image->data() + originalOffset,
                            packed.constData() + dataFileOffset + 4, dataSize);
            put32(image, outputRoot + dataOffset, originalRva);
        }
    }
    (void) firstRva;
    return true;
}

bool reconstructPe(const QByteArray& packed, const PeLayout& layout,
                   std::vector<std::uint8_t>* decoded,
                   std::vector<std::uint8_t>* image, QString* error)
{
    if (!decoded || decoded->size() < 4) { *error = QStringLiteral("UPX decoded image is too short"); return false; }
    const std::uint32_t extraOffset =
        std::uint32_t((*decoded)[decoded->size() - 4]) |
        (std::uint32_t((*decoded)[decoded->size() - 3]) << 8) |
        (std::uint32_t((*decoded)[decoded->size() - 2]) << 16) |
        (std::uint32_t((*decoded)[decoded->size() - 1]) << 24);
    if (extraOffset >= decoded->size() - 4 ||
        std::uint64_t(extraOffset) + 24 > decoded->size() ||
        std::memcmp(decoded->data() + extraOffset, "PE\0\0", 4) != 0) {
        *error = QStringLiteral("UPX saved PE header pointer is invalid");
        return false;
    }

    const unsigned char* saved = decoded->data() + extraOffset;
    const std::uint16_t sectionCount = std::uint16_t(saved[6]) | (std::uint16_t(saved[7]) << 8);
    const std::uint16_t optionalSize = std::uint16_t(saved[20]) | (std::uint16_t(saved[21]) << 8);
    const std::size_t optionalOffset = std::size_t(extraOffset) + 24;
    const std::size_t sectionsOffset = optionalOffset + optionalSize;
    const std::uint64_t sectionTableEnd = std::uint64_t(sectionsOffset) + std::uint64_t(sectionCount) * 40;
    if (!sectionCount || sectionCount > 96 || sectionTableEnd > decoded->size() - 4 || optionalSize < 64) {
        *error = QStringLiteral("UPX saved PE section table is invalid");
        return false;
    }
    const std::uint16_t magic = std::uint16_t(saved[24]) | (std::uint16_t(saved[25]) << 8);
    if (magic != layout.optionalMagic) {
        *error = QStringLiteral("UPX saved PE architecture does not match its packed header");
        return false;
    }
    const unsigned char* optional = saved + 24;
    const std::uint32_t imageSize = std::uint32_t(optional[56]) |
        (std::uint32_t(optional[57]) << 8) | (std::uint32_t(optional[58]) << 16) |
        (std::uint32_t(optional[59]) << 24);
    const std::uint32_t headerSize = std::uint32_t(optional[60]) |
        (std::uint32_t(optional[61]) << 8) | (std::uint32_t(optional[62]) << 16) |
        (std::uint32_t(optional[63]) << 24);
    if (!imageSize || imageSize > kMaxUpxBuffer || headerSize > imageSize ||
        layout.peOffset > headerSize ||
        std::uint64_t(layout.peOffset) + sectionTableEnd - extraOffset > headerSize) {
        *error = QStringLiteral("UPX saved PE image dimensions are invalid");
        return false;
    }

    std::uint32_t firstRva = std::numeric_limits<std::uint32_t>::max();
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = sectionsOffset + std::size_t(i) * 40;
        const std::uint32_t virtualSize = le32(*decoded, section + 8);
        const std::uint32_t rva = le32(*decoded, section + 12);
        const std::uint32_t rawSize = le32(*decoded, section + 16);
        const std::uint32_t rawOffset = le32(*decoded, section + 20);
        if (virtualSize && rva < firstRva) firstRva = rva;
        if (std::uint64_t(rva) + std::max(virtualSize, rawSize) > imageSize ||
            std::uint64_t(rawOffset) + rawSize > kMaxUpxBuffer) {
            *error = QStringLiteral("UPX saved PE section exceeds SizeOfImage");
            return false;
        }
    }
    if (firstRva == std::numeric_limits<std::uint32_t>::max() || firstRva >= imageSize ||
        decoded->size() < std::size_t(imageSize - firstRva)) {
        *error = QStringLiteral("UPX decompressed data does not cover the original PE image");
        return false;
    }

    if (!restoreImports(packed, layout, decoded, firstRva,
                        optionalOffset, optionalSize, std::size_t(sectionTableEnd), error))
        return false;
    const std::size_t directoryOffset = layout.optionalMagic == 0x10b ? 96 : 112;
    const std::uint32_t importRva = le32(*decoded, optionalOffset + directoryOffset + 8);
    const std::uint32_t importSize = le32(*decoded, optionalOffset + directoryOffset + 12);
    const std::size_t relocMetadata = std::size_t(sectionTableEnd) +
        (importRva && importSize > 20 ? 8 : 0);
    if (!restoreRelocations(decoded, optionalOffset, optionalSize, relocMetadata,
                            firstRva, layout.optionalMagic, error)) return false;

    std::size_t fileSize = headerSize;
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = sectionsOffset + std::size_t(i) * 40;
        const std::uint32_t rawSize = le32(*decoded, section + 16);
        const std::uint32_t rawOffset = le32(*decoded, section + 20);
        fileSize = std::max(fileSize, std::size_t(rawOffset) + rawSize);
    }
    if (fileSize > kMaxUpxBuffer || fileSize > std::size_t(std::numeric_limits<int>::max())) {
        *error = QStringLiteral("UPX restored PE file exceeds the supported size limit");
        return false;
    }
    try { image->assign(fileSize, 0); }
    catch (...) { *error = QStringLiteral("Cannot allocate the unpacked PE image"); return false; }
    std::memcpy(image->data(), packed.constData(), layout.peOffset);
    std::memcpy(image->data() + layout.peOffset, saved,
                static_cast<std::size_t>(sectionTableEnd - extraOffset));
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = sectionsOffset + std::size_t(i) * 40;
        const std::uint32_t rawSize = le32(*decoded, section + 16);
        const std::uint32_t rawOffset = le32(*decoded, section + 20);
        const std::uint32_t rva = le32(*decoded, section + 12);
        if (!rawSize) continue;
        if (rva < firstRva || std::uint64_t(rva) + rawSize > imageSize ||
            std::uint64_t(rva - firstRva) + rawSize > decoded->size()) {
            *error = QStringLiteral("UPX restored section data is outside the decompressed image");
            return false;
        }
        std::memcpy(image->data() + rawOffset, decoded->data() + (rva - firstRva), rawSize);
    }
    if (!restoreExports(packed, layout, layout.peOffset + 24, optionalSize,
                        sectionCount, image, error)) return false;
    if (directoryOffset + 13 * 8 <= optionalSize) {
        const std::size_t outputOptionalOffset = layout.peOffset + 24;
        std::fill(image->begin() + outputOptionalOffset + directoryOffset + 11 * 8,
                  image->begin() + outputOptionalOffset + directoryOffset + 13 * 8, 0);
    }
    if (!restoreResources(packed, layout, *decoded, optionalOffset, optionalSize,
                          sectionsOffset, sectionCount, firstRva, image, error))
        return false;
    return true;
}

} // namespace

std::unique_ptr<UpxModule> UpxModule::open(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 ||
        std::uint64_t(file.size()) > kMaxUpxBuffer) return nullptr;
    return open(file.readAll(), filePath);
}

std::unique_ptr<UpxModule> UpxModule::open(const QByteArray& data, const QString& logicalName)
{
    PeLayout layout;
    if (!parsePeLayout(data, &layout)) return nullptr;
    if (layout.upxHeaderOffset + 32 > data.size()) return nullptr;
    const std::size_t header = layout.upxHeaderOffset;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + header);
    auto module = std::unique_ptr<UpxModule>(new UpxModule);
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::UPX;
    module->info_.description = QStringLiteral("UPX-compressed Windows PE executable");
    const auto fail = [&](const QString& message) -> std::unique_ptr<UpxModule> {
        module->info_.error = message;
        return std::move(module);
    };

    const unsigned version = p[4];
    const unsigned format = p[5];
    const unsigned method = p[6];
    const unsigned filter = p[28];
    const unsigned cto = p[29];
    const std::uint32_t uncompressedAdler = le32(data, header + 8);
    const std::uint32_t compressedAdler = le32(data, header + 12);
    const std::uint32_t uncompressedSize = le32(data, header + 16);
    const std::uint32_t compressedSize = le32(data, header + 20);
    const std::uint32_t originalFileSize = le32(data, header + 24);
    unsigned checksum = 0;
    for (std::size_t i = 4; i < 31; ++i) checksum += p[i];
    checksum %= 251;
    if (version < 10 || version > 14 || p[31] != checksum)
        return fail(QStringLiteral("Unsupported or invalid UPX PackHeader"));
    if (format != layout.formatId)
        return fail(QStringLiteral("UPX PE format id does not match the optional header"));
    if (method < 2 || method > 10 && method != 14)
        return fail(QStringLiteral("Unsupported UPX compression method %1").arg(method));
    if (filter != 0 && filter != 0x49)
        return fail(QStringLiteral("Unsupported UPX executable filter 0x%1").arg(filter, 2, 16, QLatin1Char('0')));
    if (filter == 0x49 && (format != 9 && format != 36))
        return fail(QStringLiteral("UPX filter 0x49 is not valid for this executable type"));
    if (!uncompressedSize || uncompressedSize > kMaxUpxBuffer ||
        !compressedSize || compressedSize > kMaxUpxBuffer ||
        header + 32 > layout.upxSectionEnd || compressedSize > layout.upxSectionEnd - (header + 32))
        return fail(QStringLiteral("UPX compressed-data bounds are invalid"));
    const unsigned char* compressed = reinterpret_cast<const unsigned char*>(data.constData() + header + 32);
    if (adler32(compressed, compressedSize) != compressedAdler)
        return fail(QStringLiteral("UPX compressed-data checksum mismatch"));

    std::vector<std::uint8_t> decoded;
    bool decodedOk = false;
    if (method == 14) {
        decodedOk = decodeCompactLzma(compressed, compressedSize, uncompressedSize, &decoded);
    } else {
        decodedOk = compression::decodeUpxNrv(compressed, compressedSize,
                                              uncompressedSize, method, &decoded);
    }
    if (!decodedOk) return fail(QStringLiteral("UPX compressed stream is invalid or unsupported"));
    if (adler32(decoded.data(), decoded.size()) != uncompressedAdler)
        return fail(QStringLiteral("UPX uncompressed-data checksum mismatch"));

    const std::uint32_t extraOffset =
        std::uint32_t(decoded[decoded.size() - 4]) |
        (std::uint32_t(decoded[decoded.size() - 3]) << 8) |
        (std::uint32_t(decoded[decoded.size() - 2]) << 16) |
        (std::uint32_t(decoded[decoded.size() - 1]) << 24);
    if (std::uint64_t(extraOffset) + 24 > decoded.size() - 4)
        return fail(QStringLiteral("UPX saved PE metadata is outside the decoded image"));
    const unsigned char* saved = decoded.data() + extraOffset;
    const std::uint16_t sectionCount = std::uint16_t(saved[6]) | (std::uint16_t(saved[7]) << 8);
    const std::uint16_t optionalSize = std::uint16_t(saved[20]) | (std::uint16_t(saved[21]) << 8);
    const std::uint64_t savedSectionsWide = std::uint64_t(extraOffset) + 24 + optionalSize;
    if (optionalSize < 64 || !sectionCount || sectionCount > 96 ||
        savedSectionsWide + std::uint64_t(sectionCount) * 40 > decoded.size() - 4)
        return fail(QStringLiteral("UPX saved optional header is truncated"));
    const std::size_t savedSections = static_cast<std::size_t>(savedSectionsWide);
    const unsigned char* optional = saved + 24;
    const std::uint32_t codeBase = std::uint32_t(optional[20]) |
        (std::uint32_t(optional[21]) << 8) | (std::uint32_t(optional[22]) << 16) |
        (std::uint32_t(optional[23]) << 24);
    const std::uint32_t codeSize = std::uint32_t(optional[4]) |
        (std::uint32_t(optional[5]) << 8) | (std::uint32_t(optional[6]) << 16) |
        (std::uint32_t(optional[7]) << 24);
    std::uint32_t firstRva = std::numeric_limits<std::uint32_t>::max();
    for (std::uint16_t i = 0; i < sectionCount; ++i) {
        const std::size_t section = savedSections + std::size_t(i) * 40;
        const std::uint32_t virtualSize = std::uint32_t(decoded[section + 8]) |
            (std::uint32_t(decoded[section + 9]) << 8) |
            (std::uint32_t(decoded[section + 10]) << 16) |
            (std::uint32_t(decoded[section + 11]) << 24);
        const std::uint32_t rva = std::uint32_t(decoded[section + 12]) |
            (std::uint32_t(decoded[section + 13]) << 8) |
            (std::uint32_t(decoded[section + 14]) << 16) |
            (std::uint32_t(decoded[section + 15]) << 24);
        if (virtualSize && rva < firstRva) firstRva = rva;
    }
    if (firstRva == std::numeric_limits<std::uint32_t>::max())
        return fail(QStringLiteral("UPX saved PE section table has no virtual data"));
    if (filter == 0x49) {
        if (codeBase < firstRva || !applyFilter49(&decoded, codeBase - firstRva, codeSize, cto))
            return fail(QStringLiteral("UPX filter range is invalid"));
    }

    std::vector<std::uint8_t> unpackedImage;
    QString error;
    if (!reconstructPe(data, layout, &decoded, &unpackedImage, &error)) return fail(error);
    if (originalFileSize && originalFileSize < layout.peOffset + 24)
        return fail(QStringLiteral("UPX original file size is invalid"));

    ResourceEntry entry;
    entry.type = QStringLiteral("UPX_EXECUTABLE");
    const QString fileName = QFileInfo(logicalName).fileName();
    entry.name = fileName.isEmpty() ? QStringLiteral("unpacked.exe") : fileName + QStringLiteral(".unpacked");
    entry.language = QStringLiteral("neutral");
    entry.dataSize = unpackedImage.size();
    entry.data = QByteArray(reinterpret_cast<const char*>(unpackedImage.data()),
                            static_cast<int>(unpackedImage.size()));
    entry.isEmbeddedFile = true;
    entry.format = ModuleFormat::Unknown;
    entry.dataOffset = header;
    module->resources_.push_back(std::move(entry));
    module->info_.description = QStringLiteral("UPX %1 PE%2; method %3; filter 0x%4")
        .arg(version).arg(format == 36 ? 64 : 32).arg(method)
        .arg(filter, 2, 16, QLatin1Char('0'));
    return module;
}

} // namespace peare
