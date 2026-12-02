#pragma once

#include <QByteArray>
#include <QString>
#include <memory>
#include <vector>

class QTemporaryFile;
class QIODevice;

namespace peare {
namespace writer {

class NarcArchiveWriter final {
public:
    NarcArchiveWriter();
    ~NarcArchiveWriter();

    bool beginCreate(const QString& path, bool alternateBeginning, QString* error);
    bool beginUpdate(const QString& path, QString* error);
    bool addFile(const QString& sourcePath, const QByteArray& entryPath, QString* error);
    bool addDirectory(const QByteArray& entryPath, QString* error);
    bool replaceFile(const QString& sourcePath, const QByteArray& entryPath, QString* error);
    bool renameEntry(const QByteArray& entryPath, const QByteArray& newEntryPath,
                     QString* error);
    bool deleteEntry(const QByteArray& entryPath, bool recursive, QString* error);
    bool finish(QString* error);
    void abort();

    static bool canUpdate(const QString& path);

private:
    struct Entry {
        QByteArray path;
        quint64 size = 0;
        qint64 dataOffset = 0;
        bool directory = false;
    };

    bool load(QIODevice* input, QString* error);
    bool write(QString* error);
    bool appendSource(const QString& sourcePath, QByteArray* data, quint64* size,
                      QString* error);
    bool validPath(const QByteArray& path, bool directory, QString* error) const;
    bool pathAvailable(const QByteArray& path, bool directory, int exceptIndex,
                       QString* error) const;

    QString path_;
    std::unique_ptr<QTemporaryFile> stage_;
    std::vector<Entry> entries_;
    bool active_ = false;
    bool updating_ = false;
    bool dirty_ = false;
    bool alternateBeginning_ = false;
};

} // namespace writer
} // namespace peare
