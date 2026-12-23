/*
    SPDX-FileCopyrightText: 2004 Enrico Ros <eros.kde@email.it>
    SPDX-FileCopyrightText: 2004 Albert Astals Cid <aacid@kde.org>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    With portions of code from kpdf/kpdf_pagewidget.h by:
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2003 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2003 Kurt Pfeifle <kpfeifle@danka.de>

    SPDX-License-Identifier: GPL-2.0-or-later
*/
// This file follows coding style described in kdebase/kicker/HACKING

#ifndef _OKULAR_PAGEVIEW_H_
#define _OKULAR_PAGEVIEW_H_

#include "config-okular.h"
#include "core/area.h"
#include "core/document.h"
#include "core/generator.h"
#include "core/observer.h"
#include "core/view.h"
#include "okularpart_export.h"
#include "pageviewutils.h"
#include <QAbstractScrollArea>
#include <QDomElement>
#include <QList>
#include <QStringList>
#include <QUrl>

#include "signaturepartutils.h"

class QMenu;
class QMimeData;
class QColor;
class KActionCollection;
class AnnotationPopup;
class PageViewAnnotator;

namespace Okular
{
class Action;
class Document;
class DocumentViewport;
class FormField;
class FormFieldSignature;
class Annotation;
class MovieAction;
class RenditionAction;
class SignatureAnnotation;
}

class PageViewPrivate;

class QGestureEvent;
class QNativeGestureEvent;

/**
 * @short The main view. Handles zoom and continuous mode.. oh, and page
 * @short display of course :-)
 * ...
 */
class PageView : public QAbstractScrollArea, public Okular::DocumentObserver, public Okular::View
{
    Q_OBJECT

public:
    PageView(QWidget *parent, Okular::Document *document, bool independentNavigation = false);
    ~PageView() override;

    OKULARPART_EXPORT bool mapGlobalPosToPagePoint(QPoint globalPos, int *pageNumber, Okular::NormalizedPoint *point) const;
    QStringList namedDestinationsAtGlobalPos(QPoint globalPos) const;
    OKULARPART_EXPORT bool readingViewMode() const;
    OKULARPART_EXPORT void setReadingViewMode(bool enabled);
    OKULARPART_EXPORT int displayedPageCount() const;
    OKULARPART_EXPORT int displayedPageNumber() const;
    OKULARPART_EXPORT Okular::DocumentObserver *displayedPagePixmapObserver(int index) const;
    OKULARPART_EXPORT QSize displayedPageUncroppedSize(int index) const;
    OKULARPART_EXPORT QString displayedPageLabel(int index) const;
    OKULARPART_EXPORT void goToDisplayedPage(int index, bool atBottom = false);
    // Compatibility aliases for cross-reference mode, not an umbrella editor mode.
    OKULARPART_EXPORT bool advancedModeEnabled() const;
    void setAdvancedModeEnabled(bool enabled);
    OKULARPART_EXPORT void setCrossReferenceModeEnabled(bool enabled);
    OKULARPART_EXPORT void setOcrModeEnabled(bool enabled);
    /**
     * Page Editing mode shows resize handles on every border and corner of the
     * page under the pointer. Dragging one moves that border (or those two
     * borders); the opposite ones stay put, so the content does not move relative
     * to them.
     */
    OKULARPART_EXPORT void setPageEditModeEnabled(bool enabled);
    /**
     * The rectangle a page resize handle occupies, in content coordinates, for
     * \a index from 0 to 7. Drawing and hit testing share it, so a handle can always
     * be grabbed exactly where it is painted.
     */
    static OKULARPART_EXPORT QRectF pageSizeHandleRectangle(const QRectF &pageRect, int index);
    /** The index of the handle under \a point, or -1 when there is none. */
    static OKULARPART_EXPORT int pageSizeHandleIndexAt(const QRectF &pageRect, const QPointF &point);
    /** Per-edge moves of a page box, in PDF points in the page's unrotated axes. */    struct PageBoxDeltas {
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;
        bool isZero() const
        {
            return x1 == 0.0 && y1 == 0.0 && x2 == 0.0 && y2 == 0.0;
        }
    };
    /**
     * Turns a border drag into moves of the page box's four edges. The arguments
     * are the distances the display's left, top, right and bottom border travelled
     * outward, in PDF points; a negative value means that border moved inward. The
     * result is in the page's own unrotated axes, so a rotated page behaves the
     * same way, and it is limited to the sizes the page editor accepts (1 to 20000
     * points per side), which keeps a drag from being rejected mid-gesture.
     */
    static OKULARPART_EXPORT PageBoxDeltas pageBoxDeltasForBorderDrag(const QSizeF &sizeInPoints, double leftDelta, double topDelta, double rightDelta, double bottomDelta, int rotationDegrees);
    OKULARPART_EXPORT bool ocrModeEnabled() const;
    OKULARPART_EXPORT bool namedDestinationsVisible() const;
    void refreshNamedDestinations();
    void setNamedDestinationMarker(const QString &name, int pageNumber, const Okular::NormalizedPoint &position);
    void removeNamedDestinationMarker(const QString &name);
    void startNamedDestinationCreation(bool continuous = false);
    void cancelNamedDestinationCreation();
    void startLinkCreation();
    // Note-page placement: one click marks where the link to the newly
    // appended note page is written.
    OKULARPART_EXPORT void startNotePageCreation();
    OKULARPART_EXPORT void cancelNotePageCreation();
    OKULARPART_EXPORT bool isNotePageCreationActive() const;
    // Reading View rectangles are display-normalized here; Part converts the
    // temporary page rotation before writing canonical model coordinates.
    OKULARPART_EXPORT bool readingViewEditingEnabled() const;
    OKULARPART_EXPORT void setReadingViewEditingEnabled(bool enabled);
    OKULARPART_EXPORT void startReadingViewCreation();
    OKULARPART_EXPORT void cancelReadingViewCreation();
    OKULARPART_EXPORT bool isReadingViewCreationActive() const;
    enum class ClickNumberingTarget { None, Views, NumberedCallouts };
    OKULARPART_EXPORT ClickNumberingTarget clickNumberingTarget() const;
    OKULARPART_EXPORT void setClickNumberingTarget(ClickNumberingTarget target);
    OKULARPART_EXPORT void refreshReadingViews();
    OKULARPART_EXPORT QStringList readingViewsAtGlobalPos(QPoint globalPos, int *pageNumber = nullptr) const;
    OKULARPART_EXPORT bool startOcrTextEditing(int pageNumber);
    OKULARPART_EXPORT void stopOcrTextEditing();
    OKULARPART_EXPORT bool isOcrTextEditing() const;
    void finishOcrWordEditing();

    // Zoom mode ( last 4 are internally used only! )
    enum ZoomMode { ZoomFixed = 0, ZoomFitWidth = 1, ZoomFitPage = 2, ZoomFitAuto = 3, ZoomIn, ZoomOut, ZoomRefreshCurrent, ZoomActual };

    enum ClearMode { ClearAllSelection, ClearOnlyDividers };

    enum FinishSigningResult {
        Success,
        Failed,
        Cancelled,
    };

    enum class TextCopyMode {
        AsProvided,
        WithoutLineBreaks,
        JoinLineEndHyphens,
    };

    // inherited from QAbstractScrollArea
    void setupViewport(QWidget *viewport) override;

    // create actions that interact with this widget
    void setupBaseActions(KActionCollection *ac);
    void setupViewerActions(KActionCollection *ac);
    void setupActions(KActionCollection *ac, PageViewAnnotator *sharedAnnotator = nullptr);
    void updateActionState(bool docHasPages, bool docHasFormWidgets);

    // misc methods (from RMB menu/children)
    bool canFitPageWidth() const;
    void fitPageWidth(int page);
    // keep in sync with pageviewutils
    void displayMessage(const QString &message, const QString &details = QString(), PageViewMessage::Icon icon = PageViewMessage::Info, int duration = -1);

    // inherited from DocumentObserver
    void notifySetup(const QList<Okular::Page *> &pages, int setupFlags) override;
    void notifyViewportChanged(bool smoothMove) override;
    void notifyPageChanged(int pageNumber, int changedFlags) override;
    void notifyContentsCleared(int changedFlags) override;
    void notifyZoom(int factor) override;
    bool canUnloadPixmap(int pageNum) const override;
    bool visiblePixmapRect(int pageNumber, Okular::NormalizedRect *rect) const override;
    void notifyCurrentPageChanged(int previous, int current) override;

    // inherited from View
    bool supportsCapability(ViewCapability capability) const override;
    CapabilityFlags capabilityFlags(ViewCapability capability) const override;
    QVariant capability(ViewCapability capability) const override;
    void setCapability(ViewCapability capability, const QVariant &option) override;

    std::vector<std::unique_ptr<Okular::RegularAreaRect>> textSelections(const QPoint start, const QPoint end, int &firstpage);
    std::unique_ptr<Okular::RegularAreaRect> textSelectionForItem(const PageViewItem *item, const QPoint startPoint = QPoint(), const QPoint endPoint = QPoint());
    OKULARPART_EXPORT bool hasTextSelection() const;
    bool addTextMarkupAnnotationForSelection(const QDomElement &annotationElement, const QColor &engineColor);

    void reparseConfig();

    KActionCollection *actionCollection() const;
    QAction *toggleFormsAction() const;
    PageViewAnnotator *annotator() const;
    bool hasPendingSignature() const;
    void processActionForView(const Okular::Action *action) const;

    int contentAreaWidth() const;
    int contentAreaHeight() const;
    QPoint contentAreaPosition() const;
    QPoint contentAreaPoint(const QPoint pos) const;
    QPointF contentAreaPoint(const QPointF pos) const;

    Okular::Annotation *focusedAnnotation() const;
    int focusedAnnotationPageNumber() const;

    bool areSourceLocationsShownGraphically() const;
    void setShowSourceLocationsGraphically(bool show);

    void setLastSourceLocationViewport(const Okular::DocumentViewport &vp);
    void clearLastSourceLocationViewport();

    void updateCursor();

    void highlightSignatureFormWidget(const Okular::FormFieldSignature *form);

    void showNoSigningCertificatesDialog(bool nonDateValidCerts);

    Okular::Document *document() const;
    bool hasIndependentNavigation() const;
    Okular::DocumentViewSession *navigationSession() const;
    void setWorkspaceActiveView(bool activeView);
    void initializeIndependentNavigation(const Okular::DocumentViewport &source, const Okular::DocumentViewport &target);
    OKULARPART_EXPORT void setWorkspaceMainView(bool mainView);
    bool isWorkspaceMainView() const;
    OKULARPART_EXPORT const Okular::DocumentViewport &documentViewport() const;
    OKULARPART_EXPORT bool viewportHistoryAtBegin() const;
    OKULARPART_EXPORT bool viewportHistoryAtEnd() const;
    OKULARPART_EXPORT void goToDocumentViewport(const Okular::DocumentViewport &viewport, bool smoothMove = true, bool updateHistory = true);
    /** Place an explicit target 40pt below the top; page-only jumps keep their alignment. */
    OKULARPART_EXPORT void goToDocumentTarget(const Okular::DocumentViewport &viewport, bool smoothMove = false, bool updateHistory = true);
    OKULARPART_EXPORT void goToPreviousViewport();
    OKULARPART_EXPORT void goToNextViewport();

    void startSigning(Okular::SignatureAnnotation *signatureAnnotation);

public Q_SLOTS:
    void copyTextSelection(PageView::TextCopyMode mode = TextCopyMode::AsProvided) const;
    void selectAll();

    void openAnnotationWindow(Okular::Annotation *annotation, int pageNumber, const QDomElement &creationTool = {});
    void reloadForms();

    void slotSelectPage();

    void slotAction(Okular::Action *action);
    void slotMouseAction(Okular::Action *action, Okular::FormField *form, Okular::Document::MouseEventType fieldMouseEventType);
    void slotFormChanged(int pageNumber);

    void externalKeyPressEvent(QKeyEvent *e);
#if HAVE_NEW_SIGNATURE_API
    PageView::FinishSigningResult finishSigning();
    /** Removes an unfinished signature field and restores a clean history. */
    void cancelSigning();
#endif

Q_SIGNALS:
    void ocrTextEditingChanged();
    void ocrTextLayerChangeRequested(int pageNumber, const QList<Okular::OcrTextWord> &before, const QList<Okular::OcrTextWord> &after);
    void rightClick(const Okular::Page *, const QPoint);
    void mouseBackButtonClick();
    void mouseForwardButtonClick();
    void escPressed();
    void fitWindowToPage(const QSize pageViewPortSize, const QSize pageSize);
    void triggerSearch(const QString &text);
    /**
     * Requests opening of a newly signed file
     * \param filePath path to signed file
     * \param pageNumber page to show (1-indexed)
     */
    void requestOpenNewlySignedFile(const QString &filePath, int pageNumber);
    void signingStarted();
    void signingFinished();
    /** Emitted whenever this view's viewport or navigation history changes. */
    void viewportStateChanged();
    void readingViewModeChanged(bool enabled);
    void displayedPagesChanged();
    /** Emitted when this view requests that advanced PDF editing mode changes for every workspace view. */
    void advancedModeChanged(bool enabled);
    /**
     * Requests opening an internal document destination in an auxiliary frame.
     * The title is derived from the text covered by the source link when
     * possible and otherwise falls back to the destination page number.
     */
    void openInternalLinkInAuxiliaryFrame(const Okular::DocumentViewport &viewport, const QString &title);
    /**
     * Requests editing the PDF-level target of an internal, external or cross-file link.
     * @p currentRemoteFileName is the file a cross-file link names, empty otherwise, and
     * @p currentRemoteDestinationName is the destination it names inside that file when it
     * addresses one by name rather than by page.
     */
    void editPdfLinkRequested(int sourcePageNumber,
                              const QRectF &normalizedLinkRectangle,
                              const QString &currentDestinationName,
                              const Okular::DocumentViewport &currentDestination,
                              const QUrl &currentExternalUrl,
                              const QString &currentRemoteFileName,
                              const QString &currentRemoteDestinationName);
    /** Requests moving a named destination to a point selected in this view. */
    void moveNamedDestinationRequested(const QString &name, int pageNumber, const Okular::NormalizedPoint &position);
    /** Requests creating a named destination at a point selected in this view. */
    void createNamedDestinationRequested(int pageNumber, const Okular::NormalizedPoint &position);
    /** Reports that named-destination placement was cancelled with Esc, right-click, or another tool. */
    void namedDestinationCreationCancelled();
    void createReadingViewRequested(int pageNumber, const QRectF &displayRectangle);
    void changeReadingViewRectangleRequested(int pageNumber, const QString &id, const QRectF &displayRectangle);
    void readingViewCreationCancelled();
    void clickNumberingTargetChanged(PageView::ClickNumberingTarget target);
    void readingViewNumberingRequested(int pageNumber, const QString &viewId);
    void numberedCalloutNumberingRequested(int pageNumber, Okular::Annotation *annotation);
    void readingViewCreationChanged(bool active);
    void readingViewEditingChanged(bool enabled);
    /** Requests creating an internal or external link over a rectangle drawn in this view. */
    void createPdfLinkRequested(int sourcePageNumber, const QRectF &normalizedLinkRectangle);
    /** Requests creating a note page link at a point selected in this view. */
    void createNotePageRequested(int pageNumber, const Okular::NormalizedPoint &position);
    /** Reports that note-page placement was cancelled with Esc, right-click, or another tool. */
    void notePageCreationCancelled();
    /** Reports whether note-page placement is armed, so the toolbar can follow it. */
    void notePageCreationChanged(bool active);
    /** Requests moving or resizing a PDF link annotation in this view. */
    void changePdfLinkRectangleRequested(int sourcePageNumber, const QRectF &oldNormalizedRectangle, const QRectF &newNormalizedRectangle);
    /** Requests per-edge moves of a page box, in PDF points, after a border drag. */
    void changePageBoxRequested(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta);
    /** Requests deleting the selected PDF link annotation. */
    void deletePdfLinkRequested(int sourcePageNumber,
                                const QRectF &normalizedLinkRectangle,
                                const QString &currentDestinationName,
                                const Okular::DocumentViewport &currentDestination,
                                const QUrl &currentExternalUrl,
                                const QString &currentRemoteFileName);

protected:
    bool event(QEvent *event) override;

    void resizeEvent(QResizeEvent *) override;
    bool gestureEvent(QGestureEvent *e);
    bool nativeGestureEvent(QNativeGestureEvent *e);

    // mouse / keyboard events
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void inputMethodEvent(QInputMethodEvent *) override;
    void wheelEvent(QWheelEvent *) override;

    void paintEvent(QPaintEvent *e) override;
    void tabletEvent(QTabletEvent *e) override;
    void continuousZoom(double delta);
    void continuousZoomEnd();
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

    bool viewportEvent(QEvent *e) override;

    void scrollContentsBy(int dx, int dy) override;

private:
    // Geometry bounds of the viewport for annotation windows, excludes scrollbars
    const QRect &viewportBoundsForAnnotationWindows();
    // Notify all annotation windows of the new viewport geometry, so they could reposition themselves
    void notifyAnnotationWindowsAboutViewportBoundsChange();
    // draw background and items on the opened qpainter
    void drawDocumentOnPainter(const QRect contentsRect, QPainter *p, bool visibleOnly = false);
    void drawLinkHighlights(const QRect &contentsRect, QPainter *p);
    // Resize handles for Page Editing mode: drawn for the page under the pointer,
    // or for the page being resized while a drag runs. Unlike the link handles this
    // is independent of the cross-reference overlays.
    void drawPageSizeHandles(const QRect &contentsRect, QPainter *p);
    // Follows the pointer for those handles. Called from the mouse events, so the
    // hover state and the cursor never depend on asking where the cursor is.
    void updatePageSizeHover(const QPointF &contentPoint);
    // Applies the cursor for the handle the pointer is on, on the viewport itself.
    void updatePageSizeCursor();
    void drawNamedDestinations(const QRect &contentsRect, QPainter *p);
    void drawInternalLinkCreation(const QRect &contentsRect, QPainter *p);
    void loadNamedDestinations();
    void drawReadingViews(const QRect &contentsRect, QPainter *p);
    void ensureReadingViewsLoaded(int pageNumber) const;
    bool readingViewMousePress(QMouseEvent *event);
    bool readingViewMouseMove(QMouseEvent *event);
    bool readingViewMouseRelease(QMouseEvent *event);
    // update item width and height using current zoom parameters
    void updateItemSize(PageViewItem *item, int colWidth, int rowHeight);
    // return the widget placed on a certain point or 0 if clicking on empty space
    PageViewItem *pickItemOnPoint(int x, int y);
    // start / modify / clear selection rectangle
    void selectionStart(const QPoint pos, const QColor &color, bool aboveAll = false);
    void selectionClear(const ClearMode mode = ClearAllSelection);
    QMimeData *getTableContents() const;
    void drawTableDividers(QPainter *screenPainter);
    void guessTableDividers();
    // update either text or rectangle selection
    void updateSelection(const QPoint pos);
    // compute the zoom factor value for FitWidth and FitPage mode
    double zoomFactorFitMode(ZoomMode mode);
    // update internal zoom values and end in a slotRelayoutPages();
    void updateZoom(ZoomMode newZoomMode);
    // update the text on the label using global zoom value or current page's one
    void updateZoomText();
    // update the text enabled status of the zoom actions
    void updateZoomActionsEnabledStatus();
    // update view mode (single, facing...)
    void updateViewMode(const int nr);
    void textSelectionClear();
    // updates cursor
    void updateCursor(const QPoint p);
    void syncOverlayToolActions();
    void startOcrWordEditor(int word, const QRectF &newWordRectangle = QRectF());
    void requestInternalLinkInAuxiliaryFrame(const Okular::ObjectRect *rect, const QPoint &contentPos);
    void setDocumentViewport(const Okular::DocumentViewport &viewport, Okular::DocumentObserver *excludeObserver = nullptr, bool smoothMove = false, bool updateHistory = true);
    void setDocumentViewportPage(int page, Okular::DocumentObserver *excludeObserver = nullptr, bool smoothMove = false);

    void moveMagnifier(const QPoint p);
    void updateMagnifier(const QPoint p);

    int viewColumns() const;

    void center(int cx, int cy, bool smoothMove = false);
    void scrollTo(int x, int y, bool smoothMove = false);

    void toggleFormWidgets(bool on);

    void resizeContentArea(const QSize newSize);
    void updatePageStep();

    void addSearchWithinDocumentAction(QMenu *menu, const QString &searchText);
    void addWebShortcutsMenu(QMenu *menu, const QString &text);
    QMenu *createProcessLinkMenu(PageViewItem *item, const QPoint eventPos);
    bool addAnnotationActionsForPoint(AnnotationPopup &annotPopup, PageViewItem *pageItem, const QPoint eventPos, QMenu **menu);
    // used when selecting stuff, makes the view scroll as necessary to keep the mouse inside the view
    void scrollPosIntoView(const QPoint pos);
    QPoint viewportToContentArea(const Okular::DocumentViewport &vp) const;
    int navigationTopInset() const;
    int itemIndexForViewport(const Okular::DocumentViewport &vp) const;
    PageViewItem *sourceItem(int sourcePage) const;
    void rebuildDisplayedItems();
    void rememberDisplayedViewport();
    friend class ReadingPixmapObserver;
    void requestReadingPixmaps(int newValue);
    void scheduleReadingRenderReconcile();
    void reconcileReadingRenderSlots();
    void restoreReadingHistory(int direction);
    void setReadingTextSelection(const QPoint *start = nullptr, const QPoint *end = nullptr);

    // called from slots to turn off trim modes mutually exclusive to id
    void updateTrimMode(int except_id);

    // handle link clicked
    bool mouseReleaseOverLink(const Okular::ObjectRect *rect) const;

    void createAnnotationsVideoWidgets(PageViewItem *item, const QList<Okular::Annotation *> &annotations);

    // Update speed of animated smooth scroll transitions
    void updateSmoothScrollAnimationSpeed();

    /*
     * returns the continuous mode value of the current document, by either:
     * - if the continuous mode action is initialized, then we return its associated value
     * - if not, then we will fallback to the default settings
     */
    bool getContinuousMode() const;

    // Zoom around the point given as zoomCenter
    // zoomCenter is given in viewport coordinates
    // newZoom is the intended new zoom level.  A value of 0.0 means: Don't change the current zoom level.
    // The zoomMode is set to newZoomMode.
    void zoomWithFixedCenter(ZoomMode newZoomMode, QPointF zoomCenter, float newZoom = 0.0);

    // don't want to expose classes in here
    class PageViewPrivate *d;

private Q_SLOTS:
    // used to decouple the notifyViewportChanged calle
    void slotRealNotifyViewportChanged(bool smoothMove);
    // activated either directly or via queued connection on notifySetup
    void slotRelayoutPages();
    // activated by the resize event delay timer
    void delayedResizeEvent();
    // activated either directly or via the contentsMoving(int,int) signal
    void slotRequestVisiblePixmaps(int newValue = -1);
    // activated by the autoscroll timer (Shift+Up/Down keys)
    void slotAutoScroll();
    // activated by the dragScroll timer
    void slotDragScroll();
    // show the welcome message
    void slotShowWelcome();
    // activated by left click timer
    void slotShowSizeAllCursor();

    void slotHandleWebShortcutAction();
    void slotConfigureWebShortcuts();

    // connected to local actions (toolbar, menu, ..)
    void slotZoom();
    void slotZoomIn();
    void slotZoomOut();
    void slotZoomActual();
    void slotFitToWidthToggled(bool);
    void slotFitToPageToggled(bool);
    void slotAutoFitToggled(bool);
    void slotViewMode(QAction *action);
    void slotContinuousToggled();
    void slotReadingDirectionToggled(bool leftToRight);
    void slotUpdateReadingDirectionAction();
    void slotSetMouseNormal();
    void slotSetMouseZoom();
    void slotSetMouseMagnifier();
    void slotSetMouseSelect();
    void slotSetMouseTextSelect();
    void slotSetMouseTableSelect();
    void slotSignature();
    void slotAutoScrollUp();
    void slotAutoScrollDown();
    void slotScrollUp(int nSteps = 0);
    void slotScrollDown(int nSteps = 0);
    void slotRotateClockwise();
    void slotRotateCounterClockwise();
    void slotRotateOriginal();
    void slotTrimMarginsToggled(bool);
    void slotTrimToSelectionToggled(bool);
    void slotToggleForms();
    void slotRefreshPage();
#if HAVE_SPEECH
    void slotSpeakDocument();
    void slotSpeakFromCurrentPage();
    void slotSpeakCurrentPage();
    void slotStopSpeaks();
    void slotPauseResumeSpeech();
#endif
    void slotAnnotationWindowDestroyed(QObject *window);
    void slotProcessMovieAction(const Okular::MovieAction *action);
    void slotProcessRenditionAction(const Okular::RenditionAction *action);
    void slotFitWindowToPage();
};

#endif
