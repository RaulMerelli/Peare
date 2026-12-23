#include "MainWindow.h"
#include <QFontMetrics>
#include "ArchiveCreationDialog.h"
#include "FileAssociationSettingsDialog.h"
#include <functional>
#include "GuiIcons.h"
#include "ImagePreviewWidget.h"
#include "ExtractionJob.h"
#include "SearchDialog.h"
#include "LocalDirectoryListing.h"
#include "peare/peare_writer.h"

#include <QAction>
#include <QActionGroup>
#include <QAbstractItemView>
#include <QApplication>
#include <QBuffer>
#include <QMetaObject>
#include <QComboBox>
#include <QCheckBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QCollator>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QFormLayout>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImageReader>
#include <QFrame>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPainter>
#include <QProgressDialog>
#include <QProxyStyle>
#include <QPushButton>
#include <QRegularExpression>
#include <QPixmap>
#include <QScrollArea>
#include <QScreen>
#include <QSemaphore>
#include <QSaveFile>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QSettings>
#include <QSet>
#include <QStatusBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOption>
#include <QStyleFactory>
#include <QSizePolicy>
#include <QToolButton>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QTimer>
#include <QThread>
#include <QTabWidget>
#include <QUrl>
#include <QVector>
#include <QVBoxLayout>

#include <cstring>
#include <exception>
#include <algorithm>
#include <functional>
#include <limits>
#include <mutex>
#include <atomic>
#include <climits>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

using pearegui::GuiIcon;
using pearegui::guiIcon;

namespace {

class CreationProgressDialog final : public QProgressDialog {
public:
    explicit CreationProgressDialog(QWidget* parent) : QProgressDialog(parent) {}
    std::function<void()> stop;
    void reject() override { if (stop) stop(); }
};

struct ArchiveBatchResult {
    peare_writer_status status = PEARE_WRITER_INTERNAL_ERROR;
    QString error;
    bool usesWorker = false;
    bool interactivePriority = false;
    int phases = 0;
};

ArchiveBatchResult runArchiveBatch(QWidget* parent, const QString& title, const QByteArray& destination,
    const QString& password, const peare_writer_create_options* options, size_t target,
    const std::vector<peare_writer_input_file>& inputs, int cancelPhase = -1) {
    ArchiveBatchResult result;
    CreationProgressDialog progress(parent);
    progress.setObjectName(QStringLiteral("archiveCreationProgress"));
    progress.setWindowTitle(title);
    progress.setLabelText(QStringLiteral("Scanning inputs..."));
    progress.setRange(0, 0);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), &progress);
    cancel->setObjectName(QStringLiteral("writerBatchCancel"));
    progress.setCancelButton(cancel);
    progress.setWindowFlags(progress.windowFlags() & ~Qt::WindowCloseButtonHint);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    if (auto* label = progress.findChild<QLabel*>()) label->setTextFormat(Qt::PlainText);
    struct State {
        std::atomic<bool> cancelled{false};
        std::mutex mutex;
        peare_writer_batch_phase phase = PEARE_WRITER_BATCH_SCANNING;
        QString name;
        size_t completed = 0;
        size_t total = 0;
        bool finalizing = false;
    } state;
    progress.stop = [&] {
        if (state.finalizing) return;
        state.cancelled.store(true);
        cancel->setEnabled(false);
        progress.setLabelText(QStringLiteral("Cancelling after the current input..."));
    };
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [&] {
        progress.stop();
        progress.show();
    });
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &progress, [&] {
        if (state.cancelled.load() || state.finalizing) return;
        std::lock_guard<std::mutex> lock(state.mutex);
        const bool scanning = state.phase == PEARE_WRITER_BATCH_SCANNING;
        progress.setLabelText((scanning ? QStringLiteral("Scanning: %1") : QStringLiteral("Adding: %1")).arg(state.name));
        progress.setRange(0, scanning ? 0 : int(qMin(state.total, size_t(INT_MAX))));
        progress.setValue(int(qMin(state.completed, size_t(INT_MAX))));
    });
    QEventLoop loop;
    auto* worker = QThread::create([&] {
        result.usesWorker = QThread::currentThread() != qApp->thread();
        result.interactivePriority = QThread::currentThread()->priority() == QThread::NormalPriority;
        peare_writer_handle writer = nullptr;
        const auto cleanup = qScopeGuard([&] { if (writer) peare_writer_destroy(writer); });
        try {
            result.status = peare_writer_create(&writer);
            if (result.status == PEARE_WRITER_OK && !password.isNull()) {
                QByteArray bytes = password.toUtf8();
                result.status = peare_writer_set_password(writer, bytes.constData());
                bytes.fill(0);
            }
            struct Context { State* state; CreationProgressDialog* dialog; QPushButton* cancel; int cancelPhase; int* phases; };
            Context context{&state, &progress, cancel, cancelPhase, &result.phases};
            if (result.status == PEARE_WRITER_OK)
                result.status = peare_writer_add_paths_to_ex(writer, destination.constData(), options, target,
                    inputs.data(), inputs.size(), [](void* pointer, peare_writer_batch_phase phase,
                        const char* name, size_t completed, size_t total) -> int {
                        auto* context = static_cast<Context*>(pointer);
                        auto* state = context->state;
                        *context->phases |= 1 << int(phase);
                        if (state->cancelled.load()) return 0;
                        {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            state->phase = phase;
                            state->name = QString::fromUtf8(name);
                            state->completed = completed;
                            state->total = total;
                        }
                        if (int(phase) == context->cancelPhase)
                            QMetaObject::invokeMethod(context->dialog, [context] { context->cancel->click(); }, Qt::BlockingQueuedConnection);
                        if (state->cancelled.load()) return 0;
                        if (phase == PEARE_WRITER_BATCH_FINALIZING) {
                            QMetaObject::invokeMethod(context->dialog, [context] {
                                context->state->finalizing = true;
                                context->cancel->setEnabled(false);
                                context->dialog->setRange(0, 0);
                                context->dialog->setLabelText(QStringLiteral("Finalizing archive..."));
                            }, Qt::BlockingQueuedConnection);
                        }
                        return !state->cancelled.load();
                    }, &context);
            if (result.status != PEARE_WRITER_OK) {
                const char* detail = writer ? peare_writer_last_error(writer) : nullptr;
                result.error = QString::fromUtf8(detail && *detail ? detail : peare_writer_status_message(result.status));
            }
        } catch (const std::exception& failure) {
              result.status = PEARE_WRITER_INTERNAL_ERROR;
            result.error = QString::fromLocal8Bit(failure.what());
        } catch (...) {
              result.status = PEARE_WRITER_INTERNAL_ERROR;
            result.error = QStringLiteral("Unexpected archive write failure.");
        }
    });
    QObject::connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    timer.start(50);
    progress.show();
    worker->start(QThread::NormalPriority);
    loop.exec();
    worker->wait();
    timer.stop();
    progress.hide();
    delete worker;
    return result;
}

class NavigationMenuStyle final : public QProxyStyle {
public:
    explicit NavigationMenuStyle(QObject* parent)
        : QProxyStyle(QStyleFactory::create(QApplication::style()->objectName())) { setParent(parent); }
    int styleHint(StyleHint hint, const QStyleOption* option = nullptr,
                  const QWidget* widget = nullptr, QStyleHintReturn* data = nullptr) const override {
        return hint == QStyle::SH_Menu_Scrollable ? 1 : QProxyStyle::styleHint(hint, option, widget, data);
    }
};

struct OpenCredentials {
    QString password;
    QByteArray tibxPrivateKey;
    QString tibxKeyPassphrase;
    bool mixed = false;
    ~OpenCredentials() {
        password.fill(QChar(0));
        tibxPrivateKey.fill(0);
        tibxKeyPassphrase.fill(QChar(0));
    }
};

bool isCredentialStatus(peare_status status) {
    return status == PEARE_STATUS_PASSWORD_REQUIRED || status == PEARE_STATUS_PASSWORD_INVALID ||
        status == PEARE_STATUS_PRIVATE_KEY_REQUIRED || status == PEARE_STATUS_PRIVATE_KEY_INVALID ||
        status == PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_REQUIRED ||
        status == PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID ||
        status == PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED;
}

void showCredentialWarning(QWidget* parent, const QString& title, const QString& message) {
    QDialog dialog(parent);
    dialog.setObjectName(QStringLiteral("credentialWarningDialog"));
    dialog.setWindowTitle(title);
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QLabel* label = new QLabel(message, &dialog);
    label->setObjectName(QStringLiteral("credentialWarningText"));
    label->setWordWrap(true);
    layout->addWidget(label);
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
    buttons->setObjectName(QStringLiteral("credentialWarningButtons"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
}

bool promptCredentials(QWidget* parent, const QString& sourceName, peare_status status,
                       OpenCredentials* credentials) {
    if (status == PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_REQUIRED ||
        status == PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID) {
        for (;;) {
            QInputDialog dialog(parent);
            dialog.setObjectName(QStringLiteral("credentialKeyPassphraseDialog"));
            dialog.setWindowTitle(QStringLiteral("Private key"));
            dialog.setLabelText(status == PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID
                ? QStringLiteral("The private key passphrase is incorrect. Try again for %1").arg(sourceName)
                : QStringLiteral("Enter the private key passphrase for %1").arg(sourceName));
            dialog.setTextEchoMode(QLineEdit::Password);
            if (dialog.exec() != QDialog::Accepted) return false;
            QString passphrase = dialog.textValue();
            dialog.setTextValue(QString());
            if (passphrase.contains(QChar(0))) {
                passphrase.fill(QChar(0));
                showCredentialWarning(parent, QStringLiteral("Private key"),
                                      QStringLiteral("The passphrase cannot contain a NUL character."));
                continue;
            }
            if (passphrase.isNull()) passphrase = QStringLiteral("");
            credentials->tibxKeyPassphrase.fill(QChar(0));
            credentials->tibxKeyPassphrase = passphrase;
            passphrase.fill(QChar(0));
            return true;
        }
    }
    bool key = status == PEARE_STATUS_PRIVATE_KEY_REQUIRED || status == PEARE_STATUS_PRIVATE_KEY_INVALID;
    if (status == PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED) credentials->mixed = true;
    const bool invalid = status == PEARE_STATUS_PASSWORD_INVALID || status == PEARE_STATUS_PRIVATE_KEY_INVALID;
    const bool choose = status == PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED ||
        (credentials->mixed && invalid);
    if (choose && invalid) {
        const QString message = status == PEARE_STATUS_PRIVATE_KEY_INVALID
            ? QStringLiteral("The private key is invalid or the archive is damaged.")
            : QStringLiteral("The password is incorrect or the archive is damaged.");
        showCredentialWarning(parent, QStringLiteral("Encrypted archive"), message);
    }
    if (choose) {
        QDialog choice(parent);
        choice.setObjectName(QStringLiteral("credentialChoiceDialog"));
        choice.setWindowTitle(QStringLiteral("Encrypted archive"));
        QVBoxLayout* layout = new QVBoxLayout(&choice);
        QLabel* label = new QLabel(QStringLiteral("Choose credentials for %1").arg(sourceName), &choice);
        label->setWordWrap(true);
        layout->addWidget(label);
        QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &choice);
        buttons->setObjectName(QStringLiteral("credentialChoiceButtons"));
        QPushButton* passwordButton = buttons->addButton(QStringLiteral("Password"), QDialogButtonBox::ActionRole);
        QPushButton* keyButton = buttons->addButton(QStringLiteral("Private key"), QDialogButtonBox::ActionRole);
        passwordButton->setObjectName(QStringLiteral("credentialPasswordButton"));
        keyButton->setObjectName(QStringLiteral("credentialPrivateKeyButton"));
        QObject::connect(passwordButton, &QPushButton::clicked, &choice, [&choice, &key] { key = false; choice.accept(); });
        QObject::connect(keyButton, &QPushButton::clicked, &choice, [&choice, &key] { key = true; choice.accept(); });
        QObject::connect(buttons, &QDialogButtonBox::rejected, &choice, &QDialog::reject);
        layout->addWidget(buttons);
        if (choice.exec() != QDialog::Accepted) return false;
    }
    if (!key) {
        bool accepted = false;
        const QString prompt = status == PEARE_STATUS_PASSWORD_INVALID && !choose
            ? QStringLiteral("The password is incorrect or the archive is damaged. Try again for %1").arg(sourceName)
            : QStringLiteral("Enter the password for %1").arg(sourceName);
        QString password = QInputDialog::getText(parent, QStringLiteral("Encrypted archive"), prompt,
                                                  QLineEdit::Password, QString(), &accepted);
        if (!accepted) return false;
        if (password.isNull()) password = QStringLiteral("");
        credentials->password.fill(QChar(0));
        credentials->password = password;
        password.fill(QChar(0));
        if (choose) {
            credentials->tibxPrivateKey.fill(0);
            credentials->tibxPrivateKey.clear();
            credentials->tibxKeyPassphrase.fill(QChar(0));
            credentials->tibxKeyPassphrase.clear();
        }
        return true;
    }
    if (status == PEARE_STATUS_PRIVATE_KEY_INVALID && !choose)
        showCredentialWarning(parent, QStringLiteral("Encrypted archive"),
                              QStringLiteral("The private key is invalid or the archive is damaged."));
    for (;;) {
        QFileDialog dialog(parent, QStringLiteral("Select private key"));
        dialog.setOption(QFileDialog::DontUseNativeDialog);
        dialog.setFileMode(QFileDialog::ExistingFile);
        if (dialog.exec() != QDialog::Accepted) return false;
        const QString path = dialog.selectedFiles().value(0);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 ||
            file.size() > std::numeric_limits<int>::max()) {
            showCredentialWarning(parent, QStringLiteral("Private key"),
                                  QStringLiteral("Cannot read the private key file."));
            continue;
        }
        const qint64 size = file.size();
        QByteArray data = file.readAll();
        if (file.error() != QFile::NoError || data.size() != size) {
            data.fill(0);
            showCredentialWarning(parent, QStringLiteral("Private key"),
                                  QStringLiteral("Cannot read the private key file."));
            continue;
        }
        credentials->tibxPrivateKey.fill(0);
        credentials->tibxPrivateKey.swap(data);
        credentials->tibxKeyPassphrase.fill(QChar(0));
        credentials->tibxKeyPassphrase.clear();
        if (choose) {
            credentials->password.fill(QChar(0));
            credentials->password = QString();
        }
        return true;
    }
}

bool writerProbeApplicable(peare_container_format format) {
    return format != PEARE_CONTAINER_UFS && format != PEARE_CONTAINER_TIB &&
           format != PEARE_CONTAINER_TIBX;
}
enum ItemRole {
    TypeRole = Qt::UserRole + 1,
    NameRole,
    LanguageRole,
    OffsetRole,
    SizeRole,
    CodePageRole,
    FolderIndexRole,
    ResourceIndexRole,
    BaseIdRole,
    SessionRole, // pearegui::Session* that owns this item's folder/resource index
    PendingRole, // true: a lazy container whose children are not populated yet
    PlaceholderRole,
    EmbeddedIconQueuedRole,
    LocalPathRole,
    ChildSessionRole,
    DirectoryLoadedRole,
    DisplayTypeRole,
    ExpansionErrorRole,
    DirectResourceRole,
    DirectPayloadIndexRole,
    DirectCollectionRole,
    DetailsSourceRole = Qt::UserRole + 100 // QTreeWidgetItem* backing a Details row
};

const quint64 kMaxHexPreviewBytes = 1024 * 1024;
const quint64 kMaxDecodePreviewBytes = 16 * 1024 * 1024;
constexpr int kFontGlyphMapPageSize = 256;

bool hasVisibleLanguage(const QString& language) {
    QString value = language.trimmed();
    if (value.isEmpty()) return false;

    if (value.startsWith(QLatin1Char('#'))) value.remove(0, 1);

    if (value.compare(QStringLiteral("neutral"), Qt::CaseInsensitive) == 0) return false;

    bool numeric = false;
    const uint languageId = value.toUInt(&numeric, 0);
    return !numeric || languageId != 0;
}

QString formatDetailsSize(qulonglong bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    const int precision = unit == 0 ? 0 : (value < 10.0 ? 2 : (value < 100.0 ? 1 : 0));
    return QStringLiteral("%1 %2").arg(QString::number(value, 'f', precision),
                                       QString::fromLatin1(units[unit]));
}

QString fileNameExtension(QString fileName) {
    const int slash = qMax(fileName.lastIndexOf(QLatin1Char('/')),
                           fileName.lastIndexOf(QLatin1Char('\\')));
    if (slash >= 0)
        fileName.remove(0, slash + 1);

    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == fileName.size() - 1)
        return {};
    return fileName.mid(dot + 1).toLower();
}

bool hasFileExtension(const QString& fileName) {
    return !fileNameExtension(fileName).isEmpty();
}

bool hasEmbeddedExecutableIcon(const QString& fileName) {
    return fileNameExtension(fileName) == QStringLiteral("exe");
}

QString iconNameForItem(QTreeWidgetItem* item) {
    if (!item)
        return {};
    const QString resourceName = item->data(0, NameRole).toString();
    return resourceName.isEmpty() ? item->text(0) : resourceName;
}

bool isDirectoryEntryType(const QString& type) {
    return type.endsWith(QStringLiteral("_DIR"), Qt::CaseInsensitive) ||
           type.endsWith(QStringLiteral("_FOLDER"), Qt::CaseInsensitive) ||
           type.endsWith(QStringLiteral("_DIRECTORY"), Qt::CaseInsensitive);
}

bool isFileEntryType(const QString& type) {
    return type.endsWith(QStringLiteral("_FILE"), Qt::CaseInsensitive) ||
           type.endsWith(QStringLiteral("_LINK"), Qt::CaseInsensitive) ||
           type.startsWith(QStringLiteral("WAD2_LUMP_TYPE_")) ||
           type.startsWith(QStringLiteral("WAD3_LUMP_TYPE_"));
}

bool itemIsDirectoryLike(QTreeWidgetItem* item) {
    if (!item)
        return false;
    if (item->data(0, LocalPathRole).isValid())
        return item->data(0, TypeRole).toString().startsWith(QStringLiteral("LOCAL_DIRECTORY"));

    const QVariant typeValue = item->data(0, TypeRole);
    if (!typeValue.isValid())
        return item->childCount() > 0;
    const QString type = typeValue.toString();
    if (isDirectoryEntryType(type))
        return true;
    if (isFileEntryType(type))
        return false;
    return item->childCount() > 0;
}

bool itemIsFileLike(QTreeWidgetItem* item) {
    if (!item)
        return false;
    if (item->data(0, LocalPathRole).isValid() && item->data(0, TypeRole).toString() == QStringLiteral("LOCAL_CONTAINER"))
        return true;
    if (item->data(0, LocalPathRole).isValid())
        return !QFileInfo(item->data(0, LocalPathRole).toString()).isDir();

    const QVariant typeValue = item->data(0, TypeRole);
    if (!typeValue.isValid())
        return false;
    const QString type = typeValue.toString();
    if (isDirectoryEntryType(type))
        return false;
    return isFileEntryType(type) || hasFileExtension(iconNameForItem(item));
}

QString itemDisplayType(QTreeWidgetItem* item) {
    if (!item) return {};
    if (item->data(0, DisplayTypeRole).isValid()) return item->data(0, DisplayTypeRole).toString();
    const QString type = item->data(0, TypeRole).toString();
    if ((item->data(0, LocalPathRole).isValid() &&
         type.startsWith(QStringLiteral("LOCAL_DIRECTORY"))) ||
        !item->data(0, TypeRole).isValid() || isDirectoryEntryType(type))
        return QStringLiteral("Folder");
    const quintptr childId = item->data(0, ChildSessionRole).toULongLong();
    const auto* child = reinterpret_cast<const pearegui::Session*>(childId);
    if (child && child->isOpen()) return pearegui::containerName(child->containerFormat());
    if (isFileEntryType(type) || item->data(0, LocalPathRole).isValid()) {
        const QString name = iconNameForItem(item);
        return pearegui::fileDisplayType(name);
    }
    return type;
}

QString formatRawDump(const QByteArray& data) {
    if (data.isEmpty()) return QStringLiteral("No data.");

    static const char hexDigits[] = "0123456789ABCDEF";
    const qsizetype lineCount = (data.size() + 15) / 16;
    QString result;
    result.reserve(int(lineCount * 76 + 2));

    for (qsizetype line = 0; line < data.size(); line += 16) {
        const int lineLength = int(qMin<qsizetype>(16, data.size() - line));
        result += QString::number(line, 16).toUpper().rightJustified(4, QLatin1Char('0'));
        result += QStringLiteral(": ");

        for (int column = 0; column < 16; ++column) {
            if (column < lineLength) {
                const uchar value = uchar(data.at(line + column));
                result += QLatin1Char(hexDigits[value >> 4]);
                result += QLatin1Char(hexDigits[value & 0x0F]);
                result += QLatin1Char(' ');
            } else {
                result += QStringLiteral("   ");
            }
        }

        result += QStringLiteral("| ");
        for (int column = 0; column < lineLength; ++column) {
            const uchar value = uchar(data.at(line + column));
            result += (value >= 32 && value <= 126) ? QChar(value) : QChar(u'.');
        }
        result += QStringLiteral("\r\n");
    }

    result += QStringLiteral("\r\n");
    return result;
}

bool localDirectory(const QTreeWidgetItem* item) {
    if (!item || !item->data(0, LocalPathRole).isValid()) return false;
    return item->data(0, TypeRole).toString().startsWith(QStringLiteral("LOCAL_DIRECTORY"));
}

#ifdef Q_OS_WIN
bool createWindowsJunction(const QString& linkPath, const QString& targetPath) {
    struct MountPointReparseBuffer {
        ULONG ReparseTag;
        USHORT ReparseDataLength;
        USHORT Reserved;
        USHORT SubstituteNameOffset;
        USHORT SubstituteNameLength;
        USHORT PrintNameOffset;
        USHORT PrintNameLength;
        WCHAR PathBuffer[1];
    };
    if (!CreateDirectoryW(reinterpret_cast<LPCWSTR>(linkPath.utf16()), nullptr)) return false;
    HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(linkPath.utf16()), GENERIC_WRITE, 0,
                                nullptr, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(reinterpret_cast<LPCWSTR>(linkPath.utf16()));
        return false;
    }

    QString absolute = QDir::toNativeSeparators(QFileInfo(targetPath).absoluteFilePath());
    if (absolute.startsWith(QStringLiteral("\\\\?\\"))) absolute.remove(0, 4);
    const bool unc = absolute.startsWith(QStringLiteral("\\\\"));
    const std::wstring substitute = unc
        ? L"\\??\\UNC\\" + absolute.mid(2).toStdWString()
        : L"\\??\\" + absolute.toStdWString();
    const std::wstring printName = absolute.toStdWString();
    const DWORD substituteBytes = DWORD(substitute.size() * sizeof(wchar_t));
    const DWORD printBytes = DWORD(printName.size() * sizeof(wchar_t));
    const DWORD dataBytes = DWORD(8 + substituteBytes + sizeof(wchar_t) + printBytes);
    std::vector<BYTE> buffer(offsetof(MountPointReparseBuffer, PathBuffer) + dataBytes);
    auto* reparse = reinterpret_cast<MountPointReparseBuffer*>(buffer.data());
    reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    reparse->ReparseDataLength = USHORT(dataBytes);
    reparse->Reserved = 0;
    reparse->SubstituteNameOffset = 0;
    reparse->SubstituteNameLength = USHORT(substituteBytes);
    reparse->PrintNameOffset = USHORT(substituteBytes + sizeof(wchar_t));
    reparse->PrintNameLength = USHORT(printBytes);
    wchar_t* names = reparse->PathBuffer;
    std::memcpy(names, substitute.data(), substituteBytes);
    names[substitute.size()] = L'\0';
    std::memcpy(names + substitute.size() + 1, printName.data(), printBytes);

    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, reparse,
                                    DWORD(buffer.size()), nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
    if (!ok) RemoveDirectoryW(reinterpret_cast<LPCWSTR>(linkPath.utf16()));
    return ok != FALSE;
}

bool removeFilesystemEntry(const QString& path) {
    const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16()));
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        if (attributes & FILE_ATTRIBUTE_DIRECTORY)
            return RemoveDirectoryW(reinterpret_cast<LPCWSTR>(path.utf16())) != FALSE;
        return DeleteFileW(reinterpret_cast<LPCWSTR>(path.utf16())) != FALSE;
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return DeleteFileW(reinterpret_cast<LPCWSTR>(path.utf16())) != FALSE;
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries)
        if (!removeFilesystemEntry(entry.absoluteFilePath())) return false;
    return RemoveDirectoryW(reinterpret_cast<LPCWSTR>(path.utf16())) != FALSE;
}

bool renameFilesystemEntry(const QString& from, const QString& to) {
    return MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),
                       reinterpret_cast<LPCWSTR>(to.utf16()), MOVEFILE_WRITE_THROUGH) != FALSE;
}
#else
bool removeFilesystemEntry(const QString& path) {
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isDir()) return QFile::remove(path);
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries)
        if (!removeFilesystemEntry(entry.absoluteFilePath())) return false;
    return QDir().rmdir(path);
}

bool renameFilesystemEntry(const QString& from, const QString& to) {
    return QFile::rename(from, to) || QDir().rename(from, to);
}
#endif
} // namespace

class PreviewTitleLabel final : public QLabel {
public:
    explicit PreviewTitleLabel(QWidget* parent) : QLabel(parent) {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setMinimumWidth(0);
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        setToolTip(text());
        const QRect area = contentsRect().adjusted(margin(), 0, -margin(), 0);
        if (fontMetrics().boundingRect(text()).width() <= area.width()) {
            QLabel::paintEvent(event);
            return;
        }
        QPainter painter(this);
        QStyleOption option;
        option.initFrom(this);
        style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, this);
        painter.setPen(palette().color(foregroundRole()));
        painter.drawText(area, alignment(), fontMetrics().elidedText(text(), Qt::ElideMiddle, area.width()));
    }
};

class BrowserDetailsItem final : public QTreeWidgetItem {
public:
    explicit BrowserDetailsItem(const QStringList& labels)
        : QTreeWidgetItem(labels) {}

    bool operator<(const QTreeWidgetItem& other) const override {
        const int column = treeWidget()->sortColumn();
        const bool directory = data(0, Qt::UserRole).toBool();
        const bool otherDirectory = other.data(0, Qt::UserRole).toBool();
        if (directory != otherDirectory) {
            const bool ascending = treeWidget()->header()->sortIndicatorOrder() == Qt::AscendingOrder;
            return ascending ? directory : otherDirectory;
        }
        if (column >= 2) {
            const qulonglong left = data(column, Qt::UserRole).toULongLong();
            const qulonglong right = other.data(column, Qt::UserRole).toULongLong();
            if (left != right) return left < right;
        }
        static const QCollator collator = [] {
            QCollator value;
            value.setCaseSensitivity(Qt::CaseInsensitive);
            value.setNumericMode(true);
            return value;
        }();
        const int compared = collator.compare(text(column), other.text(column));
        return compared ? compared < 0 : collator.compare(text(0), other.text(0)) < 0;
    }
};

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Peare"));
    resize(1280, 800);
    setMinimumSize(900, 560);
    setStyleSheet(QStringLiteral(
        "QMainWindow { background: #f1f4f5; }"
        "QMenuBar { background: #ffffff; color: #263238; border-bottom: 1px solid #dbe2e4; }"
        "QMenuBar::item { padding: 7px 11px; background: transparent; }"
        "QMenuBar::item:selected { background: #e8f2f0; color: #145e55; }"
        "QMenu { background: #ffffff; border: 1px solid #cfd8dc; padding: 4px; }"
        "QMenu::item { padding: 7px 28px 7px 28px; color: #263238; }"
        "QMenu::item:selected { background: #e8f2f0; color: #145e55; }"
        "QToolBar#mainToolbar { background: #ffffff; border: none; border-bottom: 1px solid #dbe2e4; "
            "spacing: 5px; padding: 5px 10px; }"
        "QToolBar#mainToolbar QToolButton { color: #263238; background: transparent; border: 1px solid transparent; "
            "border-radius: 4px; padding: 5px 7px; min-width: 72px; min-height: 48px; }"
        "QToolBar#mainToolbar QToolButton:hover { background: #f0f5f4; border-color: #d5e5e1; }"
        "QToolBar#mainToolbar QToolButton:pressed { background: #dcece8; }"
        "QToolBar#mainToolbar QToolButton:checked { background: #e8f2f0; border-color: #b8d8d0; }"
        "QToolBar#mainToolbar QToolButton:disabled { color: #9aa7aa; }"
        "QToolBar#mainToolbar QToolButton::menu-button { width: 12px; border: none; background: transparent; }"
        "QToolBar#mainToolbar QToolButton::menu-button:hover { background: #dcece8; }"
        "QToolBar::separator { width: 1px; margin: 4px 4px; background: #dbe2e4; }"
        "QWidget#navigationBar { background: #f1f4f5; }"
        "QWidget#sourceBar { background: #ffffff; border-bottom: 1px solid #dbe2e4; }"
        "QLabel#sourceName { font-weight: 600; color: #263238; }"
        "QLabel#sourceFormat { color: #526267; padding: 0 8px; }"
        "QTabWidget::pane { border: none; }"
        "QTabBar::tab { background: #f2f5f5; color: #435358; padding: 6px 10px; border-bottom: 2px solid transparent; }"
        "QTabBar::tab:selected { background: #ffffff; color: #155c55; border-bottom-color: #378f83; }"
        "QWidget#navigationBar QToolButton { color: #435358; border: 1px solid transparent; "
            "border-radius: 4px; }"
        "QWidget#navigationBar QToolButton:hover { background: #e4efec; border-color: #d5e5e1; }"
        "QWidget#navigationBar QToolButton::menu-button { width: 11px; border: none; background: transparent; }"
        "QWidget#navigationBar QToolButton::menu-button:hover { background: #dcece8; }"
        "QLineEdit { color: #263238; background: #ffffff; border: 1px solid #cbd5d8; "
            "border-radius: 4px; padding: 6px 8px; selection-background-color: #b8ddd5; }"
        "QLineEdit:focus { border-color: #378f83; }"
        "QTreeWidget { color: #263238; background: #ffffff; alternate-background-color: #f7f9f9; "
            "border: 1px solid #dbe2e4; outline: 0; }"
        "QTreeWidget::item { min-height: 22px; padding: 2px 5px; border: none; }"
        "QTreeWidget::item:hover { background: #f1f6f5; }"
        "QTreeWidget::item:selected { color: #164d46; background: #dcefeb; }"
        "QHeaderView::section { color: #526267; background: #f2f5f5; border: none; "
            "border-bottom: 1px solid #dbe2e4; padding: 7px 9px; font-weight: 600; }"
        "QSplitter::handle { background: #e4e9ea; }"
        "QSplitter::handle:hover { background: #bdd8d3; }"
        "QLabel#resourceStatusLabel { color: #435358; background: #f6f8f8; "
            "border: none; border-bottom: 1px solid #dbe2e4; padding: 6px 8px; font-weight: 600; }"
        "QStatusBar { color: #58676b; background: #f7f9f9; border-top: 1px solid #dbe2e4; }"
        "QStatusBar::item { border: none; }"
        "QLabel#statusSummaryLabel { color: #435358; padding: 0 8px; }"));
    buildMenus();
    buildCentralUi();
    setDetailsMode(true);
    workspaceSettingsPath_ = QString::fromLocal8Bit(qgetenv("PEARE_GUI_SETTINGS_FILE"));
    if (workspaceSettingsPath_.isEmpty() && QApplication::platformName() != QStringLiteral("offscreen"))
        workspaceSettingsPath_ = settingsIcons_.settingsFilePath();
    restoreWorkspace();
}

void MainWindow::restoreWorkspace() {
    if (workspaceSettingsPath_.isEmpty()) return;
    QSettings settings(workspaceSettingsPath_, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("GUI"));
    restoreGeometry(settings.value(QStringLiteral("geometry")).toByteArray());
    const bool details = settings.value(QStringLiteral("details"), true).toBool();
    if (auto* action = findChild<QAction*>(details ? QStringLiteral("detailsViewAction")
                                                  : QStringLiteral("treeViewAction"))) action->trigger();
    showTreeAction_->setChecked(settings.value(QStringLiteral("tree"), true).toBool());
    showNavigationAction_->setChecked(settings.value(QStringLiteral("navigation"), true).toBool());
    showPreviewAction_->setChecked(settings.value(QStringLiteral("preview"), true).toBool());
    if (!showNavigationAction_->isChecked() && !showPreviewAction_->isChecked())
        showNavigationAction_->setChecked(true);
    showOffsetsAction_->setChecked(settings.value(QStringLiteral("offsets"), false).toBool());
    splitter_->restoreState(settings.value(QStringLiteral("splitter")).toByteArray());
    browserSplitter_->restoreState(settings.value(QStringLiteral("browserSplitter")).toByteArray());
    detailsView_->header()->restoreState(settings.value(QStringLiteral("columns")).toByteArray());
    detailsView_->setColumnHidden(3, !showOffsetsAction_->isChecked());
}

void MainWindow::saveWorkspace() {
    if (workspaceSettingsPath_.isEmpty()) return;
    QSettings settings(workspaceSettingsPath_, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("GUI"));
    settings.setValue(QStringLiteral("geometry"), saveGeometry());
    settings.setValue(QStringLiteral("details"), detailsMode_);
    settings.setValue(QStringLiteral("tree"), showTreeAction_->isChecked());
    settings.setValue(QStringLiteral("navigation"), showNavigationAction_->isChecked());
    settings.setValue(QStringLiteral("preview"), showPreviewAction_->isChecked());
    settings.setValue(QStringLiteral("offsets"), showOffsetsAction_->isChecked());
    if (!directImageMode_) {
        settings.setValue(QStringLiteral("splitter"), splitter_->saveState());
        settings.setValue(QStringLiteral("browserSplitter"), browserSplitter_->saveState());
    }
    settings.setValue(QStringLiteral("columns"), detailsView_->header()->saveState());
}

MainWindow::~MainWindow() {
    cancelLocalTask();
    for (const auto& thread : localThreads_) {
        if (!thread) continue;
        thread->requestInterruption();
        thread->wait();
    }
    if (iconLoadThread_ && iconLoadThread_->isRunning())
        iconLoadThread_->wait();
}

void MainWindow::startBackgroundIconLoading(
    const QString& settingsPathOverride, std::function<void(size_t)> completion) {
    if (iconLoadThread_)
        return;

    const QString settingsPath = settingsPathOverride.isEmpty()
        ? settingsIcons_.settingsFilePath()
        : settingsPathOverride;
    iconLoadThread_ = QThread::create([this, settingsPath, completion] {
        const SettingsIcons::ConfiguredImages images =
            SettingsIcons::loadConfiguredImages(settingsPath);
        const size_t loadedCount = static_cast<size_t>(images.size());
        QMetaObject::invokeMethod(this, [this, images, completion, loadedCount] {
            settingsIcons_.applyConfiguredImages(images);
            refreshConfiguredIcons();
            if (completion)
                completion(loadedCount);
        }, Qt::QueuedConnection);
    });
    iconLoadThread_->setParent(this);
    iconLoadThread_->start(QThread::NormalPriority);
}

void MainWindow::refreshConfiguredIcons() {
    if (activeLocalLoop_) { pendingIconRefresh_ = true; return; }
    nativeDetailsPath_.clear();
    std::function<void(QTreeWidgetItem*)> refreshItem = [&](QTreeWidgetItem* item) {
        if (!item)
            return;

        const QString name = iconNameForItem(item);
        if (item->data(0, LocalPathRole).isValid()) {
            const QFileInfo info(item->data(0, LocalPathRole).toString());
            if (info.isDir())
                item->setIcon(0, item->isExpanded() ? settingsIcons_.folderOpenIcon()
                                                    : settingsIcons_.folderCloseIcon());
            else if (!hasEmbeddedExecutableIcon(info.fileName()))
                item->setIcon(0, settingsIcons_.iconForFileName(info.fileName()));
        } else if (item->data(0, TypeRole).isValid()) {
            const QString type = item->data(0, TypeRole).toString();
            if (isDirectoryEntryType(type)) {
                item->setIcon(0, item->isExpanded() ? settingsIcons_.folderOpenIcon()
                                                    : settingsIcons_.folderCloseIcon());
            } else if (itemIsFileLike(item)) {
                if (!hasEmbeddedExecutableIcon(name))
                    item->setIcon(0, settingsIcons_.iconForFileName(name));
            } else if (item->childCount() > 0) {
                item->setIcon(0, item->isExpanded() ? settingsIcons_.folderOpenIcon()
                                                    : settingsIcons_.folderCloseIcon());
            } else {
                item->setIcon(0, settingsIcons_.resourceIcon(type));
            }
        } else if (item->childCount() > 0) {
            item->setIcon(0, item->isExpanded() ? settingsIcons_.folderOpenIcon()
                                                : settingsIcons_.folderCloseIcon());
        }

        for (int index = 0; index < item->childCount(); ++index)
            refreshItem(item->child(index));
    };

    for (int index = 0; index < treeView_->topLevelItemCount(); ++index)
        refreshItem(treeView_->topLevelItem(index));
    if (detailsView_) {
        for (int index = 0; index < detailsView_->topLevelItemCount(); ++index) {
            QTreeWidgetItem* row = detailsView_->topLevelItem(index);
            if (QTreeWidgetItem* source = detailsSourceItem(row))
                row->setIcon(0, source->icon(0));
        }
    }
    scheduleTreeIconLoading();
    scheduleDetailsIconLoading();
}

void MainWindow::buildMenus() {
    // Keep one Qt Widgets menu implementation on every platform. Qt 6 does not
    // expose QMenuBar through Android's native options-menu backend, so keep
    // the widget menu bar inside the QMainWindow on all targets.
    QMenuBar* applicationMenuBar = menuBar();
    applicationMenuBar->setNativeMenuBar(false);
    applicationMenuBar->setVisible(true);

    // Create actions first, with the main window as their owner, then insert
    // them into menus. This follows Qt's Main Windows / Menus example and also
    // gives the native platform menu a stable action hierarchy from startup.
    QAction* openAction = new QAction(QStringLiteral("Open &file..."), this);
    openAction->setObjectName(QStringLiteral("openFileAction"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, [this] { openFile(); });
    QAction* openFolderAction = new QAction(QStringLiteral("Open &folder..."), this);
    openFolderAction->setObjectName(QStringLiteral("openFolderAction"));
    connect(openFolderAction, &QAction::triggered, this, [this] { openFolder(); });
    createArchiveAction_ = new QAction(QStringLiteral("Create archive..."), this);
    createArchiveAction_->setObjectName(QStringLiteral("addFilesToNewContainerAction"));
    connect(createArchiveAction_, &QAction::triggered, this,
            [this] { addFilesToNewContainer(); });

    QAction* exitAction = new QAction(QStringLiteral("E&xit"), this);
    connect(exitAction, &QAction::triggered, this, [this] { close(); });

    exportOriginalAction_ = new QAction(QStringLiteral("Export &original"), this);
    exportOriginalAction_->setEnabled(false);
    extractToolbarAction_ = new QAction(QStringLiteral("Extract"), this);
    extractToolbarAction_->setObjectName(QStringLiteral("extractSelectionAction"));
    extractToolbarAction_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_E));
    addAction(extractToolbarAction_);
    extractToolbarAction_->setEnabled(false);
    extractToolbarAction_->setToolTip(QStringLiteral("Extract the selected item in its original form"));
    connect(extractToolbarAction_, &QAction::triggered, this,
            [this] { exportSelectedOriginal(); });
    connect(exportOriginalAction_, &QAction::changed, this, [this] {
        extractToolbarAction_->setEnabled(!folderMode_ && currentSession_.isOpen());
    });
    previewResourceAction_ = new QAction(QStringLiteral("Preview"), this);
    previewResourceAction_->setObjectName(QStringLiteral("previewResourceAction"));
    previewResourceAction_->setEnabled(false);
    previewResourceAction_->setToolTip(QStringLiteral("Preview the selected item"));
    previewResourceAction_->setShortcut(QKeySequence(Qt::Key_F3));
    testArchiveAction_ = new QAction(QStringLiteral("Test archive"), this);
    testArchiveAction_->setObjectName(QStringLiteral("testArchiveAction"));
    testArchiveAction_->setEnabled(false);
    testArchiveAction_->setToolTip(QStringLiteral("Read all top-level items to check the archive"));
    exportConvertedAction_ = new QAction(QStringLiteral("Export &converted"), this);
    exportConvertedAction_->setObjectName(QStringLiteral("exportConvertedAction"));
    exportAllAction_ = new QAction(QStringLiteral("Export &nested resources..."), this);
    connect(exportOriginalAction_, &QAction::triggered, this, [this] { exportSelectedOriginal(); });
    connect(previewResourceAction_, &QAction::triggered, this,
            [this] { showSelectedResource(true); });
    connect(testArchiveAction_, &QAction::triggered, this,
            [this] { testCurrentArchive(); });
    connect(exportConvertedAction_, &QAction::triggered, this, [this] {
        if (!directConvertedExtension_.isEmpty())
            exportSelectedConverted(directConvertedExtension_);
    });
    connect(exportAllAction_, &QAction::triggered, this, [this] { exportAllResources(); });

    QAction* expandAction = new QAction(QStringLiteral("&Expand treeview"), this);
    QAction* collapseAction = new QAction(QStringLiteral("&Collapse treeview"), this);
    connect(expandAction, &QAction::triggered, this, [this] { treeView_->expandAll(); });
    connect(collapseAction, &QAction::triggered, this, [this] { treeView_->collapseAll(); });

    QAction* issueAction = new QAction(QStringLiteral("Open an &issue"), this);
    connect(issueAction, &QAction::triggered, this, [] {
        QDesktopServices::openUrl(
            QUrl(QStringLiteral("https://github.com/RaulMerelli/Peare/issues")));
    });

    QAction* aboutAction = new QAction(QStringLiteral("&About"), this);
    connect(aboutAction, &QAction::triggered, this, [this] { showAbout(); });

    newFolderAction_ = new QAction(QStringLiteral("New &folder..."), this);
    newFileAction_ = new QAction(QStringLiteral("New &file..."), this);
    newSymbolicLinkAction_ = new QAction(QStringLiteral("New symbolic &link..."), this);
    newJunctionAction_ = new QAction(QStringLiteral("New &junction..."), this);
    renameAction_ = new QAction(QStringLiteral("&Rename..."), this);
    renameAction_->setShortcut(Qt::Key_F2);
    deleteAction_ = new QAction(QStringLiteral("&Delete"), this);
    deleteAction_->setObjectName(QStringLiteral("deleteEntriesAction"));
    deleteAction_->setShortcut(QKeySequence::Delete);
    replaceAction_ = new QAction(QStringLiteral("&Replace file..."), this);
    for (QAction* action : {newFolderAction_, newFileAction_, newSymbolicLinkAction_,
                            newJunctionAction_, renameAction_, deleteAction_, replaceAction_})
        action->setEnabled(false);
    connect(newFolderAction_, &QAction::triggered, this, [this] {
        if (folderMode_) createLocalFile(true); else createWriterEntry(true);
    });
    connect(newFileAction_, &QAction::triggered, this, [this] {
        if (folderMode_) createLocalFile(false); else createWriterEntry(false);
    });
    connect(newSymbolicLinkAction_, &QAction::triggered, this,
            [this] { createLocalLink(false); });
    connect(newJunctionAction_, &QAction::triggered, this, [this] { createLocalLink(true); });
    connect(renameAction_, &QAction::triggered, this, [this] {
        const auto items = treeView_->selectedItems();
        if (!items.isEmpty()) {
            if (folderMode_) renameLocalEntry(items.first());
            else renameWriterEntry(items.first());
        }
    });
    connect(deleteAction_, &QAction::triggered, this, [this] {
        const auto items = treeView_->selectedItems();
        if (!items.isEmpty()) {
            if (folderMode_) deleteLocalEntry(items.first());
            else deleteWriterEntry(items.first());
        }
    });
    connect(replaceAction_, &QAction::triggered, this, [this] {
        const auto items = treeView_->selectedItems();
        if (!items.isEmpty()) replaceWriterEntry(items.first());
    });

    QMenu* fileMenu = applicationMenuBar->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(openAction);
    fileMenu->addAction(openFolderAction);
    fileMenu->addSeparator();
    fileMenu->addAction(createArchiveAction_);
    fileMenu->addSeparator();
    fileMenu->addAction(exitAction);

    QToolBar* mainToolbar = addToolBar(QStringLiteral("Main"));
    mainToolbar->setObjectName(QStringLiteral("mainToolbar"));
    mainToolbar->setMovable(false);
    mainToolbar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    mainToolbar->setIconSize(QSize(32, 32));
    openAction->setIcon(guiIcon(GuiIcon::OpenFile));
    openAction->setToolTip(QStringLiteral("Open a file or archive"));
    openFolderAction->setIcon(guiIcon(GuiIcon::OpenFolder));
    openFolderAction->setToolTip(QStringLiteral("Browse a local folder"));
    createArchiveAction_->setIcon(guiIcon(GuiIcon::CreateArchive));
    createArchiveAction_->setToolTip(QStringLiteral("Create a new archive or disk image"));
    extractToolbarAction_->setIcon(guiIcon(GuiIcon::Extract));
    previewResourceAction_->setIcon(guiIcon(GuiIcon::Preview));
    testArchiveAction_->setIcon(guiIcon(GuiIcon::TestArchive));
    exportOriginalAction_->setText(QStringLiteral("Export &original"));
    mainToolbar->addAction(openAction);
    mainToolbar->addAction(openFolderAction);
    mainToolbar->addSeparator();
    mainToolbar->addAction(createArchiveAction_);
    mainToolbar->addSeparator();
    mainToolbar->addAction(extractToolbarAction_);
    mainToolbar->addAction(previewResourceAction_);

    QMenu* editMenu = applicationMenuBar->addMenu(QStringLiteral("E&dit"));
    editMenu->setObjectName(QStringLiteral("editMenu"));
    auto* selectAll = editMenu->addAction(QStringLiteral("Select all"));
    selectAll->setShortcut(QKeySequence::SelectAll);
    connect(selectAll, &QAction::triggered, this, [this] {
        if (auto* edit = qobject_cast<QLineEdit*>(QApplication::focusWidget())) { edit->selectAll(); return; }
        if (auto* text = qobject_cast<QPlainTextEdit*>(QApplication::focusWidget())) { text->selectAll(); return; }
        if (detailsMode_) detailsView_->selectAll(); else treeView_->selectAll();
    });
    auto* invertSelection = editMenu->addAction(QStringLiteral("Invert selection"));
    connect(invertSelection, &QAction::triggered, this, [this] {
        if (detailsMode_) {
            QSignalBlocker blocker(detailsView_);
            for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
                auto* row = detailsView_->topLevelItem(i);
                if (!row->isHidden()) row->setSelected(!row->isSelected());
            }
        } else {
            QSignalBlocker blocker(treeView_);
            QTreeWidgetItemIterator it(treeView_);
            while (*it) {
                if (!(*it)->isHidden() && !(*it)->data(0, PlaceholderRole).toBool())
                    (*it)->setSelected(!(*it)->isSelected());
                ++it;
            }
        }
        if (detailsMode_) syncSelectionFromDetails(); else updateSelection();
    });
    editMenu->addSeparator();
    editMenu->addAction(newFolderAction_);
    editMenu->addAction(newFileAction_);
    QMenu* linksMenu = editMenu->addMenu(QStringLiteral("New link"));
    linksMenu->addAction(newSymbolicLinkAction_);
    linksMenu->addAction(newJunctionAction_);
    editMenu->addSeparator();
    editMenu->addAction(renameAction_);
    editMenu->addAction(deleteAction_);
    editMenu->addAction(replaceAction_);

    QMenu* toolsMenu = applicationMenuBar->addMenu(QStringLiteral("&Tools"));
    searchAction_ = toolsMenu->addAction(QStringLiteral("Find files..."));
    searchAction_->setObjectName(QStringLiteral("findFilesAction"));
    searchAction_->setIcon(guiIcon(GuiIcon::Find));
    searchAction_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_F7));
    searchAction_->setToolTip(QStringLiteral("Find files by name or content"));
    connect(searchAction_, &QAction::triggered, this, [this] { showFileSearch(); });
    mainToolbar->addSeparator();
    mainToolbar->addAction(searchAction_);

    resourceMenu_ = applicationMenuBar->addMenu(QStringLiteral("&Resource"));
    addFilesAction_ = new QAction(QStringLiteral("Add to archive..."), this);
    addFilesAction_->setObjectName(QStringLiteral("addFilesAction"));
    addFilesAction_->setEnabled(false);
    addFilesAction_->setIcon(guiIcon(GuiIcon::AddFiles));
    addFilesAction_->setToolTip(QStringLiteral("Add files to the open archive"));
    mainToolbar->insertAction(extractToolbarAction_, addFilesAction_);
    mainToolbar->insertAction(previewResourceAction_, testArchiveAction_);
    mainToolbar->addSeparator();
    deleteAction_->setIcon(guiIcon(GuiIcon::Delete));
    mainToolbar->addAction(deleteAction_);
    connect(addFilesAction_, &QAction::triggered, this,
            [this] {
        if (offscreenWriterScenario_ && !offscreenWriterAddSources_.isEmpty())
            addFilesToContainer(offscreenWriterAddSources_, offscreenWriterAddDestination_);
        else
            addFilesToContainer();
    });
    resourceMenu_->addAction(addFilesAction_);
    auto* addFolder = new QAction(guiIcon(GuiIcon::OpenFolder), QStringLiteral("Add folder to archive..."), this);
    addFolder->setObjectName(QStringLiteral("addFolderAction"));
    addFolder->setEnabled(false);
    connect(addFilesAction_, &QAction::changed, addFolder, [this, addFolder] {
        addFolder->setEnabled(addFilesAction_->isEnabled() && (sourceWriterCapabilities_ & PEARE_WRITER_CAP_CREATE_DIRECTORY));
    });
    connect(addFolder, &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add source folder"), currentDirectory_);
        if (!path.isEmpty()) addFilesToContainer({path}, writerDestinationPath(treeView_->currentItem()), treeView_->currentItem());
    });
    resourceMenu_->addAction(addFolder);
    auto* addMenu = new QMenu(mainToolbar);
    addMenu->addAction(addFilesAction_);
    addMenu->addAction(addFolder);
    if (auto* button = qobject_cast<QToolButton*>(mainToolbar->widgetForAction(addFilesAction_))) {
        button->setMenu(addMenu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    resourceMenu_->addSeparator();
    resourceMenu_->addAction(testArchiveAction_);
    resourceMenu_->addAction(previewResourceAction_);
    resourceMenu_->addAction(exportOriginalAction_);
    resourceMenu_->addAction(exportConvertedAction_);
    exportConvertedMenu_ = new QMenu(QStringLiteral("Export converted"), resourceMenu_);
    resourceMenu_->addSeparator();
    resourceMenu_->addAction(exportAllAction_);
    resourceMenu_->setEnabled(false);

    QMenu* viewMenu = applicationMenuBar->addMenu(QStringLiteral("&View"));
    QActionGroup* viewModeGroup = new QActionGroup(this);
    viewModeGroup->setExclusive(true);
    QAction* treeModeAction = viewMenu->addAction(QStringLiteral("&Tree"));
    QAction* detailsModeAction = viewMenu->addAction(QStringLiteral("&Details"));
    treeModeAction->setObjectName(QStringLiteral("treeViewAction"));
    detailsModeAction->setObjectName(QStringLiteral("detailsViewAction"));
    treeModeAction->setCheckable(true);
    detailsModeAction->setCheckable(true);
    detailsModeAction->setChecked(true);
    viewModeGroup->addAction(treeModeAction);
    viewModeGroup->addAction(detailsModeAction);
    connect(treeModeAction, &QAction::triggered, this, [this] { setDetailsMode(false); });
    connect(detailsModeAction, &QAction::triggered, this, [this] { setDetailsMode(true); });
    viewMenu->addSeparator();
    showNavigationAction_ = viewMenu->addAction(QStringLiteral("Navigation pane"));
    showNavigationAction_->setCheckable(true);
    showNavigationAction_->setChecked(true);
    showTreeAction_ = viewMenu->addAction(QStringLiteral("Tree pane"));
    showTreeAction_->setObjectName(QStringLiteral("showTreePaneAction"));
    showTreeAction_->setCheckable(true);
    showTreeAction_->setChecked(true);
    showTreeAction_->setIcon(guiIcon(GuiIcon::Tree));
    connect(showTreeAction_, &QAction::toggled, this, [this](bool checked) {
        if (treeView_) treeView_->setVisible(!detailsMode_ || checked);
    });
    showPreviewAction_ = viewMenu->addAction(QStringLiteral("Preview pane"));
    showPreviewAction_->setCheckable(true);
    showPreviewAction_->setChecked(true);
    showPreviewAction_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_P));
    showPreviewAction_->setIcon(guiIcon(GuiIcon::Preview));
    auto* toolbarSpacer = new QWidget(mainToolbar);
    toolbarSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    mainToolbar->addWidget(toolbarSpacer);
    auto* previewToggle = new QToolButton(mainToolbar);
    previewToggle->setObjectName(QStringLiteral("previewPaneToggle"));
    previewToggle->setDefaultAction(showPreviewAction_);
    previewToggle->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    previewToggle->setIconSize(QSize(32, 32));
    previewToggle->setToolTip(QStringLiteral("Show or hide preview pane (Alt+P)"));
    mainToolbar->addWidget(previewToggle);
    showOffsetsAction_ = viewMenu->addAction(QStringLiteral("Data offsets"));
    showOffsetsAction_->setObjectName(QStringLiteral("showOffsetsAction"));
    showOffsetsAction_->setCheckable(true);
    showOffsetsAction_->setChecked(false);
    connect(showNavigationAction_, &QAction::toggled, this,
            [this] { updatePaneVisibility(); });
    connect(showPreviewAction_, &QAction::toggled, this,
            [this] { updatePaneVisibility(); });
    connect(showOffsetsAction_, &QAction::toggled, this,
            [this](bool visible) {
                if (detailsView_) detailsView_->setColumnHidden(3, !visible);
            });
    viewMenu->addSeparator();
    viewMenu->addAction(expandAction);
    viewMenu->addAction(collapseAction);
    refreshSourceAction_ = viewMenu->addAction(QStringLiteral("Refresh"));
    refreshSourceAction_->setObjectName(QStringLiteral("refreshSourceAction"));
    refreshSourceAction_->setIcon(guiIcon(GuiIcon::Refresh));
    refreshSourceAction_->setShortcut(QKeySequence(Qt::Key_F5));
    refreshSourceAction_->setToolTip(QStringLiteral("Reload the current source (F5)"));
    refreshSourceAction_->setEnabled(false);
    connect(refreshSourceAction_, &QAction::triggered, this, &MainWindow::refreshBrowserSource);

    QMenu* settingsMenu = applicationMenuBar->addMenu(QStringLiteral("&Settings"));
    QAction* associationsAction = settingsMenu->addAction(
        QStringLiteral("File associations..."));
    associationsAction->setObjectName(QStringLiteral("fileAssociationsAction"));
    connect(associationsAction, &QAction::triggered,
            this, &MainWindow::showFileAssociationSettings);

    QMenu* helpMenu = applicationMenuBar->addMenu(QStringLiteral("&Help"));
    helpMenu->addAction(issueAction);
    helpMenu->addSeparator();
    helpMenu->addAction(aboutAction);

}

void MainWindow::showFileAssociationSettings() {
    FileAssociationSettingsDialog dialog(this);
    dialog.exec();
}

void MainWindow::buildCentralUi() {
    QWidget* central = new QWidget(this);
    central->setObjectName(QStringLiteral("workspace"));
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(10, 9, 10, 9);
    root->setSpacing(8);
    auto* sourceBar = new QWidget(central);
    sourceBar->setObjectName(QStringLiteral("sourceBar"));
    sourceBar->setFixedHeight(38);
    auto* sourceLayout = new QHBoxLayout(sourceBar);
    sourceLayout->setContentsMargins(8, 0, 4, 0);
    sourceLayout->setSpacing(8);
    sourceIcon_ = new QLabel(sourceBar);
    sourceIcon_->setFixedSize(24, 24);
    sourceLabel_ = new PreviewTitleLabel(sourceBar);
    sourceLabel_->setObjectName(QStringLiteral("sourceName"));
    sourceLabel_->setText(QStringLiteral("Peare"));
    sourceFormatLabel_ = new QLabel(sourceBar);
    sourceFormatLabel_->setObjectName(QStringLiteral("sourceFormat"));
    sourceLayout->addWidget(sourceIcon_);
    sourceLayout->addWidget(sourceLabel_, 1);
    sourceLayout->addWidget(sourceFormatLabel_);
    root->addWidget(sourceBar);

    navigationBar_ = new QWidget(central);
    navigationBar_->setObjectName(QStringLiteral("navigationBar"));
    navigationBar_->setFixedHeight(38);
    auto* barLayout = new QHBoxLayout(navigationBar_);
    barLayout->setContentsMargins(2, 0, 2, 0);
    barLayout->setSpacing(3);
    auto* treeToggle = new QToolButton(navigationBar_);
    treeToggle->setObjectName(QStringLiteral("treePaneToggle"));
    treeToggle->setDefaultAction(showTreeAction_);
    treeToggle->setToolTip(QStringLiteral("Show or hide tree pane"));
    treeToggle->setFixedSize(32, 32);
    treeToggle->setIconSize(QSize(18, 18));
    barLayout->addWidget(treeToggle);

    backButton_ = new QToolButton(navigationBar_);
    forwardButton_ = new QToolButton(navigationBar_);
    upButton_ = new QToolButton(navigationBar_);
    backButton_->setObjectName(QStringLiteral("navigateBackButton"));
    forwardButton_->setObjectName(QStringLiteral("navigateForwardButton"));
    upButton_->setObjectName(QStringLiteral("navigateUpButton"));
    backButton_->setIcon(guiIcon(GuiIcon::Back));
    forwardButton_->setIcon(guiIcon(GuiIcon::Forward));
    upButton_->setIcon(guiIcon(GuiIcon::Up));
    backButton_->setToolTip(QStringLiteral("Back (Alt+Left)"));
    forwardButton_->setToolTip(QStringLiteral("Forward (Alt+Right)"));
    upButton_->setToolTip(QStringLiteral("Up (Alt+Up)"));
    backButton_->setAutoRaise(true);
    forwardButton_->setAutoRaise(true);
    upButton_->setAutoRaise(true);
    for (QToolButton* button : {backButton_, forwardButton_, upButton_}) {
        button->setFixedSize(42, 32);
        button->setIconSize(QSize(22, 22));
        button->setPopupMode(QToolButton::MenuButtonPopup);
        auto* menu = new QMenu(button);
        menu->setStyle(new NavigationMenuStyle(menu));
        menu->setToolTipsVisible(true);
        button->setMenu(menu);
    }
    backButton_->menu()->setObjectName(QStringLiteral("backHistoryMenu"));
    forwardButton_->menu()->setObjectName(QStringLiteral("forwardHistoryMenu"));
    upButton_->menu()->setObjectName(QStringLiteral("ancestorMenu"));
    connect(backButton_->menu(), &QMenu::aboutToShow, this,
            [this] { buildHistoryMenu(backButton_->menu(), false); });
    connect(forwardButton_->menu(), &QMenu::aboutToShow, this,
            [this] { buildHistoryMenu(forwardButton_->menu(), true); });
    connect(upButton_->menu(), &QMenu::aboutToShow, this,
            [this] { buildAncestorMenu(upButton_->menu()); });
    barLayout->addWidget(backButton_);
    barLayout->addWidget(forwardButton_);
    barLayout->addWidget(upButton_);

    addressEdit_ = new QLineEdit(navigationBar_);
    addressEdit_->setObjectName(QStringLiteral("locationEdit"));
    addressEdit_->setPlaceholderText(QStringLiteral("\\"));
    addressEdit_->setClearButtonEnabled(false);
    barLayout->addWidget(addressEdit_, 1);
    filterEdit_ = new QLineEdit(navigationBar_);
    filterEdit_->setObjectName(QStringLiteral("nameFilter"));
    filterEdit_->setPlaceholderText(QStringLiteral("Filter by name"));
    filterEdit_->setToolTip(QStringLiteral("Filter names in the current folder (Ctrl+F)"));
    filterEdit_->setClearButtonEnabled(true);
    filterEdit_->setFixedWidth(210);
    barLayout->addWidget(filterEdit_);
    connect(filterEdit_, &QLineEdit::textChanged, this, [this] { applyDetailsFilter(); });
    auto* filterShortcut = new QAction(this);
    filterShortcut->setShortcut(QKeySequence::Find);
    addAction(filterShortcut);
    connect(filterShortcut, &QAction::triggered, this, [this] {
        if (detailsMode_) { filterEdit_->setFocus(); filterEdit_->selectAll(); }
    });
    auto* locationShortcut = new QAction(this);
    locationShortcut->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    addAction(locationShortcut);
    connect(locationShortcut, &QAction::triggered, this, [this] {
        if (detailsMode_) { addressEdit_->setFocus(); addressEdit_->selectAll(); }
    });
    root->addWidget(navigationBar_);

    splitter_ = new QSplitter(Qt::Horizontal, central);
    splitter_->setObjectName(QStringLiteral("workspaceSplitter"));
    splitter_->setChildrenCollapsible(true);
    splitter_->setHandleWidth(5);

    navigationPane_ = new QWidget(splitter_);
    navigationPane_->setObjectName(QStringLiteral("navigationPane"));
    auto* navigationLayout = new QVBoxLayout(navigationPane_);
    navigationLayout->setContentsMargins(0, 0, 0, 0);
    navigationLayout->setSpacing(3);
    navigationPane_->setMinimumWidth(0);

    browserSplitter_ = new QSplitter(Qt::Horizontal, navigationPane_);
    browserSplitter_->setObjectName(QStringLiteral("browserSplitter"));
    browserSplitter_->setChildrenCollapsible(false);
    browserSplitter_->setHandleWidth(5);

    treeView_ = new QTreeWidget(browserSplitter_);
    treeView_->setHeaderHidden(true);
    treeView_->setIndentation(18);
    treeView_->setUniformRowHeights(true);
    treeView_->setIconSize(QSize(20, 20));
    treeView_->setObjectName(QStringLiteral("browserTree"));
    treeView_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    treeView_->setFrameShape(QFrame::StyledPanel);
    treeView_->setContextMenuPolicy(Qt::CustomContextMenu);
    browserSplitter_->addWidget(treeView_);

    detailsView_ = new QTreeWidget(browserSplitter_);
    detailsView_->setObjectName(QStringLiteral("browserDetails"));
    detailsView_->setColumnCount(4);
    detailsView_->setHeaderLabels(QStringList() << QStringLiteral("Name") << QStringLiteral("Type")
                                                << QStringLiteral("Size") << QStringLiteral("Offset"));
    detailsView_->setColumnHidden(3, !showOffsetsAction_->isChecked());
    detailsView_->setRootIsDecorated(false);
    detailsView_->setItemsExpandable(false);
    detailsView_->setUniformRowHeights(true);
    detailsView_->setIconSize(QSize(20, 20));
    detailsView_->setAllColumnsShowFocus(true);
    detailsView_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    detailsView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    detailsView_->setFrameShape(QFrame::StyledPanel);
    detailsView_->setContextMenuPolicy(Qt::CustomContextMenu);
    detailsView_->header()->setStretchLastSection(false);
    detailsView_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    detailsView_->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    detailsView_->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    detailsView_->header()->setSectionResizeMode(3, QHeaderView::Interactive);
    detailsView_->header()->resizeSection(1, 140);
    detailsView_->header()->resizeSection(2, 80);
    detailsView_->header()->resizeSection(3, 100);
    detailsView_->header()->setSectionsMovable(true);
    detailsView_->setSortingEnabled(true);
    detailsView_->sortItems(0, Qt::AscendingOrder);
    browserSplitter_->addWidget(detailsView_);
    browserSplitter_->setStretchFactor(0, 0);
    browserSplitter_->setStretchFactor(1, 1);
    browserSplitter_->setSizes(QList<int>() << 170 << 570);
    navigationLayout->addWidget(browserSplitter_, 1);
    navigationBar_->setVisible(false);
    splitter_->addWidget(navigationPane_);
    splitter_->setCollapsible(0, true);

    detailsIconTimer_ = new QTimer(this);
    detailsIconTimer_->setSingleShot(true);
    connect(detailsIconTimer_, &QTimer::timeout, this, [this] { loadNextDetailsIcon(); });

    treeIconTimer_ = new QTimer(this);
    treeIconTimer_->setSingleShot(true);
    connect(treeIconTimer_, &QTimer::timeout, this, [this] { loadNextTreeIcon(); });

    previewPane_ = new QWidget(splitter_);
    previewPane_->setObjectName(QStringLiteral("previewPane"));
    previewPane_->setMinimumWidth(0);
    auto* rightLayout = new QVBoxLayout(previewPane_);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    messageLabel_ = new PreviewTitleLabel(previewPane_);
    messageLabel_->setObjectName(QStringLiteral("resourceStatusLabel"));
    messageLabel_->setMinimumHeight(34);
    messageLabel_->setFrameShape(QFrame::NoFrame);
    messageLabel_->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    messageLabel_->setMargin(4);
    rightLayout->addWidget(messageLabel_);

    contentArea_ = new QScrollArea(previewPane_);
    contentArea_->setObjectName(QStringLiteral("previewArea"));
    contentArea_->setWidgetResizable(true);
    contentArea_->setFrameShape(QFrame::NoFrame);
    contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    clearContent();
    rightLayout->addWidget(contentArea_, 1);

    splitter_->addWidget(previewPane_);
    splitter_->setCollapsible(1, true);
    splitter_->setStretchFactor(0, 3);
    splitter_->setStretchFactor(1, 2);
    splitter_->setSizes(QList<int>() << 740 << 480);
    root->addWidget(splitter_, 1);
    setCentralWidget(central);
    setAcceptDrops(true);
    statusSummaryLabel_ = new QLabel(this);
    statusSummaryLabel_->setObjectName(QStringLiteral("statusSummaryLabel"));
    statusSummaryLabel_->setMinimumWidth(170);
    statusSummaryLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusBar()->addPermanentWidget(statusSummaryLabel_);
    updateStatusSummary();

    connect(treeView_, &QTreeWidget::itemSelectionChanged, this,
            [this] {
        const quint64 generation = browserGeneration_;
        if (detailsMode_ && treeView_->hasFocus() && treeView_->selectedItems().size() == 1) {
            auto* item = treeView_->currentItem();
            auto* location = item && itemIsDirectoryLike(item) && !item->data(0, PendingRole).toBool()
                ? item : item ? item->parent() : nullptr;
            if (location != currentDetailsLocation_) navigateDetailsTo(location);
            if (generation != browserGeneration_) return;
            if (item && item->parent() == currentDetailsLocation_) {
                QSignalBlocker blocker(detailsView_);
                detailsView_->clearSelection();
                selectDetailsSource(item);
            }
        }
        updateSelection();
    });
    connect(treeView_, &QTreeWidget::customContextMenuRequested, this,
            [this](const QPoint& position) {
                showItemContextMenu(treeView_, position, treeView_->itemAt(position));
            });
    connect(detailsView_, &QTreeWidget::customContextMenuRequested, this,
            [this](const QPoint& position) {
                QTreeWidgetItem* row = detailsView_->itemAt(position);
                showItemContextMenu(detailsView_, position, row);
            });
    connect(treeView_, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* item, int) {
                if (!item) return;
                if (folderMode_ && item->data(0, LocalPathRole).isValid()) {
                    if (localDirectory(item)) {
                        if (detailsMode_) navigateDetailsTo(item);
                        else if (item->data(0, PendingRole).toBool()) expandContainerItem(item);
                    } else {
                        openFilePath(item->data(0, LocalPathRole).toString());
                    }
                } else if (item->data(0, PendingRole).toBool()) {
                    expandContainerItem(item);
                } else if (item->childCount() == 0) {
                    requestSelectedPreview();
                }
            });
    connect(treeView_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        const quint64 generation = browserGeneration_;
        expandContainerItem(item); // lazily open a nested container
        if (generation != browserGeneration_) return;
        if (itemIsDirectoryLike(item))
            item->setIcon(0, settingsIcons_.folderOpenIcon());
    });
    connect(treeView_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        if (itemIsDirectoryLike(item))
            item->setIcon(0, settingsIcons_.folderCloseIcon());
    });

    connect(detailsView_, &QTreeWidget::itemSelectionChanged, this,
            [this] { syncSelectionFromDetails(); });
    connect(detailsView_, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem* row, int) {
                QTreeWidgetItem* source = detailsSourceItem(row);
                if (!source)
                    return;
                if (folderMode_ && source->data(0, LocalPathRole).isValid()) {
                    if (localDirectory(source))
                        navigateDetailsTo(source);
                    else
                        openFilePath(source->data(0, LocalPathRole).toString());
                    return;
                }
                if (source->data(0, PendingRole).toBool() || source->childCount() > 0)
                    navigateDetailsTo(source);
                else {
                    treeView_->setCurrentItem(source);
                    requestSelectedPreview();
                }
            });

    connect(backButton_, &QToolButton::clicked, this, [this] { navigateDetailsBack(); });
    connect(forwardButton_, &QToolButton::clicked, this, [this] { navigateDetailsForward(); });
    connect(upButton_, &QToolButton::clicked, this, [this] { navigateDetailsUp(); });
    connect(addressEdit_, &QLineEdit::returnPressed, this, [this] { navigateDetailsAddress(); });

    QAction* backShortcut = new QAction(this);
    backShortcut->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    addAction(backShortcut);
    connect(backShortcut, &QAction::triggered, this, [this] { if (detailsMode_) navigateDetailsBack(); });
    QAction* forwardShortcut = new QAction(this);
    forwardShortcut->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
    addAction(forwardShortcut);
    connect(forwardShortcut, &QAction::triggered, this, [this] { if (detailsMode_) navigateDetailsForward(); });
    QAction* upShortcut = new QAction(this);
    upShortcut->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
    addAction(upShortcut);
    connect(upShortcut, &QAction::triggered, this, [this] { if (detailsMode_) navigateDetailsUp(); });
    auto* parentShortcut = new QAction(detailsView_);
    parentShortcut->setShortcut(QKeySequence(Qt::Key_Backspace));
    parentShortcut->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    detailsView_->addAction(parentShortcut);
    connect(parentShortcut, &QAction::triggered, this,
            [this] { if (detailsMode_) navigateDetailsUp(); });
}

void MainWindow::setDetailsMode(bool enabled) {
    if (!browserSplitter_ || !treeView_ || !detailsView_)
        return;
    if (detailsMode_ == enabled && detailsView_->isHidden() == !enabled)
        return;
    if (activeLocalLoop_) {
        cancelLocalTask();
        ++browserGeneration_;
        nativeDetailsPath_.clear();
    }
    const quint64 generation = browserGeneration_;

    QTreeWidgetItem* selected = treeView_->currentItem();
    detailsMode_ = enabled;
    if (!enabled && detailsIconTimer_)
        detailsIconTimer_->stop();
    navigationBar_->setVisible(enabled);
    detailsView_->setVisible(enabled);
    treeView_->setVisible(!enabled || showTreeAction_->isChecked());

    if (enabled) {
        QTreeWidgetItem* location = selected;
        if (location && !location->data(0, PendingRole).toBool() && location->childCount() == 0)
            location = location->parent();
        currentDetailsLocation_ = nullptr;
        previousLocations_.clear();
        nextLocations_.clear();
        navigateDetailsTo(location, false);
        if (generation != browserGeneration_) return;
        if (selected && selected->parent() == currentDetailsLocation_)
            selectDetailsSource(selected);
    } else if (selected) {
        treeView_->scrollToItem(selected);
    } else if (currentDetailsLocation_) {
        treeView_->setCurrentItem(currentDetailsLocation_);
        treeView_->scrollToItem(currentDetailsLocation_);
    }
    updateNavigationUi();
    updateStatusSummary();
    const QString listingError = currentDetailsLocation_
        ? currentDetailsLocation_->data(0, ExpansionErrorRole).toString() : sourceListingError_;
    if (!listingError.isEmpty()) showListingError(listingError);
}

QString MainWindow::detailsPath(QTreeWidgetItem* item) const {
    if (!item)
        return QStringLiteral("\\");
    QStringList parts;
    for (QTreeWidgetItem* current = item; current; current = current->parent())
        parts.prepend(current->text(0));
    return QStringLiteral("\\") + parts.join(QLatin1Char('\\')) + QStringLiteral("\\");
}

QString MainWindow::listingLocation(QTreeWidgetItem* item) const {
    if (folderMode_) return item ? item->data(0, LocalPathRole).toString() : currentDirectory_;
    return currentFilePath_ + QStringLiteral("::") + detailsPath(item);
}

QTreeWidgetItem* MainWindow::findDetailsPath(const QString& input) const {
    const quint64 generation = browserGeneration_;
    QString path = input.trimmed();
    path.replace(QLatin1Char('/'), QLatin1Char('\\'));
    while (path.startsWith(QLatin1Char('\\')))
        path.remove(0, 1);
    while (path.endsWith(QLatin1Char('\\')))
        path.chop(1);
    if (path.isEmpty())
        return nullptr;

    const QStringList parts = path.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    QTreeWidgetItem* parent = nullptr;
    for (int partIndex = 0; partIndex < parts.size(); ++partIndex) {
        const QString& part = parts.at(partIndex);
        QTreeWidgetItem* match = nullptr;
        const int count = parent ? parent->childCount() : treeView_->topLevelItemCount();
        for (int i = 0; i < count; ++i) {
            QTreeWidgetItem* child = parent ? parent->child(i) : treeView_->topLevelItem(i);
            if (child && child->text(0).compare(part, Qt::CaseInsensitive) == 0) {
                match = child;
                break;
            }
        }
        if (!match)
            return nullptr;
        parent = match;
        if (partIndex + 1 < parts.size() && parent->data(0, PendingRole).toBool()) {
            const_cast<MainWindow*>(this)->expandContainerItem(parent);
            if (generation != browserGeneration_) return nullptr;
            if (stoppedListingPaths_.contains(listingLocation(parent))) return nullptr;
        }
        if (generation != browserGeneration_) return nullptr;
    }
    return parent;
}

void MainWindow::selectResourceItem(QTreeWidgetItem* item) {
    const quint64 generation = browserGeneration_;
    for (QTreeWidgetItem* ancestor = item->parent(); ancestor; ancestor = ancestor->parent()) {
        ancestor->setExpanded(true);
        if (generation != browserGeneration_) return;
    }
    treeView_->setCurrentItem(item);
    if (generation != browserGeneration_) return;
    treeView_->scrollToItem(item);
    if (detailsMode_) {
        navigateDetailsTo(item->parent(), false);
        if (generation != browserGeneration_) return;
        selectDetailsSource(item);
    }
}

bool MainWindow::navigateToResource(const QString& path) {
    const quint64 generation = browserGeneration_;
    QTreeWidgetItem* item = findDetailsPath(path);
    if (!item) return false;
    selectResourceItem(item);
    return generation == browserGeneration_;
}

bool MainWindow::navigateToFirstLeafResource() {
    const quint64 generation = browserGeneration_;
    QVector<QTreeWidgetItem*> pending;
    for (int index = treeView_->topLevelItemCount() - 1; index >= 0; --index)
        pending.push_back(treeView_->topLevelItem(index));
    while (!pending.isEmpty()) {
        QTreeWidgetItem* item = pending.takeLast();
        if (item->data(0, PendingRole).toBool()) {
            expandContainerItem(item);
            QApplication::processEvents();
        }
        if (generation != browserGeneration_) return false;
        if (item->data(0, TypeRole).isValid() && item->childCount() == 0) {
            selectResourceItem(item);
            return generation == browserGeneration_;
        }
        for (int index = item->childCount() - 1; index >= 0; --index)
            pending.push_back(item->child(index));
    }
    return false;
}

bool MainWindow::selectedResourceIsFileEntry() const {
    const QTreeWidgetItem* item = treeView_ ? treeView_->currentItem() : nullptr;
    return item && (isFileEntryType(item->data(0, TypeRole).toString()) ||
        (item->data(0, LocalPathRole).isValid() && !localDirectory(item)));
}

bool MainWindow::selectedFileEntryPreviewDeferred() const {
    const QLabel* details = contentWidget_
        ? contentWidget_->findChild<QLabel*>(QStringLiteral("resourceSelectionDetails"))
        : nullptr;
    return selectedResourceIsFileEntry() && previewResourceAction_ &&
           previewResourceAction_->isEnabled() && currentPreview_.images.isEmpty() &&
           currentPreview_.text.isEmpty() && currentPreview_.pngs.isEmpty() &&
           currentPreview_.texts.isEmpty() && details &&
           details->property("previewDeferred").toBool();
}

bool MainWindow::runOffscreenNestedSelectionScenario(const QString& archivePath,
                                                      const QString& resourcePath,
                                                      QString* error,
                                                      const QString& exportPath) {
    openFilePath(archivePath);
    qApp->processEvents();
    QString normalizedPath = resourcePath;
    normalizedPath.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QStringList parts = normalizedPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QTreeWidgetItem* parent = nullptr;
    QTreeWidgetItem* selected = nullptr;
    for (int partIndex = 0; partIndex < parts.size(); ++partIndex) {
        selected = nullptr;
        const int count = parent ? parent->childCount() : treeView_->topLevelItemCount();
        for (int childIndex = 0; childIndex < count; ++childIndex) {
            QTreeWidgetItem* child = parent ? parent->child(childIndex)
                                            : treeView_->topLevelItem(childIndex);
            if (child && child->text(0).compare(parts.at(partIndex), Qt::CaseInsensitive) == 0) {
                selected = child;
                break;
            }
        }
        if (!selected) {
            if (error) *error = QStringLiteral("Nested resource path was not found.");
            return false;
        }
        if (partIndex + 1 < parts.size() && selected->data(0, PendingRole).toBool())
            expandContainerItem(selected);
        parent = selected;
    }
    if (!selected || !selected->data(0, PendingRole).toBool()) {
        if (error) *error = QStringLiteral("The selected resource is not a lazy container.");
        return false;
    }

    pearegui::Session* owner = sessionOf(selected);
    pearegui::Resource resource = owner
        ? owner->openResource(selected->data(0, FolderIndexRole).toULongLong(),
                              selected->data(0, ResourceIndexRole).toULongLong())
        : pearegui::Resource();
    if (!resource.isValid() || !resource.context().isContainer) {
        if (error) *error = QStringLiteral("The selected resource is not a recognized container.");
        return false;
    }

    selectResourceItem(selected);
    qApp->processEvents();
    const QLabel* details = contentWidget_
        ? contentWidget_->findChild<QLabel*>(QStringLiteral("resourceSelectionDetails"))
        : nullptr;
    const bool deferred = selected->data(0, PendingRole).toBool() &&
        !selected->data(0, ChildSessionRole).isValid() && details &&
        details->property("previewDeferred").toBool();
    if (!deferred || previewResourceAction_->isEnabled() ||
        !exportOriginalAction_->isEnabled()) {
        if (error) *error = QStringLiteral("Selecting the nested container opened or read it eagerly.");
        return false;
    }

    selected->setExpanded(true);
    qApp->processEvents();
    if (selected->data(0, PendingRole).toBool() ||
        !selected->data(0, ChildSessionRole).isValid() || selected->childCount() == 0) {
        if (error) *error = QStringLiteral("Expanding the nested container did not enumerate its contents.");
        return false;
    }
    const auto* nested = reinterpret_cast<const pearegui::Session*>(
        static_cast<quintptr>(selected->data(0, ChildSessionRole).toULongLong()));
    showSelectedResource();
    if (!nested || !messageLabel_->text().startsWith(pearegui::containerName(nested->containerFormat()))) {
        if (error) *error = QStringLiteral("Nested item type does not describe its own content.");
        return false;
    }
    if (!exportPath.isEmpty()) {
        owner = sessionOf(selected);
        resource = owner
            ? owner->openResource(selected->data(0, FolderIndexRole).toULongLong(),
                                  selected->data(0, ResourceIndexRole).toULongLong())
            : pearegui::Resource();
        QString exportError;
        if (!resource.isValid() ||
            !writeResourceToPath(resource, exportPath, nullptr, &exportError)) {
            if (error) *error = exportError.isEmpty()
                ? QStringLiteral("Could not open the selected resource for extraction.")
                : exportError;
            return false;
        }
    }
    return true;
}

void MainWindow::requestSelectedPreview() {
    showSelectedResource(true);
}

bool MainWindow::inspectOffscreenPreview(OffscreenPreviewDiagnostics* diagnostics) {
    if (!diagnostics || !treeView_) return false;
    *diagnostics = {};

    QHash<QString, int> pathCounts;
    struct TreeNode {
        QTreeWidgetItem* item;
        QString parentPath;
    };
    QVector<TreeNode> nodes;
    for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
        nodes.push_back({treeView_->topLevelItem(i), {}});
    for (int index = 0; index < nodes.size(); ++index) {
        const TreeNode node = nodes.at(index);
        if (!node.item || node.item->data(0, PlaceholderRole).toBool()) continue;
        const QString label = node.item->text(0);
        const QString path = node.parentPath.isEmpty()
            ? label : node.parentPath + QLatin1Char('/') + label;
        ++pathCounts[path];
        for (int child = 0; child < node.item->childCount(); ++child)
            nodes.push_back({node.item->child(child), path});
    }
    for (auto it = pathCounts.cbegin(); it != pathCounts.cend(); ++it) {
        if (it.value() > 1) diagnostics->duplicatePaths.push_back(it.key());
    }
    diagnostics->duplicatePaths.sort();

    QTreeWidgetItem* selected = treeView_->currentItem();
    if (!selected || !selected->data(0, TypeRole).isValid()) {
        diagnostics->error = QStringLiteral("The selected GUI item is not a resource.");
        return false;
    }
    diagnostics->selectedType = selected->data(0, TypeRole).toString();
    const QString type = diagnostics->selectedType;
    pearegui::Session* owner = sessionOf(selected);
    const int directPayloadIndex = selected->data(0, DirectPayloadIndexRole).toInt();
    const bool directResource = selected->data(0, DirectResourceRole).toBool();
    pearegui::Resource resource;
    if (directResource && directPayloadIndex >= 0 &&
        directPayloadIndex < directResourcePayloads_.size()) {
        const QByteArray& payload = directResourcePayloads_.at(directPayloadIndex);
        resource = pearegui::Resource(payload, pearegui::ResourceContext{
            PEARE_CONTAINER_UNKNOWN, PEARE_PLATFORM_UNKNOWN, currentFilePath_,
            directResourceType_, selected->data(0, NameRole).toString(), {}, 0, 0,
            quint64(payload.size()), false});
    } else if (owner) {
        resource = owner->openResource(selected->data(0, FolderIndexRole).toULongLong(),
                                       selected->data(0, ResourceIndexRole).toULongLong());
    }
    if (!resource.isValid()) {
        diagnostics->error = QStringLiteral("The selected GUI resource could not be opened.");
        return false;
    }
    const pearegui::ResourceContext context = resource.context();
    diagnostics->dataSize = context.dataSize;
    diagnostics->leaf = !isDirectoryEntryType(type) && !context.isContainer &&
                        !selected->data(0, PendingRole).toBool();
    if (!diagnostics->leaf) {
        diagnostics->error = QStringLiteral("The selected GUI resource is not a leaf.");
        return false;
    }
    if (context.dataSize > 64 * 1024 * 1024) {
        diagnostics->error = QStringLiteral("The selected leaf exceeds the 64 MiB test limit.");
        return false;
    }
    const QByteArray payload = resource.payload();
    if (quint64(payload.size()) != context.dataSize) {
        diagnostics->error = QStringLiteral("The selected resource payload size does not match its context.");
        return false;
    }
    diagnostics->payloadSha256 = QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
    diagnostics->previewImageCount = currentPreview_.images.size();
    for (const QImage& image : currentPreview_.images) {
        if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
            diagnostics->error = QStringLiteral("The GUI preview contains an invalid image.");
            return false;
        }
    }
    diagnostics->previewTextCharacters = currentPreview_.text.trimmed().size();
    if (!currentPreview_.error.isEmpty()) {
        diagnostics->error = currentPreview_.error;
        return false;
    }
    if (payload.isEmpty() && context.dataSize == 0) {
        if (!diagnostics->duplicatePaths.isEmpty())
            diagnostics->error = QStringLiteral("The GUI tree contains duplicate resource paths.");
        return diagnostics->duplicatePaths.isEmpty();
    }
    if (diagnostics->previewImageCount == 0 && diagnostics->previewTextCharacters == 0) {
        diagnostics->error = QStringLiteral("The selected leaf has no decoded preview content.");
        return false;
    }
    if (!diagnostics->duplicatePaths.isEmpty()) {
        diagnostics->error = QStringLiteral("The GUI tree contains duplicate resource paths.");
        return false;
    }
    return true;
}

QTreeWidgetItem* MainWindow::detailsSourceItem(QTreeWidgetItem* row) const {
    if (!row)
        return nullptr;
    const quintptr ptr = static_cast<quintptr>(row->data(0, DetailsSourceRole).toULongLong());
    return reinterpret_cast<QTreeWidgetItem*>(ptr);
}

void MainWindow::selectDetailsSource(QTreeWidgetItem* source) {
    if (!detailsView_ || !source)
        return;
    for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* row = detailsView_->topLevelItem(i);
        if (detailsSourceItem(row) == source) {
            detailsView_->setCurrentItem(row);
            detailsView_->scrollToItem(row);
            return;
        }
    }
}

void MainWindow::syncSelectionFromDetails() {
    {
        QSignalBlocker blocker(treeView_);
        treeView_->clearSelection();
        QTreeWidgetItem* current = detailsSourceItem(detailsView_->currentItem());
        treeView_->setCurrentItem(current, 0, QItemSelectionModel::NoUpdate);
        for (auto* row : detailsView_->selectedItems()) {
            if (!row->isHidden()) {
                if (auto* source = detailsSourceItem(row)) source->setSelected(true);
            }
        }
    }
    updateSelection();
}

void MainWindow::updateSelection() {
    showSelectedResource();
    extractToolbarAction_->setEnabled(!folderMode_ && currentSession_.isOpen());
    updateStatusSummary();
}

void MainWindow::refreshDetailsView() {
    if (!detailsView_)
        return;
    const quint64 generation = browserGeneration_;
    const QString nativePath = listingLocation(currentDetailsLocation_);
    if (folderMode_ && nativeDetailsGeneration_ == generation && nativeDetailsPath_ == nativePath) {
        applyDetailsFilter();
        scheduleDetailsIconLoading();
        updateStatusSummary();
        return;
    }
    QElapsedTimer phase;
    phase.start();
    const int oldCount = detailsView_->topLevelItemCount();

    if (detailsIconTimer_)
        detailsIconTimer_->stop();
    detailsIconIndex_ = 0;

    QTreeWidgetItem* previouslySelected = treeView_->currentItem();
    QSignalBlocker blocker(detailsView_);
    detailsView_->setSortingEnabled(false);
    detailsView_->clear();
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("details-clear"), phase.elapsed(), oldCount);
    phase.restart();

    const int count = currentDetailsLocation_ ? currentDetailsLocation_->childCount()
                                              : treeView_->topLevelItemCount();
    QList<QTreeWidgetItem*> rows;
    rows.reserve(count);
    const bool incremental = count > 128;
    if (incremental) {
        auto* location = currentDetailsLocation_;
        int index = 0;
        const auto result = runLocalTask(QStringLiteral("Preparing %1").arg(QDir::toNativeSeparators(nativePath)), nullptr,
            [&](QProgressDialog& progress) {
                progress.setProperty("listingPhase", QStringLiteral("details"));
                QList<QTreeWidgetItem*> batch;
                QElapsedTimer slice;
                slice.start();
                int added = 0;
                while (index < count && added < 128 && slice.elapsed() < 8) {
                    auto* source = location ? location->child(index++) : treeView_->topLevelItem(index++);
                    if (source && !source->data(0, PlaceholderRole).toBool()) batch.append(makeDetailsRow(source));
                    ++added;
                }
                {
                    const QSignalBlocker blocker(detailsView_);
                    detailsView_->addTopLevelItems(batch);
                }
                progress.setRange(0, count);
                progress.setValue(index);
                return index < count;
            }, nativePath, location);
        if (result == LocalTaskResult::Obsolete) return;
        if (result == LocalTaskResult::Stopped) {
            stoppedListingPaths_.insert(nativePath);
            const QString error = QStringLiteral("Item loading stopped: %1").arg(QDir::toNativeSeparators(nativePath));
            if (location) location->setData(0, ExpansionErrorRole, error);
            else sourceListingError_ = error;
        }
    }
    for (int i = 0; !incremental && i < count; ++i) {
        QTreeWidgetItem* source = currentDetailsLocation_ ? currentDetailsLocation_->child(i)
                                                         : treeView_->topLevelItem(i);
        if (!source || (!source->data(0, TypeRole).isValid() && source->text(0) == QStringLiteral("...")))
            continue;

        rows.append(makeDetailsRow(source));
    }

    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("details-build"), phase.elapsed(), incremental ? detailsView_->topLevelItemCount() : rows.size());
    phase.restart();
    detailsView_->addTopLevelItems(rows);
    detailsView_->setSortingEnabled(true);
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("details-attach-sort"), phase.elapsed(), rows.size());
    phase.restart();
    const bool selectedIsVisible = previouslySelected &&
        ((currentDetailsLocation_ && previouslySelected->parent() == currentDetailsLocation_) ||
         (!currentDetailsLocation_ && !previouslySelected->parent()));
    if (selectedIsVisible) {
        selectDetailsSource(previouslySelected);
    } else if (currentDetailsLocation_) {
        treeView_->setCurrentItem(currentDetailsLocation_);
    } else if (previouslySelected) {
        treeView_->clearSelection();
    }

    applyDetailsFilter();
    scheduleDetailsIconLoading();
    updateStatusSummary();
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("details-finish"), phase.elapsed(), rows.size());
    if (folderMode_) { nativeDetailsPath_ = nativePath; nativeDetailsGeneration_ = generation; }
    const QString listingError = currentDetailsLocation_
        ? currentDetailsLocation_->data(0, ExpansionErrorRole).toString() : sourceListingError_;
    if (!listingError.isEmpty()) showListingError(listingError);
}

QTreeWidgetItem* MainWindow::makeDetailsRow(QTreeWidgetItem* source) {
    const QString type = itemDisplayType(source);
    const QString resourceType = source->data(0, TypeRole).toString();
    const bool hasResource = source->data(0, TypeRole).isValid();
    QString size;
    QString offset;
    if (hasResource && !isDirectoryEntryType(resourceType)) {
        size = formatDetailsSize(source->data(0, SizeRole).toULongLong());
        offset = QStringLiteral("0x%1").arg(QString::number(source->data(0, OffsetRole).toULongLong(), 16).toUpper());
    }
    auto* row = new BrowserDetailsItem(QStringList() << source->text(0) << type << size << offset);
    row->setData(0, Qt::UserRole, !hasResource || isDirectoryEntryType(resourceType) || localDirectory(source));
    row->setData(2, Qt::UserRole, source->data(0, SizeRole));
    row->setData(3, Qt::UserRole, source->data(0, OffsetRole));
    row->setToolTip(0, source->toolTip(0).isEmpty() ? source->text(0) : source->toolTip(0));
    row->setToolTip(1, type);
    row->setIcon(0, source->icon(0));
    row->setData(0, DetailsSourceRole, QVariant::fromValue<qulonglong>(reinterpret_cast<quintptr>(source)));
    row->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
    row->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
    return row;
}

void MainWindow::applyDetailsFilter() {
    if (!detailsView_ || !filterEdit_) return;
    const QString query = filterEdit_->text();
    QSignalBlocker blocker(detailsView_);
    bool selectionHidden = false;
    for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* row = detailsView_->topLevelItem(i);
        const bool hidden = !row->text(0).contains(query, Qt::CaseInsensitive);
        selectionHidden = selectionHidden || (hidden && row->isSelected());
        row->setHidden(hidden);
        if (hidden) row->setSelected(false);
    }
    if (selectionHidden) {
        syncSelectionFromDetails();
    }
    updateStatusSummary();
}

void MainWindow::updateStatusSummary() {
    if (!statusSummaryLabel_ || !treeView_)
        return;
    if (activeLocalLoop_) {
        const QString phase = activeLocalProgress_ ? activeLocalProgress_->property("listingPhase").toString() : QString();
        statusSummaryLabel_->setText(phase == QStringLiteral("source-open") ? QStringLiteral("Opening source...")
            : phase == QStringLiteral("nested-open") ? QStringLiteral("Opening nested container...")
            : phase == QStringLiteral("writer-probe") ? QStringLiteral("Checking operations...")
            : folderMode_ ? QStringLiteral("Loading folder...") : QStringLiteral("Loading items..."));
        statusSummaryLabel_->setToolTip(QString());
        return;
    }

    QTreeWidgetItem* location = currentDetailsLocation_;
    if (!detailsMode_) {
        QTreeWidgetItem* selected = treeView_->currentItem();
        location = selected && (itemIsDirectoryLike(selected) ||
                                selected->data(0, PendingRole).toBool() ||
                                !selected->data(0, ExpansionErrorRole).toString().isEmpty())
            ? selected : nullptr;
    }
    int count = location ? location->childCount() : treeView_->topLevelItemCount();
    if (location && count == 1 && location->child(0)->text(0) == QStringLiteral("..."))
        count = 0;

    const QString expansionError = location ? location->data(0, ExpansionErrorRole).toString() : sourceListingError_;
    const QString itemCount = count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count);
    QString summary = expansionError.isEmpty() ? itemCount : count
        ? QStringLiteral("Incomplete listing (%1)").arg(itemCount) : QStringLiteral("Unavailable");
    const QString localPath = listingLocation(location);
    if (stoppedListingPaths_.contains(localPath)) {
        summary = count ? QStringLiteral("Stopped (%1)").arg(itemCount) : QStringLiteral("Stopped");
        if (detailsMode_ && detailsView_->topLevelItemCount() < count)
            summary = QStringLiteral("Stopped (%1 of %2 items shown)").arg(detailsView_->topLevelItemCount()).arg(count);
    }
    if (expansionError.isEmpty() && detailsMode_ && filterEdit_ && !filterEdit_->text().isEmpty()) {
        int visible = 0;
        for (int i = 0; i < detailsView_->topLevelItemCount(); ++i)
            if (!detailsView_->topLevelItem(i)->isHidden()) ++visible;
        summary = QStringLiteral("%1 of %2 items").arg(visible).arg(count);
    }
    const auto selection = treeView_->selectedItems();
    if (!selection.isEmpty()) {
        quint64 bytes = 0;
        for (const auto* selected : selection) {
            const quint64 size = selected->data(0, SizeRole).toULongLong();
            if (size <= std::numeric_limits<quint64>::max() - bytes) bytes += size;
        }
        summary += QStringLiteral("  |  %1 selected, %2")
            .arg(selection.size()).arg(formatDetailsSize(bytes));
    }
    statusSummaryLabel_->setText(summary);
    statusSummaryLabel_->setToolTip(expansionError);
}

void MainWindow::scheduleDetailsIconLoading() {
    if (!detailsMode_ || !detailsIconTimer_ || !detailsView_ || detailsView_->topLevelItemCount() == 0)
        return;
    detailsIconTimer_->start(0);
}

void MainWindow::loadNextDetailsIcon() {
    if (extractionActive_ && !folderMode_ && !currentSession_.isOpen()) return;
    if (!detailsMode_ || !detailsView_ || !detailsIconTimer_)
        return;

    const int count = detailsView_->topLevelItemCount();
    int scannedRows = 0;
    while (detailsIconIndex_ < count && scannedRows++ < 256) {
        QTreeWidgetItem* row = detailsView_->topLevelItem(detailsIconIndex_++);
        QTreeWidgetItem* source = detailsSourceItem(row);
        if (!source || !source->data(0, TypeRole).isValid())
            continue;

        const QString resourceType = source->data(0, TypeRole).toString();
        const QString resourceName = source->data(0, NameRole).toString();
        if (isDirectoryEntryType(resourceType) ||
            localDirectory(source) ||
            !hasEmbeddedExecutableIcon(resourceName))
            continue;

        pearegui::Session* session = sessionOf(source);
        const size_t folder = source->data(0, FolderIndexRole).toULongLong();
        const size_t resource = source->data(0, ResourceIndexRole).toULongLong();
        const QIcon embedded = source->data(0, LocalPathRole).isValid()
            ? settingsIcons_.iconForLocalFile(source->data(0, LocalPathRole).toString())
            : settingsIcons_.iconForEmbeddedFile(resourceName, session, folder, resource);
        if (!embedded.isNull()) {
            source->setIcon(0, embedded);
            row->setIcon(0, embedded);
        }

        // One embedded executable per event-loop turn.  Disc images can expose
        // hundreds of EXEs in one directory; decoding them all synchronously made
        // Details appear hung even though Tree navigation itself was fine.
        break;
    }

    if (detailsIconIndex_ < count)
        detailsIconTimer_->start(1);
}

void MainWindow::scheduleTreeIconLoading() {
    if (!treeIconTimer_ || treeIconIndex_ >= pendingEmbeddedIconItems_.size())
        return;
    if (!treeIconTimer_->isActive())
        treeIconTimer_->start(0);
}

void MainWindow::loadNextTreeIcon() {
    if (extractionActive_ && !folderMode_ && !currentSession_.isOpen()) return;
    if (!treeIconTimer_)
        return;

    if (treeIconIndex_ >= pendingEmbeddedIconItems_.size()) {
        pendingEmbeddedIconItems_.clear();
        treeIconIndex_ = 0;
        return;
    }

    QTreeWidgetItem* source = pendingEmbeddedIconItems_[treeIconIndex_++];
    if (source && source->data(0, TypeRole).isValid()) {
        const QString resourceName = source->data(0, NameRole).toString();
        if (!isDirectoryEntryType(source->data(0, TypeRole).toString()) &&
            !localDirectory(source) && hasEmbeddedExecutableIcon(resourceName)) {
            pearegui::Session* session = sessionOf(source);
            const size_t folder = source->data(0, FolderIndexRole).toULongLong();
            const size_t resource = source->data(0, ResourceIndexRole).toULongLong();
            const QIcon embedded = source->data(0, LocalPathRole).isValid()
                ? settingsIcons_.iconForLocalFile(source->data(0, LocalPathRole).toString())
                : settingsIcons_.iconForEmbeddedFile(resourceName, session, folder, resource);
            if (!embedded.isNull()) {
                source->setIcon(0, embedded);
                if (detailsView_) {
                    for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
                        QTreeWidgetItem* row = detailsView_->topLevelItem(i);
                        if (detailsSourceItem(row) == source) {
                            row->setIcon(0, embedded);
                            break;
                        }
                    }
                }
            }
        }
    }

    if (treeIconIndex_ < pendingEmbeddedIconItems_.size())
        treeIconTimer_->start(1);
    else {
        pendingEmbeddedIconItems_.clear();
        treeIconIndex_ = 0;
    }
}

void MainWindow::navigateDetailsTo(QTreeWidgetItem* location, bool saveHistory) {
    if (activeLocalLoop_) {
        cancelLocalTask();
        ++browserGeneration_;
        nativeDetailsPath_.clear();
    }
    const quint64 generation = browserGeneration_;
    if (saveHistory && location != currentDetailsLocation_) {
        pushBrowserHistory(previousLocations_, captureBrowserLocation());
        nextLocations_.clear();
    }
    if (location != currentDetailsLocation_) {
        QSignalBlocker blocker(filterEdit_);
        filterEdit_->clear();
    }
    currentDetailsLocation_ = location;
    const bool pending = location && location->data(0, PendingRole).toBool();
    if (pending) {
        const QSignalBlocker blocker(detailsView_);
        if (detailsIconTimer_) detailsIconTimer_->stop();
        detailsView_->clear();
        nativeDetailsPath_.clear();
        if (!stoppedListingPaths_.contains(listingLocation(location))) expandContainerItem(location);
    }
    if (generation != browserGeneration_) return;
    currentDetailsLocation_ = location;
    if (pending && stoppedListingPaths_.contains(listingLocation(location))) {
        showListingError(location->data(0, ExpansionErrorRole).toString());
        updateNavigationUi();
        updateStatusSummary();
        return;
    }
    refreshDetailsView();
    updateNavigationUi();
}

MainWindow::BrowserLocationState MainWindow::captureBrowserLocation() const {
    BrowserLocationState state;
    state.sourcePath = currentFilePath_;
    state.folderMode = folderMode_;
    state.password = currentSession_.password();
    state.privateKey = currentSession_.tibxPrivateKey();
    state.keyPassphrase = currentSession_.tibxKeyPassphrase();
    state.path = detailsPath(currentDetailsLocation_);
    state.filter = filterEdit_->text();
    state.verticalScroll = detailsView_->verticalScrollBar()->value();
    state.horizontalScroll = detailsView_->horizontalScrollBar()->value();
    for (auto* row : detailsView_->selectedItems())
        state.selectedPaths.push_back(detailsPath(detailsSourceItem(row)));
    if (auto* current = detailsSourceItem(detailsView_->currentItem()))
        state.currentPath = detailsPath(current);
    return state;
}

void MainWindow::pushBrowserHistory(std::vector<BrowserLocationState>& history,
                                    BrowserLocationState state) {
    if (history.size() >= 128) history.erase(history.begin());
    history.push_back(std::move(state));
}

bool MainWindow::restoreBrowserLocation(const BrowserLocationState& state) {
    if (state.sourcePath != currentFilePath_ || state.folderMode != folderMode_) {
        const QFileInfo source(state.sourcePath);
        peare_container_format format = PEARE_CONTAINER_UNKNOWN;
        const bool folder = source.isDir() &&
            (peare_opener_probe_directory(state.sourcePath.toUtf8().constData(), &format) != PEARE_STATUS_OK ||
             format == PEARE_CONTAINER_UNKNOWN);
        if (!source.exists() || folder != state.folderMode) {
            messageLabel_->setText(QStringLiteral("Location is no longer available: %1").arg(state.sourcePath));
            return false;
        }
        const BrowserLocationState original = captureBrowserLocation();
        if (!openBrowserSource(state.sourcePath, state.password, state.privateKey, state.keyPassphrase, true)) return false;
        if (!folderMode_ && !currentSession_.isOpen() && !directImageMode_ && directResourcePayloads_.isEmpty()) {
            if (!openBrowserSource(original.sourcePath, original.password, original.privateKey, original.keyPassphrase, true)) return false;
            restoreBrowserLocation(original);
            return false;
        }
    }
    const quint64 generation = browserGeneration_;
    QTreeWidgetItem* location = findDetailsPath(state.path);
    if (generation != browserGeneration_) return false;
    if (location && !itemIsDirectoryLike(location) &&
        !location->data(0, PendingRole).toBool() && location->childCount() == 0)
        location = nullptr;
    navigateDetailsTo(location, false);
    if (generation != browserGeneration_) return false;
    {
        QSignalBlocker filterBlocker(filterEdit_);
        filterEdit_->setText(location || state.path == QStringLiteral("\\") ? state.filter : QString());
    }
    applyDetailsFilter();
    {
        QSignalBlocker detailsBlocker(detailsView_);
        QSignalBlocker treeBlocker(treeView_);
        detailsView_->clearSelection();
        treeView_->clearSelection();
        detailsView_->setCurrentItem(nullptr);
        treeView_->setCurrentItem(location, 0, QItemSelectionModel::NoUpdate);
        for (int index = 0; index < detailsView_->topLevelItemCount(); ++index) {
            auto* row = detailsView_->topLevelItem(index);
            if (row->isHidden()) continue;
            auto* source = detailsSourceItem(row);
            const QString path = detailsPath(source);
            if (path == state.currentPath) {
                detailsView_->setCurrentItem(row, 0, QItemSelectionModel::NoUpdate);
                treeView_->setCurrentItem(source, 0, QItemSelectionModel::NoUpdate);
            }
            if (state.selectedPaths.contains(path)) {
                row->setSelected(true);
                source->setSelected(true);
            }
        }
    }
    updateSelection();
    detailsView_->verticalScrollBar()->setValue(state.verticalScroll);
    detailsView_->horizontalScrollBar()->setValue(state.horizontalScroll);
    detailsView_->setFocus(Qt::OtherFocusReason);
    return true;
}

void MainWindow::navigateDetailsBack() {
    if (!previousLocations_.empty()) navigateBrowserHistory(false, previousLocations_.size() - 1);
}

void MainWindow::navigateDetailsForward() {
    if (!nextLocations_.empty()) navigateBrowserHistory(true, nextLocations_.size() - 1);
}

void MainWindow::navigateBrowserHistory(bool forward, size_t index) {
    auto& history = forward ? nextLocations_ : previousLocations_;
    auto& opposite = forward ? previousLocations_ : nextLocations_;
    if (index >= history.size()) return;
    const BrowserLocationState current = captureBrowserLocation();
    const BrowserLocationState state = history.at(index);
    if (restoreBrowserLocation(state)) {
        pushBrowserHistory(opposite, current);
        for (size_t position = history.size(); position > index + 1; --position)
            pushBrowserHistory(opposite, history.at(position - 1));
        history.erase(history.begin() + index, history.end());
    }
    updateNavigationUi();
}

void MainWindow::buildHistoryMenu(QMenu* menu, bool forward) {
    menu->clear();
    const auto& history = forward ? nextLocations_ : previousLocations_;
    for (size_t position = history.size(); position > 0; --position) {
        const size_t index = position - 1;
        const auto& state = history.at(index);
        QString title = QFileInfo(state.sourcePath).fileName();
        if (title.isEmpty()) title = QDir::toNativeSeparators(state.sourcePath);
        title += QStringLiteral("  ") + state.path;
        title = menu->fontMetrics().elidedText(title, Qt::ElideMiddle, 480);
        title.replace(QStringLiteral("&"), QStringLiteral("&&"));
        auto* action = menu->addAction(state.folderMode ? settingsIcons_.folderOpenIcon()
            : settingsIcons_.iconForFileName(state.sourcePath), title);
        action->setToolTip(QDir::toNativeSeparators(state.sourcePath) + QLatin1Char('\n') + state.path);
        action->setProperty("historyOffset", qulonglong(history.size() - position));
        action->setProperty("sourcePath", state.sourcePath);
        action->setProperty("locationPath", state.path);
        connect(action, &QAction::triggered, this,
                [this, forward, index] { navigateBrowserHistory(forward, index); });
    }
    if (!history.empty()) {
        menu->addSeparator();
        auto* clear = menu->addAction(guiIcon(GuiIcon::Delete), QStringLiteral("Clear navigation history"));
        clear->setObjectName(QStringLiteral("clearNavigationHistoryAction"));
        connect(clear, &QAction::triggered, this, [this] {
            previousLocations_.clear();
            nextLocations_.clear();
            updateNavigationUi();
        });
    }
}

void MainWindow::navigateSourceAncestor(const QString& directory) {
    if (currentFilePath_.isEmpty() || !QFileInfo(directory).isDir()) return;
    const QDir target(directory);
    const QString relative = QDir::fromNativeSeparators(target.relativeFilePath(currentFilePath_));
    if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
        QDir::isAbsolutePath(relative)) return;
    const QString child = target.filePath(relative.section(QLatin1Char('/'), 0, 0));
    openFolderPath(directory);
    for (int index = 0; index < detailsView_->topLevelItemCount(); ++index) {
        auto* row = detailsView_->topLevelItem(index);
        auto* item = detailsSourceItem(row);
        if (item && item->data(0, LocalPathRole).toString() == child) {
            detailsView_->setCurrentItem(row);
            detailsView_->scrollToItem(row);
            break;
        }
    }
    detailsView_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::buildAncestorMenu(QMenu* menu) {
    menu->clear();
    const QString sourcePath = currentFilePath_;
    if (currentDetailsLocation_) {
        for (auto* ancestor = currentDetailsLocation_->parent();; ancestor = ancestor->parent()) {
            const QString path = detailsPath(ancestor);
            QString title = ancestor ? ancestor->text(0) : QFileInfo(sourcePath).fileName();
            if (title.isEmpty()) title = QDir::toNativeSeparators(sourcePath);
            title = menu->fontMetrics().elidedText(title, Qt::ElideMiddle, 480);
            title.replace(QStringLiteral("&"), QStringLiteral("&&"));
            auto* action = menu->addAction(ancestor || folderMode_ ? settingsIcons_.folderOpenIcon()
                : settingsIcons_.iconForFileName(sourcePath), title);
            action->setToolTip(path);
            action->setProperty("locationPath", path);
            connect(action, &QAction::triggered, this, [this, sourcePath, path] {
                if (sourcePath != currentFilePath_) return;
                const quint64 generation = browserGeneration_;
                auto* target = findDetailsPath(path);
                if (generation != browserGeneration_) return;
                if (!target && path != QStringLiteral("\\")) return;
                auto* child = currentDetailsLocation_;
                while (child && child->parent() != target) child = child->parent();
                navigateDetailsTo(target);
                if (generation != browserGeneration_) return;
                if (child) { selectDetailsSource(child); syncSelectionFromDetails(); }
                detailsView_->setFocus(Qt::OtherFocusReason);
            });
            if (!ancestor) break;
        }
    }
    if (currentFilePath_.isEmpty()) return;
    QString directory = QFileInfo(currentFilePath_).absolutePath();
    if (directory == currentFilePath_) return;
    if (!menu->isEmpty()) menu->addSeparator();
    for (;;) {
        QString title = menu->fontMetrics().elidedText(QDir::toNativeSeparators(directory), Qt::ElideMiddle, 480);
        title.replace(QStringLiteral("&"), QStringLiteral("&&"));
        auto* action = menu->addAction(settingsIcons_.folderOpenIcon(), title);
        action->setProperty("sourcePath", directory);
        action->setToolTip(QDir::toNativeSeparators(directory));
        connect(action, &QAction::triggered, this,
                [this, directory] { navigateSourceAncestor(directory); });
        const QString parent = QFileInfo(directory).absolutePath();
        if (parent == directory) break;
        directory = parent;
    }
}

void MainWindow::navigateDetailsUp() {
    if (!currentDetailsLocation_) {
        if (currentFilePath_.isEmpty()) return;
        const QFileInfo source(currentFilePath_);
        const QString parent = source.absolutePath();
        if (parent == source.absoluteFilePath()) return;
        navigateSourceAncestor(parent);
        return;
    }
    auto* departed = currentDetailsLocation_;
    const quint64 generation = browserGeneration_;
    navigateDetailsTo(departed->parent());
    if (generation != browserGeneration_) return;
    selectDetailsSource(departed);
    syncSelectionFromDetails();
    detailsView_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::navigateDetailsAddress() {
    if (!addressEdit_)
        return;
    QString path = addressEdit_->text().trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2);
#ifdef Q_OS_WIN
    const bool localAbsolute = path.startsWith(QStringLiteral("\\\\")) ||
        path.startsWith(QStringLiteral("//")) ||
        (path.size() >= 3 && path.at(0).isLetter() && path.at(1) == QLatin1Char(':') &&
         (path.at(2) == QLatin1Char('/') || path.at(2) == QLatin1Char('\\')));
#else
    const bool localAbsolute = path.startsWith(QLatin1Char('/'));
#endif
    if (localAbsolute) {
        const QFileInfo destination(path);
        if (destination.exists() && (destination.isDir() || destination.isFile())) {
            openFilePath(destination.absoluteFilePath());
            detailsView_->setFocus(Qt::OtherFocusReason);
        } else {
            updateNavigationUi();
            messageLabel_->setText(QStringLiteral("Address not found: %1").arg(path));
        }
        return;
    }
    path.replace(QLatin1Char('/'), QLatin1Char('\\'));
    QString rootTest = path;
    rootTest.remove(QLatin1Char('\\'));
    if (rootTest.trimmed().isEmpty()) {
        navigateDetailsTo(nullptr);
        return;
    }

    const quint64 generation = browserGeneration_;
    QTreeWidgetItem* target = findDetailsPath(path);
    if (generation != browserGeneration_) return;
    if (!target || (!itemIsDirectoryLike(target) &&
        !target->data(0, PendingRole).toBool() && target->childCount() == 0)) {
        updateNavigationUi();
        if (messageLabel_)
            messageLabel_->setText(QStringLiteral("Address not found: %1").arg(path));
        return;
    }
    navigateDetailsTo(target);
    detailsView_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::updateNavigationUi() {
    if (!addressEdit_)
        return;
    if (searchAction_) searchAction_->setEnabled(folderMode_ || currentSession_.isOpen());
    if (refreshSourceAction_) refreshSourceAction_->setEnabled(!currentFilePath_.isEmpty());
    QSignalBlocker blocker(addressEdit_);
    addressEdit_->setText(detailsPath(currentDetailsLocation_));
    backButton_->setEnabled(detailsMode_ && !previousLocations_.empty());
    forwardButton_->setEnabled(detailsMode_ && !nextLocations_.empty());
    const QFileInfo sourceInfo(currentFilePath_);
    const bool sourceHasParent = !currentFilePath_.isEmpty() &&
        sourceInfo.absolutePath() != sourceInfo.absoluteFilePath();
    upButton_->setEnabled(detailsMode_ && (currentDetailsLocation_ || sourceHasParent));
    addressEdit_->setEnabled(detailsMode_ && (folderMode_ || currentSession_.isOpen()));
    if (sourceLabel_) {
        sourceLabel_->setText(currentFilePath_.isEmpty() ? QStringLiteral("Peare")
            : QDir::toNativeSeparators(currentFilePath_));
        sourceFormatLabel_->setText(folderMode_ ? QStringLiteral("Local folder")
            : currentSession_.isOpen() ? pearegui::containerName(currentSession_.containerFormat())
            : directImageMode_ ? QStringLiteral("Image") : QString());
        sourceIcon_->setPixmap((folderMode_ ? settingsIcons_.folderOpenIcon()
            : settingsIcons_.iconForFileName(currentFilePath_)).pixmap(24, 24));
    }
    updatePaneVisibility();
}

void MainWindow::refreshBrowserSource() {
    if (currentFilePath_.isEmpty() || extractionActive_ || archiveTestActive_) return;
    BrowserLocationState state = captureBrowserLocation();
    QTreeWidgetItem* retryLocation = detailsMode_ && currentDetailsLocation_ ? currentDetailsLocation_ : treeView_->currentItem();
    const QString retryPath = retryLocation && retryLocation->data(0, PendingRole).toBool() &&
        !retryLocation->data(0, ExpansionErrorRole).toString().isEmpty() ? detailsPath(retryLocation) : QString();
    const QStringList expanded = captureWriterViewState().expandedPaths;
    const auto previous = previousLocations_;
    const auto next = nextLocations_;
    const int treeVertical = treeView_->verticalScrollBar()->value();
    const int treeHorizontal = treeView_->horizontalScrollBar()->value();
    if (!detailsMode_) {
        state.selectedPaths.clear();
        for (auto* item : treeView_->selectedItems()) state.selectedPaths.append(detailsPath(item));
        state.currentPath = treeView_->currentItem() ? detailsPath(treeView_->currentItem()) : QString();
    }
    const QScopedValueRollback<bool> metadataOnly(metadataSelection_, true);
    const QScopedValueRollback<bool> restoring(restoringBrowserSource_, true);
    if (state.folderMode) {
        cancelLocalTask();
        ++browserGeneration_;
        stoppedListingPaths_.clear();
        if (!showFolderSummary(state.sourcePath)) return;
    } else if (!openBrowserSource(state.sourcePath, state.password, state.privateKey, state.keyPassphrase, true)) return;
    const quint64 generation = browserGeneration_;
    previousLocations_ = previous;
    nextLocations_ = next;
    if (!stoppedListingPaths_.isEmpty()) { updateNavigationUi(); updateStatusSummary(); return; }
    for (const QString& path : expanded) {
        auto* item = findDetailsPath(path);
        if (generation != browserGeneration_ || !stoppedListingPaths_.isEmpty()) return;
        if (item) item->setExpanded(true);
        if (generation != browserGeneration_ || !stoppedListingPaths_.isEmpty()) return;
    }
    if (!retryPath.isEmpty()) {
        auto* item = findDetailsPath(retryPath);
        if (generation != browserGeneration_ || !stoppedListingPaths_.isEmpty()) return;
        if (item && item->data(0, PendingRole).toBool()) expandContainerItem(item);
        if (generation != browserGeneration_ || !stoppedListingPaths_.isEmpty()) return;
    }
    if (detailsMode_) {
        restoreBrowserLocation(state);
        if (generation != browserGeneration_) return;
    }
    else {
        filterEdit_->setText(state.filter);
        {
            const QSignalBlocker blocker(treeView_);
            treeView_->clearSelection();
            treeView_->setCurrentItem(nullptr);
            for (const QString& path : state.selectedPaths) {
                auto* item = findDetailsPath(path);
                if (generation != browserGeneration_) return;
                if (item) item->setSelected(true);
            }
            auto* item = findDetailsPath(state.currentPath);
            if (generation != browserGeneration_) return;
            if (item)
                treeView_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
        }
        updateSelection();
        treeView_->verticalScrollBar()->setValue(treeVertical);
        treeView_->horizontalScrollBar()->setValue(treeHorizontal);
        treeView_->setFocus(Qt::OtherFocusReason);
    }
    updateNavigationUi();
}

void MainWindow::showFileSearch() {
    if (searchDialog_) {
        searchDialog_->show();
        searchDialog_->raise();
        searchDialog_->activateWindow();
        return;
    }
    if (!folderMode_ && !currentSession_.isOpen()) return;
    SearchLocation location;
    location.sourcePath = currentFilePath_;
    location.folderPath = detailsPath(currentDetailsLocation_);
    if (!detailsMode_) {
        auto* selected = treeView_->currentItem();
        location.folderPath = detailsPath(selected && itemIsDirectoryLike(selected) ? selected
            : selected ? selected->parent() : nullptr);
    }
    location.local = folderMode_;
    location.password = currentSession_.password();
    location.privateKey = currentSession_.tibxPrivateKey();
    location.keyPassphrase = currentSession_.tibxKeyPassphrase();
    auto* dialog = new SearchDialog(std::move(location), this);
    searchDialog_ = dialog;
    dialog->locationRequested = [this](const QJsonObject& result) {
        const QString source = result.value(QStringLiteral("source")).toString();
        const bool local = result.value(QStringLiteral("local")).toBool();
        QScopedValueRollback<bool> metadataOnly(metadataSelection_, true);
        if (currentFilePath_ != source || folderMode_ != local) openBrowserSource(source);
        if (currentFilePath_ != source || folderMode_ != local ||
            !navigateToResource(result.value(QStringLiteral("path")).toString())) {
            statusBar()->showMessage(QStringLiteral("The search result is no longer available."), 10000);
            return;
        }
        statusBar()->showMessage(QStringLiteral("Search result selected"), 3000);
    };
    dialog->show();
}

void MainWindow::updatePaneVisibility() {
    if (!navigationPane_ || !previewPane_) return;
    navigationPane_->setVisible(!directImageMode_ && showNavigationAction_->isChecked());
    navigationBar_->setVisible(!directImageMode_ && detailsMode_);
    previewPane_->setVisible(directImageMode_ || showPreviewAction_->isChecked());
    showNavigationAction_->setEnabled(!directImageMode_);
    showTreeAction_->setEnabled(!directImageMode_ && detailsMode_);
    showPreviewAction_->setEnabled(!directImageMode_);
}

void MainWindow::clearContent() {
    if (previewResourceAction_)
        previewResourceAction_->setEnabled(false);
    fontGlyphMapLabel_ = nullptr;
    fontGlyphMapImageLabel_ = nullptr;
    fontGlyphMapPreviousButton_ = nullptr;
    fontGlyphMapNextButton_ = nullptr;
    fontGlyphMapPayload_.clear();
    fontGlyphMapValues_.clear();
    fontGlyphMapResourceType_.clear();
    fontGlyphMapUsesGlyphIndexes_ = false;
    fontGlyphMapPage_ = 0;
    QWidget* old = contentArea_ ? contentArea_->takeWidget() : nullptr;
    if (old) old->deleteLater();
    contentWidget_ = new QWidget;
    contentWidget_->setObjectName(QStringLiteral("previewContent"));
    contentWidget_->setStyleSheet(QStringLiteral("background: white;"));
    auto* layout = new QVBoxLayout(contentWidget_);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(3);
    layout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    if (contentArea_) {
        // Reset scrolling for each preview so text uses the full viewport.
        contentArea_->setWidgetResizable(true);
        contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        contentArea_->setWidget(contentWidget_);
    }
}

void MainWindow::openFile() {
    QFileDialog dialog(this, QStringLiteral("Open module"));
    dialog.setAcceptMode(QFileDialog::AcceptOpen);
    dialog.setFileMode(QFileDialog::ExistingFile);

    if (dialog.exec() != QDialog::Accepted) return;

    const QList<QUrl> urls = dialog.selectedUrls();
    if (urls.isEmpty()) return;

    const QUrl url = urls.first();
    const QString localPath = url.isLocalFile() ? url.toLocalFile() : url.toString();
    openFilePath(localPath);
}

void MainWindow::openFilePath(const QString& path) {
    openFilePath(path, QString());
}

void MainWindow::openFilePath(const QString& path, const QString& password) {
    openBrowserSource(path, password);
}

bool MainWindow::openBrowserSource(const QString& path, const QString& password,
                                   const QByteArray& privateKey, const QString& keyPassphrase, bool restoring) {
    if (extractionActive_) return false;
    const QScopedValueRollback<bool> metadata(metadataSelection_, activeLocalLoop_ && !restoring ? false : metadataSelection_);
    const QScopedValueRollback<bool> restoration(restoringBrowserSource_, restoring);
    cancelLocalTask();
    const quint64 generation = ++browserGeneration_;
    stoppedListingPaths_.clear();
    nativeDetailsPath_.clear();
    setProperty("browserSourceOpenCount", QVariant::fromValue<qulonglong>(++browserSourceOpenCount_));
    const QFileInfo info(path);
    peare_container_format format = PEARE_CONTAINER_UNKNOWN;
    const bool folder = info.isDir() &&
        (peare_opener_probe_directory(info.absoluteFilePath().toUtf8().constData(), &format) != PEARE_STATUS_OK ||
         format == PEARE_CONTAINER_UNKNOWN);
    QString sourcePassword = password;
    QByteArray sourceKey = privateKey;
    QString sourceKeyPassphrase = keyPassphrase;
    if (password.isNull() && privateKey.isEmpty() && keyPassphrase.isNull() && info.isFile()) {
        BrowserLocationState current;
        const BrowserLocationState* remembered = nullptr;
        if (currentFilePath_ == info.absoluteFilePath() && currentSession_.isOpen()) {
            current = captureBrowserLocation();
            remembered = &current;
        } else {
            for (auto entry = previousLocations_.crbegin(); entry != previousLocations_.crend(); ++entry) {
                if (entry->sourcePath == info.absoluteFilePath()) { remembered = &*entry; break; }
            }
            if (!remembered) {
                for (auto entry = nextLocations_.crbegin(); entry != nextLocations_.crend(); ++entry) {
                    if (entry->sourcePath == info.absoluteFilePath()) { remembered = &*entry; break; }
                }
            }
        }
        if (remembered) {
            sourcePassword = remembered->password;
            sourceKey = remembered->privateKey;
            sourceKeyPassphrase = remembered->keyPassphrase;
        }
    }
    auto previous = previousLocations_;
    auto next = nextLocations_;
    const bool sourceChanged = currentFilePath_ != info.absoluteFilePath() || folderMode_ != folder;
    if (sourceChanged && !currentFilePath_.isEmpty() && !restoringBrowserSource_) {
        pushBrowserHistory(previous, captureBrowserLocation());
        next.clear();
    }
    filterEdit_->clear();
    if (folder) {
        if (!showFolderSummary(info.absoluteFilePath())) return false;
    } else {
        currentFilePath_ = info.absoluteFilePath();
        showModuleSummary(currentFilePath_, sourcePassword, sourceKey, sourceKeyPassphrase);
    }
    if (generation != browserGeneration_) return false;
    previousLocations_ = std::move(previous);
    nextLocations_ = std::move(next);
    updateNavigationUi();
    extractToolbarAction_->setEnabled(!folderMode_ && currentSession_.isOpen());
    return true;
}

void MainWindow::showWriterError(const QString& title, const QString& message) {
    if (offscreenWriterScenario_) {
        offscreenWriterError_ = title + QStringLiteral(": ") + message;
        return;
    }
    QMessageBox::warning(this, title, message);
}

void MainWindow::reportOffscreenWriterStage(const QString& stage) {
    if (offscreenWriterProgress_) offscreenWriterProgress_(stage);
}

bool MainWindow::runOffscreenWriterScenario(const QString& imagePath,
                                            const QString& scenarioPath,
                                            const QString& reportPath,
                                            const QString& screenshotPath,
                                            QString* error) {
    auto fail = [&](const QString& message) {
        offscreenWriterScenario_ = false;
        offscreenWriterProgress_ = {};
        if (error) *error = message;
        return false;
    };
    QFile scenarioFile(scenarioPath);
    if (!scenarioFile.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Could not open scenario manifest."));
    QJsonParseError parseError{};
    const QJsonDocument scenarioDocument = QJsonDocument::fromJson(
        scenarioFile.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !scenarioDocument.isObject())
        return fail(QStringLiteral("Invalid scenario JSON: %1").arg(parseError.errorString()));
    const QJsonObject scenario = scenarioDocument.object();
    const QJsonArray operations = scenario.value(QStringLiteral("operations")).toArray();
    if (operations.isEmpty())
        return fail(QStringLiteral("Scenario has no operations."));

    QJsonArray results;
    QString activeOperation;
    auto writeProgress = [&](const QString& stage) {
        QJsonObject progress;
        progress.insert(QStringLiteral("image"), currentFilePath_.isEmpty()
            ? QFileInfo(imagePath).absoluteFilePath() : currentFilePath_);
        progress.insert(QStringLiteral("view"), scenario.value(QStringLiteral("view")));
        progress.insert(QStringLiteral("stage"), stage);
        progress.insert(QStringLiteral("operations"), results);
        if (!activeOperation.isEmpty())
            progress.insert(QStringLiteral("active_operation"), activeOperation);
        QFile reportFile(reportPath);
        if (reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            reportFile.write(QJsonDocument(progress).toJson(QJsonDocument::Indented));
            reportFile.close();
        }
    };
    offscreenWriterProgress_ = writeProgress;
    writeProgress(QStringLiteral("opening-image"));

    offscreenWriterScenario_ = true;
    offscreenWriterTargetIndex_ = scenario.value(QStringLiteral("target_index")).toInt(-1);
    offscreenWriterTextAnswers_.clear();
    offscreenWriterFileAnswers_.clear();
    offscreenWriterAddSources_.clear();
    offscreenWriterAddDestination_.clear();
    offscreenWriterTextIndex_ = 0;
    offscreenWriterFileIndex_ = 0;
    offscreenWriterError_.clear();

    resize(1280, 800);
    show();
    openFilePath(imagePath,
        scenario.value(QStringLiteral("initial_password")).toString());
    QApplication::processEvents();
    if (!currentSession_.isOpen())
        return fail(QStringLiteral("The GUI could not open the test image."));
    writeProgress(QStringLiteral("image-opened"));
    setDetailsMode(scenario.value(QStringLiteral("view")).toString() ==
                   QStringLiteral("details"));
    QApplication::processEvents();

    auto normalizedViewPath = [](QString path) {
        path.replace(QLatin1Char('/'), QLatin1Char('\\'));
        while (path.startsWith(QLatin1Char('\\'))) path.remove(0, 1);
        while (path.endsWith(QLatin1Char('\\'))) path.chop(1);
        return path.isEmpty() ? QStringLiteral("\\")
                              : QStringLiteral("\\") + path + QStringLiteral("\\");
    };
    for (const QJsonValue& value : operations) {
        if (!value.isObject()) return fail(QStringLiteral("Operation must be an object."));
        const QJsonObject operation = value.toObject();
        const QString kind = operation.value(QStringLiteral("type")).toString();
        activeOperation = operation.value(QStringLiteral("test_id")).toString(kind);
        const QString viewPath = operation.value(QStringLiteral("view_path")).toString();
        QTreeWidgetItem* viewLocation = viewPath.isEmpty()
            ? nullptr : findDetailsPath(viewPath);
        if (!viewPath.isEmpty() && !viewLocation)
            return fail(QStringLiteral("View path was not found: %1").arg(viewPath));
        if (detailsMode_) {
            navigateDetailsTo(viewLocation, false);
        } else if (viewLocation) {
            for (QTreeWidgetItem* parent = viewLocation; parent; parent = parent->parent())
                parent->setExpanded(true);
        }

        const QString parentPath = operation.value(QStringLiteral("parent")).toString();
        const QString entryPath = operation.value(QStringLiteral("path")).toString();
        QTreeWidgetItem* selected = nullptr;
        if (!parentPath.isEmpty()) selected = findDetailsPath(parentPath);
        else if (!entryPath.isEmpty()) selected = findDetailsPath(entryPath);
        if ((!parentPath.isEmpty() || !entryPath.isEmpty()) && !selected)
            return fail(QStringLiteral("Selected path was not found: %1")
                        .arg(parentPath.isEmpty() ? entryPath : parentPath));
        if (selected) {
            treeView_->setCurrentItem(selected, 0, QItemSelectionModel::ClearAndSelect);
        } else {
            treeView_->clearSelection();
            treeView_->setCurrentItem(nullptr);
        }
        QApplication::processEvents();
        offscreenWriterError_.clear();
        writeProgress(QStringLiteral("operation-started: ") + kind);

        if (kind == QStringLiteral("create_directory") ||
            kind == QStringLiteral("create_file")) {
            const QString name = operation.value(QStringLiteral("name")).toString();
            if (name.isEmpty()) return fail(QStringLiteral("Create operation has no name."));
            offscreenWriterTextAnswers_ = QStringList{name};
            offscreenWriterTextIndex_ = 0;
            QAction* action = kind == QStringLiteral("create_directory")
                ? newFolderAction_ : newFileAction_;
            if (!action || !action->isEnabled())
                return fail(QStringLiteral("GUI create action is disabled: %1").arg(kind));
            action->trigger();
        } else if (kind == QStringLiteral("add_files")) {
            offscreenWriterAddSources_.clear();
            for (const QJsonValue& source : operation.value(QStringLiteral("sources")).toArray())
                offscreenWriterAddSources_.push_back(source.toString());
            if (offscreenWriterAddSources_.isEmpty())
                return fail(QStringLiteral("Add-files operation has no sources."));
            if (!addFilesAction_ || !addFilesAction_->isEnabled())
                return fail(QStringLiteral("GUI Add files action is disabled."));
            offscreenWriterAddDestination_ =
                operation.value(QStringLiteral("destination")).toString();
            addFilesAction_->trigger();
        } else if (kind == QStringLiteral("create_container")) {
            offscreenWriterCreateSources_.clear();
            for (const QJsonValue& source : operation.value(QStringLiteral("sources")).toArray())
                offscreenWriterCreateSources_.push_back(source.toString());
            offscreenWriterCreateOptions_ = operation;
            if (!createArchiveAction_ || !createArchiveAction_->isEnabled())
                return fail(QStringLiteral("GUI Add files to action is unavailable."));
            createArchiveAction_->trigger();
            if (!offscreenWriterError_.isEmpty()) return fail(offscreenWriterError_);
            if (!currentSession_.isOpen())
                return fail(QStringLiteral("The GUI did not open the created container."));
        } else if (kind == QStringLiteral("rename")) {
            offscreenWriterTextAnswers_ = QStringList{
                operation.value(QStringLiteral("name")).toString()};
            offscreenWriterTextIndex_ = 0;
            if (!renameAction_ || !renameAction_->isEnabled()) {
                peare_writer_update_capabilities capabilities = 0;
                const QByteArray path = currentFilePath_.toUtf8();
                peare_writer_get_update_capabilities(path.constData(), 0, &capabilities);
                return fail(QStringLiteral("GUI Rename action is disabled: entry=%1 type=%2 writerPath=%3 capabilities=0x%4 selected=%5")
                    .arg(entryPath, selected ? selected->data(0, TypeRole).toString()
                                              : QStringLiteral("<none>"),
                         writerEntryPath(selected), QString::number(capabilities, 16),
                         QString::number(treeView_->selectedItems().size())));
            }
            renameAction_->trigger();
        } else if (kind == QStringLiteral("replace")) {
            offscreenWriterFileAnswers_ = QStringList{
                operation.value(QStringLiteral("source")).toString()};
            offscreenWriterFileIndex_ = 0;
            if (!replaceAction_ || !replaceAction_->isEnabled())
                return fail(QStringLiteral("GUI Replace action is disabled."));
            replaceAction_->trigger();
        } else if (kind == QStringLiteral("delete")) {
            if (!deleteAction_ || !deleteAction_->isEnabled())
                return fail(QStringLiteral("GUI Delete action is disabled."));
            deleteAction_->trigger();
        } else {
            return fail(QStringLiteral("Unknown GUI writer operation: %1").arg(kind));
        }
        QApplication::processEvents();
        const QString operationError = offscreenWriterError_;
        const bool expectedError = operation.value(QStringLiteral("expect_error")).toBool();
        if (operationError.isEmpty() == expectedError)
            return fail(operationError.isEmpty() ? QStringLiteral("Expected archive update failure did not occur.") : operationError);
        offscreenWriterError_.clear();

        const QString expectPresent = operation.value(QStringLiteral("expect_present")).toString();
        const QString expectAbsent = operation.value(QStringLiteral("expect_absent")).toString();
        if (!expectPresent.isEmpty() && !findDetailsPath(expectPresent))
            return fail(QStringLiteral("Expected GUI path is missing: %1").arg(expectPresent));
        if (!expectAbsent.isEmpty() && findDetailsPath(expectAbsent))
            return fail(QStringLiteral("Deleted GUI path is still present: %1").arg(expectAbsent));
        if (detailsMode_ && detailsPath(currentDetailsLocation_) !=
                normalizedViewPath(viewPath))
            return fail(QStringLiteral("Details view did not preserve location: %1")
                        .arg(viewPath));

        if (kind == QStringLiteral("create_container") &&
            operation.value(QStringLiteral("cleanup_created_container")).toBool()) {
            const QString createdPath = currentFilePath_;
            if (createdPath.isEmpty() ||
                QFileInfo(createdPath).absoluteFilePath() ==
                    QFileInfo(imagePath).absoluteFilePath())
                return fail(QStringLiteral("Created output path is invalid."));
            openFilePath(imagePath);
            QApplication::processEvents();
            if (!currentSession_.isOpen())
                return fail(QStringLiteral("The GUI could not restore the test image."));
            if (QFileInfo(createdPath).suffix().compare(
                    QStringLiteral("vmdk"), Qt::CaseInsensitive) == 0) {
                QFile descriptor(createdPath);
                if (!descriptor.open(QIODevice::ReadOnly | QIODevice::Text))
                    return fail(QStringLiteral("Could not inspect the disposable VMDK descriptor."));
                const QString descriptorText = QString::fromUtf8(descriptor.readAll());
                descriptor.close();
                const QString baseDirectory = QDir::cleanPath(
                    QFileInfo(createdPath).absolutePath()) + QLatin1Char('/');
                const QRegularExpression extentLine(
                    QStringLiteral("^(?:RW|RDONLY|NOACCESS)\\s+\\d+\\s+\\S+\\s+\"([^\"]+)\""));
                for (const QString& line : descriptorText.split(QLatin1Char('\n'))) {
                    const auto match = extentLine.match(line.trimmed());
                    if (!match.hasMatch()) continue;
                    const QString relativePath = match.captured(1);
                    if (QDir::isAbsolutePath(relativePath))
                        return fail(QStringLiteral("Disposable VMDK contains an absolute extent path."));
                    const QString extentPath = QDir::cleanPath(
                        QDir(QFileInfo(createdPath).absolutePath())
                            .absoluteFilePath(relativePath));
                    if (!extentPath.startsWith(baseDirectory, Qt::CaseInsensitive))
                        return fail(QStringLiteral("Disposable VMDK extent escapes its test directory."));
                    if (QFileInfo::exists(extentPath) && !QFile::remove(extentPath))
                        return fail(QStringLiteral("Could not remove a disposable VMDK extent."));
                }
            }
            if (!QFile::remove(createdPath))
                return fail(QStringLiteral("Could not remove disposable created output."));
        }

        QJsonObject result;
        result.insert(QStringLiteral("type"), kind);
        result.insert(QStringLiteral("test_id"), activeOperation);
        result.insert(QStringLiteral("passed"), true);
        result.insert(QStringLiteral("error"), operationError);
        result.insert(QStringLiteral("view_path"), detailsPath(currentDetailsLocation_));
        result.insert(QStringLiteral("selection"), detailsPath(treeView_->currentItem()));
        if (kind == QStringLiteral("add_files")) {
            result.insert(QStringLiteral("uses_worker"), property("archiveAddUsesWorker").toBool());
            result.insert(QStringLiteral("batch_phases"), property("archiveAddPhases").toInt());
            result.insert(QStringLiteral("icons_paused"), property("archiveAddIconsPaused").toBool());
        } else if (kind == QStringLiteral("create_directory") || kind == QStringLiteral("create_file") ||
                   kind == QStringLiteral("rename") || kind == QStringLiteral("replace") || kind == QStringLiteral("delete")) {
            result.insert(QStringLiteral("uses_worker"), property("archiveUpdateUsesWorker").toBool());
            result.insert(QStringLiteral("interactive_priority"), property("archiveUpdatePriority").toBool());
            result.insert(QStringLiteral("heartbeats"), property("archiveUpdateHeartbeats").toInt());
            result.insert(QStringLiteral("icons_paused"), property("archiveUpdateIconsPaused").toBool());
            result.insert(QStringLiteral("progress_dialogs"), findChildren<QProgressDialog*>(QStringLiteral("archiveUpdateProgress")).size());
        }
        results.push_back(result);
        writeProgress(QStringLiteral("operation-complete: ") + kind);
        activeOperation.clear();
    }

    if (offscreenWriterTextIndex_ != offscreenWriterTextAnswers_.size() ||
        offscreenWriterFileIndex_ != offscreenWriterFileAnswers_.size())
        return fail(QStringLiteral("Scenario did not consume all dialog answers."));
    const QPixmap screenshot = grab();
    if (screenshot.isNull() || !screenshot.save(screenshotPath, "PNG"))
        return fail(QStringLiteral("Could not save GUI writer screenshot."));
    QJsonObject report;
    report.insert(QStringLiteral("image"), currentFilePath_.isEmpty()
        ? QFileInfo(imagePath).absoluteFilePath() : currentFilePath_);
    report.insert(QStringLiteral("view"), scenario.value(QStringLiteral("view")));
    report.insert(QStringLiteral("stage"), QStringLiteral("complete"));
    report.insert(QStringLiteral("operations"), results);
    QFile reportFile(reportPath);
    if (!reportFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail(QStringLiteral("Could not write GUI writer report."));
    reportFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
    reportFile.close();
    offscreenWriterScenario_ = false;
    offscreenWriterProgress_ = {};
    if (error) error->clear();
    return true;
}

void MainWindow::openFolder() {
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Open folder"), currentDirectory_.isEmpty()
            ? QDir::homePath() : currentDirectory_);
    if (!path.isEmpty()) openFolderPath(path);
}

void MainWindow::addFilesToNewContainer() {
    if (extractionActive_ || archiveTestActive_ || activeLocalLoop_) return;
    QStringList sources = offscreenWriterScenario_ ? offscreenWriterCreateSources_ : QStringList();
    if (!offscreenWriterScenario_ && folderMode_) {
        for (auto* item : treeView_->selectedItems()) {
            const QString path = item->data(0, LocalPathRole).toString();
            if (!path.isEmpty() && (QFileInfo(path).isFile() || QFileInfo(path).isDir())) sources.append(path);
        }
    }
    const QFileInfo context(currentFilePath_);
    const QString directory = !sources.isEmpty() ? QFileInfo(sources.first()).absolutePath()
        : context.isDir() ? context.absoluteFilePath()
        : context.isFile() ? context.absolutePath()
        : currentDirectory_.isEmpty() ? QDir::homePath() : currentDirectory_;
    QString sourceError;
    const QStringList protectedPaths = sourceFilesForOutput(&sourceError);
    if (!sourceError.isEmpty()) { showWriterError(QStringLiteral("Create archive"), sourceError); return; }
    ArchiveCreationDialog dialog(directory, sources, protectedPaths, this);
    auto* formatSelector = dialog.findChild<QComboBox*>(QStringLiteral("createFormatSelector"));
    auto* variantSelector = dialog.findChild<QComboBox*>(QStringLiteral("createVariantSelector"));
    auto* filesystemSelector = dialog.findChild<QComboBox*>(QStringLiteral("createFilesystemSelector"));
    auto* outputSelector = dialog.findChild<QLineEdit*>(QStringLiteral("createDestinationPath"));
    auto* buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("createArchiveButtons"));
    if (offscreenWriterScenario_) {
        const int formatIndex = formatSelector->findData(
            offscreenWriterCreateOptions_.value(QStringLiteral("format")).toString());
        if (formatIndex < 0) {
            offscreenWriterError_ = QStringLiteral("GUI format selector has no requested format.");
            return;
        }
        formatSelector->setCurrentIndex(formatIndex);
        const int variantIndex = variantSelector->findData(
            offscreenWriterCreateOptions_.value(QStringLiteral("variant")).toString());
        if (variantIndex < 0) {
            offscreenWriterError_ = QStringLiteral("GUI variant selector has no requested variant.");
            return;
        }
        variantSelector->setCurrentIndex(variantIndex);
        const QString filesystem = offscreenWriterCreateOptions_
            .value(QStringLiteral("filesystem")).toString();
        if (!filesystem.isEmpty()) {
            const int filesystemIndex = filesystemSelector->findData(filesystem);
            if (filesystemIndex < 0) {
                offscreenWriterError_ = QStringLiteral("GUI filesystem selector has no requested filesystem.");
                return;
            }
            filesystemSelector->setCurrentIndex(filesystemIndex);
        }
        outputSelector->setText(
            offscreenWriterCreateOptions_.value(QStringLiteral("destination")).toString());
        if (offscreenWriterCreateOptions_.contains(QStringLiteral("password"))) {
            dialog.findChild<QCheckBox*>(QStringLiteral("createEncryption"))->setChecked(true);
            const QString password = offscreenWriterCreateOptions_.value(QStringLiteral("password")).toString();
            dialog.findChild<QLineEdit*>(QStringLiteral("createPassword"))->setText(password);
            dialog.findChild<QLineEdit*>(QStringLiteral("createPasswordConfirmation"))->setText(password);
        }
        QTimer::singleShot(0, &dialog, [this, &dialog, buttons] {
            if (buttons->button(QDialogButtonBox::Save)->isEnabled())
                buttons->button(QDialogButtonBox::Save)->click();
            else {
                offscreenWriterError_ = dialog.findChild<QLabel*>(QStringLiteral("createDestinationStatus"))->text();
                dialog.reject();
            }
        });
        if (dialog.exec() != QDialog::Accepted) return;
    } else if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const ArchiveCreationOptions options = dialog.options();
    const QString outputPath = options.destination;
    if (QFileInfo::exists(outputPath) &&
        QMessageBox::question(this, QStringLiteral("Replace destination"),
            QStringLiteral("The destination already exists. Replace it?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;

    std::vector<QByteArray> sourcePaths;
    std::vector<QByteArray> entryNames;
    std::vector<peare_writer_input_file> inputFiles;
    sourcePaths.reserve(size_t(options.sources.size()));
    entryNames.reserve(size_t(options.sources.size()));
    inputFiles.reserve(size_t(options.sources.size()));
    for (int i = 0; i < options.sources.size(); ++i) {
        sourcePaths.push_back(options.sources.at(i).toUtf8());
        entryNames.push_back(options.names.at(i).toUtf8());
    }
    for (size_t i = 0; i < sourcePaths.size(); ++i)
        inputFiles.push_back({sourcePaths[i].constData(), entryNames[i].constData()});

    const QByteArray formatUtf8 = options.format.toUtf8();
    const QByteArray variantUtf8 = options.variant.toUtf8();
    const QByteArray filesystemUtf8 = options.filesystem.toUtf8();
    const QByteArray outputUtf8 = outputPath.toUtf8();
    const peare_writer_create_options createOptions = {
        formatUtf8.constData(), variantUtf8.constData(),
        filesystemUtf8.isEmpty() ? nullptr : filesystemUtf8.constData()
    };
    if (offscreenWriterProgress_)
        offscreenWriterProgress_(QStringLiteral("creating-container"));
    ArchiveBatchResult result;
    {
        const QScopedValueRollback<bool> active(extractionActive_, true);
        result = runArchiveBatch(this, QStringLiteral("Create archive"), outputUtf8, options.password,
            &createOptions, 0, inputFiles, offscreenWriterCreateOptions_.value(QStringLiteral("cancel_phase")).toInt(-1));
    }
    setProperty("archiveCreateUsesWorker", result.usesWorker);
    setProperty("archiveCreateInteractivePriority", result.interactivePriority);
    setProperty("archiveCreatePhases", result.phases);
    setProperty("archiveCreateCancelled", result.status == PEARE_WRITER_CANCELLED);
    if (result.status == PEARE_WRITER_CANCELLED) {
        statusBar()->showMessage(QStringLiteral("Archive creation cancelled"));
        return;
    }
    if (result.status != PEARE_WRITER_OK || !result.error.isEmpty()) {
        showWriterError(QStringLiteral("Create archive"), result.error);
        return;
    }
    if (offscreenWriterProgress_)
        offscreenWriterProgress_(QStringLiteral("opening-created-container"));
    openFilePath(outputPath, options.password);
    if (offscreenWriterProgress_)
        offscreenWriterProgress_(QStringLiteral("created-container-opened"));
}

void MainWindow::addFilesToContainer(const QStringList& requestedSources,
                                    const QString& requestedDestination,
                                    QTreeWidgetItem* destinationItem) {
    if (currentFilePath_.isEmpty() || folderMode_) return;
    if (!writerDestinationAvailable(destinationItem)) {
        showWriterError(QStringLiteral("Add files"), QStringLiteral("Navigate to a writable folder in the source archive."));
        return;
    }
    const QStringList sources = requestedSources.isEmpty()
        ? QFileDialog::getOpenFileNames(
              this, QStringLiteral("Add files"), currentDirectory_.isEmpty()
                  ? QFileInfo(currentFilePath_).absolutePath() : currentDirectory_)
        : requestedSources;
    if (sources.isEmpty()) return;
    const QString destination = requestedSources.isEmpty()
        ? writerDestinationPath(treeView_->currentItem()) : requestedDestination;

    const QString containerPath = currentFilePath_;
    const QByteArray containerUtf8 = containerPath.toUtf8();
    const size_t targetCount = peare_writer_update_target_count(containerUtf8.constData());
    size_t targetIndex = 0;
    if (targetCount > 1) {
        if (offscreenWriterScenario_) {
            if (offscreenWriterTargetIndex_ < 0 ||
                size_t(offscreenWriterTargetIndex_) >= targetCount) {
                offscreenWriterError_ = QStringLiteral("Invalid writer target index.");
                return;
            }
            targetIndex = size_t(offscreenWriterTargetIndex_);
        } else {
        QStringList targetNames;
        for (size_t i = 0; i < targetCount; ++i) {
            char name[256] = {};
            const peare_writer_status targetStatus = peare_writer_get_update_target_name(
                containerUtf8.constData(), i, name, sizeof(name));
            if (targetStatus != PEARE_WRITER_OK) {
                QMessageBox::warning(this, QStringLiteral("Add files"),
                    QString::fromUtf8(peare_writer_status_message(targetStatus)));
                return;
            }
            targetNames.push_back(QString::fromUtf8(name));
        }
        bool accepted = false;
        const QString selected = QInputDialog::getItem(
            this, QStringLiteral("Select destination volume"),
            QStringLiteral("Choose a destination:"), targetNames, 0, false, &accepted);
        if (!accepted) return;
        targetIndex = size_t(targetNames.indexOf(selected));
        }
    }

    std::vector<QByteArray> sourcePaths;
    std::vector<QByteArray> entryNames;
    std::vector<peare_writer_input_file> inputFiles;
    sourcePaths.reserve(size_t(sources.size()));
    entryNames.reserve(size_t(sources.size()));
    inputFiles.reserve(size_t(sources.size()));
    for (const QString& source : sources) {
        sourcePaths.push_back(source.toUtf8());
        const QString baseName = QFileInfo(source).fileName();
        const QString entryName = destination.isEmpty() ? baseName
            : destination + QLatin1Char('/') + baseName;
        entryNames.push_back(entryName.toUtf8());
    }
    for (size_t i = 0; i < sourcePaths.size(); ++i)
        inputFiles.push_back({sourcePaths[i].constData(), entryNames[i].constData()});

    const WriterViewState viewState = captureWriterViewState();
    const QString password = currentSession_.password();
    if (treeIconTimer_) treeIconTimer_->stop();
    if (detailsIconTimer_) detailsIconTimer_->stop();
    pendingEmbeddedIconItems_.clear();
    treeIconIndex_ = 0;
    detailsIconIndex_ = 0;
    setProperty("archiveAddIconsPaused", (!treeIconTimer_ || !treeIconTimer_->isActive()) &&
        (!detailsIconTimer_ || !detailsIconTimer_->isActive()));
    currentSession_.close();
    childSessions_.clear();
    directResourcePayloads_.clear();
    directResourceType_.clear();
    ArchiveBatchResult result;
    reportOffscreenWriterStage(QStringLiteral("writer-update-started"));
    {
        const QScopedValueRollback<bool> active(extractionActive_, true);
        result = runArchiveBatch(this, QStringLiteral("Add files and folders"), containerUtf8,
            password, nullptr, targetIndex, inputFiles);
    }
    setProperty("archiveAddUsesWorker", result.usesWorker);
    setProperty("archiveAddPhases", result.phases);
    if (result.status == PEARE_WRITER_OK && result.error.isEmpty())
        reportOffscreenWriterStage(QStringLiteral("writer-update-finished"));
    refreshWriterView(viewState);
    if (result.status == PEARE_WRITER_CANCELLED)
        statusBar()->showMessage(QStringLiteral("Archive update cancelled"));
    else if (result.status != PEARE_WRITER_OK || !result.error.isEmpty())
        showWriterError(QStringLiteral("Add files"), result.error);
}

void MainWindow::openFolderPath(const QString& path) {
    if (QFileInfo(path).isDir()) openBrowserSource(path);
}

bool MainWindow::showFolderSummary(const QString& path) {
    const quint64 generation = browserGeneration_;
    sourceListingError_.clear();
    if (extractionActive_) return false;
    nativeDetailsPath_.clear();
    const QFileInfo info(path);
    filterEdit_->clear();
    folderMode_ = true;
    sourceCanAddFiles_ = false;
    sourceWriterCapabilities_ = 0;
    directImageMode_ = false;
    extractToolbarAction_->setEnabled(false);
    testArchiveAction_->setEnabled(false);
    currentDirectory_ = info.absoluteFilePath();
    currentFilePath_ = currentDirectory_;
    currentSession_.close();
    childSessions_.clear();
    if (detailsIconTimer_) detailsIconTimer_->stop();
    if (treeIconTimer_) treeIconTimer_->stop();
    pendingEmbeddedIconItems_.clear();
    treeIconIndex_ = 0;
    currentDetailsLocation_ = nullptr;
    previousLocations_.clear();
    nextLocations_.clear();
    {
        QSignalBlocker treeSignals(treeView_);
        QSignalBlocker detailsSignals(detailsView_);
        detailsView_->clear();
        treeView_->clear();
    }
    clearContent();
    messageLabel_->clear();
    resourceMenu_->setEnabled(false);
    addFilesAction_->setEnabled(false);
    exportOriginalAction_->setEnabled(false);
    exportConvertedAction_->setEnabled(false);
    exportAllAction_->setEnabled(false);
    newFolderAction_->setEnabled(false);
    newFileAction_->setEnabled(false);
    newSymbolicLinkAction_->setEnabled(false);
    newJunctionAction_->setEnabled(false);
    renameAction_->setEnabled(false);
    deleteAction_->setEnabled(false);
    replaceAction_->setEnabled(false);
    updateNavigationUi();
    if (!populateLocalDirectory(currentDirectory_, nullptr)) return false;
    if (detailsMode_ && !restoringBrowserSource_) navigateDetailsTo(nullptr, false);
    if (generation != browserGeneration_) return false;
    updateNavigationUi();
    setWindowTitle(QStringLiteral("Folder: %1").arg(QDir::toNativeSeparators(currentDirectory_)));
    messageLabel_->setText(currentDirectory_);
    const bool available = sourceListingError_.isEmpty();
    newFolderAction_->setEnabled(available);
    newFileAction_->setEnabled(available);
    newSymbolicLinkAction_->setEnabled(available);
    newJunctionAction_->setEnabled(available);
    renameAction_->setEnabled(false);
    deleteAction_->setEnabled(false);
    replaceAction_->setEnabled(false);
    if (!available) showListingError(sourceListingError_);
    return true;
}

bool MainWindow::runOffscreenFolderOpenScenario(const QString& directoryPath,
                                                const QString& relativeFilePath,
                                                const QString& screenshotPath,
                                                QString* error) {
    auto fail = [&](const QString& message) {
        if (error) *error = message;
        return false;
    };
    const QFileInfo directoryInfo(directoryPath);
    if (!directoryInfo.isDir() || relativeFilePath.trimmed().isEmpty())
        return fail(QStringLiteral("A folder and relative file path are required."));

    resize(1280, 800);
    show();
    openFolderPath(directoryInfo.absoluteFilePath());
    setDetailsMode(true);
    QApplication::processEvents();
    QTreeWidgetItem* item = findDetailsPath(relativeFilePath);
    if (!item || localDirectory(item))
        return fail(QStringLiteral("The requested file was not found in the opened folder."));
    const QString expectedPath = QFileInfo(item->data(0, LocalPathRole).toString()).absoluteFilePath();

    selectDetailsSource(item);
    QTreeWidgetItem* row = nullptr;
    for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* candidate = detailsView_->topLevelItem(i);
        if (detailsSourceItem(candidate) == item) {
            row = candidate;
            break;
        }
    }
    if (!row)
        return fail(QStringLiteral("The requested file is not visible in Details view."));

    emit detailsView_->itemActivated(row, 0);
    QApplication::processEvents();
    if (folderMode_ || currentFilePath_ != expectedPath || !currentSession_.isOpen())
        return fail(QStringLiteral("Activating the file did not open it through Peare."));

    const QPixmap screenshot = grab();
    if (screenshot.isNull() || !screenshot.save(screenshotPath, "PNG"))
        return fail(QStringLiteral("Could not save the folder-open screenshot."));
    return true;
}

bool MainWindow::runOffscreenExportAllScenario(const QString& archivePath,
                                               const QString& destination,
                                               const QString& relativeFilePath,
                                               QString* error) {
    auto fail = [&](const QString& message) {
        if (error) *error = message;
        return false;
    };
    if (relativeFilePath.trimmed().isEmpty() || !QDir(destination).exists())
        return fail(QStringLiteral("A destination and expected relative path are required."));

    openFilePath(archivePath, QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD")));
    qApp->processEvents();
    if (!currentSession_.isOpen())
        return fail(QStringLiteral("The archive did not open."));

    QString scopePath = qEnvironmentVariable("PEARE_GUI_TEST_EXPORT_SCOPE");
    scopePath.replace(QLatin1Char('/'), QLatin1Char('\\'));
    QTreeWidgetItem* scope = scopePath.isEmpty() ? nullptr : findDetailsPath(scopePath);
    if (!scopePath.isEmpty() && !scope) return fail(QStringLiteral("Cannot find the export scope"));
    if (scope && qgetenv("PEARE_GUI_TEST_EXPORT_BROWSED") == QByteArrayLiteral("1")) expandContainerItem(scope);
    detailsMode_ = qgetenv("PEARE_GUI_TEST_EXPORT_DETAILS") == QByteArrayLiteral("1");
    currentDetailsLocation_ = detailsMode_ ? scope : nullptr;
    {
        const QSignalBlocker blockTree(treeView_);
        treeView_->setCurrentItem(scope);
    }
    struct Snapshot {
        QTreeWidgetItem* item;
        QVariant pending, childSession;
        int children;
    };
    std::vector<Snapshot> snapshots;
    std::function<void(QTreeWidgetItem*)> snapshot = [&](QTreeWidgetItem* item) {
        snapshots.push_back({item, item->data(0, PendingRole), item->data(0, ChildSessionRole), item->childCount()});
        for (int index = 0; index < item->childCount(); ++index) snapshot(item->child(index));
    };
    for (int index = 0; index < treeView_->topLevelItemCount(); ++index) snapshot(treeView_->topLevelItem(index));
    const auto sessions = childSessions_.size();
    auto* preview = contentWidget_;
    int heartbeats = 0;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&] {
        if (!extractionActive_) return;
        ++heartbeats;
        if (qgetenv("PEARE_GUI_TEST_CANCEL_EXPORT") != QByteArrayLiteral("1")) return;
        auto* progress = findChild<QProgressDialog*>(QStringLiteral("extractionProgress"));
        if (progress && progress->isVisible()) {
            for (auto* button : progress->findChildren<QPushButton*>())
                if (button->text() == QStringLiteral("Cancel")) button->click();
        }
    });
    timer.start(0);
    const QString summary = exportAllResourcesToDirectory(destination);
    timer.stop();
    lastExtractionReport_.insert(QStringLiteral("gui_heartbeats"), heartbeats);
    setProperty("nestedExportReport", lastExtractionReport_);
    if (sessions != childSessions_.size() || preview != contentWidget_)
        return fail(QStringLiteral("Recursive export changed browser sessions or preview"));
    for (const auto& saved : snapshots)
        if (saved.item->childCount() != saved.children || saved.item->data(0, PendingRole) != saved.pending ||
            saved.item->data(0, ChildSessionRole) != saved.childSession)
            return fail(QStringLiteral("Recursive export expanded or changed the browser tree"));
    if (!lastExtractionReport_.value(QStringLiteral("uses_worker")).toBool())
        return fail(QStringLiteral("Recursive export did not use a worker"));
    const QString screenshot = qEnvironmentVariable("PEARE_GUI_TEST_EXPORT_SCREENSHOT");
    if (!screenshot.isEmpty()) {
        showExtractionReport(lastExtractionReport_);
        qApp->processEvents();
        if (!extractionResultsDialog_ || !extractionResultsDialog_->grab().save(screenshot, "PNG"))
            return fail(QStringLiteral("Cannot save recursive export results"));
    }
    if (qgetenv("PEARE_GUI_TEST_EXPORT_EXPECT_FAILURE") == QByteArrayLiteral("1"))
        return lastExtractionReport_.value(QStringLiteral("failed")).toInt() > 0 || fail(QStringLiteral("Expected an export failure"));
    if (qgetenv("PEARE_GUI_TEST_CANCEL_EXPORT") == QByteArrayLiteral("1"))
        return lastExtractionReport_.value(QStringLiteral("cancelled")).toBool() || fail(QStringLiteral("Export was not cancelled"));
    if (summary.isEmpty() || summary.contains(QStringLiteral("Failed:")) ||
        summary.contains(QStringLiteral("Canceled")))
        return fail(summary.isEmpty() ? QStringLiteral("Export all did not run.") : summary);

    QString normalizedPath = relativeFilePath;
    normalizedPath.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (normalizedPath.startsWith(QLatin1Char('/')) ||
        normalizedPath.split(QLatin1Char('/')).contains(QStringLiteral("..")))
        return fail(QStringLiteral("The expected path must stay inside the export directory."));
    const QString root = QDir(destination).filePath(
        pearegui::sanitizeFileName(QFileInfo(archivePath).completeBaseName()) +
        QStringLiteral("_resources"));
    const QString exportedPath = QDir(root).filePath(normalizedPath);
    if (!QFileInfo(exportedPath).isFile())
        return fail(QStringLiteral("The expected nested output file was not exported."));
    return true;
}

void MainWindow::cancelLocalTask() {
    const QString phase = activeLocalProgress_ ? activeLocalProgress_->property("listingPhase").toString() : QString();
    if (phase == QStringLiteral("source-open") || phase == QStringLiteral("writer-probe")) {
        currentSession_.close();
        sourceCanAddFiles_ = false;
        sourceWriterCapabilities_ = 0;
    }
    if (activeLocalLoop_ && !activeLocalPath_.isEmpty()) {
        stoppedListingPaths_.insert(activeLocalPath_);
        const QString error = QStringLiteral("Item loading stopped: %1").arg(QDir::toNativeSeparators(activeLocalPath_));
        if (activeLocalParent_) {
            activeLocalParent_->setData(0, ExpansionErrorRole, error);
            activeLocalParent_->setToolTip(0, error);
            if (folderMode_) activeLocalParent_->setData(0, DirectoryLoadedRole, false);
            if (phase == QStringLiteral("nested-open")) {
                activeLocalParent_->setData(0, PendingRole, true);
                if (!activeLocalParent_->childCount()) {
                    auto* placeholder = new QTreeWidgetItem(activeLocalParent_, QStringList(QStringLiteral("...")));
                    placeholder->setData(0, PlaceholderRole, true);
                }
            }
        } else sourceListingError_ = error;
    }
    if (activeLocalStop_) *activeLocalStop_ = true;
    if (activeLocalThread_) activeLocalThread_->requestInterruption();
    if (activeLocalTimer_) activeLocalTimer_->stop();
    if (activeLocalProgress_) activeLocalProgress_->hide();
    if (activeLocalLoop_) activeLocalLoop_->quit();
    activeLocalThread_.clear();
    activeLocalTimer_.clear();
    activeLocalProgress_.clear();
    activeLocalLoop_.clear();
    activeLocalStop_.reset();
    activeLocalPath_.clear();
    activeLocalParent_ = nullptr;
}

MainWindow::LocalTaskResult MainWindow::runLocalTask(const QString& label, QThread* worker,
        const std::function<bool(QProgressDialog&)>& publish, const QString& path, QTreeWidgetItem* parent,
        const QString& phase) {
    cancelLocalTask();
    setProperty("listingTaskCount", QVariant::fromValue<qulonglong>(property("listingTaskCount").toULongLong() + 1));
    const quint64 generation = browserGeneration_;
    QEventLoop loop;
    QTimer timer;
    QProgressDialog progress(label, QStringLiteral("Cancel"), 0, 0, this);
    const int labelWidth = qMax(160, qMin(640, (screen() ? screen()->availableGeometry().width() : width()) - 96));
    progress.setLabelText(progress.fontMetrics().elidedText(label, Qt::ElideMiddle, labelWidth));
    progress.setToolTip(label);
    progress.setObjectName(QStringLiteral("localFolderProgress"));
    progress.setProperty("listingPhase", phase);
    progress.setWindowTitle(phase == QStringLiteral("source-open") ? QStringLiteral("Opening source")
        : phase == QStringLiteral("nested-open") ? QStringLiteral("Opening nested container")
        : phase == QStringLiteral("writer-probe") ? QStringLiteral("Checking operations")
        : folderMode_ ? QStringLiteral("Loading folder") : QStringLiteral("Loading items"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(250);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    const auto stopped = std::make_shared<bool>(false);
    const QPointer<QThread> runningWorker(worker);
    bool complete = false;
    activeLocalStop_ = stopped;
    activeLocalLoop_ = &loop;
    activeLocalTimer_ = &timer;
    activeLocalProgress_ = &progress;
    activeLocalThread_ = worker;
    activeLocalPath_ = path;
    activeLocalParent_ = parent;
    const auto cleanup = qScopeGuard([&] {
        progress.hide();
        if (activeLocalLoop_ == &loop) {
            activeLocalLoop_.clear();
            activeLocalTimer_.clear();
            activeLocalProgress_.clear();
            activeLocalThread_.clear();
            activeLocalStop_.reset();
            activeLocalPath_.clear();
            activeLocalParent_ = nullptr;
        }
        if (!activeLocalLoop_ && pendingIconRefresh_) {
            pendingIconRefresh_ = false;
            QTimer::singleShot(0, this, [this] { refreshConfiguredIcons(); });
        }
    });
    connect(&progress, &QProgressDialog::canceled, &loop, [&] {
        *stopped = true;
        timer.stop();
        if (runningWorker) runningWorker->requestInterruption();
        loop.quit();
    });
    connect(&timer, &QTimer::timeout, &loop, [&] {
        if (generation != browserGeneration_ || *stopped) { loop.quit(); return; }
        const bool more = publish(progress);
        if (generation != browserGeneration_ || *stopped) { loop.quit(); return; }
        if (!more) { complete = true; timer.stop(); loop.quit(); }
    });
    if (worker) {
        localThreads_.erase(std::remove_if(localThreads_.begin(), localThreads_.end(),
            [](const QPointer<QThread>& thread) { return thread.isNull(); }), localThreads_.end());
        localThreads_.append(worker);
        connect(worker, &QThread::finished, &loop, [&] {
            if (generation == browserGeneration_ && !*stopped) timer.start(0);
            else loop.quit();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start(QThread::NormalPriority);
    } else timer.start(0);
    updateStatusSummary();
    loop.exec();
    if (generation != browserGeneration_) return LocalTaskResult::Obsolete;
    return complete ? LocalTaskResult::Complete : LocalTaskResult::Stopped;
}

bool MainWindow::populateLocalDirectory(const QString& path, QTreeWidgetItem* parent) {
    const quint64 generation = browserGeneration_;
    QStringList ancestors{currentDirectory_};
    for (auto* ancestor = parent; ancestor; ancestor = ancestor->parent())
        ancestors.append(ancestor->data(0, LocalPathRole).toString());
    auto prepared = std::make_shared<pearegui::PreparedLocalDirectory>();
    auto* worker = new pearegui::LocalDirectoryWorker(path, ancestors, prepared, this);
    int index = 0;
    const bool details = currentDetailsLocation_ == parent;
    if (details) {
        if (detailsIconTimer_) detailsIconTimer_->stop();
        const QSignalBlocker blocker(detailsView_);
        detailsView_->clear();
        detailsView_->setSortingEnabled(false);
        nativeDetailsPath_.clear();
    }
    const auto result = runLocalTask(QStringLiteral("Reading %1").arg(QDir::toNativeSeparators(path)), worker,
        [&](QProgressDialog& progress) {
            QList<QTreeWidgetItem*> items;
            QList<QTreeWidgetItem*> rows;
            QElapsedTimer slice;
            slice.start();
            int batch = 0;
            while (index < prepared->entries.size() && batch < 128 && slice.elapsed() < 8) {
                const auto& entry = prepared->entries.at(index++);
                auto* item = new QTreeWidgetItem(QStringList(entry.name));
                item->setData(0, LocalPathRole, entry.path);
                item->setData(0, NameRole, entry.name);
                item->setData(0, SizeRole, QVariant::fromValue<qulonglong>(entry.size));
                item->setData(0, DisplayTypeRole, entry.description);
                item->setData(0, TypeRole, entry.container ? QStringLiteral("LOCAL_CONTAINER") : entry.link
                    ? (entry.directory ? QStringLiteral("LOCAL_DIRECTORY_LINK") : QStringLiteral("LOCAL_FILE_LINK"))
                    : (entry.directory ? QStringLiteral("LOCAL_DIRECTORY") : QStringLiteral("LOCAL_FILE")));
                item->setData(0, DirectoryLoadedRole, false);
                item->setIcon(0, entry.directory && !entry.container ? settingsIcons_.folderCloseIcon() : settingsIcons_.iconForFileName(entry.name));
                if (!entry.directory && hasEmbeddedExecutableIcon(entry.name)) {
                    item->setData(0, EmbeddedIconQueuedRole, true);
                    pendingEmbeddedIconItems_.push_back(item);
                }
                if (entry.directory && !entry.container && !entry.cycle) {
                    item->setData(0, PendingRole, true);
                    auto* placeholder = new QTreeWidgetItem(item, QStringList(QStringLiteral("...")));
                    placeholder->setData(0, PlaceholderRole, true);
                }
                if (details) rows.append(makeDetailsRow(item));
                items.append(item);
                ++batch;
            }
            {
                const QSignalBlocker treeBlocker(treeView_);
                const QSignalBlocker detailsBlocker(detailsView_);
                if (parent) parent->addChildren(items);
                else treeView_->addTopLevelItems(items);
                if (generation != browserGeneration_) { qDeleteAll(rows); return false; }
                if (details) detailsView_->addTopLevelItems(rows);
            }
            progress.setRange(0, qMax(1, prepared->entries.size()));
            progress.setValue(index);
            return index < prepared->entries.size();
        }, path, parent);
    if (result == LocalTaskResult::Obsolete) return false;
    const bool stopped = result == LocalTaskResult::Stopped;
    const QString error = stopped ? QStringLiteral("Folder loading stopped: %1").arg(QDir::toNativeSeparators(path)) : prepared->error;
    if (stopped) stoppedListingPaths_.insert(path);
    else stoppedListingPaths_.remove(path);
    if (parent) {
        parent->setData(0, ExpansionErrorRole, error.isEmpty() ? QVariant() : QVariant(error));
        parent->setToolTip(0, error);
        parent->setData(0, DirectoryLoadedRole, error.isEmpty());
        parent->setData(0, PendingRole, !error.isEmpty() && index == 0);
        if (parent->data(0, PendingRole).toBool()) {
            auto* placeholder = new QTreeWidgetItem(parent, QStringList(QStringLiteral("...")));
            placeholder->setData(0, PlaceholderRole, true);
        }
    } else sourceListingError_ = error;
    if (details) {
        detailsView_->setSortingEnabled(true);
        nativeDetailsPath_ = path;
        nativeDetailsGeneration_ = generation;
    }
    if (!stopped && error.isEmpty()) scheduleTreeIconLoading();
    updateStatusSummary();
    return true;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            if (!url.isLocalFile()) continue;
            event->setDropAction(Qt::CopyAction);
            event->accept();
            return;
        }
    }
    event->ignore();
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList sources;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (!url.isLocalFile()) continue;
        const QString path = url.toLocalFile();
        if (QFileInfo(path).isFile() || (!folderMode_ && QFileInfo(path).isDir())) sources.push_back(path);
    }
    if (sources.isEmpty()) {
        event->ignore();
        return;
    }

    event->setDropAction(Qt::CopyAction);
    event->accept();
    if (folderMode_) {
        const QPoint globalPosition = mapToGlobal(event->pos());
        QTreeWidgetItem* targetItem = nullptr;
        if (detailsMode_) {
            const QPoint detailsPosition = detailsView_->viewport()->mapFromGlobal(globalPosition);
            if (detailsView_->viewport()->rect().contains(detailsPosition))
                targetItem = detailsSourceItem(detailsView_->itemAt(detailsPosition));
        }
        if (!targetItem && treeView_->isVisible()) {
            const QPoint treePosition = treeView_->viewport()->mapFromGlobal(globalPosition);
            if (treeView_->viewport()->rect().contains(treePosition))
                targetItem = treeView_->itemAt(treePosition);
        }
        if (!targetItem) {
            targetItem = detailsMode_ ? currentDetailsLocation_ : treeView_->currentItem();
        }

        const QString destination = localMutationDirectory(targetItem);
        QStringList failures;
        int copied = 0;
        for (const QString& source : sources) {
            const QString target = QDir(destination).filePath(QFileInfo(source).fileName());
            if (QFileInfo::exists(target) || QFileInfo(target).isSymLink() ||
                !QFile::copy(source, target)) {
                failures.push_back(QFileInfo(source).fileName());
            } else {
                ++copied;
            }
        }

        QTreeWidgetItem* refreshItem = targetItem && localDirectory(targetItem)
            ? targetItem : (targetItem ? targetItem->parent() : nullptr);
        refreshLocalDirectory(refreshItem);
        if (!failures.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Copy files"),
                QStringLiteral("Could not copy: %1").arg(failures.join(QStringLiteral(", "))));
        } else {
            messageLabel_->setText(QStringLiteral("Copied %1 file(s) to %2")
                .arg(copied).arg(destination));
        }
        return;
    }

    const QPoint globalPosition = mapToGlobal(event->pos());
    QTreeWidgetItem* targetItem = nullptr;
    if (detailsMode_) {
        const QPoint detailsPosition = detailsView_->viewport()->mapFromGlobal(globalPosition);
        if (detailsView_->viewport()->rect().contains(detailsPosition))
            targetItem = detailsSourceItem(detailsView_->itemAt(detailsPosition));
    }
    if (!targetItem && treeView_->isVisible()) {
        const QPoint treePosition = treeView_->viewport()->mapFromGlobal(globalPosition);
        if (treeView_->viewport()->rect().contains(treePosition))
            targetItem = treeView_->itemAt(treePosition);
    }
    if (!targetItem) targetItem = treeView_->currentItem();
    if (sourceCanAddFiles_ && !writerDestinationAvailable(targetItem)) {
        showWriterError(QStringLiteral("Add files"), QStringLiteral("Navigate to a writable folder in the source archive."));
        return;
    }
    const QString destination = writerDestinationPath(targetItem);
    if (sourceCanAddFiles_) {
        addFilesToContainer(sources, destination, targetItem);
    } else {
        openFilePath(sources.first());
    }
}

bool MainWindow::showImageFile(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!reader.canRead()) return false;
    const QImage image = reader.read();
    if (image.isNull()) return false;
    clearContent();
    currentPreview_ = {};
    currentPreview_.images.push_back(image);
    auto* layout = qobject_cast<QVBoxLayout*>(contentWidget_->layout());
    layout->setAlignment(Qt::Alignment());
    layout->addWidget(new ImagePreviewWidget(image, contentWidget_), 1);
    contentWidget_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    contentArea_->setWidgetResizable(true);
    contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    messageLabel_->setText(QStringLiteral("Image preview / %1").arg(QFileInfo(path).fileName()));
    setWindowTitle(QStringLiteral("Image preview: %1").arg(QFileInfo(path).fileName()));
    resourceMenu_->setEnabled(false);
    exportOriginalAction_->setEnabled(false);
    exportConvertedAction_->setEnabled(false);
    exportAllAction_->setEnabled(false);
    directImageMode_ = !folderMode_;
    updatePaneVisibility();
    return true;
}

void MainWindow::showLocalFileMetadata(const QString& path) {
    clearContent();
    currentPreview_ = {};
    const QFileInfo info(path);
    auto* layout = qobject_cast<QVBoxLayout*>(contentWidget_->layout());
    QString text = QStringLiteral("Type: %1<br>Size: %2 bytes<br>Modified: %3")
        .arg(pearegui::fileDisplayType(info.fileName()).toHtmlEscaped(), QString::number(info.size()),
             QLocale().toString(info.lastModified(), QLocale::ShortFormat));
    if (info.isSymLink()) text += QStringLiteral("<br>Target: %1").arg(info.symLinkTarget().toHtmlEscaped());
    auto* details = new QLabel(text, contentWidget_);
    details->setObjectName(QStringLiteral("resourceSelectionDetails"));
    details->setProperty("previewDeferred", true);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    layout->addWidget(details);
    const bool canPreview = info.isFile() && info.size() >= 0 && quint64(info.size()) <= kMaxDecodePreviewBytes;
    previewResourceAction_->setEnabled(canPreview);
    messageLabel_->setText(QStringLiteral("File / %1").arg(info.fileName()));
    resourceMenu_->setEnabled(canPreview);
    exportOriginalAction_->setEnabled(false);
    exportConvertedAction_->setEnabled(false);
}

void MainWindow::showModuleSummary(const QString& filePath,
                                   const QString& initialPassword,
                                   const QByteArray& initialPrivateKey,
                                   const QString& initialKeyPassphrase) {
    const quint64 generation = browserGeneration_;
    QElapsedTimer phase;
    phase.start();
    folderMode_ = false;
    sourceCanAddFiles_ = false;
    sourceWriterCapabilities_ = 0;
    directImageMode_ = false;
    testArchiveAction_->setEnabled(false);
    addFilesAction_->setEnabled(false);
    directResourcePayloads_.clear();
    directResourceType_.clear();
    newFolderAction_->setEnabled(false);
    newFileAction_->setEnabled(false);
    newSymbolicLinkAction_->setEnabled(false);
    newJunctionAction_->setEnabled(false);
    renameAction_->setEnabled(false);
    deleteAction_->setEnabled(false);
    replaceAction_->setEnabled(false);
    sourceListingError_.clear();
    QString error;
    const QFileInfo fi(filePath);
    sourceSizeAtOpen_ = fi.size();
    sourceModifiedAtOpen_ = fi.lastModified();
    const QString sourceName = fi.fileName().isEmpty() ? filePath : fi.fileName();
    // Reset all previous state (tree + any nested child sessions) before the new
    // file is opened, so nothing from a prior document can survive.
    currentDetailsLocation_ = nullptr;
    previousLocations_.clear();
    nextLocations_.clear();
    if (detailsIconTimer_) detailsIconTimer_->stop();
    if (treeIconTimer_) treeIconTimer_->stop();
    pendingEmbeddedIconItems_.clear();
    treeIconIndex_ = 0;
    {
        QSignalBlocker treeSignals(treeView_);
        QSignalBlocker detailsSignals(detailsView_);
        detailsView_->clear();
        treeView_->clear();
    }
    childSessions_.clear();
    currentPreview_ = {};
    clearContent();
    messageLabel_->clear();
    resourceMenu_->setEnabled(false);
    exportOriginalAction_->setEnabled(false);
    exportConvertedAction_->setEnabled(false);
    exportAllAction_->setEnabled(false);

    OpenCredentials credentials;
    credentials.password = initialPassword;
    credentials.tibxPrivateKey = initialPrivateKey;
    credentials.tibxKeyPassphrase = initialKeyPassphrase;
    currentSession_.close();
    extractToolbarAction_->setEnabled(false);
    auto openingStopped = [&] {
        currentSession_.close();
        sourceCanAddFiles_ = false;
        sourceWriterCapabilities_ = 0;
        stoppedListingPaths_.insert(listingLocation(nullptr));
        sourceListingError_ = QStringLiteral("Opening stopped: %1").arg(QDir::toNativeSeparators(filePath));
        showListingError(sourceListingError_);
        updateStatusSummary();
    };
    for (;;) {
        struct OpenResult { pearegui::Session session; QString error; };
        const auto opened = std::make_shared<OpenResult>();
        const auto barrier = offscreenSourceTaskBarrier_;
        auto* worker = QThread::create([opened, filePath, credentials, barrier] {
            try {
                opened->session.openFile(filePath, &opened->error, credentials.password,
                    credentials.tibxPrivateKey, credentials.tibxKeyPassphrase);
            } catch (const std::exception& exception) {
                opened->error = QString::fromLocal8Bit(exception.what());
            } catch (...) {
                opened->error = QStringLiteral("Unexpected source opening failure.");
            }
            if (barrier) barrier(QStringLiteral("source-open"));
        });
        const auto result = runLocalTask(QStringLiteral("Opening %1").arg(QDir::toNativeSeparators(filePath)), worker,
            [&](QProgressDialog&) {
                currentSession_.swap(opened->session);
                error = opened->error;
                return false;
            }, listingLocation(nullptr), nullptr, QStringLiteral("source-open"));
        if (result == LocalTaskResult::Obsolete) return;
        if (result == LocalTaskResult::Stopped) { openingStopped(); return; }
        if (currentSession_.isOpen()) break;
        const peare_status status = currentSession_.lastStatus();
        if (status == PEARE_STATUS_PRIVATE_KEY_KDF_LIMIT_EXCEEDED) {
            showCredentialWarning(this, QStringLiteral("Private key"),
                                  QStringLiteral("The private key derivation work limit was exceeded."));
            if (generation != browserGeneration_) return;
            currentSession_.close();
            setWindowTitle(QStringLiteral("Peare"));
            return;
        }
        if (!isCredentialStatus(status)) break;
        const bool accepted = promptCredentials(this, sourceName, status, &credentials);
        if (generation != browserGeneration_) return;
        if (!accepted) {
            currentSession_.close();
            setWindowTitle(QStringLiteral("Peare"));
            return;
        }
    }

    if (!currentSession_.isOpen() && fi.size() > 0 &&
        quint64(fi.size()) <= kMaxDecodePreviewBytes) {
        QFile directFile(filePath);
        if (directFile.open(QIODevice::ReadOnly)) {
            const QByteArray payload = directFile.readAll();
            pearegui::ResourceContext context;
            context.sourceName = sourceName;
            context.dataSize = quint64(payload.size());
            pearegui::Resource candidate(payload, context);
            const QVector<QByteArray> faces = pearegui::fontCollectionFaces(candidate);
            if (faces.size() > 1) {
                currentSession_.close();
                directResourcePayloads_ = faces;
                directResourceType_ = QStringLiteral("RT_FONT");
                auto* collection = new QTreeWidgetItem(treeView_);
                collection->setText(0, sourceName);
                collection->setData(0, DirectCollectionRole, true);
                for (int i = 0; i < faces.size(); ++i) {
                    auto* face = new QTreeWidgetItem(collection);
                    face->setText(0, QStringLiteral("Face %1").arg(i + 1));
                    face->setData(0, TypeRole, QStringLiteral("RT_FONT"));
                    face->setData(0, NameRole, QStringLiteral("Face %1").arg(i + 1));
                    face->setData(0, DirectResourceRole, true);
                    face->setData(0, DirectPayloadIndexRole, i);
                }
                collection->setExpanded(true);
                treeView_->setCurrentItem(collection->child(0));
                setWindowTitle(QStringLiteral("Decoded content: ") + sourceName);
                messageLabel_->setText(QStringLiteral("%1 font faces").arg(faces.size()));
                resourceMenu_->setEnabled(false);
                exportOriginalAction_->setEnabled(false);
                exportConvertedAction_->setEnabled(false);
                exportAllAction_->setEnabled(false);
                addFilesAction_->setEnabled(false);
                return;
            }
            quint64 glyphCount = 0;
            const bool isFont =
                pearegui::getUnsigned(candidate, PEARE_INFO_FONT_GLYPH_COUNT, &glyphCount,
                                      QStringLiteral("RT_FONT")) && glyphCount > 0;
            if (isFont)
                context.type = QStringLiteral("RT_FONT");
            const pearegui::Preview directPreview = pearegui::decode(
                pearegui::Resource(payload, context));
            if (isFont || !directPreview.images.isEmpty() || !directPreview.text.isEmpty()) {
                currentSession_.close();
                directImageMode_ = !isFont && !directPreview.images.isEmpty();
                directResourcePayloads_ = {payload};
                directResourceType_ = isFont ? QStringLiteral("RT_FONT") : QString();
                auto* item = new QTreeWidgetItem(treeView_);
                item->setText(0, sourceName);
                item->setData(0, TypeRole, directResourceType_.isEmpty()
                    ? QStringLiteral("DECODED_RESOURCE") : directResourceType_);
                item->setData(0, NameRole, sourceName);
                item->setData(0, SizeRole, QVariant::fromValue<qulonglong>(quint64(payload.size())));
                item->setIcon(0, settingsIcons_.iconForFileName(sourceName));
                item->setData(0, DirectResourceRole, true);
                treeView_->setCurrentItem(item);
                setWindowTitle(QStringLiteral("Decoded content: ") + sourceName);
                messageLabel_->setText(directImageMode_ ? QStringLiteral("Image preview / ") + sourceName
                                                       : QStringLiteral("1 resource found"));
                resourceMenu_->setEnabled(exportConvertedAction_->isEnabled());
                exportOriginalAction_->setEnabled(false);
                exportAllAction_->setEnabled(false);
                addFilesAction_->setEnabled(false);
                if (directImageMode_) {
                    updatePaneVisibility();
                    return;
                }
                auto* summary = new QLabel(
                    QStringLiteral("<b>Decoded content</b><br><br>File: %1<br>Size: %2 bytes")
                        .arg(fi.absoluteFilePath().toHtmlEscaped(), QString::number(fi.size())),
                    contentWidget_);
                summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
                qobject_cast<QVBoxLayout*>(contentWidget_->layout())->addWidget(summary);
                return;
            }
        }
    }

    if (!currentSession_.isOpen()) {
        if (showImageFile(filePath)) return;
        setWindowTitle(QStringLiteral("Peare"));
        sourceListingError_ = QStringLiteral("Cannot open file: %1\n%2").arg(sourceName, error);
        showListingError(sourceListingError_);
        updateStatusSummary();
        return;
    }

    const peare_container_format format = currentSession_.containerFormat();
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("source-open"), phase.elapsed(), 0);
    phase.restart();
    const QByteArray filePathUtf8 = filePath.toUtf8();
    const bool writerCheckApplicable = writerProbeApplicable(format);
    peare_writer_update_capabilities writerCapabilities = 0;
    bool canAddFiles = false;
    if (writerCheckApplicable) {
        struct WriterProbe { bool canAdd = false; peare_writer_update_capabilities capabilities = 0; QString error; };
        const auto probe = std::make_shared<WriterProbe>();
        const auto barrier = offscreenSourceTaskBarrier_;
        auto* worker = QThread::create([probe, filePathUtf8, barrier] {
            try {
                probe->canAdd = peare_writer_can_add_files(filePathUtf8.constData()) != 0;
                peare_writer_get_update_capabilities(filePathUtf8.constData(), 0, &probe->capabilities);
            } catch (...) {
                probe->error = QStringLiteral("Unexpected Writer capability failure.");
            }
            if (barrier) barrier(QStringLiteral("writer-probe"));
        });
        const auto result = runLocalTask(QStringLiteral("Checking operations for %1").arg(sourceName), worker,
            [&](QProgressDialog&) {
                canAddFiles = probe->canAdd;
                writerCapabilities = probe->capabilities;
                return false;
            }, listingLocation(nullptr), nullptr, QStringLiteral("writer-probe"));
        if (result == LocalTaskResult::Obsolete) return;
        if (result == LocalTaskResult::Stopped) { openingStopped(); return; }
        if (!probe->error.isEmpty()) {
            sourceListingError_ = probe->error;
            showListingError(sourceListingError_);
            updateStatusSummary();
            return;
        }
    }
    sourceCanAddFiles_ = canAddFiles;
    sourceWriterCapabilities_ = writerCapabilities;
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("writer-probe"), phase.elapsed(), 0);
    phase.restart();
    const BrowserListing listing = populateFromSession(&currentSession_, nullptr);
    if (generation != browserGeneration_) return;
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("source-tree"), phase.elapsed(), int(qMin(listing.resources, size_t(std::numeric_limits<int>::max()))));
    phase.restart();
    const size_t totalResources = listing.resources;

    // Keep directory and grouping icons separate from file-backed containers.
    std::function<void(QTreeWidgetItem*)> normalizeExpandableIcons = [&](QTreeWidgetItem* item) {
        if (!item) return;
        if (itemIsDirectoryLike(item))
            item->setIcon(0, settingsIcons_.folderCloseIcon());
        for (int i = 0; i < item->childCount(); ++i) normalizeExpandableIcons(item->child(i));
    };
    for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
        normalizeExpandableIcons(treeView_->topLevelItem(i));
    if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("tree-icons"), phase.elapsed(), 0);
    scheduleTreeIconLoading();
    if (detailsMode_ && !restoringBrowserSource_ && !listing.stopped)
        navigateDetailsTo(nullptr, false);
    else
        updateNavigationUi();
    if (generation != browserGeneration_) return;

    const QString formatName = pearegui::containerName(format);
    const QString description = currentSession_.description();
    setWindowTitle(formatName + QStringLiteral(" file open: ") + sourceName);
    auto* layout = qobject_cast<QVBoxLayout*>(contentWidget_->layout());
    auto* summary = new QLabel(contentWidget_);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    summary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    QString summaryHtml =
        QStringLiteral("<b>%1</b><br><br>File: %2<br>Size: %3 bytes")
            .arg(formatName.toHtmlEscaped(), fi.absoluteFilePath().toHtmlEscaped(),
                 QString::number(fi.size()));
    if (!description.isEmpty())
        summaryHtml += QStringLiteral("<br>Description: %1").arg(description.toHtmlEscaped());
    summaryHtml +=
        QStringLiteral("<br>Resource groups: %1<br>Resource entries: %2")
            .arg(QString::number(listing.groups), QString::number(totalResources));
    if (listing.failures || listing.stopped || !sourceListingError_.isEmpty())
        summaryHtml += QStringLiteral("<br><br><b>Incomplete listing</b><br>%1")
            .arg(sourceListingError_.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    summary->setText(summaryHtml);
    layout->addWidget(summary);
    messageLabel_->setText(listing.failures ? sourceListingError_.section(QLatin1Char('\n'), 0, 0) : totalResources == 0
                               ? QStringLiteral("No resources found")
                               : QStringLiteral("%1 resources found").arg(totalResources));
    addFilesAction_->setEnabled(canAddFiles);
    testArchiveAction_->setEnabled(totalResources > 0);
    resourceMenu_->setEnabled(totalResources > 0 || canAddFiles);
    exportOriginalAction_->setEnabled(false);
    exportConvertedAction_->setEnabled(false);
    exportAllAction_->setEnabled(totalResources > 0);
    newFolderAction_->setEnabled((writerCapabilities & PEARE_WRITER_CAP_CREATE_DIRECTORY) != 0);
    newFileAction_->setEnabled((writerCapabilities & PEARE_WRITER_CAP_CREATE_EMPTY_FILE) != 0);
    newSymbolicLinkAction_->setEnabled(false);
    newJunctionAction_->setEnabled(false);
    renameAction_->setEnabled(false);
    deleteAction_->setEnabled(false);
    replaceAction_->setEnabled(false);

    QTreeWidgetItem* onlyResource = nullptr;
    if (totalResources == 1 && !listing.failures && !listing.stopped && !metadataSelection_) {
        QVector<QTreeWidgetItem*> pending;
        for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
            pending.push_back(treeView_->topLevelItem(i));
        while (!pending.isEmpty()) {
            QTreeWidgetItem* item = pending.takeLast();
            if (item->data(0, TypeRole).isValid() && item->childCount() == 0) {
                if (onlyResource) {
                    onlyResource = nullptr;
                    break;
                }
                onlyResource = item;
            }
            for (int i = 0; i < item->childCount(); ++i)
                pending.push_back(item->child(i));
        }
    }
    if (onlyResource && !isFileEntryType(onlyResource->data(0, TypeRole).toString()) &&
        !isDirectoryEntryType(onlyResource->data(0, TypeRole).toString()) &&
        onlyResource->data(0, SizeRole).toULongLong() <= kMaxDecodePreviewBytes) {
        pearegui::Session* owner = sessionOf(onlyResource);
        pearegui::Resource resource = owner->openResource(
            onlyResource->data(0, FolderIndexRole).toULongLong(),
            onlyResource->data(0, ResourceIndexRole).toULongLong());
        quint64 glyphCount = 0;
        const QString resourceType = onlyResource->data(0, TypeRole).toString();
        const bool isFont = pearegui::getUnsigned(resource, PEARE_INFO_FONT_GLYPH_COUNT,
                                                  &glyphCount, resourceType) ||
                            pearegui::getUnsigned(resource, PEARE_INFO_FONT_GLYPH_COUNT,
                                                  &glyphCount, {});
        if (isFont && glyphCount > 0) {
            for (QTreeWidgetItem* parent = onlyResource->parent(); parent;
                 parent = parent->parent())
                parent->setExpanded(true);
            treeView_->setCurrentItem(onlyResource);
            onlyResource->setSelected(true);
        }
    }
    if (!sourceListingError_.isEmpty()) showListingError(sourceListingError_);
    updateStatusSummary();
}

static QImage cropVisibleGlyph(const QImage& source, bool* hasInk = nullptr) {
    if (hasInk) *hasInk = false;
    if (source.isNull()) return {};
    int left = source.width(), top = source.height(), right = -1, bottom = -1;
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x) {
            if (qAlpha(source.pixel(x, y)) == 0) continue;
            left = qMin(left, x);
            top = qMin(top, y);
            right = qMax(right, x);
            bottom = qMax(bottom, y);
        }
    if (hasInk) *hasInk = right >= left && bottom >= top;
    return right >= left && bottom >= top
               ? source.copy(left, top, right - left + 1, bottom - top + 1)
               : source;
}

QImage MainWindow::buildFontGlyphMap(const pearegui::Resource& resource,
                                     const QString& resourceType,
                                     const QVector<quint32>& mapValues,
                                     bool usesGlyphIndexes, int pageIndex, int* cellCount,
                                     int* renderedGlyphCount, int* inkedGlyphCount,
                                     int* columnCount,
                                     int* imageWidth, int* imageHeight,
                                     int* viewportWidthOut, int* viewportHeightOut) const {
    if (cellCount) *cellCount = 0;
    if (renderedGlyphCount) *renderedGlyphCount = 0;
    if (inkedGlyphCount) *inkedGlyphCount = 0;
    if (columnCount) *columnCount = 0;
    if (imageWidth) *imageWidth = 0;
    if (imageHeight) *imageHeight = 0;
    if (viewportWidthOut) *viewportWidthOut = 0;
    if (viewportHeightOut) *viewportHeightOut = 0;
    if (pageIndex < 0 || mapValues.isEmpty()) return {};
    const int offset = pageIndex * kFontGlyphMapPageSize;
    if (offset < 0 || offset >= mapValues.size()) return {};
    const QVector<quint32> pageValues = mapValues.mid(
        offset, qMin(kFontGlyphMapPageSize, mapValues.size() - offset));
    if (cellCount) *cellCount = pageValues.size();
    const int scale = mapValues.size() <= 32 ? 2 : 1;
    QVector<QImage> glyphs;
    glyphs.reserve(pageValues.size());
    QVector<QImage> renderedGlyphs;
    if (usesGlyphIndexes) {
        renderedGlyphs = pearegui::renderFontGlyphs(
            resource, pageValues, scale, 0, 0x000000FFu, 0xFFFFFF00u, resourceType);
        if (renderedGlyphs.size() != pageValues.size()) {
            renderedGlyphs.clear();
            renderedGlyphs.reserve(pageValues.size());
            for (quint32 index : pageValues) {
                QImage image = pearegui::renderFontGlyph(
                    resource, index, scale, 0, 0x000000FFu, 0xFFFFFF00u, resourceType);
                if (image.isNull()) {
                    image = QImage(1, 1, QImage::Format_ARGB32);
                    image.fill(0xFFFFFF00u);
                }
                renderedGlyphs.push_back(std::move(image));
            }
        }
    }
    // Size the glyph-map cells from the actual painted glyph bounds.  Vector
    // font pixelHeight is an em/metric value and can be several times larger
    // than the visible outline, so it must not define the cell canvas.
    int imageAreaWidth = 1;
    int imageAreaHeight = 1;
    int successfulRenders = 0;
    int inkedGlyphs = 0;
    for (int i = 0; i < pageValues.size(); ++i) {
        const quint32 value = pageValues.at(i);
        QImage glyph = usesGlyphIndexes ? renderedGlyphs.at(i)
            : pearegui::renderFont(resource, QString::fromUcs4(&value, 1), scale, 0,
                                   0x000000FFu, 0xFFFFFF00u, resourceType);
        bool hasInk = false;
        const QImage visibleGlyph = cropVisibleGlyph(glyph, &hasInk);
        if (usesGlyphIndexes) glyph = visibleGlyph;
        if (!glyph.isNull()) {
            ++successfulRenders;
            if (hasInk) ++inkedGlyphs;
        }
        glyphs.push_back(glyph);
        if (!glyph.isNull()) {
            imageAreaWidth = qMin(96, qMax(imageAreaWidth, glyph.width()));
            imageAreaHeight = qMin(96, qMax(imageAreaHeight, glyph.height()));
        }
    }
    if (renderedGlyphCount) *renderedGlyphCount = successfulRenders;
    if (inkedGlyphCount) *inkedGlyphCount = inkedGlyphs;
    if (successfulRenders == 0) {
        if (cellCount) *cellCount = 0;
        return {};
    }
    imageAreaWidth = qMax(4, imageAreaWidth);
    imageAreaHeight = qMax(4, imageAreaHeight);
    QFont codeFont(QStringLiteral("Monospace"), 7);
    codeFont.setStyleHint(QFont::TypeWriter);
    const QFontMetrics codeMetrics(codeFont);
    const auto glyphLabel = [usesGlyphIndexes](quint32 code) {
        return usesGlyphIndexes
            ? QStringLiteral("GID %1").arg(code, 4, 16, QLatin1Char('0')).toUpper()
            : QString::number(code, 16).toUpper().rightJustified(code <= 0xFF ? 2 : 4, QLatin1Char('0'));
    };
    int labelWidth = 0;
    for (quint32 code : pageValues) labelWidth = qMax(labelWidth, codeMetrics.horizontalAdvance(glyphLabel(code)));
    const int cellWidth = qMax(imageAreaWidth + 12, labelWidth + 8);
    const int cellHeight = imageAreaHeight + 18;
    const QScrollArea* glyphArea = contentArea_;
    QWidget* ancestor = fontGlyphMapImageLabel_ ? fontGlyphMapImageLabel_->parentWidget() : nullptr;
    while (ancestor && !qobject_cast<QScrollArea*>(ancestor)) ancestor = ancestor->parentWidget();
    if (ancestor) glyphArea = qobject_cast<QScrollArea*>(ancestor);
    const int viewportWidth = glyphArea ? glyphArea->viewport()->width() : 0;
    const int viewportHeight = glyphArea ? glyphArea->viewport()->height() : 0;
    if (viewportWidthOut) *viewportWidthOut = viewportWidth;
    if (viewportHeightOut) *viewportHeightOut = viewportHeight;
    // Keep the grid within the viewport width so every glyph column remains visible.
    const QMargins margins = glyphArea && glyphArea->widget() && glyphArea->widget()->layout()
        ? glyphArea->widget()->layout()->contentsMargins() : QMargins();
    const int scrollbarWidth = glyphArea ? glyphArea->verticalScrollBar()->sizeHint().width() : 0;
    const int availableWidth = qMax(1, viewportWidth - margins.left() - margins.right() - scrollbarWidth - 1);
    const int columns = qBound(1, viewportWidth > 0 ? availableWidth / cellWidth : 1, 64);
    if (columnCount) *columnCount = columns;
    const int rows = (glyphs.size() + columns - 1) / columns;
    QImage result(columns * cellWidth + 1, rows * cellHeight + 1, QImage::Format_ARGB32);
    if (imageWidth) *imageWidth = result.width();
    if (imageHeight) *imageHeight = result.height();
    result.fill(Qt::white);
    QPainter painter(&result);
    for (int i = 0; i < glyphs.size(); ++i) {
        const int x = (i % columns) * cellWidth, y = (i / columns) * cellHeight;
        painter.setPen(QColor(Qt::lightGray));
        painter.drawRect(x, y, cellWidth, cellHeight);
        QImage glyph = glyphs.at(i);
        if (!glyph.isNull()) {
            if (glyph.width() > imageAreaWidth || glyph.height() > imageAreaHeight)
                glyph = glyph.scaled(imageAreaWidth, imageAreaHeight, Qt::KeepAspectRatio,
                                     Qt::FastTransformation);
            painter.drawImage(x + 6 + qMax(0, (imageAreaWidth - glyph.width()) / 2),
                              y + 2 + qMax(0, (imageAreaHeight - glyph.height()) / 2), glyph);
        }
        painter.setFont(codeFont);
        painter.setPen(QColor(Qt::darkGray));
        const QString label = glyphLabel(pageValues.at(i));
        painter.drawText(x + 2, y + imageAreaHeight + 3, cellWidth - 4, 14,
                         Qt::AlignLeft | Qt::AlignVCenter, label);
    }
    return result;
}

void MainWindow::showFontGlyphMapPage() {
    if (!fontGlyphMapImageLabel_ || fontGlyphMapValues_.isEmpty()) return;
    pearegui::Resource resource(fontGlyphMapPayload_, fontGlyphMapContext_);
    int cellCount = 0;
    int renderedCount = 0;
    const QImage map = buildFontGlyphMap(resource, fontGlyphMapResourceType_,
                                         fontGlyphMapValues_, fontGlyphMapUsesGlyphIndexes_,
                                         fontGlyphMapPage_, &cellCount, &renderedCount);
    if (map.isNull()) return;
    fontGlyphMapImageLabel_->setPixmap(QPixmap::fromImage(map));
    fontGlyphMapImageLabel_->setFixedSize(map.size());
    fontGlyphMapImageLabel_->setProperty("previewGridCellCount", cellCount);
    fontGlyphMapImageLabel_->setProperty("previewGridRenderedCount", renderedCount);
    const int pageCount = (fontGlyphMapValues_.size() + kFontGlyphMapPageSize - 1) /
                          kFontGlyphMapPageSize;
    const int firstItem = fontGlyphMapPage_ * kFontGlyphMapPageSize + 1;
    const int lastItem = qMin(fontGlyphMapValues_.size(),
                              (fontGlyphMapPage_ + 1) * kFontGlyphMapPageSize);
    fontGlyphMapLabel_->setText(
        QStringLiteral("Glyph map (%1 items; page %2 of %3, %4-%5)")
            .arg(fontGlyphMapValues_.size()).arg(fontGlyphMapPage_ + 1)
            .arg(pageCount).arg(firstItem).arg(lastItem));
    fontGlyphMapLabel_->setProperty("previewGridExpectedItems", fontGlyphMapValues_.size());
    fontGlyphMapLabel_->setProperty("previewGridCellCount", cellCount);
    fontGlyphMapLabel_->setProperty("previewGridRenderedCount", renderedCount);
    fontGlyphMapLabel_->setProperty("previewGridPageIndex", fontGlyphMapPage_);
    fontGlyphMapLabel_->setProperty("previewGridPageCount", pageCount);
    fontGlyphMapLabel_->setProperty("previewGridPageSize", kFontGlyphMapPageSize);
    fontGlyphMapPreviousButton_->setEnabled(fontGlyphMapPage_ > 0);
    fontGlyphMapNextButton_->setEnabled(fontGlyphMapPage_ + 1 < pageCount);
}

pearegui::Session* MainWindow::sessionOf(QTreeWidgetItem* item) const {
    for (; item; item = item->parent()) {
        const QVariant v = item->data(0, SessionRole);
        if (v.isValid())
            return reinterpret_cast<pearegui::Session*>(static_cast<quintptr>(v.toULongLong()));
    }
    return const_cast<pearegui::Session*>(&currentSession_);
}

QString MainWindow::BrowserListing::errorText() const {
    QString text = errors.join(QLatin1Char('\n'));
    if (stopped) text = QStringLiteral("Item loading stopped") + (text.isEmpty() ? QString() : QLatin1Char('\n') + text);
    if (failures > size_t(errors.size()))
        text += QStringLiteral("\n%1 additional listing errors").arg(qulonglong(failures - size_t(errors.size())));
    return text;
}

MainWindow::BrowserListing MainWindow::populateFromSession(pearegui::Session* session, QTreeWidgetItem* parentBase) {
    const quint64 generation = browserGeneration_;
    const QString location = listingLocation(parentBase);
    stoppedListingPaths_.remove(location);
    BrowserListing listing;
    QList<QTreeWidgetItem*> pendingRoots;
    auto createItem = [&](QTreeWidgetItem* parent, const QString& label) {
        auto* item = new QTreeWidgetItem(QStringList(label));
        if (parent == parentBase) pendingRoots.append(item);
        else parent->addChild(item);
        return item;
    };
    auto childCount = [&](QTreeWidgetItem* parent) {
        return (parent ? parent->childCount() : treeView_->topLevelItemCount()) +
            (parent == parentBase ? pendingRoots.size() : 0);
    };
    auto childAt = [&](QTreeWidgetItem* parent, int index) {
        const int attached = parent ? parent->childCount() : treeView_->topLevelItemCount();
        return index < attached ? (parent ? parent->child(index) : treeView_->topLevelItem(index))
            : pendingRoots.at(index - attached);
    };
    auto failed = [&](QTreeWidgetItem* item, const QString& path, peare_status status) {
        const QString error = QStringLiteral("%1: %2").arg(path, pearegui::statusText(status));
        ++listing.failures;
        if (listing.errors.size() < 1000) listing.errors.append(error);
        if (item && item->data(0, ExpansionErrorRole).toString().isEmpty()) {
            item->setData(0, ExpansionErrorRole, error);
            item->setToolTip(0, error);
        }
    };
    auto finish = [&] {
        const QString error = listing.errorText();
        if (parentBase) {
            parentBase->setData(0, ExpansionErrorRole, error.isEmpty() ? QVariant() : QVariant(error));
            parentBase->setToolTip(0, error);
        } else sourceListingError_ = error;
        if (!error.isEmpty()) {
            messageLabel_->setText(error.section(QLatin1Char('\n'), 0, 0));
            statusBar()->showMessage(QStringLiteral("Incomplete listing"));
        }
        updateStatusSummary();
        return listing;
    };
    auto notify = [this](const QString& stage) { if (offscreenListingStage_) offscreenListingStage_(stage); };
    const quintptr sid = reinterpret_cast<quintptr>(session);
    QHash<QString, QTreeWidgetItem*> hierarchyItems;
    auto ensurePath = [&](const QStringList& path) -> QTreeWidgetItem* {
        QTreeWidgetItem* parent = parentBase;
        QString key;
        for (const QString& segment : path) {
            if (!key.isEmpty()) key += QLatin1Char('/');
            key += segment;
            auto* existing = hierarchyItems.value(key, nullptr);
            if (!existing) {
                const int siblingCount = childCount(parent);
                for (int i = 0; i < siblingCount; ++i) {
                    QTreeWidgetItem* sibling = childAt(parent, i);
                    if (sibling->text(0) == segment &&
                        sibling->data(0, NameRole).toString() == segment &&
                        (!sibling->data(0, TypeRole).isValid() ||
                         isDirectoryEntryType(sibling->data(0, TypeRole).toString()) ||
                         sibling->data(0, TypeRole).toString() == QStringLiteral("PE_SECTION"))) {
                        existing = sibling;
                        break;
                    }
                }
                if (!existing) {
                    existing = createItem(parent, segment);
                    existing->setIcon(0, settingsIcons_.folderCloseIcon());
                    existing->setData(0, NameRole, segment);
                    existing->setData(0, SessionRole, QVariant::fromValue<qulonglong>(sid));
                }
                hierarchyItems.insert(key, existing);
            }
            parent = existing;
        }
        return parent ? parent : parentBase;
    };
    peare_status status = PEARE_STATUS_INVALID_HANDLE;
    notify(QStringLiteral("folders"));
    const size_t folders = session ? session->folderCount(&status) : 0;
    if (status != PEARE_STATUS_OK) {
        failed(parentBase, QStringLiteral("Cannot list source groups"), status);
        return finish();
    }
    listing.groups = folders;
    size_t folderIndex = 0;
    size_t nextResource = 0;
    size_t resources = 0;
    QString folderType;
    QString groupPath;
    bool groupReady = false;
    const auto result = runLocalTask(QStringLiteral("Reading %1").arg(QDir::toNativeSeparators(location)), nullptr,
        [&](QProgressDialog& progress) {
            progress.setProperty("listingPhase", QStringLiteral("tree"));
            QElapsedTimer slice;
            slice.start();
            int processed = 0;
            {
                const QSignalBlocker blocker(treeView_);
                while (folderIndex < folders && processed < 128 && slice.elapsed() < 8) {
                    if (!groupReady) {
                        notify(QStringLiteral("folder-type"));
                        folderType = session->folderType(folderIndex, &status);
                        if (status != PEARE_STATUS_OK) {
                            failed(parentBase, QStringLiteral("Cannot read group %1").arg(qulonglong(folderIndex + 1)), status);
                            ++folderIndex;
                            continue;
                        }
                        groupPath = folderType.isEmpty() ? QStringLiteral("Group %1").arg(qulonglong(folderIndex + 1))
                            : QString(folderType).replace(QChar(0x1f), QLatin1Char('/'));
                        notify(QStringLiteral("resources"));
                        resources = session->resourceCount(folderIndex, &status);
                        if (status != PEARE_STATUS_OK) {
                            failed(ensurePath(folderType.split(QChar(0x1f), Qt::SkipEmptyParts)),
                                QStringLiteral("Cannot list %1").arg(groupPath), status);
                            ++folderIndex;
                            continue;
                        }
                        groupReady = true;
                        nextResource = 0;
                    }
                    if (nextResource == resources) { ++folderIndex; groupReady = false; continue; }
                    const size_t resourceIndex = nextResource++;
                    ++processed;
                    notify(QStringLiteral("resource-open"));
                    pearegui::Resource resource = session->openResource(folderIndex, resourceIndex, &status);
                    if (status != PEARE_STATUS_OK || !resource.isValid()) {
                        failed(ensurePath(folderType.split(QChar(0x1f), Qt::SkipEmptyParts)),
                            QStringLiteral("Cannot open %1, entry %2").arg(groupPath).arg(qulonglong(resourceIndex + 1)),
                            status == PEARE_STATUS_OK ? PEARE_STATUS_INVALID_HANDLE : status);
                        continue;
                    }
                    const pearegui::ResourceContext context = resource.context(&status);
                    if (status != PEARE_STATUS_OK) {
                        failed(ensurePath(folderType.split(QChar(0x1f), Qt::SkipEmptyParts)),
                            QStringLiteral("Cannot read %1, entry %2 metadata").arg(groupPath).arg(qulonglong(resourceIndex + 1)), status);
                        continue;
                    }
                    ++listing.resources;
                    QString label = context.identifier;
                    if (context.type == QStringLiteral("PE_HEADERS"))
                        label = QStringLiteral("PE headers");
                    QStringList hierarchyPath = folderType.split(QChar(0x1f), Qt::SkipEmptyParts);
                    const bool resourceAtPathLeaf = !hierarchyPath.isEmpty() &&
                        hierarchyPath.last() == context.language &&
                        !(context.containerFormat == PEARE_CONTAINER_PE &&
                          hierarchyPath.first() == QStringLiteral(".rsrc"));
                    if (!resourceAtPathLeaf && hasVisibleLanguage(context.language))
                        label += QStringLiteral(" [%1]").arg(context.language);
                    auto* typeItem = ensurePath(hierarchyPath);
                    const bool directoryLike = isDirectoryEntryType(context.type);
                    QTreeWidgetItem* child = nullptr;
                    if (resourceAtPathLeaf && !typeItem->data(0, TypeRole).isValid())
                        child = typeItem;
                    else if (directoryLike) {
                        QTreeWidgetItem* directoryParent = typeItem ? typeItem : parentBase;
                        const int siblingCount = childCount(directoryParent);
                        for (int i = 0; i < siblingCount; ++i) {
                            QTreeWidgetItem* candidate = childAt(directoryParent, i);
                            if (!candidate->data(0, TypeRole).isValid() &&
                                candidate->data(0, NameRole).toString() == context.identifier) {
                                child = candidate;
                                break;
                            }
                        }
                        if (!child) {
                            child = createItem(directoryParent, label);
                        }
                    }
                    else if (typeItem)
                        child = createItem(typeItem, label);
                    else
                        child = createItem(nullptr, label);
                    const bool namedWithExtension = hasFileExtension(context.identifier);
                    const bool fileLike = isFileEntryType(context.type);
                    if (directoryLike || (context.isContainer && !fileLike && !namedWithExtension))
                        child->setIcon(0, settingsIcons_.folderCloseIcon());
                    else if (fileLike || namedWithExtension)
                        child->setIcon(0, settingsIcons_.iconForFileName(context.identifier));
                    else
                        child->setIcon(0, settingsIcons_.resourceIcon(context.type));
                    child->setData(0, TypeRole, context.type);
                    child->setData(0, NameRole, context.identifier);
                    child->setData(0, LanguageRole, context.language);
                    child->setData(0, OffsetRole, QVariant::fromValue<qulonglong>(context.dataOffset));
                    child->setData(0, SizeRole, QVariant::fromValue<qulonglong>(context.dataSize));
                    child->setData(0, CodePageRole, context.codepage);
                    child->setData(0, FolderIndexRole, QVariant::fromValue<qulonglong>(folderIndex));
                    child->setData(0, ResourceIndexRole, QVariant::fromValue<qulonglong>(resourceIndex));
                    child->setData(0, BaseIdRole, QVariant::fromValue<qlonglong>(context.baseId));
                    child->setData(0, SessionRole, QVariant::fromValue<qulonglong>(sid));
                    if (context.isContainer) {
                        // Nested containers expand on demand; file-like entries keep file icons.
                        child->setData(0, PendingRole, true);
                        if (!fileLike && !namedWithExtension)
                            child->setIcon(0, settingsIcons_.folderCloseIcon());
                        auto* placeholder = new QTreeWidgetItem(child, QStringList(QStringLiteral("...")));
                        placeholder->setData(0, PlaceholderRole, true);
                    }
                    if (!directoryLike && hasEmbeddedExecutableIcon(context.identifier) &&
                        !child->data(0, EmbeddedIconQueuedRole).toBool()) {
                        child->setData(0, EmbeddedIconQueuedRole, true);
                        pendingEmbeddedIconItems_.push_back(child);
                    }
                }
                if (parentBase) parentBase->addChildren(pendingRoots);
                else treeView_->addTopLevelItems(pendingRoots);
                pendingRoots.clear();
            }
            const int maximum = int(qMin(resources, size_t(std::numeric_limits<int>::max())));
            progress.setRange(0, qMax(1, maximum));
            progress.setValue(folderIndex == folders ? qMax(1, maximum) : int(qMin(nextResource, size_t(maximum))));
            return folderIndex < folders;
        }, location, parentBase);
    if (generation != browserGeneration_) return listing;
    if (result == LocalTaskResult::Stopped) {
        listing.stopped = true;
        stoppedListingPaths_.insert(location);
    }
    return finish();
}

void MainWindow::expandContainerItem(QTreeWidgetItem* item) {
    const quint64 generation = browserGeneration_;
    if (!item || !item->data(0, PendingRole).toBool()) return;
    stoppedListingPaths_.remove(listingLocation(item));
    if (!item->data(0, ExpansionErrorRole).toString().isEmpty()) item->setToolTip(0, QString());
    item->setData(0, ExpansionErrorRole, QVariant());
    if (itemIsDirectoryLike(item)) {
        for (int i = 0; i < item->childCount(); ++i) {
            if (item->child(i)->data(0, PlaceholderRole).toBool()) continue;
            item->setData(0, PendingRole, false);
            for (int childIndex = item->childCount() - 1; childIndex >= 0; --childIndex) {
                if (item->child(childIndex)->data(0, PlaceholderRole).toBool())
                    delete item->takeChild(childIndex);
            }
            return;
        }
    }
    item->setData(0, PendingRole, false); // handled (also prevents recursion)
    qDeleteAll(item->takeChildren());     // drop the placeholder

    if (folderMode_ && item->data(0, LocalPathRole).isValid()) {
        if (!populateLocalDirectory(item->data(0, LocalPathRole).toString(), item)) return;
        if (detailsMode_ && currentDetailsLocation_ == item) refreshDetailsView();
        return;
    }

    pearegui::Session* parent = sessionOf(item);
    OpenCredentials credentials;
    if (parent) {
        credentials.password = parent->password();
        credentials.tibxPrivateKey = parent->tibxPrivateKey();
        credentials.tibxKeyPassphrase = parent->tibxKeyPassphrase();
    }
    std::unique_ptr<pearegui::Session> child;
    peare_status status = PEARE_STATUS_INVALID_HANDLE;
    QString nestedError;
    const auto captured = captureExtraction({item}, ExtractionOptions(), false, false);
    pearegui::SessionPath path;
    path.sourcePath = captured.sourcePath;
    path.sourceSize = captured.sourceSize;
    path.sourceModified = captured.sourceModified;
    path.sources = captured.sources;
    pearegui::SessionLocation target;
    if (!captured.roots.empty()) {
        const auto& root = captured.roots.front();
        target.parent = root.source;
        target.folder = root.folder;
        target.index = root.index;
        target.expected = root.expected;
    }
    path.target = int(path.sources.size());
    path.sources.push_back(target);
    const QString location = listingLocation(item);
    auto restorePending = [&](const QString& message) {
        item->setData(0, PendingRole, true);
        item->setData(0, ExpansionErrorRole, message);
        item->setToolTip(0, message);
        if (!item->childCount()) {
            auto* placeholder = new QTreeWidgetItem(item, QStringList(QStringLiteral("...")));
            placeholder->setData(0, PlaceholderRole, true);
        }
        if (treeView_->currentItem() == item || currentDetailsLocation_ == item) showListingError(message);
        updateStatusSummary();
    };
    while (parent) {
        auto& destination = path.sources.back();
        destination.password = credentials.password;
        destination.privateKey = credentials.tibxPrivateKey;
        destination.keyPassphrase = credentials.tibxKeyPassphrase;
        struct NestedResult { std::unique_ptr<pearegui::Session> session; peare_status status = PEARE_STATUS_INTERNAL_ERROR; QString error; };
        const auto opened = std::make_shared<NestedResult>();
        const auto barrier = offscreenSourceTaskBarrier_;
        QElapsedTimer openingTimer;
        if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("nested-open-start"), 0, 0);
        openingTimer.start();
        auto* worker = QThread::create([opened, path, barrier] {
            try {
                opened->session = pearegui::openSessionPath(path, &opened->status, &opened->error,
                    [] { return QThread::currentThread()->isInterruptionRequested(); });
            } catch (const std::exception& exception) {
                opened->error = QString::fromLocal8Bit(exception.what());
            } catch (...) {
                opened->error = QStringLiteral("Unexpected nested opening failure.");
            }
            if (barrier) barrier(QStringLiteral("nested-open"));
        });
        const auto result = runLocalTask(QStringLiteral("Opening %1").arg(item->text(0)), worker,
            [&](QProgressDialog&) {
                status = opened->status;
                nestedError = opened->error;
                if (path.unchanged()) child = std::move(opened->session);
                else {
                    status = PEARE_STATUS_INTEGRITY_FAILED;
                    nestedError = QStringLiteral("The source changed. Reopen it before browsing.");
                }
                return false;
            }, location, item, QStringLiteral("nested-open"));
        if (result == LocalTaskResult::Obsolete) return;
        if (offscreenBrowserStage_) offscreenBrowserStage_(QStringLiteral("nested-open"), openingTimer.elapsed(), 0);
        if (result == LocalTaskResult::Stopped) {
            stoppedListingPaths_.insert(location);
            restorePending(QStringLiteral("Opening stopped: %1").arg(item->text(0)));
            return;
        }
        if (!child && status == PEARE_STATUS_PRIVATE_KEY_KDF_LIMIT_EXCEEDED) {
            showCredentialWarning(this, QStringLiteral("Private key"),
                                  QStringLiteral("The private key derivation work limit was exceeded."));
            if (generation != browserGeneration_) return;
            item->setData(0, PendingRole, true);
            auto* placeholder = new QTreeWidgetItem(item, QStringList(QStringLiteral("...")));
            placeholder->setData(0, PlaceholderRole, true);
            return;
        }
        if (child || !isCredentialStatus(status)) break;
        const bool accepted = promptCredentials(this, item->text(0), status, &credentials);
        if (generation != browserGeneration_) return;
        if (!accepted) {
            stoppedListingPaths_.insert(location);
            restorePending(QStringLiteral("Opening stopped: %1").arg(item->text(0)));
            return;
        }
    }
    if (!child) {
        if (status != PEARE_STATUS_OK) {
            const QString message = QStringLiteral("Cannot open %1: %2")
                .arg(item->text(0), nestedError.isEmpty() ? pearegui::statusText(status) : nestedError);
            restorePending(message);
            messageLabel_->setText(message);
            statusBar()->showMessage(message);
        }
        return;
    }
    pearegui::Session* childPtr = child.get();
    item->setData(0, ChildSessionRole,
                  QVariant::fromValue<qulonglong>(reinterpret_cast<quintptr>(childPtr)));
    childSessions_.push_back(std::move(child));
    // Building a large subtree (a WIM can hold tens of thousands of entries) with
    // live view updates is what made expansion take a minute; batch it.
    populateFromSession(childPtr, item);
    if (generation != browserGeneration_) return;

    // Reapply semantic folder icons to the lazily-expanded subtree.
    std::function<void(QTreeWidgetItem*)> normalize = [&](QTreeWidgetItem* node) {
        if (!node) return;
        if (itemIsDirectoryLike(node))
            node->setIcon(0, settingsIcons_.folderCloseIcon());
        for (int i = 0; i < node->childCount(); ++i) normalize(node->child(i));
    };
    for (int i = 0; i < item->childCount(); ++i) normalize(item->child(i));
    if (itemIsDirectoryLike(item))
        item->setIcon(0, settingsIcons_.folderOpenIcon());
    if (treeView_->currentItem() == item) showSelectedResource();
    scheduleTreeIconLoading();
}

void MainWindow::refreshLocalDirectory(QTreeWidgetItem* parent) {
    cancelLocalTask();
    ++browserGeneration_;
    nativeDetailsPath_.clear();
    if (treeIconTimer_) treeIconTimer_->stop();
    if (detailsIconTimer_) detailsIconTimer_->stop();
    pendingEmbeddedIconItems_.erase(std::remove_if(pendingEmbeddedIconItems_.begin(),
        pendingEmbeddedIconItems_.end(), [parent](QTreeWidgetItem* item) {
            if (!parent) return true;
            for (auto* ancestor = item->parent(); ancestor; ancestor = ancestor->parent())
                if (ancestor == parent) return true;
            return false;
        }), pendingEmbeddedIconItems_.end());
    treeIconIndex_ = 0;
    detailsIconIndex_ = 0;
    {
        QSignalBlocker treeSignals(treeView_);
        QSignalBlocker detailsSignals(detailsView_);
        detailsView_->clear();
        if (parent) {
            for (auto* location = currentDetailsLocation_; location; location = location->parent()) {
                if (location == parent) { currentDetailsLocation_ = parent; break; }
            }
            qDeleteAll(parent->takeChildren());
            parent->setData(0, PendingRole, false);
            parent->setData(0, DirectoryLoadedRole, false);
        } else {
            currentDetailsLocation_ = nullptr;
            treeView_->clear();
        }
    }
    if (!populateLocalDirectory(parent ? parent->data(0, LocalPathRole).toString() : currentDirectory_, parent)) return;
    scheduleTreeIconLoading();
    if (detailsMode_) refreshDetailsView();
    updateSelection();
}

QString MainWindow::localMutationDirectory(QTreeWidgetItem* selected) const {
    if (folderMode_ && selected && selected->data(0, LocalPathRole).isValid()) {
        const QString path = selected->data(0, LocalPathRole).toString();
        return localDirectory(selected) ? path : QFileInfo(path).absolutePath();
    }
    if (detailsMode_ && currentDetailsLocation_ &&
        currentDetailsLocation_->data(0, LocalPathRole).isValid())
        return currentDetailsLocation_->data(0, LocalPathRole).toString();
    return currentDirectory_;
}

void MainWindow::createLocalFile(bool directory) {
    if (!folderMode_) return;
    QTreeWidgetItem* selected = treeView_->currentItem();
    const QString parentPath = localMutationDirectory(selected);
    if (parentPath.isEmpty()) return;
    bool accepted = false;
    const QString name = QInputDialog::getText(
        this, directory ? QStringLiteral("New folder") : QStringLiteral("New file"),
        QStringLiteral("Name"), QLineEdit::Normal, QString(), &accepted).trimmed();
    if (!accepted || name.isEmpty() || name == QStringLiteral(".") ||
        name == QStringLiteral("..") || QFileInfo(name).fileName() != name)
        return;
    const QString path = QDir(parentPath).filePath(name);
    bool ok = false;
    if (directory) {
        ok = QDir().mkdir(path);
    } else {
        QFile file(path);
        ok = file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
        if (ok) file.close();
    }
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Create item"),
                             QStringLiteral("Could not create %1").arg(path));
        return;
    }
    QTreeWidgetItem* parentItem = selected && localDirectory(selected) ? selected
        : (selected ? selected->parent() : (detailsMode_ ? currentDetailsLocation_ : nullptr));
    if (parentItem && !localDirectory(parentItem)) parentItem = parentItem->parent();
    refreshLocalDirectory(parentItem);
}

void MainWindow::createLocalLink(bool junction) {
    if (!folderMode_) return;
#ifndef Q_OS_WIN
    if (junction) {
        QMessageBox::information(this, QStringLiteral("Junction"),
                                 QStringLiteral("Junctions are available only on Windows."));
        return;
    }
#endif
    const QString parentPath = localMutationDirectory(treeView_->currentItem());
    if (parentPath.isEmpty()) return;
    QString target;
    if (junction) {
        target = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Select junction target"), parentPath);
    } else {
        QMessageBox chooser(this);
        chooser.setWindowTitle(QStringLiteral("Select symbolic link target"));
        chooser.setText(QStringLiteral("Choose a file or folder target."));
        QPushButton* fileButton = chooser.addButton(QStringLiteral("File..."), QMessageBox::AcceptRole);
        QPushButton* folderButton = chooser.addButton(QStringLiteral("Folder..."), QMessageBox::AcceptRole);
        chooser.addButton(QMessageBox::Cancel);
        chooser.exec();
        if (chooser.clickedButton() == fileButton) {
            target = QFileDialog::getOpenFileName(
                this, QStringLiteral("Select link target"), parentPath);
        } else if (chooser.clickedButton() == folderButton) {
            target = QFileDialog::getExistingDirectory(
                this, QStringLiteral("Select link target"), parentPath);
        }
    }
    if (target.isEmpty()) return;
    bool accepted = false;
    const QString defaultName = QFileInfo(target).fileName();
    const QString name = QInputDialog::getText(
        this, junction ? QStringLiteral("New junction") : QStringLiteral("New symbolic link"),
        QStringLiteral("Link name"), QLineEdit::Normal, defaultName, &accepted).trimmed();
    if (!accepted || name.isEmpty() || QFileInfo(name).fileName() != name) return;
    const QString linkPath = QDir(parentPath).filePath(name);
    bool ok = false;
#ifdef Q_OS_WIN
    if (junction) {
        ok = createWindowsJunction(linkPath, target);
    } else {
        DWORD flags = QFileInfo(target).isDir() ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;
#ifdef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
        flags |= SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
#endif
        ok = CreateSymbolicLinkW(reinterpret_cast<LPCWSTR>(linkPath.utf16()),
                                 reinterpret_cast<LPCWSTR>(QFileInfo(target).absoluteFilePath().utf16()),
                                 flags) != FALSE;
    }
#else
    ok = QFile::link(QFileInfo(target).absoluteFilePath(), linkPath);
#endif
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Create link"),
                             QStringLiteral("Could not create link: %1").arg(linkPath));
        return;
    }
    QTreeWidgetItem* selected = treeView_->currentItem();
    QTreeWidgetItem* parentItem = selected && localDirectory(selected) ? selected
        : (selected ? selected->parent() : (detailsMode_ ? currentDetailsLocation_ : nullptr));
    if (parentItem && !localDirectory(parentItem)) parentItem = parentItem->parent();
    refreshLocalDirectory(parentItem);
}

void MainWindow::renameLocalEntry(QTreeWidgetItem* item) {
    if (!folderMode_ || !item || !item->data(0, LocalPathRole).isValid()) return;
    const QString oldPath = item->data(0, LocalPathRole).toString();
    bool accepted = false;
    const QString oldName = QFileInfo(oldPath).fileName();
    const QString newName = QInputDialog::getText(
        this, QStringLiteral("Rename"), QStringLiteral("New name"), QLineEdit::Normal,
        oldName, &accepted).trimmed();
    if (!accepted || newName.isEmpty() || newName == oldName ||
        QFileInfo(newName).fileName() != newName)
        return;
    const QString newPath = QDir(QFileInfo(oldPath).absolutePath()).filePath(newName);
    if (QFileInfo::exists(newPath) || !renameFilesystemEntry(oldPath, newPath)) {
        QMessageBox::warning(this, QStringLiteral("Rename"),
                             QStringLiteral("Could not rename %1").arg(oldPath));
        return;
    }
    refreshLocalDirectory(item->parent());
}

void MainWindow::deleteLocalEntry(QTreeWidgetItem* item) {
    if (!folderMode_ || !item || !item->data(0, LocalPathRole).isValid()) return;
    const QString path = item->data(0, LocalPathRole).toString();
    if (QMessageBox::question(this, QStringLiteral("Delete"),
            QStringLiteral("Delete %1?").arg(QFileInfo(path).fileName()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!removeFilesystemEntry(path)) {
        QMessageBox::warning(this, QStringLiteral("Delete"),
                             QStringLiteral("Could not delete %1").arg(path));
        return;
    }
    refreshLocalDirectory(item->parent());
}

QString MainWindow::writerEntryPath(QTreeWidgetItem* item) const {
    if (!item || folderMode_ || !currentSession_.isOpen() || currentFilePath_.isEmpty())
        return {};
    pearegui::Session* itemSession = sessionOf(item);
    QVector<QTreeWidgetItem*> transparentOwners;
    if (item->data(0, TypeRole).toString() == QStringLiteral("DISK_PARTITION")) return {};
    while (itemSession && itemSession != &currentSession_) {
        const quintptr sessionId = reinterpret_cast<quintptr>(itemSession);
        QTreeWidgetItem* owner = nullptr;
        for (QTreeWidgetItem* ancestor = item->parent(); ancestor;
             ancestor = ancestor->parent()) {
            if (ancestor->data(0, ChildSessionRole).toULongLong() == sessionId) {
                owner = ancestor;
                break;
            }
        }
        if (!owner) return {};
        const QString ownerType = owner->data(0, TypeRole).toString();
        pearegui::Session* parentSession = sessionOf(owner);
        if (!parentSession || parentSession == itemSession) return {};
        const bool debDataWrapper =
            ownerType == QStringLiteral("DEB_FILE") &&
            parentSession->containerFormat() == PEARE_CONTAINER_DEB &&
            owner->data(0, NameRole).toString().startsWith(
                QStringLiteral("data.tar"), Qt::CaseInsensitive);
        const bool compressedTarWrapper =
            ((ownerType == QStringLiteral("GZIP_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_GZIP) ||
             (ownerType == QStringLiteral("BZIP2_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_BZIP2) ||
             (ownerType == QStringLiteral("ZSTD_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_ZSTD) ||
             (ownerType == QStringLiteral("UNIX_COMPRESS_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_UNIX_COMPRESS) ||
             (ownerType == QStringLiteral("XZ_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_XZ) ||
             (ownerType == QStringLiteral("LZMA_FILE") &&
              parentSession->containerFormat() == PEARE_CONTAINER_LZMA)) &&
            itemSession->containerFormat() == PEARE_CONTAINER_TAR;
        if (debDataWrapper || compressedTarWrapper) {
            transparentOwners.push_back(owner);
        } else if (ownerType != QStringLiteral("DISK_PARTITION") &&
            !ownerType.endsWith(QStringLiteral("_DIR"), Qt::CaseInsensitive)) {
            return {};
        }
        itemSession = parentSession;
    }
    if (itemSession != &currentSession_) return {};
    QStringList segments;
    for (QTreeWidgetItem* current = item; current; current = current->parent()) {
        if (transparentOwners.contains(current)) continue;
        if (current->data(0, TypeRole).toString() == QStringLiteral("DISK_PARTITION"))
            break;
        QString name = current->data(0, NameRole).toString();
        if (name.isEmpty() && !current->data(0, TypeRole).isValid())
            name = current->text(0);
        if (name.isEmpty()) continue;
        if (name.contains(QLatin1Char('/')) || name == QStringLiteral("..."))
            return {};
        segments.prepend(name);
    }
    return segments.join(QLatin1Char('/'));
}

QString MainWindow::writerDestinationPath(QTreeWidgetItem* item) const {
    if (!item && detailsMode_) item = currentDetailsLocation_;
    if (!item) return {};
    const QString path = writerEntryPath(item);
    if (path.isEmpty()) return {};
    const QString type = item->data(0, TypeRole).toString();
    if (!item->data(0, TypeRole).isValid() ||
        type.endsWith(QStringLiteral("_DIR"), Qt::CaseInsensitive)) return path;
    const int separator = path.lastIndexOf(QLatin1Char('/'));
    return separator < 0 ? QString() : path.left(separator);
}

bool MainWindow::writerDestinationAvailable(QTreeWidgetItem* item) const {
    if (folderMode_ || !currentSession_.isOpen()) return false;
    QTreeWidgetItem* destination = item ? item : treeView_->currentItem();
    const auto selection = treeView_->selectedItems();
    if (!destination && selection.size() == 1) destination = selection.first();
    if (!destination && detailsMode_) destination = currentDetailsLocation_;
    return !destination || destination->data(0, TypeRole).toString() == QStringLiteral("DISK_PARTITION") ||
        !writerEntryPath(destination).isEmpty();
}

void MainWindow::updateWriterDestinationActions() {
    if (folderMode_ || !currentSession_.isOpen()) return;
    const bool available = writerDestinationAvailable();
    addFilesAction_->setEnabled(available && sourceCanAddFiles_);
    newFolderAction_->setEnabled(available && (sourceWriterCapabilities_ & PEARE_WRITER_CAP_CREATE_DIRECTORY));
    newFileAction_->setEnabled(available && (sourceWriterCapabilities_ & PEARE_WRITER_CAP_CREATE_EMPTY_FILE));
}

MainWindow::WriterViewState MainWindow::captureWriterViewState() const {
    WriterViewState state;
    state.password = currentSession_.password();
    if (detailsMode_ && currentDetailsLocation_)
        state.locationPath = detailsPath(currentDetailsLocation_);
    if (treeView_->currentItem())
        state.selectionPath = detailsPath(treeView_->currentItem());

    std::function<void(QTreeWidgetItem*)> collectExpanded = [&](QTreeWidgetItem* item) {
        if (!item) return;
        if (item->isExpanded()) state.expandedPaths.push_back(detailsPath(item));
        for (int i = 0; i < item->childCount(); ++i)
            collectExpanded(item->child(i));
    };
    for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
        collectExpanded(treeView_->topLevelItem(i));
    return state;
}

void MainWindow::refreshWriterView(const WriterViewState& state,
                                   const QString& selectionPath) {
    reportOffscreenWriterStage(QStringLiteral("view-refresh-started"));
    openFilePath(currentFilePath_, state.password);
    if (!currentSession_.isOpen()) return;

    for (const QString& path : state.expandedPaths) {
        QTreeWidgetItem* item = findDetailsPath(path);
        if (item) item->setExpanded(true);
    }
    if (detailsMode_) {
        QTreeWidgetItem* location = state.locationPath.isEmpty()
            ? nullptr : findDetailsPath(state.locationPath);
        navigateDetailsTo(location, false);
    }

    const QString wantedSelection = selectionPath.isEmpty()
        ? state.selectionPath : selectionPath;
    QTreeWidgetItem* selected = wantedSelection.isEmpty()
        ? nullptr : findDetailsPath(wantedSelection);
    if (!selected) return;
    treeView_->setCurrentItem(selected);
    if (detailsMode_ && selected->parent() == currentDetailsLocation_)
        selectDetailsSource(selected);
    reportOffscreenWriterStage(QStringLiteral("view-refreshed"));
}

bool MainWindow::selectWriterUpdateTarget(size_t& targetIndex) {
    const QByteArray container = currentFilePath_.toUtf8();
    const size_t count = peare_writer_update_target_count(container.constData());
    if (!count) {
        showWriterError(QStringLiteral("Archive update"),
                        QStringLiteral("No writable target is available."));
        return false;
    }
    targetIndex = 0;
    if (count > 1) {
        if (offscreenWriterScenario_) {
            if (offscreenWriterTargetIndex_ < 0 ||
                size_t(offscreenWriterTargetIndex_) >= count) {
                offscreenWriterError_ = QStringLiteral("Invalid writer target index.");
                return false;
            }
            targetIndex = size_t(offscreenWriterTargetIndex_);
        } else {
        QStringList names;
        for (size_t index = 0; index < count; ++index) {
            char buffer[1024] = {};
            if (peare_writer_get_update_target_name(container.constData(), index,
                                                     buffer, sizeof(buffer)) != PEARE_WRITER_OK) {
                showWriterError(QStringLiteral("Archive update"),
                                QStringLiteral("Could not list writable targets."));
                return false;
            }
            names.push_back(QString::fromUtf8(buffer));
        }
        bool accepted = false;
        const QString selected = QInputDialog::getItem(
            this, QStringLiteral("Select writable target"), QStringLiteral("Target"),
            names, 0, false, &accepted);
        if (!accepted) return false;
        targetIndex = size_t(names.indexOf(selected));
        }
    }
    return true;
}

bool MainWindow::runWriterUpdate(const QString& title, const QString& stage,
    const std::function<peare_writer_status(peare_writer_handle)>& operation) {
    if (extractionActive_ || archiveTestActive_ || activeLocalLoop_) return false;
    size_t target = 0;
    if (!selectWriterUpdateTarget(target)) return false;
    const QByteArray container = currentFilePath_.toUtf8();
    const QString password = currentSession_.password();
    const QScopedValueRollback<bool> active(extractionActive_, true);
    if (treeIconTimer_) treeIconTimer_->stop();
    if (detailsIconTimer_) detailsIconTimer_->stop();
    pendingEmbeddedIconItems_.clear();
    treeIconIndex_ = 0;
    detailsIconIndex_ = 0;
    setProperty("archiveUpdateIconsPaused", (!treeIconTimer_ || !treeIconTimer_->isActive()) &&
        (!detailsIconTimer_ || !detailsIconTimer_->isActive()));
    currentSession_.close();
    childSessions_.clear();
    directResourcePayloads_.clear();
    directResourceType_.clear();

    CreationProgressDialog progress(this);
    progress.setObjectName(QStringLiteral("archiveUpdateProgress"));
    progress.setWindowTitle(title);
    progress.setLabelText(QStringLiteral("Updating archive..."));
    progress.setRange(0, 0);
    progress.setCancelButton(nullptr);
    progress.setWindowFlags(progress.windowFlags() & ~Qt::WindowCloseButtonHint);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    ArchiveBatchResult result;
    QEventLoop loop;
    int heartbeats = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, this, [&] { ++heartbeats; });
    auto* worker = QThread::create([&] {
        result.usesWorker = QThread::currentThread() != qApp->thread();
        result.interactivePriority = QThread::currentThread()->priority() == QThread::NormalPriority;
        peare_writer_handle writer = nullptr;
        const auto cleanup = qScopeGuard([&] {
            if (!writer) return;
            if (result.status != PEARE_WRITER_OK) peare_writer_abort(writer);
            peare_writer_destroy(writer);
        });
        auto reportStage = [&](const QString& value) {
            QMetaObject::invokeMethod(this, [this, value] { reportOffscreenWriterStage(value); },
                                      Qt::BlockingQueuedConnection);
        };
        try {
            result.status = peare_writer_create(&writer);
            if (result.status == PEARE_WRITER_OK) {
                QByteArray bytes = password.toUtf8();
                result.status = peare_writer_set_password(writer, password.isNull() ? nullptr : bytes.constData());
                bytes.fill(0);
            }
            if (result.status == PEARE_WRITER_OK)
                result.status = peare_writer_update_begin_target(writer, container.constData(), target);
            if (result.status == PEARE_WRITER_OK) {
                reportStage(QStringLiteral("writer-update-begun"));
                result.status = operation(writer);
            }
            if (result.status == PEARE_WRITER_OK) {
                reportStage(stage);
                result.status = peare_writer_update_finish(writer);
            }
            if (result.status == PEARE_WRITER_OK) reportStage(QStringLiteral("writer-update-finished"));
            else {
                const char* detail = writer ? peare_writer_last_error(writer) : nullptr;
                result.error = QString::fromUtf8(detail && *detail ? detail : peare_writer_status_message(result.status));
            }
        } catch (const std::exception& failure) {
            result.status = PEARE_WRITER_INTERNAL_ERROR;
            result.error = QString::fromLocal8Bit(failure.what());
        } catch (...) {
            result.status = PEARE_WRITER_INTERNAL_ERROR;
            result.error = QStringLiteral("Unexpected archive update failure.");
        }
    });
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    heartbeat.start(0);
    progress.show();
    worker->start(QThread::NormalPriority);
    loop.exec();
    worker->wait();
    heartbeat.stop();
    progress.close();
    delete worker;
    setProperty("archiveUpdateUsesWorker", result.usesWorker);
    setProperty("archiveUpdatePriority", result.interactivePriority);
    setProperty("archiveUpdateHeartbeats", heartbeats);
    if (result.status != PEARE_WRITER_OK) showWriterError(title, result.error);
    return result.status == PEARE_WRITER_OK;
}

void MainWindow::createWriterEntry(bool directory) {
    if (!writerDestinationAvailable()) {
        showWriterError(QStringLiteral("Create archive entry"), QStringLiteral("Navigate to a writable folder in the source archive."));
        return;
    }
    QTreeWidgetItem* selected = treeView_->currentItem();
    QString parent = writerDestinationPath(selected);
    bool accepted = false;
    const QString name = offscreenWriterScenario_
        ? (offscreenWriterTextIndex_ < offscreenWriterTextAnswers_.size()
            ? (accepted = true, offscreenWriterTextAnswers_.at(offscreenWriterTextIndex_++))
            : QString())
        : QInputDialog::getText(
            this, directory ? QStringLiteral("New archive folder") : QStringLiteral("New archive file"),
            QStringLiteral("Name"), QLineEdit::Normal, QString(), &accepted).trimmed();
    if (!accepted || name.isEmpty() || name.contains(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\'))) return;
    const QString entry = parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
    const WriterViewState viewState = captureWriterViewState();
    const bool updated = runWriterUpdate(QStringLiteral("Create archive entry"), QStringLiteral("entry-created"),
        [entry, directory](peare_writer_handle writer) {
            return directory ? peare_writer_create_directory(writer, entry.toUtf8().constData())
                             : peare_writer_create_empty_file(writer, entry.toUtf8().constData());
        });
    refreshWriterView(viewState, updated ? entry : QString());
}

void MainWindow::renameWriterEntry(QTreeWidgetItem* item) {
    const QString path = writerEntryPath(item);
    if (path.isEmpty()) return;
    const qint64 entryId = item->data(0, BaseIdRole).toLongLong();
    const QString oldName = path.section(QLatin1Char('/'), -1);
    bool accepted = false;
    const QString newName = offscreenWriterScenario_
        ? (offscreenWriterTextIndex_ < offscreenWriterTextAnswers_.size()
            ? (accepted = true, offscreenWriterTextAnswers_.at(offscreenWriterTextIndex_++))
            : QString())
        : QInputDialog::getText(
            this, QStringLiteral("Rename archive entry"), QStringLiteral("New name"),
            QLineEdit::Normal, oldName, &accepted).trimmed();
    if (!accepted || newName.isEmpty() || newName.contains(QLatin1Char('/')) ||
        newName.contains(QLatin1Char('\\')) || newName == oldName) return;
    const QString parent = path.section(QLatin1Char('/'), 0, -2);
    const QString target = parent.isEmpty() ? newName : parent + QLatin1Char('/') + newName;
    const QByteArray pathUtf8 = path.toUtf8();
    const QByteArray targetUtf8 = target.toUtf8();
    const WriterViewState viewState = captureWriterViewState();
    const bool updated = runWriterUpdate(QStringLiteral("Rename archive entry"), QStringLiteral("entry-renamed"),
        [pathUtf8, targetUtf8, entryId](peare_writer_handle writer) {
            return peare_writer_rename_entry_by_id(writer, pathUtf8.constData(), targetUtf8.constData(), entryId);
        });
    refreshWriterView(viewState, updated ? target : QString());
}

void MainWindow::deleteWriterEntry(QTreeWidgetItem* item) {
    struct Entry { QString path; qint64 id; };
    std::vector<Entry> entries;
    auto items = treeView_->selectedItems();
    if (!items.contains(item)) items = {item};
    QSet<QTreeWidgetItem*> selected;
    for (auto* node : items) selected.insert(node);
    for (auto* node : items) {
        bool covered = false;
        for (auto* parent = node->parent(); parent; parent = parent->parent())
            covered = covered || selected.contains(parent);
        if (covered) continue;
        const QString path = writerEntryPath(node);
        if (path.isEmpty() || sessionOf(node) != sessionOf(item)) return;
        entries.push_back({path, node->data(0, BaseIdRole).toLongLong()});
    }
    if (entries.empty()) return;
    // Remove higher ordinal IDs first so deletions cannot shift remaining IDs.
    std::sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right) {
        return left.id > right.id;
    });
    if (!offscreenWriterScenario_ && QMessageBox::question(
            this, QStringLiteral("Delete archive entry"),
            entries.size() == 1 ? QStringLiteral("Delete %1 and its contents?").arg(entries.front().path)
                : QStringLiteral("Delete %1 selected entries and their contents?").arg(qulonglong(entries.size())),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    const WriterViewState viewState = captureWriterViewState();
    runWriterUpdate(QStringLiteral("Delete archive entry"), QStringLiteral("entry-deleted"),
        [entries](peare_writer_handle writer) {
            peare_writer_status status = PEARE_WRITER_OK;
            for (const auto& entry : entries) {
                const QByteArray encoded = entry.path.toUtf8();
                status = peare_writer_delete_entry_by_id(writer, encoded.constData(), 1, entry.id);
                if (status != PEARE_WRITER_OK) break;
            }
            return status;
        });
    refreshWriterView(viewState);
}

void MainWindow::replaceWriterEntry(QTreeWidgetItem* item) {
    const QString path = writerEntryPath(item);
    if (path.isEmpty()) return;
    const qint64 entryId = item->data(0, BaseIdRole).toLongLong();
    const QByteArray pathUtf8 = path.toUtf8();
    const QString source = offscreenWriterScenario_
        ? (offscreenWriterFileIndex_ < offscreenWriterFileAnswers_.size()
            ? offscreenWriterFileAnswers_.at(offscreenWriterFileIndex_++) : QString())
        : QFileDialog::getOpenFileName(this, QStringLiteral("Select replacement file"));
    if (source.isEmpty()) return;
    const QByteArray sourceUtf8 = source.toUtf8();
    const WriterViewState viewState = captureWriterViewState();
    runWriterUpdate(QStringLiteral("Replace archive entry"), QStringLiteral("entry-replaced"),
        [sourceUtf8, pathUtf8, entryId](peare_writer_handle writer) {
            return peare_writer_replace_entry_by_id(writer, sourceUtf8.constData(), pathUtf8.constData(), entryId);
        });
    refreshWriterView(viewState);
}

void MainWindow::showItemContextMenu(QWidget* view, const QPoint& position,
                                     QTreeWidgetItem* item) {
    auto* tree = qobject_cast<QTreeWidget*>(view);
    if (!tree) return;
    QScopedValueRollback<bool> metadataOnly(metadataSelection_, true);
    if (view == detailsView_) item = item ? detailsSourceItem(item) : nullptr;
    if (!item) {
        QSignalBlocker treeSignals(treeView_);
        QSignalBlocker detailsSignals(detailsView_);
        treeView_->clearSelection();
        treeView_->setCurrentItem(nullptr);
        detailsView_->clearSelection();
        detailsView_->setCurrentItem(nullptr);
        updateSelection();
    }
    if (item && !item->isSelected()) treeView_->setCurrentItem(item);
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("itemContextMenu"));
    auto addEnabled = [&menu](QAction* action) {
        if (action && action->isEnabled()) menu.addAction(action);
    };
    if (treeView_->selectedItems().size() > 1) {
        addEnabled(extractToolbarAction_);
        addEnabled(deleteAction_);
    } else if (folderMode_) {
        if (item && item->data(0, LocalPathRole).isValid()) {
            QAction* openAction = menu.addAction(localDirectory(item)
                ? QStringLiteral("Open folder") : QStringLiteral("Open file"));
            openAction->setObjectName(QStringLiteral("openContextEntryAction"));
            openAction->setIcon(guiIcon(localDirectory(item) ? GuiIcon::OpenFolder : GuiIcon::OpenFile));
            connect(openAction, &QAction::triggered, this, [this, item] {
                const QString path = item->data(0, LocalPathRole).toString();
                if (localDirectory(item)) {
                    if (detailsMode_) navigateDetailsTo(item);
                    else if (item->data(0, PendingRole).toBool()) expandContainerItem(item);
                } else openFilePath(path);
            });
            addEnabled(previewResourceAction_);
            menu.addSeparator();
        }
        addEnabled(newFolderAction_);
        addEnabled(newFileAction_);
        QMenu* links = menu.addMenu(QStringLiteral("New link"));
        links->addAction(newSymbolicLinkAction_);
        links->addAction(newJunctionAction_);
        if (item && item->data(0, LocalPathRole).isValid()) {
            menu.addSeparator();
            addEnabled(renameAction_);
            addEnabled(deleteAction_);
        }
    } else {
        addEnabled(extractToolbarAction_);
        if (item) {
            addEnabled(previewResourceAction_);
            addEnabled(exportConvertedAction_);
        }
        addEnabled(exportAllAction_);
        if (currentSession_.isOpen()) {
            bool separatorNeeded = !menu.isEmpty();
            for (auto* action : {addFilesAction_, newFolderAction_, newFileAction_, renameAction_, deleteAction_, replaceAction_}) {
                if (!action->isEnabled()) continue;
                if (separatorNeeded) { menu.addSeparator(); separatorNeeded = false; }
                menu.addAction(action);
            }
        }
    }
    if (!menu.isEmpty()) menu.exec(tree->viewport()->mapToGlobal(position));
}

void MainWindow::showListingError(const QString& error) {
    clearContent();
    currentPreview_ = {};
    auto* details = new QLabel(error, contentWidget_);
    details->setObjectName(QStringLiteral("listingErrorDetails"));
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    details->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* layout = qobject_cast<QVBoxLayout*>(contentWidget_->layout());
    layout->addWidget(details);
    auto* retry = new QPushButton(guiIcon(GuiIcon::Refresh), QStringLiteral("Retry"), contentWidget_);
    retry->setObjectName(QStringLiteral("retryListingAction"));
    retry->setToolTip(QStringLiteral("Reload the current source"));
    connect(retry, &QPushButton::clicked, this, &MainWindow::refreshBrowserSource);
    layout->addWidget(retry, 0, Qt::AlignLeft);
    messageLabel_->setText(error.section(QLatin1Char('\n'), 0, 0));
}

void MainWindow::showSelectedResource(bool forcePreview) {
    const auto destinationState = qScopeGuard([this] { updateWriterDestinationActions(); });
    const auto items = treeView_->selectedItems();
    if (items.isEmpty()) {
        clearContent();
        currentPreview_ = {};
        messageLabel_->setText(QStringLiteral("No item selected"));
        renameAction_->setEnabled(false);
        deleteAction_->setEnabled(false);
        replaceAction_->setEnabled(false);
        previewResourceAction_->setEnabled(false);
        exportOriginalAction_->setEnabled(false);
        exportConvertedAction_->setEnabled(false);
        const QString listingError = detailsMode_ && currentDetailsLocation_
            ? currentDetailsLocation_->data(0, ExpansionErrorRole).toString() : sourceListingError_;
        if (folderMode_) {
            const bool available = listingError.isEmpty();
            newFolderAction_->setEnabled(available);
            newFileAction_->setEnabled(available);
            newSymbolicLinkAction_->setEnabled(available);
            newJunctionAction_->setEnabled(available);
        }
        if (!listingError.isEmpty()) showListingError(listingError);
        return;
    }
    if (items.size() > 1) {
        clearContent();
        currentPreview_ = {};
        messageLabel_->setText(QStringLiteral("%1 items selected").arg(items.size()));
        renameAction_->setEnabled(false);
        deleteAction_->setEnabled(false);
        replaceAction_->setEnabled(false);
        exportConvertedAction_->setEnabled(false);
        bool canExtract = !folderMode_ && currentSession_.isOpen();
        for (const auto* selected : items)
            canExtract = canExtract && !selected->data(0, DirectResourceRole).toBool();
        exportOriginalAction_->setEnabled(canExtract);
        exportOriginalAction_->setText(QStringLiteral("Extract selected items..."));
        if (!folderMode_ && currentSession_.isOpen()) {
            auto* owner = sessionOf(items.first());
            bool sameTarget = owner == &currentSession_;
            for (auto* selected : items)
                sameTarget = sameTarget && sessionOf(selected) == owner && !writerEntryPath(selected).isEmpty();
            deleteAction_->setEnabled(sameTarget && (sourceWriterCapabilities_ & PEARE_WRITER_CAP_DELETE_ENTRY));
        }
        QMap<QString, int> types;
        for (auto* selected : items) ++types[itemDisplayType(selected)];
        QStringList counts;
        for (auto type = types.cbegin(); type != types.cend(); ++type)
            counts.append(QStringLiteral("%1: %2").arg(type.key().toHtmlEscaped(), QString::number(type.value())));
        auto* summary = new QLabel(counts.join(QStringLiteral("<br>")), contentWidget_);
        summary->setObjectName(QStringLiteral("resourceSelectionDetails"));
        summary->setTextFormat(Qt::RichText);
        summary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        qobject_cast<QVBoxLayout*>(contentWidget_->layout())->addWidget(summary);
        return;
    }
    if (forcePreview) showPreviewAction_->setChecked(true);
    QTreeWidgetItem* item = items.first();
    previewResourceAction_->setEnabled(false);
    clearContent();
    messageLabel_->clear();
    renameAction_->setEnabled(false);
    deleteAction_->setEnabled(false);
    replaceAction_->setEnabled(false);
    const bool localResource = folderMode_ && item->data(0, LocalPathRole).isValid();
    QByteArray localPayload;
    if (localResource) {
        currentPreview_ = {};
        const QString path = item->data(0, LocalPathRole).toString();
        const QFileInfo info(path);
        const QString listingError = item->data(0, ExpansionErrorRole).toString();
        const bool available = info.exists() && listingError.isEmpty() &&
            (!localDirectory(item) || info.isDir());
        if (!listingError.isEmpty()) showListingError(listingError);
        else if (localDirectory(item)) {
            auto* label = new QLabel(
                QStringLiteral("Type: Folder<br>Path: %1").arg(path.toHtmlEscaped()), contentWidget_);
            label->setObjectName(QStringLiteral("resourceSelectionDetails"));
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
            label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            qobject_cast<QVBoxLayout*>(contentWidget_->layout())->addWidget(label);
            messageLabel_->setText(QStringLiteral("Folder / %1").arg(info.fileName()));
        } else {
            showLocalFileMetadata(path);
        }
        const bool selected = available && !info.fileName().isEmpty();
        newFolderAction_->setEnabled(available);
        newFileAction_->setEnabled(available);
        newSymbolicLinkAction_->setEnabled(available);
        newJunctionAction_->setEnabled(available);
        renameAction_->setEnabled(selected);
        deleteAction_->setEnabled(selected);
        exportOriginalAction_->setEnabled(false);
        exportConvertedAction_->setEnabled(false);
        exportAllAction_->setEnabled(available && localDirectory(item));
        if (localDirectory(item) || !available || !forcePreview || !previewResourceAction_->isEnabled()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            messageLabel_->setText(QStringLiteral("Cannot preview %1: %2").arg(info.fileName(), file.errorString()));
            return;
        }
        localPayload = file.read(qint64(kMaxDecodePreviewBytes) + 1);
        if (file.error() != QFile::NoError || quint64(localPayload.size()) > kMaxDecodePreviewBytes) {
            messageLabel_->setText(QStringLiteral("Cannot read preview within the 16 MiB limit: %1").arg(info.fileName()));
            return;
        }
        clearContent();
    }
    if (!item->data(0, TypeRole).isValid()) {
        exportOriginalAction_->setEnabled(!folderMode_ && currentSession_.isOpen());
        exportOriginalAction_->setText(QStringLiteral("Extract selected items..."));
        exportConvertedAction_->setEnabled(false);
        if (folderMode_) {
            newFolderAction_->setEnabled(true);
            newFileAction_->setEnabled(true);
            newSymbolicLinkAction_->setEnabled(true);
            newJunctionAction_->setEnabled(true);
            renameAction_->setEnabled(false);
            deleteAction_->setEnabled(false);
        } else {
            const QString path = writerEntryPath(item);
            const auto capabilities = sourceWriterCapabilities_;
            newFolderAction_->setEnabled(capabilities & PEARE_WRITER_CAP_CREATE_DIRECTORY);
            newFileAction_->setEnabled(capabilities & PEARE_WRITER_CAP_CREATE_EMPTY_FILE);
            const bool canMutatePath = !path.isEmpty();
            renameAction_->setEnabled(canMutatePath &&
                (capabilities & PEARE_WRITER_CAP_RENAME_ENTRY));
            deleteAction_->setEnabled(canMutatePath &&
                (capabilities & PEARE_WRITER_CAP_DELETE_ENTRY));
        }
        const QString listingError = item->data(0, ExpansionErrorRole).toString();
        if (!listingError.isEmpty()) showListingError(listingError);
        else {
            auto* details = new QLabel(QStringLiteral("Type: Folder<br>Path: %1")
                .arg(detailsPath(item).toHtmlEscaped()), contentWidget_);
            details->setObjectName(QStringLiteral("resourceSelectionDetails"));
            details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            details->setTextInteractionFlags(Qt::TextSelectableByMouse);
            qobject_cast<QVBoxLayout*>(contentWidget_->layout())->addWidget(details);
            messageLabel_->setText(QStringLiteral("Folder / %1").arg(item->text(0)));
        }
        return;
    }
    const QString type = item->data(0, TypeRole).toString(),
                  name = item->data(0, NameRole).toString();
    const bool directResource = item->data(0, DirectResourceRole).toBool();
    const bool directCollection = item->data(0, DirectCollectionRole).toBool();
    if (!folderMode_ && !directResource) {
        const auto capabilities = sourceWriterCapabilities_;
        newFolderAction_->setEnabled(capabilities & PEARE_WRITER_CAP_CREATE_DIRECTORY);
        newFileAction_->setEnabled(capabilities & PEARE_WRITER_CAP_CREATE_EMPTY_FILE);
        const bool canMutatePath = !writerEntryPath(item).isEmpty();
        renameAction_->setEnabled(canMutatePath &&
            (capabilities & PEARE_WRITER_CAP_RENAME_ENTRY));
        deleteAction_->setEnabled(canMutatePath &&
            (capabilities & PEARE_WRITER_CAP_DELETE_ENTRY));
        replaceAction_->setEnabled(canMutatePath &&
            (capabilities & PEARE_WRITER_CAP_UPDATE_FILE) &&
            !type.endsWith(QStringLiteral("_DIR")));
    }
    if (!folderMode_ && (item->data(0, PendingRole).toBool() ||
                        !item->data(0, ExpansionErrorRole).toString().isEmpty())) {
        const QString type = item->data(0, TypeRole).toString();
        const QString name = item->data(0, NameRole).toString();
        const QString extension = pearegui::originalExtension(type, {}, name);
        const QString expansionError = item->data(0, ExpansionErrorRole).toString();
        if (!expansionError.isEmpty()) showListingError(expansionError);
        else {
            auto* details = new QLabel(
                QStringLiteral("Type: Nested container<br>Size: %1 bytes")
                    .arg(QString::number(item->data(0, SizeRole).toULongLong())), contentWidget_);
            details->setObjectName(QStringLiteral("resourceSelectionDetails"));
            details->setProperty("previewDeferred", true);
            details->setProperty("expansionError", expansionError);
            details->setTextInteractionFlags(Qt::TextSelectableByMouse);
            details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            qobject_cast<QVBoxLayout*>(contentWidget_->layout())->addWidget(details);
            contentArea_->setWidget(contentWidget_);
        }
        messageLabel_->setText(expansionError.isEmpty() ? QStringLiteral("Nested container / %1").arg(name)
            : expansionError.section(QLatin1Char('\n'), 0, 0));
        previewResourceAction_->setEnabled(false);
        exportOriginalAction_->setText(QStringLiteral("Extract original (%1)").arg(extension));
        exportOriginalAction_->setEnabled(true);
        exportConvertedMenu_->clear();
        directConvertedExtension_.clear();
        exportConvertedAction_->setMenu(nullptr);
        exportConvertedAction_->setText(QStringLiteral("Export converted"));
        exportConvertedAction_->setEnabled(false);
        return;
    }
    const size_t folder = item->data(0, FolderIndexRole).toULongLong(),
                 index = item->data(0, ResourceIndexRole).toULongLong();
    auto* layout = qobject_cast<QVBoxLayout*>(contentWidget_->layout());
    pearegui::Session* itemSession = localResource ? nullptr : sessionOf(item);
    const int directPayloadIndex = item->data(0, DirectPayloadIndexRole).toInt();
    pearegui::Resource resource = localResource
        ? pearegui::Resource(localPayload, pearegui::ResourceContext{
              PEARE_CONTAINER_UNKNOWN, PEARE_PLATFORM_UNKNOWN, item->data(0, LocalPathRole).toString(),
              {}, name, {}, 0, 0, quint64(localPayload.size()), false})
        : directResource && directPayloadIndex >= 0 &&
                                         directPayloadIndex < directResourcePayloads_.size()
        ? pearegui::Resource(directResourcePayloads_.at(directPayloadIndex), pearegui::ResourceContext{
              PEARE_CONTAINER_UNKNOWN, PEARE_PLATFORM_UNKNOWN, currentFilePath_, directResourceType_,
              name, {}, 0, 0,
              quint64(directResourcePayloads_.at(directPayloadIndex).size()), false})
        : itemSession ? itemSession->openResource(folder, index) : pearegui::Resource();
    const bool valid = resource.isValid();
    const pearegui::ResourceContext selectedContext =
        valid ? resource.context() : pearegui::ResourceContext{};
    const bool tooLargeToDecode = valid && selectedContext.dataSize > kMaxDecodePreviewBytes;
    const bool fileEntry = localResource || isFileEntryType(type);
    const bool directoryEntry = isDirectoryEntryType(type);
    const bool metadataOnly = directoryEntry || ((fileEntry || metadataSelection_) && !forcePreview);
    const bool navigationContainer = directCollection ||
        (valid && (selectedContext.isContainer || item->data(0, PendingRole).toBool()));
    const QString selectedExtension = QFileInfo(name).suffix().toLower();
    const bool fontCollectionCandidate = selectedContext.type == QStringLiteral("RT_FONT") ||
        selectedExtension == QStringLiteral("ttc") ||
        selectedExtension == QStringLiteral("otc");
    if (valid && !navigationContainer && !metadataOnly && !tooLargeToDecode &&
        fontCollectionCandidate && !directResource &&
        !directCollection && item->childCount() == 0) {
        const QVector<QByteArray> faces = pearegui::fontCollectionFaces(resource);
        if (faces.size() > 1) {
            const int start = directResourcePayloads_.size();
            directResourcePayloads_ += faces;
            directResourceType_ = QStringLiteral("RT_FONT");
            item->setData(0, DirectCollectionRole, true);
            for (int i = 0; i < faces.size(); ++i) {
                auto* face = new QTreeWidgetItem(item);
                face->setText(0, QStringLiteral("Face %1").arg(i + 1));
                face->setData(0, TypeRole, QStringLiteral("RT_FONT"));
                face->setData(0, NameRole, QStringLiteral("Face %1").arg(i + 1));
                face->setData(0, DirectResourceRole, true);
                face->setData(0, DirectPayloadIndexRole, start + i);
            }
            item->setExpanded(true);
        }
    }
    const QString displayedType = itemDisplayType(item);
    previewResourceAction_->setEnabled((fileEntry || metadataSelection_) && !directoryEntry &&
        !navigationContainer && !tooLargeToDecode);
    // File entries stay metadata-only until Preview is explicitly requested.
    pearegui::Preview preview;
    if (navigationContainer) {
        preview = {};
    } else if (tooLargeToDecode) {
        preview.text = QStringLiteral("Preview disabled for resources larger than 16 MiB.");
    } else if (metadataOnly) {
        preview = {};
    } else {
        preview = pearegui::decode(resource, itemSession);
    }
    if (localResource && preview.error.isEmpty() && preview.images.isEmpty()) {
        QBuffer input(&localPayload);
        input.open(QIODevice::ReadOnly);
        QImageReader reader(&input);
        reader.setAutoTransform(true);
        if (reader.canRead()) {
            const QImage image = reader.read();
            if (image.isNull()) preview.error = reader.errorString();
            else {
                preview.images.push_back(image);
                QByteArray png;
                QBuffer output(&png);
                output.open(QIODevice::WriteOnly);
                if (image.save(&output, "PNG")) preview.pngs.push_back(png);
            }
        }
    }
    if (localResource && preview.error.isEmpty() && preview.images.isEmpty() && preview.text.isEmpty() &&
        quint64(localPayload.size()) <= kMaxHexPreviewBytes && !localPayload.contains('\0')) {
        const QString text = QString::fromUtf8(localPayload);
        if (text.toUtf8() == localPayload) preview.text = text;
    }
    quint64 fontGlyphCount = 0;
    pearegui::FontCodepoints fontMappings;
    QString effectiveResourceType = type;
    bool isFontResource = valid && !metadataOnly && !navigationContainer && !tooLargeToDecode &&
                          pearegui::getUnsigned(resource, PEARE_INFO_FONT_GLYPH_COUNT,
                                                &fontGlyphCount, effectiveResourceType) &&
                          fontGlyphCount > 0;
    if (!isFontResource && valid && !metadataOnly && !navigationContainer && !tooLargeToDecode &&
        !effectiveResourceType.isEmpty()) {
        // Retry without a declared type so get_info() can classify raw payloads.
        isFontResource =
            pearegui::getUnsigned(resource, PEARE_INFO_FONT_GLYPH_COUNT,
                                  &fontGlyphCount, {}) && fontGlyphCount > 0;
    }
    if (isFontResource) {
        // Recognition is complete.  From here onward use exactly the same RT_FONT
        // get_info/font_render path, regardless of whether the source was an
        // RT_FONT resource or a payload recognized through RawDetect.
        effectiveResourceType = QStringLiteral("RT_FONT");
    }
    if (isFontResource) {
        fontMappings = pearegui::fontCodepoints(resource, effectiveResourceType);
        if (preview.images.isEmpty()) {
            QString sample = QStringLiteral("The quick brown fox jumps over the lazy dog");
            QHash<uint, bool> renderedGlyphs;
            const auto hasCharacter = [&](uint codepoint) {
                if (!fontMappings.usesGlyphIndexes && !fontMappings.values.isEmpty())
                    return fontMappings.values.contains(codepoint);
                const auto cached = renderedGlyphs.constFind(codepoint);
                if (cached != renderedGlyphs.cend()) return cached.value();
                const QString character = QString::fromUcs4(&codepoint, 1);
                const QImage image = pearegui::renderFont(
                    resource, character, 1, 4, 0x000000FFu, 0xFFFFFFFFu,
                    effectiveResourceType);
                bool hasInk = false;
                for (int y = 0; !hasInk && y < image.height(); ++y) {
                    for (int x = 0; x < image.width(); ++x) {
                        if (image.pixelColor(x, y) != QColor(Qt::white)) {
                            hasInk = true;
                            break;
                        }
                    }
                }
                renderedGlyphs.insert(codepoint, hasInk);
                return hasInk;
            };
            const auto isCovered = [&](const QString& text) {
                if (fontMappings.usesGlyphIndexes) {
                    bool supported = false;
                    if (pearegui::fontSupportsText(resource, text, &supported,
                                                    effectiveResourceType))
                        return supported;
                }
                const QVector<uint> values = text.toUcs4();
                for (uint value : values) {
                    if (QChar::isSpace(value)) continue;
                    if (!hasCharacter(value)) return false;
                }
                return true;
            };
            const QString uppercase = sample.toUpper();
            if (!isCovered(sample) && isCovered(uppercase))
                sample = uppercase;
            if (!fontMappings.usesGlyphIndexes && !fontMappings.values.isEmpty() &&
                !isCovered(sample)) {
                QVector<uint> printable;
                for (quint32 value : fontMappings.values) {
                    if (value < 0x20 || (value >= 0x7f && value <= 0x9f)) continue;
                    printable.push_back(value);
                    if (printable.size() == 48) break;
                }
                if (!printable.isEmpty())
                    sample = QString::fromUcs4(printable.constData(), printable.size());
            }
            for (quint32 scale = 1; scale <= 4; ++scale) {
                const QImage image = pearegui::renderFont(resource, sample, scale, 8, 0x000000FFu,
                                                          0xFFFFFFFFu, effectiveResourceType);
                if (!image.isNull()) preview.images.push_back(image);
            }
        }
        fontGlyphMapPayload_ = resource.payload();
        fontGlyphMapContext_ = resource.context();
        fontGlyphMapResourceType_ = effectiveResourceType;
        fontGlyphMapUsesGlyphIndexes_ = fontMappings.usesGlyphIndexes;
        fontGlyphMapValues_ = fontMappings.values;
        if (fontGlyphMapValues_.isEmpty() && fontGlyphMapUsesGlyphIndexes_ &&
            fontGlyphCount <= quint64(std::numeric_limits<int>::max())) {
            fontGlyphMapValues_.reserve(int(fontGlyphCount));
            for (quint32 index = 0; index < fontGlyphCount; ++index)
                fontGlyphMapValues_.push_back(index);
        } else if (fontGlyphMapValues_.isEmpty()) {
            quint64 first = 0;
            quint64 last = 0;
            if (pearegui::getUnsigned(resource, PEARE_INFO_FONT_FIRST_CHARACTER, &first,
                                      effectiveResourceType) &&
                pearegui::getUnsigned(resource, PEARE_INFO_FONT_LAST_CHARACTER, &last,
                                      effectiveResourceType) && last >= first &&
                last - first < 0x110000) {
                fontGlyphMapValues_.reserve(int(last - first + 1));
                for (quint64 code = first; code <= last; ++code)
                    fontGlyphMapValues_.push_back(quint32(code));
            }
        }
    }
    if (valid && !metadataOnly && type == QStringLiteral("PE_MODULE") && !tooLargeToDecode) {
        const auto context = resource.context();
        preview.error.clear();
        preview.rawDump = false;
        preview.images.clear();
        preview.pngs.clear();
        preview.texts.clear();
        preview.text =
            QStringLiteral(
                "Loaded PE image\nName: %1\nSize: %2 bytes\n\nExport original preserves the memory "
                "layout.\nExport converted rebuilds a standard PE file layout.")
                .arg(context.identifier)
                .arg(resource.payload().size());
    } else if (valid && !metadataOnly &&
               (!preview.error.isEmpty() || (preview.images.isEmpty() && preview.text.isEmpty()))) {
        preview.images.clear();
        preview.pngs.clear();
        preview.texts.clear();
        if (navigationContainer) {
            // Expandable container resources are navigation nodes.  Showing their
            // raw bytes as a fallback is misleading when an Opener already
            // exposes the contained payloads below them.
            preview.error.clear();
            preview.text.clear();
            preview.rawDump = false;
        } else if (selectedContext.dataSize > kMaxHexPreviewBytes) {
            preview.text = QStringLiteral("Hex preview disabled for resources larger than 1 MiB.");
            preview.rawDump = false;
        } else {
            preview.text = formatRawDump(resource.payload());
            preview.rawDump = true;
        }
    }
    currentPreview_ = preview;
    const bool isFontPreview = isFontResource && preview.images.size() >= 4;
    const bool isIconGroup = type == QStringLiteral("RT_GROUP_ICON");
    const bool interactiveImage = !isIconGroup && !isFontResource && !preview.images.isEmpty();
    QTabWidget* imageTabs = nullptr;
    QWidget* glyphMapHost = contentWidget_;
    QVBoxLayout* glyphMapLayout = layout;
    if (!preview.images.isEmpty())
        contentArea_->setWidgetResizable(isIconGroup || interactiveImage);
    if (isIconGroup && !preview.images.isEmpty()) {
        auto* heading = new QLabel(QStringLiteral("Icon images (%1)").arg(preview.images.size()),
                                   contentWidget_);
        QFont headingFont = heading->font();
        headingFont.setBold(true);
        heading->setFont(headingFont);
        layout->addWidget(heading);

        auto* gridHost = new QWidget(contentWidget_);
        auto* grid = new QGridLayout(gridHost);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(10);
        const int columns = qMax(1, (contentArea_->viewport()->width() - 24) / 184);
        for (int i = 0; i < preview.images.size(); ++i) {
            const QImage& source = preview.images.at(i);
            const Qt::TransformationMode mode = source.width() <= 64 && source.height() <= 64
                ? Qt::FastTransformation : Qt::SmoothTransformation;
            const QImage displayImage = source.scaled(144, 144, Qt::KeepAspectRatio, mode);
            auto* tile = new QWidget(gridHost);
            tile->setObjectName(QStringLiteral("iconImageTile"));
            tile->setStyleSheet(QStringLiteral(
                "QWidget#iconImageTile { background: #f7f9f9; border: 1px solid #dfe6e7; "
                "border-radius: 4px; }"));
            tile->setFixedSize(174, 194);
            auto* tileLayout = new QVBoxLayout(tile);
            tileLayout->setContentsMargins(8, 8, 8, 8);
            tileLayout->setSpacing(6);
            auto* picture = new QToolButton(tile);
            picture->setObjectName(QStringLiteral("previewImageButton"));
            picture->setAutoRaise(true);
            picture->setProperty("previewImageSize", source.size());
            picture->setToolTip(QStringLiteral("Inspect image"));
            picture->setFixedSize(156, 144);
            picture->setIcon(QIcon(QPixmap::fromImage(displayImage)));
            picture->setIconSize(displayImage.size());
            connect(picture, &QToolButton::clicked, this, [this, source] {
                QDialog dialog(this);
                dialog.setObjectName(QStringLiteral("imageInspectorDialog"));
                dialog.setWindowTitle(QStringLiteral("Image - %1 x %2 px").arg(source.width()).arg(source.height()));
                dialog.resize(760, 560);
                auto* body = new QVBoxLayout(&dialog);
                body->addWidget(new ImagePreviewWidget(source, &dialog), 1);
                auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
                connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                body->addWidget(buttons);
                dialog.exec();
            });
            tileLayout->addWidget(picture, 1);
            auto* caption = new QLabel(
                QStringLiteral("%1 x %2 px").arg(source.width()).arg(source.height()), tile);
            caption->setAlignment(Qt::AlignCenter);
            caption->setMinimumHeight(24);
            caption->setTextInteractionFlags(Qt::TextSelectableByMouse);
            tileLayout->addWidget(caption);
            grid->addWidget(tile, i / columns, i % columns, Qt::AlignTop | Qt::AlignLeft);
        }
        layout->addWidget(gridHost);
    } else if (interactiveImage) {
        layout->setAlignment(Qt::Alignment());
        auto* imageView = new ImagePreviewWidget(preview.images, contentWidget_);
        if (!preview.text.isEmpty()) {
            imageTabs = new QTabWidget(contentWidget_);
            imageTabs->setObjectName(QStringLiteral("imagePreviewTabs"));
            imageTabs->setDocumentMode(true);
            imageTabs->addTab(imageView, QStringLiteral("Image"));
            layout->addWidget(imageTabs, 1);
        } else layout->addWidget(imageView, 1);
        contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    } else if (isFontPreview) {
        layout->setAlignment(Qt::Alignment());
        imageTabs = new QTabWidget(contentWidget_);
        imageTabs->setObjectName(QStringLiteral("fontPreviewTabs"));
        imageTabs->setDocumentMode(true);
        imageTabs->addTab(new ImagePreviewWidget(preview.images, imageTabs, true), QStringLiteral("Text sample"));
        auto* glyphArea = new QScrollArea(imageTabs);
        glyphArea->setFrameShape(QFrame::NoFrame);
        glyphArea->setWidgetResizable(true);
        glyphMapHost = new QWidget(glyphArea);
        glyphMapLayout = new QVBoxLayout(glyphMapHost);
        glyphMapLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        glyphArea->setWidget(glyphMapHost);
        imageTabs->addTab(glyphArea, QStringLiteral("Glyph map"));
        connect(imageTabs, &QTabWidget::currentChanged, this, [this](int index) {
            if (index == 1) QTimer::singleShot(0, this, [this] { showFontGlyphMapPage(); });
        });
        layout->addWidget(imageTabs, 1);
        contentArea_->setWidgetResizable(true);
        contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    } else {
        for (int i = 0; i < preview.images.size(); ++i) {
            if (isFontPreview && i < 4) {
                auto* scaleLabel = new QLabel(QStringLiteral("%1x").arg(i + 1), contentWidget_);
                scaleLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
                QFont labelFont = scaleLabel->font();
                labelFont.setBold(true);
                scaleLabel->setFont(labelFont);
                layout->addWidget(scaleLabel, 0, Qt::AlignLeft);
            }
            auto* picture = new QLabel(contentWidget_);
            picture->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            picture->setPixmap(QPixmap::fromImage(preview.images[i]));
            picture->setFixedSize(preview.images[i].size());
            picture->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            layout->addWidget(picture, 0, Qt::AlignTop | Qt::AlignLeft);
        }
    }
    if (isFontResource && !fontGlyphMapValues_.isEmpty()) {
        fontGlyphMapLabel_ = new QLabel(glyphMapHost);
        fontGlyphMapLabel_->setObjectName(QStringLiteral("fontGlyphMapLabel"));
        fontGlyphMapLabel_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        QFont labelFont = fontGlyphMapLabel_->font();
        labelFont.setBold(true);
        fontGlyphMapLabel_->setFont(labelFont);
        glyphMapLayout->addWidget(fontGlyphMapLabel_, 0, Qt::AlignLeft);

        auto* pageControls = new QWidget(glyphMapHost);
        auto* pageLayout = new QHBoxLayout(pageControls);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        pageLayout->setSpacing(6);
        fontGlyphMapPreviousButton_ = new QToolButton(pageControls);
        fontGlyphMapPreviousButton_->setObjectName(QStringLiteral("fontGlyphMapPreviousButton"));
        fontGlyphMapPreviousButton_->setIcon(pearegui::guiIcon(pearegui::GuiIcon::Back));
        fontGlyphMapPreviousButton_->setIconSize(QSize(22, 22));
        fontGlyphMapPreviousButton_->setFixedSize(28, 28);
        fontGlyphMapPreviousButton_->setToolTip(QStringLiteral("Show the previous glyph page"));
        fontGlyphMapPreviousButton_->setEnabled(false);
        fontGlyphMapNextButton_ = new QToolButton(pageControls);
        fontGlyphMapNextButton_->setObjectName(QStringLiteral("fontGlyphMapNextButton"));
        fontGlyphMapNextButton_->setIcon(pearegui::guiIcon(pearegui::GuiIcon::Forward));
        fontGlyphMapNextButton_->setIconSize(QSize(22, 22));
        fontGlyphMapNextButton_->setFixedSize(28, 28);
        fontGlyphMapNextButton_->setToolTip(QStringLiteral("Show the next glyph page"));
        pageLayout->addWidget(fontGlyphMapPreviousButton_);
        pageLayout->addWidget(fontGlyphMapNextButton_);
        pageLayout->addStretch(1);
        glyphMapLayout->addWidget(pageControls);

        fontGlyphMapImageLabel_ = new QLabel(glyphMapHost);
        fontGlyphMapImageLabel_->setObjectName(QStringLiteral("fontGlyphMapImage"));
        fontGlyphMapImageLabel_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        fontGlyphMapImageLabel_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        glyphMapLayout->addWidget(fontGlyphMapImageLabel_, 0, Qt::AlignTop | Qt::AlignLeft);
        connect(fontGlyphMapPreviousButton_, &QToolButton::clicked, this, [this] {
            if (fontGlyphMapPage_ <= 0) return;
            --fontGlyphMapPage_;
            showFontGlyphMapPage();
        });
        connect(fontGlyphMapNextButton_, &QToolButton::clicked, this, [this] {
            const int pageCount = (fontGlyphMapValues_.size() + kFontGlyphMapPageSize - 1) /
                                  kFontGlyphMapPageSize;
            if (fontGlyphMapPage_ + 1 >= pageCount) return;
            ++fontGlyphMapPage_;
            showFontGlyphMapPage();
        });
        showFontGlyphMapPage();
    }
    if (!preview.text.isEmpty()) {
        auto* text = new QPlainTextEdit(contentWidget_);
        text->setReadOnly(true);
        text->setLineWrapMode(QPlainTextEdit::NoWrap);
        text->setFrameShape(QFrame::NoFrame);
        if (preview.rawDump) text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        text->setPlainText(preview.text);
        if (imageTabs) {
            text->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            imageTabs->addTab(text, QStringLiteral("Metadata"));
        } else if (preview.images.isEmpty()) {
            contentArea_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            contentArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            text->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            layout->addWidget(text, 1);
        } else {
            text->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            text->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            text->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            text->setFixedHeight(qMax(1, preview.text.count(QLatin1Char('\n')) + 1) *
                                     text->fontMetrics().lineSpacing() +
                                 16);
            layout->addWidget(text);
        }
    }
    if (preview.images.isEmpty() && preview.text.isEmpty()) {
        auto* label = new QLabel(contentWidget_);
        label->setObjectName(QStringLiteral("resourceSelectionDetails"));
        label->setProperty("previewDeferred", metadataOnly);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        const QString language = item->data(0, LanguageRole).toString();
        QString details = QStringLiteral("Type: %1").arg(displayedType.toHtmlEscaped());
        if (directoryEntry) details += QStringLiteral("<br>Path: %1").arg(detailsPath(item).toHtmlEscaped());
        else details += QStringLiteral("<br>Size: %1 bytes").arg(QString::number(item->data(0, SizeRole).toULongLong()));
        if (hasVisibleLanguage(language))
            details += QStringLiteral("<br>Language: %1").arg(language.toHtmlEscaped());
        if (!fileEntry && !directoryEntry && !navigationContainer)
            details += QStringLiteral("<br>Data address: 0x%1<br>Code page: %2")
                .arg(QString::number(item->data(0, OffsetRole).toULongLong(), 16).toUpper(),
                     QString::number(item->data(0, CodePageRole).toUInt()));
        label->setText(details);
        layout->addWidget(label);
    }
    if (!preview.images.isEmpty()) {
        if (isIconGroup || interactiveImage || isFontPreview)
            contentWidget_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        else
            contentWidget_->adjustSize();
        contentArea_->setWidget(contentWidget_);
    }
    if (valid) {
        const QString ext = pearegui::originalExtension(type, {}, name);
        exportOriginalAction_->setText(QStringLiteral("Extract original (%1)").arg(ext));
        exportOriginalAction_->setEnabled(true);
    }
    exportConvertedMenu_->clear();
    directConvertedExtension_.clear();
    QStringList extensions = valid && !navigationContainer && !metadataOnly && !tooLargeToDecode
        ? resource.convertedExtensions(itemSession) : QStringList();
    if (!preview.pngs.isEmpty()) extensions << QStringLiteral(".png");
    if (!preview.texts.isEmpty()) extensions << QStringLiteral(".txt");
    extensions.removeDuplicates();
    exportConvertedAction_->setEnabled(!extensions.isEmpty());
    if (extensions.size() == 1) {
        directConvertedExtension_ = extensions.first();
        exportConvertedAction_->setMenu(nullptr);
        exportConvertedAction_->setText(
            QStringLiteral("Export converted (%1)").arg(directConvertedExtension_));
    } else {
        exportConvertedAction_->setText(QStringLiteral("Export converted"));
        for (const QString& ext : extensions) {
            QAction* action = exportConvertedMenu_->addAction(
                QStringLiteral("%1 (%2)").arg(ext.mid(1).toUpper(), ext));
            connect(action, &QAction::triggered, this,
                    [this, ext] { exportSelectedConverted(ext); });
        }
        exportConvertedAction_->setMenu(extensions.isEmpty() ? nullptr : exportConvertedMenu_);
    }
    messageLabel_->setText(preview.error.isEmpty() ? displayedType + QStringLiteral(" / ") + name
                                                   : preview.error);
    if (directResource) {
        newFolderAction_->setEnabled(false);
        newFileAction_->setEnabled(false);
        newSymbolicLinkAction_->setEnabled(false);
        newJunctionAction_->setEnabled(false);
        renameAction_->setEnabled(false);
        deleteAction_->setEnabled(false);
        replaceAction_->setEnabled(false);
        exportOriginalAction_->setEnabled(false);
        exportConvertedAction_->setEnabled(!extensions.isEmpty());
        exportAllAction_->setEnabled(false);
        resourceMenu_->setEnabled(!extensions.isEmpty());
    }
    if (localResource) {
        exportOriginalAction_->setEnabled(false);
        exportAllAction_->setEnabled(false);
        resourceMenu_->setEnabled(previewResourceAction_->isEnabled() || !extensions.isEmpty());
    }
}

void MainWindow::testCurrentArchive() {
    if (!currentSession_.isOpen() || archiveTestActive_ || extractionActive_) return;
    QScopedValueRollback<bool> active(archiveTestActive_, true);
    const QString sourcePath = currentFilePath_;
    OpenCredentials credentials;
    credentials.password = currentSession_.password();
    credentials.tibxPrivateKey = currentSession_.tibxPrivateKey();
    credentials.tibxKeyPassphrase = currentSession_.tibxKeyPassphrase();
    QProgressDialog progress(QStringLiteral("Testing archive contents"),
                             QStringLiteral("Cancel"), 0, 0, this);
    progress.setObjectName(QStringLiteral("archiveTestProgress"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    QEventLoop loop;
    size_t completed = 0;
    quint64 testedBytes = 0;
    bool cancelled = false;
    QString testError;
    setProperty("archiveTestUsesWorker", false);
    setProperty("archiveTestInteractivePriority", false);
    auto* worker = QThread::create([&] {
        auto interrupted = [&] {
            if (QThread::currentThread()->isInterruptionRequested()) cancelled = true;
            return cancelled;
        };
        auto require = [&](peare_status status, const QString& operation) {
            if (status == PEARE_STATUS_OK) return true;
            testError = operation + QStringLiteral(": ") + pearegui::statusText(status);
            return false;
        };
        try {
            const bool separateThread = QThread::currentThread() != qApp->thread();
            const bool interactivePriority = QThread::currentThread()->priority() == QThread::NormalPriority;
            QMetaObject::invokeMethod(this, [this, separateThread, interactivePriority] {
                setProperty("archiveTestUsesWorker", separateThread);
                setProperty("archiveTestInteractivePriority", interactivePriority);
            }, Qt::QueuedConnection);
            peare_opener_handle opener = nullptr;
            const auto cleanup = qScopeGuard([&] { if (opener) peare_opener_destroy(opener); });
            if (interrupted() || !require(peare_opener_create(&opener), QStringLiteral("Create test session"))) return;
            QByteArray password = credentials.password.toUtf8();
            const peare_status passwordStatus = peare_opener_set_password(opener,
                credentials.password.isNull() ? nullptr : password.constData());
            password.fill(0);
            if (!require(passwordStatus, QStringLiteral("Set password")) ||
                !require(peare_opener_set_tibx_private_key(opener,
                    reinterpret_cast<const uint8_t*>(credentials.tibxPrivateKey.constData()),
                    size_t(credentials.tibxPrivateKey.size())), QStringLiteral("Set private key")) ||
                !require(peare_opener_set_tibx_key_passphrase(opener,
                    credentials.tibxKeyPassphrase.toUtf8().constData()), QStringLiteral("Set key passphrase")) ||
                interrupted() || !require(peare_opener_open_file(opener, sourcePath.toUtf8().constData()), sourcePath)) return;
            size_t folders = 0, total = 0;
            if (!require(peare_opener_get_folder_count(opener, &folders), QStringLiteral("List folders"))) return;
            for (size_t folder = 0; folder < folders; ++folder) {
                size_t count = 0;
                if (interrupted() || !require(peare_opener_get_resource_count(opener, folder, &count), QStringLiteral("List resources"))) return;
                if (count > std::numeric_limits<size_t>::max() - total) {
                    testError = QStringLiteral("Resource count exceeds the supported range");
                    return;
                }
                total += count;
            }
            QElapsedTimer updates;
            updates.start();
            auto publish = [&](const QString& text) {
                const int maximum = int(std::min(total, size_t(std::numeric_limits<int>::max())));
                const int value = int(std::min(completed, size_t(maximum)));
                QMetaObject::invokeMethod(&progress, [&progress, text, maximum, value] {
                    if (progress.wasCanceled()) return;
                    progress.setLabelText(text);
                    progress.setRange(0, qMax(1, maximum));
                    progress.setValue(value);
                }, Qt::QueuedConnection);
                updates.restart();
            };
            publish(QStringLiteral("Testing archive contents"));
            QByteArray buffer(1024 * 1024, '\0');
            for (size_t folder = 0; folder < folders; ++folder) {
                size_t count = 0;
                if (interrupted() || !require(peare_opener_get_resource_count(opener, folder, &count), QStringLiteral("List resources"))) return;
                for (size_t index = 0; index < count; ++index) {
                    if (interrupted()) return;
                    peare_resource_handle handle = nullptr;
                    if (!require(peare_opener_open_resource_at(opener, folder, index, &handle),
                                 QStringLiteral("Open resource %1").arg(index + 1))) return;
                    pearegui::Resource resource(handle);
                    peare_status status = PEARE_STATUS_OK;
                    const auto context = resource.context(&status);
                    const QString name = context.identifier.isEmpty()
                        ? QStringLiteral("resource %1").arg(index + 1) : context.identifier;
                    if (!require(status, name)) return;
                    quint64 offset = 0;
                    if (!isDirectoryEntryType(context.type)) {
                        size_t read = 0;
                        if (!require(resource.read(0, nullptr, 0, &read), name)) return;
                        while (offset < context.dataSize) {
                            if (interrupted()) return;
                            const size_t capacity = size_t(qMin<quint64>(quint64(buffer.size()), context.dataSize - offset));
                            status = resource.read(offset, buffer.data(), capacity, &read);
                            if (!require(status, QStringLiteral("%1 at byte %2").arg(name, QString::number(offset)))) return;
                            if (!read || read > capacity) {
                                testError = QStringLiteral("%1 at byte %2: invalid read length").arg(name, QString::number(offset));
                                return;
                            }
                            offset += read;
                            testedBytes += read;
                            if (updates.elapsed() >= 100)
                                publish(QStringLiteral("Testing %1 (%2 bytes read)").arg(name, QString::number(offset)));
                        }
                    }
                    ++completed;
                    if (updates.elapsed() >= 100) publish(QStringLiteral("Tested %1").arg(name));
                }
            }
            interrupted();
        } catch (const std::exception& failure) {
            testError = QString::fromLocal8Bit(failure.what());
        } catch (...) {
            testError = QStringLiteral("Unexpected archive test failure");
        }
    });
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    const auto cancellation = connect(&progress, &QProgressDialog::canceled, this, [&] {
        worker->requestInterruption();
        progress.setLabelText(QStringLiteral("Stopping after the current read or container operation..."));
        progress.setCancelButton(nullptr);
        progress.show();
    });
    progress.show();
    worker->start(QThread::NormalPriority);
    loop.exec();
    worker->wait();
    disconnect(cancellation);
    progress.close();
    delete worker;
    setProperty("archiveTestResources", double(completed));
    setProperty("archiveTestBytes", double(testedBytes));
    if (cancelled) {
        messageLabel_->setText(QStringLiteral("Archive test canceled: %1 resources checked").arg(completed));
        statusBar()->showMessage(QStringLiteral("Archive test canceled"), 5000);
        return;
    }
    if (!testError.isEmpty()) {
        messageLabel_->setText(QStringLiteral("Archive test failed: %1").arg(testError));
        QMessageBox::warning(this, QStringLiteral("Archive test failed"), testError);
        return;
    }
    messageLabel_->setText(QStringLiteral("Archive test passed: %1 resources")
                                .arg(QString::number(completed)));
    statusBar()->showMessage(QStringLiteral("Archive test passed"), 8000);
}

QStringList MainWindow::sourceFilesForOutput(QString* error) const {
    error->clear();
    QStringList paths;
    if (!folderMode_ && !currentFilePath_.isEmpty()) paths.append(currentFilePath_);
    if (folderMode_) {
        for (auto* item : treeView_->selectedItems()) {
            const QString path = item->data(0, LocalPathRole).toString();
            if (!path.isEmpty() && !localDirectory(item)) paths.append(path);
        }
    }
    const auto append = [&](const pearegui::Session& session) {
        if (!session.isOpen()) return;
        peare_status status = PEARE_STATUS_OK;
        paths.append(session.sourceFiles(&status));
        if (status != PEARE_STATUS_OK) *error = pearegui::statusText(status);
    };
    append(currentSession_);
    for (const auto& child : childSessions_) append(*child);
    paths.removeDuplicates();
    return paths;
}

bool MainWindow::canWriteExportPath(const QString& path, QString* error) const {
    const auto sources = sourceFilesForOutput(error);
    if (!error->isEmpty()) return false;
    if (path.isEmpty() || path.contains(QChar(0)) || QString::fromUtf8(path.toUtf8()) != path) {
        *error = QStringLiteral("The export path is empty or contains an unsupported character.");
        return false;
    }
    const QString key = pearegui::fileIdentityKey(path);
    for (const QString& source : sources) {
        if (key == pearegui::fileIdentityKey(source)) {
            *error = QStringLiteral("Output would replace a source file.");
            return false;
        }
    }
    QFileInfo parent(path);
    if (parent.isDir()) { *error = QStringLiteral("The export path is a folder."); return false; }
    for (;;) {
        if (parent.isSymLink() || parent.isJunction()) { *error = QStringLiteral("The export path contains a link."); return false; }
        const QString next = parent.absolutePath();
        if (next == parent.absoluteFilePath()) break;
        parent.setFile(next);
    }
    return true;
}

bool MainWindow::writeConvertedToPath(const QByteArray& bytes, const QString& path, QString* error) const {
    if (!canWriteExportPath(path, error)) return false;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size()) {
        *error = output.errorString();
        return false;
    }
    if (!canWriteExportPath(path, error)) { output.cancelWriting(); return false; }
    if (!output.commit()) { *error = output.errorString(); return false; }
    return true;
}

bool MainWindow::writeResourceToPath(const pearegui::Resource& resource,
                                     const QString& path,
                                     QProgressDialog* progress,
                                     QString* error) {
    if (!canWriteExportPath(path, error)) return false;
    return writeResourceFile(resource, path, [progress](const QString& name, quint64 offset, quint64 total) {
        if (!progress) return true;
        if (progress->wasCanceled()) return false;
        progress->setLabelText(QStringLiteral("Extracting %1 (%2 of %3 bytes)")
            .arg(name, QString::number(offset), QString::number(total)));
        if (progress->maximum() > progress->minimum())
            progress->setValue(total ? int(static_cast<long double>(offset) * 100.0L / total) : 100);
        qApp->processEvents();
        return !progress->wasCanceled();
    }, error, [this, path](QString* reason) { return canWriteExportPath(path, reason); });
}

QList<QTreeWidgetItem*> MainWindow::extractionItems() const {
    auto items = treeView_->selectedItems();
    if (items.isEmpty()) {
        if (detailsMode_) {
            for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
                auto* row = detailsView_->topLevelItem(i);
                if (!row->isHidden()) items.append(detailsSourceItem(row));
            }
        } else {
            for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
                items.append(treeView_->topLevelItem(i));
        }
    }
    return items;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (activeLocalLoop_) { cancelLocalTask(); event->ignore(); }
    else if (extractionActive_ || archiveTestActive_) event->ignore();
    else { saveWorkspace(); QMainWindow::closeEvent(event); }
}

void MainWindow::exportSelectedOriginal() {
    if (extractionActive_) return;
    const auto items = extractionItems();
    if (items.isEmpty() || folderMode_ || !currentSession_.isOpen()) return;
    const QFileInfo source(currentFilePath_);
    QStringList recentDestinations;
    if (!workspaceSettingsPath_.isEmpty()) {
        QSettings settings(workspaceSettingsPath_, QSettings::IniFormat);
        recentDestinations = settings.value(QStringLiteral("GUI/extractionDestinations")).toStringList();
    }
    ExtractionDialog dialog(source.absoluteFilePath(), items.size(),
        source.absoluteDir().filePath(source.completeBaseName()), this, recentDestinations);
    if (dialog.exec() != QDialog::Accepted) return;
    const ExtractionOptions options = dialog.options();
    if (!workspaceSettingsPath_.isEmpty()) {
        recentDestinations.removeAll(QDir::toNativeSeparators(options.destination));
        recentDestinations.prepend(QDir::toNativeSeparators(options.destination));
        while (recentDestinations.size() > 10) recentDestinations.removeLast();
        QSettings settings(workspaceSettingsPath_, QSettings::IniFormat);
        settings.setValue(QStringLiteral("GUI/extractionDestinations"), recentDestinations);
    }
    QElapsedTimer elapsed;
    elapsed.start();
    lastExtractionReport_ = extractSelection(options);
    lastExtractionReport_.insert(QStringLiteral("elapsed_ms"), double(elapsed.elapsed()));
    showExtractionReport(lastExtractionReport_);
}

void MainWindow::showExtractionReport(const QJsonObject& report) {
    if (extractionResultsDialog_) {
        extractionResultsDialog_->setObjectName(QStringLiteral("closedExtractionResultsDialog"));
        extractionResultsDialog_->close();
    }
    auto* dialog = new QDialog(this);
    extractionResultsDialog_ = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("extractionResultsDialog"));
    dialog->setWindowTitle(QStringLiteral("Extraction results"));
    dialog->resize(900, 430);
    auto* layout = new QVBoxLayout(dialog);
    const QString summary = QStringLiteral("%1 extracted, %2 skipped, %3 failed%4")
        .arg(report.value(QStringLiteral("extracted")).toInt())
        .arg(report.value(QStringLiteral("skipped")).toInt())
        .arg(report.value(QStringLiteral("failed")).toInt())
        .arg(report.value(QStringLiteral("cancelled")).toBool()
             ? QStringLiteral(" (cancelled)") : QString());
    auto* summaryLabel = new QLabel(summary, dialog);
    summaryLabel->setObjectName(QStringLiteral("extractionResultSummary"));
    summaryLabel->setWordWrap(true);
    layout->addWidget(summaryLabel);
    const QString destination = report.value(QStringLiteral("destination")).toString();
    auto* destinationEdit = new QLineEdit(QDir::toNativeSeparators(destination), dialog);
    destinationEdit->setReadOnly(true);
    destinationEdit->setObjectName(QStringLiteral("extractionResultDestination"));
    layout->addWidget(destinationEdit);
    auto* filter = new QComboBox(dialog);
    filter->setObjectName(QStringLiteral("extractionResultFilter"));
    filter->addItems({QStringLiteral("All results"), QStringLiteral("Failed"), QStringLiteral("Skipped"),
                     QStringLiteral("Extracted"), QStringLiteral("Cancelled")});
    layout->addWidget(filter, 0, Qt::AlignLeft);
    auto* results = new QTreeWidget(dialog);
    results->setObjectName(QStringLiteral("extractionResultList"));
    results->setRootIsDecorated(false);
    results->setUniformRowHeights(true);
    results->setAlternatingRowColors(true);
    results->setHeaderLabels({QStringLiteral("Status"), QStringLiteral("Output path"), QStringLiteral("Error")});
    results->header()->setStretchLastSection(false);
    results->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    results->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    results->header()->setSectionResizeMode(2, QHeaderView::Interactive);
    results->setColumnWidth(2, 250);
    QStringList lines;
    for (const auto& entry : report.value(QStringLiteral("files")).toArray()) {
        const auto record = entry.toObject();
        const QString status = record.value(QStringLiteral("status")).toString();
        const QString path = record.value(QStringLiteral("path")).toString();
        const QString error = record.value(QStringLiteral("error")).toString();
        QString displayPath = QFileInfo(path).isAbsolute() ? QDir(destination).relativeFilePath(path) : path;
        if (displayPath.startsWith(QStringLiteral("../"))) displayPath = path;
        auto* row = new QTreeWidgetItem(results, {status, QDir::toNativeSeparators(displayPath), error});
        row->setToolTip(1, QDir::toNativeSeparators(path));
        row->setToolTip(2, error);
        row->setIcon(1, pearegui::fileTypeIcon(path));
        lines << status + QLatin1Char('\t') + path + QLatin1Char('\t') + error;
    }
    layout->addWidget(results, 1);
    connect(filter, QOverload<int>::of(&QComboBox::currentIndexChanged), dialog, [filter, results](int index) {
        for (int i = 0; i < results->topLevelItemCount(); ++i) {
            auto* row = results->topLevelItem(i);
            row->setHidden(index != 0 && row->text(0) != filter->currentText());
        }
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    auto* openDestination = buttons->addButton(QStringLiteral("Open destination"), QDialogButtonBox::ActionRole);
    openDestination->setIcon(guiIcon(GuiIcon::OpenFolder));
    openDestination->setEnabled(QFileInfo(destination).isDir());
    connect(openDestination, &QPushButton::clicked, dialog, [destination] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(destination));
    });
    auto* copyReport = buttons->addButton(QStringLiteral("Copy report"), QDialogButtonBox::ActionRole);
    copyReport->setObjectName(QStringLiteral("copyExtractionReport"));
    connect(copyReport, &QPushButton::clicked, dialog, [summary, destination, lines] {
        QApplication::clipboard()->setText(summary + QLatin1Char('\n') + destination + QLatin1Char('\n') + lines.join(QLatin1Char('\n')));
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(buttons);
    dialog->show();
    statusBar()->showMessage(summary, 10000);
}

bool MainWindow::runOffscreenSelectionScenario(const QString& archivePath,
                                               const QJsonObject& scenario,
                                               const QString& reportPath,
                                               const QString& screenshotPath, QString* error) {
    auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const QString operation = scenario.value(QStringLiteral("operation")).toString();
    if (operation == QStringLiteral("listing_error") || operation == QStringLiteral("open_error") ||
        operation == QStringLiteral("local_listing_error") || operation == QStringLiteral("refresh") ||
        operation == QStringLiteral("local_loading") || operation == QStringLiteral("archive_loading") ||
        operation == QStringLiteral("metadata_open") || operation == QStringLiteral("source_loading") ||
        operation == QStringLiteral("selection_summary") || operation == QStringLiteral("create_dialog")) {
        resize(qMax(900, scenario.value(QStringLiteral("width")).toInt(1280)),
            qMax(560, scenario.value(QStringLiteral("height")).toInt(800)));
        show();
        qApp->processEvents();
    }
    if (operation == QStringLiteral("callback_write")) {
        struct FaultSource {
            QFile file;
            std::mutex mutex;
            qint64 failAfter = -1;
            quint64 delivered = 0;
            bool armed = false;
            bool failed = false;
            static peare_status read(void* context, uint64_t offset, uint8_t* buffer,
                                     size_t capacity, size_t* count) {
                auto* source = static_cast<FaultSource*>(context);
                const std::lock_guard<std::mutex> lock(source->mutex);
                *count = 0;
                if (source->armed && source->failAfter >= 0 &&
                    source->delivered >= quint64(source->failAfter)) {
                    source->failed = true;
                    return PEARE_STATUS_INTEGRITY_FAILED;
                }
                if (!source->file.seek(qint64(offset))) return PEARE_STATUS_OPEN_FAILED;
                const qint64 got = source->file.read(reinterpret_cast<char*>(buffer), qint64(capacity));
                if (got < 0) return PEARE_STATUS_OPEN_FAILED;
                *count = size_t(got);
                if (source->armed) source->delivered += quint64(got);
                return PEARE_STATUS_OK;
            }
        } input;
        input.file.setFileName(archivePath);
        if (!input.file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Cannot open callback input"));
        peare_source_handle source = nullptr;
        peare_opener_handle opener = nullptr;
        const auto cleanup = qScopeGuard([&] {
            if (opener) peare_opener_destroy(opener);
            if (source) peare_source_destroy(source);
        });
        if (peare_source_create_callback(quint64(input.file.size()), QFileInfo(archivePath).fileName().toUtf8().constData(),
                &input, &FaultSource::read, nullptr, &source) != PEARE_STATUS_OK ||
            peare_opener_create(&opener) != PEARE_STATUS_OK ||
            peare_opener_open(opener, source) != PEARE_STATUS_OK)
            return fail(QStringLiteral("Cannot open callback source through the public ABI"));
        pearegui::Resource resource;
        pearegui::Resource probe;
        size_t folders = 0;
        if (peare_opener_get_folder_count(opener, &folders) != PEARE_STATUS_OK)
            return fail(QStringLiteral("Cannot enumerate callback folders"));
        for (size_t folder = 0; folder < folders; ++folder) {
            size_t entries = 0;
            if (peare_opener_get_resource_count(opener, folder, &entries) != PEARE_STATUS_OK)
                return fail(QStringLiteral("Cannot enumerate callback resources"));
            for (size_t index = 0; index < entries; ++index) {
                peare_resource_handle handle = nullptr;
                if (peare_opener_open_resource_at(opener, folder, index, &handle) != PEARE_STATUS_OK)
                    return fail(QStringLiteral("Cannot open callback resource"));
                pearegui::Resource candidate(handle);
                peare_status status = PEARE_STATUS_OK;
                const auto context = candidate.context(&status);
                if (status != PEARE_STATUS_OK) return fail(pearegui::statusText(status));
                if (context.identifier == scenario.value(QStringLiteral("resource")).toString())
                    resource = std::move(candidate);
                else if (context.dataSize && !probe.isValid()) probe = std::move(candidate);
            }
        }
        if (!resource.isValid()) return fail(QStringLiteral("Callback resource was not found"));
        input.armed = true;
        input.failAfter = qint64(scenario.value(QStringLiteral("fail_after")).toDouble(-1));
        if (scenario.value(QStringLiteral("invalidate_first")).toBool()) {
            char byte = 0;
            size_t count = 0;
            if (!probe.isValid() || probe.read(0, &byte, 1, &count) != PEARE_STATUS_INTEGRITY_FAILED)
                return fail(QStringLiteral("The callback fault did not invalidate the source"));
        }
        QString writeError;
        const QString target = scenario.value(QStringLiteral("destination")).toString();
        const bool written = scenario.value(QStringLiteral("reject_commit")).toBool()
            ? writeResourceFile(resource, target, ExtractionProgress(), &writeError, [](QString* reason) {
                *reason = QStringLiteral("Source validation failed");
                return false;
            }) : writeResourceToPath(resource, target, nullptr, &writeError);
        const QJsonObject report{{QStringLiteral("written"), written}, {QStringLiteral("error"), writeError},
            {QStringLiteral("fault_triggered"), input.failed}, {QStringLiteral("delivered"), double(input.delivered)}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    if (operation == QStringLiteral("source_loading")) {
        const QString phase = scenario.value(QStringLiteral("phase")).toString(QStringLiteral("source-open"));
        const QString inside = scenario.value(QStringLiteral("inside")).toString();
        if (phase != QStringLiteral("source-open") && phase != QStringLiteral("writer-probe") && phase != QStringLiteral("nested-open"))
            return fail(QStringLiteral("Unknown source task phase"));
        if ((phase == QStringLiteral("nested-open")) != !inside.isEmpty())
            return fail(QStringLiteral("Nested task tests require a container path"));
        const QString action = scenario.value(QStringLiteral("action")).toString();
        const auto resetBarrier = qScopeGuard([this] { offscreenSourceTaskBarrier_ = {}; });
        QJsonArray cycles;
        int passwordDialogs = 0;
        int answerIndex = 0;
        const auto answers = scenario.value(QStringLiteral("password_answers")).toArray();
        QTimer credentialsTimer;
        connect(&credentialsTimer, &QTimer::timeout, this, [&] {
            if (auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                ++passwordDialogs;
                if (answerIndex < answers.size()) {
                    input->setTextValue(answers.at(answerIndex++).toString());
                    input->accept();
                } else input->reject();
            }
        });
        credentialsTimer.start(1);
        auto snapshot = [&] {
            QStringList names;
            for (int index = 0; index < treeView_->topLevelItemCount(); ++index)
                names.append(treeView_->topLevelItem(index)->text(0));
            names.sort();
            QJsonObject result{{QStringLiteral("source"), currentFilePath_},
                {QStringLiteral("names"), QJsonArray::fromStringList(names)},
                {QStringLiteral("open"), currentSession_.isOpen()}, {QStringLiteral("local"), folderMode_},
                {QStringLiteral("details"), detailsMode_}, {QStringLiteral("can_add"), addFilesAction_->isEnabled()},
                {QStringLiteral("capabilities"), double(sourceWriterCapabilities_)},
                {QStringLiteral("error"), sourceListingError_}, {QStringLiteral("summary"), statusSummaryLabel_->text()},
                {QStringLiteral("error_panels"), contentWidget_->findChildren<QLabel*>(QStringLiteral("listingErrorDetails")).size()}};
            if (!inside.isEmpty() && currentFilePath_ == QFileInfo(archivePath).absoluteFilePath()) {
                auto* item = findDetailsPath(inside);
                if (item) {
                    QStringList names;
                    for (int index = 0; index < item->childCount(); ++index)
                        if (!item->child(index)->data(0, PlaceholderRole).toBool()) names.append(item->child(index)->text(0));
                    names.sort();
                    result.insert(QStringLiteral("scope_names"), QJsonArray::fromStringList(names));
                    result.insert(QStringLiteral("scope_open"), item->data(0, ChildSessionRole).isValid());
                    result.insert(QStringLiteral("scope_pending"), item->data(0, PendingRole).toBool());
                    result.insert(QStringLiteral("scope_error"), item->data(0, ExpansionErrorRole).toString());
                }
            }
            return result;
        };
        for (int cycle = 0; cycle < qBound(1, scenario.value(QStringLiteral("cycles")).toInt(1), 4); ++cycle) {
            setDetailsMode(scenario.value(QStringLiteral("view")).toString() != QStringLiteral("tree"));
            const auto gate = std::make_shared<QSemaphore>();
            const auto ready = std::make_shared<QSemaphore>();
            // Hold only the result publication boundary, after the real ABI operation.
            const std::function<void(const QString&)> barrier = [gate, ready, phase](const QString& stage) {
                if (stage == phase) { ready->release(); gate->acquire(); }
            };
            offscreenSourceTaskBarrier_ = inside.isEmpty() ? barrier : std::function<void(const QString&)>();
            const auto release = qScopeGuard([gate] { gate->release(); });
            bool acted = false;
            bool usedWorker = false;
            bool loadingStatus = false;
            bool metadataChanged = false;
            bool interactivePriority = false;
            int beats = 0;
            int readyTicks = 0;
            QJsonObject beforeAction;
            QTimer observer;
            connect(&observer, &QTimer::timeout, this, [&] {
                ++beats;
                if (!ready->available() || !activeLocalProgress_ ||
                    activeLocalProgress_->property("listingPhase").toString() != phase || ++readyTicks < 3) return;
                observer.stop();
                acted = true;
                usedWorker = activeLocalThread_ && activeLocalThread_->isRunning() &&
                    activeLocalThread_ != QThread::currentThread();
                interactivePriority = activeLocalThread_ && activeLocalThread_->priority() == QThread::NormalPriority;
                loadingStatus = statusSummaryLabel_->text() == (phase == QStringLiteral("source-open")
                    ? QStringLiteral("Opening source...") : phase == QStringLiteral("nested-open")
                    ? QStringLiteral("Opening nested container...") : QStringLiteral("Checking operations..."));
                beforeAction = snapshot();
                offscreenSourceTaskBarrier_ = {};
                if (action == QStringLiteral("change")) {
                    const QString temporary = QFileInfo(QDir::current().filePath(QStringLiteral("tmp"))).canonicalFilePath();
                    const QString source = QFileInfo(archivePath).canonicalFilePath();
                    QFile file(archivePath);
                    metadataChanged = !temporary.isEmpty() && source.startsWith(temporary + QLatin1Char('/'), Qt::CaseInsensitive) &&
                        file.open(QIODevice::ReadWrite) && file.setFileTime(sourceModifiedAtOpen_.addSecs(2), QFileDevice::FileModificationTime);
                }
                if (action == QStringLiteral("mode")) setDetailsMode(!detailsMode_);
                else if (action == QStringLiteral("cancel")) {
                    if (auto* button = activeLocalProgress_->findChild<QPushButton*>()) button->click();
                }
                gate->release();
                if (action == QStringLiteral("switch"))
                    openFilePath(scenario.value(QStringLiteral("replacement")).toString());
            });
            if (inside.isEmpty()) observer.start(1);
            if (qEnvironmentVariableIsSet("PEARE_GUI_TEST_PASSWORD"))
                openFilePath(archivePath, QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD")));
            else openFilePath(archivePath);
            if (!inside.isEmpty()) {
                auto* item = findDetailsPath(inside);
                if (!item || !item->data(0, PendingRole).toBool()) return fail(QStringLiteral("An unopened nested container is required"));
                selectResourceItem(item);
                offscreenSourceTaskBarrier_ = barrier;
                observer.start(1);
                if (detailsMode_) navigateDetailsTo(item);
                else item->setExpanded(true);
            }
            observer.stop();
            offscreenSourceTaskBarrier_ = {};
            gate->release();
            const auto after = snapshot();
            for (const auto& worker : localThreads_) if (worker) worker->wait();
            qApp->processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            const bool stable = after == snapshot();
            QJsonObject row{{QStringLiteral("acted"), acted}, {QStringLiteral("used_worker"), usedWorker},
                {QStringLiteral("interactive_priority"), interactivePriority},
                {QStringLiteral("metadata_changed"), metadataChanged},
                {QStringLiteral("gate_controlled"), true}, {QStringLiteral("loading_status"), loadingStatus},
                {QStringLiteral("gui_heartbeats"), beats}, {QStringLiteral("before_action"), beforeAction},
                {QStringLiteral("after"), after}, {QStringLiteral("stable_after_workers"), stable},
                {QStringLiteral("live_workers"), int(std::count_if(localThreads_.begin(), localThreads_.end(),
                    [](const QPointer<QThread>& worker) { return !worker.isNull(); }))},
                {QStringLiteral("progress_dialogs"), findChildren<QProgressDialog*>().size()}};
            const QString previewPath = scenario.value(QStringLiteral("preview_path")).toString();
            if (!previewPath.isEmpty() && action.isEmpty()) {
                auto* item = findDetailsPath(previewPath);
                if (!item) return fail(QStringLiteral("The nested preview entry was not found"));
                selectResourceItem(item);
                row.insert(QStringLiteral("preview_deferred"), selectedFileEntryPreviewDeferred());
                previewResourceAction_->trigger();
                row.insert(QStringLiteral("preview_text"), currentPreview_.text);
            }
            if (scenario.value(QStringLiteral("retry")).toBool()) {
                refreshSourceAction_->trigger();
                row.insert(QStringLiteral("retry"), snapshot());
            }
            cycles.append(row);
        }
        credentialsTimer.stop();
        QFile output(reportPath);
        const QJsonObject report{{QStringLiteral("cycles"), cycles}, {QStringLiteral("password_dialogs"), passwordDialogs},
            {QStringLiteral("modal"), QApplication::activeModalWidget() != nullptr}};
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (operation == QStringLiteral("local_loading") || operation == QStringLiteral("archive_loading")) {
        const bool archiveLoading = operation == QStringLiteral("archive_loading");
        if (!archiveLoading && !QFileInfo(archivePath).isDir()) return fail(QStringLiteral("A local folder is required"));
        const QString inside = scenario.value(QStringLiteral("inside")).toString();
        setDetailsMode(scenario.value(QStringLiteral("view")).toString() != QStringLiteral("tree"));
        const QString preload = scenario.value(QStringLiteral("preload_directory")).toString();
        if (!preload.isEmpty()) {
            setDetailsMode(false);
            openFolderPath(archivePath);
            auto* directory = findDetailsPath(preload);
            if (!directory) return fail(QStringLiteral("The preloaded folder was not found"));
            expandContainerItem(directory);
            treeView_->setCurrentItem(directory);
        }
        const QString action = scenario.value(QStringLiteral("action")).toString();
        const QString phase = scenario.value(QStringLiteral("phase")).toString();
        const QString destination = scenario.value(QStringLiteral("destination")).toString();
        bool acted = false;
        bool usedWorker = false;
        bool loadingStatus = false;
        bool switched = false;
        bool deferredIcons = false;
        bool armed = inside.isEmpty();
        quint64 taskAtAction = 0;
        int heartbeats = 0;
        int largestBatch = 0;
        int batches = 0;
        qint64 lastBeat = 0;
        qint64 maximumGap = 0;
        int stageHeartbeats = 0;
        QJsonArray stages;
        offscreenBrowserStage_ = [&](const QString& stage, qint64 duration, int rows) {
            stages.append(QJsonObject{{QStringLiteral("stage"), stage}, {QStringLiteral("elapsed_ms"), double(duration)},
                {QStringLiteral("rows"), rows}, {QStringLiteral("gui_heartbeats"), heartbeats - stageHeartbeats}});
            stageHeartbeats = heartbeats;
        };
        const auto resetStages = qScopeGuard([this] { offscreenBrowserStage_ = {}; });
        QElapsedTimer elapsed;
        elapsed.start();
        QTimer monitor;
        const auto inserted = connect(treeView_->model(), &QAbstractItemModel::rowsInserted, this,
            [&](const QModelIndex& parent, int first, int last) {
                if (archiveLoading || !parent.isValid()) { ++batches; largestBatch = qMax(largestBatch, last - first + 1); }
            });
        connect(&monitor, &QTimer::timeout, this, [&] {
            const qint64 now = elapsed.elapsed();
            maximumGap = qMax(maximumGap, now - lastBeat);
            lastBeat = now;
            ++heartbeats;
            usedWorker = usedWorker || (activeLocalThread_ && activeLocalThread_->isRunning());
            loadingStatus = loadingStatus || statusSummaryLabel_->text().startsWith(QStringLiteral("Loading "));
            const int rows = phase == QStringLiteral("details") ? detailsView_->topLevelItemCount()
                : activeLocalParent_ ? activeLocalParent_->childCount() : treeView_->topLevelItemCount();
            const bool archiveReady = activeLocalProgress_ && activeLocalProgress_->property("listingPhase").toString() == phase &&
                rows >= scenario.value(QStringLiteral("after_rows")).toInt() &&
                (inside.isEmpty() || activeLocalParent_ != nullptr);
            const bool ready = armed && activeLocalLoop_ && (archiveLoading ? archiveReady : phase == QStringLiteral("worker")
                ? activeLocalThread_ && activeLocalThread_->isRunning()
                : preload.isEmpty() ? treeView_->topLevelItemCount() > 0 : detailsView_->topLevelItemCount() > 0);
            if (acted || !ready || action.isEmpty()) return;
            acted = true;
            taskAtAction = property("listingTaskCount").toULongLong();
            if (scenario.value(QStringLiteral("defer_icons")).toBool()) {
                refreshConfiguredIcons();
                deferredIcons = deferredIcons || pendingIconRefresh_;
            }
            const QString progressImage = scenario.value(QStringLiteral("progress_screenshot")).toString();
            if (activeLocalProgress_ && !progressImage.isEmpty()) activeLocalProgress_->grab().save(progressImage, "PNG");
            if (action == QStringLiteral("switch")) {
                openFilePath(destination);
                switched = currentFilePath_ == QFileInfo(destination).absoluteFilePath();
            } else if (action == QStringLiteral("mode")) {
                setDetailsMode(!detailsMode_);
            } else if (activeLocalProgress_) {
                if (auto* cancel = activeLocalProgress_->findChild<QPushButton*>()) cancel->click();
            }
        });
        monitor.start(1);
        const int cycles = qBound(1, scenario.value(QStringLiteral("cycles")).toInt(1), 16);
        for (int cycle = 0; cycle < cycles; ++cycle) {
            if (archiveLoading) {
                armed = false;
                setDetailsMode(scenario.value(QStringLiteral("view")).toString() != QStringLiteral("tree"));
            }
            acted = false;
            if (archiveLoading) {
                const bool refreshing = scenario.value(QStringLiteral("refreshing")).toBool();
                armed = !refreshing && inside.isEmpty();
                openFilePath(archivePath);
                if (!inside.isEmpty()) {
                    auto* item = findDetailsPath(inside);
                    if (!item) return fail(QStringLiteral("The nested test container was not found"));
                    treeView_->setCurrentItem(item);
                    armed = !refreshing;
                    navigateDetailsTo(item, false);
                }
                if (refreshing) { armed = true; refreshSourceAction_->trigger(); }
            } else if (preload.isEmpty()) openFolderPath(archivePath);
            else setDetailsMode(true);
        }
        monitor.stop();
        const quint64 tasksAfterAction = acted ? property("listingTaskCount").toULongLong() - taskAtAction : 0;
        disconnect(inserted);
        maximumGap = qMax(maximumGap, elapsed.elapsed() - lastBeat);
        const qint64 readyMs = elapsed.elapsed();
        qApp->processEvents();
        QJsonArray names;
        for (int index = 0; index < treeView_->topLevelItemCount(); ++index)
            names.append(treeView_->topLevelItem(index)->text(0));
        const QString summary = statusSummaryLabel_->text();
        const QString summaryError = statusSummaryLabel_->toolTip();
        const int errorPanels = contentWidget_->findChildren<QLabel*>(QStringLiteral("listingErrorDetails")).size();
        const QString source = currentFilePath_;
        const QString address = addressEdit_->text();
        const int detailCount = detailsView_->topLevelItemCount();
        const int scopeCount = currentDetailsLocation_ ? currentDetailsLocation_->childCount() : treeView_->topLevelItemCount();
        const auto captureScopeNames = [this] {
            QJsonArray entries;
            const int count = currentDetailsLocation_ ? currentDetailsLocation_->childCount() : treeView_->topLevelItemCount();
            for (int index = 0; index < count; ++index)
                entries.append((currentDetailsLocation_ ? currentDetailsLocation_->child(index) : treeView_->topLevelItem(index))->text(0));
            return entries;
        };
        const QJsonArray scopeNames = captureScopeNames();
        QJsonArray recoveredNames;
        QJsonObject completeExport;
        const QString exportPath = scenario.value(QStringLiteral("export_after_stop")).toString();
        if (!exportPath.isEmpty()) {
            exportAllResourcesToDirectory(exportPath);
            completeExport = lastExtractionReport_;
        }
        int recovered = -1;
        int recoveredDetails = -1;
        if (scenario.value(QStringLiteral("retry")).toBool()) {
            refreshSourceAction_->trigger();
            if (archiveLoading) {
                setDetailsMode(true);
                if (!inside.isEmpty()) {
                    auto* item = findDetailsPath(inside);
                    if (!item) return fail(QStringLiteral("The refreshed container was not found"));
                    if (currentDetailsLocation_ != item) navigateDetailsTo(item, false);
                }
            }
            recovered = treeView_->topLevelItemCount();
            recoveredDetails = detailsView_->topLevelItemCount();
            recoveredNames = captureScopeNames();
        }
        // Drain finished worker ownership before counting retained UI objects.
        for (const auto& thread : localThreads_) if (thread) thread->wait();
        qApp->processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QJsonArray finalNames;
        for (int index = 0; index < treeView_->topLevelItemCount(); ++index)
            finalNames.append(treeView_->topLevelItem(index)->text(0));
        const QJsonObject report{{QStringLiteral("acted"), acted}, {QStringLiteral("used_worker"), usedWorker},
            {QStringLiteral("stages"), stages},
            {QStringLiteral("loading_status"), loadingStatus}, {QStringLiteral("switched"), switched},
            {QStringLiteral("gui_heartbeats"), heartbeats}, {QStringLiteral("maximum_gap_ms"), double(maximumGap)},
            {QStringLiteral("ready_ms"), double(readyMs)}, {QStringLiteral("largest_batch"), largestBatch},
            {QStringLiteral("insert_batches"), batches}, {QStringLiteral("names"), names},
            {QStringLiteral("summary"), summary}, {QStringLiteral("summary_error"), summaryError},
            {QStringLiteral("error_panels"), errorPanels},
            {QStringLiteral("complete_export"), completeExport},
            {QStringLiteral("source"), source}, {QStringLiteral("address"), address},
            {QStringLiteral("details_count"), detailCount}, {QStringLiteral("recovered_count"), recovered},
            {QStringLiteral("scope_count"), scopeCount},
            {QStringLiteral("scope_names"), scopeNames}, {QStringLiteral("recovered_scope_names"), recoveredNames},
            {QStringLiteral("recovered_details_count"), recoveredDetails},
            {QStringLiteral("recovered_error"), statusSummaryLabel_->toolTip()},
            {QStringLiteral("stable_after_workers"), source == currentFilePath_ &&
                (recovered < 0 ? finalNames == names : finalNames.size() == recovered)},
            {QStringLiteral("icons_deferred"), deferredIcons},
            {QStringLiteral("icons_still_pending"), pendingIconRefresh_},
            {QStringLiteral("tasks_after_action"), double(tasksAfterAction)},
            {QStringLiteral("live_workers"), int(std::count_if(localThreads_.begin(), localThreads_.end(),
                [](const QPointer<QThread>& thread) { return !thread.isNull(); }))},
            {QStringLiteral("progress_dialogs"), findChildren<QProgressDialog*>().size()},
            {QStringLiteral("local_loop_active"), !activeLocalLoop_.isNull()}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    const bool contextOnly = operation == QStringLiteral("context_menu") || operation == QStringLiteral("local_listing_error") ||
        operation == QStringLiteral("refresh") || operation == QStringLiteral("selection_summary") ||
        operation == QStringLiteral("create_dialog") || operation == QStringLiteral("converted_target");
    const quint64 payloadRequestsBeforeOpen = pearegui::fullPayloadRequestCount();
    if (qEnvironmentVariableIsSet("PEARE_GUI_TEST_PASSWORD"))
        openFilePath(archivePath, QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD")));
    else openFilePath(archivePath);
    if (operation == QStringLiteral("open_error")) {
        updateStatusSummary();
        qApp->processEvents();
        const auto* details = contentWidget_->findChild<QLabel*>(QStringLiteral("listingErrorDetails"));
        const QJsonObject report{{QStringLiteral("open"), currentSession_.isOpen()},
            {QStringLiteral("summary"), statusSummaryLabel_->text()},
            {QStringLiteral("summary_error"), statusSummaryLabel_->toolTip()},
            {QStringLiteral("preview_error"), details ? details->text() : QString()},
            {QStringLiteral("modal"), QApplication::activeModalWidget() != nullptr}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (!contextOnly && sourceFormatLabel_->text() == QStringLiteral("Unknown"))
        return fail(QStringLiteral("The source format label is missing"));
    setDetailsMode(scenario.value(QStringLiteral("view")).toString() != QStringLiteral("tree"));
    if (operation == QStringLiteral("local_icon_refresh")) {
        if (!folderMode_) return fail(QStringLiteral("Local icon refresh requires a folder"));
        const QString relative = scenario.value(QStringLiteral("inside")).toString();
        auto* target = relative.isEmpty() ? nullptr : findDetailsPath(relative);
        if (!relative.isEmpty() && !target) return fail(QStringLiteral("The icon test folder was not found"));
        if (target) expandContainerItem(target);
        const int pendingBefore = int(pendingEmbeddedIconItems_.size());
        if (!pendingBefore) return fail(QStringLiteral("The icon refresh test requires pending icons"));
        for (int pass = 0; pass < 3; ++pass) {
            refreshLocalDirectory(target);
            QSet<QTreeWidgetItem*> live;
            QTreeWidgetItemIterator iterator(treeView_);
            while (*iterator) { live.insert(*iterator); ++iterator; }
            QSet<QTreeWidgetItem*> queued;
            for (auto* item : pendingEmbeddedIconItems_) {
                if (!live.contains(item) || queued.contains(item))
                    return fail(QStringLiteral("The icon queue contains a deleted or duplicate row"));
                queued.insert(item);
            }
        }
        const QJsonObject report{{QStringLiteral("pending_before"), pendingBefore},
            {QStringLiteral("pending_after"), int(pendingEmbeddedIconItems_.size())},
            {QStringLiteral("queue_valid"), true}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    if (operation == QStringLiteral("create_dialog")) {
        QJsonObject report;
        QString probeError;
        const QString sourceBefore = currentFilePath_;
        {
            const QSignalBlocker blocker(treeView_);
            treeView_->clearSelection();
            for (const auto& path : scenario.value(QStringLiteral("prefill")).toArray()) {
                auto* item = findDetailsPath(path.toString());
                if (!item) return fail(QStringLiteral("Creation input selection was not found"));
                item->setSelected(true);
            }
        }
        int heartbeats = 0;
        QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, this, [&] {
            if (auto* progress = findChild<QProgressDialog*>(QStringLiteral("archiveCreationProgress")))
                if (progress->isVisible()) ++heartbeats;
        });
        heartbeat.start(0);
        const bool previousOffscreen = offscreenWriterScenario_;
        const auto restoreOffscreen = qScopeGuard([&] { offscreenWriterScenario_ = previousOffscreen; });
        offscreenWriterError_.clear();
        QTimer::singleShot(0, this, [&] {
            auto* base = findChild<QDialog*>(QStringLiteral("archiveCreationDialog"));
            if (!base) { probeError = QStringLiteral("The creation dialog did not open"); return; }
            auto* dialog = static_cast<ArchiveCreationDialog*>(base);
            dialog->resize(qMax(520, scenario.value(QStringLiteral("dialog_width")).toInt(740)), 480);
            auto* formats = dialog->findChild<QComboBox*>(QStringLiteral("createFormatSelector"));
            auto* variants = dialog->findChild<QComboBox*>(QStringLiteral("createVariantSelector"));
            auto* filesystems = dialog->findChild<QComboBox*>(QStringLiteral("createFilesystemSelector"));
            auto* path = dialog->findChild<QLineEdit*>(QStringLiteral("createDestinationPath"));
            auto* files = dialog->findChild<QTreeWidget*>(QStringLiteral("createSourceFiles"));
            auto* encryption = dialog->findChild<QCheckBox*>(QStringLiteral("createEncryption"));
            auto* password = dialog->findChild<QLineEdit*>(QStringLiteral("createPassword"));
            auto* confirmation = dialog->findChild<QLineEdit*>(QStringLiteral("createPasswordConfirmation"));
            auto* showPassword = dialog->findChild<QCheckBox*>(QStringLiteral("showCreatePassword"));
            auto* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("createArchiveButtons"));
            auto* save = buttons->button(QDialogButtonBox::Save);
            auto snapshot = [&] {
                return QJsonObject{{QStringLiteral("destination"), dialog->options().destination},
                    {QStringLiteral("valid"), save->isEnabled()},
                    {QStringLiteral("status"), dialog->findChild<QLabel*>(QStringLiteral("createDestinationStatus"))->text()},
                    {QStringLiteral("encrypt"), encryption->isChecked()},
                    {QStringLiteral("encryption_enabled"), encryption->isEnabled()},
                    {QStringLiteral("password_empty"), password->text().isEmpty()},
                    {QStringLiteral("confirmation_empty"), confirmation->text().isEmpty()},
                    {QStringLiteral("password_masked"), password->echoMode() == QLineEdit::Password},
                    {QStringLiteral("confirmation_masked"), confirmation->echoMode() == QLineEdit::Password},
                    {QStringLiteral("password_enabled"), password->isEnabled()},
                    {QStringLiteral("password_visible"), password->isVisible()},
                    {QStringLiteral("security_method"), dialog->findChild<QLabel*>(QStringLiteral("createEncryptionMethod"))->text()},
                    {QStringLiteral("folder_input_enabled"), dialog->findChild<QToolButton*>(QStringLiteral("addCreateFolder"))->isEnabled()},
                    {QStringLiteral("sources"), files->topLevelItemCount()}};
            };
            report.insert(QStringLiteral("initial"), snapshot());
            QStringList inputs;
            for (const auto& input : scenario.value(QStringLiteral("sources")).toArray()) inputs.append(input.toString());
            dialog->addSources(inputs);
            path->setText(scenario.value(QStringLiteral("destination")).toString());
            if (scenario.value(QStringLiteral("catalogue")).toBool()) {
                QJsonArray catalogue;
                for (int i = 0; i < formats->count(); ++i) {
                    formats->setCurrentIndex(i);
                    QJsonArray variantIds, filesystemIds;
                    for (int j = 0; j < variants->count(); ++j) variantIds.append(variants->itemData(j).toString());
                    for (int j = 0; j < filesystems->count(); ++j) filesystemIds.append(filesystems->itemData(j).toString());
                    catalogue.append(QJsonObject{{QStringLiteral("id"), formats->currentData().toString()},
                        {QStringLiteral("extension"), formats->currentData(Qt::UserRole + 1).toString()},
                        {QStringLiteral("variants"), variantIds}, {QStringLiteral("filesystems"), filesystemIds},
                        {QStringLiteral("filesystem_visible"), filesystems->isVisible()},
                        {QStringLiteral("destination"), dialog->options().destination}});
                }
                report.insert(QStringLiteral("catalogue"), catalogue);
            }
            const int formatIndex = formats->findData(scenario.value(QStringLiteral("format")).toString(QStringLiteral("zip")));
            if (formatIndex < 0) { probeError = QStringLiteral("Creation format is missing"); dialog->reject(); return; }
            formats->setCurrentIndex(formatIndex);
            if (scenario.contains(QStringLiteral("variant"))) {
                const int index = variants->findData(scenario.value(QStringLiteral("variant")).toString());
                if (index < 0) { probeError = QStringLiteral("Creation variant is missing"); dialog->reject(); return; }
                variants->setCurrentIndex(index);
            }
            QJsonArray checks;
            for (const auto& target : scenario.value(QStringLiteral("targets")).toArray()) {
                path->setText(target.toString());
                QJsonObject check = snapshot();
                if (!save->isEnabled()) { dialog->accept(); check.insert(QStringLiteral("invalid_kept_open"), dialog->isVisible()); }
                checks.append(check);
            }
            report.insert(QStringLiteral("targets"), checks);
            path->setText(scenario.value(QStringLiteral("destination")).toString());
            if (scenario.contains(QStringLiteral("remove"))) {
                const int index = scenario.value(QStringLiteral("remove")).toInt();
                if (index >= 0 && index < files->topLevelItemCount()) {
                    files->topLevelItem(index)->setSelected(true);
                    dialog->findChild<QToolButton*>(QStringLiteral("removeCreateSources"))->click();
                }
            }
            const auto names = scenario.value(QStringLiteral("names")).toArray();
            for (int i = 0; i < names.size() && i < files->topLevelItemCount(); ++i) files->topLevelItem(i)->setText(0, names.at(i).toString());
            auto applySecurity = [&](const QJsonObject& step) {
                if (step.contains(QStringLiteral("format"))) {
                    const int index = formats->findData(step.value(QStringLiteral("format")).toString());
                    if (index >= 0) formats->setCurrentIndex(index);
                    else probeError = QStringLiteral("Security test format is missing");
                }
                if (step.contains(QStringLiteral("encrypt"))) encryption->setChecked(step.value(QStringLiteral("encrypt")).toBool());
                if (step.contains(QStringLiteral("password"))) password->setText(step.value(QStringLiteral("password")).toString());
                if (step.contains(QStringLiteral("confirmation"))) confirmation->setText(step.value(QStringLiteral("confirmation")).toString());
                if (step.contains(QStringLiteral("show_password"))) showPassword->setChecked(step.value(QStringLiteral("show_password")).toBool());
            };
            applySecurity(QJsonObject{{QStringLiteral("encrypt"), scenario.value(QStringLiteral("encrypt"))}});
            applySecurity(QJsonObject{{QStringLiteral("password"), scenario.value(QStringLiteral("password"))},
                {QStringLiteral("confirmation"), scenario.value(QStringLiteral("confirmation"))}});
            QJsonArray securityChecks;
            for (const auto& step : scenario.value(QStringLiteral("security_steps")).toArray()) {
                applySecurity(step.toObject());
                QJsonObject check = snapshot();
                if (!save->isEnabled()) { dialog->accept(); check.insert(QStringLiteral("invalid_kept_open"), dialog->isVisible()); }
                securityChecks.append(check);
            }
            report.insert(QStringLiteral("security_steps"), securityChecks);
            showPassword->setChecked(false);
            report.insert(QStringLiteral("final"), snapshot());
            qApp->processEvents();
            auto* status = dialog->findChild<QLabel*>(QStringLiteral("createDestinationStatus"));
            report.insert(QStringLiteral("status_fits"), status->height() >= qMax(0, status->heightForWidth(status->width())));
            if (!dialog->grab().save(screenshotPath, "PNG")) probeError = QStringLiteral("Cannot save creation screenshot");
            if (scenario.value(QStringLiteral("create")).toBool() && save->isEnabled()) {
                offscreenWriterCreateOptions_ = scenario;
                offscreenWriterScenario_ = true;
                save->click();
            } else dialog->reject();
        });
        createArchiveAction_->trigger();
        heartbeat.stop();
        if (!probeError.isEmpty()) return fail(probeError);
        report.insert(QStringLiteral("source_unchanged"), currentFilePath_ == sourceBefore);
        report.insert(QStringLiteral("source"), currentFilePath_);
        report.insert(QStringLiteral("error"), offscreenWriterError_);
        report.insert(QStringLiteral("uses_worker"), property("archiveCreateUsesWorker").toBool());
        report.insert(QStringLiteral("interactive_priority"), property("archiveCreateInteractivePriority").toBool());
        report.insert(QStringLiteral("batch_phases"), property("archiveCreatePhases").toInt());
        report.insert(QStringLiteral("cancelled"), property("archiveCreateCancelled").toBool());
        report.insert(QStringLiteral("gui_heartbeats"), heartbeats);
        report.insert(QStringLiteral("progress_dialogs"), findChildren<QProgressDialog*>(QStringLiteral("archiveCreationProgress")).size());
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    if (operation == QStringLiteral("metadata_open")) {
        qApp->processEvents();
        const quint64 afterOpen = pearegui::fullPayloadRequestCount();
        QJsonObject report{{QStringLiteral("open_payload_requests"), double(afterOpen - payloadRequestsBeforeOpen)},
            {QStringLiteral("automatic_font_preview"), fontGlyphMapImageLabel_ != nullptr},
            {QStringLiteral("source_error"), statusSummaryLabel_->toolTip()}};
        const QString path = scenario.value(QStringLiteral("path")).toString();
        if (!path.isEmpty()) {
            auto* item = findDetailsPath(path);
            if (!item) return fail(QStringLiteral("The metadata test entry was not found"));
            selectResourceItem(item);
            qApp->processEvents();
            const quint64 afterSelection = pearegui::fullPayloadRequestCount();
            report.insert(QStringLiteral("selection_payload_requests"), double(afterSelection - afterOpen));
            report.insert(QStringLiteral("selection_deferred"), selectedFileEntryPreviewDeferred());
            report.insert(QStringLiteral("entry_type"), item->data(0, TypeRole).toString());
            report.insert(QStringLiteral("preview_enabled"), previewResourceAction_->isEnabled());
            report.insert(QStringLiteral("selection_font_preview"), fontGlyphMapImageLabel_ != nullptr);
            if (scenario.value(QStringLiteral("preview")).toBool()) {
                previewResourceAction_->trigger();
                qApp->processEvents();
                report.insert(QStringLiteral("preview_payload_requests"),
                    double(pearegui::fullPayloadRequestCount() - afterSelection));
                report.insert(QStringLiteral("preview_text"), currentPreview_.text);
                report.insert(QStringLiteral("preview_images"), currentPreview_.images.size());
                report.insert(QStringLiteral("font_preview"), fontGlyphMapImageLabel_ != nullptr);
            }
        }
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (operation == QStringLiteral("local_listing_error")) {
        if (!folderMode_) return fail(QStringLiteral("A local source folder is required"));
        const QString temporaryRoot = QFileInfo(QDir::current().filePath(QStringLiteral("tmp"))).canonicalFilePath();
        const QString root = QFileInfo(archivePath).canonicalFilePath();
        if (temporaryRoot.isEmpty() || root.isEmpty() ||
            !root.startsWith(temporaryRoot + QLatin1Char('/'), Qt::CaseInsensitive))
            return fail(QStringLiteral("Local listing probes require a disposable folder below tmp"));
        const QString relative = scenario.value(QStringLiteral("directory")).toString();
        QTreeWidgetItem* target = relative.isEmpty() ? nullptr : findDetailsPath(relative);
        if (!relative.isEmpty() && !target) return fail(QStringLiteral("The test folder was not listed"));
        const QString path = target ? target->data(0, LocalPathRole).toString() : root;
        const QString canonical = QFileInfo(path).canonicalFilePath();
        if (canonical != root && !canonical.startsWith(root + QLatin1Char('/'), Qt::CaseInsensitive))
            return fail(QStringLiteral("The test folder is outside the disposable source"));
        const QString movedPath = path + QStringLiteral(".peare-moved");
        bool moved = false;
        bool replacement = false;
        auto restore = [&] {
            if (replacement) {
                if (!QFile::remove(path)) return false;
                replacement = false;
            }
            if (moved) {
                if (!QDir().rename(movedPath, path)) return false;
                moved = false;
            }
            return true;
        };
        const auto cleanup = qScopeGuard([&] { restore(); });
        const QString change = scenario.value(QStringLiteral("change")).toString(QStringLiteral("missing"));
        if (change != QStringLiteral("none")) {
            if (QFileInfo::exists(movedPath) || !QDir().rename(path, movedPath))
                return fail(QStringLiteral("Cannot move the disposable test folder"));
            moved = true;
            if (change == QStringLiteral("file")) {
                QFile file(path);
                if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                    return fail(QStringLiteral("Cannot create the temporary replacement file"));
                replacement = true;
                if (file.write("replaced directory\n") < 0) return fail(file.errorString());
            }
        }
        QJsonObject report;
        report.insert(QStringLiteral("directory_type_preserved"), !target || localDirectory(target));
        if (target) {
            if (detailsMode_) navigateDetailsTo(target, false);
            else {
                const QSignalBlocker blocker(treeView_);
                treeView_->setCurrentItem(target);
                expandContainerItem(target);
            }
        } else refreshSourceAction_->trigger();
        showSelectedResource();
        updateStatusSummary();
        qApp->processEvents();
        const auto* details = contentWidget_->findChild<QLabel*>(QStringLiteral("listingErrorDetails"));
        report.insert(QStringLiteral("summary"), statusSummaryLabel_->text());
        report.insert(QStringLiteral("summary_error"), statusSummaryLabel_->toolTip());
        report.insert(QStringLiteral("preview_error"), details ? details->text() : QString());
        report.insert(QStringLiteral("pending"), target && target->data(0, PendingRole).toBool());
        report.insert(QStringLiteral("can_create"), newFolderAction_->isEnabled());
        report.insert(QStringLiteral("modal"), QApplication::activeModalWidget() != nullptr);
        QPointer<QPushButton> retry = contentWidget_->findChild<QPushButton*>(QStringLiteral("retryListingAction"));
        report.insert(QStringLiteral("retry_visible"), retry && retry->isVisible());
        if (!grab().save(screenshotPath, "PNG")) return fail(QStringLiteral("Cannot save local listing screenshot"));
        if (!restore()) return fail(QStringLiteral("Cannot restore the disposable test folder"));
        if (retry) retry->click();
        else refreshSourceAction_->trigger();
        target = relative.isEmpty() ? nullptr : findDetailsPath(relative);
        if (!relative.isEmpty() && !target) return fail(QStringLiteral("The recovered test folder was not listed"));
        if (target && target->data(0, PendingRole).toBool()) expandContainerItem(target);
        showSelectedResource();
        updateStatusSummary();
        QJsonArray names;
        const int count = target ? target->childCount() : treeView_->topLevelItemCount();
        for (int index = 0; index < count; ++index) {
            auto* item = target ? target->child(index) : treeView_->topLevelItem(index);
            if (!item->data(0, PlaceholderRole).toBool()) names.append(item->text(0));
        }
        report.insert(QStringLiteral("recovered_names"), names);
        report.insert(QStringLiteral("recovered_error"), statusSummaryLabel_->toolTip());
        report.insert(QStringLiteral("recovered_summary"), statusSummaryLabel_->text());
        report.insert(QStringLiteral("recovered_can_create"), newFolderAction_->isEnabled());
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    if (operation == QStringLiteral("listing_error")) {
        if (!currentSession_.isOpen()) return fail(QStringLiteral("A real open source is required"));
        if (treeIconTimer_) treeIconTimer_->stop();
        if (detailsIconTimer_) detailsIconTimer_->stop();
        pendingEmbeddedIconItems_.clear();
        currentDetailsLocation_ = nullptr;
        {
            const QSignalBlocker blockTree(treeView_);
            const QSignalBlocker blockDetails(detailsView_);
            detailsView_->clear();
            treeView_->clear();
        }
        childSessions_.clear();
        if (scenario.value(QStringLiteral("invalidate")).toBool()) currentSession_.close();
        bool faultTriggered = false;
        int stageCalls = 0;
        const QString failStage = scenario.value(QStringLiteral("fail_stage")).toString();
        offscreenListingStage_ = [&](const QString& stage) {
            if (!faultTriggered && stage == failStage && ++stageCalls == qMax(1, scenario.value(QStringLiteral("fail_at")).toInt(1))) {
                currentSession_.close();
                faultTriggered = true;
            }
        };
        const auto resetListingStage = qScopeGuard([this] { offscreenListingStage_ = {}; });
        const BrowserListing listing = populateFromSession(&currentSession_, nullptr);
        offscreenListingStage_ = {};
        if (detailsMode_) refreshDetailsView();
        showSelectedResource();
        updateStatusSummary();
        QJsonObject report{{QStringLiteral("summary"), statusSummaryLabel_->text()},
            {QStringLiteral("summary_error"), statusSummaryLabel_->toolTip()},
            {QStringLiteral("message"), messageLabel_->text()},
            {QStringLiteral("items"), treeView_->topLevelItemCount()},
            {QStringLiteral("listed_resources"), double(listing.resources)},
            {QStringLiteral("listing_failures"), double(listing.failures)},
            {QStringLiteral("fault_triggered"), faultTriggered}};
        const auto* details = contentWidget_->findChild<QLabel*>(QStringLiteral("listingErrorDetails"));
        report.insert(QStringLiteral("preview_error"), details ? details->text() : QString());
        qApp->processEvents();
        report.insert(QStringLiteral("preview_width"), details ? details->width() : 0);
        report.insert(QStringLiteral("viewport_width"), contentArea_->viewport()->width());
        if (!grab().save(screenshotPath, "PNG")) return fail(QStringLiteral("Cannot save listing screenshot"));
        if (auto* retry = contentWidget_->findChild<QPushButton*>(QStringLiteral("retryListingAction"))) retry->click();
        else refreshSourceAction_->trigger();
        updateStatusSummary();
        report.insert(QStringLiteral("recovered_summary"), statusSummaryLabel_->text());
        report.insert(QStringLiteral("recovered_error"), statusSummaryLabel_->toolTip());
        report.insert(QStringLiteral("recovered_items"), treeView_->topLevelItemCount());
        peare_status wrapperStatus = PEARE_STATUS_OK;
        const size_t invalidFolder = currentSession_.folderCount(&wrapperStatus);
        bool rangeErrors = wrapperStatus == PEARE_STATUS_OK;
        rangeErrors = currentSession_.folderType(invalidFolder, &wrapperStatus).isEmpty() &&
            wrapperStatus == PEARE_STATUS_OUT_OF_RANGE && rangeErrors;
        rangeErrors = currentSession_.resourceCount(invalidFolder, &wrapperStatus) == 0 &&
            wrapperStatus == PEARE_STATUS_OUT_OF_RANGE && rangeErrors;
        auto invalidResource = currentSession_.openResource(invalidFolder, 0, &wrapperStatus);
        rangeErrors = !invalidResource.isValid() && wrapperStatus == PEARE_STATUS_OUT_OF_RANGE && rangeErrors;
        report.insert(QStringLiteral("wrapper_range_errors"), rangeErrors);
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    QList<QTreeWidgetItem*> selected;
    for (const auto& path : scenario.value(QStringLiteral("paths")).toArray()) {
        auto* item = findDetailsPath(path.toString());
        if (!item) return fail(QStringLiteral("Selection test path not found: %1").arg(path.toString()));
        selected.append(item);
    }
    if (detailsMode_) {
        navigateDetailsTo(selected.isEmpty() ? nullptr : selected.first()->parent(), false);
        QSignalBlocker blocker(detailsView_);
        detailsView_->clearSelection();
        for (int i = 0; i < detailsView_->topLevelItemCount(); ++i) {
            auto* row = detailsView_->topLevelItem(i);
            row->setSelected(selected.contains(detailsSourceItem(row)));
        }
    } else {
        QSignalBlocker blocker(treeView_);
        treeView_->clearSelection();
        for (auto* item : selected) item->setSelected(true);
    }
    if (detailsMode_) syncSelectionFromDetails(); else updateSelection();
    if (treeView_->selectedItems().size() != selected.size() || (!contextOnly && !extractToolbarAction_->isEnabled()))
        return fail(QStringLiteral("Multiple selection was lost or extraction is disabled"));
    if (operation == QStringLiteral("selection_summary")) {
        qApp->processEvents();
        const auto* details = contentWidget_->findChild<QLabel*>(QStringLiteral("resourceSelectionDetails"));
        QJsonArray types;
        for (auto* item : selected) types.append(itemDisplayType(item));
        const QJsonObject report{{QStringLiteral("heading"), messageLabel_->text()},
            {QStringLiteral("details"), details ? details->text() : QString()},
            {QStringLiteral("selected_types"), types},
            {QStringLiteral("selection_count"), selected.size()},
            {QStringLiteral("payload_requests"), double(pearegui::fullPayloadRequestCount() - payloadRequestsBeforeOpen)},
            {QStringLiteral("preview_enabled"), previewResourceAction_->isEnabled()},
            {QStringLiteral("deferred"), details && details->property("previewDeferred").toBool()},
            {QStringLiteral("preview_renderers"), contentWidget_->findChildren<QPlainTextEdit*>().size()},
            {QStringLiteral("modal"), QApplication::activeModalWidget() != nullptr}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (operation == QStringLiteral("refresh")) {
        if (selected.isEmpty()) return fail(QStringLiteral("A refresh selection is required"));
        if (detailsMode_ && selected.size() > 1 && itemIsDirectoryLike(selected.last())) {
            auto* original = currentDetailsLocation_;
            navigateDetailsTo(selected.last());
            navigateDetailsTo(original);
            navigateDetailsTo(selected.last());
            navigateDetailsBack();
        }
        for (auto* item : selected) {
            for (auto* parent = item->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
        }
        {
            const QSignalBlocker blocker(treeView_);
            treeView_->clearSelection();
            for (auto* item : selected) item->setSelected(true);
            treeView_->setCurrentItem(selected.first(), 0, QItemSelectionModel::NoUpdate);
        }
        if (detailsMode_) {
            const QSignalBlocker blocker(detailsView_);
            for (int index = 0; index < detailsView_->topLevelItemCount(); ++index) {
                auto* row = detailsView_->topLevelItem(index);
                row->setSelected(selected.contains(detailsSourceItem(row)));
                if (detailsSourceItem(row) == selected.first())
                    detailsView_->setCurrentItem(row, 0, QItemSelectionModel::NoUpdate);
            }
        }
        filterEdit_->setText(scenario.value(QStringLiteral("filter")).toString());
        auto* view = detailsMode_ ? detailsView_ : treeView_;
        qApp->processEvents();
        view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum());
        auto snapshot = [&] {
            QStringList selection;
            for (auto* item : treeView_->selectedItems()) selection.append(detailsPath(item));
            selection.sort();
            QJsonArray expanded;
            for (const QString& path : captureWriterViewState().expandedPaths) expanded.append(path);
            return QJsonObject{{QStringLiteral("selected_paths"), QJsonArray::fromStringList(selection)},
                {QStringLiteral("current_path"), treeView_->currentItem() ? detailsPath(treeView_->currentItem()) : QString()},
                {QStringLiteral("location"), detailsPath(currentDetailsLocation_)},
                {QStringLiteral("filter"), filterEdit_->text()},
                {QStringLiteral("vertical_scroll"), view->verticalScrollBar()->value()},
                {QStringLiteral("expanded"), expanded},
                {QStringLiteral("back_count"), int(previousLocations_.size())},
                {QStringLiteral("forward_count"), int(nextLocations_.size())}};
        };
        const QJsonObject before = snapshot();
        const auto opens = browserSourceOpenCount_;
        {
            const QScopedValueRollback<bool> active(extractionActive_, true);
            refreshSourceAction_->trigger();
        }
        const bool blocked = browserSourceOpenCount_ == opens && before == snapshot();
        const QString added = scenario.value(QStringLiteral("add_file")).toString();
        QString addedPath;
        if (!added.isEmpty()) {
            const QString root = QFileInfo(archivePath).canonicalFilePath();
            const QString temporary = QFileInfo(QDir::current().filePath(QStringLiteral("tmp"))).canonicalFilePath();
            if (!folderMode_ || temporary.isEmpty() ||
                !root.startsWith(temporary + QLatin1Char('/'), Qt::CaseInsensitive) || QFileInfo(added).fileName() != added)
                return fail(QStringLiteral("New refresh entries require a disposable tmp folder and a file name"));
            addedPath = QDir(selected.first()->parent() ? selected.first()->parent()->data(0, LocalPathRole).toString() : root).filePath(added);
            QFile file(addedPath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write("refresh entry\n") < 0)
                return fail(QStringLiteral("Cannot create the disposable refresh entry"));
        }
        QElapsedTimer timer;
        int heartbeats = 0;
        int treeRootInsertBatches = 0;
        int detailsInsertBatches = 0;
        int largestTreeBatch = 0;
        int largestDetailsBatch = 0;
        qint64 lastHeartbeat = 0;
        qint64 maximumGap = 0;
        int stageHeartbeats = 0;
        QJsonArray stages;
        offscreenBrowserStage_ = [&](const QString& stage, qint64 elapsed, int rows) {
            stages.append(QJsonObject{{QStringLiteral("stage"), stage},
                {QStringLiteral("elapsed_ms"), double(elapsed)}, {QStringLiteral("rows"), rows},
                {QStringLiteral("gui_heartbeats"), heartbeats - stageHeartbeats}});
            stageHeartbeats = heartbeats;
        };
        const auto resetStages = qScopeGuard([this] { offscreenBrowserStage_ = {}; });
        const auto treeInserts = connect(treeView_->model(), &QAbstractItemModel::rowsInserted, this,
            [&](const QModelIndex& parent, int first, int last) {
                if (!parent.isValid()) { ++treeRootInsertBatches; largestTreeBatch = qMax(largestTreeBatch, last - first + 1); }
            });
        const auto detailsInserts = connect(detailsView_->model(), &QAbstractItemModel::rowsInserted, this,
            [&](const QModelIndex&, int first, int last) {
                ++detailsInsertBatches; largestDetailsBatch = qMax(largestDetailsBatch, last - first + 1);
            });
        QTimer heartbeat;
        connect(&heartbeat, &QTimer::timeout, this, [&] {
            const qint64 now = timer.elapsed();
            maximumGap = qMax(maximumGap, now - lastHeartbeat);
            lastHeartbeat = now;
            ++heartbeats;
        });
        heartbeat.start(1);
        timer.start();
        refreshSourceAction_->trigger();
        const qint64 synchronousMs = timer.elapsed();
        maximumGap = qMax(maximumGap, synchronousMs - lastHeartbeat);
        heartbeat.stop();
        offscreenBrowserStage_ = {};
        disconnect(treeInserts);
        disconnect(detailsInserts);
        qApp->processEvents();
        const QJsonObject after = snapshot();
        QTreeWidgetItem* addedItem = addedPath.isEmpty() ? nullptr : findDetailsPath(
            QDir(archivePath).relativeFilePath(addedPath));
        QJsonObject report{{QStringLiteral("before"), before}, {QStringLiteral("after"), after},
            {QStringLiteral("blocked_during_extraction"), blocked},
            {QStringLiteral("added_visible"), addedPath.isEmpty() || addedItem != nullptr},
            {QStringLiteral("shortcut"), refreshSourceAction_->shortcut().toString()},
            {QStringLiteral("elapsed_ms"), double(timer.elapsed())},
            {QStringLiteral("refresh_ready_ms"), double(synchronousMs)},
            {QStringLiteral("refresh_heartbeats"), heartbeats},
            {QStringLiteral("maximum_gap_ms"), double(maximumGap)},
            {QStringLiteral("tree_root_insert_batches"), treeRootInsertBatches},
            {QStringLiteral("details_insert_batches"), detailsInsertBatches},
            {QStringLiteral("largest_tree_batch"), largestTreeBatch},
            {QStringLiteral("largest_details_batch"), largestDetailsBatch},
            {QStringLiteral("stages"), stages},
            {QStringLiteral("summary_error"), statusSummaryLabel_->toolTip()},
            {QStringLiteral("preview_renderers"), contentWidget_->findChildren<QWidget*>(QStringLiteral("imagePreviewWidget")).size() +
                contentWidget_->findChildren<QPlainTextEdit*>().size()}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (operation == QStringLiteral("enumeration_error")) {
        if (selected.size() != 1 || !selected.first()->data(0, PendingRole).toBool() ||
            !isDirectoryEntryType(selected.first()->data(0, TypeRole).toString()))
            return fail(QStringLiteral("The test requires an unopened native directory"));
        auto* owner = sessionOf(selected.first());
        if (!owner) return fail(QStringLiteral("The native directory has no owner"));
        treeView_->setCurrentItem(selected.first(), 0, QItemSelectionModel::NoUpdate);
        owner->close();
        expandContainerItem(selected.first());
        if (detailsMode_) navigateDetailsTo(selected.first(), false);
        updateStatusSummary();
        ExtractionOptions options;
        options.destination = scenario.value(QStringLiteral("destination")).toString();
        QJsonObject report = extractSelection(options);
        report.insert(QStringLiteral("expansion_error"), selected.first()->data(0, ExpansionErrorRole).toString());
        report.insert(QStringLiteral("pending"), selected.first()->data(0, PendingRole).toBool());
        report.insert(QStringLiteral("summary"), statusSummaryLabel_->text());
        report.insert(QStringLiteral("summary_error"), statusSummaryLabel_->toolTip());
        const auto* listingDetails = contentWidget_->findChild<QLabel*>(QStringLiteral("listingErrorDetails"));
        const auto* details = contentWidget_->findChild<QLabel*>(QStringLiteral("resourceSelectionDetails"));
        report.insert(QStringLiteral("preview_error"), listingDetails ? listingDetails->text()
            : details ? details->property("expansionError").toString() : QString());
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (scenario.contains(QStringLiteral("replacement_source"))) {
        const QString disposableRoot = QFileInfo(QDir::current().filePath(QStringLiteral("tmp"))).canonicalFilePath() + QLatin1Char('/');
        if (!QFileInfo(archivePath).canonicalFilePath().startsWith(disposableRoot, Qt::CaseInsensitive) ||
            !QFileInfo(archivePath).fileName().startsWith(QStringLiteral("disposable")))
            return fail(QStringLiteral("The replacement scenario requires a disposable tmp source"));
        QFile replacement(scenario.value(QStringLiteral("replacement_source")).toString());
        // Model an external overwrite of this disposable copy without delete sharing.
        QFile target(archivePath);
        if (!replacement.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly))
            return fail(QStringLiteral("Cannot stage the independent replacement source"));
        const QByteArray bytes = replacement.readAll();
        if (target.write(bytes) != bytes.size() || !target.flush())
            return fail(QStringLiteral("Cannot publish the independent replacement source"));
        target.close();
    }
    qApp->processEvents();
    const QDir screenshotDirectory = QFileInfo(screenshotPath).dir();
    if (!grab().save(screenshotDirectory.filePath(QStringLiteral("selection-before.png")), "PNG"))
        return fail(QStringLiteral("Cannot save the selection preview"));
    if (operation == QStringLiteral("converted_target")) {
        showSelectedResource(true);
        if (currentPreview_.pngs.isEmpty()) return fail(QStringLiteral("No converted PNG preview is available"));
        QString writeError;
        const QString target = scenario.value(QStringLiteral("destination")).toString();
        const bool written = writeConvertedToPath(currentPreview_.pngs.first(), target, &writeError);
        const QJsonObject report{{QStringLiteral("written"), written}, {QStringLiteral("error"), writeError}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (operation == QStringLiteral("drop_file")) {
        auto* target = findDetailsPath(scenario.value(QStringLiteral("drop_target")).toString());
        if (!target) return fail(QStringLiteral("Drop target was not found"));
        show();
        treeView_->setVisible(true);
        treeView_->scrollToItem(target);
        qApp->processEvents();
        const QPoint point = treeView_->viewport()->mapTo(this, treeView_->visualItemRect(target).center());
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(scenario.value(QStringLiteral("drop_source")).toString())});
        QDropEvent drop(QPointF(point), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        offscreenWriterScenario_ = true;
        offscreenWriterError_.clear();
        dropEvent(&drop);
        offscreenWriterScenario_ = false;
        const bool expectedFailure = scenario.value(QStringLiteral("expect_drop_failure")).toBool();
        if (offscreenWriterError_.isEmpty() == expectedFailure)
            return fail(QStringLiteral("Drop outcome did not match destination capabilities: %1").arg(offscreenWriterError_));
        QJsonObject report{{QStringLiteral("completed"), offscreenWriterError_.isEmpty()},
            {QStringLiteral("error"), offscreenWriterError_}};
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0 && grab().save(screenshotPath, "PNG");
    }
    if (contextOnly) {
        const size_t sessionsBefore = childSessions_.size();
        const auto previewBefore = currentPreview_;
        QJsonArray actions;
        bool driven = false;
        bool shared = true;
        QTimer::singleShot(0, this, [&] {
            auto* menu = findChild<QMenu*>(QStringLiteral("itemContextMenu"));
            if (!menu) return;
            const QHash<QAction*, QString> commands{
                {extractToolbarAction_, QStringLiteral("extract")}, {previewResourceAction_, QStringLiteral("preview")},
                {exportConvertedAction_, QStringLiteral("converted")}, {exportAllAction_, QStringLiteral("nested_export")},
                {addFilesAction_, QStringLiteral("add")}, {newFolderAction_, QStringLiteral("new_folder")},
                {newFileAction_, QStringLiteral("new_file")}, {renameAction_, QStringLiteral("rename")},
                {deleteAction_, QStringLiteral("delete")}, {replaceAction_, QStringLiteral("replace")}};
            for (auto* action : menu->actions()) {
                if (action->isSeparator()) continue;
                QString id = commands.value(action);
                if (id.isEmpty()) {
                    if (action->objectName() == QStringLiteral("openContextEntryAction")) id = QStringLiteral("open");
                    else if (folderMode_ && action->menu()) id = QStringLiteral("new_link");
                    else shared = false;
                }
                actions.push_back(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("text"), action->text()},
                    {QStringLiteral("enabled"), action->isEnabled()}});
            }
            driven = menu->grab().save(screenshotPath, "PNG");
            menu->close();
        });
        QTimer watchdog;
        watchdog.setSingleShot(true);
        connect(&watchdog, &QTimer::timeout, this, [this] {
            if (auto* menu = findChild<QMenu*>(QStringLiteral("itemContextMenu"))) menu->close();
        });
        watchdog.start(5000);
        QTreeWidget* view = detailsMode_ ? detailsView_ : treeView_;
        QTreeWidgetItem* target = selected.isEmpty() ? nullptr : selected.first();
        if (detailsMode_) {
            target = nullptr;
            for (int i = 0; i < detailsView_->topLevelItemCount(); ++i)
                if (!selected.isEmpty() && detailsSourceItem(detailsView_->topLevelItem(i)) == selected.first())
                    target = detailsView_->topLevelItem(i);
        }
        showItemContextMenu(view, QPoint(10, 10), target);
        watchdog.stop();
        bool samePreview = previewBefore.images.size() == currentPreview_.images.size() &&
            previewBefore.text == currentPreview_.text;
        for (int i = 0; samePreview && i < previewBefore.images.size(); ++i)
            samePreview = previewBefore.images.at(i).cacheKey() == currentPreview_.images.at(i).cacheKey();
        if (!driven || !shared || sessionsBefore != childSessions_.size() ||
            !samePreview)
            return fail(QStringLiteral("Context menu did not reuse commands or changed the preview/session"));
        QJsonObject report{{QStringLiteral("actions"), actions}, {QStringLiteral("shared"), shared},
            {QStringLiteral("selection_count"), treeView_->selectedItems().size()},
            {QStringLiteral("add_enabled"), addFilesAction_->isEnabled()},
            {QStringLiteral("new_file_enabled"), newFileAction_->isEnabled()},
            {QStringLiteral("new_folder_enabled"), newFolderAction_->isEnabled()}};
        const QString returnTo = scenario.value(QStringLiteral("return_to")).toString();
        if (!returnTo.isEmpty()) {
            if (!navigateToResource(returnTo)) return fail(QStringLiteral("Could not restore context test location"));
            report.insert(QStringLiteral("add_restored"), addFilesAction_->isEnabled());
            report.insert(QStringLiteral("new_file_restored"), newFileAction_->isEnabled());
            report.insert(QStringLiteral("new_folder_restored"), newFolderAction_->isEnabled());
        }
        QFile output(reportPath);
        return output.open(QIODevice::WriteOnly) && output.write(QJsonDocument(report).toJson()) >= 0;
    }
    if (scenario.value(QStringLiteral("operation")).toString() == QStringLiteral("delete")) {
        if (!deleteAction_->isEnabled()) return fail(QStringLiteral("Batch delete was not available"));
        offscreenWriterScenario_ = true;
        offscreenWriterError_.clear();
        deleteAction_->trigger();
        offscreenWriterScenario_ = false;
        if (!offscreenWriterError_.isEmpty()) return fail(offscreenWriterError_);
        QFile reportFile(reportPath);
        if (!reportFile.open(QIODevice::WriteOnly)) return fail(QStringLiteral("Cannot save delete report"));
        reportFile.write("{\"completed\":true}");
        return grab().save(screenshotPath, "PNG");
    }
    if (selected.size() > 1 && (previewResourceAction_->isEnabled() || renameAction_->isEnabled() ||
                                replaceAction_->isEnabled()))
        return fail(QStringLiteral("Single-item commands remained active for a batch selection"));
    for (auto* item : selected) {
        if (!isDirectoryEntryType(item->data(0, TypeRole).toString()) && item->data(0, ChildSessionRole).isValid())
            return fail(QStringLiteral("Selection opened a nested container eagerly"));
    }
    bool dialogDriven = false;
    bool validationChecked = false;
    bool historyChecked = scenario.value(QStringLiteral("expected_destination_history")).toString().isEmpty();
    auto driveDialog = [&] {
        auto* dialog = findChild<QDialog*>(QStringLiteral("extractionDialog"));
        if (!dialog) return;
        if (!historyChecked) {
            auto* history = dialog->findChild<QComboBox*>(QStringLiteral("extractionDestinationHistory"));
            historyChecked = history && history->findText(QDir::toNativeSeparators(
                scenario.value(QStringLiteral("expected_destination_history")).toString())) >= 0;
        }
        dialog->findChild<QLineEdit*>(QStringLiteral("extractionDestination"))->setText(
            scenario.value(QStringLiteral("destination")).toString());
        dialog->findChild<QComboBox*>(QStringLiteral("extractionConflict"))->setCurrentIndex(
            scenario.value(QStringLiteral("conflict")).toInt());
        dialog->findChild<QCheckBox*>(QStringLiteral("extractionPreservePaths"))->setChecked(
            scenario.value(QStringLiteral("preserve_paths")).toBool(true));
        dialogDriven = true;
        dialog->grab().save(screenshotDirectory.filePath(QStringLiteral("extraction-dialog.png")), "PNG");
        if (scenario.value(QStringLiteral("invalid_destination")).toBool()) {
            auto* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("extractionButtons"));
            validationChecked = !buttons->button(QDialogButtonBox::Ok)->isEnabled();
            dialog->accept();
            validationChecked = validationChecked && dialog->isVisible();
            dialog->reject();
        } else if (scenario.value(QStringLiteral("cancel_dialog")).toBool()) dialog->reject();
        else {
            dialog->accept();
            if (scenario.value(QStringLiteral("cancel_during_write")).toBool()) {
                QTimer::singleShot(0, this, [this] {
                    for (auto* progress : findChildren<QProgressDialog*>())
                        if (auto* button = progress->findChild<QPushButton*>()) button->click();
                });
            }
        }
    };
    lastExtractionReport_ = {};
    QWidget* previewWidgetBefore = contentWidget_;
    const bool previewEnabledBefore = previewResourceAction_->isEnabled();
    const size_t sessionsBeforeExtraction = childSessions_.size();
    QList<QVariant> pendingBefore, childrenBefore;
    for (auto* item : selected) {
        pendingBefore.append(item->data(0, PendingRole));
        childrenBefore.append(item->data(0, ChildSessionRole));
    }
    int extractionHeartbeats = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, this, [&] { if (extractionActive_) ++extractionHeartbeats; });
    heartbeat.start(0);
    const QJsonArray conflictAnswers = scenario.value(QStringLiteral("conflict_answers")).toArray();
    QJsonArray conflictDialogs;
    bool conflictDriverFailed = false;
    QTimer conflictDriver;
    QElapsedTimer conflictTimeout;
    conflictTimeout.start();
    connect(&conflictDriver, &QTimer::timeout, this, [&] {
        auto* dialog = findChild<QDialog*>(QStringLiteral("extractionConflictDialog"));
        if (!dialog || !dialog->isVisible() || dialog->property("testDriven").toBool()) return;
        dialog->setProperty("testDriven", true);
        const int index = conflictDialogs.size();
        const auto* path = dialog->findChild<QLabel*>(QStringLiteral("conflictPath"));
        const auto* existing = dialog->findChild<QLabel*>(QStringLiteral("conflictExistingDetails"));
        const auto* incoming = dialog->findChild<QLabel*>(QStringLiteral("conflictIncomingDetails"));
        if (!path || !existing || !incoming || index >= conflictAnswers.size() || conflictTimeout.elapsed() > 10000) {
            conflictDriverFailed = true;
            dialog->reject();
            return;
        }
        const QJsonObject answer = conflictAnswers.at(index).toObject();
        conflictDialogs.append(QJsonObject{{QStringLiteral("path"), path->text()},
            {QStringLiteral("existing"), existing->text()}, {QStringLiteral("incoming"), incoming->text()},
            {QStringLiteral("on_gui_thread"), QThread::currentThread() == qApp->thread()}});
        dialog->grab().save(screenshotDirectory.filePath(QStringLiteral("conflict-%1.png").arg(index)));
        dialog->findChild<QCheckBox*>(QStringLiteral("conflictApplyToAll"))->setChecked(
            answer.value(QStringLiteral("all")).toBool());
        if (answer.value(QStringLiteral("change_existing")).toBool()) {
            QFile changed(path->text());
            if (!changed.open(QIODevice::WriteOnly) || changed.write("changed while deciding") < 0)
                conflictDriverFailed = true;
        }
        const QString action = answer.value(QStringLiteral("action")).toString();
        if (action == QStringLiteral("enter") || action == QStringLiteral("escape")) {
            const int code = action == QStringLiteral("enter") ? Qt::Key_Return : Qt::Key_Escape;
            QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
            QApplication::sendEvent(dialog, &press);
            QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
            QApplication::sendEvent(dialog, &release);
            return;
        }
        if (action == QStringLiteral("progress_cancel")) {
            auto* progress = qobject_cast<QProgressDialog*>(dialog->parentWidget());
            auto* cancel = progress ? progress->findChild<QPushButton*>() : nullptr;
            if (cancel) cancel->click();
            else { conflictDriverFailed = true; dialog->reject(); }
            return;
        }
        const QString buttonName = action == QStringLiteral("keep") ? QStringLiteral("conflictKeepBoth")
            : action == QStringLiteral("skip") ? QStringLiteral("conflictSkip")
            : action == QStringLiteral("replace") ? QStringLiteral("conflictReplace")
            : action == QStringLiteral("cancel") ? QStringLiteral("conflictCancel") : QString();
        auto* button = dialog->findChild<QPushButton*>(buttonName);
        if (!button || buttonName.isEmpty()) { conflictDriverFailed = true; dialog->reject(); }
        else button->click();
    });
    if (scenario.value(QStringLiteral("conflict")).toInt() == ExtractionOptions::Ask) conflictDriver.start(5);
    if (operation == QStringLiteral("context_extract")) {
        QTimer::singleShot(0, this, [&] {
            auto* menu = findChild<QMenu*>(QStringLiteral("itemContextMenu"));
            if (!menu) return;
            if (!menu->actions().contains(extractToolbarAction_)) { menu->close(); return; }
            menu->close();
            QTimer::singleShot(0, this, driveDialog);
            extractToolbarAction_->trigger();
        });
        QTreeWidget* view = detailsMode_ ? detailsView_ : treeView_;
        QTreeWidgetItem* target = selected.isEmpty() ? nullptr : selected.first();
        if (detailsMode_) {
            target = nullptr;
            for (int i = 0; i < detailsView_->topLevelItemCount(); ++i)
                if (!selected.isEmpty() && detailsSourceItem(detailsView_->topLevelItem(i)) == selected.first())
                    target = detailsView_->topLevelItem(i);
        }
        showItemContextMenu(view, QPoint(10, 10), target);
    } else {
        QTimer::singleShot(0, this, driveDialog);
        extractToolbarAction_->trigger();
    }
    heartbeat.stop();
    conflictDriver.stop();
    if (conflictDriverFailed) return fail(QStringLiteral("Conflict dialog could not be driven"));
    if (!dialogDriven) return fail(QStringLiteral("The extraction dialog was not exercised"));
    if (!historyChecked) return fail(QStringLiteral("The destination history was not restored"));
    if (scenario.value(QStringLiteral("invalid_destination")).toBool() && !validationChecked)
        return fail(QStringLiteral("Invalid destination could be accepted"));
    if (!lastExtractionReport_.isEmpty()) {
        lastExtractionReport_.insert(QStringLiteral("gui_heartbeats"), extractionHeartbeats);
        lastExtractionReport_.insert(QStringLiteral("conflict_dialogs"), conflictDialogs);
        if (!selected.isEmpty() && (contentWidget_ != previewWidgetBefore ||
            previewResourceAction_->isEnabled() != previewEnabledBefore))
            return fail(QStringLiteral("Extraction replaced the preview or changed its command state"));
        if (sessionsBeforeExtraction != childSessions_.size())
            return fail(QStringLiteral("Extraction created browser sessions instead of independent worker sessions"));
        for (int i = 0; i < selected.size(); ++i)
            if (selected[i]->data(0, PendingRole) != pendingBefore[i] || selected[i]->data(0, ChildSessionRole) != childrenBefore[i])
                return fail(QStringLiteral("Extraction expanded or changed a selected browser item"));
        auto* reportDialog = extractionResultsDialog_.data();
        auto* rows = reportDialog ? reportDialog->findChild<QTreeWidget*>(QStringLiteral("extractionResultList")) : nullptr;
        auto* filter = reportDialog ? reportDialog->findChild<QComboBox*>(QStringLiteral("extractionResultFilter")) : nullptr;
        if (!rows || !filter || rows->topLevelItemCount() != lastExtractionReport_.value(QStringLiteral("files")).toArray().size())
            return fail(QStringLiteral("The extraction result table is incomplete"));
        filter->setCurrentIndex(1);
        int visible = 0;
        for (int i = 0; i < rows->topLevelItemCount(); ++i) if (!rows->topLevelItem(i)->isHidden()) ++visible;
        if (visible != lastExtractionReport_.value(QStringLiteral("failed")).toInt())
            return fail(QStringLiteral("Failed-only result filter is incorrect"));
        filter->setCurrentIndex(0);
        if (!reportDialog->grab().save(screenshotDirectory.filePath(QStringLiteral("extraction-results.png")), "PNG"))
            return fail(QStringLiteral("Cannot save extraction results"));
    }
    for (auto* item : selected) {
        if (item->data(0, TypeRole).isValid() && !isDirectoryEntryType(item->data(0, TypeRole).toString()) &&
            item->data(0, ChildSessionRole).isValid())
            return fail(QStringLiteral("Extracting an original file opened its contents"));
    }
    QFile reportFile(reportPath);
    if (!reportFile.open(QIODevice::WriteOnly) ||
        reportFile.write(QJsonDocument(lastExtractionReport_).toJson()) < 0)
        return fail(QStringLiteral("Cannot save the extraction test report"));
    if (!grab().save(screenshotPath, "PNG")) return fail(QStringLiteral("Cannot save selection screenshot"));
    return true;
}

QJsonObject MainWindow::extractSelection(const ExtractionOptions& options) {
    return executeExtraction(captureExtraction(extractionItems(), options, false, true));
}

ExtractionRequest MainWindow::captureExtraction(const QList<QTreeWidgetItem*>& items,
                                                const ExtractionOptions& options,
                                                bool recursiveResources, bool includeParents) {
    ExtractionRequest request;
    request.sourcePath = currentFilePath_;
    request.sourceSize = sourceSizeAtOpen_;
    request.sourceModified = sourceModifiedAtOpen_;
    request.options = options;
    request.recursiveResources = recursiveResources;
    request.sourceFiles.append(currentFilePath_);
    auto definition = [&request](pearegui::Session* session) {
        ExtractionSource source;
        if (session) {
            source.password = session->password();
            source.privateKey = session->tibxPrivateKey();
            source.keyPassphrase = session->tibxKeyPassphrase();
            if (!session->isOpen()) source.error = QStringLiteral("Source session is unavailable");
            else {
                peare_status status = PEARE_STATUS_OK;
                request.sourceFiles.append(session->sourceFiles(&status));
                if (status != PEARE_STATUS_OK) request.sourceError = pearegui::statusText(status);
            }
        } else source.error = QStringLiteral("Source session is unavailable");
        return source;
    };
    auto identity = [](QTreeWidgetItem* item) {
        pearegui::ResourceContext context;
        context.identifier = item->data(0, NameRole).toString();
        context.type = item->data(0, TypeRole).toString();
        context.language = item->data(0, LanguageRole).toString();
        context.dataSize = item->data(0, SizeRole).toULongLong();
        return context;
    };
    request.sources.push_back(definition(&currentSession_));
    QHash<pearegui::Session*, int> sourceIds;
    sourceIds.insert(&currentSession_, 0);
    std::function<int(pearegui::Session*, QTreeWidgetItem*)> sourceId;
    sourceId = [&](pearegui::Session* owner, QTreeWidgetItem* item) {
        if (sourceIds.contains(owner)) return sourceIds.value(owner);
        ExtractionSource source = definition(owner);
        bool found = false;
        for (auto* ancestor = item; ancestor; ancestor = ancestor->parent()) {
            if (ancestor->data(0, ChildSessionRole).toULongLong() != quint64(reinterpret_cast<quintptr>(owner))) continue;
            source.parent = sourceId(sessionOf(ancestor), ancestor);
            source.folder = ancestor->data(0, FolderIndexRole).toULongLong();
            source.index = ancestor->data(0, ResourceIndexRole).toULongLong();
            source.expected = identity(ancestor);
            found = true;
            break;
        }
        if (!found) source.error = QStringLiteral("Cannot locate the source container chain");
        const int index = int(request.sources.size());
        request.sources.push_back(source);
        sourceIds.insert(owner, index);
        return index;
    };
    std::function<ExtractionNode(QTreeWidgetItem*, int)> capture;
    capture = [&](QTreeWidgetItem* item, int depth) {
        ExtractionNode node;
        node.name = pearegui::sanitizeFileName(iconNameForItem(item));
        node.resource = item->data(0, TypeRole).isValid();
        node.fileEntry = isFileEntryType(item->data(0, TypeRole).toString());
        node.directory = !node.resource || isDirectoryEntryType(item->data(0, TypeRole).toString());
        node.error = item->data(0, ExpansionErrorRole).toString();
        if (depth > 128) { node.error = QStringLiteral("Directory depth limit exceeded"); return node; }
        if (node.resource) {
            node.source = sourceId(sessionOf(item), item);
            node.folder = item->data(0, FolderIndexRole).toULongLong();
            node.index = item->data(0, ResourceIndexRole).toULongLong();
            node.expected = identity(item);
            if (recursiveResources && item->data(0, ChildSessionRole).isValid())
                sourceId(reinterpret_cast<pearegui::Session*>(quintptr(item->data(0, ChildSessionRole).toULongLong())), item);
        }
        if ((node.directory || recursiveResources) && node.error.isEmpty()) {
            for (int i = 0; i < item->childCount(); ++i) {
                auto* child = item->child(i);
                if (!child->data(0, PlaceholderRole).toBool()) node.children.push_back(capture(child, depth + 1));
            }
        }
        return node;
    };
    QSet<QTreeWidgetItem*> selection;
    for (auto* item : items) selection.insert(item);
    for (auto* item : items) {
        if (!item || item->data(0, PlaceholderRole).toBool()) continue;
        bool covered = false;
        QStringList parents;
        for (auto* parent = includeParents ? item->parent() : nullptr; parent; parent = parent->parent()) {
            const bool directory = !parent->data(0, TypeRole).isValid() ||
                isDirectoryEntryType(parent->data(0, TypeRole).toString());
            covered = covered || (directory && selection.contains(parent));
            if (!detailsMode_ || parent != currentDetailsLocation_)
                parents.prepend(pearegui::sanitizeFileName(iconNameForItem(parent)));
            if (detailsMode_ && parent == currentDetailsLocation_) break;
        }
        if (!covered) {
            auto node = capture(item, 0);
            node.parents = parents;
            request.roots.push_back(std::move(node));
        }
    }
    return request;
}

QJsonObject MainWindow::executeExtraction(const ExtractionRequest& request) {
    QScopedValueRollback<bool> active(extractionActive_, true);
    QProgressDialog progress(request.recursiveResources ? QStringLiteral("Exporting nested resources")
        : QStringLiteral("Extracting selected items"), QStringLiteral("Cancel"), 0, 0, this);
    progress.setObjectName(QStringLiteral("extractionProgress"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    if (auto* label = progress.findChild<QLabel*>()) label->setTextFormat(Qt::PlainText);
    QEventLoop loop;
    QJsonObject report;
    bool stopping = false;
    auto* worker = QThread::create([&] {
        const bool separateThread = QThread::currentThread() != qApp->thread();
        QElapsedTimer updates;
        updates.start();
        bool first = true;
        report = runExtraction(request, [&](const QString& name, quint64 offset, quint64 total) {
            if (QThread::currentThread()->isInterruptionRequested()) return false;
            if (first || updates.elapsed() >= 50) {
                QMetaObject::invokeMethod(&progress, [&progress, &stopping, name, offset, total] {
                    if (stopping) return;
                    progress.setLabelText(QStringLiteral("Extracting %1 (%2 of %3 bytes)")
                        .arg(name, QString::number(offset), QString::number(total)));
                    progress.setRange(0, total ? 100 : 0);
                    if (total) progress.setValue(int(static_cast<long double>(offset) * 100.0L / total));
                }, Qt::QueuedConnection);
                updates.restart();
                first = false;
            }
            return !QThread::currentThread()->isInterruptionRequested();
        }, [&](const ExtractionConflictInfo& info) {
            ExtractionDecision decision;
            if (QThread::currentThread()->isInterruptionRequested()) return decision;
            QMetaObject::invokeMethod(&progress, [&] {
                if (stopping) return;
                ExtractionConflictDialog dialog(info.path, info.incomingSize, info.existingSize,
                                                info.existingModified, &progress);
                connect(&progress, &QProgressDialog::canceled, &dialog, &QDialog::reject);
                if (dialog.exec() == QDialog::Accepted) {
                    decision.conflict = dialog.conflict();
                    decision.applyToAll = dialog.applyToAll();
                    decision.cancelled = false;
                }
            }, Qt::BlockingQueuedConnection);
            return decision;
        });
        report.insert(QStringLiteral("uses_worker"), separateThread);
        report.insert(QStringLiteral("interactive_priority"), QThread::currentThread()->priority() == QThread::NormalPriority);
    });
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    const auto cancellation = connect(&progress, &QProgressDialog::canceled, this, [&] {
        stopping = true;
        worker->requestInterruption();
        progress.setLabelText(QStringLiteral("Stopping after the current read or container operation..."));
        progress.setCancelButton(nullptr);
        progress.show();
    });
    progress.show();
    worker->start(QThread::NormalPriority);
    loop.exec();
    worker->wait();
    disconnect(cancellation);
    progress.close();
    delete worker;
    return report;
}

void MainWindow::exportSelectedConverted(const QString& extension) {
    const auto items = treeView_->selectedItems();
    if (items.size() != 1 || !items.first()->data(0, TypeRole).isValid()) return;
    const QString base = pearegui::sanitizeFileName(
        QFileInfo(items.first()->data(0, NameRole).toString()).completeBaseName());
    const size_t folder = items.first()->data(0, FolderIndexRole).toULongLong(),
                 index = items.first()->data(0, ResourceIndexRole).toULongLong();
    auto* owner = sessionOf(items.first());
    pearegui::Resource resource = owner ? owner->openResource(folder, index) : pearegui::Resource();
    QVector<QByteArray> files =
        resource.isValid() ? resource.convert(extension, owner)
                           : QVector<QByteArray>();
    if (files.isEmpty())
        files = extension == QStringLiteral(".png") ? currentPreview_.pngs : currentPreview_.texts;
    if (files.isEmpty()) return;
    if (files.size() == 1) {
        const QString path =
            QFileDialog::getSaveFileName(this, QStringLiteral("Export converted resource"),
                                         QDir::home().filePath(base + extension),
                                         QStringLiteral("%1 file (*%2);;All files (*.*)")
                                             .arg(extension.mid(1).toUpper(), extension));
        if (path.isEmpty()) return;
        QString error;
        if (!writeConvertedToPath(files.first(), path, &error)) {
            QMessageBox::warning(this, QStringLiteral("Export resource"),
                                 QStringLiteral("Cannot write converted resource to %1\n%2").arg(path, error));
            return;
        }
        messageLabel_->setText(QStringLiteral("Exported converted resource: %1").arg(path));
        return;
    }
    const QString destination = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select the folder for the converted resource files"),
        QDir::homePath());
    if (destination.isEmpty()) return;
    int exported = 0, failed = 0;
    for (int i = 0; i < files.size(); ++i) {
        const QString path = pearegui::uniquePath(
            QDir(destination)
                .filePath(QStringLiteral("%1_%2%3").arg(base).arg(i + 1).arg(extension)));
        QString error;
        if (writeConvertedToPath(files[i], path, &error)) ++exported;
        else ++failed;
    }
    messageLabel_->setText(QStringLiteral("%1 exported, %2 failed: %3")
                               .arg(exported).arg(failed)
                               .arg(destination));
}

void MainWindow::exportAllResources() {
    if (extractionActive_ || !currentSession_.isOpen() || currentFilePath_.isEmpty() || folderMode_) return;
    const QString destination = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select the destination folder for all original resources"),
        QDir::homePath());
    if (destination.isEmpty()) return;
    const QString summary = exportAllResourcesToDirectory(destination);
    if (summary.isEmpty()) return;
    messageLabel_->setText(summary);
    showExtractionReport(lastExtractionReport_);
}

QString MainWindow::exportAllResourcesToDirectory(const QString& destination) {
    if (extractionActive_ || !currentSession_.isOpen() || currentFilePath_.isEmpty() || folderMode_)
        return {};
    const QString root =
        QDir(destination)
            .filePath(pearegui::sanitizeFileName(QFileInfo(currentFilePath_).completeBaseName()) +
                      QStringLiteral("_resources"));
    QList<QTreeWidgetItem*> items;
    QTreeWidgetItem* scope = detailsMode_ ? currentDetailsLocation_ : treeView_->currentItem();
    if (scope) {
        if (!scope->data(0, ChildSessionRole).isValid()) {
            for (int i = 0; i < scope->childCount(); ++i)
                if (!scope->child(i)->data(0, PlaceholderRole).toBool()) items.append(scope->child(i));
        }
        if (items.isEmpty()) items.append(scope);
    } else {
        for (int i = 0; i < treeView_->topLevelItemCount(); ++i)
            items.append(treeView_->topLevelItem(i));
    }
    ExtractionOptions options;
    options.destination = root;
    options.preservePaths = true;
    options.conflict = ExtractionOptions::KeepBoth;
    QElapsedTimer elapsed;
    elapsed.start();
    auto request = captureExtraction(items, options, true, false);
    request.enumerateRoot = scope == nullptr;
    lastExtractionReport_ = executeExtraction(request);
    lastExtractionReport_.insert(QStringLiteral("elapsed_ms"), double(elapsed.elapsed()));
    QString summary =
        QStringLiteral("Exported %1 original resources to %2")
            .arg(lastExtractionReport_.value(QStringLiteral("extracted")).toInt()).arg(root);
    const int failed = lastExtractionReport_.value(QStringLiteral("failed")).toInt();
    if (failed) summary += QStringLiteral(". Failed: %1").arg(failed);
    if (lastExtractionReport_.value(QStringLiteral("cancelled")).toBool()) summary += QStringLiteral(". Canceled");
    return summary;
}

void MainWindow::showAbout() {
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("About"));
    dialog.setWindowFlags((dialog.windowFlags() & ~Qt::WindowContextHelpButtonHint) |
                          Qt::MSWindowsFixedSizeDialogHint);
    dialog.setFixedSize(297, 157);

    auto* authorLabel = new QLabel(QStringLiteral("Peare - Raul Merelli"), &dialog);
    authorLabel->setAlignment(Qt::AlignCenter);
    authorLabel->setGeometry(0, 6, 297, 18);

    auto* logoLabel = new QLabel(&dialog);
    logoLabel->setAlignment(Qt::AlignCenter);
    logoLabel->setGeometry(0, 25, 297, 107);
    const QPixmap logo(QStringLiteral(":/peare/logo.png"));
    logoLabel->setPixmap(logo.scaled(297, 107, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    auto* projectLink = new QLabel(
        QStringLiteral(
            "<a href=\"https://github.com/RaulMerelli/Peare\">github.com/RaulMerelli/Peare</a>"),
        &dialog);
    projectLink->setTextFormat(Qt::RichText);
    projectLink->setTextInteractionFlags(Qt::TextBrowserInteraction);
    projectLink->setOpenExternalLinks(true);
    projectLink->setAlignment(Qt::AlignCenter);
    projectLink->setGeometry(0, 133, 297, 18);

    dialog.exec();
}
