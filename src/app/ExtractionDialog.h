#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QDateTime>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;
class QDialogButtonBox;

struct ExtractionOptions {
    enum Conflict { KeepBoth, Skip, Replace, Ask };
    QString destination;
    Conflict conflict = KeepBoth;
    bool preservePaths = true;
};

class ExtractionConflictDialog final : public QDialog {
public:
    ExtractionConflictDialog(const QString& path, quint64 incomingSize,
                             qint64 existingSize, const QDateTime& existingModified,
                             QWidget* parent);
    ExtractionOptions::Conflict conflict() const { return conflict_; }
    bool applyToAll() const;

private:
    ExtractionOptions::Conflict conflict_ = ExtractionOptions::Skip;
    QCheckBox* applyToAll_;
};

class ExtractionDialog final : public QDialog {
public:
    ExtractionDialog(const QString& source, int selectedCount,
                     const QString& destination, QWidget* parent,
                     const QStringList& recentDestinations = QStringList());
    ExtractionOptions options() const;
    void accept() override;

private:
    QLineEdit* destination_;
    QComboBox* conflict_;
    QCheckBox* paths_;
    QLabel* destinationStatus_;
    QDialogButtonBox* buttons_;
    QString sourceDirectory_;
    bool destinationValid_ = false;
    void checkDestination();
};
