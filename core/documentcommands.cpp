/*
    SPDX-FileCopyrightText: 2013 Jon Mease <jon.mease@gmail.com>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "documentcommands_p.h"

#include "annotations.h"
#include "debug_p.h"
#include "document_p.h"
#include "form.h"
#include "generator.h"
#include "numberedcalloutnumberinginterface.h"
#include "page.h"
#include "page_p.h"
#include "utils_p.h"

#include <KLocalizedString>

namespace Okular
{
NumberedCalloutNumberingCommand::NumberedCalloutNumberingCommand(DocumentPrivate *document, const QString &before, const QString &after)
    : m_document(document), m_before(before), m_after(after)
{
    setText(i18n("Change Numbered Callout Format"));
}

void NumberedCalloutNumberingCommand::apply(const QString &json)
{
    auto *editor = dynamic_cast<NumberedCalloutNumberingInterface *>(m_document->m_generator);
    QString error;
    if (!editor || !editor->setNumberedCalloutNumberingJson(json, &error)) {
        Q_EMIT m_document->m_parent->error(i18n("Could not restore Numbered Callout format. %1", error), 5000);
    }
}

void NumberedCalloutNumberingCommand::undo()
{
    apply(m_before);
}

void NumberedCalloutNumberingCommand::redo()
{
    if (m_firstRedo) {
        m_firstRedo = false;
    } else {
        apply(m_after);
    }
}

void moveViewportIfBoundingRectNotFullyVisible(Okular::NormalizedRect boundingRect, DocumentPrivate *docPriv, int pageNumber)
{
    if (!docPriv || !docPriv->m_parent) {
        return;
    }

    const Page *page = docPriv->m_parent->page(pageNumber);
    if (!page) {
        return;
    }

    const Rotation pageRotation = page->rotation();
    const QTransform rotationMatrix = Okular::buildRotationMatrix(pageRotation);
    boundingRect.transform(rotationMatrix);
    if (!docPriv->isNormalizedRectangleFullyVisible(boundingRect, pageNumber)) {
        DocumentViewport searchViewport(pageNumber);
        searchViewport.rePos.enabled = true;
        searchViewport.rePos.normalizedX = (boundingRect.left + boundingRect.right) / 2.0;
        searchViewport.rePos.normalizedY = (boundingRect.top + boundingRect.bottom) / 2.0;
        docPriv->m_parent->setViewport(searchViewport, nullptr, true);
    }
}

Okular::NormalizedRect buildBoundingRectangleForButtons(const QList<Okular::FormFieldButton *> &formButtons)
{
    // Initialize coordinates of the bounding rect
    double left = 1.0;
    double top = 1.0;
    double right = 0.0;
    double bottom = 0.0;

    for (const FormFieldButton *formButton : formButtons) {
        left = qMin<double>(left, formButton->rect().left);
        top = qMin<double>(top, formButton->rect().top);
        right = qMax<double>(right, formButton->rect().right);
        bottom = qMax<double>(bottom, formButton->rect().bottom);
    }
    Okular::NormalizedRect boundingRect(left, top, right, bottom);
    return boundingRect;
}

Annotation *findAnnotationByUniqueName(const QList<Page *> &pages, const QString &uniqueName, int *pageNumber)
{
    if (uniqueName.isEmpty()) {
        return nullptr;
    }

    // PDF names only need to be unique on a page. Prefer the known page
    // after a save, then look elsewhere if page editing moved the annotation.
    if (pageNumber) {
        if (const Page *page = pages.value(*pageNumber)) {
            if (Annotation *annotation = page->annotation(uniqueName)) {
                return annotation;
            }
        }
    }
    for (int i = 0; i < pages.size(); ++i) {
        if (Annotation *annotation = pages[i]->annotation(uniqueName)) {
            if (pageNumber) {
                *pageNumber = i;
            }
            return annotation;
        }
    }

    return nullptr;
}

void rebindAnnotationByUniqueName(const QList<Page *> &pages, const QString &uniqueName, Annotation *&annotation, int &pageNumber)
{
    int foundPageNumber = pageNumber;
    Annotation *foundAnnotation = findAnnotationByUniqueName(pages, uniqueName, &foundPageNumber);
    annotation = foundAnnotation;
    pageNumber = foundAnnotation ? foundPageNumber : -1;
}

bool hasLiveAnnotationTarget(const Annotation *annotation, int pageNumber)
{
    return annotation && pageNumber >= 0;
}

bool hasLiveFormTarget(const FormField *form, int pageNumber)
{
    return form && pageNumber >= 0;
}

FormField *findFormByIdentity(const QList<Page *> &pages, int type, int id, const QString &name, const QString &fullyQualifiedName, const NormalizedRect &rect, int *pageNumber)
{
    FormField *typeRectFallback = nullptr;
    int typeRectFallbackPage = -1;

    for (int i = 0; i < pages.size(); ++i) {
        const QList<FormField *> forms = pages[i]->formFields();
        for (FormField *form : forms) {
            if (static_cast<int>(form->type()) != type) {
                continue;
            }

            if (!fullyQualifiedName.isEmpty() && form->fullyQualifiedName() == fullyQualifiedName) {
                if (pageNumber) {
                    *pageNumber = i;
                }
                return form;
            }

            if (!name.isEmpty() && form->name() == name && form->id() == id) {
                if (pageNumber) {
                    *pageNumber = i;
                }
                return form;
            }

            if (form->id() == id && form->rect() == rect) {
                if (pageNumber) {
                    *pageNumber = i;
                }
                return form;
            }

            if (!typeRectFallback && form->rect() == rect) {
                typeRectFallback = form;
                typeRectFallbackPage = i;
            }
        }
    }

    if (typeRectFallback && pageNumber) {
        *pageNumber = typeRectFallbackPage;
    }
    return typeRectFallback;
}

static int newAnnotationIndex(const Page *page, const Annotation *annotation)
{
    // Keep highlights behind the other text marks, including older highlights.
    const auto *markup = dynamic_cast<const HighlightAnnotation *>(annotation);
    if (markup && markup->highlightType() == HighlightAnnotation::Highlight) {
        return 0;
    }

    enum class Layer { TextMarkup, Drawing, Note };
    const auto layer = [](const Annotation *item) {
        if (item->subType() == Annotation::AHighlight || item->subType() == Annotation::ACaret) {
            return Layer::TextMarkup;
        }
        // Image notes and LaTeX notes use PDF stamps. Ordinary stamp
        // symbols still belong with the other drawings.
        const auto *stamp = dynamic_cast<const StampAnnotation *>(item);
        if (item->subType() == Annotation::AText || (stamp && (stamp->isOkularLatex() || stamp->stampIconName() == QLatin1String("Image")))) {
            return Layer::Note;
        }
        return Layer::Drawing;
    };

    // Insert before the first higher layer. Never sort existing annotations:
    // their order may come from the PDF or an explicit user action.
    const auto target = layer(annotation);
    if (page && target != Layer::Note) {
        const auto existing = page->annotations();
        for (int i = 0; i < existing.size(); ++i) {
            if (layer(existing.at(i)) > target) {
                return i;
            }
        }
    }
    return -1;
}

AddAnnotationCommand::AddAnnotationCommand(Okular::DocumentPrivate *docPriv, Okular::Annotation *annotation, int pageNumber)
    : m_docPriv(docPriv)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
    , m_done(false)
{
    setText(i18nc("Add an annotation to the page", "add annotation"));
}

AddAnnotationCommand::~AddAnnotationCommand()
{
    if (!m_done) {
        delete m_annotation;
    }
}

void AddAnnotationCommand::undo()
{
    if (!m_annotation) {
        // A save while deleted cannot bind this command until the intervening
        // remove command has put the annotation back on its page.
        rebindAnnotationByUniqueName(m_docPriv->m_pagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);
    }
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    const Page *page = m_docPriv->m_pagesVector.value(m_pageNumber);
    m_index = page ? page->annotations().indexOf(m_annotation) : -1;
    m_docPriv->performRemovePageAnnotation(m_pageNumber, m_annotation);
    m_done = false;
}

void AddAnnotationCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    const int index = m_index >= 0 ? m_index : newAnnotationIndex(m_docPriv->m_pagesVector.value(m_pageNumber), m_annotation);
    m_docPriv->performAddPageAnnotation(m_pageNumber, m_annotation, index);
    // A newly inserted annotation receives its stable name during insertion.
    // Retain it before a save replaces the backend objects used by undo.
    m_annotationUniqueName = m_annotation->uniqueName();
    m_done = true;
}

bool AddAnnotationCommand::refreshInternalPageReferences(const QList<Okular::Page *> &newPagesVector)
{
    if (m_done) {
        rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);
    }

    return true;
}

RemoveAnnotationCommand::RemoveAnnotationCommand(Okular::DocumentPrivate *doc, Okular::Annotation *annotation, int pageNumber)
    : m_docPriv(doc)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
    , m_done(false)
{
    setText(i18nc("Remove an annotation from the page", "remove annotation"));
}

RemoveAnnotationCommand::~RemoveAnnotationCommand()
{
    if (m_done) {
        delete m_annotation;
    }
}

void RemoveAnnotationCommand::undo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_docPriv->performAddPageAnnotation(m_pageNumber, m_annotation, m_index);
    m_done = false;
}

void RemoveAnnotationCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    // A batch removal undoes its children in reverse. Save each position in
    // the page as it exists immediately before this particular removal.
    const Page *page = m_docPriv->m_pagesVector.value(m_pageNumber);
    m_index = page ? page->annotations().indexOf(m_annotation) : -1;
    if (m_index < 0 || !m_docPriv->m_parent->canRemovePageAnnotation(m_annotation)) {
        setObsolete(true);
        return;
    }
    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_docPriv->performRemovePageAnnotation(m_pageNumber, m_annotation);
    m_done = true;
}

bool RemoveAnnotationCommand::refreshInternalPageReferences(const QList<Okular::Page *> &newPagesVector)
{
    if (!m_done) {
        rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);
    }

    return true;
}

ReorderAnnotationCommand::ReorderAnnotationCommand(DocumentPrivate *document, Annotation *annotation, int page, int from, int to)
    : m_document(document)
    , m_uniqueName(annotation->uniqueName())
    , m_page(page)
    , m_from(from)
    , m_to(to)
{
    setText(i18nc("Undo an annotation stacking change", "reorder annotation"));
}

void ReorderAnnotationCommand::apply(int index)
{
    // A save may replace the backend objects while the annotation is deleted.
    // Resolve it when we actually undo, after the deletion has been undone.
    const Page *page = m_document->m_pagesVector.value(m_page);
    Annotation *annotation = page ? page->annotation(m_uniqueName) : nullptr;
    if (annotation) {
        moveViewportIfBoundingRectNotFullyVisible(annotation->boundingRectangle(), m_document, m_page);
        m_document->performReorderPageAnnotation(m_page, annotation, index);
    }
}

void ReorderAnnotationCommand::undo()
{
    apply(m_from);
}

void ReorderAnnotationCommand::redo()
{
    // Only put successful native edits on the undo stack.
    if (m_firstRedo) {
        m_firstRedo = false;
    } else {
        apply(m_to);
    }
}

bool ReorderAnnotationCommand::refreshInternalPageReferences(const QList<Page *> &pages)
{
    findAnnotationByUniqueName(pages, m_uniqueName, &m_page);
    return true;
}

ModifyAnnotationPropertiesCommand::ModifyAnnotationPropertiesCommand(DocumentPrivate *docPriv, Annotation *annotation, int pageNumber, const QDomNode &oldProperties, const QDomNode &newProperties, bool mergeWithPrevious)
    : m_docPriv(docPriv)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
    , m_prevProperties(oldProperties)
    , m_newProperties(newProperties)
    , m_mergeWithPrevious(mergeWithPrevious)
{
    setText(i18nc("Modify an annotation's internal properties (Color, line-width, etc.)", "modify annotation properties"));
}

void ModifyAnnotationPropertiesCommand::undo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_annotation->setAnnotationProperties(m_prevProperties);
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, true);
}

void ModifyAnnotationPropertiesCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_annotation->setAnnotationProperties(m_newProperties);
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, true);
}

int ModifyAnnotationPropertiesCommand::id() const
{
    return 6;
}

bool ModifyAnnotationPropertiesCommand::mergeWith(const QUndoCommand *command)
{
    const auto *next = static_cast<const ModifyAnnotationPropertiesCommand *>(command);
    if (!next->m_mergeWithPrevious || !m_annotation || next->m_annotation != m_annotation || next->m_docPriv != m_docPriv || next->m_pageNumber != m_pageNumber)
        return false;
    m_newProperties = next->m_newProperties;
    return true;
}

bool ModifyAnnotationPropertiesCommand::refreshInternalPageReferences(const QList<Okular::Page *> &newPagesVector)
{
    rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);

    return true;
}

TranslateAnnotationCommand::TranslateAnnotationCommand(DocumentPrivate *docPriv, Annotation *annotation, int pageNumber, const Okular::NormalizedPoint &delta, bool completeDrag)
    : m_docPriv(docPriv)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
    , m_delta(delta)
    , m_completeDrag(completeDrag)
{
    setText(i18nc("Translate an annotation's position on the page", "translate annotation"));
}

void TranslateAnnotationCommand::undo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(translateBoundingRectangle(minusDelta()), m_docPriv, m_pageNumber);
    m_annotation->translate(minusDelta());
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, false);
}

void TranslateAnnotationCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(translateBoundingRectangle(m_delta), m_docPriv, m_pageNumber);
    m_annotation->translate(m_delta);
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, false);
}

int TranslateAnnotationCommand::id() const
{
    return 1;
}

bool TranslateAnnotationCommand::mergeWith(const QUndoCommand *uc)
{
    const auto *tuc = static_cast<const TranslateAnnotationCommand *>(uc);

    if (!m_annotation || tuc->m_annotation != m_annotation) {
        return false;
    }

    if (m_completeDrag) {
        return false;
    }
    m_delta = Okular::NormalizedPoint(tuc->m_delta.x + m_delta.x, tuc->m_delta.y + m_delta.y);
    m_completeDrag = tuc->m_completeDrag;
    return true;
}

Okular::NormalizedPoint TranslateAnnotationCommand::minusDelta()
{
    return Okular::NormalizedPoint(-m_delta.x, -m_delta.y);
}

Okular::NormalizedRect TranslateAnnotationCommand::translateBoundingRectangle(const Okular::NormalizedPoint &delta)
{
    Okular::NormalizedRect annotBoundingRect = m_annotation->boundingRectangle();
    annotBoundingRect.left = annotBoundingRect.left + delta.x;
    annotBoundingRect.right = annotBoundingRect.right + delta.x;
    annotBoundingRect.top = annotBoundingRect.top + delta.y;
    annotBoundingRect.bottom = annotBoundingRect.bottom + delta.y;

    return annotBoundingRect;
}

bool TranslateAnnotationCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);

    return true;
}

AdjustAnnotationCommand::AdjustAnnotationCommand(Okular::DocumentPrivate *docPriv, Okular::Annotation *annotation, int pageNumber, const Okular::NormalizedPoint &delta1, const Okular::NormalizedPoint &delta2, bool completeDrag)
    : m_docPriv(docPriv)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
    , m_delta1(delta1)
    , m_delta2(delta2)
    , m_completeDrag(completeDrag)
{
    setText(i18nc("Change an annotation's size", "adjust annotation"));
}

void AdjustAnnotationCommand::undo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    const NormalizedPoint minusDelta1 = Okular::NormalizedPoint(-m_delta1.x, -m_delta1.y);
    const NormalizedPoint minusDelta2 = Okular::NormalizedPoint(-m_delta2.x, -m_delta2.y);
    moveViewportIfBoundingRectNotFullyVisible(adjustBoundingRectangle(minusDelta1, minusDelta2), m_docPriv, m_pageNumber);
    m_annotation->adjust(minusDelta1, minusDelta2);
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, true);
}

void AdjustAnnotationCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(adjustBoundingRectangle(m_delta1, m_delta2), m_docPriv, m_pageNumber);
    m_annotation->adjust(m_delta1, m_delta2);
    m_docPriv->performModifyPageAnnotation(m_pageNumber, m_annotation, true);
}

int AdjustAnnotationCommand::id() const
{
    return 5;
}

bool AdjustAnnotationCommand::mergeWith(const QUndoCommand *uc)
{
    const auto *tuc = static_cast<const AdjustAnnotationCommand *>(uc);

    if (!m_annotation || tuc->m_annotation != m_annotation) {
        return false;
    }

    if (m_completeDrag) {
        return false;
    }
    m_delta1 = Okular::NormalizedPoint(tuc->m_delta1.x + m_delta1.x, tuc->m_delta1.y + m_delta1.y);
    m_delta2 = Okular::NormalizedPoint(tuc->m_delta2.x + m_delta2.x, tuc->m_delta2.y + m_delta2.y);
    m_completeDrag = tuc->m_completeDrag;
    return true;
}

Okular::NormalizedRect AdjustAnnotationCommand::adjustBoundingRectangle(const Okular::NormalizedPoint &delta1, const Okular::NormalizedPoint &delta2)
{
    Okular::NormalizedRect annotBoundingRect = m_annotation->boundingRectangle();
    annotBoundingRect.left = annotBoundingRect.left + delta1.x;
    annotBoundingRect.right = annotBoundingRect.right + delta2.x;
    annotBoundingRect.top = annotBoundingRect.top + delta1.y;
    annotBoundingRect.bottom = annotBoundingRect.bottom + delta2.y;

    return annotBoundingRect;
}

bool AdjustAnnotationCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);

    return true;
}

EditTextCommand::EditTextCommand(const QString &newContents, int newCursorPos, const QString &prevContents, int prevCursorPos, int prevAnchorPos)
    : m_newContents(newContents)
    , m_newCursorPos(newCursorPos)
    , m_prevContents(prevContents)
    , m_prevCursorPos(prevCursorPos)
    , m_prevAnchorPos(prevAnchorPos)
{
    setText(i18nc("Generic text edit command", "edit text"));

    //// Determine edit type
    // If There was a selection then edit was not a simple single character backspace, delete, or insert
    if (m_prevCursorPos != m_prevAnchorPos) {
        qCDebug(OkularCoreDebug) << "OtherEdit, selection";
        m_editType = OtherEdit;
    } else if (newContentsRightOfCursor() == oldContentsRightOfCursor() && newContentsLeftOfCursor() == oldContentsLeftOfCursor().left(oldContentsLeftOfCursor().length() - 1) &&
               QStringView {oldContentsLeftOfCursor()}.right(1) != QLatin1Char('\n')) {
        qCDebug(OkularCoreDebug) << "CharBackspace";
        m_editType = CharBackspace;
    } else if (newContentsLeftOfCursor() == oldContentsLeftOfCursor() && newContentsRightOfCursor() == oldContentsRightOfCursor().right(oldContentsRightOfCursor().length() - 1) &&
               QStringView {oldContentsRightOfCursor()}.left(1) != QLatin1Char('\n')) {
        qCDebug(OkularCoreDebug) << "CharDelete";
        m_editType = CharDelete;
    } else if (newContentsRightOfCursor() == oldContentsRightOfCursor() && newContentsLeftOfCursor().left(newContentsLeftOfCursor().length() - 1) == oldContentsLeftOfCursor() &&
               QStringView {newContentsLeftOfCursor()}.right(1) != QLatin1Char('\n')) {
        qCDebug(OkularCoreDebug) << "CharInsert";
        m_editType = CharInsert;
    } else {
        qCDebug(OkularCoreDebug) << "OtherEdit";
        m_editType = OtherEdit;
    }
}

bool EditTextCommand::mergeWith(const QUndoCommand *uc)
{
    EditTextCommand *euc = (EditTextCommand *)uc;

    // Only attempt merge of euc into this if our new state matches euc's old state and
    // the editTypes match and are not type OtherEdit
    if (m_newContents == euc->m_prevContents && m_newCursorPos == euc->m_prevCursorPos && m_editType == euc->m_editType && m_editType != OtherEdit) {
        m_newContents = euc->m_newContents;
        m_newCursorPos = euc->m_newCursorPos;
        return true;
    }
    return false;
}

QString EditTextCommand::oldContentsLeftOfCursor()
{
    return m_prevContents.left(m_prevCursorPos);
}

QString EditTextCommand::oldContentsRightOfCursor()
{
    return m_prevContents.right(m_prevContents.length() - m_prevCursorPos);
}

QString EditTextCommand::newContentsLeftOfCursor()
{
    return m_newContents.left(m_newCursorPos);
}

QString EditTextCommand::newContentsRightOfCursor()
{
    return m_newContents.right(m_newContents.length() - m_newCursorPos);
}

EditAnnotationContentsCommand::EditAnnotationContentsCommand(DocumentPrivate *docPriv, Annotation *annotation, int pageNumber, const QString &newContents, int newCursorPos, const QString &prevContents, int prevCursorPos, int prevAnchorPos)
    : EditTextCommand(newContents, newCursorPos, prevContents, prevCursorPos, prevAnchorPos)
    , m_docPriv(docPriv)
    , m_annotation(annotation)
    , m_annotationUniqueName(annotation ? annotation->uniqueName() : QString())
    , m_pageNumber(pageNumber)
{
    setText(i18nc("Edit an annotation's text contents", "edit annotation contents"));
}

void EditAnnotationContentsCommand::undo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_docPriv->performSetAnnotationContents(m_prevContents, m_annotation, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->annotationContentsChangedByUndoRedo(m_annotation, m_prevContents, m_prevCursorPos, m_prevAnchorPos);
}

void EditAnnotationContentsCommand::redo()
{
    if (!hasLiveAnnotationTarget(m_annotation, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_annotation->boundingRectangle(), m_docPriv, m_pageNumber);
    m_docPriv->performSetAnnotationContents(m_newContents, m_annotation, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->annotationContentsChangedByUndoRedo(m_annotation, m_newContents, m_newCursorPos, m_newCursorPos);
}

int EditAnnotationContentsCommand::id() const
{
    return 2;
}

bool EditAnnotationContentsCommand::mergeWith(const QUndoCommand *uc)
{
    const auto *euc = static_cast<const EditAnnotationContentsCommand *>(uc);
    // Only attempt merge of euc into this if they modify the same annotation
    if (m_annotation && m_annotation == euc->m_annotation) {
        return EditTextCommand::mergeWith(uc);
    } else {
        return false;
    }
}

bool EditAnnotationContentsCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    rebindAnnotationByUniqueName(newPagesVector, m_annotationUniqueName, m_annotation, m_pageNumber);

    return true;
}

EditFormTextCommand::EditFormTextCommand(Okular::DocumentPrivate *docPriv, Okular::FormFieldText *form, int pageNumber, const QString &newContents, int newCursorPos, const QString &prevContents, int prevCursorPos, int prevAnchorPos)
    : EditTextCommand(newContents, newCursorPos, prevContents, prevCursorPos, prevAnchorPos)
    , m_docPriv(docPriv)
    , m_form(form)
    , m_formType(form ? static_cast<int>(form->type()) : -1)
    , m_formId(form ? form->id() : -1)
    , m_formName(form ? form->name() : QString())
    , m_formFullyQualifiedName(form ? form->fullyQualifiedName() : QString())
    , m_formRect(form ? form->rect() : NormalizedRect())
    , m_pageNumber(pageNumber)
{
    setText(i18nc("Edit an form's text contents", "edit form contents"));
}

void EditFormTextCommand::undo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    m_form->setText(m_prevContents);
    Q_EMIT m_docPriv->m_parent->formTextChangedByUndoRedo(m_pageNumber, m_form, m_prevContents, m_prevCursorPos, m_prevAnchorPos);
}

void EditFormTextCommand::redo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    m_form->setText(m_newContents);
    Q_EMIT m_docPriv->m_parent->formTextChangedByUndoRedo(m_pageNumber, m_form, m_newContents, m_newCursorPos, m_newCursorPos);
}

int EditFormTextCommand::id() const
{
    return 3;
}

bool EditFormTextCommand::mergeWith(const QUndoCommand *uc)
{
    const auto *euc = static_cast<const EditFormTextCommand *>(uc);
    // Only attempt merge of euc into this if they modify the same form
    if (m_form && m_form == euc->m_form) {
        return EditTextCommand::mergeWith(uc);
    } else {
        return false;
    }
}

bool EditFormTextCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    int foundPageNumber = -1;
    FormField *form = findFormByIdentity(newPagesVector, m_formType, m_formId, m_formName, m_formFullyQualifiedName, m_formRect, &foundPageNumber);
    m_form = dynamic_cast<FormFieldText *>(form);
    m_pageNumber = m_form ? foundPageNumber : -1;

    return true;
}

EditFormListCommand::EditFormListCommand(Okular::DocumentPrivate *docPriv, FormFieldChoice *form, int pageNumber, const QList<int> &newChoices, const QList<int> &prevChoices)
    : m_docPriv(docPriv)
    , m_form(form)
    , m_formType(form ? static_cast<int>(form->type()) : -1)
    , m_formId(form ? form->id() : -1)
    , m_formName(form ? form->name() : QString())
    , m_formFullyQualifiedName(form ? form->fullyQualifiedName() : QString())
    , m_formRect(form ? form->rect() : NormalizedRect())
    , m_pageNumber(pageNumber)
    , m_newChoices(newChoices)
    , m_prevChoices(prevChoices)
{
    setText(i18nc("Edit a list form's choices", "edit list form choices"));
}

void EditFormListCommand::undo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    m_form->setCurrentChoices(m_prevChoices);
    Q_EMIT m_docPriv->m_parent->formListChangedByUndoRedo(m_pageNumber, m_form, m_prevChoices);
    m_docPriv->notifyFormChanges(m_pageNumber);
}

void EditFormListCommand::redo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    m_form->setCurrentChoices(m_newChoices);
    Q_EMIT m_docPriv->m_parent->formListChangedByUndoRedo(m_pageNumber, m_form, m_newChoices);
    m_docPriv->notifyFormChanges(m_pageNumber);
}

bool EditFormListCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    int foundPageNumber = -1;
    FormField *form = findFormByIdentity(newPagesVector, m_formType, m_formId, m_formName, m_formFullyQualifiedName, m_formRect, &foundPageNumber);
    m_form = dynamic_cast<FormFieldChoice *>(form);
    m_pageNumber = m_form ? foundPageNumber : -1;

    return true;
}

EditFormComboCommand::EditFormComboCommand(Okular::DocumentPrivate *docPriv, FormFieldChoice *form, int pageNumber, const QString &newContents, int newCursorPos, const QString &prevContents, int prevCursorPos, int prevAnchorPos)
    : EditTextCommand(newContents, newCursorPos, prevContents, prevCursorPos, prevAnchorPos)
    , m_docPriv(docPriv)
    , m_form(form)
    , m_formType(form ? static_cast<int>(form->type()) : -1)
    , m_formId(form ? form->id() : -1)
    , m_formName(form ? form->name() : QString())
    , m_formFullyQualifiedName(form ? form->fullyQualifiedName() : QString())
    , m_formRect(form ? form->rect() : NormalizedRect())
    , m_pageNumber(pageNumber)
    , m_newIndex(-1)
    , m_prevIndex(-1)
{
    setText(i18nc("Edit a combo form's selection", "edit combo form selection"));

    // Determine new and previous choice indices (if any)
    for (int i = 0; i < m_form->choices().size(); i++) {
        if (m_form->choices().at(i) == m_prevContents) {
            m_prevIndex = i;
        }

        if (m_form->choices().at(i) == m_newContents) {
            m_newIndex = i;
        }
    }
}

void EditFormComboCommand::undo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    if (m_prevIndex != -1) {
        m_form->setCurrentChoices({m_prevIndex});
    } else {
        m_form->setEditChoice(m_prevContents);
    }
    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->formComboChangedByUndoRedo(m_pageNumber, m_form, m_prevContents, m_prevCursorPos, m_prevAnchorPos);
}

void EditFormComboCommand::redo()
{
    if (!hasLiveFormTarget(m_form, m_pageNumber)) {
        return;
    }

    if (m_newIndex != -1) {
        m_form->setCurrentChoices({m_newIndex});
    } else {
        m_form->setEditChoice(m_newContents);
    }
    moveViewportIfBoundingRectNotFullyVisible(m_form->rect(), m_docPriv, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->formComboChangedByUndoRedo(m_pageNumber, m_form, m_newContents, m_newCursorPos, m_newCursorPos);
}

int EditFormComboCommand::id() const
{
    return 4;
}

bool EditFormComboCommand::mergeWith(const QUndoCommand *uc)
{
    const auto *euc = static_cast<const EditFormComboCommand *>(uc);
    // Only attempt merge of euc into this if they modify the same form
    if (m_form && m_form == euc->m_form) {
        bool shouldMerge = EditTextCommand::mergeWith(uc);
        if (shouldMerge) {
            m_newIndex = euc->m_newIndex;
        }
        return shouldMerge;
    } else {
        return false;
    }
}

bool EditFormComboCommand::refreshInternalPageReferences(const QList<Page *> &newPagesVector)
{
    int foundPageNumber = -1;
    FormField *form = findFormByIdentity(newPagesVector, m_formType, m_formId, m_formName, m_formFullyQualifiedName, m_formRect, &foundPageNumber);
    m_form = dynamic_cast<FormFieldChoice *>(form);
    m_pageNumber = m_form ? foundPageNumber : -1;

    return true;
}

EditFormButtonsCommand::EditFormButtonsCommand(Okular::DocumentPrivate *docPriv, int pageNumber, const QList<FormFieldButton *> &formButtons, const QList<bool> &newButtonStates)
    : m_docPriv(docPriv)
    , m_pageNumber(pageNumber)
    , m_formButtons(formButtons)
    , m_newButtonStates(newButtonStates)
    , m_prevButtonStates(QList<bool>())
{
    setText(i18nc("Edit the state of a group of form buttons", "edit form button states"));
    for (const FormFieldButton *formButton : std::as_const(m_formButtons)) {
        m_formTypes.append(static_cast<int>(formButton->type()));
        m_formIds.append(formButton->id());
        m_formNames.append(formButton->name());
        m_formFullyQualifiedNames.append(formButton->fullyQualifiedName());
        m_formRects.append(formButton->rect());
        m_prevButtonStates.append(formButton->state());
        m_pageNumbers.append(formButton->page()->number());
    }
}

void EditFormButtonsCommand::undo()
{
    if (m_formButtons.isEmpty()) {
        return;
    }

    clearFormButtonStates();
    QSet<int> extraPages;
    for (int i = 0; i < m_formButtons.size(); i++) {
        bool checked = m_prevButtonStates.at(i);
        if (checked) {
            m_formButtons.at(i)->setState(checked);
        }
        if (m_pageNumbers.at(i) != m_pageNumber) {
            extraPages << m_pageNumbers.at(i);
        }
    }

    Okular::NormalizedRect boundingRect = buildBoundingRectangleForButtons(m_formButtons);
    moveViewportIfBoundingRectNotFullyVisible(boundingRect, m_docPriv, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->formButtonsChangedByUndoRedo(m_pageNumber, m_formButtons);
    m_docPriv->notifyFormChanges(m_pageNumber);
    for (auto page : std::as_const(extraPages)) {
        m_docPriv->notifyFormChanges(page);
    }
}

void EditFormButtonsCommand::redo()
{
    if (m_formButtons.isEmpty()) {
        return;
    }

    clearFormButtonStates();
    QSet<int> extraPages;
    for (int i = 0; i < m_formButtons.size(); i++) {
        bool checked = m_newButtonStates.at(i);
        if (checked) {
            m_formButtons.at(i)->setState(checked);
        }
        if (m_pageNumbers.at(i) != m_pageNumber) {
            extraPages << m_pageNumbers.at(i);
        }
    }

    Okular::NormalizedRect boundingRect = buildBoundingRectangleForButtons(m_formButtons);
    moveViewportIfBoundingRectNotFullyVisible(boundingRect, m_docPriv, m_pageNumber);
    Q_EMIT m_docPriv->m_parent->formButtonsChangedByUndoRedo(m_pageNumber, m_formButtons);
    m_docPriv->notifyFormChanges(m_pageNumber);
    for (auto page : std::as_const(extraPages)) {
        m_docPriv->notifyFormChanges(page);
    }
}

bool EditFormButtonsCommand::refreshInternalPageReferences(const QList<Okular::Page *> &newPagesVector)
{
    m_formButtons.clear();
    for (int i = 0; i < m_formIds.size(); i++) {
        int pageNumber = m_pageNumbers.value(i, -1);
        FormField *form = findFormByIdentity(newPagesVector, m_formTypes.at(i), m_formIds.at(i), m_formNames.at(i), m_formFullyQualifiedNames.at(i), m_formRects.at(i), &pageNumber);
        FormFieldButton *button = dynamic_cast<FormFieldButton *>(form);
        if (button) {
            m_formButtons << button;
            m_pageNumbers[i] = pageNumber;
        }
    }
    m_pageNumber = m_formButtons.isEmpty() ? -1 : m_pageNumbers.value(0, -1);

    return true;
}

void EditFormButtonsCommand::clearFormButtonStates()
{
    for (FormFieldButton *formButton : std::as_const(m_formButtons)) {
        formButton->setState(false);
    }
}

}
