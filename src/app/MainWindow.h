#pragma once

#include "PeareApi.h"
#include "SettingsIcons.h"
#include "ExtractionDialog.h"
#include "peare/peare_writer.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QMainWindow>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QSet>

#include <memory>
#include <functional>
#include <vector>

class QTreeWidgetItem;
class QDragEnterEvent;
class QDropEvent;
class QCloseEvent;
class QPoint;

class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QProgressDialog;
class QScrollArea;
class QSplitter;
class QThread;
class QToolButton;
class QTreeWidget;
class QWidget;
class QTimer;
class QEventLoop;
class SearchDialog;
struct ExtractionRequest;

struct OffscreenPreviewDiagnostics {
    QString selectedType;
    quint64 dataSize = 0;
    QByteArray payloadSha256;
    int previewImageCount = 0;
    int previewTextCharacters = 0;
    bool leaf = false;
    QStringList duplicatePaths;
    QString error;
};

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void startBackgroundIconLoading(
        const QString& settingsPath = QString(),
        std::function<void(size_t)> completion = {});
    void openFilePath(const QString& path);
    void openFilePath(const QString& path, const QString& password);
    bool navigateToResource(const QString& path);
    bool navigateToFirstLeafResource();
    bool selectedResourceIsFileEntry() const;
    bool selectedFileEntryPreviewDeferred() const;
    bool runOffscreenNestedSelectionScenario(const QString& archivePath,
                                            const QString& resourcePath,
                                            QString* error,
                                            const QString& exportPath = QString());
    void requestSelectedPreview();
    bool inspectOffscreenPreview(OffscreenPreviewDiagnostics* diagnostics);
    bool runOffscreenWriterScenario(const QString& imagePath,
                                    const QString& scenarioPath,
                                    const QString& reportPath,
                                    const QString& screenshotPath,
                                    QString* error);
    bool runOffscreenFolderOpenScenario(const QString& directoryPath,
                                        const QString& relativeFilePath,
                                        const QString& screenshotPath,
                                        QString* error);
    bool runOffscreenExportAllScenario(const QString& archivePath,
                                       const QString& destination,
                                       const QString& relativeFilePath,
                                       QString* error);
    bool runOffscreenSelectionScenario(const QString& archivePath,
                                      const QJsonObject& scenario,
                                      const QString& reportPath,
                                      const QString& screenshotPath, QString* error);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct BrowserListing {
        size_t groups = 0;
        size_t resources = 0;
        size_t failures = 0;
        QStringList errors;
        bool stopped = false;
        QString errorText() const;
    };

    struct WriterViewState {
        QString locationPath;
        QString selectionPath;
        QString password;
        QStringList expandedPaths;
    };

    struct BrowserLocationState {
        QString sourcePath;
        bool folderMode = false;
        QString password;
        QByteArray privateKey;
        QString keyPassphrase;
        QString path;
        QStringList selectedPaths;
        QString currentPath;
        QString filter;
        int verticalScroll = 0;
        int horizontalScroll = 0;
    };

    void buildMenus();
    void buildCentralUi();
    void restoreWorkspace();
    void saveWorkspace();
    void refreshConfiguredIcons();
    void setDetailsMode(bool enabled);
    void refreshDetailsView();
    QTreeWidgetItem* makeDetailsRow(QTreeWidgetItem* source);
    void applyDetailsFilter();
    void syncSelectionFromDetails();
    void updateSelection();
    void scheduleDetailsIconLoading();
    void loadNextDetailsIcon();
    void scheduleTreeIconLoading();
    void loadNextTreeIcon();
    void navigateDetailsTo(QTreeWidgetItem* location, bool saveHistory = true);
    void navigateDetailsBack();
    void navigateDetailsForward();
    void navigateDetailsUp();
    void navigateDetailsAddress();
    void navigateBrowserHistory(bool forward, size_t index);
    void buildHistoryMenu(QMenu* menu, bool forward);
    void buildAncestorMenu(QMenu* menu);
    void navigateSourceAncestor(const QString& directory);
    BrowserLocationState captureBrowserLocation() const;
    bool restoreBrowserLocation(const BrowserLocationState& state);
    static void pushBrowserHistory(std::vector<BrowserLocationState>& history,
                                   BrowserLocationState state);
    void updateNavigationUi();
    void refreshBrowserSource();
    void updatePaneVisibility();
    void updateStatusSummary();
    QString detailsPath(QTreeWidgetItem* item) const;
    QString listingLocation(QTreeWidgetItem* item) const;
    QTreeWidgetItem* findDetailsPath(const QString& path) const;
    void selectResourceItem(QTreeWidgetItem* item);
    QTreeWidgetItem* detailsSourceItem(QTreeWidgetItem* row) const;
    void selectDetailsSource(QTreeWidgetItem* source);
    void openFile();
    void openFolder();
    void openFolderPath(const QString& path);
    bool showFolderSummary(const QString& path);
    bool openBrowserSource(const QString& path, const QString& password = QString(),
                           const QByteArray& privateKey = QByteArray(),
                           const QString& keyPassphrase = QString(), bool restoring = false);
    void showFileAssociationSettings();
    void showFileSearch();
    void addFilesToNewContainer();
    void addFilesToContainer(const QStringList& sources = QStringList(),
                             const QString& destination = QString(),
                             QTreeWidgetItem* destinationItem = nullptr);
    void showAbout();
    void showModuleSummary(const QString& filePath,
                           const QString& initialPassword = QString(),
                           const QByteArray& initialPrivateKey = QByteArray(),
                           const QString& initialKeyPassphrase = QString());
    void showSelectedResource(bool forcePreview = false);
    void testCurrentArchive();
    BrowserListing populateFromSession(pearegui::Session* session, QTreeWidgetItem* parentBase);
    void showListingError(const QString& error);
    void expandContainerItem(QTreeWidgetItem* item);
    bool populateLocalDirectory(const QString& path, QTreeWidgetItem* parent);
    enum class LocalTaskResult { Complete, Stopped, Obsolete };
    LocalTaskResult runLocalTask(const QString& label, QThread* worker,
        const std::function<bool(QProgressDialog&)>& publish, const QString& path, QTreeWidgetItem* parent,
        const QString& phase = QString());
    void cancelLocalTask();
    void refreshLocalDirectory(QTreeWidgetItem* parent);
    void showLocalFileMetadata(const QString& path);
    bool showImageFile(const QString& path);
    void showItemContextMenu(QWidget* view, const QPoint& position, QTreeWidgetItem* item);
    QString localMutationDirectory(QTreeWidgetItem* selected) const;
    void createLocalFile(bool directory);
    void createLocalLink(bool junction);
    void renameLocalEntry(QTreeWidgetItem* item);
    void deleteLocalEntry(QTreeWidgetItem* item);
    QString writerEntryPath(QTreeWidgetItem* item) const;
    QString writerDestinationPath(QTreeWidgetItem* item) const;
    bool writerDestinationAvailable(QTreeWidgetItem* item = nullptr) const;
    void updateWriterDestinationActions();
    WriterViewState captureWriterViewState() const;
    void refreshWriterView(const WriterViewState& state,
                           const QString& selectionPath = QString());
    bool selectWriterUpdateTarget(size_t& targetIndex);
    bool runWriterUpdate(const QString& title, const QString& stage,
        const std::function<peare_writer_status(peare_writer_handle)>& operation);
    void showWriterError(const QString& title, const QString& message);
    void reportOffscreenWriterStage(const QString& stage);
    void createWriterEntry(bool directory);
    void renameWriterEntry(QTreeWidgetItem* item);
    void deleteWriterEntry(QTreeWidgetItem* item);
    void replaceWriterEntry(QTreeWidgetItem* item);
    pearegui::Session* sessionOf(QTreeWidgetItem* item) const;
    void exportSelectedOriginal();
    void showExtractionReport(const QJsonObject& report);
    QList<QTreeWidgetItem*> extractionItems() const;
    QJsonObject extractSelection(const ExtractionOptions& options);
    ExtractionRequest captureExtraction(const QList<QTreeWidgetItem*>& items, const ExtractionOptions& options,
                                         bool recursiveResources, bool includeParents);
    QJsonObject executeExtraction(const ExtractionRequest& request);
    bool writeResourceToPath(const pearegui::Resource& resource, const QString& path,
                             QProgressDialog* progress, QString* error);
    QStringList sourceFilesForOutput(QString* error) const;
    bool canWriteExportPath(const QString& path, QString* error) const;
    bool writeConvertedToPath(const QByteArray& bytes, const QString& path, QString* error) const;
    void exportSelectedConverted(const QString& extension);
    void exportAllResources();
    QString exportAllResourcesToDirectory(const QString& destination);
    void clearContent();
    QImage buildFontGlyphMap(const pearegui::Resource& resource, const QString& resourceType,
                             const QVector<quint32>& mapValues, bool usesGlyphIndexes,
                             int pageIndex,
                             int* cellCount = nullptr, int* renderedGlyphCount = nullptr,
                             int* inkedGlyphCount = nullptr,
                             int* columnCount = nullptr, int* imageWidth = nullptr,
                             int* imageHeight = nullptr, int* viewportWidth = nullptr,
                             int* viewportHeight = nullptr) const;
    void showFontGlyphMapPage();

    QWidget* navigationPane_ = nullptr;
    QLabel* sourceIcon_ = nullptr;
    QLabel* sourceLabel_ = nullptr;
    QLabel* sourceFormatLabel_ = nullptr;
    QWidget* navigationBar_ = nullptr;
    QToolButton* backButton_ = nullptr;
    QToolButton* forwardButton_ = nullptr;
    QToolButton* upButton_ = nullptr;
    QLineEdit* addressEdit_ = nullptr;
    QLineEdit* filterEdit_ = nullptr;
    QSplitter* browserSplitter_ = nullptr;
    QTreeWidget* treeView_ = nullptr;
    QTreeWidget* detailsView_ = nullptr;
    QSplitter* splitter_ = nullptr;
    QWidget* previewPane_ = nullptr;
    QTimer* detailsIconTimer_ = nullptr;
    QTimer* treeIconTimer_ = nullptr;
    QLabel* messageLabel_ = nullptr;
    QLabel* statusSummaryLabel_ = nullptr;
    QScrollArea* contentArea_ = nullptr;
    QWidget* contentWidget_ = nullptr;
    QLabel* fontGlyphMapLabel_ = nullptr;
    QLabel* fontGlyphMapImageLabel_ = nullptr;
    QToolButton* fontGlyphMapPreviousButton_ = nullptr;
    QToolButton* fontGlyphMapNextButton_ = nullptr;

    QMenu* resourceMenu_ = nullptr;
    QAction* exportOriginalAction_ = nullptr;
    QAction* extractToolbarAction_ = nullptr;
    QAction* previewResourceAction_ = nullptr;
    QAction* testArchiveAction_ = nullptr;
    QAction* searchAction_ = nullptr;
    QAction* refreshSourceAction_ = nullptr;
    QPointer<SearchDialog> searchDialog_;
    QAction* exportConvertedAction_ = nullptr;
    QMenu* exportConvertedMenu_ = nullptr;
    QString directConvertedExtension_;
    QAction* exportAllAction_ = nullptr;
    QAction* addFilesAction_ = nullptr;
    QAction* createArchiveAction_ = nullptr;
    QAction* showNavigationAction_ = nullptr;
    QAction* showTreeAction_ = nullptr;
    QAction* showPreviewAction_ = nullptr;
    QAction* showOffsetsAction_ = nullptr;
    QAction* newFolderAction_ = nullptr;
    QAction* newFileAction_ = nullptr;
    QAction* newSymbolicLinkAction_ = nullptr;
    QAction* newJunctionAction_ = nullptr;
    QAction* renameAction_ = nullptr;
    QAction* deleteAction_ = nullptr;
    QAction* replaceAction_ = nullptr;

    QString currentFilePath_;
    QString sourceListingError_;
    std::function<void(const QString&)> offscreenListingStage_;
    std::function<void(const QString&)> offscreenSourceTaskBarrier_;
    std::function<void(const QString&, qint64, int)> offscreenBrowserStage_;
    quint64 browserGeneration_ = 0;
    QPointer<QThread> activeLocalThread_;
    QPointer<QEventLoop> activeLocalLoop_;
    QPointer<QTimer> activeLocalTimer_;
    QPointer<QProgressDialog> activeLocalProgress_;
    std::shared_ptr<bool> activeLocalStop_;
    QString activeLocalPath_;
    QTreeWidgetItem* activeLocalParent_ = nullptr;
    QList<QPointer<QThread>> localThreads_;
    QSet<QString> stoppedListingPaths_;
    QString nativeDetailsPath_;
    quint64 nativeDetailsGeneration_ = 0;
    bool pendingIconRefresh_ = false;
    qint64 sourceSizeAtOpen_ = -1;
    QDateTime sourceModifiedAtOpen_;
    QString currentDirectory_;
    QString workspaceSettingsPath_;
    QJsonObject lastExtractionReport_;
    QPointer<QDialog> extractionResultsDialog_;
    bool extractionActive_ = false;
    bool archiveTestActive_ = false;
    bool offscreenWriterScenario_ = false;
    std::function<void(const QString&)> offscreenWriterProgress_;
    int offscreenWriterTargetIndex_ = -1;
    QStringList offscreenWriterTextAnswers_;
    QStringList offscreenWriterFileAnswers_;
    QStringList offscreenWriterAddSources_;
    QString offscreenWriterAddDestination_;
    QStringList offscreenWriterCreateSources_;
    QJsonObject offscreenWriterCreateOptions_;
    int offscreenWriterTextIndex_ = 0;
    int offscreenWriterFileIndex_ = 0;
    QString offscreenWriterError_;
    QVector<QByteArray> directResourcePayloads_;
    QString directResourceType_;
    bool folderMode_ = false;
    bool directImageMode_ = false;
    bool restoringBrowserSource_ = false;
    bool metadataSelection_ = false;
    bool sourceCanAddFiles_ = false;
    peare_writer_update_capabilities sourceWriterCapabilities_ = 0;
    quint64 browserSourceOpenCount_ = 0;
    pearegui::Session currentSession_;
    // Nested container sessions, kept alive as long as their subtree exists.
    std::vector<std::unique_ptr<pearegui::Session>> childSessions_;
    pearegui::Preview currentPreview_;
    QByteArray fontGlyphMapPayload_;
    pearegui::ResourceContext fontGlyphMapContext_;
    QString fontGlyphMapResourceType_;
    QVector<quint32> fontGlyphMapValues_;
    bool fontGlyphMapUsesGlyphIndexes_ = false;
    int fontGlyphMapPage_ = 0;
    SettingsIcons settingsIcons_;
    QThread* iconLoadThread_ = nullptr;

    bool detailsMode_ = false;
    int detailsIconIndex_ = 0;
    size_t treeIconIndex_ = 0;
    std::vector<QTreeWidgetItem*> pendingEmbeddedIconItems_;
    QTreeWidgetItem* currentDetailsLocation_ = nullptr;
    std::vector<BrowserLocationState> previousLocations_;
    std::vector<BrowserLocationState> nextLocations_;
};
