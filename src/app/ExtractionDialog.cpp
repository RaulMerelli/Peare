#include "ExtractionDialog.h"
#include "GuiIcons.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

ExtractionDialog::ExtractionDialog(const QString& source, int selectedCount,
                                   const QString& destination, QWidget* parent,
                                   const QStringList& recentDestinations)
    : QDialog(parent), sourceDirectory_(QFileInfo(source).absolutePath())
{
    setObjectName(QStringLiteral("extractionDialog"));
    setWindowTitle(QStringLiteral("Extract"));
    resize(580, 260);
    setMinimumWidth(440);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(14);
    auto* sourceLabel = new QLabel(source, this);
    sourceLabel->setTextFormat(Qt::PlainText);
    sourceLabel->setWordWrap(true);
    sourceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(sourceLabel);
    layout->addWidget(new QLabel(selectedCount == 1 ? QStringLiteral("1 selected item")
        : QStringLiteral("%1 selected items").arg(selectedCount), this));
    auto* form = new QFormLayout;
    auto* destinationRow = new QHBoxLayout;
    auto* history = new QComboBox(this);
    history->setObjectName(QStringLiteral("extractionDestinationHistory"));
    history->setEditable(true);
    history->setInsertPolicy(QComboBox::NoInsert);
    history->addItems(recentDestinations);
    history->setEditText(QDir::toNativeSeparators(destination));
    destination_ = history->lineEdit();
    destination_->setObjectName(QStringLiteral("extractionDestination"));
    auto* browse = new QToolButton(this);
    browse->setIcon(pearegui::guiIcon(pearegui::GuiIcon::OpenFolder));
    browse->setIconSize(QSize(22, 22));
    browse->setToolTip(QStringLiteral("Choose destination folder"));
    destinationRow->addWidget(history, 1);
    destinationRow->addWidget(browse);
    form->addRow(QStringLiteral("Destination"), destinationRow);
    destinationStatus_ = new QLabel(this);
    destinationStatus_->setObjectName(QStringLiteral("extractionDestinationStatus"));
    destinationStatus_->setTextFormat(Qt::PlainText);
    destinationStatus_->setWordWrap(true);
    form->addRow(QString(), destinationStatus_);
    conflict_ = new QComboBox(this);
    conflict_->setObjectName(QStringLiteral("extractionConflict"));
    conflict_->addItem(QStringLiteral("Keep both files"), ExtractionOptions::KeepBoth);
    conflict_->addItem(QStringLiteral("Skip existing files"), ExtractionOptions::Skip);
    conflict_->addItem(QStringLiteral("Replace existing files"), ExtractionOptions::Replace);
    conflict_->addItem(QStringLiteral("Ask for each file"), ExtractionOptions::Ask);
    form->addRow(QStringLiteral("Existing files"), conflict_);
    paths_ = new QCheckBox(QStringLiteral("Preserve folder structure"), this);
    paths_->setObjectName(QStringLiteral("extractionPreservePaths"));
    paths_->setChecked(true);
    form->addRow(QString(), paths_);
    layout->addLayout(form);
    layout->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_ = buttons;
    buttons->setObjectName(QStringLiteral("extractionButtons"));
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Extract"));
    layout->addWidget(buttons);
    connect(browse, &QToolButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Extract to"), destination_->text());
        if (!path.isEmpty()) destination_->setText(QDir::toNativeSeparators(path));
    });
    connect(destination_, &QLineEdit::textChanged, this, [this] { checkDestination(); });
    connect(buttons, &QDialogButtonBox::accepted, this, &ExtractionDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    checkDestination();
    destination_->selectAll();
    destination_->setFocus();
}

ExtractionOptions ExtractionDialog::options() const
{
    ExtractionOptions value;
    value.destination = QDir::cleanPath(QDir(sourceDirectory_).absoluteFilePath(
        QDir::fromNativeSeparators(destination_->text().trimmed())));
    value.conflict = static_cast<ExtractionOptions::Conflict>(conflict_->currentData().toInt());
    value.preservePaths = paths_->isChecked();
    return value;
}

void ExtractionDialog::checkDestination()
{
    destinationValid_ = false;
    QString message;
    if (destination_->text().trimmed().isEmpty()) message = QStringLiteral("Choose a destination folder.");
    else {
        const QString destination = options().destination;
        QFileInfo existing(destination);
        while (!existing.exists() && !existing.isSymLink() && !existing.isJunction()) {
            const QString parent = existing.absolutePath();
            if (parent == existing.absoluteFilePath()) break;
            existing.setFile(parent);
        }
        if (existing.isSymLink() || existing.isJunction()) message = QStringLiteral("The destination contains a link. Choose its real folder instead.");
        else if (!existing.isDir()) message = QStringLiteral("The destination or one of its parents is a file.");
        else if (!existing.isWritable()) message = QStringLiteral("The destination parent is not writable.");
        else {
            destinationValid_ = true;
            message = QDir::toNativeSeparators(destination);
        }
    }
    destinationStatus_->setText(message);
    destinationStatus_->setStyleSheet(destinationValid_ ? QStringLiteral("color: #526267;") : QStringLiteral("color: #a52a2a;"));
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(destinationValid_);
}

void ExtractionDialog::accept()
{
    checkDestination();
    if (destinationValid_) QDialog::accept();
}

ExtractionConflictDialog::ExtractionConflictDialog(const QString& path, quint64 incomingSize,
    qint64 existingSize, const QDateTime& existingModified, QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("extractionConflictDialog"));
    setWindowTitle(QStringLiteral("File already exists"));
    setWindowModality(Qt::WindowModal);
    resize(560, 250);
    auto* layout = new QVBoxLayout(this);
    auto* name = new QLabel(QDir::toNativeSeparators(path), this);
    name->setObjectName(QStringLiteral("conflictPath"));
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(name);
    auto* details = new QFormLayout;
    auto* existing = new QLabel(QStringLiteral("%1 bytes\nModified: %2")
        .arg(existingSize).arg(existingModified.toString(Qt::ISODate)), this);
    existing->setObjectName(QStringLiteral("conflictExistingDetails"));
    existing->setTextFormat(Qt::PlainText);
    details->addRow(QStringLiteral("Existing file"), existing);
    auto* incoming = new QLabel(QStringLiteral("%1 bytes").arg(incomingSize), this);
    incoming->setObjectName(QStringLiteral("conflictIncomingDetails"));
    details->addRow(QStringLiteral("Incoming file"), incoming);
    layout->addLayout(details);
    applyToAll_ = new QCheckBox(QStringLiteral("Apply to remaining conflicts"), this);
    applyToAll_->setObjectName(QStringLiteral("conflictApplyToAll"));
    layout->addWidget(applyToAll_);
    auto* buttons = new QDialogButtonBox(this);
    for (auto choice : {ExtractionOptions::KeepBoth, ExtractionOptions::Skip, ExtractionOptions::Replace}) {
        const QString label = choice == ExtractionOptions::KeepBoth ? QStringLiteral("Keep both")
            : choice == ExtractionOptions::Skip ? QStringLiteral("Skip") : QStringLiteral("Replace");
        auto* button = buttons->addButton(label, QDialogButtonBox::ActionRole);
        button->setObjectName(choice == ExtractionOptions::KeepBoth ? QStringLiteral("conflictKeepBoth")
            : choice == ExtractionOptions::Skip ? QStringLiteral("conflictSkip") : QStringLiteral("conflictReplace"));
        button->setAutoDefault(false);
        if (choice == ExtractionOptions::Skip) { button->setDefault(true); button->setFocus(); }
        connect(button, &QPushButton::clicked, this, [this, choice] { conflict_ = choice; accept(); });
    }
    auto* cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setObjectName(QStringLiteral("conflictCancel"));
    cancel->setAutoDefault(false);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

bool ExtractionConflictDialog::applyToAll() const { return applyToAll_->isChecked(); }
