#ifndef PEARE_WRITER_VDI_IMAGE_WRITER_H
#define PEARE_WRITER_VDI_IMAGE_WRITER_H

#include <QFile>
#include <QString>
#include <QVector>

#include <cstdint>
#include "VmdkImageAccess.h"

namespace peare {
namespace writer {

class VdiImageWriter final : public VmdkImageAccess {
public:
    explicit VdiImageWriter(QFile* file, bool writable, QString* error = nullptr);

    static bool create(QFile* file, qint64 diskSize, bool fixed, bool versionOne,
                       QString* error);

    bool valid() const override { return valid_; }
    bool isFixed() const { return fixed_; }
    qint64 capacity() const override { return diskSize_; }
    bool read(qint64 offset, char* data, qint64 length) const override;
    bool write(qint64 offset, const char* data, qint64 length) override;
    bool finish(QString* error) override;

private:
    bool parse(QString* error);
    bool readFile(qint64 offset, char* data, qint64 length) const;
    bool writeFile(qint64 offset, const char* data, qint64 length);
    qint64 blockFileOffset(quint32 physicalBlock) const;

    QFile* file_ = nullptr;
    bool writable_ = false;
    bool valid_ = false;
    bool fixed_ = false;
    bool versionOne_ = false;
    qint64 diskSize_ = 0;
    qint64 blockSize_ = 0;
    qint64 blockExtraSize_ = 0;
    qint64 blocksOffset_ = 0;
    qint64 dataOffset_ = 0;
    quint32 allocatedBlocks_ = 0;
    QVector<quint32> blockMap_;
};

}  // namespace writer
}  // namespace peare

#endif
