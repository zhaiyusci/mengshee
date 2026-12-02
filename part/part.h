/*
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2003-2004 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Andy Goossens <andygoossens@telenet.be>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2004 Dominique Devriese <devriese@kde.org>
    SPDX-FileCopyrightText: 2004-2007 Albert Astals Cid <aacid@kde.org>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef _PART_H_
#define _PART_H_

#include <config-okular.h>

#if HAVE_DBUS
#include <QDBusAbstractAdaptor> // for Q_NOREPLY
#else                           // HAVE_DBUS
#define Q_NOREPLY
#endif // HAVE_DBUS
#include <QHash>
#include <QIcon>
#include <QList>
#include <QPointer>
#include <QProcess>
#include <QRectF>
#include <QSizeF>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <optional>

#include <KCompressionDevice>
#include <KIO/Job>
#include <KMessageWidget>
#include <KParts/ReadWritePart>
#include <KPluginFactory>

#include "../core/document.h"
#include "../core/observer.h"
#include "../core/readingview.h"
#include "../interfaces/viewerinterface.h"
#include "../kdocumentviewer.h"

#include "okularpart_export.h"
#include "editingmode.h"

class QAction;
class QWidget;
class QPrinter;
class QMenu;

class KConfigDialog;
class KSelectAction;
class KDirWatch;
class KHamburgerMenu;
class KMainWindow;
class KToggleAction;
class KToggleFullScreenAction;
class QTemporaryFile;
class QAction;
class QJsonObject;
namespace KParts
{
class GUIActivateEvent;
}

class FindBar;
class AiBridge;
class QProcess;
class ThumbnailList;
class ThumbnailController;
class PageSizeLabel;
class PageView;
class PresentationWidget;
class ProgressWidget;
class SearchWidget;
class Sidebar;
class TOC;
class MiniBar;
class MiniBarLogic;
class FileKeeper;
class Reviews;
class BookmarkList;
class DrawingToolActions;
class Layers;
class SignaturePanel;

#if HAVE_PURPOSE
namespace Purpose
{
class Menu;
}
#endif

namespace Okular
{
class BrowserExtension;
class DocumentWorkspace;
class ExportFormat;

/**
 * Describes the possible embedding modes of the part
 *
 * @since 0.14 (KDE 4.8)
 */
enum EmbedMode {
    UnknownEmbedMode,
    NativeShellMode,  // embedded in the native Okular' shell
    PrintPreviewMode, // embedded to show the print preview of a document
    ViewerWidgetMode  // the part acts as a widget that can display all kinds of documents
};

/**
 * This is a "Part".  It that does all the real work in a KPart
 * application.
 *
 * @short Main Part
 * @author Wilco Greven <greven@kde.org>
 * @version 0.2
 */
class OKULARPART_EXPORT Part : public KParts::ReadWritePart, public Okular::DocumentObserver, public KDocumentViewer, public Okular::ViewerInterface, public Okular::PageEditingInterface
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.okular")
    Q_INTERFACES(KDocumentViewer)
    Q_INTERFACES(Okular::ViewerInterface)
    Q_INTERFACES(Okular::PageEditingInterface)

    friend class PartTest;
    friend class PageBackingFileCommand;
    friend class LivePageMoveCommand;
    friend class LivePageAttachmentCommand;
    friend class LivePageAppendCommand;
    friend class LivePageRotationCommand;
    friend class LivePageBoxCommand;
    friend class LiveNotePageCommand;
    friend class LiveNamedDestinationCommand;
    friend class LiveNamedDestinationRenameCommand;

public:
    // Default constructor
    /**
     * If one element of 'args' contains one of the strings "Print/Preview" or "ViewerWidget",
     * the part will be set up in the corresponding mode. Additionally, it is possible to specify
     * which config file should be used by adding a string containing "ConfigFileName=<file name>"
     * to 'args'.
     **/
    Part(QObject *parent, const QVariantList &args);

    // Destructor
    ~Part() override;

    // inherited from DocumentObserver
    void notifySetup(const QList<Okular::Page *> &pages, int setupFlags) override;
    void notifyViewportChanged(bool smoothMove) override;
    void notifyPageChanged(int page, int flags) override;

    bool openDocument(const QUrl &url, uint page) override;
    void startPresentation() override;
    QStringList supportedMimeTypes() const override;

    QUrl realUrl() const;

    void showSourceLocation(const QString &fileName, int line, int column, bool showGraphically = true) override;
    void clearLastShownSourceLocation() override;
    bool isWatchFileModeEnabled() const override;
    void setWatchFileModeEnabled(bool enable) final;
    bool areSourceLocationsShownGraphically() const override;
    void setShowSourceLocationsGraphically(bool show) override;
    bool openNewFilesInTabs() const override;
    QWidget *getSideContainer() const override;
    void insertBlankPageAfterCurrentPage() override;
    void deleteCurrentPage() override;
    Q_INVOKABLE bool activateTabIfAlreadyOpenFile() const;

    void setModified(bool modified) override;

    /** Accessor for the underlying annotations model
     * \note: this is primarily meant for tests, if you need it elsewhere
     * please reconsider or at least update this comment.
     */
    QAbstractItemModel *annotationsModel() const;

public Q_SLOTS: // dbus
    Q_SCRIPTABLE Q_NOREPLY void goToPage(uint page) override;
    Q_SCRIPTABLE Q_NOREPLY void openDocument(const QString &doc);
    Q_SCRIPTABLE uint pages();
    Q_SCRIPTABLE uint currentPage();
    Q_SCRIPTABLE QString currentDocument();
    Q_SCRIPTABLE QString documentMetaData(const QString &metaData) const;
    Q_SCRIPTABLE void slotPreferences();
    Q_SCRIPTABLE void slotFind();
    Q_SCRIPTABLE void slotPrintPreview();
    Q_SCRIPTABLE void slotPreviousPage();
    Q_SCRIPTABLE void slotNextPage();
    Q_SCRIPTABLE void slotGotoFirst();
    Q_SCRIPTABLE void slotGotoLast();
    Q_SCRIPTABLE void slotTogglePresentation();
    Q_SCRIPTABLE void slotToggleChangeColors();
    Q_SCRIPTABLE void slotSetChangeColors(bool active);
    Q_SCRIPTABLE Q_NOREPLY void reload();
    Q_SCRIPTABLE Q_NOREPLY void enableStartWithPrint();
    Q_SCRIPTABLE Q_NOREPLY void enableExitAfterPrint();
    Q_SCRIPTABLE Q_NOREPLY void enableStartWithFind(const QString &text);
    Q_SCRIPTABLE Q_NOREPLY void setEditorCmd(const QString &editorCmd);
    Q_SCRIPTABLE void slotOpenContainingFolder();
    Q_SCRIPTABLE void slotCopyAnnotation();
    Q_SCRIPTABLE void slotCopyTextSelectionOrAnnotation();
    Q_SCRIPTABLE void slotPasteAnnotation();

Q_SIGNALS:
    void enablePrintAction(bool enable);
    void openSourceReference(const QString &absFileName, int line, int column); /* NOLINT(bugprone-derived-method-shadowing-base-method) cppcheck-suppress duplInheritedMember; see viewerinterface*/
    void viewerMenuStateChange(bool enabled);                                   /* NOLINT(bugprone-derived-method-shadowing-base-method) cppcheck-suppress duplInheritedMember */
    void enableCloseAction(bool enable);
    void mimeTypeChanged(const QMimeType &mimeType);
    void urlsDropped(const QList<QUrl> &urls);
    void fitWindowToPage(const QSize pageViewPortSize, const QSize pageSize);
    void maxRecentItemsChanged(const int);
    /**
     * Request to open a newly signed file
     * \param path file to open
     * \param pageNumber page to show (1-indexed)
     */
    void requestOpenNewlySignedFile(const QString &path, int pageNumber);
    /** Request that the shell open a generated PDF without replacing this tab. */
    void requestOpenNewFile(const QString &path);

protected:
    // reimplemented from KParts::ReadWritePart
    bool openFile() override;
    bool openUrl(const QUrl &url) override;
    void guiActivateEvent(KParts::GUIActivateEvent *event) override;
    void displayInfoMessage(const QString &message, KMessageWidget::MessageType messageType = KMessageWidget::Information, int duration = -1);

public:
    bool queryClose() override;
    bool closeUrl() override;
    bool closeUrl(bool promptToSave) override;
    void setReadWrite(bool readwrite) override;
    bool saveAs(const QUrl &saveUrl) override;

protected Q_SLOTS:
    // connected to actions
    void openUrlFromDocument(const QUrl &url);
    void openUrlFromBookmarks(const QUrl &url);
    void handleDroppedUrls(const QList<QUrl> &urls);
    void slotGoToPage();
    void slotHistoryBack();
    void slotHistoryNext();
    void slotAddBookmark();
    void slotRenameBookmarkFromMenu();
    void slotRemoveBookmarkFromMenu();
    void slotRenameCurrentViewportBookmark();
    void slotPreviousBookmark();
    void slotNextBookmark();
    void slotFindNext();
    void slotFindPrev();
    bool slotSaveFileAs(bool showOkularArchiveAsDefaultFormat = false);
    void slotNewConfig();
    void slotShowMenu(const Okular::Page *page, const QPoint point);
    void slotShowTOCMenu(const Okular::DocumentViewport &vp, const QPoint point, const QString &title);
    void slotShowProperties();
    void slotShowEmbeddedFiles();
    void slotShowLeftPanel();
    void slotShowBottomBar();
    void slotShowPresentation();
    void slotHidePresentation();

    /**
     * Updates the menu that is by default at the right end of the toolbar.
     * In true "simple by default" fashion, the menu only contains the most important actions
     * which are needed to use all essential Okular features. More advanced actions can be
     * discovered through a sub-menu (@see KConfigWidgets::KHamburgerMenu::setMenuBarAdvertised()).
     */
    void slotUpdateHamburgerMenu();
    void slotExportAs(QAction *);
    bool slotImportPSFile();
    void slotAboutBackend();
    void slotReload();
    void close();
    void cannotQuit();
    void slotShowFindBar();
    void slotHideFindBar();
    void slotShowAiChatWindow();
    void stopAiChatWindow();
    void slotJobStarted(KIO::Job *job);
    void slotJobFinished(KJob *job);
    void loadCancelled(const QString &reason);
    void setWindowTitleFromDocument();
    // can be connected to widget elements
    void updateViewActions();
    void updateBookmarksActions();
    void enableTOC(bool enable);
    void slotRebuildBookmarkMenu();
    void enableLayers(bool enable);
    void enableSidebarSignaturesItem(bool enable);

public Q_SLOTS:
    bool saveFile() override;
    // connected to Shell action (and browserExtension), not local one
    void slotPrint();
    void slotFileDirty(const QString &);
    bool slotAttemptReload(bool oneShot = false, const QUrl &newUrl = QUrl());
    void psTransformEnded(int, QProcess::ExitStatus);

    void errorMessage(const QString &message, int duration = 0);
    void warningMessage(const QString &message, int duration = -1);
    void noticeMessage(const QString &message, int duration = -1);

    void moveSplitter(const int sideWidgetSize);
#if HAVE_NEW_SIGNATURE_API
    void finishSigning();
#endif

private:
    friend class PartTest;
    bool aboutToShowContextMenu(QMenu *menu, QAction *action, QMenu *contextMenu);
    void showMenu(const Okular::Page *page, const QPoint point, const QString &bookmarkTitle = QString(), const Okular::DocumentViewport &vp = DocumentViewport(), bool showTOCActions = false, PageView *sourceView = nullptr);
    KConfigDialog *realSlotPreferences();
    /**
     * Searches the actionCollections of all KXMLGUIClients that were created by the same factory()
     * as this Part for a QAction that has both the specified name and the specified class.
     * @return an action with class @p Action and name @p actionName. nullptr if no such action is found.
     */
    template<class Action = QAction> Action *findActionInKPartHierarchy(const QString &actionName);
    /** @return the first KMainWindow among the ancestors of this part. nullptr if no KMainWindow is found. */
    KMainWindow *findMainWindow();
    bool eventFilter(QObject *watched, QEvent *event) override;
    Document::OpenResult doOpenFile(const QMimeType &mime, const QString &fileNameToOpen, bool *isCompressedFile);
    bool openUrl(const QUrl &url, bool swapInsteadOfOpening);

    void setupViewerActions();
    void setViewerShortcuts();
    void setupActions();

    void setupPrint(QPrinter &printer);
    bool doPrint(QPrinter &printer);
    bool handleCompressed(QString &destpath, const QString &path, KCompressionDevice::CompressionType compressionType);
    void rebuildBookmarkMenu(bool unplugActions = true);
    void updateAboutBackendAction();
    void unsetDummyMode();
    void slotRenameBookmark(const DocumentViewport &viewport);
    void slotRemoveBookmark(const DocumentViewport &viewport);
    void resetStartArguments();
    void checkNativeSaveDataLoss(bool *out_wontSaveForms, bool *out_wontSaveAnnotations) const;
    bool applyPageEditBackingFile(const QString &fileName, int pageNumber, bool forcePageTopologyChanged = false, bool preserveViewport = false);
    bool applyLivePageMove(int sourcePage, int destinationPage);
    bool applyLivePageAttachment(bool attach, int insertAfterPage, quint64 editId);
    bool applyLivePageAttachments(bool attach, int firstInsertAfterPage, const QList<quint64> &editIds);
    // Attaches or detaches a note page without moving the reader. The page-level
    // helper follows the affected page, which is right for page editing and
    // wrong for a note the reader is looking at on an earlier page.
    bool applyLiveNotePageAttachment(bool attach, int insertAfterPage, quint64 editId);
    bool applyLivePageRotation(int pageNumber, int rotationDegrees, bool followPage);
    // Applies per-edge moves of a page's visible box (PDF points, unrotated axes)
    // for undo and redo.
    bool applyLivePageBox(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta);
    bool applyLiveNamedDestination(const QString &name, const std::optional<DocumentViewport> &destination, QString *errorText = nullptr);
    bool canUsePageLevelEditing() const;
    void setAdvancedModeEnabled(bool enabled);
    void setEditingMode(EditingMode mode);
    void updatePageEditActions();
    void editOcrTextLayer();
    void applyOcrTextLayerChange(int pageNumber, const QList<Okular::OcrTextWord> &before, const QList<Okular::OcrTextWord> &after);
    void insertPageWithDialog(int pageNumber);
    void insertPageFromTemplateWithDialog(int pageNumber);
    void insertBlankPage(int insertAfterPageNumber, const QSizeF &pageSize);
    // Size of a blank page that should match the given 0-based page, in PDF
    // points. Falls back to A4 when the page size is unavailable.
    QSizeF blankPageSizeForReference(int referencePage) const;
    void insertPdfPage(int insertAfterPageNumber, const QString &insertedFileName, int pageToInsert);
    // Appends every page of another local PDF to the end of the document as one
    // undo step and reports why it failed. The caller asks for the file and the
    // named-destination conflict policy. Returns the number of appended pages.
    int appendPdfFile(const QString &fileName, bool resolveDestinationConflicts, QString *errorText);
    void insertBlankPageAfterPage(int pageNumber);
    void duplicatePage(int pageNumber);
    void addReadingView(int pageNumber, const QRectF &displayRectangle);
    bool addReadingViewWithNumber(int pageNumber, const QRectF &displayRectangle, int number);
    void editReadingViewNumber(int pageNumber, const QString &id);
    void deleteReadingView(int pageNumber, const QString &id);
    void changeReadingViewRectangle(int pageNumber, const QString &id, const QRectF &displayRectangle);
    bool commitReadingViews(int pageNumber, const QList<Okular::ReadingView> &views, const QString &undoText);
    void refreshReadingViews();
    bool applyReadingViewsToDocument(int sourcePage);
    void stopClickNumbering();
    void numberReadingViewByClick(int pageNumber, const QString &viewId);
    void numberCalloutByClick(int pageNumber, Okular::Annotation *annotation);
    bool commitReadingViewBatch(const QList<QPair<int, QList<Okular::ReadingView>>> &batch, const QString &undoText, QString *error);
    void addNamedDestination(int pageNumber, const Okular::NormalizedPoint &position);
    void startBatchNamedDestinationCreation();
    // Appends a blank note page, registers its named destination, writes the
    // note link at the clicked position and opens the new page in an
    // auxiliary frame. sourceView is the frame the click came from.
    void addNotePage(PageView *sourceView, int pageNumber, const Okular::NormalizedPoint &position);
    // mnote-<source page>-<sequence>. The sequence is the next unused number
    // for that source page, so names stay readable and stable.
    QString nextNotePageDestinationName(int sourcePageNumberOneBased) const;
    bool addNamedDestinationWithName(int pageNumber, const Okular::NormalizedPoint &position, const QString &name, bool replaceExistingWithoutPrompt);
    void renameNamedDestination(const QString &oldName);
    void deleteNamedDestination(const QString &name);
    void moveNamedDestination(const QString &name, int pageNumber, const Okular::NormalizedPoint &position);
    void editPdfLink(int sourcePageNumber, const QRectF &normalizedLinkRectangle, const QString &currentDestinationName, const Okular::DocumentViewport &currentDestination, const QUrl &currentExternalUrl, const QString &currentRemoteFileName, const QString &currentRemoteDestinationName);
    void createPdfLink(int sourcePageNumber, const QRectF &normalizedLinkRectangle);
    void changePdfLinkRectangle(int sourcePageNumber, const QRectF &oldNormalizedRectangle, const QRectF &newNormalizedRectangle);
    void deletePdfLink(int sourcePageNumber,
                       const QRectF &normalizedLinkRectangle,
                       const QString &currentDestinationName,
                       const Okular::DocumentViewport &currentDestination,
                       const QUrl &currentExternalUrl,
                       const QString &currentRemoteFileName);
    void configurePdfLink(int sourcePageNumber,
                          const QRectF &normalizedLinkRectangle,
                          const QString &currentDestinationName,
                          const Okular::DocumentViewport &currentDestination,
                          const QUrl &currentExternalUrl,
                          const QString &currentRemoteFileName,
                          const QString &currentRemoteDestinationName,
                          bool creating);
    bool applyLiveNamedDestinationRename(const QString &oldName, const QString &newName, QString *errorText);
    QString pageTemplateFileName() const;
    void setPageTemplateFileName(const QString &fileName);
    void deletePage(int pageNumber);
    void setPageRotation(int pageNumber, int rotationDegrees);
    // Changes the visible size of one page and records a single undo step. A size
    // keeps the lower-left corner; changePageBox moves single edges instead, which
    // is what a border drag needs.
    void changePageSize(int pageNumber, const QSizeF &sizeInPoints);
    void changePageBox(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta);
    void changePageSizeWithDialog(int pageNumber);
    void movePageTo(int sourcePage, int destinationPage);
    void movePageFromThumbnail(int sourcePage, int targetPage, bool insertAfterTarget);
    bool documentHasTemplateNotes() const;
    void refreshTemplateNotes();
    PageView *workspaceActivePageView() const;
    int workspaceActivePageNumber() const;
    void connectWorkspacePageView(PageView *view);
    void openAuxiliaryView(PageView *sourceView, const Okular::DocumentViewport &target, const QString &title, bool alignTarget = true);
    void registerWorkspacePageViewActions(PageView *view);
    void routeWorkspacePageViewActions(PageView *view);
    void updateWorkspacePageViews();

    enum SaveAsFlag {
        NoSaveAsFlags = 0,      ///< No options
        SaveAsOkularArchive = 1 ///< Save as Okular Archive (.okular) instead of document's native format
    };
    Q_DECLARE_FLAGS(SaveAsFlags, SaveAsFlag)

    bool saveAs(const QUrl &saveUrl, SaveAsFlags flags);

    void setFileToWatch(const QString &filePath);
    void unsetFileToWatch();

#if HAVE_PURPOSE
    void slotShareActionFinished(const QJsonObject &output, int error, const QString &message);
#endif

    bool tryOpeningUrlWithFragmentAsName();

    /**
     * Initializes Okular::Settings.
     * Determines the config file path, and performs configuration updates not handled by kconf_update.
     *
     * @param args As passed to Part::Part().
     */
    void setupConfigSkeleton(const QVariantList &args);

    static int numberOfParts;

    QTemporaryFile *m_tempfile;

    // the document
    Okular::Document *m_document;
    QDateTime m_fileLastModified;
    QString m_temporaryLocalFile;
    bool isDocumentArchive;
    bool m_documentOpenWithPassword;
    bool m_swapInsteadOfOpening; // if set, the next open operation will replace the backing file (used when reloading just saved files)
    bool m_warnedAboutModifyingUnsaveableDocument = false;

    // main widgets
    Sidebar *m_sidebar;
    SearchWidget *m_searchWidget;
    QPointer<FindBar> m_findBar;
    AiBridge *m_aiBridge = nullptr;
    QProcess *m_aiChatProcess = nullptr;
    QByteArray m_aiChatOutput;
    QString m_aiDocumentId;
    QString m_aiDocumentTitle;
    KMessageWidget *m_migrationMessage;
    KMessageWidget *m_topMessage;
    KMessageWidget *m_formsMessage;
    KMessageWidget *m_printMightDifferMessage;
    KMessageWidget *m_infoMessage;
    KMessageWidget *m_signatureMessage;
#if HAVE_NEW_SIGNATURE_API
    KMessageWidget *m_signatureInProgressMessage;
    QPointer<PageView> m_signingPageView;
#endif
    QPointer<ThumbnailList> m_thumbnailList;
    QPointer<ThumbnailController> m_thumbnailController;
    QPointer<PageView> m_pageView;
    QPointer<DocumentWorkspace> m_documentWorkspace;
    QPointer<PageView> m_workspaceActionOwner;
    QPointer<PageView> m_workspaceActionView;
    QHash<QString, QPointer<QAction>> m_workspaceActionOwnerActions;
    QStringList m_workspaceRoutedActionNames;
    QPointer<QAction> m_workspaceFormsAction;
    QPointer<TOC> m_toc;
    bool m_tocEnabled;
    QPointer<MiniBarLogic> m_miniBarLogic;
    QPointer<MiniBar> m_miniBar;
    QPointer<MiniBar> m_pageNumberTool;
    QPointer<QWidget> m_bottomBar;
    QPointer<PresentationWidget> m_presentationWidget;
    QPointer<ProgressWidget> m_progressWidget;
    QPointer<PageSizeLabel> m_pageSizeLabel;
    QPointer<Reviews> m_reviewsWidget;
    QPointer<BookmarkList> m_bookmarkList;
    QPointer<Layers> m_layers;
    QPointer<SignaturePanel> m_signaturePanel;

    // document watcher (and reloader) variables
    KDirWatch *m_watcher;
    QString m_watchedFilePath, m_watchedFileSymlinkTarget;
    QTimer *m_dirtyHandler;
    QUrl m_oldUrl;
    Okular::DocumentViewport m_viewportDirty;
    struct ReloadWorkspaceViewState {
        QPointer<PageView> view;
        Okular::DocumentViewport viewport;
    };
    QList<ReloadWorkspaceViewState> m_reloadWorkspaceViewStates;
    QPointer<PageView> m_reloadWorkspaceActiveView;
    bool m_isReloading;
    bool m_wasPresentationOpen;
    QWidget *m_dirtyToolboxItem;
    bool m_wasSidebarVisible;
    bool m_fileWasRemoved;
    Rotation m_dirtyPageRotation;

    // Remember the search history
    QStringList m_searchHistory;

    // actions
    QAction *m_gotoPage;
    QAction *m_prevPage;
    QAction *m_nextPage;
    QAction *m_beginningOfDocument;
    QAction *m_endOfDocument;
    QAction *m_historyBack;
    QAction *m_historyNext;
    QAction *m_addBookmark;
    QAction *m_renameBookmark;
    QAction *m_prevBookmark;
    QAction *m_nextBookmark;
    QAction *m_openAuxiliaryView;
    QAction *m_copy;
    QAction *m_copyWithoutLineBreaks;
    QAction *m_pasteAnnotation;
    QAction *m_selectAll;
    QAction *m_selectCurrentPage;
    QAction *m_find;
    QAction *m_findNext;
    QAction *m_findPrev;
    QAction *m_aiChatWindow;
    QAction *m_save;
    QAction *m_saveAs;
    QAction *m_printPreview;
    QAction *m_showProperties;
    QAction *m_showEmbeddedFiles;
    QAction *m_exportAs;
    QAction *m_exportAsText;
    QAction *m_exportAsImages = nullptr;
    QAction *m_exportAsFlattenedPdf = nullptr;
    QAction *m_exportAsDocArchive;
#if HAVE_PURPOSE
    QAction *m_share;
#endif
    QAction *m_showPresentation;
    QAction *m_openContainingFolder;
    KHamburgerMenu *m_hamburgerMenuAction;
    KToggleAction *m_showMenuBarAction;
    KToggleAction *m_showLeftPanel;
    KToggleAction *m_showBottomBar;
    QAction *m_showSignaturePanel;
    KToggleFullScreenAction *m_showFullScreenAction;
    QAction *m_aboutBackend;
    QAction *m_reload;
    QAction *m_compressPdf = nullptr;
    QAction *m_combinePdfFiles = nullptr;
    QAction *m_appendPdfFile = nullptr;
    QAction *m_recognizeEnglishText = nullptr;
    QAction *m_editOcrTextLayer = nullptr;
    QAction *m_addCurrentPageToContents = nullptr;
    QAction *m_readByViews = nullptr;
    QAction *m_addReadingView = nullptr;
    KSelectAction *m_editingModeSelector = nullptr;
    QAction *m_applyReadingViewsToDocument = nullptr;
    QAction *m_generateReadingViews = nullptr;
    QString m_mathpixBaseUrl = QStringLiteral("https://api.mathpix.com");
    QString m_glmOcrBaseUrl = QStringLiteral("https://open.bigmodel.cn/api/paas/v4");
    QAction *m_aiReadingViews = nullptr;
    enum class ViewDetector { Local, Glm, Chat };
    QAction *m_chatReadingViews = nullptr;
    QAction *m_glmOcr = nullptr;
    QAction *m_aiOcr = nullptr;
    QAction *m_numberByClicking = nullptr;
    QHash<int, QStringList> m_viewNumberingPrefix;
    QHash<int, QList<QPair<int, Okular::Annotation *>>> m_calloutNumberingPrefix;
    bool m_generatingReadingViews = false;
    bool m_readingViewDetectionInvalidated = false;
    QAction *m_addNamedDestination = nullptr;
    QAction *m_addNamedDestinationsFromTemplate = nullptr;
    QAction *m_createLink = nullptr;
    QAction *m_addNotePage = nullptr;
    QAction *m_insertPage = nullptr;
    QAction *m_setPageTemplate = nullptr;
    QAction *m_insertPageFromTemplate = nullptr;
    QAction *m_insertBlankPageAfterCurrentPage = nullptr;
    QAction *m_duplicateCurrentPage = nullptr;
    QAction *m_rotateCurrentPage = nullptr;
    QAction *m_rotateCurrentPageLeft = nullptr;
    QAction *m_rotateCurrentPageRight = nullptr;
    QAction *m_resetCurrentPageRotation = nullptr;
    QAction *m_changeCurrentPageSize = nullptr;
    QAction *m_deleteCurrentPage = nullptr;
    bool m_advancedModeEnabled = false; // Legacy alias for CrossReferences only.
    EditingMode m_editingMode = EditingMode::Reading;
    bool m_updatingEditingMode = false;
    QMetaObject::Connection m_modeToolBarFactoryConnection;
    bool m_batchNamedDestinationCreationActive = false;
    bool m_batchNamedDestinationReplaceConflicts = false;
    QString m_batchNamedDestinationTemplate = QStringLiteral("eq-{x}");
    int m_batchNamedDestinationNextNumber = 1;
    QHash<QString, QString> m_batchNamedDestinationExistingViewports;
    QMenu *m_exportAsMenu;
#if HAVE_PURPOSE
    Purpose::Menu *m_shareMenu;
#endif
    QAction *m_closeFindBar;
    DrawingToolActions *m_presentationDrawingActions;

    BrowserExtension *m_bExtension;

    QList<Okular::ExportFormat> m_exportFormats;
    QList<QAction *> m_bookmarkActions;
    bool m_cliPresentation;
    bool m_cliPrint;
    bool m_cliPrintAndExit;
    QString m_addBookmarkText;
    QIcon m_addBookmarkIcon;

    EmbedMode m_embedMode;

    QUrl m_realUrl;

    KXMLGUIClient *m_generatorGuiClient;
    FileKeeper *m_keeper;

    // Timer for m_infoMessage
    QTimer *m_infoTimer;

    QString m_registerDbusName;

    // String to search in document startup
    QString m_textToFindOnOpen;

    // Set when opening an url that had fragment so that if it fails opening we try adding the fragment to the filename
    // if we're opening http://localhost/foo#bar.pdf and the filename contains an # we can open it after trying to open foo fails
    QUrl m_urlWithFragment;

    // Current value of maxRecentItems to detect value change, and inform shell
    int m_maxRecentItems;
    QString m_latexStemtexProfileName;
    QString m_latexStemtexTexmfRoot;

    enum class OcrEngine { Local, Chat, Service, Select };
    QAction *m_recognizeContent = nullptr;
    bool reviewGeneratedViews(const QList<QPair<int, QList<Okular::ReadingView>>> &batch, int count, int replaced, const QString &title, const QUrl &documentUrl);
    void recognizeText(OcrEngine engine);
    void updateOcrServiceAction();

private Q_SLOTS:
    void slotCompressPdf();
    void slotCombinePdfFiles();
    void slotAppendPdfFile();
    void generateReadingViews(ViewDetector detector);
    void slotInsertPage();
    void slotSetPageTemplate();
    void slotInsertPageFromTemplate();
    void slotInsertBlankPageAfterCurrentPage();
    void slotDuplicateCurrentPage();
    void slotDeleteCurrentPage();
    void slotAccessibilityPreferences();
    void slotAnnotationPreferences();
    void slotHandleActivatedSourceReference(const QString &absFileName, int line, int col, bool *handled);
};

}

#endif
