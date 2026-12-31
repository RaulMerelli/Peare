#include "MainWindow.h"
#include "GuiIcons.h"
#include "IconFromExt.h"
#include "SearchDialog.h"

#include <QApplication>
#include <QAction>
#include <QByteArray>
#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QEventLoop>
#include <QEvent>
#include <QElapsedTimer>
#include <QFont>
#include <QFileInfo>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPointer>
#include <QPixmap>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QToolButton>
#include <QToolBar>
#include <QStyleOptionToolButton>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QThread>
#include <QTreeWidget>
#include <QHeaderView>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>

#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>
#include <string>

static bool isPreviewModeRequested(int argc, char* argv[])
{
    if (argc < 2) return false;
    const QString mode = QString::fromLocal8Bit(argv[1]);
    return mode == QStringLiteral("--preview-resource");
}

static bool isWriterTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-writer-test");
}

static bool isStartupIconTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--startup-icons-test");
}

static bool isFolderOpenTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--folder-open-test");
}

static bool isFileAssociationTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--file-associations-test");
}

static bool isCredentialTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-credential-test");
}

static bool isArchiveTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-archive");
}

static bool isExportAllTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-export-all");
}

static bool isNestedSelectionTestRequested(int argc, char* argv[])
{
    return argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-nested-selection");
}

class CredentialDialogObserver final : public QObject {
public:
    int choicesShown = 0;
    int warningsShown = 0;
    int keyDialogsShown = 0;
    int passwordDialogsShown = 0;
    int passphraseDialogsShown = 0;

    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() != QEvent::Show) return false;
        if (object->objectName() == QStringLiteral("credentialChoiceDialog")) ++choicesShown;
        else if (object->objectName() == QStringLiteral("credentialWarningDialog")) ++warningsShown;
        else if (qobject_cast<QFileDialog*>(object)) ++keyDialogsShown;
        else if (object->objectName() == QStringLiteral("credentialKeyPassphraseDialog")) ++passphraseDialogsShown;
        else if (qobject_cast<QInputDialog*>(object)) ++passwordDialogsShown;
        return false;
    }
};

static int runCredentialTest(MainWindow& window, QApplication& app, const QString& mode)
{
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly)) return 2;
    const QJsonDocument document = QJsonDocument::fromJson(input.read(16384));
    const QJsonObject options = document.object();
    const QString archive = options.value(QStringLiteral("archive")).toString();
    const QString keyPath = options.value(QStringLiteral("key_file")).toString();
    const QString wrongKeyPath = options.value(QStringLiteral("wrong_key_file")).toString();
    const QString resourcePath = options.value(QStringLiteral("resource_path"))
        .toString(QStringLiteral("C:/PeareInput/sample.txt"));
    const QByteArray expectedHash = options.value(QStringLiteral("expected_sha256"))
        .toString(QStringLiteral("931b99a0455cb56c50642cada2e5048efda927f8bb4e861a1ed9c0d2b67ce6ff")).toLatin1();
    QString password = options.value(QStringLiteral("password")).toString();
    QString passphrase = options.value(QStringLiteral("passphrase")).toString();
    const bool encryptedKey = mode == QStringLiteral("encrypted-key") ||
        mode == QStringLiteral("encrypted-key-retry") || mode == QStringLiteral("encrypted-key-kdf-limit");
    if (archive.isEmpty() || keyPath.isEmpty() || password.isEmpty() ||
        (mode != QStringLiteral("key") && mode != QStringLiteral("password") &&
         mode != QStringLiteral("key-only") && mode != QStringLiteral("password-only") &&
         mode != QStringLiteral("cancel-retry") && mode != QStringLiteral("wrong-key-retry") &&
         mode != QStringLiteral("key-to-password") && mode != QStringLiteral("password-to-key") &&
         !encryptedKey) || (encryptedKey && passphrase.isEmpty()) ||
        ((mode == QStringLiteral("wrong-key-retry") || mode == QStringLiteral("key-to-password")) &&
         wrongKeyPath.isEmpty())) return 2;

    if (mode == QStringLiteral("key-only") || mode == QStringLiteral("password-only")) {
        peare_opener_handle opener = nullptr;
        if (peare_opener_create(&opener) != PEARE_STATUS_OK || !opener) return 3;
        const QByteArray path = archive.toUtf8();
        const peare_status status = peare_opener_open_file(opener, path.constData());
        peare_opener_destroy(opener);
        const peare_status expected = mode == QStringLiteral("key-only")
            ? PEARE_STATUS_PRIVATE_KEY_REQUIRED : PEARE_STATUS_PASSWORD_REQUIRED;
        if (status != expected) {
            std::fprintf(stderr, "Unexpected single-method credential status.\n");
            return 3;
        }
    }

    int choices = 0, keyDialogs = 0, passwordDialogs = 0, passphraseDialogs = 0, warnings = 0, cancellations = 0;
    bool unexpected = false;
    QPointer<QFileDialog> currentFileDialog;
    QString selectedKeyPath;
    CredentialDialogObserver observer;
    app.installEventFilter(&observer);
    QTimer driver;
    driver.setInterval(20);
    QObject::connect(&driver, &QTimer::timeout, &window, [&] {
        QWidget* active = QApplication::activeModalWidget();
        if (!active) return;
        if (unexpected) {
            if (QDialog* dialog = qobject_cast<QDialog*>(active)) dialog->reject();
            return;
        }
        if (QFileDialog* file = qobject_cast<QFileDialog*>(active)) {
            if (currentFileDialog != file) {
                currentFileDialog = file;
                ++keyDialogs;
                if (keyDialogs > 8) { unexpected = true; file->reject(); return; }
                if (mode == QStringLiteral("cancel-retry") && cancellations == 0) {
                    ++cancellations;
                    QDialogButtonBox* buttons = file->findChild<QDialogButtonBox*>();
                    QPushButton* cancel = buttons ? buttons->button(QDialogButtonBox::Cancel) : nullptr;
                    if (!cancel) { unexpected = true; file->reject(); return; }
                    cancel->click();
                    return;
                }
                selectedKeyPath = (mode == QStringLiteral("wrong-key-retry") ||
                                   mode == QStringLiteral("key-to-password")) && keyDialogs == 1
                    ? wrongKeyPath : keyPath;
                file->setDirectory(QFileInfo(selectedKeyPath).absolutePath());
            }
            QFileSystemModel* model = file->findChild<QFileSystemModel*>(QStringLiteral("qt_filesystem_model"));
            QLineEdit* name = file->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
            QDialogButtonBox* buttons = file->findChild<QDialogButtonBox*>();
            QPushButton* open = buttons ? buttons->button(QDialogButtonBox::Open) : nullptr;
            if (!model || !name || !open) { unexpected = true; file->reject(); return; }
            if (!model->index(QFileInfo(selectedKeyPath).absoluteFilePath()).isValid()) return;
            file->selectFile(QFileInfo(selectedKeyPath).fileName());
            name->setText(QFileInfo(selectedKeyPath).fileName());
            const QStringList selected = file->selectedFiles();
            if (open->isEnabled() && selected.size() == 1 &&
                QFileInfo(selected.first()).absoluteFilePath() == QFileInfo(selectedKeyPath).absoluteFilePath())
                open->click();
            return;
        }
        if (QInputDialog* dialog = qobject_cast<QInputDialog*>(active)) {
            if (dialog->objectName() == QStringLiteral("credentialKeyPassphraseDialog")) {
                ++passphraseDialogs;
                const bool invalid = dialog->labelText().contains(QStringLiteral("incorrect"), Qt::CaseInsensitive);
                if (!encryptedKey || passphraseDialogs > 2 ||
                    dialog->textEchoMode() != QLineEdit::Password ||
                    invalid != (passphraseDialogs == 2) ||
                    (passphraseDialogs == 2 && mode != QStringLiteral("encrypted-key-retry"))) {
                    unexpected = true; dialog->reject(); return;
                }
                dialog->setTextValue(mode == QStringLiteral("encrypted-key-retry") && passphraseDialogs == 1
                                     ? QStringLiteral("incorrect-test-passphrase") : passphrase);
                dialog->accept();
                return;
            }
            ++passwordDialogs;
            if (passwordDialogs > 8) { unexpected = true; dialog->reject(); return; }
            if (mode != QStringLiteral("password") && mode != QStringLiteral("password-only") &&
                mode != QStringLiteral("key-to-password") &&
                mode != QStringLiteral("password-to-key")) { unexpected = true; dialog->reject(); return; }
            dialog->setTextValue(mode == QStringLiteral("password-to-key")
                                 ? QStringLiteral("incorrect-test-password") : password);
            dialog->accept();
            return;
        }
        if (QDialog* dialog = qobject_cast<QDialog*>(active)) {
            if (dialog->objectName() == QStringLiteral("credentialChoiceDialog")) {
                const bool choosePassword = mode == QStringLiteral("password") ||
                    (mode == QStringLiteral("password-to-key") && choices == 0) ||
                    (mode == QStringLiteral("key-to-password") && choices == 1);
                const QString wanted = choosePassword
                    ? QStringLiteral("credentialPasswordButton") : QStringLiteral("credentialPrivateKeyButton");
                QPushButton* button = dialog->findChild<QPushButton*>(wanted);
                ++choices;
                if (!button || choices > 8) { unexpected = true; dialog->reject(); return; }
                button->click();
                return;
            }
            QLabel* label = dialog->findChild<QLabel*>(QStringLiteral("credentialWarningText"));
            const bool keyWarning = (mode == QStringLiteral("wrong-key-retry") ||
                                     mode == QStringLiteral("key-to-password")) &&
                label && label->text().contains(QStringLiteral("private key is invalid"), Qt::CaseInsensitive);
            const bool passwordWarning = mode == QStringLiteral("password-to-key") &&
                label && label->text().contains(QStringLiteral("password is incorrect"), Qt::CaseInsensitive);
            const bool kdfWarning = mode == QStringLiteral("encrypted-key-kdf-limit") &&
                label && label->text() == QStringLiteral("The private key derivation work limit was exceeded.");
            if (dialog->objectName() == QStringLiteral("credentialWarningDialog") &&
                (keyWarning || passwordWarning || kdfWarning)) {
                ++warnings;
                QDialogButtonBox* box = dialog->findChild<QDialogButtonBox*>(QStringLiteral("credentialWarningButtons"));
                QPushButton* ok = box ? box->button(QDialogButtonBox::Ok) : nullptr;
                if (!ok || warnings > 8) { unexpected = true; dialog->reject(); return; }
                ok->click();
                return;
            }
            unexpected = true;
            dialog->reject();
            return;
        }
        unexpected = true;
        if (QDialog* dialog = qobject_cast<QDialog*>(active)) dialog->reject();
    });
    window.resize(1280, 800);
    window.show();
    driver.start();
    window.openFilePath(archive);
    app.processEvents();
    if (mode == QStringLiteral("encrypted-key-kdf-limit")) {
        const bool selected = window.navigateToResource(resourcePath);
        app.processEvents();
        driver.stop();
        password.fill(QChar(0));
        passphrase.fill(QChar(0));
        if (selected || unexpected || choices != 0 || keyDialogs != 1 || passwordDialogs != 0 ||
            passphraseDialogs != 1 || warnings != 1 || observer.choicesShown != choices ||
            observer.keyDialogsShown != keyDialogs || observer.passwordDialogsShown != passwordDialogs ||
            observer.passphraseDialogsShown != passphraseDialogs || observer.warningsShown != warnings) {
            std::fprintf(stderr, "KDF limit dialog sequence did not match: choices=%d keys=%d passwords=%d passphrases=%d warnings=%d unexpected=%d.\n",
                         choices, keyDialogs, passwordDialogs, passphraseDialogs, warnings, unexpected ? 1 : 0);
            return 3;
        }
        std::printf("GUI credential scenario passed: %s.\n", mode.toUtf8().constData());
        return 0;
    }
    if (mode == QStringLiteral("cancel-retry")) {
        if (cancellations != 1 || window.navigateToResource(resourcePath)) {
            std::fprintf(stderr, "Credential cancellation was not respected.\n");
            return 3;
        }
        window.openFilePath(archive);
        app.processEvents();
    }
    const int dialogsBeforeNavigation = choices + keyDialogs + passwordDialogs + passphraseDialogs + warnings;
    const bool selected = window.navigateToResource(resourcePath);
    if (selected)
        window.requestSelectedPreview();
    app.processEvents();
    const int dialogsAfterNavigation = choices + keyDialogs + passwordDialogs + passphraseDialogs + warnings;
    driver.stop();
    password.fill(QChar(0));
    passphrase.fill(QChar(0));
    OffscreenPreviewDiagnostics diagnostics;
    if (!selected || !window.inspectOffscreenPreview(&diagnostics) || !diagnostics.leaf ||
        diagnostics.payloadSha256 != expectedHash ||
        !diagnostics.duplicatePaths.isEmpty() || unexpected || dialogsBeforeNavigation != dialogsAfterNavigation) {
        std::fprintf(stderr, "Credential navigation or payload verification failed: choices=%d keys=%d passwords=%d warnings=%d unexpected=%d.\n",
                     choices, keyDialogs, passwordDialogs, warnings, unexpected ? 1 : 0);
        return 3;
    }
    const bool valid = encryptedKey
        ? choices == 0 && keyDialogs == 1 && passwordDialogs == 0 && warnings == 0 &&
          passphraseDialogs == (mode == QStringLiteral("encrypted-key-retry") ? 2 : 1)
        : mode == QStringLiteral("key-only")
        ? choices == 0 && keyDialogs == 1 && passwordDialogs == 0
        : mode == QStringLiteral("password-only")
        ? choices == 0 && passwordDialogs == 1 && keyDialogs == 0
        : mode == QStringLiteral("password")
        ? choices == 1 && passwordDialogs == 1 && keyDialogs == 0
        : mode == QStringLiteral("key") ? choices == 1 && keyDialogs == 1 && passwordDialogs == 0
        : mode == QStringLiteral("cancel-retry") ? choices == 2 && keyDialogs == 2 && cancellations == 1
        : mode == QStringLiteral("wrong-key-retry") ? choices == 2 && keyDialogs == 2 && warnings == 1
        : choices == 2 && keyDialogs == 1 && passwordDialogs == 1 && warnings == 1;
    if (!valid || observer.choicesShown != choices || observer.keyDialogsShown != keyDialogs ||
        observer.passwordDialogsShown != passwordDialogs || observer.passphraseDialogsShown != passphraseDialogs ||
        observer.warningsShown != warnings) {
        std::fprintf(stderr, "Credential dialog sequence did not match: choices=%d keys=%d passwords=%d warnings=%d cancellations=%d.\n",
                     choices, keyDialogs, passwordDialogs, warnings, cancellations);
        return 3;
    }
    std::printf("GUI credential scenario passed: %s.\n", mode.toUtf8().constData());
    return 0;
}

static int runFileAssociationTest(MainWindow& window, QApplication& app,
                                  const QString& screenshotPath)
{
    QAction* action = window.findChild<QAction*>(QStringLiteral("fileAssociationsAction"));
    QMenu* settingsMenu = nullptr;
    for (QAction* menuAction : window.menuBar()->actions()) {
        if (menuAction->menu() && menuAction->text().remove(QLatin1Char('&')) ==
                QStringLiteral("Settings")) {
            settingsMenu = menuAction->menu();
            break;
        }
    }
    bool actionInToolbar = false;
    for (const QToolBar* toolbar : window.findChildren<QToolBar*>())
        actionInToolbar = actionInToolbar || toolbar->actions().contains(action);
    if (!action || !settingsMenu || !settingsMenu->actions().contains(action) ||
        actionInToolbar) {
        std::fprintf(stderr, "File associations action is not in Settings or a toolbar remains.\n");
        return 3;
    }
    QPixmap screenshot;
    int categories = 0;
    int extensions = 0;
    QTimer::singleShot(0, &window, [&screenshot, &categories, &extensions] {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        screenshot = dialog->grab();
        const QListWidget* categoryList = dialog->findChild<QListWidget*>(
            QStringLiteral("associationCategories"));
        categories = categoryList ? categoryList->count() : 0;
        for (const QListWidget* list : dialog->findChildren<QListWidget*>())
            if (list->objectName() == QStringLiteral("associationExtensions"))
                extensions += list->count();
        dialog->accept();
    });
    action->trigger();
    if (screenshot.isNull() || !screenshot.save(screenshotPath, "PNG") ||
        categories != 10 || extensions < 100) {
        std::fprintf(stderr, "File association dialog check failed: %d categories, %d extension choices.\n",
            categories, extensions);
        return 3;
    }
    std::printf("File association dialog passed: %d categories, %d extension choices.\n",
        categories, extensions);
    return 0;
}

static bool exerciseImagePreview(QWidget* preview, QApplication& app)
{
    auto* imageTabs = preview->findChild<QTabWidget*>(QStringLiteral("imageViewTabs"));
    const int selectedTab = imageTabs ? imageTabs->currentIndex() : 0;
    if (imageTabs) imageTabs->setCurrentIndex(0);
    app.processEvents();
    auto* view = preview->findChild<QGraphicsView*>(QStringLiteral("imagePreviewView"));
    if (!view || !view->scene() || view->scene()->items().size() != 1) return false;
    auto* item = qgraphicsitem_cast<QGraphicsPixmapItem*>(view->scene()->items().first());
    if (!item || item->pixmap().isNull()) return false;
    const QImage original = item->pixmap().toImage();
    auto* actual = preview->findChild<QAction*>(QStringLiteral("imageActualSize"));
    auto* fit = preview->findChild<QAction*>(QStringLiteral("imageFit"));
    auto* plus = preview->findChild<QAction*>(QStringLiteral("imageZoomIn"));
    auto* minus = preview->findChild<QAction*>(QStringLiteral("imageZoomOut"));
    auto* zoom = preview->findChild<QSpinBox*>(QStringLiteral("imageZoomPercent"));
    if (!actual || !fit || !plus || !minus || !zoom) return false;
    if (auto* frames = preview->findChild<QComboBox*>(QStringLiteral("imageFrameSelector"))) {
        const int selected = frames->currentIndex();
        for (int index = 0; index < frames->count(); ++index) {
            frames->setCurrentIndex(index);
            app.processEvents();
            if (item->pixmap().size() != frames->itemData(index).toSize() ||
                view->scene()->items().size() != 1 || view->property("frameIndex").toInt() != index) return false;
        }
        frames->setCurrentIndex(selected);
        app.processEvents();
    }
    actual->trigger();
    if (!qFuzzyCompare(view->transform().m11(), qreal(1.0))) return false;
    plus->trigger();
    if (view->transform().m11() <= 1.0) return false;
    minus->trigger();
    if (!qFuzzyCompare(view->transform().m11(), qreal(1.0))) return false;
    zoom->setValue(400);
    if (!qFuzzyCompare(view->transform().m11(), qreal(4.0))) return false;
    app.processEvents();
    if (view->horizontalScrollBar()->maximum() > 0) {
        view->horizontalScrollBar()->setValue(0);
        const QPoint center = view->viewport()->rect().center();
        QMouseEvent press(QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, center - QPoint(40, 0), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, center - QPoint(40, 0), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &press);
        QApplication::sendEvent(view->viewport(), &move);
        QApplication::sendEvent(view->viewport(), &release);
        if (view->horizontalScrollBar()->value() <= 0) return false;
    }
    actual->trigger();
    const QPoint center = view->viewport()->rect().center();
    QWheelEvent wheel(center, view->viewport()->mapToGlobal(center), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(view->viewport(), &wheel);
    if (view->transform().m11() <= 1.0) return false;
    fit->trigger();
    app.processEvents();
    const qreal scale = view->transform().m11();
    if (!view->property("fitMode").toBool() || scale <= 0 || scale > 1.0 ||
        original.width() * scale > view->viewport()->width() + 1 ||
        original.height() * scale > view->viewport()->height() + 1 ||
        view->dragMode() != QGraphicsView::ScrollHandDrag || item->pixmap().toImage() != original) return false;
    if (auto* tabs = preview->findChild<QTabWidget*>(QStringLiteral("imagePreviewTabs"))) {
        tabs->setCurrentIndex(1);
        app.processEvents();
        auto* text = tabs->currentWidget();
        if (!qobject_cast<QPlainTextEdit*>(text) || text->width() < tabs->width() - 12) return false;
        tabs->setCurrentIndex(0);
        app.processEvents();
    }
    if (imageTabs) imageTabs->setCurrentIndex(selectedTab);
    app.processEvents();
    return true;
}

static bool capturePreviewActions(MainWindow& window, QApplication& app, const QString& outputPath)
{
    const QString manifest = qEnvironmentVariable("PEARE_PREVIEW_CAPTURE_ACTIONS");
    if (manifest.isEmpty()) return true;
    QFile input(manifest);
    if (!input.open(QIODevice::ReadOnly)) return false;
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(input.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray()) return false;
    const QDir directory(QFileInfo(outputPath).absolutePath());
    for (const auto& value : document.array()) {
        const auto step = value.toObject();
        if (step.contains(QStringLiteral("view"))) {
            auto* action = window.findChild<QAction*>(step.value(QStringLiteral("view")).toString() ==
                QStringLiteral("tree") ? QStringLiteral("treeViewAction") : QStringLiteral("detailsViewAction"));
            if (!action) return false;
            action->trigger();
        }
        if (step.contains(QStringLiteral("select")) &&
            !window.navigateToResource(step.value(QStringLiteral("select")).toString())) return false;
        if (step.contains(QStringLiteral("panes"))) {
            auto* splitter = window.findChild<QSplitter*>(QStringLiteral("workspaceSplitter"));
            if (!splitter) return false;
            QList<int> sizes;
            for (const auto& size : step.value(QStringLiteral("panes")).toArray()) sizes.append(size.toInt());
            splitter->setSizes(sizes);
        }
        if (step.contains(QStringLiteral("tree"))) {
            auto* action = window.findChild<QAction*>(QStringLiteral("showTreePaneAction"));
            if (!action) return false;
            action->setChecked(step.value(QStringLiteral("tree")).toBool());
        }
        app.processEvents();
        if (step.value(QStringLiteral("preview")).toBool()) window.requestSelectedPreview();
        app.processEvents();
        if (step.value(QStringLiteral("fit_columns")).toBool()) {
            auto* details = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
            if (!details) return false;
            details->resizeColumnToContents(1);
            details->resizeColumnToContents(2);
        }
        if (step.value(QStringLiteral("font_last_page")).toBool()) {
            auto* next = window.findChild<QToolButton*>(QStringLiteral("fontGlyphMapNextButton"));
            if (!next) return false;
            while (next->isEnabled()) next->click();
        }
        for (const auto& choice : {qMakePair(QStringLiteral("font_tab"), QStringLiteral("fontPreviewTabs")),
                                   qMakePair(QStringLiteral("image_tab"), QStringLiteral("imageViewTabs"))}) {
            if (!step.contains(choice.first)) continue;
            auto* tabs = window.findChild<QTabWidget*>(choice.second);
            const int index = step.value(choice.first).toInt();
            if (!tabs || index < 0 || index >= tabs->count()) return false;
            tabs->setCurrentIndex(index);
        }
        if (step.contains(QStringLiteral("frame"))) {
            auto* frames = window.findChild<QComboBox*>(QStringLiteral("imageFrameSelector"));
            const int index = step.value(QStringLiteral("frame")).toInt();
            if (!frames || index < 0 || index >= frames->count()) return false;
            frames->setCurrentIndex(index);
        }
        if (step.contains(QStringLiteral("zoom"))) {
            auto* zoom = window.findChild<QSpinBox*>(QStringLiteral("imageZoomPercent"));
            if (!zoom) return false;
            zoom->setValue(step.value(QStringLiteral("zoom")).toInt());
        }
        if (step.value(QStringLiteral("fit")).toBool()) {
            auto* fit = window.findChild<QAction*>(QStringLiteral("imageFit"));
            if (!fit) return false;
            fit->trigger();
        }
        if (step.contains(QStringLiteral("scroll")) || step.contains(QStringLiteral("scroll_to"))) {
            QWidget* content = window.findChild<QWidget*>(QStringLiteral("previewContent"));
            while (content && !qobject_cast<QScrollArea*>(content)) content = content->parentWidget();
            auto* area = qobject_cast<QScrollArea*>(content);
            if (!area) return false;
            app.processEvents();
            if (step.contains(QStringLiteral("scroll_to"))) {
                auto* target = window.findChild<QWidget*>(step.value(QStringLiteral("scroll_to")).toString());
                if (!target) return false;
                area->verticalScrollBar()->setValue(target->mapTo(area->widget(), QPoint(0, 0)).y());
            } else {
                const double fraction = qBound(0.0, step.value(QStringLiteral("scroll")).toDouble(), 1.0);
                area->verticalScrollBar()->setValue(int(area->verticalScrollBar()->maximum() * fraction));
            }
        }
        if (step.contains(QStringLiteral("export_png"))) {
            auto* converted = window.findChild<QAction*>(QStringLiteral("exportConvertedAction"));
            if (!converted || !converted->isEnabled()) return false;
            QAction* png = converted;
            if (converted->menu()) {
                png = nullptr;
                for (auto* action : converted->menu()->actions())
                    if (action->text().contains(QStringLiteral("(.png)"))) png = action;
            }
            if (!png) return false;
            const QString destination = step.value(QStringLiteral("export_png")).toString();
            bool accepted = false;
            QTimer driver;
            QObject::connect(&driver, &QTimer::timeout, &window, [&] {
                auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                dialog->setDirectory(destination);
                accepted = QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            });
            driver.start(10);
            QTimer watchdog;
            watchdog.setSingleShot(true);
            QObject::connect(&watchdog, &QTimer::timeout, &window, [] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
            });
            watchdog.start(5000);
            png->trigger();
            driver.stop();
            watchdog.stop();
            if (!accepted || QDir(destination).entryList({QStringLiteral("*.png")}, QDir::Files).isEmpty()) return false;
        }
        app.processEvents();
        if (step.contains(QStringLiteral("font_sizes"))) {
            auto* overview = window.findChild<QWidget*>(QStringLiteral("fontSamplesOverview"));
            const int expected = step.value(QStringLiteral("font_sizes")).toInt();
            if (!overview || !overview->isVisible() || overview->property("sampleCount").toInt() != expected) return false;
            overview->repaint();
            const auto bounds = overview->property("sampleRects").toList();
            if (bounds.size() != expected) return false;
            qreal previousWidth = 0;
            for (const auto& value : bounds) {
                const auto rectangle = value.toRectF();
                if (!QRectF(overview->rect()).contains(rectangle) || rectangle.width() <= previousWidth) return false;
                previousWidth = rectangle.width();
            }
            std::printf("GUI_CAPTURE_FONT_SIZES count=%d visible=%d\n", expected, expected);
        }
        if (step.contains(QStringLiteral("overview_images"))) {
            auto* overview = window.findChild<QListWidget*>(QStringLiteral("imageOverview"));
            const int expected = step.value(QStringLiteral("overview_images")).toInt();
            if (!overview || !overview->isVisible() || overview->count() != expected) return false;
            for (int i = 0; i < expected; ++i)
                if (!overview->viewport()->rect().contains(overview->visualItemRect(overview->item(i)))) return false;
            std::printf("GUI_CAPTURE_OVERVIEW images=%d visible=%d\n", expected, expected);
        }
        if (step.value(QStringLiteral("image_fully_visible")).toBool()) {
            auto* view = window.findChild<QGraphicsView*>(QStringLiteral("imagePreviewView"));
            if (!view || !view->isVisible() || !view->scene() ||
                !view->viewport()->rect().contains(view->mapFromScene(view->scene()->sceneRect()).boundingRect())) return false;
            std::printf("GUI_CAPTURE_IMAGE_FULLY_VISIBLE\n");
        }
        for (const auto& name : step.value(QStringLiteral("fully_visible")).toArray()) {
            auto* widget = window.findChild<QWidget*>(name.toString());
            if (!widget) return false;
            QWidget* ancestor = widget->parentWidget();
            while (ancestor && !qobject_cast<QScrollArea*>(ancestor)) ancestor = ancestor->parentWidget();
            auto* area = qobject_cast<QScrollArea*>(ancestor);
            if (!area || !area->viewport()->rect().contains(QRect(widget->mapTo(area->viewport(), QPoint(0, 0)), widget->size()))) {
                std::fprintf(stderr, "Capture widget is clipped: %s.\n", name.toString().toUtf8().constData());
                if (area) {
                    const QPoint point = widget->mapTo(area->viewport(), QPoint(0, 0));
                    std::fprintf(stderr, "Widget %d,%d %dx%d; viewport %dx%d.\n", point.x(), point.y(),
                        widget->width(), widget->height(), area->viewport()->width(), area->viewport()->height());
                }
                window.grab().save(directory.filePath(QStringLiteral("clipped.png")), "PNG");
                return false;
            }
        }
        const QString file = step.value(QStringLiteral("capture")).toString();
        if (!file.isEmpty() && (QFileInfo(file).fileName() != file ||
            !window.grab().save(directory.filePath(file), "PNG"))) return false;
    }
    return true;
}

static int runPreview(MainWindow& window, QApplication& app, const QString& sourcePath,
                      const QString& resourcePath, const QString& screenshotPath)
{
    bool widthOk = false;
    bool heightOk = false;
    int width = qEnvironmentVariableIntValue("PEARE_GUI_TEST_WIDTH", &widthOk);
    int height = qEnvironmentVariableIntValue("PEARE_GUI_TEST_HEIGHT", &heightOk);
    if (!widthOk || width < 900) width = 1280;
    if (!heightOk || height < 560) height = 800;
    window.resize(width, height);
    window.show();
    window.openFilePath(sourcePath, QString::fromUtf8(qgetenv("PEARE_PREVIEW_PASSWORD")));
    app.processEvents();

    const bool selected = resourcePath.isEmpty()
        ? window.navigateToFirstLeafResource()
        : window.navigateToResource(resourcePath);
    if (!selected) {
        std::fprintf(stderr, "Resource path was not found in the Peare navigation tree.\n");
        return 3;
    }
    if (window.selectedResourceIsFileEntry() &&
        !window.selectedFileEntryPreviewDeferred()) {
        std::fprintf(stderr, "Selecting a file entry loaded its preview eagerly.\n");
        return 4;
    }
    window.requestSelectedPreview();
    app.processEvents();

    QEventLoop iconLoadLoop;
    bool iconLoadCompleted = false;
    window.startBackgroundIconLoading(QString(), [&iconLoadLoop, &iconLoadCompleted](size_t) {
        iconLoadCompleted = true;
        iconLoadLoop.quit();
    });
    QTimer::singleShot(90000, &iconLoadLoop, &QEventLoop::quit);
    iconLoadLoop.exec();
    if (!iconLoadCompleted) {
        std::fprintf(stderr, "Configured icon loading did not complete.\n");
        return 4;
    }

    const QWidget* preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
    if (!preview) {
        std::fprintf(stderr, "The Peare preview pane was not created.\n");
        return 3;
    }
    if (qgetenv("PEARE_PREVIEW_SCROLL_BOTTOM") == QByteArrayLiteral("1")) {
        QWidget* ancestor = preview->parentWidget();
        while (ancestor && !qobject_cast<QScrollArea*>(ancestor))
            ancestor = ancestor->parentWidget();
        if (QScrollArea* area = qobject_cast<QScrollArea*>(ancestor))
            area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
        app.processEvents();
    }

    int previewTextViews = 0;
    for (QPlainTextEdit* text : preview->findChildren<QPlainTextEdit*>()) {
        if (!text->toPlainText().trimmed().isEmpty()) ++previewTextViews;
    }

    int previewImages = 0;
    const auto imageButtons = preview->findChildren<QToolButton*>(QStringLiteral("previewImageButton"));
    for (auto* button : imageButtons) {
        if (button->icon().isNull() || button->property("previewImageSize").toSize().isEmpty()) return 3;
        ++previewImages;
    }
    if (!imageButtons.isEmpty()) {
        bool inspectedImage = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("imageInspectorDialog"));
            if (dialog) { inspectedImage = exerciseImagePreview(dialog, app); dialog->accept(); }
        });
        imageButtons.first()->click();
        if (!inspectedImage) {
            std::fprintf(stderr, "Group image inspector did not pass its image controls.\n");
            return 3;
        }
    }
    if (preview->findChild<QGraphicsView*>(QStringLiteral("imagePreviewView"))) {
        if (!exerciseImagePreview(const_cast<QWidget*>(preview), app)) {
            std::fprintf(stderr, "Image preview fit, zoom, pan or metadata checks failed.\n");
            return 3;
        }
        auto* frames = preview->findChild<QComboBox*>(QStringLiteral("imageFrameSelector"));
        previewImages += frames ? frames->count() : 1;
    }
    int previewTextLabels = 0;
    int previewGrids = 0;
    for (QLabel* label : preview->findChildren<QLabel*>()) {
        const QPixmap pixmap = label->property("pixmap").value<QPixmap>();
        if (!pixmap.isNull()) ++previewImages;
        if (!label->text().trimmed().isEmpty()) ++previewTextLabels;
        const QVariant expectedItems = label->property("previewGridExpectedItems");
        if (expectedItems.isValid()) {
            ++previewGrids;
            const int expected = expectedItems.toInt();
            const int pageCount = label->property("previewGridPageCount").toInt();
            const int pageSize = label->property("previewGridPageSize").toInt();
            auto* next = preview->findChild<QToolButton*>(
                QStringLiteral("fontGlyphMapNextButton"));
            auto* previous = preview->findChild<QToolButton*>(
                QStringLiteral("fontGlyphMapPreviousButton"));
            if (expected <= 0 || pageCount <= 0 || pageSize <= 0 || !next || !previous) {
                std::fprintf(stderr, "Preview glyph pagination controls are incomplete.\n");
                return 3;
            }
            for (int page = 0; page < pageCount; ++page) {
                const int cells = label->property("previewGridCellCount").toInt();
                const int rendered = label->property("previewGridRenderedCount").toInt();
                const int pageIndex = label->property("previewGridPageIndex").toInt();
                const int expectedPageCells = qMin(pageSize, expected - page * pageSize);
                if (pageIndex != page || cells != expectedPageCells || rendered < 0 ||
                    rendered > cells) {
                    std::fprintf(stderr,
                                 "Preview grid page %d is incomplete: expected %d cells, found %d cells and %d glyphs with visible pixels.\n",
                                 page + 1, expectedPageCells, cells, rendered);
                    return 3;
                }
                if (page + 1 < pageCount) {
                    next->click();
                    app.processEvents();
                }
            }
            while (label->property("previewGridPageIndex").toInt() > 0) {
                previous->click();
                app.processEvents();
            }
        }
    }

    if (previewImages == 0 && previewTextViews == 0 && previewTextLabels == 0) {
        std::fprintf(stderr, "The selected tree path produced no visible preview content.\n");
        return 3;
    }

    OffscreenPreviewDiagnostics diagnostics;
    const bool inspected = window.inspectOffscreenPreview(&diagnostics);
    if (diagnostics.selectedType == QStringLiteral("RT_GROUP_ICON")) {
        for (const auto* text : preview->findChildren<QPlainTextEdit*>()) {
            if (text->lineWrapMode() != QPlainTextEdit::NoWrap ||
                text->width() < preview->width() - 32) {
                std::fprintf(stderr, "Icon metadata does not use the preview width without wrapping.\n");
                return 3;
            }
        }
    }
    QJsonArray duplicatePaths;
    for (const QString& path : diagnostics.duplicatePaths)
        duplicatePaths.append(path);
    QJsonObject inspection;
    inspection.insert(QStringLiteral("leaf"), diagnostics.leaf);
    inspection.insert(QStringLiteral("type"), diagnostics.selectedType);
    inspection.insert(QStringLiteral("size"), static_cast<qint64>(diagnostics.dataSize));
    inspection.insert(QStringLiteral("sha256"), QString::fromLatin1(diagnostics.payloadSha256));
    inspection.insert(QStringLiteral("preview_images"), diagnostics.previewImageCount);
    inspection.insert(QStringLiteral("preview_text_characters"), diagnostics.previewTextCharacters);
    inspection.insert(QStringLiteral("duplicate_paths"), duplicatePaths);
    inspection.insert(QStringLiteral("error"), diagnostics.error);
    std::printf("GUI_INSPECTION %s\n",
                QJsonDocument(inspection).toJson(QJsonDocument::Compact).constData());
    if (!inspected) {
        std::fprintf(stderr, "GUI inspection failed: %s\n",
                     diagnostics.error.toUtf8().constData());
        return 3;
    }

    if (!capturePreviewActions(window, app, screenshotPath)) {
        std::fprintf(stderr, "Offscreen preview capture actions failed.\n");
        return 4;
    }
    const QPixmap screenshot = window.grab();
    if (screenshot.isNull() || screenshot.width() < 640 || screenshot.height() < 400 ||
        !screenshot.save(screenshotPath, "PNG")) {
        std::fprintf(stderr, "Could not save the GUI preview image.\n");
        return 4;
    }

    std::printf("Saved Peare GUI preview for '%s' (%d images, %d text views, %d text labels, %d complete grids).\n",
                resourcePath.toUtf8().constData(), previewImages,
                previewTextViews, previewTextLabels, previewGrids);
    return 0;
}

static int runArchiveTest(MainWindow& window, QApplication& app, const QString& path)
{
    window.show();
    const QString password = QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD"));
    if (password.isEmpty()) window.openFilePath(path);
    else window.openFilePath(path, password);
    app.processEvents();
    QAction* action = window.findChild<QAction*>(QStringLiteral("testArchiveAction"));
    if (!action || !action->isEnabled()) {
        std::fprintf(stderr, "Test archive action was not enabled for the opened file.\n");
        return 3;
    }
    const bool cancel = qEnvironmentVariableIntValue("PEARE_GUI_TEST_CANCEL_ARCHIVE") != 0;
    bool cancelDriven = false;
    int heartbeats = 0;
    QTimer heartbeat;
    QObject::connect(&heartbeat, &QTimer::timeout, &window, [&] {
        ++heartbeats;
        if (cancel && !cancelDriven) {
            auto* progress = window.findChild<QProgressDialog*>(QStringLiteral("archiveTestProgress"));
            auto* button = progress ? progress->findChild<QPushButton*>() : nullptr;
            if (button) { cancelDriven = true; button->click(); }
        }
    });
    heartbeat.start(0);
    QElapsedTimer elapsed;
    elapsed.start();
    action->trigger();
    heartbeat.stop();
    app.processEvents();
    const QLabel* status = window.findChild<QLabel*>(QStringLiteral("resourceStatusLabel"));
    if (!status || !status->text().startsWith(cancel ? QStringLiteral("Archive test canceled") : QStringLiteral("Archive test passed")) ||
        (cancel && !cancelDriven) || !window.property("archiveTestUsesWorker").toBool() || heartbeats == 0) {
        std::fprintf(stderr, "The GUI archive test result or worker responsiveness check failed.\n");
        return 4;
    }
    const QJsonObject report{{QStringLiteral("uses_worker"), window.property("archiveTestUsesWorker").toBool()},
        {QStringLiteral("interactive_priority"), window.property("archiveTestInteractivePriority").toBool()},
        {QStringLiteral("heartbeats"), heartbeats}, {QStringLiteral("cancelled"), cancel},
        {QStringLiteral("elapsed_ms"), double(elapsed.elapsed())},
        {QStringLiteral("resources"), window.property("archiveTestResources").toDouble()},
        {QStringLiteral("bytes"), window.property("archiveTestBytes").toDouble()}};
    std::printf("GUI_ARCHIVE_TEST %s\n", QJsonDocument(report).toJson(QJsonDocument::Compact).constData());
    if (window.property("archiveTestBytes").toDouble() > 0 && !window.navigateToFirstLeafResource()) {
        std::fprintf(stderr, "The browser session was not usable after the independent archive test.\n");
        return 4;
    }
    if (cancel) { std::printf("GUI archive test canceled.\n"); return 0; }
    std::printf("GUI archive test passed: %s\n", path.toUtf8().constData());
    return 0;
}

static int runNestedSelectionTest(MainWindow& window, const QString& archivePath,
                                  const QString& resourcePath,
                                  const QString& exportPath = QString())
{
    QString error;
    if (!window.runOffscreenNestedSelectionScenario(
            archivePath, resourcePath, &error, exportPath)) {
        std::fprintf(stderr, "Nested selection test failed: %s\n",
                     error.toUtf8().constData());
        return 3;
    }
    std::printf("Nested selection stayed lazy until expansion: %s\n",
                resourcePath.toUtf8().constData());
    return 0;
}

static int runWorkflowTest(MainWindow& window, QApplication& app, const QStringList& arguments)
{
    QFile scenarioFile(arguments.at(4));
    if (!scenarioFile.open(QIODevice::ReadOnly)) return 2;
    const QJsonObject scenario = QJsonDocument::fromJson(scenarioFile.readAll()).object();
    const QString resourcePath = scenario.value(QStringLiteral("resource_path")).toString();
    const QByteArray expectedHash = scenario.value(QStringLiteral("expected_sha256")).toString().toLatin1();
    if (resourcePath.isEmpty() || expectedHash.size() != 64) return 2;
    const int iterations = qBound(2, scenario.value(QStringLiteral("iterations")).toInt(32), 100);
    QJsonArray samples;
    window.show();
    for (int iteration = 0; iteration < iterations; ++iteration) {
        window.openFilePath(arguments.at(2));
        if (!window.navigateToResource(resourcePath) || !window.selectedFileEntryPreviewDeferred()) return 3;
        window.requestSelectedPreview();
        app.processEvents();
        OffscreenPreviewDiagnostics diagnostics;
        if (!window.inspectOffscreenPreview(&diagnostics) || diagnostics.payloadSha256 != expectedHash) return 4;
        auto* filter = window.findChild<QLineEdit*>(QStringLiteral("nameFilter"));
        filter->setText(QFileInfo(resourcePath).fileName());
        filter->clear();
        auto* toggle = window.findChild<QToolButton*>(QStringLiteral("previewPaneToggle"));
        toggle->click();
        toggle->click();
        auto* up = window.findChild<QToolButton*>(QStringLiteral("navigateUpButton"));
        auto* back = window.findChild<QToolButton*>(QStringLiteral("navigateBackButton"));
        if (up->isEnabled()) up->click();
        if (back->isEnabled()) back->click();
        window.openFilePath(arguments.at(3));
        app.processEvents();
        auto* preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
        if (!preview || !exerciseImagePreview(preview, app)) return 5;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        app.processEvents();
        QJsonObject sample;
        sample.insert(QStringLiteral("iteration"), iteration);
        sample.insert(QStringLiteral("widgets"), QApplication::allWidgets().size());
        sample.insert(QStringLiteral("objects"), window.findChildren<QObject*>().size());
        sample.insert(QStringLiteral("scenes"), window.findChildren<QGraphicsScene*>().size());
        samples.append(sample);
    }
    QJsonObject report;
    report.insert(QStringLiteral("iterations"), iterations);
    report.insert(QStringLiteral("samples"), samples);
    QFile reportFile(arguments.at(5));
    if (!reportFile.open(QIODevice::WriteOnly) || reportFile.write(QJsonDocument(report).toJson()) < 0) return 6;
    if (!window.grab().save(arguments.at(6), "PNG")) return 7;
    std::printf("Persistent GUI archive/image workflow passed: %d iterations.\n", iterations);
    return 0;
}

static int runExecutableIconsTest(MainWindow& window, QApplication& app, const QStringList& arguments)
{
    window.resize(1000, 650);
    window.show();
    window.openFilePath(arguments.at(2));
    auto* tree = window.findChild<QTreeWidget*>(QStringLiteral("browserTree"));
    auto* details = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
    auto* treeAction = window.findChild<QAction*>(QStringLiteral("treeViewAction"));
    auto* detailsAction = window.findChild<QAction*>(QStringLiteral("detailsViewAction"));
    auto* refresh = window.findChild<QAction*>(QStringLiteral("refreshSourceAction"));
    if (!tree || !details || !treeAction || !detailsAction || !refresh) return 2;
    SettingsIcons settings;
    const QImage generic = settings.iconForFileName(QStringLiteral("file.exe")).pixmap(16, 16).toImage();
    const QStringList names{QStringLiteral("windows.exe"), QStringLiteral("os2.exe"), QStringLiteral("plain.exe")};
    QHash<QString, QVector<QImage>> expected;
    for (const QString& name : names) {
        pearegui::Session oracle;
        if (!oracle.openFile(QDir(arguments.at(3)).filePath(name))) continue;
        for (size_t folder = 0; folder < oracle.folderCount(); ++folder) {
            for (size_t index = 0; index < oracle.resourceCount(folder); ++index) {
                auto resource = oracle.openResource(folder, index);
                const auto context = resource.context();
                const QString type = context.platform == PEARE_PLATFORM_OS2
                    ? QStringLiteral("RT_POINTER") : QStringLiteral("RT_GROUP_ICON");
                if (context.type != type || expected.contains(name)) continue;
                const auto preview = pearegui::decode(resource, &oracle);
                for (const auto& image : preview.images)
                    expected[name].append(QIcon(QPixmap::fromImage(image)).pixmap(16, 16).toImage());
            }
        }
    }
    if (expected.value(names[0]).isEmpty() || expected.value(names[1]).isEmpty() || expected.contains(names[2])) return 3;
    auto ready = [&](bool detailsVisible) {
        for (const QString& name : names) {
            const auto items = tree->findItems(name, Qt::MatchExactly | Qt::MatchRecursive);
            if (items.size() != 1) return false;
            const QImage icon = items.first()->icon(0).pixmap(16, 16).toImage();
            if (name == names[2] ? icon != generic : icon == generic || !expected.value(name).contains(icon)) return false;
            if (detailsVisible) {
                const auto rows = details->findItems(name, Qt::MatchExactly);
                if (rows.size() != 1 || rows.first()->icon(0).cacheKey() != items.first()->icon(0).cacheKey()) return false;
            }
        }
        return true;
    };
    QJsonArray states;
    QHash<QString, qint64> cacheKeys;
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 0) treeAction->trigger();
        else detailsAction->trigger();
        if (pass == 2) refresh->trigger();
        QElapsedTimer timer;
        timer.start();
        while (!ready(pass != 0) && timer.elapsed() < 10000) {
            app.processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }
        if (!ready(pass != 0)) {
            window.grab().save(arguments.at(5), "PNG");
            std::fprintf(stderr, "Executable icons did not match decoded Windows/OS2 resources, pass %d.\n", pass);
            return 4;
        }
        for (const QString& name : names) {
            auto* item = tree->findItems(name, Qt::MatchExactly | Qt::MatchRecursive).first();
            const qint64 key = item->icon(0).cacheKey();
            if (pass && cacheKeys.value(name) != key) return 5;
            cacheKeys.insert(name, key);
            const quint64 reads = pearegui::fullPayloadRequestCount();
            if (!window.navigateToResource(name)) return 6;
            const auto* content = window.findChild<QWidget*>(QStringLiteral("previewContent"));
            const auto* metadata = content ? content->findChild<QLabel*>(QStringLiteral("resourceSelectionDetails")) : nullptr;
            if (!window.selectedResourceIsFileEntry() || !metadata || !metadata->property("previewDeferred").toBool() ||
                !content->findChildren<QPlainTextEdit*>().isEmpty() || !content->findChildren<QGraphicsView*>().isEmpty() ||
                pearegui::fullPayloadRequestCount() != reads) {
                window.grab().save(arguments.at(5), "PNG");
                std::fprintf(stderr, "Executable selection was not metadata-only: %s, pass %d.\n",
                    name.toUtf8().constData(), pass);
                return 6;
            }
        }
        states.append(QJsonObject{{QStringLiteral("pass"), pass}, {QStringLiteral("pixels_match"), true},
            {QStringLiteral("cache_reused"), pass > 0}, {QStringLiteral("preview_deferred"), true}});
    }
    QFile report(arguments.at(4));
    if (!report.open(QIODevice::WriteOnly) || report.write(QJsonDocument(states).toJson()) < 0 ||
        !window.grab().save(arguments.at(5), "PNG")) return 7;
    std::printf("Executable Windows/OS2 icons, GUI routing and cache reuse passed.\n");
    return 0;
}

static int runGuiIconsTest(MainWindow& window, const QString& screenshotPath)
{
    const int assetCount = static_cast<int>(pearegui::GuiIcon::Find) + 1;
    for (int index = 0; index < assetCount; ++index) {
        const QImage image = pearegui::guiIcon(static_cast<pearegui::GuiIcon>(index)).pixmap(32, 32).toImage();
        int ink = 0;
        int transparent = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (qAlpha(image.pixel(x, y)) > 128) ++ink;
                if (qAlpha(image.pixel(x, y)) == 0) ++transparent;
            }
        }
        if (image.isNull() || ink < 32 || transparent == 0) return 3;
    }
    const char* names[] = {"openFileAction", "openFolderAction", "addFilesToNewContainerAction",
        "addFilesAction", "extractSelectionAction", "testArchiveAction", "previewResourceAction", "deleteEntriesAction",
        "findFilesAction", "refreshSourceAction"};
    const pearegui::GuiIcon icons[] = {pearegui::GuiIcon::OpenFile, pearegui::GuiIcon::OpenFolder,
        pearegui::GuiIcon::CreateArchive, pearegui::GuiIcon::AddFiles, pearegui::GuiIcon::Extract,
        pearegui::GuiIcon::TestArchive, pearegui::GuiIcon::Preview, pearegui::GuiIcon::Delete,
        pearegui::GuiIcon::Find, pearegui::GuiIcon::Refresh};
    const int commands = int(sizeof(names) / sizeof(names[0]));
    for (int i = 0; i < commands; ++i) {
        const auto* action = window.findChild<QAction*>(QString::fromLatin1(names[i]));
        if (!action || action->icon().pixmap(32, 32).toImage() !=
            pearegui::guiIcon(icons[i]).pixmap(32, 32).toImage()) return 4;
    }
    const QImage find = pearegui::guiIcon(pearegui::GuiIcon::Find).pixmap(32, 32).toImage();
    if (find == pearegui::guiIcon(pearegui::GuiIcon::ZoomIn).pixmap(32, 32).toImage()) return 4;
    SearchDialog search(SearchLocation{}, &window);
    const auto* start = search.findChild<QPushButton*>(QStringLiteral("searchStart"));
    if (!start || start->icon().pixmap(32, 32).toImage() != find) return 4;
    const char* files[] = {"sample.7z", "sample.iso", "sample.vhdx", "sample.ttf", "sample.png", "sample.txt", "sample.fw"};
    const char* assets[] = {"archive", "optical", "disk", "font", "image", "text", "floppy"};
    SettingsIcons settings;
    for (int i = 0; i < 7; ++i) {
        const QIcon expected(QStringLiteral(":/filetypes/%1.ico").arg(QString::fromLatin1(assets[i])));
        if (pearegui::fileTypeIcon(QString::fromLatin1(files[i])).pixmap(32, 32).toImage() !=
            expected.pixmap(32, 32).toImage()) return 5;
    }
    const QIcon fileIcon = settings.iconForFileName(QStringLiteral("sample.txt"));
    const QIcon resourceIcon = settings.resourceIcon(QStringLiteral("RT_MANIFEST"));
    if (fileIcon.isNull() || resourceIcon.isNull() ||
        fileIcon.cacheKey() != settings.iconForFileName(QStringLiteral("other.TXT")).cacheKey() ||
        resourceIcon.cacheKey() != settings.resourceIcon(QStringLiteral("RT_MANIFEST")).cacheKey() ||
        fileIcon.pixmap(16, 16).toImage() != IconFromExt::get(QStringLiteral("txt")).pixmap(16, 16).toImage() ||
        resourceIcon.pixmap(16, 16).toImage() != IconFromExt::get(QStringLiteral("xml")).pixmap(16, 16).toImage()) return 6;
    const QImage configured = pearegui::guiIcon(pearegui::GuiIcon::Find).pixmap(16, 16).toImage();
    SettingsIcons::ConfiguredImages configuredImages;
    for (const QString& type : {QStringLiteral("RT_MANIFEST"), QStringLiteral("RT_FOLDER_OPEN"),
                               QStringLiteral("RT_FOLDER_CLOSE")})
        configuredImages.insert(type, configured);
    settings.applyConfiguredImages(configuredImages);
    if (settings.resourceIcon(QStringLiteral("RT_MANIFEST")).pixmap(16, 16).toImage() != configured ||
        settings.folderOpenIcon().pixmap(16, 16).toImage() != configured ||
        settings.folderCloseIcon().pixmap(16, 16).toImage() != configured) return 6;
    window.show();
    QApplication::processEvents();
    auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("mainToolbar"));
    auto* addAction = window.findChild<QAction*>(QStringLiteral("addFilesAction"));
    auto* addButton = toolbar ? qobject_cast<QToolButton*>(toolbar->widgetForAction(addAction)) : nullptr;
    if (!addButton || !addButton->menu() || addButton->popupMode() != QToolButton::MenuButtonPopup) {
        std::fprintf(stderr, "The Add split-menu control is missing.\n");
        return 8;
    }
    const bool addEnabled = addAction->isEnabled();
    for (bool enabled : {false, true}) {
        addAction->setEnabled(enabled);
        QApplication::processEvents();
        QStyleOptionToolButton option;
        option.initFrom(addButton);
        option.features = QStyleOptionToolButton::MenuButtonPopup;
        option.subControls = QStyle::SC_ToolButton | QStyle::SC_ToolButtonMenu;
        const QRect menu = addButton->style()->subControlRect(
            QStyle::CC_ToolButton, &option, QStyle::SC_ToolButtonMenu, addButton);
        if (menu.isEmpty() || !addButton->rect().contains(menu)) {
            std::fprintf(stderr, "The Add menu area is outside the button.\n");
            return 8;
        }
        const QImage image = addButton->grab().toImage()
            .scaled(addButton->size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .copy(menu.adjusted(1, 1, -1, -1));
        int dark = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) > 128 && qGray(image.pixel(x, y)) < 40) ++dark;
        if (image.isNull() || dark * 3 > image.width() * image.height()) {
            std::fprintf(stderr, "The Add menu area has a dark background: %d pixels, enabled=%d.\n", dark, int(enabled));
            return 8;
        }
    }
    addAction->setEnabled(addEnabled);
    if (!window.grab().save(screenshotPath, "PNG")) return 7;
    std::printf("GUI icon family passed: %d assets, %d commands, 7 association categories.\n", assetCount, commands);
    std::printf("System file icons, resource cache and configured overrides passed.\n");
    std::printf("Toolbar split-menu rendering passed.\n");
    return 0;
}

static int runLocalPreviewTest(MainWindow& window, QApplication& app,
                               const QStringList& arguments)
{
    const QFileInfo source(arguments.at(2));
    window.resize(900, 560);
    window.show();
    window.openFilePath(source.absolutePath());
    if (!window.navigateToResource(source.fileName())) return 2;
    app.processEvents();
    auto* list = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
    auto* sourceName = window.findChild<QLabel*>(QStringLiteral("sourceName"));
    auto* preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
    if (!list || !sourceName || !preview || !window.selectedFileEntryPreviewDeferred() ||
        !preview->findChildren<QPlainTextEdit*>().isEmpty() ||
        !preview->findChildren<QGraphicsView*>().isEmpty() ||
        preview->findChild<QLabel*>(QStringLiteral("fontGlyphMapLabel"))) return 3;
    const QString folderName = sourceName->text();
    const QFileInfo screenshot(arguments.at(4));
    if (!window.grab().save(screenshot.absoluteDir().filePath(QStringLiteral("before-preview.png")), "PNG")) return 4;
    app.setActiveWindow(&window);
    list->setFocus();
    app.processEvents();
    if (app.activeWindow() != &window || app.focusWidget() != list) {
        std::fprintf(stderr, "Local preview failed: list keyboard focus\n");
        return 5;
    }
    QKeyEvent key(QEvent::KeyPress, Qt::Key_F3, Qt::NoModifier);
    QApplication::sendEvent(list, &key);
    app.processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
    if (!preview || sourceName->text() != folderName) return 5;
    const QString kind = arguments.at(3);
    if (kind == QStringLiteral("image")) {
        if (!exerciseImagePreview(preview, app)) return 5;
        auto* frames = preview->findChild<QComboBox*>(QStringLiteral("imageFrameSelector"));
        std::printf("Local preview images: %d\n", frames ? frames->count() : 1);
    } else if (kind == QStringLiteral("font")) {
        const auto* glyphs = preview->findChild<QLabel*>(QStringLiteral("fontGlyphMapLabel"));
        if (!glyphs || glyphs->property("previewGridExpectedItems").toInt() <= 0) {
            std::fprintf(stderr, "Local preview failed: font glyph grid; text panes=%d, active=%d\n",
                preview->findChildren<QPlainTextEdit*>().size(), app.activeWindow() == &window);
            window.grab().save(arguments.at(4), "PNG");
            return 5;
        }
    } else {
        const auto texts = preview->findChildren<QPlainTextEdit*>();
        if (texts.isEmpty() || texts.first()->toPlainText().isEmpty()) return 5;
        if (kind == QStringLiteral("text")) {
            QFile original(source.absoluteFilePath());
            if (!original.open(QIODevice::ReadOnly)) return 5;
            QString expected = QString::fromUtf8(original.readAll());
            expected.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
            if (texts.first()->toPlainText() != expected) return 5;
        }
    }
    if (!window.grab().save(arguments.at(4), "PNG")) return 4;
    std::printf("Local selection deferred; F3 preview preserved folder context.\n");
    return 0;
}

static int runNavigationTest(MainWindow& window, QApplication& app,
                             const QStringList& arguments)
{
    window.resize(900, 560);
    window.show();
    window.openFilePath(arguments.at(2), QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD")));
    app.processEvents();
    auto* list = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
    auto* address = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    auto* filter = window.findChild<QLineEdit*>(QStringLiteral("nameFilter"));
    auto* back = window.findChild<QToolButton*>(QStringLiteral("navigateBackButton"));
    auto* forward = window.findChild<QToolButton*>(QStringLiteral("navigateForwardButton"));
    auto* up = window.findChild<QToolButton*>(QStringLiteral("navigateUpButton"));
    auto* sourceName = window.findChild<QLabel*>(QStringLiteral("sourceName"));
    if (!list || !address || !filter || !back || !forward || !up || !sourceName) return 2;
    QJsonArray steps;
    QJsonArray keyboard;
    QElapsedTimer timer;
    auto record = [&](const QString& name) {
        QJsonObject step;
        step.insert(QStringLiteral("step"), name);
        step.insert(QStringLiteral("elapsed_ms"), timer.nsecsElapsed() / 1000000.0);
        step.insert(QStringLiteral("address"), address->text());
        step.insert(QStringLiteral("source"), sourceName->text());
        step.insert(QStringLiteral("source_opens"), QJsonValue::fromVariant(window.property("browserSourceOpenCount")));
        step.insert(QStringLiteral("filter"), filter->text());
        step.insert(QStringLiteral("vertical_scroll"), list->verticalScrollBar()->value());
        step.insert(QStringLiteral("focus"), app.focusWidget() ? app.focusWidget()->objectName() : QString());
        step.insert(QStringLiteral("active_window"), app.activeWindow() == &window);
        QJsonArray selection;
        for (const auto* row : list->selectedItems()) selection.append(row->text(0));
        step.insert(QStringLiteral("selection"), selection);
        steps.append(step);
    };
    auto rowNamed = [&](const QString& name) -> QTreeWidgetItem* {
        for (int index = 0; index < list->topLevelItemCount(); ++index) {
            auto* row = list->topLevelItem(index);
            if (row->text(0) == name) return row;
        }
        return nullptr;
    };
    auto go = [&](const QString& path) {
        address->setText(path);
        QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
        app.processEvents();
        return address->text() == path;
    };
    auto fail = [&](const char* stage) {
        std::fprintf(stderr, "Navigation test failed: %s\n", stage);
        record(QStringLiteral("failure: %1").arg(QString::fromLatin1(stage)));
        QJsonObject report{{QStringLiteral("failed_stage"), QString::fromLatin1(stage)},
            {QStringLiteral("steps"), steps},
            {QStringLiteral("keyboard_commands"), keyboard},
            {QStringLiteral("focus"), app.focusWidget() ? app.focusWidget()->objectName() : QString()},
            {QStringLiteral("active_window"), app.activeWindow() == &window},
            {QStringLiteral("current"), list->currentItem() ? list->currentItem()->text(0) : QString()}};
        QFile output(arguments.at(3));
        if (output.open(QIODevice::WriteOnly)) output.write(QJsonDocument(report).toJson());
        window.grab().save(arguments.at(4), "PNG");
        return 3;
    };
    auto* nested = rowNamed(QStringLiteral("nested"));
    auto* readme = rowNamed(QStringLiteral("root-readme.txt"));
    if (!nested || !readme || !rowNamed(QStringLiteral("empty"))) return fail("fixture entries");
    filter->setText(QStringLiteral("e"));
    list->clearSelection();
    list->setCurrentItem(nested, 0, QItemSelectionModel::NoUpdate);
    nested->setSelected(true);
    readme->setSelected(true);
    list->verticalScrollBar()->setValue(list->verticalScrollBar()->maximum());
    const int rootScroll = list->verticalScrollBar()->value();
    timer.start();
    list->itemActivated(nested, 0);
    app.processEvents();
    record(QStringLiteral("enter-folder"));
    if (address->text() != QStringLiteral("\\nested\\") || !filter->text().isEmpty())
        return fail("enter folder");
    auto* settings = rowNamed(QStringLiteral("settings.ini"));
    if (!settings) return fail("nested settings");
    filter->setText(QStringLiteral(".ini"));
    list->setCurrentItem(settings);
    const bool archive = QFileInfo(arguments.at(2)).isFile();
    if (archive && !window.selectedFileEntryPreviewDeferred()) return fail("deferred before back");
    timer.restart();
    back->click();
    app.processEvents();
    record(QStringLiteral("back-restores-selection"));
    QStringList selected;
    for (auto* row : list->selectedItems()) selected.push_back(row->text(0));
    selected.sort();
    if (address->text() != QStringLiteral("\\") || filter->text() != QStringLiteral("e") ||
        selected.size() != 2 || selected.at(0) != QStringLiteral("nested") ||
        selected.at(1) != QStringLiteral("root-readme.txt") ||
        !list->currentItem() || list->currentItem()->text(0) != QStringLiteral("nested") ||
        list->verticalScrollBar()->value() != rootScroll) return fail("back state");
    timer.restart();
    forward->click();
    app.processEvents();
    record(QStringLiteral("forward-restores-selection"));
    if (address->text() != QStringLiteral("\\nested\\") || filter->text() != QStringLiteral(".ini") ||
        list->selectedItems().size() != 1 || list->selectedItems().first()->text(0) != QStringLiteral("settings.ini") ||
        (archive && !window.selectedFileEntryPreviewDeferred())) return fail("forward state");
    timer.restart();
    up->click();
    app.processEvents();
    record(QStringLiteral("up-selects-departed-folder"));
    if (address->text() != QStringLiteral("\\") || !filter->text().isEmpty() ||
        list->selectedItems().size() != 1 || list->selectedItems().first()->text(0) != QStringLiteral("nested"))
        return fail("up state");
    for (int iteration = 0; iteration < 2; ++iteration) {
        timer.restart();
        if (!go(QStringLiteral("\\empty\\")) || list->topLevelItemCount() != 0)
            return fail("empty folder address");
        record(QStringLiteral("empty-folder-%1").arg(iteration + 1));
        if (!go(QStringLiteral("\\"))) return fail("root address");
    }
    if (!go(QStringLiteral("\\nested\\deep\\"))) return fail("deep address");
    app.setActiveWindow(&window);
    list->setFocus();
    app.processEvents();
    if (app.activeWindow() != &window || app.focusWidget() != list) return fail("list keyboard focus");
    timer.restart();
    QKeyEvent parentKey(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
    QApplication::sendEvent(list, &parentKey);
    app.processEvents();
    record(QStringLiteral("backspace-parent"));
    if (address->text() != QStringLiteral("\\nested\\") ||
        !list->currentItem() || list->currentItem()->text(0) != QStringLiteral("deep"))
        return fail("backspace parent");
    address->setFocus();
    address->setText(QStringLiteral("typed-path"));
    QKeyEvent editKey(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
    QApplication::sendEvent(address, &editKey);
    if (address->text() != QStringLiteral("typed-pat")) return fail("address editing shortcut isolation");
    if (!go(QStringLiteral("\\nested\\"))) return fail("restore address");
    address->setText(QStringLiteral("\\not-present-728\\"));
    QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
    if (address->text() != QStringLiteral("\\nested\\")) return fail("invalid address preserves location");
    const QFileInfo originalSource(arguments.at(2));
    const QString originalPath = QDir::toNativeSeparators(originalSource.absoluteFilePath());
    const QString parentPath = QDir::toNativeSeparators(originalSource.absolutePath());
    filter->setText(QStringLiteral(".ini"));
    list->setCurrentItem(rowNamed(QStringLiteral("settings.ini")));
    window.openFilePath(originalSource.absolutePath());
    app.processEvents();
    if (!back->isEnabled()) return fail("cross-source history");
    timer.restart();
    back->click();
    app.processEvents();
    record(QStringLiteral("source-back-context"));
    if (sourceName->text() != originalPath || address->text() != QStringLiteral("\\nested\\") ||
        filter->text() != QStringLiteral(".ini") || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != QStringLiteral("settings.ini") ||
        (archive && !window.selectedFileEntryPreviewDeferred())) return fail("cross-source back context");
    if (!go(QStringLiteral("\\"))) return fail("root before source exit");
    filter->setText(QStringLiteral("readme"));
    list->setCurrentItem(rowNamed(QStringLiteral("root-readme.txt")));
    timer.restart();
    if (!up->isEnabled()) return fail("source-root parent command");
    up->click();
    app.processEvents();
    record(QStringLiteral("root-up-to-local"));
    if (sourceName->text() != parentPath || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != originalSource.fileName()) return fail("root exit selection");
    timer.restart();
    back->click();
    app.processEvents();
    record(QStringLiteral("root-back-context"));
    if (sourceName->text() != originalPath || filter->text() != QStringLiteral("readme") ||
        list->selectedItems().size() != 1 || list->selectedItems().first()->text(0) != QStringLiteral("root-readme.txt"))
        return fail("source-root back context");
    timer.restart();
    forward->click();
    app.processEvents();
    record(QStringLiteral("root-forward-context"));
    if (sourceName->text() != parentPath || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != originalSource.fileName()) return fail("source-root forward context");
    timer.restart();
    address->setText(QStringLiteral("\"") + originalPath + QStringLiteral("\""));
    QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
    app.processEvents();
    record(QStringLiteral("absolute-source-address"));
    if (sourceName->text() != originalPath || address->text() != QStringLiteral("\\"))
        return fail("absolute source address");
    timer.restart();
    back->click();
    app.processEvents();
    record(QStringLiteral("absolute-back-context"));
    if (sourceName->text() != parentPath || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != originalSource.fileName()) return fail("absolute address back context");
    timer.restart();
    forward->click();
    app.processEvents();
    record(QStringLiteral("absolute-forward-context"));
    if (sourceName->text() != originalPath) return fail("absolute address forward context");
    address->setText(QDir(originalSource.absolutePath()).filePath(QStringLiteral("missing-path-873091/absent")));
    QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
    if (sourceName->text() != originalPath || address->text() != QStringLiteral("\\"))
        return fail("missing absolute address preserves source");
    QString menuSource, menuPath;
    auto useMenu = [&](QToolButton* button, const std::function<bool(QAction*)>& match,
                       bool activate, const QString& screenshot) {
        if (!button->isEnabled() || !button->menu()) return false;
        bool opened = false, chosen = false, geometryValid = false;
        QTimer driver;
        QObject::connect(&driver, &QTimer::timeout, &window, [&] {
            auto* menu = button->menu();
            if (!menu->isVisible()) return;
            opened = true;
            geometryValid = menu->height() <= QApplication::primaryScreen()->availableGeometry().height();
            driver.stop();
            if (!screenshot.isEmpty() && !menu->grab().save(screenshot, "PNG")) {
                menu->close();
                return;
            }
            for (auto* action : menu->actions()) {
                if (action->isSeparator() || !match(action)) continue;
                chosen = true;
                menuSource = action->property("sourcePath").toString();
                menuPath = action->property("locationPath").toString();
                if (activate) action->trigger();
                break;
            }
            menu->close();
        });
        driver.start(20);
        button->showMenu();
        driver.stop();
        app.processEvents();
        return opened && geometryValid && (!activate || chosen);
    };
    if (!go(QStringLiteral("\\nested\\"))) return fail("folder before menus");
    list->setCurrentItem(rowNamed(QStringLiteral("settings.ini")));
    const QString menuScreenshot = QFileInfo(arguments.at(4)).absoluteDir().filePath(QStringLiteral("ancestors.png"));
    timer.restart();
    const auto beforeMenu = window.property("browserSourceOpenCount").toULongLong();
    if (!useMenu(up, [](QAction*) { return true; }, false, menuScreenshot) ||
        (archive && !window.selectedFileEntryPreviewDeferred()) ||
        window.property("browserSourceOpenCount").toULongLong() != beforeMenu)
        return fail("ancestor menu stays metadata-only");
    record(QStringLiteral("ancestor-menu-cancel"));
    if (!go(QStringLiteral("\\nested\\deep\\"))) return fail("deep folder before ancestor jump");
    timer.restart();
    if (!useMenu(up, [](QAction* action) {
        return action->property("locationPath").toString() == QStringLiteral("\\");
    }, true, QString())) return fail("ancestor menu root action");
    record(QStringLiteral("ancestor-root-jump"));
    if (address->text() != QStringLiteral("\\") || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != QStringLiteral("nested")) return fail("ancestor jump selection");
    timer.restart();
    const auto beforeHistory = window.property("browserSourceOpenCount").toULongLong();
    if (!useMenu(back, [&](QAction* action) {
        QAction* oldest = nullptr;
        for (auto* entry : back->menu()->actions())
            if (entry->property("historyOffset").isValid()) oldest = entry;
        return action == oldest;
    }, true, QString())) return fail("nonadjacent history action");
    record(QStringLiteral("history-jump"));
    if (sourceName->text() != QDir::toNativeSeparators(menuSource) || address->text() != menuPath)
        return fail("nonadjacent history destination");
    if (window.property("browserSourceOpenCount").toULongLong() - beforeHistory > 1)
        return fail("history opened intermediate sources");
    timer.restart();
    const auto beforeForwardHistory = window.property("browserSourceOpenCount").toULongLong();
    if (!useMenu(forward, [&](QAction* action) {
        QAction* oldest = nullptr;
        for (auto* entry : forward->menu()->actions())
            if (entry->property("historyOffset").isValid()) oldest = entry;
        return action == oldest;
    }, true, QString())) return fail("forward history action");
    record(QStringLiteral("forward-history-jump"));
    if (sourceName->text() != QDir::toNativeSeparators(menuSource) || address->text() != menuPath)
        return fail("forward history destination");
    if (window.property("browserSourceOpenCount").toULongLong() - beforeForwardHistory > 1)
        return fail("forward history opened intermediate sources");
    if (!go(QStringLiteral("\\nested\\deep\\"))) return fail("deep folder before source ancestor");
    timer.restart();
    if (!useMenu(up, [&](QAction* action) {
        return action->property("sourcePath").toString() == originalSource.absolutePath();
    }, true, QString())) return fail("physical ancestor action");
    record(QStringLiteral("source-ancestor-jump"));
    if (sourceName->text() != parentPath || list->selectedItems().size() != 1 ||
        list->selectedItems().first()->text(0) != originalSource.fileName()) return fail("source ancestor selection");
    timer.restart();
    if (!useMenu(back, [](QAction* action) {
        return action->objectName() == QStringLiteral("clearNavigationHistoryAction");
    }, true, QString())) return fail("clear navigation history action");
    record(QStringLiteral("clear-navigation-history"));
    if (back->isEnabled() || forward->isEnabled() || sourceName->text() != parentPath)
        return fail("cleared history or source");
    int stressEntries = 0;
    if (qgetenv("PEARE_GUI_HISTORY_STRESS") == QByteArrayLiteral("1")) {
        window.openFilePath(originalSource.absoluteFilePath());
        for (int iteration = 0; iteration < 160; ++iteration) {
            if (!go(iteration % 2 ? QStringLiteral("\\nested\\") : QStringLiteral("\\")))
                return fail("bounded history navigation");
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
        const QString historyScreenshot = QFileInfo(arguments.at(4)).absoluteDir().filePath(QStringLiteral("history-overflow.png"));
        timer.restart();
        if (!useMenu(back, [&](QAction* action) {
            if (action->property("historyOffset").isValid()) ++stressEntries;
            return false;
        }, false, historyScreenshot) || stressEntries != 128) return fail("bounded scrollable history menu");
        record(QStringLiteral("history-overflow"));
        if (!useMenu(back, [](QAction* action) {
            return action->objectName() == QStringLiteral("clearNavigationHistoryAction");
        }, true, QString()) || back->isEnabled() || forward->isEnabled()) return fail("clear bounded history");
    }
    window.openFilePath(originalSource.absoluteFilePath(), QString::fromUtf8(qgetenv("PEARE_GUI_TEST_PASSWORD")));
    if (!window.navigateToResource(QStringLiteral("root-readme.txt"))) return fail("keyboard fixture selection");
    auto key = [&](QWidget* target, int code, Qt::KeyboardModifiers modifiers) {
        app.setActiveWindow(&window);
        target->setFocus();
        app.processEvents();
        if (app.activeWindow() != &window || app.focusWidget() != target) return false;
        QKeyEvent press(QEvent::KeyPress, code, modifiers);
        QApplication::sendEvent(target, &press);
        QKeyEvent release(QEvent::KeyRelease, code, modifiers);
        QApplication::sendEvent(app.focusWidget() ? app.focusWidget() : target, &release);
        app.processEvents();
        return true;
    };
    auto keyboardResult = [&](const QString& name, bool passed, bool applicable) {
        keyboard.append(QJsonObject{{QStringLiteral("command"), name}, {QStringLiteral("passed"), passed},
            {QStringLiteral("applicable"), applicable},
            {QStringLiteral("focus"), app.focusWidget() ? app.focusWidget()->objectName() : QString()}});
        return passed;
    };
    if (!keyboardResult(QStringLiteral("Ctrl+L"), key(list, Qt::Key_L, Qt::ControlModifier) &&
            app.focusWidget() == address, true)) return fail("Ctrl+L location focus");
    if (!keyboardResult(QStringLiteral("Ctrl+F"), key(list, Qt::Key_F, Qt::ControlModifier) &&
            app.focusWidget() == filter, true)) return fail("Ctrl+F filter focus");
    filter->setText(QStringLiteral("root"));
    const int selectedBefore = list->selectedItems().size();
    if (!keyboardResult(QStringLiteral("Ctrl+A in filter"), key(filter, Qt::Key_A, Qt::ControlModifier) &&
            filter->selectedText() == QStringLiteral("root") && list->selectedItems().size() == selectedBefore, true))
        return fail("Ctrl+A field isolation");
    if (!key(list, Qt::Key_F3, Qt::NoModifier)) return fail("F3 focus");
    const auto* content = window.findChild<QWidget*>(QStringLiteral("previewContent"));
    bool hasText = false;
    if (content) for (const auto* text : content->findChildren<QPlainTextEdit*>())
        hasText = hasText || !text->toPlainText().isEmpty();
    if (!keyboardResult(QStringLiteral("F3"), hasText, true)) return fail("F3 preview");
    if (!key(list, Qt::Key_F7, Qt::AltModifier)) return fail("Alt+F7 focus");
    auto* search = window.findChild<QDialog*>(QStringLiteral("fileSearchDialog"));
    if (!keyboardResult(QStringLiteral("Alt+F7"), search && search->isVisible(), true)) return fail("Alt+F7 search");
    search->reject();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    app.processEvents();
    const auto* extractAction = window.findChild<QAction*>(QStringLiteral("extractSelectionAction"));
    const bool canExtract = extractAction && extractAction->isEnabled();
    bool extractionOpened = false;
    if (canExtract) {
        QTimer dialogDriver;
        QObject::connect(&dialogDriver, &QTimer::timeout, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("extractionDialog"));
            if (!dialog || !dialog->isVisible()) return;
            extractionOpened = true;
            dialogDriver.stop();
            dialog->reject();
        });
        dialogDriver.start(5);
        if (!key(list, Qt::Key_E, Qt::AltModifier)) return fail("Alt+E focus");
        dialogDriver.stop();
        for (auto* menu : window.findChildren<QMenu*>()) if (menu->isVisible()) menu->close();
    }
    if (!keyboardResult(QStringLiteral("Alt+E"), !canExtract || extractionOpened, canExtract))
        return fail("Alt+E extraction");
    if (!key(list, Qt::Key_D, Qt::AltModifier)) return fail("Alt+D focus");
    auto* editMenu = window.findChild<QMenu*>(QStringLiteral("editMenu"));
    if (!keyboardResult(QStringLiteral("Alt+D Edit"), editMenu && editMenu->isVisible(), true))
        return fail("Alt+D Edit menu");
    editMenu->close();
    auto* toolbar = window.findChild<QToolBar*>(QStringLiteral("mainToolbar"));
    auto* previewToggle = window.findChild<QToolButton*>(QStringLiteral("previewPaneToggle"));
    auto* previewPane = window.findChild<QWidget*>(QStringLiteral("previewPane"));
    if (!toolbar || !previewToggle || !previewPane) return fail("hidden pane controls");
    toolbar->hide();
    if (canExtract) {
        extractionOpened = false;
        QTimer dialogDriver;
        QObject::connect(&dialogDriver, &QTimer::timeout, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("extractionDialog"));
            if (!dialog || !dialog->isVisible()) return;
            extractionOpened = true;
            dialogDriver.stop();
            dialog->reject();
        });
        dialogDriver.start(5);
        if (!key(list, Qt::Key_E, Qt::AltModifier)) return fail("hidden toolbar Alt+E focus");
        dialogDriver.stop();
    }
    if (!keyboardResult(QStringLiteral("Alt+E without toolbar"), !canExtract || extractionOpened, canExtract))
        return fail("hidden toolbar extraction");
    filter->clear();
    if (!window.navigateToResource(QStringLiteral("nested/settings.ini")) ||
        !window.navigateToResource(QStringLiteral("root-readme.txt"))) return fail("hidden preview selection");
    previewToggle->defaultAction()->setChecked(false);
    app.processEvents();
    if (previewPane->isVisible()) return fail("hide preview pane");
    const quint64 payloadRequests = pearegui::fullPayloadRequestCount();
    if (!key(list, Qt::Key_F3, Qt::NoModifier)) return fail("hidden pane F3 focus");
    content = window.findChild<QWidget*>(QStringLiteral("previewContent"));
    hasText = false;
    if (content) for (const auto* text : content->findChildren<QPlainTextEdit*>())
        hasText = hasText || (!text->toPlainText().isEmpty() && text->isVisible());
    if (!keyboardResult(QStringLiteral("F3 with hidden panes"), hasText && previewPane->isVisible() &&
            previewToggle->defaultAction()->isChecked() &&
            (!canExtract || pearegui::fullPayloadRequestCount() > payloadRequests), true))
        return fail("hidden pane explicit preview");
    toolbar->show();
    QJsonObject report;
    report.insert(QStringLiteral("steps"), steps);
    report.insert(QStringLiteral("keyboard_commands"), keyboard);
    report.insert(QStringLiteral("stress_history_entries"), stressEntries);
    QFile output(arguments.at(3));
    if (!output.open(QIODevice::WriteOnly) || output.write(QJsonDocument(report).toJson()) < 0 ||
        !window.grab().save(arguments.at(4), "PNG")) return 4;
    std::printf("GUI navigation state, empty folders and keyboard checks passed.\n");
    return 0;
}

static int runBrowserTest(MainWindow& window, QApplication& app,
                          const QString& source, const QString& screenshotPath)
{
    bool widthOk = false;
    const int width = qEnvironmentVariableIntValue("PEARE_GUI_TEST_WIDTH", &widthOk);
    window.resize(widthOk ? qMax(900, width) : 1280, widthOk && width == 900 ? 560 : 800);
    window.show();
    window.openFilePath(source);
    app.processEvents();
    auto* details = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
    auto* filter = window.findChild<QLineEdit*>(QStringLiteral("nameFilter"));
    auto* location = window.findChild<QLineEdit*>(QStringLiteral("locationEdit"));
    auto* toggle = window.findChild<QToolButton*>(QStringLiteral("previewPaneToggle"));
    auto* preview = window.findChild<QWidget*>(QStringLiteral("previewPane"));
    if (!details || !filter || !location || !toggle || !preview ||
        details->topLevelItemCount() < 3) return 3;
    const int count = details->topLevelItemCount();
    const QString name = details->topLevelItem(1)->text(0);
    filter->setText(name.toUpper());
    for (int i = 0; i < count; ++i) {
        const auto* row = details->topLevelItem(i);
        if (row->isHidden() == row->text(0).contains(name, Qt::CaseInsensitive)) return 4;
    }
    filter->setText(QStringLiteral("no-matching-name-27807"));
    for (int i = 0; i < count; ++i)
        if (!details->topLevelItem(i)->isHidden()) return 4;
    filter->clear();
    for (Qt::SortOrder order : {Qt::AscendingOrder, Qt::DescendingOrder}) {
        details->sortItems(2, order);
        qint64 previous = order == Qt::AscendingOrder ? -1 : std::numeric_limits<qint64>::max();
        bool seenFile = false;
        for (int i = 0; i < count; ++i) {
            const auto* row = details->topLevelItem(i);
            const QFileInfo file(QDir(source).filePath(row->text(0)));
            if (row->isHidden()) return 4;
            if (file.isDir()) { if (seenFile) return 5; continue; }
            seenFile = true;
            const qint64 size = file.size();
            if ((order == Qt::AscendingOrder && size < previous) ||
                (order == Qt::DescendingOrder && size > previous)) return 5;
            previous = size;
        }
    }
    details->sortItems(0, Qt::AscendingOrder);
    if (preview->isHidden()) return 6;
    toggle->click();
    if (!preview->isHidden()) return 6;
    toggle->click();
    if (preview->isHidden()) return 6;
    app.processEvents();
    if (filter->geometry().intersects(location->geometry()) ||
        window.findChild<QWidget*>(QStringLiteral("navigationPane"))->width() <= preview->width()) {
        std::fprintf(stderr, "Browser geometry: list=%d preview=%d overlapping=%d.\n",
                     details->width(), preview->width(),
                     filter->geometry().intersects(location->geometry()) ? 1 : 0);
        return 7;
    }
    QTreeWidgetItem* folder = nullptr;
    for (int i = 0; i < count; ++i) {
        auto* row = details->topLevelItem(i);
        if (QFileInfo(QDir(source).filePath(row->text(0))).isDir()) { folder = row; break; }
    }
    if (!folder) return 8;
    filter->setText(folder->text(0));
    details->itemActivated(folder, 0);
    app.processEvents();
    if (!filter->text().isEmpty() || location->text() == QStringLiteral("\\")) return 8;
    location->setText(QStringLiteral("\\"));
    QMetaObject::invokeMethod(location, "returnPressed", Qt::DirectConnection);
    app.processEvents();
    if (details->topLevelItemCount() != count || !window.grab().save(screenshotPath, "PNG")) return 9;
    if (!qEnvironmentVariableIsEmpty("PEARE_GUI_SETTINGS_FILE")) {
        auto* treeAction = window.findChild<QAction*>(QStringLiteral("showTreePaneAction"));
        auto* offsetsAction = window.findChild<QAction*>(QStringLiteral("showOffsetsAction"));
        treeAction->setChecked(false);
        offsetsAction->setChecked(true);
        details->header()->resizeSection(1, 150);
        details->sortItems(2, Qt::DescendingOrder);
        window.close();
        MainWindow restored;
        restored.show();
        restored.openFilePath(source);
        app.processEvents();
        auto* restoredDetails = restored.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
        auto* restoredTree = restored.findChild<QTreeWidget*>(QStringLiteral("browserTree"));
        if (!restoredTree->isHidden() || restoredDetails->isColumnHidden(3) ||
            restoredDetails->header()->sectionSize(1) != 150 ||
            restoredDetails->sortColumn() != 2 ||
            restoredDetails->header()->sortIndicatorOrder() != Qt::DescendingOrder) {
            std::fprintf(stderr, "Workspace preferences were not restored.\n");
            return 10;
        }
        restored.close();
    }
    std::printf("GUI browser filter, sorting, navigation and pane checks passed.\n");
    return 0;
}

static int runSearchTest(MainWindow& window, QApplication& app, const QStringList& arguments)
{
    QFile input(arguments.at(3));
    if (!input.open(QIODevice::ReadOnly)) return 2;
    const auto scenario = QJsonDocument::fromJson(input.readAll()).object();
    window.resize(scenario.value(QStringLiteral("width")).toInt(1280), 800);
    window.show();
    window.openFilePath(arguments.at(2), qEnvironmentVariable("PEARE_GUI_TEST_PASSWORD"));
    auto* action = window.findChild<QAction*>(QStringLiteral("findFilesAction"));
    if (!action || !action->isEnabled() || action->shortcut() != QKeySequence(Qt::ALT | Qt::Key_F7)) return 3;
    const QString folder = scenario.value(QStringLiteral("folder")).toString();
    if (!folder.isEmpty()) {
        if (!window.navigateToResource(folder)) return 3;
        auto* details = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
        if (!details || !details->currentItem()) return 3;
        QMetaObject::invokeMethod(details, "itemActivated", Qt::DirectConnection,
            Q_ARG(QTreeWidgetItem*, details->currentItem()), Q_ARG(int, 0));
    }
    action->trigger();
    app.processEvents();
    auto* dialog = window.findChild<QDialog*>(QStringLiteral("fileSearchDialog"));
    if (!dialog) return 3;
    dialog->resize(scenario.value(QStringLiteral("width")).toInt(860), 600);
    auto* name = dialog->findChild<QLineEdit*>(QStringLiteral("searchName"));
    auto* content = dialog->findChild<QLineEdit*>(QStringLiteral("searchContent"));
    auto* encoding = dialog->findChild<QComboBox*>(QStringLiteral("searchEncoding"));
    auto* scope = dialog->findChild<QComboBox*>(QStringLiteral("searchScope"));
    auto* recursive = dialog->findChild<QCheckBox*>(QStringLiteral("searchRecursive"));
    auto* nested = dialog->findChild<QCheckBox*>(QStringLiteral("searchNested"));
    auto* matchCase = dialog->findChild<QCheckBox*>(QStringLiteral("searchMatchCase"));
    auto* start = dialog->findChild<QPushButton*>(QStringLiteral("searchStart"));
    auto* stop = dialog->findChild<QPushButton*>(QStringLiteral("searchStop"));
    auto* results = dialog->findChild<QTreeWidget*>(QStringLiteral("searchResults"));
    auto* errors = dialog->findChild<QTreeWidget*>(QStringLiteral("searchErrors"));
    auto* status = dialog->findChild<QLabel*>(QStringLiteral("searchStatus"));
    if (!name || !content || !encoding || !scope || !recursive || !nested || !matchCase ||
        !start || !stop || !results || !errors || !status) return 3;
    QJsonArray reports;
    for (const auto& value : scenario.value(QStringLiteral("searches")).toArray()) {
        const auto search = value.toObject();
        name->setText(search.value(QStringLiteral("name")).toString(QStringLiteral("*")));
        content->setText(search.value(QStringLiteral("content")).toString());
        encoding->setCurrentIndex(search.value(QStringLiteral("encoding")).toInt());
        scope->setCurrentIndex(search.value(QStringLiteral("scope")).toInt());
        recursive->setChecked(search.value(QStringLiteral("recursive")).toBool(true));
        nested->setChecked(search.value(QStringLiteral("nested")).toBool());
        matchCase->setChecked(search.value(QStringLiteral("case_sensitive")).toBool());
        int heartbeats = 0;
        QTimer heartbeat;
        heartbeat.setInterval(1);
        QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++heartbeats; });
        heartbeat.start();
        start->click();
        const QString whileRunning = search.value(QStringLiteral("browse_while_running")).toString();
        if (!whileRunning.isEmpty()) window.openFilePath(whileRunning);
        if (search.value(QStringLiteral("invalid")).toBool()) {
            if (dialog->property("searchRunning").toBool() || status->text() !=
                QStringLiteral("Enter complete hexadecimal byte pairs.")) return 4;
            reports.push_back(QJsonObject{{QStringLiteral("invalid_rejected"), true}});
            continue;
        }
        if (search.value(QStringLiteral("cancel")).toBool()) stop->click();
        QElapsedTimer elapsed;
        elapsed.start();
        while (dialog->property("searchRunning").toBool() && elapsed.elapsed() < 90000) {
            app.processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }
        heartbeat.stop();
        if (dialog->property("searchRunning").toBool() || !start->isEnabled() || stop->isEnabled()) return 4;
        QJsonArray rows;
        for (int index = 0; index < results->topLevelItemCount(); ++index)
            rows.push_back(results->topLevelItem(index)->data(0, Qt::UserRole).toJsonObject());
        QJsonArray failures;
        for (int index = 0; index < errors->topLevelItemCount(); ++index) {
            const auto* item = errors->topLevelItem(index);
            failures.push_back(QJsonObject{{QStringLiteral("path"), item->text(0)}, {QStringLiteral("message"), item->text(1)}});
        }
        QJsonObject report{{QStringLiteral("summary"), dialog->property("searchSummary").toJsonObject()},
            {QStringLiteral("results"), rows}, {QStringLiteral("errors"), failures},
            {QStringLiteral("status"), status->text()}, {QStringLiteral("heartbeats"), heartbeats}};
        const QString navigate = search.value(QStringLiteral("navigate")).toString();
        if (!navigate.isEmpty()) {
            QTreeWidgetItem* target = nullptr;
            for (int index = 0; index < results->topLevelItemCount(); ++index) {
                auto* item = results->topLevelItem(index);
                if (item->data(0, Qt::UserRole).toJsonObject().value(QStringLiteral("path")).toString() == navigate)
                    target = item;
            }
            if (!target) return 5;
            results->setCurrentItem(target);
            dialog->findChild<QPushButton*>(QStringLiteral("searchGoTo"))->click();
            app.processEvents();
            auto* details = window.findChild<QTreeWidget*>(QStringLiteral("browserDetails"));
            if (!details || !details->currentItem()) return 5;
            report.insert(QStringLiteral("selected"), details->currentItem()->text(0));
            report.insert(QStringLiteral("deferred"), window.selectedFileEntryPreviewDeferred());
            report.insert(QStringLiteral("selected_source"), window.findChild<QLabel*>(QStringLiteral("sourceName"))->text());
            auto* preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
            report.insert(QStringLiteral("preview_renderers"), preview
                ? preview->findChildren<QPlainTextEdit*>().size() + preview->findChildren<QGraphicsView*>().size() : -1);
        }
        reports.push_back(report);
    }
    if (!dialog->grab().save(arguments.at(5), "PNG")) return 6;
    if (scenario.value(QStringLiteral("close_running")).toBool()) {
        QPointer<QDialog> closing(dialog);
        content->setText(QStringLiteral("absent close test payload"));
        encoding->setCurrentIndex(0);
        start->click();
        dialog->reject();
        QElapsedTimer elapsed;
        elapsed.start();
        while (closing && elapsed.elapsed() < 90000) {
            app.processEvents(QEventLoop::AllEvents, 10);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QThread::msleep(1);
        }
        if (closing) return 7;
        action->trigger();
        app.processEvents();
        dialog = window.findChild<QDialog*>(QStringLiteral("fileSearchDialog"));
        if (!dialog || dialog->property("searchRunning").toBool()) return 7;
        reports.push_back(QJsonObject{{QStringLiteral("closed_and_reopened"), true}});
    }
    QFile report(arguments.at(4));
    if (!report.open(QIODevice::WriteOnly) || report.write(QJsonDocument(reports).toJson()) < 0) return 6;
    dialog->reject();
    app.processEvents();
    return 0;
}

int main(int argc, char* argv[])
{
    const bool previewMode = isPreviewModeRequested(argc, argv);
    const bool workflowTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-workflow-test");
    if (workflowTestMode && argc != 7) return 2;
    const bool imageTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-image");
    if (imageTestMode && argc != 4) return 2;
    const bool navigationTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-navigation");
    if (navigationTestMode && argc != 5) return 2;
    const bool localPreviewTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-local-preview");
    if (localPreviewTestMode && argc != 5) return 2;
    const bool searchTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-search");
    if (searchTestMode && argc != 6) return 2;
    const bool guiIconsTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-icons-test");
    if (guiIconsTestMode && argc != 3) return 2;
    const bool executableIconsTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-executable-icons");
    if (executableIconsTestMode && argc != 6) return 2;
    const bool browserTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-browser");
    const bool selectionTestMode = argc >= 2 && QString::fromLocal8Bit(argv[1]) ==
        QStringLiteral("--gui-test-selection");
    if (selectionTestMode && argc != 6) return 2;
    if (browserTestMode && argc != 4) return 2;
    const bool writerTestMode = isWriterTestRequested(argc, argv);
    const bool writerSessionMode = writerTestMode && argc == 3 &&
        QString::fromLocal8Bit(argv[2]) == QStringLiteral("--session");
    const bool startupIconTestMode = isStartupIconTestRequested(argc, argv);
    const bool folderOpenTestMode = isFolderOpenTestRequested(argc, argv);
    const bool fileAssociationTestMode = isFileAssociationTestRequested(argc, argv);
    const bool credentialTestMode = isCredentialTestRequested(argc, argv);
    const bool archiveTestMode = isArchiveTestRequested(argc, argv);
    const bool exportAllTestMode = isExportAllTestRequested(argc, argv);
    const bool nestedSelectionTestMode = isNestedSelectionTestRequested(argc, argv);
    if (previewMode && argc != 5) {
        std::fprintf(stderr,
                     "Usage: Peare.exe --preview-resource <source> <tree-path-or-empty> <preview.png>\n"
                     "An empty tree path selects the first leaf resource.\n");
        return 2;
    }
    if (writerTestMode && !writerSessionMode && argc != 6) {
        std::fprintf(stderr,
                     "Usage: Peare.exe --gui-writer-test <image-copy> <scenario.json> <report.json> <screenshot.png>\n");
        return 2;
    }
    if (archiveTestMode && argc != 3) {
        std::fprintf(stderr, "Usage: Peare.exe --gui-test-archive <archive>\n");
        return 2;
    }
    if (exportAllTestMode && argc != 5) {
        std::fprintf(stderr,
                     "Usage: Peare.exe --gui-test-export-all <archive> <destination> <relative-file>\n");
        return 2;
    }
    if (nestedSelectionTestMode && argc != 4 && argc != 5) {
        std::fprintf(stderr,
                     "Usage: Peare.exe --gui-test-nested-selection <archive> <resource-path> [export-path]\n");
        return 2;
    }
    if (writerTestMode && qgetenv("PEARE_ENABLE_GUI_WRITER_TEST") != QByteArrayLiteral("1")) {
        std::fprintf(stderr, "Set PEARE_ENABLE_GUI_WRITER_TEST=1 to enable GUI writer tests.\n");
        return 2;
    }
    if (executableIconsTestMode || searchTestMode || localPreviewTestMode || navigationTestMode || workflowTestMode || imageTestMode || guiIconsTestMode || selectionTestMode || browserTestMode || previewMode || writerTestMode || startupIconTestMode || folderOpenTestMode ||
        fileAssociationTestMode || credentialTestMode || archiveTestMode ||
        nestedSelectionTestMode || exportAllTestMode) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
#ifdef Q_OS_WIN
        if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR")) {
            const QString fontDirectory = QDir::fromNativeSeparators(
                QString::fromLocal8Bit(qgetenv("WINDIR"))) + QStringLiteral("/Fonts");
            if (QDir(fontDirectory).exists())
                qputenv("QT_QPA_FONTDIR", QDir::toNativeSeparators(fontDirectory).toLocal8Bit());
        }
#endif
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Peare"));
    QApplication::setApplicationDisplayName(QStringLiteral("Peare"));
    QApplication::setOrganizationName(QStringLiteral("Raul Merelli"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/peare/icon.ico")));
#ifdef Q_OS_WIN
    if (executableIconsTestMode || searchTestMode || localPreviewTestMode || navigationTestMode || workflowTestMode || imageTestMode || guiIconsTestMode || selectionTestMode || browserTestMode || previewMode || writerTestMode || startupIconTestMode || folderOpenTestMode ||
        fileAssociationTestMode || credentialTestMode || archiveTestMode ||
        nestedSelectionTestMode || exportAllTestMode)
        app.setFont(QFont(QStringLiteral("Segoe UI"), qEnvironmentVariableIsSet("PEARE_GUI_CAPTURE_FONT_POINTS")
            ? qBound(9, qEnvironmentVariableIntValue("PEARE_GUI_CAPTURE_FONT_POINTS"), 14) : 9));
#endif

    MainWindow window;
    if (executableIconsTestMode) return runExecutableIconsTest(window, app, app.arguments());
    if (searchTestMode) return runSearchTest(window, app, app.arguments());
    if (localPreviewTestMode) return runLocalPreviewTest(window, app, app.arguments());
    if (navigationTestMode) return runNavigationTest(window, app, app.arguments());
    if (workflowTestMode) return runWorkflowTest(window, app, app.arguments());
    if (imageTestMode) {
        bool widthOk = false;
        const int width = qEnvironmentVariableIntValue("PEARE_GUI_TEST_WIDTH", &widthOk);
        window.resize(widthOk ? qMax(900, width) : 1280, widthOk && width == 900 ? 560 : 800);
        window.show();
        window.openFilePath(app.arguments().at(2));
        app.processEvents();
        auto* navigation = window.findChild<QWidget*>(QStringLiteral("navigationPane"));
        auto* source = window.findChild<QLabel*>(QStringLiteral("sourceName"));
        const QString expectedPath = QDir::toNativeSeparators(QFileInfo(app.arguments().at(2)).absoluteFilePath());
        if (!navigation->isHidden() || source->text() != expectedPath) {
            std::fprintf(stderr, "Standalone image workspace or source path was not restored correctly: %s\n",
                         source->text().toUtf8().constData());
            return 3;
        }
        auto* preview = window.findChild<QWidget*>(QStringLiteral("previewContent"));
        if (!preview || !exerciseImagePreview(preview, app)) return 3;
        auto* view = preview->findChild<QGraphicsView*>(QStringLiteral("imagePreviewView"));
        auto* item = qgraphicsitem_cast<QGraphicsPixmapItem*>(view->scene()->items().first());
        std::printf("Image dimensions: %d x %d\n", item->pixmap().width(), item->pixmap().height());
        auto* frames = preview->findChild<QComboBox*>(QStringLiteral("imageFrameSelector"));
        std::printf("Image frames: %d\n", frames ? frames->count() : 1);
        auto* converted = window.findChild<QAction*>(QStringLiteral("exportConvertedAction"));
        if (!converted || !converted->isEnabled()) {
            std::fprintf(stderr, "The converted export action is unavailable.\n");
            return 5;
        }
        const QString exportPath = QString::fromLocal8Bit(qgetenv("PEARE_GUI_TEST_EXPORT_PATH"));
        if (!exportPath.isEmpty()) {
            QVector<QImage> expectedImages;
            if (frames) {
                const int originalFrame = frames->currentIndex();
                for (int frame = 0; frame < frames->count(); ++frame) {
                    frames->setCurrentIndex(frame);
                    expectedImages.push_back(item->pixmap().toImage());
                }
                frames->setCurrentIndex(originalFrame);
            } else expectedImages.push_back(item->pixmap().toImage());
            QAction* pngAction = converted;
            if (converted->menu()) {
                pngAction = nullptr;
                for (auto* action : converted->menu()->actions()) {
                    if (action->text().contains(QStringLiteral("(.png)"))) pngAction = action;
                }
            }
            if (!pngAction) {
                std::fprintf(stderr, "The PNG export action is missing.\n");
                return 5;
            }
            QTimer driver;
            int attempts = 0;
            bool dialogAccepted = false;
            QStringList acceptedPaths;
            QPointer<QFileDialog> preparedDialog;
            QObject::connect(&driver, &QTimer::timeout, &window, [&] {
                auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                if (++attempts > 100) {
                    if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) modal->reject();
                    return;
                }
                if (!dialog) return;
                if (preparedDialog != dialog) {
                    preparedDialog = dialog;
                    QObject::connect(dialog, &QDialog::accepted, &window, [&, dialog] {
                        dialogAccepted = true;
                        acceptedPaths = dialog->selectedFiles();
                    });
                    if (frames) dialog->setDirectory(exportPath);
                    else {
                        dialog->setDirectory(QFileInfo(exportPath).absolutePath());
                        dialog->selectFile(exportPath);
                    }
                    return;
                }
                const QString expected = QDir::cleanPath(QFileInfo(exportPath).absoluteFilePath());
                const QStringList selected = dialog->selectedFiles();
                if (!frames && (selected.size() != 1 ||
                    QDir::cleanPath(QFileInfo(selected.first()).absoluteFilePath()) != expected)) {
                    if (auto* name = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
                        name->setText(expected);
                    else dialog->selectFile(expected);
                    return;
                }
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                auto* accept = buttons ? buttons->button(frames ? QDialogButtonBox::Open : QDialogButtonBox::Save) : nullptr;
                if (!accept || !accept->isEnabled()) return;
                accept->click();
            });
            driver.start(20);
            pngAction->trigger();
            driver.stop();
            if (!dialogAccepted || !QFileInfo::exists(exportPath)) {
                const auto* status = window.findChild<QLabel*>(QStringLiteral("resourceStatusLabel"));
                std::fprintf(stderr, "PNG export did not create %s (accepted=%d, attempts=%d, selected=%s, status=%s).\n",
                             exportPath.toUtf8().constData(), int(dialogAccepted), attempts,
                             acceptedPaths.join(QStringLiteral(" | ")).toUtf8().constData(),
                             status ? status->text().toUtf8().constData() : "");
                return 5;
            }
            const QString base = QFileInfo(app.arguments().at(2)).completeBaseName();
            if (frames && QDir(exportPath).entryList({QStringLiteral("*.png")}, QDir::Files).size() != expectedImages.size())
                return 5;
            for (int frame = 0; frame < expectedImages.size(); ++frame) {
                const QString path = frames ? QDir(exportPath).filePath(
                    QStringLiteral("%1_%2.png").arg(base).arg(frame + 1)) : exportPath;
                const QImage exported(path);
                if (exported.isNull() || QPixmap::fromImage(exported).toImage() != expectedImages.at(frame)) {
                    std::fprintf(stderr, "Converted image pixels differ at frame %d.\n", frame + 1);
                    return 5;
                }
            }
            std::printf("GUI converted export completed.\n");
        }
        if (!window.grab().save(app.arguments().at(3), "PNG")) return 4;
        std::printf("GUI image fit, actual size, zoom and pan checks passed.\n");
        return 0;
    }
    if (guiIconsTestMode) return runGuiIconsTest(window, app.arguments().at(2));
    if (selectionTestMode) {
        QFile scenarioFile(app.arguments().at(3));
        if (!scenarioFile.open(QIODevice::ReadOnly)) return 2;
        QJsonParseError parseError;
        const auto scenario = QJsonDocument::fromJson(scenarioFile.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !scenario.isObject()) return 2;
        QString error;
        if (!window.runOffscreenSelectionScenario(app.arguments().at(2), scenario.object(),
                app.arguments().at(4), app.arguments().at(5), &error)) {
            std::fprintf(stderr, "GUI selection test failed: %s\n", error.toUtf8().constData());
            return 3;
        }
        std::printf("GUI selection and extraction scenario passed.\n");
        return 0;
    }
    if (browserTestMode)
        return runBrowserTest(window, app, app.arguments().at(2), app.arguments().at(3));
    if (credentialTestMode) {
        if (argc != 3) return 2;
        return runCredentialTest(window, app, app.arguments().at(2));
    }
    if (archiveTestMode)
        return runArchiveTest(window, app, app.arguments().at(2));
    if (exportAllTestMode) {
        QString error;
        const bool passed = window.runOffscreenExportAllScenario(
            app.arguments().at(2), app.arguments().at(3), app.arguments().at(4), &error);
        std::printf("GUI_EXPORT_TEST %s\n", QJsonDocument(window.property("nestedExportReport").toJsonObject())
            .toJson(QJsonDocument::Compact).constData());
        if (!passed) {
            std::fprintf(stderr, "GUI export-all test failed: %s\n",
                         error.toUtf8().constData());
            return 3;
        }
        std::printf("GUI export-all scenario passed.\n");
        return 0;
    }
    if (nestedSelectionTestMode)
        return runNestedSelectionTest(window, app.arguments().at(2),
                                      app.arguments().at(3),
                                      app.arguments().size() > 4
                                          ? app.arguments().at(4) : QString());
    if (fileAssociationTestMode) {
        if (argc != 3) {
            std::fprintf(stderr,
                         "Usage: Peare.exe --file-associations-test <screenshot.png>\n");
            return 2;
        }
        return runFileAssociationTest(window, app, app.arguments().at(2));
    }
    if (previewMode) {
        return runPreview(window, app, app.arguments().at(2), app.arguments().at(3),
                          app.arguments().at(4));
    }
    if (writerTestMode) {
        if (writerSessionMode) {
            std::string line;
            while (std::getline(std::cin, line)) {
                const QJsonObject request = QJsonDocument::fromJson(
                    QByteArray::fromStdString(line)).object();
                QString error;
                const bool passed = !request.isEmpty() && window.runOffscreenWriterScenario(
                    request.value(QStringLiteral("image")).toString(),
                    request.value(QStringLiteral("scenario")).toString(),
                    request.value(QStringLiteral("report")).toString(),
                    request.value(QStringLiteral("screenshot")).toString(), &error);
                const QString resetImage = request.value(QStringLiteral("reset_image")).toString();
                if (passed && !resetImage.isEmpty()) {
                    window.openFilePath(resetImage);
                    app.processEvents();
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                }
                if (!passed)
                    std::fprintf(stderr, "GUI writer test failed: %s\n", error.toUtf8().constData());
                std::printf("PEARE_WRITER_RESULT %d\n", passed ? 0 : 1);
                std::fflush(stdout);
                if (!passed) return 3;
            }
            return 0;
        }
        QString error;
        QThread::msleep(250);
        if (!window.runOffscreenWriterScenario(
                app.arguments().at(2), app.arguments().at(3), app.arguments().at(4),
                app.arguments().at(5), &error)) {
            std::fprintf(stderr, "GUI writer test failed: %s\n",
                         error.toUtf8().constData());
            return 3;
        }
        QThread::msleep(250);
        std::printf("GUI writer scenario passed.\n");
        return 0;
    }
    if (folderOpenTestMode) {
        if (argc != 5) {
            std::fprintf(stderr,
                         "Usage: Peare.exe --folder-open-test <folder> <relative-file> <screenshot.png>\n");
            return 2;
        }
        QString error;
        if (!window.runOffscreenFolderOpenScenario(app.arguments().at(2),
                app.arguments().at(3), app.arguments().at(4), &error)) {
            std::fprintf(stderr, "Folder open test failed: %s\n", error.toUtf8().constData());
            return 3;
        }
        std::printf("Folder file opened through Peare.\n");
        return 0;
    }
    if (startupIconTestMode && argc != 3) {
        std::fprintf(stderr,
                     "Usage: Peare.exe --startup-icons-test <settings.ini>\n");
        return 2;
    }
    if (startupIconTestMode) {
        window.show();
        const QString settingsPath = app.arguments().at(2);
        QTimer::singleShot(100, &window, [&window, &app, settingsPath] {
            window.startBackgroundIconLoading(settingsPath, [&app](size_t loadedCount) {
                std::printf("Loaded configured icons: %llu\n",
                            static_cast<unsigned long long>(loadedCount));
                app.exit(loadedCount > 0 ? 0 : 5);
            });
        });
        return app.exec();
    }

    for (int index = 1; index < app.arguments().size(); ++index) {
        const QString argument = app.arguments().at(index);
        if (!argument.startsWith(QLatin1Char('-')) && QFileInfo::exists(argument)) {
            window.openFilePath(argument);
            break;
        }
    }

    window.show();
    QTimer::singleShot(100, &window, [&window] {
        window.startBackgroundIconLoading();
    });
    return app.exec();
}
