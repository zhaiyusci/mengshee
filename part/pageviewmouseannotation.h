#include "rectangleinteraction.h"
/*
    SPDX-FileCopyrightText: 2017 Tobias Deiminger <haxtibal@t-online.de>
    SPDX-FileCopyrightText: 2004-2005 Enrico Ros <eros.kde@email.it>
    SPDX-FileCopyrightText: 2004-2006 Albert Astals Cid <aacid@kde.org>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    With portions of code from kpdf/kpdf_pagewidget.cc by:
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2003 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2003 Dirk Mueller <mueller@kde.org>
    SPDX-FileCopyrightText: 2004 James Ots <kde@jamesots.com>
    SPDX-FileCopyrightText: 2011 Jiri Baum - NICTA <jiri@baum.com.au>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef _OKULAR_PAGEVIEWMOUSEANNOTATION_H_
#define _OKULAR_PAGEVIEWMOUSEANNOTATION_H_

#include <QObject>
#include <QString>

#include "core/annotations.h"
#include "latexrenderer.h"
#include "pageviewutils.h"

class QHelpEvent;
class QPainter;
class QPoint;
class PageView;
class PageViewItem;
class AnnotationDescription;

namespace Okular
{
class Document;
}

/* This class shall help to keep data for one annotation consistent. */
class AnnotationDescription
{
public:
    AnnotationDescription()
        : annotation(nullptr)
        , pageViewItem(nullptr)
        , pageNumber(-1)
    {
    }
    AnnotationDescription(PageViewItem *newPageViewItem, const QPoint eventPos);
    bool isValid() const;
    bool isContainedInPage(const Okular::Document *document, int pageNumber) const;
    void invalidate();
    bool operator==(const AnnotationDescription &rhs) const
    {
        return annotation == rhs.annotation && pageViewItem == rhs.pageViewItem;
    }
    Okular::Annotation *annotation;
    PageViewItem *pageViewItem;
    int pageNumber;
};

/**
 * @short Handle UI for annotation interactions, like moving, resizing and triggering actions.
 *
 * An object of this class tracks which annotation is currently under the mouse cursor.
 * Some annotation types can be focused in order to move or resize them.
 * State is determined from mouse and keyboard events, which are forwarded from the parent PageView object.
 * Move and resize actions are dispatched to the Document object.
 */
class MouseAnnotation : public QObject
{
    Q_OBJECT

public:
    MouseAnnotation(PageView *parent, Okular::Document *document);
    ~MouseAnnotation() override;

    /* Process a mouse press event. eventPos: Mouse position in content area coordinates.
     * Returns whether the annotation interaction claimed the press. */
    bool routeMousePressEvent(PageViewItem *pageViewItem, const QPoint eventPos, bool cycle);

    /* Process a mouse release event. */
    void routeMouseReleaseEvent();

    /* Process a mouse move event. eventPos: Mouse position in content area coordinates. */
    void routeMouseMoveEvent(PageViewItem *pageViewItem, const QPoint eventPos, bool leftButtonPressed);

    /* Process a key event. */
    void routeKeyPressEvent(const QKeyEvent *e);

    /* Process a tooltip event. eventPos: Mouse position in content area coordinates. */
    void routeTooltipEvent(const QHelpEvent *helpEvent);

    /* Process a paint event. */
    void routePaint(QPainter *painter, const QRect paintRect);

    /* Cancel the current selection or action, if any. */
    void cancel();

    /* Reset to initial state. Cancel current action and relinquish references to PageViewItem widgets. */
    void reset();

    void focusAnnotation(PageViewItem *pageViewItem, Okular::Annotation *annotation);

    Okular::Annotation *annotation() const;
    int pageNumber() const;

    /* Return true, if MouseAnnotation demands control for a mouse click on the current cursor position. */
    bool isMouseOver() const;

    bool isActive() const;

    bool isFocused() const;

    bool isMoved() const;

    bool isResized() const;

    bool isModified() const;

    Qt::CursorShape cursor() const;

    /* Forward DocumentObserver::notifyPageChanged to this method. */
    void notifyAnnotationChanged(int pageNumber);

    /* Forward DocumentObserver::notifySetup to this method. */
    void updateAnnotationPointers();

    enum MouseAnnotationState { StateInactive, StateFocused, StateMoving, StateResizing };

    enum ResizeHandleFlag {
        RH_None = int(RectangleInteraction::Handle::None),
        RH_Top = int(RectangleInteraction::Handle::Top),
        RH_Right = int(RectangleInteraction::Handle::Right),
        RH_Bottom = int(RectangleInteraction::Handle::Bottom),
        RH_Left = int(RectangleInteraction::Handle::Left),
        RH_TopLeft = RH_Top | RH_Left,
        RH_BottomLeft = RH_Bottom | RH_Left,
        RH_TopRight = RH_Top | RH_Right,
        RH_BottomRight = RH_Bottom | RH_Right,
        RH_Content = int(RectangleInteraction::Handle::Move),
        RH_CalloutTip = 32,
        RH_CalloutKnee = 64,
        RH_CalloutAnchor = 128,
        RH_LinePoint = 256,
        RH_CalloutHandles = RH_CalloutTip | RH_CalloutKnee | RH_CalloutAnchor,
        RH_AllHandles = RH_Top | RH_Right | RH_Bottom | RH_Left
    };
    Q_DECLARE_FLAGS(ResizeHandle, ResizeHandleFlag)

private:
    void setState(MouseAnnotationState state, const AnnotationDescription &ad);
    QRect getFullBoundingRect(const AnnotationDescription &ad) const;
    void performCommand(const QPoint newPos);
    void finishCommand();
    void rollbackCommand();
    bool updateLatexNoteAfterResizeAsync(const AnnotationDescription &ad, const Okular::NormalizedRect &resizedRect, ResizeHandle handle, Okular::Rotation rotation);
    void updateViewport(const AnnotationDescription &ad) const;
    QRect controlGeometryForInteraction(const AnnotationDescription &ad) const;
    ResizeHandle getHandleAt(const QPoint eventPos, const AnnotationDescription &ad) const;
    QRect getHandleRect(ResizeHandle handle, const AnnotationDescription &ad) const;
    QRect getLinePointHandleRect(int pointIndex, const AnnotationDescription &ad) const;
    QRect getLinePointsRect(const AnnotationDescription &ad) const;
    QRect getCalloutLineRect(const AnnotationDescription &ad) const;
    QRect getLatexWarningMarkerRect(const AnnotationDescription &ad) const;
    QRect viewportRectForPageRect(const QRect &rect, const AnnotationDescription &ad) const;
    bool hasLatexRenderWarning(const AnnotationDescription &ad) const;
    void refreshLatexRenderWarning(const AnnotationDescription &ad);
    void setLatexRenderWarning(const AnnotationDescription &ad, const GuiUtils::LatexRenderWarning &warning);
    void clearLatexRenderWarning();
    void rememberOriginalCalloutGeometry(const AnnotationDescription &ad);
    void restoreOriginalCalloutGeometry(const AnnotationDescription &ad);
    void rememberOriginalLineGeometry(const AnnotationDescription &ad);
    void restoreOriginalLineGeometry(const AnnotationDescription &ad);
    static void handleToAdjust(const QPointF dIn, QPointF &dOut1, QPointF &dOut2, MouseAnnotation::ResizeHandle handle, Okular::Rotation rotation);
    static QPointF rotateInRect(const QPointF rotated, Okular::Rotation rotation);
    static ResizeHandle rotateHandle(ResizeHandle handle, Okular::Rotation rotation);
    void processAction(const AnnotationDescription &ad);

    /* We often have to delegate to the document model and our parent widget. */
    Okular::Document *m_document;
    PageView *m_pageView;

    /* Remember which annotation is currently focused/modified. */
    MouseAnnotationState m_state;
    MouseAnnotation::ResizeHandle m_handle;
    AnnotationDescription m_focusedAnnotation;
    Okular::NormalizedRect m_originalBoundingRect;
    bool m_hasOriginalBoundingRect;
    Okular::NormalizedRect m_previewBoundingRect;
    bool m_hasPreviewBoundingRect;
    Okular::NormalizedPoint m_originalCalloutPoints[3];
    QPointF m_calloutDragDelta;
    Okular::NormalizedRect m_originalCalloutBoundingRect;
    bool m_hasOriginalCalloutGeometry;
    QList<Okular::NormalizedPoint> m_originalLinePoints;
    Okular::NormalizedRect m_originalLineBoundingRect;
    bool m_hasOriginalLineGeometry;
    mutable int m_linePointHandleIndex;
    Okular::NormalizedRect m_latexResizeLayoutRect;
    bool m_hasLatexResizeLayoutRect;

    /* Mouse tracking, always kept up to date with the latest mouse position and annotation under mouse cursor. */
    AnnotationDescription m_mouseOverAnnotation;
    QPoint m_mousePosition; // in page view item coordinates
    Okular::Annotation *m_latexRenderWarningAnnotation;
    GuiUtils::LatexRenderWarning m_latexRenderWarning;
    quint64 m_latexResizeRequestId;
    QString m_pendingLatexResizeAnnotationUniqueName;
    Okular::NormalizedRect m_pendingLatexResizePreviewRect;
    bool m_hasPendingLatexResizePreview;

};

#endif
