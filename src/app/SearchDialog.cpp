#include "SearchDialog.h"
#include "GuiIcons.h"
#include "PeareApi.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QTabWidget>
#include <QTextCodec>
#include <QThread>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

namespace {

QString normalizedPath(QString path)
{
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (path.startsWith(QLatin1Char('/'))) path.remove(0, 1);
    while (path.endsWith(QLatin1Char('/'))) path.chop(1);
    return path;
}

bool isDirectory(const QString& type)
{
    return type.endsWith(QStringLiteral("_DIR"), Qt::CaseInsensitive) ||
        type.endsWith(QStringLiteral("_FOLDER"), Qt::CaseInsensitive) ||
        type.endsWith(QStringLiteral("_DIRECTORY"), Qt::CaseInsensitive);
}

QString entryPath(const QString& folder, const pearegui::ResourceContext& context)
{
    QStringList parts = folder.split(QChar(0x1f), Qt::SkipEmptyParts);
    const bool atLeaf = !parts.isEmpty() && parts.last() == context.language &&
        !(context.containerFormat == PEARE_CONTAINER_PE && parts.first() == QStringLiteral(".rsrc"));
    if (!atLeaf) {
        QString name = context.type == QStringLiteral("PE_HEADERS")
            ? QStringLiteral("PE headers") : context.identifier;
        QString language = context.language.trimmed();
        if (language.startsWith(QLatin1Char('#'))) language.remove(0, 1);
        bool numeric = false;
        const uint languageId = language.toUInt(&numeric, 0);
        if (!language.isEmpty() && language.compare(QStringLiteral("neutral"), Qt::CaseInsensitive) != 0 &&
            (!numeric || languageId != 0))
            name += QStringLiteral(" [%1]").arg(context.language);
        parts.push_back(name);
    }
    return parts.join(QLatin1Char('/'));
}

struct SearchOptions {
    SearchLocation location;
    QString name;
    QString content;
    QByteArray codec;
    QByteArray bytes;
    bool recursive = true;
    bool nested = false;
    bool matchCase = false;
};

struct OpenerDeleter {
    void operator()(peare_opener_handle handle) const { peare_opener_destroy(handle); }
};
using Opener = std::unique_ptr<peare_opener_handle_s, OpenerDeleter>;

class SearchResultItem final : public QTreeWidgetItem {
public:
    explicit SearchResultItem(QTreeWidget* parent) : QTreeWidgetItem(parent) {}
    bool operator<(const QTreeWidgetItem& other) const override {
        const int column = treeWidget()->sortColumn();
        if (column == 2) return data(2, Qt::UserRole).toULongLong() < other.data(2, Qt::UserRole).toULongLong();
        if (column == 3) return data(3, Qt::UserRole).toLongLong() < other.data(3, Qt::UserRole).toLongLong();
        return QTreeWidgetItem::operator<(other);
    }
};

}

class SearchWorker final : public QThread {
public:
    SearchWorker(SearchOptions options, QObject* parent)
        : QThread(parent), options_(std::move(options)) {}
    std::function<void(QJsonArray, QJsonArray, QJsonObject)> batchReady;

protected:
    void run() override {
        timer_.start();
        flushTimer_.start();
        const auto flags = options_.matchCase ? QRegularExpression::NoPatternOption
                                              : QRegularExpression::CaseInsensitiveOption;
        for (QString mask : options_.name.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
            mask = mask.trimmed();
            if (mask.isEmpty()) continue;
            if (!mask.contains(QLatin1Char('*')) && !mask.contains(QLatin1Char('?')))
                mask = QLatin1Char('*') + mask + QLatin1Char('*');
            masks_.push_back(QRegularExpression(QRegularExpression::wildcardToRegularExpression(mask), flags));
        }
        try {
            if (options_.location.local) scanLocal();
            else {
                Opener opener = openFile(options_.location.sourcePath, true);
                if (opener) scanArchive(opener.get(), options_.location.sourcePath, QString(), 0);
            }
        } catch (const std::exception& error) {
            addError(currentPath_, QString::fromLocal8Bit(error.what()));
        } catch (...) {
            addError(currentPath_, QStringLiteral("Unexpected search failure."));
        }
        flush(true);
        options_.location.password.fill(QChar(0));
        options_.location.privateKey.fill(0);
        options_.location.keyPassphrase.fill(QChar(0));
    }

private:
    bool stopped() const { return isInterruptionRequested() || limited_; }
    bool matchesName(const QString& name) const {
        if (masks_.isEmpty()) return true;
        for (const auto& mask : masks_) if (mask.match(name).hasMatch()) return true;
        return false;
    }
    void addError(const QString& path, const QString& message) {
        ++errorCount_;
        if (errorCount_ <= 1000) errors_.push_back(QJsonObject{
            {QStringLiteral("path"), path}, {QStringLiteral("message"), message}});
    }
    void flush(bool final = false) {
        if (!final && rows_.size() < 64 && flushTimer_.elapsed() < 100) return;
        QJsonObject progress{
            {QStringLiteral("scanned"), double(scanned_)}, {QStringLiteral("matches"), double(matches_)},
            {QStringLiteral("bytes_read"), double(bytesRead_)}, {QStringLiteral("errors"), double(errorCount_)},
            {QStringLiteral("links_skipped"), double(linksSkipped_)},
            {QStringLiteral("elapsed_ms"), double(timer_.elapsed())}, {QStringLiteral("path"), currentPath_},
            {QStringLiteral("cancelled"), isInterruptionRequested()},
            {QStringLiteral("limited"), limited_}, {QStringLiteral("complete"), final}};
        batchReady(rows_, errors_, progress);
        rows_ = QJsonArray();
        errors_ = QJsonArray();
        flushTimer_.restart();
    }
    void addResult(const QString& source, bool local, const QString& path, const QString& name,
                    quint64 size, qint64 offset) {
        if (matches_ == 10000) {
            limited_ = true;
            addError(path, QStringLiteral("Result limit reached (10000). Narrow the search."));
            return;
        }
        ++matches_;
        rows_.push_back(QJsonObject{{QStringLiteral("source"), source}, {QStringLiteral("local"), local},
            {QStringLiteral("path"), path}, {QStringLiteral("name"), name},
            {QStringLiteral("size"), double(size)}, {QStringLiteral("offset"), double(offset)},
            {QStringLiteral("content"), !options_.content.isEmpty()}});
        flush();
    }
    peare_status credentials(peare_opener_handle handle) const {
        QByteArray password = options_.location.password.toUtf8();
        peare_status status = peare_opener_set_password(handle,
            options_.location.password.isNull() ? nullptr : password.constData());
        password.fill(0);
        if (status == PEARE_STATUS_OK)
            status = peare_opener_set_tibx_private_key(handle,
                reinterpret_cast<const uint8_t*>(options_.location.privateKey.constData()),
                size_t(options_.location.privateKey.size()));
        if (status == PEARE_STATUS_OK) {
            QByteArray passphrase = options_.location.keyPassphrase.toUtf8();
            status = peare_opener_set_tibx_key_passphrase(handle,
                options_.location.keyPassphrase.isNull() ? nullptr : passphrase.constData());
            passphrase.fill(0);
        }
        return status;
    }
    Opener openFile(const QString& path, bool required) {
        peare_opener_handle handle = nullptr;
        peare_status status = peare_opener_create(&handle);
        Opener opener(handle);
        if (status == PEARE_STATUS_OK) status = credentials(handle);
        if (status == PEARE_STATUS_OK) status = peare_opener_open_file(handle, path.toUtf8().constData());
        if (status != PEARE_STATUS_OK) {
            if (required || (status != PEARE_STATUS_NOT_APPLICABLE && status != PEARE_STATUS_OPEN_FAILED))
                addError(path, pearegui::statusText(status));
            return Opener();
        }
        return opener;
    }
    qint64 findContent(quint64 size, const std::function<qint64(char*, qint64)>& read,
                        const QString& path) {
        if (options_.content.isEmpty()) return 0;
        QByteArray buffer(65536, '\0');
        QByteArray tailBytes;
        QString tailText;
        quint64 position = 0;
        qint64 characters = 0;
        std::unique_ptr<QTextDecoder> decoder;
        if (!options_.codec.isEmpty()) decoder.reset(QTextCodec::codecForName(options_.codec)->makeDecoder());
        while (position < size && !stopped()) {
            const qint64 count = read(buffer.data(), qint64(std::min<quint64>(quint64(buffer.size()), size - position)));
            if (count <= 0) {
                addError(path, QStringLiteral("Could not read the complete payload."));
                return -1;
            }
            bytesRead_ += quint64(count);
            if (decoder) {
                const QString text = tailText + decoder->toUnicode(buffer.constData(), int(count));
                const int match = text.indexOf(options_.content, 0,
                    options_.matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive);
                if (match >= 0) return characters - tailText.size() + match;
                characters += text.size() - tailText.size();
                tailText = text.right(options_.content.size() + 2);
            } else {
                const QByteArray bytes = tailBytes + QByteArray(buffer.constData(), int(count));
                const int match = bytes.indexOf(options_.bytes);
                if (match >= 0) return qint64(position) - tailBytes.size() + match;
                tailBytes = bytes.right(qMax(0, options_.bytes.size() - 1));
            }
            position += quint64(count);
            flush();
        }
        return -1;
    }
    void scanLocal() {
        const QString base = options_.location.folderPath.isEmpty() ? options_.location.sourcePath
            : QDir(options_.location.sourcePath).filePath(options_.location.folderPath);
        if (!QFileInfo(base).isDir() || !QFileInfo(base).isReadable()) {
            addError(base, QStringLiteral("Search folder is not readable."));
            return;
        }
        QStringList pending{base};
        while (!pending.isEmpty() && !stopped()) {
            const QString directory = pending.takeLast();
            if (!QFileInfo(directory).isReadable()) {
                addError(directory, QStringLiteral("Folder is not readable."));
                continue;
            }
            QDirIterator entries(directory, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            while (entries.hasNext() && !stopped()) {
                entries.next();
                const QFileInfo info = entries.fileInfo();
                currentPath_ = info.filePath();
                if (info.isSymLink() || info.isJunction()) { ++linksSkipped_; continue; }
                if (info.isDir()) {
                    if (options_.recursive) pending.push_back(info.filePath());
                    continue;
                }
                if (!info.isFile()) continue;
                ++scanned_;
                if (matchesName(info.fileName())) {
                    qint64 match = 0;
                    if (!options_.content.isEmpty()) {
                        QFile file(info.filePath());
                        if (!file.open(QIODevice::ReadOnly)) { addError(info.filePath(), file.errorString()); match = -1; }
                        else match = findContent(quint64(info.size()), [&file](char* data, qint64 capacity) {
                            return file.read(data, capacity);
                        }, info.filePath());
                    }
                    if (match >= 0 && !stopped()) addResult(options_.location.sourcePath, true,
                        QDir(options_.location.sourcePath).relativeFilePath(info.filePath()), info.fileName(),
                        quint64(info.size()), match);
                }
                if (options_.nested && !stopped()) {
                    Opener opener = openFile(info.filePath(), false);
                    if (opener) scanArchive(opener.get(), info.filePath(), QString(), 0);
                }
                flush();
            }
        }
    }
    void scanArchive(peare_opener_handle opener, const QString& source, const QString& prefix, int depth) {
        size_t folders = 0;
        peare_status status = peare_opener_get_folder_count(opener, &folders);
        if (status != PEARE_STATUS_OK) { addError(prefix, pearegui::statusText(status)); return; }
        const QString scope = options_.location.local ? QString() : normalizedPath(options_.location.folderPath);
        QStringList folderNames;
        QSet<QString> indexedParents;
        for (size_t folder = 0; folder < folders && !stopped(); ++folder) {
            peare_blob blob{};
            status = peare_opener_get_folder_type(opener, folder, &blob);
            const QString folderName = pearegui::blobToString(blob);
            peare_blob_free(&blob);
            folderNames.push_back(folderName);
            if (status != PEARE_STATUS_OK) { addError(prefix, pearegui::statusText(status)); continue; }
            QStringList parents = folderName.split(QChar(0x1f), Qt::SkipEmptyParts);
            while (!parents.isEmpty()) {
                indexedParents.insert(parents.join(QLatin1Char('/')));
                parents.removeLast();
            }
        }
        for (int folder = 0; folder < folderNames.size() && !stopped(); ++folder) {
            const QString folderName = folderNames.at(folder);
            size_t count = 0;
            status = peare_opener_get_resource_count(opener, folder, &count);
            if (status != PEARE_STATUS_OK) { addError(folderName, pearegui::statusText(status)); continue; }
            for (size_t index = 0; index < count && !stopped(); ++index) {
                peare_resource_handle handle = nullptr;
                status = peare_opener_open_resource_at(opener, folder, index, &handle);
                pearegui::Resource resource(handle);
                if (status != PEARE_STATUS_OK) { addError(folderName, pearegui::statusText(status)); continue; }
                const auto context = resource.context(&status);
                if (status != PEARE_STATUS_OK) { addError(folderName, pearegui::statusText(status)); continue; }
                const QString relative = entryPath(folderName, context);
                const QString path = prefix.isEmpty() ? relative : prefix + QLatin1Char('/') + relative;
                currentPath_ = path;
                const bool inScope = scope.isEmpty() || path.startsWith(scope + QLatin1Char('/'));
                const bool ancestor = !scope.isEmpty() && (scope == path || scope.startsWith(path + QLatin1Char('/')));
                const QString levelBase = prefix.size() > scope.size() ? prefix : scope;
                const QString within = levelBase.isEmpty() ? path : path.mid(levelBase.size() + 1);
                const bool atLevel = !within.contains(QLatin1Char('/'));
                const bool directory = isDirectory(context.type);
                const QString name = context.identifier;
                if (inScope && (options_.recursive || atLevel) && !directory) {
                    ++scanned_;
                    if (matchesName(name)) {
                        quint64 offset = 0;
                        const qint64 match = findContent(context.dataSize,
                            [&resource, &offset](char* data, qint64 capacity) {
                                size_t actual = 0;
                                const auto readStatus = resource.read(offset, data, size_t(capacity), &actual);
                                if (readStatus != PEARE_STATUS_OK) return qint64(-1);
                                offset += actual;
                                return qint64(actual);
                            }, path);
                        if (match >= 0 && !stopped()) addResult(source, false, path, name, context.dataSize, match);
                    }
                }
                if (context.isContainer && !(directory && indexedParents.contains(relative)) &&
                    (ancestor || (inScope && (directory ? options_.recursive : options_.nested && (options_.recursive || atLevel))))) {
                    if (depth >= 32) { addError(path, QStringLiteral("Nested depth limit reached (32).")); continue; }
                    peare_source_handle nestedSource = nullptr;
                    status = peare_resource_get_source(handle, &nestedSource);
                    peare_opener_handle nestedHandle = nullptr;
                    if (status == PEARE_STATUS_OK) status = peare_opener_create(&nestedHandle);
                    Opener nested(nestedHandle);
                    if (status == PEARE_STATUS_OK) status = credentials(nestedHandle);
                    if (status == PEARE_STATUS_OK) status = peare_opener_open(nestedHandle, nestedSource);
                    if (nestedSource) peare_source_destroy(nestedSource);
                    if (status != PEARE_STATUS_OK) addError(path, pearegui::statusText(status));
                    else scanArchive(nestedHandle, source, path, depth + 1);
                }
                flush();
            }
        }
    }

    SearchOptions options_;
    QVector<QRegularExpression> masks_;
    QJsonArray rows_;
    QJsonArray errors_;
    QElapsedTimer timer_;
    QElapsedTimer flushTimer_;
    QString currentPath_;
    quint64 scanned_ = 0;
    quint64 matches_ = 0;
    quint64 bytesRead_ = 0;
    quint64 errorCount_ = 0;
    quint64 linksSkipped_ = 0;
    bool limited_ = false;
};

SearchDialog::SearchDialog(SearchLocation location, QWidget* parent)
    : QDialog(parent), location_(std::move(location))
{
    location_.folderPath = normalizedPath(location_.folderPath);
    setObjectName(QStringLiteral("fileSearchDialog"));
    setWindowTitle(QStringLiteral("Find files"));
    setWindowFlag(Qt::Window, true);
    setAttribute(Qt::WA_DeleteOnClose);
    resize(860, 600);
    auto* layout = new QVBoxLayout(this);
    auto* source = new QLabel(QDir::toNativeSeparators(location_.sourcePath), this);
    source->setTextFormat(Qt::PlainText);
    source->setTextInteractionFlags(Qt::TextSelectableByMouse);
    source->setWordWrap(true);
    layout->addWidget(source);
    auto* fields = new QFormLayout;
    name_ = new QLineEdit(QStringLiteral("*"), this);
    name_->setObjectName(QStringLiteral("searchName"));
    name_->setPlaceholderText(QStringLiteral("*.txt; *.ini"));
    name_->setToolTip(QStringLiteral("Use * and ? wildcards. Separate masks with semicolons."));
    fields->addRow(QStringLiteral("File name:"), name_);
    content_ = new QLineEdit(this);
    content_->setObjectName(QStringLiteral("searchContent"));
    fields->addRow(QStringLiteral("Containing:"), content_);
    auto* contentOptions = new QHBoxLayout;
    encoding_ = new QComboBox(this);
    encoding_->setObjectName(QStringLiteral("searchEncoding"));
    for (const QString& encoding : {QStringLiteral("UTF-8"), QStringLiteral("UTF-16LE"),
            QStringLiteral("UTF-16BE"), QStringLiteral("ISO-8859-1"), QStringLiteral("Hex bytes")})
        encoding_->addItem(encoding);
    contentOptions->addWidget(encoding_);
    caseSensitive_ = new QCheckBox(QStringLiteral("Match case"), this);
    caseSensitive_->setObjectName(QStringLiteral("searchMatchCase"));
    contentOptions->addWidget(caseSensitive_);
    contentOptions->addStretch();
    fields->addRow(QStringLiteral("Encoding:"), contentOptions);
    scope_ = new QComboBox(this);
    scope_->setObjectName(QStringLiteral("searchScope"));
    scope_->addItem(location_.folderPath.isEmpty() ? QStringLiteral("Current source")
        : QStringLiteral("Current folder: %1").arg(location_.folderPath), location_.folderPath);
    if (!location_.folderPath.isEmpty()) scope_->addItem(QStringLiteral("Entire source"), QString());
    fields->addRow(QStringLiteral("Search in:"), scope_);
    layout->addLayout(fields);
    auto* options = new QHBoxLayout;
    recursive_ = new QCheckBox(QStringLiteral("Subfolders"), this);
    recursive_->setObjectName(QStringLiteral("searchRecursive"));
    recursive_->setChecked(true);
    nested_ = new QCheckBox(QStringLiteral("Inside nested containers"), this);
    nested_->setObjectName(QStringLiteral("searchNested"));
    nested_->setToolTip(QStringLiteral("Open nested containers by content; maximum depth 32."));
    options->addWidget(recursive_);
    options->addWidget(nested_);
    options->addStretch();
    layout->addLayout(options);
    auto* tabs = new QTabWidget(this);
    tabs_ = tabs;
    results_ = new QTreeWidget(tabs);
    results_->setObjectName(QStringLiteral("searchResults"));
    results_->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Path"), QStringLiteral("Size"), QStringLiteral("Match")});
    results_->setRootIsDecorated(false);
    results_->setUniformRowHeights(true);
    results_->setSortingEnabled(true);
    results_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    results_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    results_->setColumnWidth(0, 190);
    results_->setColumnWidth(2, 90);
    results_->setColumnWidth(3, 110);
    results_->sortItems(1, Qt::AscendingOrder);
    tabs->addTab(results_, QStringLiteral("Results"));
    errors_ = new QTreeWidget(tabs);
    errors_->setObjectName(QStringLiteral("searchErrors"));
    errors_->setHeaderLabels({QStringLiteral("Path"), QStringLiteral("Error")});
    errors_->setRootIsDecorated(false);
    errors_->header()->setSectionResizeMode(QHeaderView::Stretch);
    tabs->addTab(errors_, QStringLiteral("Errors"));
    layout->addWidget(tabs, 1);
    progress_ = new QProgressBar(this);
    progress_->setTextVisible(false);
    progress_->setFixedHeight(4);
    progress_->setRange(0, 1);
    layout->addWidget(progress_);
    status_ = new QLabel(QStringLiteral("Ready"), this);
    status_->setObjectName(QStringLiteral("searchStatus"));
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);
    auto* buttons = new QHBoxLayout;
    start_ = new QPushButton(QStringLiteral("Find"), this);
    start_->setObjectName(QStringLiteral("searchStart"));
    start_->setIcon(pearegui::guiIcon(pearegui::GuiIcon::Find));
    start_->setDefault(true);
    stop_ = new QPushButton(QStringLiteral("Stop"), this);
    stop_->setObjectName(QStringLiteral("searchStop"));
    stop_->setEnabled(false);
    goTo_ = new QPushButton(QStringLiteral("Go to file"), this);
    goTo_->setObjectName(QStringLiteral("searchGoTo"));
    goTo_->setIcon(pearegui::guiIcon(pearegui::GuiIcon::OpenFolder));
    goTo_->setEnabled(false);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    connect(start_, &QPushButton::clicked, this, &SearchDialog::startSearch);
    connect(stop_, &QPushButton::clicked, this, &SearchDialog::stopSearch);
    connect(goTo_, &QPushButton::clicked, this, &SearchDialog::goToResult);
    connect(close, &QPushButton::clicked, this, &SearchDialog::reject);
    connect(results_, &QTreeWidget::itemActivated, this, [this] { goToResult(); });
    connect(results_, &QTreeWidget::itemSelectionChanged, this, [this] { goTo_->setEnabled(results_->currentItem() != nullptr); });
    buttons->addWidget(start_);
    buttons->addWidget(stop_);
    buttons->addStretch();
    buttons->addWidget(goTo_);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    name_->selectAll();
    name_->setFocus();
}

SearchDialog::~SearchDialog()
{
    if (worker_) { worker_->requestInterruption(); worker_->wait(); }
    location_.password.fill(QChar(0));
    location_.privateKey.fill(0);
    location_.keyPassphrase.fill(QChar(0));
}

void SearchDialog::startSearch()
{
    if (worker_) return;
    SearchOptions options;
    options.location = location_;
    options.location.folderPath = normalizedPath(scope_->currentData().toString());
    options.name = name_->text();
    options.content = content_->text();
    options.recursive = recursive_->isChecked();
    options.nested = nested_->isChecked();
    options.matchCase = caseSensitive_->isChecked();
    if (encoding_->currentIndex() == 4 && !options.content.isEmpty()) {
        QString hex = options.content;
        hex.remove(QRegularExpression(QStringLiteral("\\s")));
        if (hex.isEmpty() || hex.size() % 2 || hex.contains(QRegularExpression(QStringLiteral("[^0-9a-fA-F]")))) {
            status_->setText(QStringLiteral("Enter complete hexadecimal byte pairs."));
            return;
        }
        options.bytes = QByteArray::fromHex(hex.toLatin1());
    } else options.codec = encoding_->currentText().toLatin1();
    results_->clear();
    errors_->clear();
    tabs_->setTabText(0, QStringLiteral("Results"));
    tabs_->setTabText(1, QStringLiteral("Errors"));
    setProperty("searchSummary", QJsonObject());
    setProperty("searchRunning", true);
    start_->setEnabled(false);
    stop_->setEnabled(true);
    goTo_->setEnabled(false);
    for (QWidget* field : QList<QWidget*>{name_, content_, scope_, encoding_, recursive_, nested_, caseSensitive_})
        field->setEnabled(false);
    progress_->setRange(0, 0);
    status_->setText(QStringLiteral("Searching..."));
    auto* worker = new SearchWorker(std::move(options), this);
    worker_ = worker;
    worker->batchReady = [this](QJsonArray rows, QJsonArray errors, QJsonObject progress) {
        QMetaObject::invokeMethod(this, [this, rows, errors, progress] {
        results_->setSortingEnabled(false);
        for (const auto& value : rows) {
            const auto row = value.toObject();
            auto* item = new SearchResultItem(results_);
            item->setText(0, row.value(QStringLiteral("name")).toString());
            const QString source = row.value(QStringLiteral("source")).toString();
            const QString path = row.value(QStringLiteral("path")).toString();
            item->setText(1, location_.local && !row.value(QStringLiteral("local")).toBool()
                ? QDir(location_.sourcePath).relativeFilePath(source) + QStringLiteral(" / ") + path : path);
            item->setToolTip(1, row.value(QStringLiteral("source")).toString() + QLatin1Char('\n') + item->text(1));
            item->setText(2, QString::number(quint64(row.value(QStringLiteral("size")).toDouble())));
            item->setData(2, Qt::UserRole, QVariant::fromValue<qulonglong>(quint64(row.value(QStringLiteral("size")).toDouble())));
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            if (row.value(QStringLiteral("content")).toBool()) item->setText(3,
                QStringLiteral("%1 %2").arg(encoding_->currentIndex() == 4 ? QStringLiteral("Byte") : QStringLiteral("Character"))
                    .arg(qint64(row.value(QStringLiteral("offset")).toDouble())));
            item->setData(3, Qt::UserRole, QVariant::fromValue<qlonglong>(qint64(row.value(QStringLiteral("offset")).toDouble())));
            item->setIcon(0, pearegui::fileTypeIcon(item->text(0)));
            item->setData(0, Qt::UserRole, row);
        }
        results_->setSortingEnabled(true);
        for (const auto& value : errors) {
            const auto row = value.toObject();
            new QTreeWidgetItem(errors_, {row.value(QStringLiteral("path")).toString(), row.value(QStringLiteral("message")).toString()});
        }
        tabs_->setTabText(0, QStringLiteral("Results (%1)").arg(progress.value(QStringLiteral("matches")).toDouble(), 0, 'f', 0));
        tabs_->setTabText(1, QStringLiteral("Errors (%1)").arg(progress.value(QStringLiteral("errors")).toDouble(), 0, 'f', 0));
        setProperty("searchSummary", progress);
        const bool final = progress.value(QStringLiteral("complete")).toBool();
        const QString state = !final ? QStringLiteral("Searching")
            : progress.value(QStringLiteral("cancelled")).toBool() ? QStringLiteral("Stopped")
            : progress.value(QStringLiteral("limited")).toBool() ? QStringLiteral("Limit reached")
            : progress.value(QStringLiteral("errors")).toDouble() ? QStringLiteral("Finished with errors") : QStringLiteral("Finished");
        status_->setText(QStringLiteral("%1 | %2 matches | %3 items | %4 content bytes | %5 errors | %6 links skipped")
            .arg(state).arg(progress.value(QStringLiteral("matches")).toDouble(), 0, 'f', 0)
            .arg(progress.value(QStringLiteral("scanned")).toDouble(), 0, 'f', 0)
            .arg(progress.value(QStringLiteral("bytes_read")).toDouble(), 0, 'f', 0)
            .arg(progress.value(QStringLiteral("errors")).toDouble(), 0, 'f', 0)
            .arg(progress.value(QStringLiteral("links_skipped")).toDouble(), 0, 'f', 0));
        status_->setToolTip(progress.value(QStringLiteral("path")).toString());
        }, Qt::QueuedConnection);
    };
    connect(worker, &QThread::finished, this, [this, worker] {
        worker_ = nullptr;
        worker->deleteLater();
        setProperty("searchRunning", false);
        progress_->setRange(0, 1);
        progress_->setValue(1);
        start_->setEnabled(true);
        stop_->setEnabled(false);
        for (QWidget* field : QList<QWidget*>{name_, content_, scope_, encoding_, recursive_, nested_, caseSensitive_})
            field->setEnabled(true);
        if (closePending_) QDialog::reject();
    });
    worker->start(QThread::LowPriority);
}

void SearchDialog::stopSearch()
{
    if (!worker_) return;
    worker_->requestInterruption();
    stop_->setEnabled(false);
    status_->setText(QStringLiteral("Stopping after the current read or container operation..."));
}

void SearchDialog::goToResult()
{
    if (locationRequested) {
        if (auto* item = results_->currentItem()) locationRequested(item->data(0, Qt::UserRole).toJsonObject());
    }
}

void SearchDialog::reject()
{
    if (worker_) { closePending_ = true; stopSearch(); return; }
    QDialog::reject();
}

void SearchDialog::closeEvent(QCloseEvent* event)
{
    if (worker_) { closePending_ = true; stopSearch(); event->ignore(); }
    else QDialog::closeEvent(event);
}
