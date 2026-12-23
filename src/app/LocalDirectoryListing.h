#pragma once

#include <QFileInfo>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVector>

#include <functional>
#include <memory>

namespace pearegui {

struct LocalDirectoryListing {
    QFileInfoList entries;
    QString error;
};

LocalDirectoryListing listLocalDirectory(const QString& path,
    const std::function<bool()>& cancelled = std::function<bool()>());

QString fileDisplayType(const QString& name);

struct LocalDirectoryEntry {
    QString path;
    QString name;
    QString description;
    quint64 size = 0;
    bool directory = false;
    bool container = false;
    bool link = false;
    bool cycle = false;
};

struct PreparedLocalDirectory {
    QVector<LocalDirectoryEntry> entries;
    QString error;
};

class LocalDirectoryWorker final : public QThread {
public:
    LocalDirectoryWorker(QString path, QStringList ancestors,
        std::shared_ptr<PreparedLocalDirectory> result, QObject* parent);

protected:
    void run() override;

private:
    QString path_;
    QStringList ancestors_;
    std::shared_ptr<PreparedLocalDirectory> result_;
};

}
