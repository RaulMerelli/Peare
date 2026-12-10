#include "ElfFirmwareModule.h"
#include "Compat.h"
#include "UefiFirmwareVolumeModule.h"
#include "../fs/QFileByteStore.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace peare {
namespace {

const std::uint16_t kEmArm = 40;
const std::uint16_t kEmAArch64 = 183;
const std::uint16_t kEtExec = 2;
const std::uint16_t kEtDyn = 3;
const std::uint16_t kPtLoad = 1;
const std::uint32_t kShtNobits = 8;
const std::uint16_t kShnXindex = 0xffffu;
const std::uint16_t kPnXnum = 0xffffu;
const std::uint64_t kMaxHeaderCount = 1000000;
const std::uint64_t kMaxStringTableSize = 16u * 1024u * 1024u;

struct Header {
    bool is64 = false;
    std::uint16_t type = 0;
    std::uint16_t machine = 0;
    std::uint32_t version = 0;
    std::uint64_t entry = 0;
    std::uint64_t phoff = 0;
    std::uint64_t shoff = 0;
    std::uint32_t flags = 0;
    std::uint16_t ehsize = 0;
    std::uint16_t phentsize = 0;
    std::uint64_t phnum = 0;
    std::uint16_t shentsize = 0;
    std::uint64_t shnum = 0;
    std::uint64_t shstrndx = 0;
};

struct ProgramHeader {
    std::uint32_t type = 0;
    std::uint32_t flags = 0;
    std::uint64_t offset = 0;
    std::uint64_t virtualAddress = 0;
    std::uint64_t physicalAddress = 0;
    std::uint64_t fileSize = 0;
    std::uint64_t memorySize = 0;
    std::uint64_t alignment = 0;
};

struct SectionHeader {
    std::uint32_t name = 0;
    std::uint32_t type = 0;
    std::uint64_t flags = 0;
    std::uint64_t address = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t link = 0;
    std::uint32_t info = 0;
    std::uint64_t alignment = 0;
    std::uint64_t entrySize = 0;
};

std::uint16_t readLe16(const QByteArray& data, int offset)
{
    return std::uint16_t(uchar(data.at(offset))) |
        (std::uint16_t(uchar(data.at(offset + 1))) << 8);
}

std::uint32_t readLe32(const QByteArray& data, int offset)
{
    return std::uint32_t(uchar(data.at(offset))) |
        (std::uint32_t(uchar(data.at(offset + 1))) << 8) |
        (std::uint32_t(uchar(data.at(offset + 2))) << 16) |
        (std::uint32_t(uchar(data.at(offset + 3))) << 24);
}

std::uint64_t readLe64(const QByteArray& data, int offset)
{
    return std::uint64_t(readLe32(data, offset)) |
        (std::uint64_t(readLe32(data, offset + 4)) << 32);
}

bool supportedMachine(bool is64, std::uint16_t machine)
{
    return is64 ? (machine == kEmAArch64 || machine == kEmArm) : machine == kEmArm;
}

bool readHeader(const QByteArray& data, Header* header)
{
    if (!header || data.size() < 52 || data.left(4) != QByteArray::fromHex("7f454c46") ||
        uchar(data.at(5)) != 1 || uchar(data.at(6)) != 1)
        return false;

    const unsigned char elfClass = uchar(data.at(4));
    if (elfClass != 1 && elfClass != 2) return false;
    const bool is64 = elfClass == 2;
    const int headerSize = is64 ? 64 : 52;
    if (data.size() < headerSize) return false;

    Header result;
    result.is64 = is64;
    result.type = readLe16(data, 16);
    result.machine = readLe16(data, 18);
    result.version = readLe32(data, 20);
    if (result.version != 1 || !supportedMachine(is64, result.machine) ||
        (result.type != kEtExec && result.type != kEtDyn))
        return false;

    if (is64) {
        result.entry = readLe64(data, 24);
        result.phoff = readLe64(data, 32);
        result.shoff = readLe64(data, 40);
        result.flags = readLe32(data, 48);
        result.ehsize = readLe16(data, 52);
        result.phentsize = readLe16(data, 54);
        result.phnum = readLe16(data, 56);
        result.shentsize = readLe16(data, 58);
        result.shnum = readLe16(data, 60);
        result.shstrndx = readLe16(data, 62);
    } else {
        result.entry = readLe32(data, 24);
        result.phoff = readLe32(data, 28);
        result.shoff = readLe32(data, 32);
        result.flags = readLe32(data, 36);
        result.ehsize = readLe16(data, 40);
        result.phentsize = readLe16(data, 42);
        result.phnum = readLe16(data, 44);
        result.shentsize = readLe16(data, 46);
        result.shnum = readLe16(data, 48);
        result.shstrndx = readLe16(data, 50);
    }
    if (result.ehsize < headerSize || result.phnum == 0) return false;
    *header = result;
    return true;
}

bool rangeFits(std::uint64_t offset, std::uint64_t count, std::uint64_t stride,
               std::uint64_t fileSize)
{
    return offset <= fileSize && (!count || stride <= (fileSize - offset) / count);
}

bool readStore(const fs::ByteStorePtr& source, std::uint64_t offset, std::uint64_t size,
               QByteArray* data)
{
    if (!source || !data || size > std::uint64_t(std::numeric_limits<int>::max()) ||
        offset > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
        size > std::uint64_t(std::numeric_limits<std::int64_t>::max()) - offset)
        return false;
    data->resize(int(size));
    return !size || source->readExactlyChecked(static_cast<std::int64_t>(offset),
        reinterpret_cast<std::uint8_t*>(data->data()), data->size());
}

bool readHeaderAt(const fs::ByteStorePtr& source, std::uint64_t offset, bool is64,
                  std::uint64_t stride, QByteArray* raw)
{
    const std::uint64_t expected = is64 ? 56 : 32;
    return stride >= expected && readStore(source, offset, expected, raw);
}

QString programTypeName(std::uint32_t type)
{
    switch (type) {
    case 0: return QStringLiteral("NULL");
    case 1: return QStringLiteral("LOAD");
    case 2: return QStringLiteral("DYNAMIC");
    case 3: return QStringLiteral("INTERP");
    case 4: return QStringLiteral("NOTE");
    case 6: return QStringLiteral("PHDR");
    case 7: return QStringLiteral("TLS");
    case 0x6474e550u: return QStringLiteral("GNU_EH_FRAME");
    case 0x6474e551u: return QStringLiteral("GNU_STACK");
    case 0x6474e552u: return QStringLiteral("GNU_RELRO");
    default: return QStringLiteral("0x%1").arg(type, 0, 16);
    }
}

QString sectionTypeName(std::uint32_t type)
{
    switch (type) {
    case 0: return QStringLiteral("NULL");
    case 1: return QStringLiteral("PROGBITS");
    case 2: return QStringLiteral("SYMTAB");
    case 3: return QStringLiteral("STRTAB");
    case 4: return QStringLiteral("RELA");
    case 5: return QStringLiteral("HASH");
    case 6: return QStringLiteral("DYNAMIC");
    case 7: return QStringLiteral("NOTE");
    case 8: return QStringLiteral("NOBITS");
    case 9: return QStringLiteral("REL");
    case 11: return QStringLiteral("DYNSYM");
    case 14: return QStringLiteral("INIT_ARRAY");
    case 15: return QStringLiteral("FINI_ARRAY");
    case 16: return QStringLiteral("PREINIT_ARRAY");
    case 17: return QStringLiteral("GROUP");
    case 18: return QStringLiteral("SYMTAB_SHNDX");
    default: return QStringLiteral("0x%1").arg(type, 0, 16);
    }
}

bool readProgramHeader(const fs::ByteStorePtr& source, const Header& header,
                       std::uint64_t index, ProgramHeader* result)
{
    QByteArray raw;
    const std::uint64_t entryOffset = header.phoff + index * header.phentsize;
    if (!readHeaderAt(source, entryOffset, header.is64, header.phentsize, &raw)) return false;
    ProgramHeader value;
    if (header.is64) {
        value.type = readLe32(raw, 0);
        value.flags = readLe32(raw, 4);
        value.offset = readLe64(raw, 8);
        value.virtualAddress = readLe64(raw, 16);
        value.physicalAddress = readLe64(raw, 24);
        value.fileSize = readLe64(raw, 32);
        value.memorySize = readLe64(raw, 40);
        value.alignment = readLe64(raw, 48);
    } else {
        value.type = readLe32(raw, 0);
        value.offset = readLe32(raw, 4);
        value.virtualAddress = readLe32(raw, 8);
        value.physicalAddress = readLe32(raw, 12);
        value.fileSize = readLe32(raw, 16);
        value.memorySize = readLe32(raw, 20);
        value.flags = readLe32(raw, 24);
        value.alignment = readLe32(raw, 28);
    }
    if (value.offset > std::uint64_t(source->capacity()) ||
        value.fileSize > std::uint64_t(source->capacity()) - value.offset ||
        (value.type == kPtLoad && value.memorySize < value.fileSize))
        return false;
    *result = value;
    return true;
}

bool readSectionHeader(const fs::ByteStorePtr& source, const Header& header,
                       std::uint64_t index, SectionHeader* result)
{
    QByteArray raw;
    const std::uint64_t expected = header.is64 ? 64 : 40;
    const std::uint64_t entryOffset = header.shoff + index * header.shentsize;
    if (header.shentsize < expected || !readStore(source, entryOffset, expected, &raw)) return false;
    SectionHeader value;
    value.name = readLe32(raw, 0);
    value.type = readLe32(raw, 4);
    if (header.is64) {
        value.flags = readLe64(raw, 8);
        value.address = readLe64(raw, 16);
        value.offset = readLe64(raw, 24);
        value.size = readLe64(raw, 32);
        value.link = readLe32(raw, 40);
        value.info = readLe32(raw, 44);
        value.alignment = readLe64(raw, 48);
        value.entrySize = readLe64(raw, 56);
    } else {
        value.flags = readLe32(raw, 8);
        value.address = readLe32(raw, 12);
        value.offset = readLe32(raw, 16);
        value.size = readLe32(raw, 20);
        value.link = readLe32(raw, 24);
        value.info = readLe32(raw, 28);
        value.alignment = readLe32(raw, 32);
        value.entrySize = readLe32(raw, 36);
    }
    if (value.type != kShtNobits && value.type != 0 &&
        (value.offset > std::uint64_t(source->capacity()) ||
         value.size > std::uint64_t(source->capacity()) - value.offset))
        return false;
    *result = value;
    return true;
}

void appendEntry(QVector<ResourceEntry>* resources, const fs::ByteStorePtr& source,
                 const QString& type, const QString& name, std::uint64_t offset,
                 std::uint64_t size, bool nestedCandidate = false)
{
    if (!size) return;
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = ModuleFormat::ELF_FIRMWARE;
    entry.dataOffset = offset;
    entry.dataSize = size;
    entry.content = std::make_shared<fs::SubStore>(
        source, static_cast<std::int64_t>(offset), static_cast<std::int64_t>(size));
    entry.isEmbeddedFile = nestedCandidate;
    resources->append(std::move(entry));
}

bool parse(const fs::ByteStorePtr& source, ModuleInfo* info,
           QVector<ResourceEntry>* resources)
{
    if (!source || !source->validate() || source->capacity() < 52) {
        info->error = QStringLiteral("ELF firmware input is shorter than its header");
        return false;
    }

    QByteArray rawHeader;
    if (!readStore(source, 0, std::min<std::int64_t>(source->capacity(), 64), &rawHeader)) {
        info->error = QStringLiteral("Could not read the ELF firmware header");
        return false;
    }
    Header header;
    if (!readHeader(rawHeader, &header)) {
        info->error = QStringLiteral("Unsupported or invalid ELF firmware header");
        return false;
    }
    const std::uint64_t fileSize = std::uint64_t(source->capacity());
    const std::uint64_t expectedPh = header.is64 ? 56 : 32;
    const std::uint64_t expectedSh = header.is64 ? 64 : 40;
    if (header.ehsize > fileSize || (header.phnum && header.phnum != kPnXnum &&
            (header.phentsize < expectedPh ||
            !rangeFits(header.phoff, header.phnum, header.phentsize, fileSize))) ||
        (header.shnum && (header.shentsize < expectedSh ||
            !rangeFits(header.shoff, header.shnum, header.shentsize, fileSize))) ||
        (!header.shnum && header.shoff && header.shentsize < expectedSh)) {
        info->error = QStringLiteral("ELF firmware table ranges exceed the input bounds");
        return false;
    }

    SectionHeader sectionZero;
    const bool needsExtended = header.shnum == 0 && header.shoff != 0 ||
        header.phnum == kPnXnum || header.shstrndx == kShnXindex;
    if (needsExtended) {
        if (!header.shoff || header.shentsize < expectedSh ||
            !rangeFits(header.shoff, 1, header.shentsize, fileSize) ||
            !readSectionHeader(source, header, 0, &sectionZero)) {
            info->error = QStringLiteral("ELF extended table counts are unavailable or invalid");
            return false;
        }
        if (header.shnum == 0) header.shnum = sectionZero.size;
        if (header.phnum == kPnXnum) header.phnum = sectionZero.info;
        if (header.shstrndx == kShnXindex) header.shstrndx = sectionZero.link;
        if (header.shnum > kMaxHeaderCount || header.phnum > kMaxHeaderCount) {
            info->error = QStringLiteral("ELF firmware table count exceeds the supported limit");
            return false;
        }
        if ((header.shnum && !rangeFits(header.shoff, header.shnum, header.shentsize, fileSize)) ||
            (header.phnum && (header.phentsize < expectedPh ||
                !rangeFits(header.phoff, header.phnum, header.phentsize, fileSize)))) {
            info->error = QStringLiteral("ELF extended table ranges exceed the input bounds");
            return false;
        }
    }
    if (header.phnum > kMaxHeaderCount || header.shnum > kMaxHeaderCount ||
        (header.shnum == 0 && header.shstrndx != 0) ||
        (header.shnum && header.shstrndx >= header.shnum)) {
        info->error = QStringLiteral("ELF firmware table indexes are invalid");
        return false;
    }

    std::vector<ProgramHeader> programs;
    programs.reserve(std::size_t(header.phnum));
    bool hasLoadSegment = false;
    for (std::uint64_t i = 0; i < header.phnum; ++i) {
        ProgramHeader program;
        if (!readProgramHeader(source, header, i, &program)) {
            info->error = QStringLiteral("ELF program header or segment is outside the input bounds");
            return false;
        }
        hasLoadSegment = hasLoadSegment || program.type == kPtLoad;
        programs.push_back(program);
    }
    if (!hasLoadSegment) {
        info->error = QStringLiteral("ELF firmware image has no loadable segment");
        return false;
    }

    std::vector<SectionHeader> sections;
    sections.reserve(std::size_t(header.shnum));
    for (std::uint64_t i = 0; i < header.shnum; ++i) {
        SectionHeader section;
        if (!readSectionHeader(source, header, i, &section)) {
            info->error = QStringLiteral("ELF section header or section data is outside the input bounds");
            return false;
        }
        sections.push_back(section);
    }

    QByteArray sectionNames;
    if (header.shstrndx) {
        const SectionHeader& names = sections[std::size_t(header.shstrndx)];
        if (names.type != 3 || names.size > kMaxStringTableSize ||
            !readStore(source, names.offset, names.size, &sectionNames)) {
            info->error = QStringLiteral("ELF section-name string table is invalid or too large");
            return false;
        }
    }

    appendEntry(resources, source, QStringLiteral("ELF_HEADER"),
                QStringLiteral("ELF header"), 0, header.ehsize);
    for (std::uint64_t i = 0; i < header.phnum; ++i) {
        const ProgramHeader& program = programs[std::size_t(i)];
        const QString label = QStringLiteral("Program header %1 (%2)")
            .arg(i).arg(programTypeName(program.type));
        appendEntry(resources, source, QStringLiteral("ELF_PROGRAM_HEADER"), label,
                    header.phoff + i * header.phentsize, header.is64 ? 56 : 32);
        if (program.fileSize) {
            const QString segment = QStringLiteral("Segment %1 (%2)")
                .arg(i).arg(programTypeName(program.type));
            bool nestedCandidate = false;
            if (program.type == kPtLoad) {
                QByteArray prefix;
                const std::uint64_t prefixSize = std::min<std::uint64_t>(
                    program.fileSize, 4096);
                if (readStore(source, program.offset, prefixSize, &prefix))
                    nestedCandidate = UefiFirmwareVolumeModule::hasHeader(prefix);
            }
            appendEntry(resources, source, QStringLiteral("ELF_SEGMENT"), segment,
                        program.offset, program.fileSize, nestedCandidate);
        }
    }

    for (std::uint64_t i = 0; i < header.shnum; ++i) {
        const SectionHeader& section = sections[std::size_t(i)];
        QString sectionName;
        if (section.name < std::uint32_t(sectionNames.size())) {
            const int start = int(section.name);
            const int end = sectionNames.indexOf('\0', start);
            if (end >= start)
                sectionName = QString::fromLatin1(sectionNames.constData() + start, end - start);
        }
        if (sectionName.isEmpty()) sectionName = QStringLiteral("Section %1").arg(i);
        const QString label = QStringLiteral("%1 (%2)").arg(sectionName, sectionTypeName(section.type));
        appendEntry(resources, source, QStringLiteral("ELF_SECTION_HEADER"),
                    label + QStringLiteral(" header"), header.shoff + i * header.shentsize,
                    header.is64 ? 64 : 40);
        if (section.type != kShtNobits && section.size) {
            appendEntry(resources, source, QStringLiteral("ELF_SECTION"), label,
                        section.offset, section.size);
        }
    }

    const QString architecture = header.machine == kEmAArch64 ?
        QStringLiteral("AArch64") : (header.is64 ? QStringLiteral("ARM (ELF64 variant)") : QStringLiteral("ARM"));
    info->description = QStringLiteral("ELF%1 little-endian %2 firmware; entry 0x%3; %4 program headers, %5 sections")
        .arg(header.is64 ? 64 : 32).arg(architecture).arg(header.entry, 0, 16)
        .arg(header.phnum).arg(header.shnum);
    return true;
}

}  // namespace

bool ElfFirmwareModule::hasHeader(const QByteArray& data)
{
    Header header;
    return readHeader(data, &header);
}

ModulePtr ElfFirmwareModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr ElfFirmwareModule::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<ElfFirmwareModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::ELF_FIRMWARE;
    module->info_.description = QStringLiteral("ELF firmware image");
    parse(file, &module->info_, &module->resources_);
    if (!module->info_.error.isEmpty()) module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare
