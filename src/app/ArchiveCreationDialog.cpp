#include "ArchiveCreationDialog.h"
#include "GuiIcons.h"
#include "peare/peare_writer.h"

#include <QAction>
#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

class ArchiveNameDelegate final : public QStyledItemDelegate {
public:
    explicit ArchiveNameDelegate(QObject* parent) : QStyledItemDelegate(parent) {}
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        return index.column() == 0 ? QStyledItemDelegate::createEditor(parent, option, index) : nullptr;
    }
};

bool samePath(const QString& left, const QString& right)
{
#ifdef Q_OS_WIN
    return left.compare(right, Qt::CaseInsensitive) == 0;
#else
    return left == right;
#endif
}

bool validUtf8Text(const QString& value)
{
    return !value.contains(QChar(0)) && QString::fromUtf8(value.toUtf8()) == value;
}

bool insideFolder(const QString& path, const QString& folder)
{
    const QString prefix = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
#ifdef Q_OS_WIN
    return samePath(path, folder) || path.startsWith(prefix, Qt::CaseInsensitive);
#else
    return samePath(path, folder) || path.startsWith(prefix);
#endif
}

QString resolvedPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

QString sourceKey(const QString& path)
{
#ifdef Q_OS_WIN
    return resolvedPath(path).toCaseFolded();
#else
    return resolvedPath(path);
#endif
}

}

ArchiveCreationDialog::ArchiveCreationDialog(const QString& directory, const QStringList& sources,
                                             const QStringList& protectedPaths, QWidget* parent)
    : QDialog(parent), directory_(directory), protectedPaths_(protectedPaths)
{
    setObjectName(QStringLiteral("archiveCreationDialog"));
    setWindowTitle(QStringLiteral("Create archive"));
    setWindowIcon(pearegui::guiIcon(pearegui::GuiIcon::CreateArchive));
    resize(740, 480);
    setMinimumSize(520, 360);
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    format_ = new QComboBox(this);
    variant_ = new QComboBox(this);
    filesystem_ = new QComboBox(this);
    destination_ = new QLineEdit(this);
    format_->setObjectName(QStringLiteral("createFormatSelector"));
    variant_->setObjectName(QStringLiteral("createVariantSelector"));
    filesystem_->setObjectName(QStringLiteral("createFilesystemSelector"));
    destination_->setObjectName(QStringLiteral("createDestinationPath"));
    form->addRow(QStringLiteral("Format"), format_);
    form->addRow(QStringLiteral("Variant"), variant_);
    form->addRow(QStringLiteral("Filesystem"), filesystem_);
    filesystemLabel_ = form->labelForField(filesystem_);
    auto* outputRow = new QHBoxLayout;
    auto* browse = new QToolButton(this);
    browse->setObjectName(QStringLiteral("browseCreateDestination"));
    browse->setIcon(pearegui::guiIcon(pearegui::GuiIcon::OpenFolder));
    browse->setIconSize(QSize(22, 22));
    browse->setToolTip(QStringLiteral("Choose archive destination"));
    browse->setShortcut(QKeySequence(QStringLiteral("Alt+B")));
    outputRow->addWidget(destination_, 1);
    outputRow->addWidget(browse);
    form->addRow(QStringLiteral("Destination"), outputRow);
    encryption_ = new QCheckBox(QStringLiteral("Encrypt archive"), this);
    encryption_->setObjectName(QStringLiteral("createEncryption"));
    encryptionMethod_ = new QLabel(this);
    encryptionMethod_->setObjectName(QStringLiteral("createEncryptionMethod"));
    encryptionMethod_->setTextFormat(Qt::PlainText);
    auto* encryptionRow = new QHBoxLayout;
    encryptionRow->addWidget(encryption_);
    encryptionRow->addWidget(encryptionMethod_, 1);
    form->addRow(QStringLiteral("Encryption"), encryptionRow);
    password_ = new QLineEdit(this);
    confirmation_ = new QLineEdit(this);
    password_->setObjectName(QStringLiteral("createPassword"));
    confirmation_->setObjectName(QStringLiteral("createPasswordConfirmation"));
    password_->setEchoMode(QLineEdit::Password);
    confirmation_->setEchoMode(QLineEdit::Password);
    showPassword_ = new QCheckBox(QStringLiteral("Show password"), this);
    showPassword_->setObjectName(QStringLiteral("showCreatePassword"));
    passwordRow_ = new QWidget(this);
    auto* passwordLayout = new QHBoxLayout(passwordRow_);
    passwordLayout->setContentsMargins(0, 0, 0, 0);
    passwordLayout->addWidget(password_, 1);
    passwordLayout->addWidget(showPassword_);
    form->addRow(QStringLiteral("Password"), passwordRow_);
    passwordLabel_ = form->labelForField(passwordRow_);
    form->addRow(QStringLiteral("Confirm password"), confirmation_);
    confirmationLabel_ = form->labelForField(confirmation_);
    layout->addLayout(form);
    auto* commands = new QHBoxLayout;
    commands->addWidget(new QLabel(QStringLiteral("Input items"), this));
    commands->addStretch();
    auto* add = new QToolButton(this);
    add->setObjectName(QStringLiteral("addCreateSources"));
    add->setIcon(pearegui::guiIcon(pearegui::GuiIcon::AddFiles));
    add->setIconSize(QSize(22, 22));
    add->setToolTip(QStringLiteral("Add source files"));
    add->setShortcut(QKeySequence(QStringLiteral("Alt+A")));
    auto* addFolder = new QToolButton(this);
    addFolder->setObjectName(QStringLiteral("addCreateFolder"));
    addFolder->setIcon(pearegui::guiIcon(pearegui::GuiIcon::OpenFolder));
    addFolder->setIconSize(QSize(22, 22));
    addFolder->setToolTip(QStringLiteral("Add source folder"));
    addFolder->setShortcut(QKeySequence(QStringLiteral("Alt+D")));
    auto* remove = new QToolButton(this);
    remove->setObjectName(QStringLiteral("removeCreateSources"));
    remove->setIcon(pearegui::guiIcon(pearegui::GuiIcon::Delete));
    remove->setIconSize(QSize(22, 22));
    remove->setToolTip(QStringLiteral("Remove selected input items"));
    remove->setEnabled(false);
    commands->addWidget(add);
    commands->addWidget(addFolder);
    commands->addWidget(remove);
    layout->addLayout(commands);
    sources_ = new QTreeWidget(this);
    sources_->setObjectName(QStringLiteral("createSourceFiles"));
    sources_->setHeaderLabels({QStringLiteral("Name in archive"), QStringLiteral("Source")});
    sources_->setRootIsDecorated(false);
    sources_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    sources_->setUniformRowHeights(true);
    sources_->setItemDelegate(new ArchiveNameDelegate(sources_));
    auto* removeAction = new QAction(sources_);
    removeAction->setShortcut(QKeySequence::Delete);
    removeAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    sources_->addAction(removeAction);
    connect(removeAction, &QAction::triggered, remove, &QToolButton::click);
    sources_->header()->resizeSection(0, 190);
    sources_->header()->setStretchLastSection(true);
    layout->addWidget(sources_, 1);
    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("createDestinationStatus"));
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(status_);
    buttons_ = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons_->setObjectName(QStringLiteral("createArchiveButtons"));
    buttons_->button(QDialogButtonBox::Save)->setText(QStringLiteral("Create"));
    layout->addWidget(buttons_);
    for (size_t i = 0; i < peare_writer_create_format_count(); ++i) {
        peare_writer_format format{};
        if (peare_writer_get_create_format(i, &format) != PEARE_WRITER_OK) {
            catalogueError_ = QStringLiteral("Cannot read the Writer format catalogue.");
            break;
        }
        format_->addItem(QString::fromUtf8(format.display_name), QString::fromUtf8(format.id));
        format_->setItemData(format_->count() - 1, QString::fromUtf8(format.extension), Qt::UserRole + 1);
    }
    connect(format_, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            [this] { updateFormat(); });
    connect(variant_, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            [this] { updateSecurity(); });
    connect(encryption_, &QCheckBox::toggled, this, [this] { updateSecurity(); });
    connect(password_, &QLineEdit::textChanged, this, [this] { validate(); });
    connect(confirmation_, &QLineEdit::textChanged, this, [this] { validate(); });
    connect(showPassword_, &QCheckBox::toggled, this, [this](bool show) {
        password_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
        confirmation_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
    });
    connect(filesystem_, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            [this] { validate(); });
    connect(destination_, &QLineEdit::textChanged, this, [this] { validate(); });
    connect(destination_, &QLineEdit::editingFinished, this, [this] {
        if (!destination_->text().trimmed().isEmpty()) destination_->setText(QDir::toNativeSeparators(destinationPath()));
    });
    connect(sources_, &QTreeWidget::itemChanged, this, [this] { validate(); });
    connect(sources_, &QTreeWidget::itemSelectionChanged, this, [this, remove] {
        remove->setEnabled(!sources_->selectedItems().isEmpty());
    });
    connect(remove, &QToolButton::clicked, this, [this] {
        for (auto* item : sources_->selectedItems()) delete item;
        validate();
    });
    connect(add, &QToolButton::clicked, this, [this] {
        addSources(QFileDialog::getOpenFileNames(this, QStringLiteral("Add source files"), directory_));
    });
    connect(addFolder, &QToolButton::clicked, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add source folder"), directory_);
        if (!path.isEmpty()) addSources({path});
    });
    connect(browse, &QToolButton::clicked, this, [this] {
        const QString filter = QStringLiteral("%1 (*.%2)").arg(format_->currentText(), extension_);
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Create archive"), destinationPath(), filter);
        if (!path.isEmpty()) destination_->setText(QDir::toNativeSeparators(path));
    });
    connect(buttons_, &QDialogButtonBox::accepted, this, &ArchiveCreationDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updateFormat();
    addSources(sources);
    destination_->selectAll();
    destination_->setFocus();
}

void ArchiveCreationDialog::updateFormat()
{
    const QString previousExtension = extension_;
    extension_ = format_->currentData(Qt::UserRole + 1).toString();
    const QByteArray format = format_->currentData().toString().toUtf8();
    const QSignalBlocker blockVariant(variant_);
    const QSignalBlocker blockFilesystem(filesystem_);
    variant_->clear();
    filesystem_->clear();
    for (size_t i = 0; i < peare_writer_create_variant_count(format.constData()); ++i) {
        peare_writer_variant variant{};
        if (peare_writer_get_create_variant(format.constData(), i, &variant) != PEARE_WRITER_OK) {
            catalogueError_ = QStringLiteral("Cannot read the Writer variant catalogue.");
            break;
        }
        variant_->addItem(QString::fromUtf8(variant.display_name), QString::fromUtf8(variant.id));
    }
    for (size_t i = 0; i < peare_writer_create_filesystem_count(format.constData()); ++i) {
        peare_writer_variant filesystem{};
        if (peare_writer_get_create_filesystem(format.constData(), i, &filesystem) != PEARE_WRITER_OK) {
            catalogueError_ = QStringLiteral("Cannot read the Writer filesystem catalogue.");
            break;
        }
        filesystem_->addItem(QString::fromUtf8(filesystem.display_name), QString::fromUtf8(filesystem.id));
    }
    variant_->setEnabled(variant_->count() > 1);
    const bool hasFilesystem = filesystem_->count() > 0;
    filesystem_->setVisible(hasFilesystem);
    filesystem_->setEnabled(hasFilesystem);
    filesystemLabel_->setVisible(hasFilesystem);
    QString path = destination_->text();
    if (path.isEmpty()) path = QDir(directory_).filePath(QStringLiteral("Archive.") + extension_);
    else if (!previousExtension.isEmpty() && path.endsWith(QLatin1Char('.') + previousExtension, Qt::CaseInsensitive))
        path = path.left(path.size() - previousExtension.size()) + extension_;
    destination_->setText(QDir::toNativeSeparators(path));
    updateSecurity();
}

void ArchiveCreationDialog::updateSecurity()
{
    const QByteArray format = format_->currentData().toString().toUtf8();
    const QByteArray variant = variant_->currentData().toString().toUtf8();
    peare_writer_create_capabilities capabilities = 0;
    if (peare_writer_get_create_capabilities(format.constData(), variant.constData(), &capabilities) != PEARE_WRITER_OK)
        catalogueError_ = QStringLiteral("Cannot read the Writer creation capabilities.");
    emptyOutputSupported_ = (capabilities & PEARE_WRITER_CREATE_EMPTY_OUTPUT) != 0;
    directoryInputSupported_ = (capabilities & PEARE_WRITER_CREATE_DIRECTORY_INPUT) != 0;
    findChild<QToolButton*>(QStringLiteral("addCreateFolder"))->setEnabled(directoryInputSupported_);
    emptyOutputNeedsExtension_ = (capabilities & PEARE_WRITER_CREATE_EMPTY_NEEDS_EXTENSION) != 0;
    emptyOutputExtensions_ = QString::fromUtf8(peare_writer_create_empty_extensions(format.constData()))
        .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    if (emptyOutputNeedsExtension_ && emptyOutputExtensions_.isEmpty())
        catalogueError_ = QStringLiteral("Cannot read the empty-output filename requirements.");
    peare_writer_create_security security{};
    const peare_writer_status status = peare_writer_get_create_security(format.constData(), variant.constData(), &security);
    if (status != PEARE_WRITER_OK) catalogueError_ = QStringLiteral("Cannot read the Writer security capabilities.");
    passwordSupported_ = status == PEARE_WRITER_OK && (security.capabilities & PEARE_WRITER_CREATE_PASSWORD);
    const bool requested = encryption_->isChecked();
    encryption_->setEnabled(passwordSupported_ || requested);
    encryptionMethod_->setText(passwordSupported_ ? QString::fromUtf8(security.method_name) : QString());
    const bool enabled = passwordSupported_ && requested;
    if (!enabled) {
        const QSignalBlocker passwordSignals(password_);
        const QSignalBlocker confirmationSignals(confirmation_);
        password_->setText(QString());
        confirmation_->setText(QString());
        showPassword_->setChecked(false);
    }
    passwordRow_->setVisible(requested);
    passwordLabel_->setVisible(requested);
    confirmation_->setVisible(requested);
    confirmationLabel_->setVisible(requested);
    passwordRow_->setEnabled(enabled);
    confirmation_->setEnabled(enabled);
    validate();
}

QString ArchiveCreationDialog::destinationPath() const
{
    QString path = QDir::fromNativeSeparators(destination_->text().trimmed());
    if (path.isEmpty()) return {};
    if (!extension_.isEmpty() && QFileInfo(path).suffix().isEmpty() && !QFileInfo(QDir(directory_).absoluteFilePath(path)).isDir())
        path += QLatin1Char('.') + extension_;
    return QDir::cleanPath(QDir(directory_).absoluteFilePath(path));
}

void ArchiveCreationDialog::addSources(const QStringList& paths)
{
    const QSignalBlocker blocker(sources_);
    QSet<QString> present;
    for (int i = 0; i < sources_->topLevelItemCount(); ++i)
        present.insert(sourceKey(sources_->topLevelItem(i)->text(1)));
    sources_->setUpdatesEnabled(false);
    for (const QString& path : paths) {
        const QString absolute = QFileInfo(path).absoluteFilePath();
        const QString key = sourceKey(absolute);
        if (present.contains(key)) continue;
        present.insert(key);
        auto* item = new QTreeWidgetItem(sources_);
        item->setText(0, QFileInfo(absolute).fileName());
        item->setText(1, QDir::toNativeSeparators(absolute));
        item->setToolTip(0, QStringLiteral("Edit name in archive"));
        item->setToolTip(1, item->text(1));
        item->setIcon(0, QFileInfo(absolute).isDir() ? pearegui::guiIcon(pearegui::GuiIcon::OpenFolder) : pearegui::fileTypeIcon(absolute));
        item->setFlags(item->flags() | Qt::ItemIsEditable);
    }
    sources_->setUpdatesEnabled(true);
    validate();
}

ArchiveCreationOptions ArchiveCreationDialog::options() const
{
    ArchiveCreationOptions value;
    value.format = format_->currentData().toString();
    value.variant = variant_->currentData().toString();
    value.filesystem = filesystem_->isEnabled() ? filesystem_->currentData().toString() : QString();
    value.destination = destinationPath();
    if (encryption_->isChecked() && passwordSupported_) value.password = password_->text();
    for (int i = 0; i < sources_->topLevelItemCount(); ++i) {
        value.names.append(sources_->topLevelItem(i)->text(0));
        value.sources.append(QDir::fromNativeSeparators(sources_->topLevelItem(i)->text(1)));
    }
    return value;
}

void ArchiveCreationDialog::validate()
{
    valid_ = false;
    QString error = catalogueError_;
    const ArchiveCreationOptions value = options();
    if (error.isEmpty() && (value.format.isEmpty() || value.variant.isEmpty()))
        error = QStringLiteral("No Writer format or variant is available.");
    if (error.isEmpty() && value.sources.isEmpty() && !emptyOutputSupported_)
        error = QStringLiteral("Select at least one input file for this format.");
    if (error.isEmpty() && value.destination.isEmpty()) error = QStringLiteral("No destination file.");
    if (error.isEmpty() && value.sources.isEmpty() && emptyOutputNeedsExtension_) {
        bool matches = false;
        for (const QString& extension : emptyOutputExtensions_)
            if (value.destination.endsWith(extension, Qt::CaseInsensitive)) { matches = true; break; }
        if (!matches)
            error = QStringLiteral("An empty output requires one of: %1.").arg(emptyOutputExtensions_.join(QStringLiteral(", ")));
    }
    if (error.isEmpty() && encryption_->isChecked()) {
        if (!passwordSupported_) error = QStringLiteral("The selected format cannot create encrypted archives.");
        else if (password_->text().isEmpty()) error = QStringLiteral("No password.");
        else if (password_->text() != confirmation_->text()) error = QStringLiteral("The passwords do not match.");
        else if (!validUtf8Text(password_->text()))
            error = QStringLiteral("The password contains an unsupported character.");
    }
    if (error.isEmpty() && !validUtf8Text(destination_->text()))
        error = QStringLiteral("The destination contains an unsupported character.");
    const QString destinationIdentity = resolvedPath(value.destination);
    for (int i = 0; error.isEmpty() && i < value.sources.size(); ++i) {
        const QFileInfo source(value.sources.at(i));
        if (!validUtf8Text(value.sources.at(i)) || !validUtf8Text(value.names.at(i)))
            error = QStringLiteral("An input path or archive name contains an unsupported character.");
        else if ((!source.isFile() && !source.isDir()) || !source.isReadable())
            error = QStringLiteral("Cannot read input: %1").arg(value.sources.at(i));
        else if (source.isDir() && !directoryInputSupported_)
            error = QStringLiteral("The selected format cannot store folders.");
        else if (source.isDir() && insideFolder(destinationIdentity, source.canonicalFilePath()))
            error = QStringLiteral("The destination is inside an input folder.");
        else if (samePath(destinationIdentity, resolvedPath(value.sources.at(i))))
            error = QStringLiteral("The destination is an input file.");
        else if (value.names.at(i).trimmed().isEmpty()) error = QStringLiteral("An input file has no archive name.");
    }
    for (const QString& path : protectedPaths_)
        if (error.isEmpty() && samePath(resolvedPath(path), destinationIdentity))
            error = QStringLiteral("The destination is the open source file.");
    if (error.isEmpty()) {
        const QFileInfo destination(value.destination);
        if (destination.isDir()) error = QStringLiteral("The destination is a folder.");
        QFileInfo parent(value.destination);
        while (error.isEmpty()) {
            if (parent.isSymLink() || parent.isJunction()) error = QStringLiteral("The destination contains a link. Choose its real folder instead.");
            else if (parent.exists() && !parent.isDir() && parent.absoluteFilePath() != destination.absoluteFilePath())
                error = QStringLiteral("A destination parent is a file.");
            const QString next = parent.absolutePath();
            if (next == parent.absoluteFilePath()) break;
            parent.setFile(next);
        }
        const QFileInfo directory(destination.absolutePath());
        if (error.isEmpty() && (!directory.isDir() || !directory.isWritable()))
            error = QStringLiteral("The destination folder is missing or not writable.");
    }
    valid_ = error.isEmpty();
    const QString destination = QDir::toNativeSeparators(value.destination);
    status_->setText(!valid_ ? error : value.sources.isEmpty()
        ? QStringLiteral("Empty output: %1").arg(destination) : destination);
    status_->setStyleSheet(valid_ ? QStringLiteral("color: #526267;") : QStringLiteral("color: #a52a2a;"));
    buttons_->button(QDialogButtonBox::Save)->setEnabled(valid_);
}

void ArchiveCreationDialog::accept()
{
    validate();
    if (valid_) QDialog::accept();
}
