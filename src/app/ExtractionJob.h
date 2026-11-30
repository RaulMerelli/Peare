#pragma once

#include "ExtractionDialog.h"
#include "PeareApi.h"

#include <QDateTime>
#include <QJsonObject>

#include <functional>
#include <vector>

using ExtractionSource = pearegui::SessionLocation;

struct ExtractionNode {
    int source = 0;
    size_t folder = 0;
    size_t index = 0;
    pearegui::ResourceContext expected;
    QString name;
    QString error;
    QStringList parents;
    bool resource = false;
    bool fileEntry = false;
    bool directory = true;
    std::vector<ExtractionNode> children;
};

struct ExtractionRequest {
    QString sourcePath;
    QStringList sourceFiles;
    QString sourceError;
    qint64 sourceSize = -1;
    QDateTime sourceModified;
    ExtractionOptions options;
    bool recursiveResources = false;
    bool enumerateRoot = false;
    std::vector<ExtractionSource> sources;
    std::vector<ExtractionNode> roots;
};

using ExtractionProgress = std::function<bool(const QString&, quint64, quint64)>;
using ExtractionValidation = std::function<bool(QString*)>;

struct ExtractionConflictInfo {
    QString path;
    quint64 incomingSize = 0;
    qint64 existingSize = 0;
    QDateTime existingModified;
};

struct ExtractionDecision {
    ExtractionOptions::Conflict conflict = ExtractionOptions::Skip;
    bool applyToAll = false;
    bool cancelled = true;
};

using ExtractionConflictResolver = std::function<ExtractionDecision(const ExtractionConflictInfo&)>;

bool writeResourceFile(const pearegui::Resource& resource, const QString& path,
                       const ExtractionProgress& progress, QString* error,
                       const ExtractionValidation& validate = ExtractionValidation());
QJsonObject runExtraction(const ExtractionRequest& request, const ExtractionProgress& progress,
                         const ExtractionConflictResolver& resolveConflict = ExtractionConflictResolver());
