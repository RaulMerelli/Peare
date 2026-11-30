#pragma once

#include <QDialog>
#include <QStringList>

class QComboBox;
class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QTreeWidget;

struct ArchiveCreationOptions {
    QString format;
    QString variant;
    QString filesystem;
    QString destination;
    QStringList sources;
    QStringList names;
    QString password;
};

class ArchiveCreationDialog final : public QDialog {
public:
    ArchiveCreationDialog(const QString& directory, const QStringList& sources,
                          const QStringList& protectedPaths, QWidget* parent = nullptr);
    ArchiveCreationOptions options() const;
    void addSources(const QStringList& sources);
    void accept() override;

private:
    void updateFormat();
    void updateSecurity();
    void validate();
    QString destinationPath() const;
    QString directory_;
    QStringList protectedPaths_;
    QString extension_;
    QString catalogueError_;
    bool valid_ = false;
    QComboBox* format_ = nullptr;
    QComboBox* variant_ = nullptr;
    QComboBox* filesystem_ = nullptr;
    QWidget* filesystemLabel_ = nullptr;
    QLineEdit* destination_ = nullptr;
    QTreeWidget* sources_ = nullptr;
    QCheckBox* encryption_ = nullptr;
    QCheckBox* showPassword_ = nullptr;
    QLineEdit* password_ = nullptr;
    QLineEdit* confirmation_ = nullptr;
    QLabel* encryptionMethod_ = nullptr;
    QWidget* passwordRow_ = nullptr;
    QWidget* passwordLabel_ = nullptr;
    QWidget* confirmationLabel_ = nullptr;
    bool passwordSupported_ = false;
    bool emptyOutputSupported_ = false;
    bool directoryInputSupported_ = false;
    bool emptyOutputNeedsExtension_ = false;
    QStringList emptyOutputExtensions_;
    QLabel* status_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
};
