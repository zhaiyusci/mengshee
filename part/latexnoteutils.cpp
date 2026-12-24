#include "core/annotationframe.h"
/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "latexnoteutils.h"

#include <cmath>
#include <exception>
#include <memory>
#include <thread>
#include <utility>

#include <KLocalizedString>
#include <KMessageBox>
#include <QCoreApplication>
#include <QDomDocument>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMetaObject>
#include <QPointer>
#include <QProcess>
#include <QAbstractTextDocumentLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QTextCursor>
#include <QTextDocument>
#include <QUuid>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolTip>
#include <QWidget>

#include "core/annotations.h"
#include "core/document.h"
#include "core/latexnotegeometry.h"
#include "core/page.h"
#include "core/utils.h"
#include "gui/debug_ui.h"
#include "gui/guiutils.h"
#include "latex/mathjaxbackend.h"
#include "latexrenderer.h"

namespace
{
LatexNoteUtils::RenderResult renderAppearancePdfNoThrow(const QString &latexInput, const QColor &textColor, double layoutWidthPoints, double fontSizePoints, const QString &editorData) noexcept
{
    try {
        return LatexNoteUtils::renderAppearancePdf(latexInput, textColor, layoutWidthPoints, fontSizePoints, editorData);
    } catch (const std::exception &exception) {
        LatexNoteUtils::RenderResult result;
        try {
            result.errorMessage = i18n("LaTeX rendering failed unexpectedly: %1", QString::fromLocal8Bit(exception.what()));
            qCCritical(OkularUiDebug) << result.errorMessage;
        } catch (...) {
        }
        return result;
    } catch (...) {
        LatexNoteUtils::RenderResult result;
        try {
            result.errorMessage = i18n("LaTeX rendering failed because of an unknown internal error.");
            qCCritical(OkularUiDebug) << result.errorMessage;
        } catch (...) {
        }
        return result;
    }
}

template<typename Worker> bool startDetachedRenderWorker(QWidget *parent, Worker &&worker)
{
    try {
        std::thread(std::forward<Worker>(worker)).detach();
        return true;
    } catch (const std::exception &exception) {
        KMessageBox::error(parent, i18n("Could not start the LaTeX rendering worker: %1", QString::fromLocal8Bit(exception.what())));
    } catch (...) {
        KMessageBox::error(parent, i18n("Could not start the LaTeX rendering worker because of an unknown internal error."));
    }
    return false;
}

bool isFiniteUsableRect(const Okular::NormalizedRect &rect)
{
    return std::isfinite(rect.left) && std::isfinite(rect.top) && std::isfinite(rect.right) && std::isfinite(rect.bottom) && rect.width() > 0.0 && rect.height() > 0.0;
}

QString latexErrorMessage(GuiUtils::LatexRenderer::Error errorCode, const QString &latexOutput)
{
    switch (errorCode) {
    case GuiUtils::LatexRenderer::LatexFailed:
        return i18n("LaTeX rendering failed:\n%1", GuiUtils::LatexRenderer::compactErrorMessage(latexOutput));
    case GuiUtils::LatexRenderer::NoError:
        break;
    }
    return QString();
}

QString latexTemporaryPath()
{
    // Allow headless tests to keep appearances in their isolated temporary tree.
    QString tempPath = qEnvironmentVariable("MENGSHEE_LATEX_TEMP_ROOT");
    if (tempPath.isEmpty()) {
        tempPath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (tempPath.isEmpty()) {
            tempPath = QDir(QDir::tempPath()).filePath(QStringLiteral("mengshee"));
        }
        tempPath = QDir(tempPath).filePath(QStringLiteral("temporary"));
    }
    QDir().mkpath(tempPath);
    return QDir::cleanPath(tempPath);
}

QTemporaryDir *latexAppearanceSessionRoot()
{
    static const std::unique_ptr<QTemporaryDir> sessionRoot = []() {
        const QString baseLocation = latexTemporaryPath();
        auto tempDir = std::make_unique<QTemporaryDir>(QDir(baseLocation).filePath(QStringLiteral("mengshee-latex-appearances-XXXXXX")));
        tempDir->setAutoRemove(true);
        return tempDir;
    }();

    return sessionRoot.get();
}

QDir latexAppearanceSessionDir()
{
    QTemporaryDir *sessionRoot = latexAppearanceSessionRoot();
    if (!sessionRoot || !sessionRoot->isValid()) {
        return QDir(QDir(latexTemporaryPath()).filePath(QStringLiteral("mengshee-latex-appearances-unavailable/latex-notes")));
    }

    QDir rootDir(sessionRoot->path());
    rootDir.mkpath(QStringLiteral("latex-notes"));
    return QDir(rootDir.filePath(QStringLiteral("latex-notes")));
}

// An error is ordinary appearance content, not separate UI state. Do not use
// TeX to draw its own error: the backend may be unavailable or the source invalid.
LatexNoteUtils::RenderResult renderErrorAppearance(const QString &message, double layoutWidthPoints, double fontSizePoints)
{
    LatexNoteUtils::RenderResult result;
    result.errorMessage = message;
    const QString fileName = latexAppearanceSessionDir().filePath(QStringLiteral("error-%1.pdf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    QPdfWriter writer(fileName);
    writer.setResolution(72);

    QTextDocument text;
    text.documentLayout()->setPaintDevice(&writer);
    QFont font;
    font.setPointSizeF(std::isfinite(fontSizePoints) && fontSizePoints > 0.0 ? fontSizePoints : 10.0);
    text.setDefaultFont(font);
    text.setDocumentMargin(0);
    text.setPlainText(message);
    QTextCursor cursor(&text);
    cursor.select(QTextCursor::Document);
    QTextCharFormat format;
    format.setForeground(QColor(200, 0, 0));
    cursor.mergeCharFormat(format);
    text.setTextWidth(std::isfinite(layoutWidthPoints) && layoutWidthPoints > 0.0 ? layoutWidthPoints : 240.0);

    const QSizeF size = text.size();
    writer.setPageSize(QPageSize(size, QPageSize::Point, QString(), QPageSize::ExactMatch));
    writer.setPageMargins(QMarginsF(), QPageLayout::Point);
    QPainter painter(&writer);
    if (!painter.isActive()) {
        return result;
    }
    text.drawContents(&painter);
    if (!painter.end()) {
        return result;
    }
    result.ok = true; // A usable error AP; the source has not compiled successfully.
    result.pdfFileName = fileName;
    result.pdfSizePoints = size;
    return result;
}

QSizeF pageSizeInPoints(const Okular::Page *page)
{
    if (!page || page->width() <= 0.0 || page->height() <= 0.0) {
        return {};
    }

    // Page::width()/height() use the generator's internal scale. Resolve the
    // physical dimensions through the document, never through the current screen.
    return page->sizeInPoints();
}
}

namespace LatexNoteUtils
{
RenderRequest::RenderRequest(Okular::Document *document, int pageNumber, const QString &annotationUniqueName)
    : QObject(document), m_document(document), m_pageNumber(pageNumber), m_annotationUniqueName(annotationUniqueName)
{
    if (!document) {
        m_current = false;
        return;
    }
    for (QObject *child : document->children()) {
        auto *previous = dynamic_cast<RenderRequest *>(child);
        if (previous && previous != this && previous->m_pageNumber == pageNumber && previous->m_annotationUniqueName == annotationUniqueName)
            previous->m_current = false;
    }
    document->addObserver(this);
    // addObserver sends initial setup; only subsequent setup invalidates us.
    m_snapshot = snapshot();
    m_current = !m_snapshot.isEmpty();
}

RenderRequest::~RenderRequest()
{
    if (m_document)
        m_document->removeObserver(this);
}

QByteArray RenderRequest::snapshot() const
{
    const auto *page = m_document ? m_document->page(m_pageNumber) : nullptr;
    const auto *annotation = page ? page->annotation(m_annotationUniqueName) : nullptr;
    if (!annotation)
        return {};
    QDomDocument state;
    auto element = state.importNode(annotation->getAnnotationPropertiesDomNode(true), true).toElement();
    // Persistent annotation XML omits interaction flags. A completion during
    // an unfinished drag must not replace the geometry being previewed.
    element.setAttribute(QStringLiteral("interactionFlags"), annotation->flags() & (Okular::Annotation::BeingMoved | Okular::Annotation::BeingResized));
    state.appendChild(element);
    return state.toByteArray();
}

bool RenderRequest::isCurrent() const
{
    return m_current && m_document && !m_snapshot.isEmpty() && snapshot() == m_snapshot;
}

bool RenderRequest::finish()
{
    const bool current = isCurrent();
    m_current = false;
    deleteLater();
    return current;
}

void RenderRequest::notifySetup(const QList<Okular::Page *> &, int flags)
{
    if (flags & (DocumentChanged | NewLayoutForPages))
        m_current = false;
}

void RenderRequest::notifyPageChanged(int page, int flags)
{
    // Latch invalidation: undoing back to the same value must not revive a job.
    if (page == m_pageNumber && (flags & Annotations) && snapshot() != m_snapshot)
        m_current = false;
}

const Okular::StampAnnotation *annotationAsLatexStampAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation || annotation->subType() != Okular::Annotation::AStamp || !annotation->isOkularLatex()) {
        return nullptr;
    }

    const auto *stampAnnotation = static_cast<const Okular::StampAnnotation *>(annotation);
    if (!isFiniteUsableRect(stampAnnotation->boundingRectangle())) {
        return nullptr;
    }

    return stampAnnotation;
}

Okular::StampAnnotation *annotationAsLatexStampAnnotation(Okular::Annotation *annotation)
{
    return const_cast<Okular::StampAnnotation *>(annotationAsLatexStampAnnotation(static_cast<const Okular::Annotation *>(annotation)));
}

bool annotationIsLatex(const Okular::Annotation *annotation)
{
    return annotationAsLatexStampAnnotation(annotation) != nullptr;
}

QColor colorForLatexAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation) {
        return Qt::black;
    }

    QColor textColor = annotation->latexTextColor();
    if (!textColor.isValid() || textColor.alpha() == 0) {
        textColor = Qt::black;
    }
    return textColor;
}

QColor fillColorForLatexAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation || annotation->latexNoteType() == Okular::Annotation::LatexNotePlain) {
        return Qt::transparent;
    }
    const QColor color = annotation->latexFillColor();
    return color.isValid() ? color : Qt::yellow;
}

QColor borderColorForLatexAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation || annotation->latexNoteType() == Okular::Annotation::LatexNotePlain) {
        return Qt::transparent;
    }
    const QColor color = annotation->latexBorderColor();
    return color.isValid() ? color : colorForLatexAnnotation(annotation);
}

double pageWidthInPoints(const Okular::Page *page)
{
    return pageSizeInPoints(page).width();
}

double pageHeightInPoints(const Okular::Page *page)
{
    return pageSizeInPoints(page).height();
}

double annotationWidthInPoints(const Okular::Annotation *annotation, const Okular::Page *page)
{
    return annotation && page ? Okular::AnnotationFrame::localSize(annotation->boundingRectangle(), pageSizeInPoints(page), annotation->appearanceRotation()).width() : 0.0;
}

double paddingForLatexAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation || !std::isfinite(annotation->latexPadding()) || annotation->latexPadding() < 0.0) {
        return Okular::LatexNoteGeometry::defaultPaddingPoints();
    }
    return annotation->latexPadding();
}

double fontSizeForLatexAnnotation(const Okular::Annotation *annotation)
{
    if (!annotation || !std::isfinite(annotation->latexFontSize()) || annotation->latexFontSize() <= 0.0) {
        return 0.0;
    }
    return annotation->latexFontSize();
}

const QList<QPair<QString, QString>> &mathFonts()
{
    // Vulgar's MathFont IDs and editor labels, with the SDK default first.
    static const QList<QPair<QString, QString>> fonts {
        {QStringLiteral("mathjax-newcm"), QStringLiteral("New Computer Modern")},
        {QStringLiteral("mathjax-asana"), QStringLiteral("Asana Math")},
        {QStringLiteral("mathjax-bonum"), QStringLiteral("TeX Gyre Bonum")},
        {QStringLiteral("mathjax-dejavu"), QStringLiteral("TeX Gyre DejaVu")},
        {QStringLiteral("mathjax-dinish"), QStringLiteral("DINish Math SemiCondensed")},
        {QStringLiteral("mathjax-fira"), QStringLiteral("Fira Math")},
        {QStringLiteral("mathjax-lete"), QStringLiteral("Lete Sans Math")},
        {QStringLiteral("mathjax-modern"), QStringLiteral("Latin Modern")},
        {QStringLiteral("mathjax-noto"), QStringLiteral("Noto Sans Math")},
        {QStringLiteral("mathjax-pagella"), QStringLiteral("TeX Gyre Pagella")},
        {QStringLiteral("mathjax-schola"), QStringLiteral("TeX Gyre Schola")},
        {QStringLiteral("mathjax-stix2"), QStringLiteral("STIX Two Math")},
        {QStringLiteral("mathjax-termes"), QStringLiteral("TeX Gyre Termes")},
        {QStringLiteral("mathjax-tex"), QStringLiteral("MathJax TeX")},
    };
    return fonts;
}

QString mathFontForLatexAnnotation(const Okular::StampAnnotation *annotation)
{
    const auto model = QJsonDocument::fromJson(annotation->latexEditorData().toUtf8()).object();
    const auto document = QJsonDocument::fromJson(model.value(QStringLiteral("document")).toString().toUtf8()).object();
    const auto font = document.value(QStringLiteral("typography")).toObject().value(QStringLiteral("mathFont"));
    return font.toString(model.value(QStringLiteral("settings")).toObject().value(QStringLiteral("mathFont")).toString());
}

bool setMathFontForLatexAnnotation(Okular::StampAnnotation *annotation, const QString &font)
{
    const QString previous = annotation->latexEditorData();
    auto model = QJsonDocument::fromJson(previous.toUtf8()).object();
    auto settings = model.value(QStringLiteral("settings")).toObject();
    settings.insert(QStringLiteral("mathFont"), font);
    model.insert(QStringLiteral("settings"), settings);

    // The SDK reads the document's typography before the saved settings.
    // Source-only notes must still be imported from their original LaTeX.
    if (model.contains(QStringLiteral("document"))) {
        auto document = QJsonDocument::fromJson(model.value(QStringLiteral("document")).toString().toUtf8()).object();
        auto typography = document.value(QStringLiteral("typography")).toObject();
        typography.insert(QStringLiteral("mathFont"), font);
        document.insert(QStringLiteral("typography"), typography);
        model.insert(QStringLiteral("document"), QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Compact)));
    }
    annotation->setLatexEditorData(QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact)));
    if (annotation->latexEditorData().isEmpty()) {
        annotation->setLatexEditorData(previous);
        return false;
    }
    return true;
}

double layoutWidthForLatexAnnotation(const Okular::Annotation *annotation, const Okular::Page *page)
{
    if (!annotation) {
        return 0.0;
    }

    // The appearance PDF can include preview borders or overfull content.
    // Reconstructing a valid paragraph width from that outer frame would make
    // each subsequent edit grow the paragraph by the PDF's extra width.
    const double storedWidth = annotation->latexLayoutWidth();
    if (std::isfinite(storedWidth) && storedWidth > 0.0) {
        return storedWidth;
    }

    const double visibleWidthPoints = annotationWidthInPoints(annotation, page);
    return Okular::LatexNoteGeometry::layoutWidthForVisibleWidth(visibleWidthPoints, paddingForLatexAnnotation(annotation));
}

Okular::NormalizedRect frameForLatexContent(const Okular::Annotation *annotation,
                                          const Okular::Page *page,
                                          const Okular::NormalizedRect &anchorRect,
                                          const QSizeF &contentPdfSizePoints,
                                          double layoutWidthPoints)
{
    const QSizeF visualSize = Okular::LatexNoteGeometry::visualSizeForContent(contentPdfSizePoints, layoutWidthPoints, paddingForLatexAnnotation(annotation));
    return Okular::AnnotationFrame::withLocalSize(anchorRect, pageSizeInPoints(page), annotation->appearanceRotation(), visualSize);
}

bool applyRenderedLatexStampAnnotationAppearance(QWidget *parent,
                                                 Okular::Document *document,
                                                 int pageNumber,
                                                 Okular::StampAnnotation *stampAnnotation,
                                                 const QColor &textColor,
                                                 const QColor &fillColor,
                                                 const QColor &borderColor,
                                                 double layoutWidthPoints,
                                                 bool boxed,
                                                 bool prepareModification,
                                                 const RenderResult &rendered,
                                                 bool showErrors,
                                                 bool mergeProperties = false)
{
    if (!document || pageNumber == -1 || !stampAnnotation) {
        return false;
    }

    const Okular::Page *page = document->page(pageNumber);
    if (!page) {
        return false;
    }

    if (!rendered.ok) {
        if (showErrors) {
            KMessageBox::error(parent, rendered.errorMessage, i18n("LaTeX rendering failed"));
        } else {
            qCWarning(OkularUiDebug) << "LaTeX stamp async render failed:" << rendered.errorMessage;
        }
        return false;
    }

    if (!rendered.pdfSizePoints.isValid() || rendered.pdfSizePoints.isEmpty()) {
        if (showErrors) {
            KMessageBox::error(parent, i18n("Could not load the rendered LaTeX note PDF."), i18n("LaTeX rendering failed"));
        } else {
            qCWarning(OkularUiDebug) << "LaTeX stamp async render produced an invalid PDF size:" << rendered.pdfSizePoints;
        }
        return false;
    }

    const auto previousRect = stampAnnotation->boundingRectangle();
    const auto updatedRect = frameForLatexContent(stampAnnotation, page, previousRect, rendered.pdfSizePoints, layoutWidthPoints);
    const double targetBorderWidth = boxed ? qMax(0.0, stampAnnotation->style().width()) : 0.0;
    showRenderWarning(parent, rendered.warning);
    if (rendered.pdfFileName == stampAnnotation->latexAppearancePdfFileName() && updatedRect == stampAnnotation->boundingRectangle() && qAbs(stampAnnotation->latexLayoutWidth() - layoutWidthPoints) < 1e-3 &&
        stampAnnotation->isOkularLatex() && stampAnnotation->latexTextColor() == textColor && stampAnnotation->latexFillColor() == fillColor &&
        stampAnnotation->latexBorderColor() == borderColor && qAbs(stampAnnotation->style().width() - targetBorderWidth) < 1e-6 && !(stampAnnotation->flags() & Okular::Annotation::FixedRotation)) {
        if (prepareModification) {
            return true;
        }
    }

    if (prepareModification) {
        document->prepareToModifyAnnotationProperties(stampAnnotation);
    }
    stampAnnotation->setOkularLatex(true);
    stampAnnotation->setLatexNoteType(stampAnnotation->isOrderedCallout() ? Okular::Annotation::LatexNoteOrderedCallout
        : (stampAnnotation->isLatexCallout() ? Okular::Annotation::LatexNoteCallout : (boxed ? Okular::Annotation::LatexNoteBoxed : Okular::Annotation::LatexNotePlain)));
    stampAnnotation->setStampIconName(QStringLiteral("latex-notes"));
    stampAnnotation->setStampImagePath(QString());
    stampAnnotation->setLatexAppearancePdfFileName(rendered.pdfFileName);
    stampAnnotation->setLatexLayoutWidth(layoutWidthPoints);
    stampAnnotation->setLatexTextColor(textColor);
    stampAnnotation->setLatexFillColor(fillColor);
    stampAnnotation->setLatexBorderColor(borderColor);
    stampAnnotation->style().setWidth(targetBorderWidth);
    stampAnnotation->adjust({updatedRect.left-previousRect.left,updatedRect.top-previousRect.top},
        {updatedRect.right-previousRect.right,updatedRect.bottom-previousRect.bottom});
    stampAnnotation->setModificationDate(QDateTime::currentDateTime());
    qCDebug(OkularUiDebug) << "Updating LaTeX stamp appearance; source path:" << rendered.pdfFileName << "layout width:" << layoutWidthPoints << "pdf size:" << rendered.pdfSizePoints
                           << "rect:" << updatedRect.left << updatedRect.top << updatedRect.right << updatedRect.bottom;
    document->modifyPageAnnotationProperties(pageNumber, stampAnnotation, mergeProperties);
    return true;
}

static RenderResult storeAppearancePdf(const QString &temporaryPdfFile)
{
    RenderResult result;
    result.pdfSizePoints = GuiUtils::pdfPageSizeInPoints(temporaryPdfFile);
    if (!result.pdfSizePoints.isValid() || result.pdfSizePoints.isEmpty() || !std::isfinite(result.pdfSizePoints.width()) || !std::isfinite(result.pdfSizePoints.height())) {
        qCWarning(OkularUiDebug) << "LaTeX note rendered PDF has invalid size; temporary PDF:" << temporaryPdfFile << "size:" << result.pdfSizePoints;
        result.errorMessage = i18n("Could not load the rendered LaTeX note PDF.");
        return result;
    }
    qCDebug(OkularUiDebug) << "LaTeX note rendered PDF page size:" << result.pdfSizePoints;

    QDir dataDir = latexAppearanceSessionDir();
    if (!dataDir.exists()) {
        result.errorMessage = i18n("Could not create a temporary directory for LaTeX note appearances.");
        return result;
    }

    // Annotation history and other notes may still refer to earlier outputs.
    // Never overwrite an artifact, even for identical source or another profile.
    const QString noteBaseName = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString appearancePdfFileName = dataDir.filePath(QStringLiteral("%1.pdf").arg(noteBaseName));
    if (temporaryPdfFile.isEmpty() || (!QFile::rename(temporaryPdfFile, appearancePdfFileName) && !QFile::copy(temporaryPdfFile, appearancePdfFileName))) {
        qCWarning(OkularUiDebug) << "Could not move rendered LaTeX note PDF; from:" << temporaryPdfFile << "to:" << appearancePdfFileName;
        result.errorMessage = i18n("Could not save the rendered LaTeX note PDF.");
        return result;
    }

    if (!QFile::exists(appearancePdfFileName)) {
        qCWarning(OkularUiDebug) << "LaTeX note appearance PDF is missing; target:" << appearancePdfFileName;
        result.errorMessage = i18n("Could not save the rendered LaTeX note PDF.");
        return result;
    }

    result.ok = true;
    result.pdfFileName = appearancePdfFileName;
    return result;
}

RenderResult renderAppearancePdf(const QString &latexInput, const QColor &textColor, double layoutWidthPoints, double fontSizePoints, const QString &editorData)
{
    if (latexInput.trimmed().isEmpty() && editorData.isEmpty()) {
        // Empty editable notes are valid. Replace the previous AP without TeX.
        return renderErrorAppearance(QString(), layoutWidthPoints, fontSizePoints);
    }

    GuiUtils::LatexRenderer renderer(editorData.isEmpty() ? GuiUtils::createDefaultLatexBackend() : std::make_unique<GuiUtils::MathJaxBackend>());
    QString latexOutput;
    QString temporaryPdfFile;
    const GuiUtils::LatexRenderer::Error errorCode = renderer.renderLatexToPdf(latexInput, textColor, temporaryPdfFile, latexOutput, layoutWidthPoints, fontSizePoints, editorData);
    if (errorCode != GuiUtils::LatexRenderer::NoError) {
        qCWarning(OkularUiDebug) << "LaTeX note PDF render failed; backend:" << renderer.lastBackendName() << "layout width:" << layoutWidthPoints << "font size:" << fontSizePoints << "error:" << errorCode
                                 << "message:" << latexErrorMessage(errorCode, latexOutput);
        return renderErrorAppearance(GuiUtils::LatexRenderer::compactErrorMessage(latexOutput), layoutWidthPoints, fontSizePoints);
    }

    RenderResult result = storeAppearancePdf(temporaryPdfFile);
    result.warning = renderer.lastWarning();
    result.warningMessage = warningText(result.warning);
    return result;
}

static QString applyMathJaxEdit(QWidget *parent, Okular::Document *document, int pageNumber, Okular::StampAnnotation *annotation, const GuiUtils::MathJaxSession::Result &output)
{
    const auto editSource = output.edited.value(QStringLiteral("source"));
    const auto editDocument = output.edited.value(QStringLiteral("document"));
    const QString source = editSource.toString();
    const QJsonObject settings = output.edited.value(QStringLiteral("settings")).toObject();
    const double padding = settings.value(QStringLiteral("paddingPt")).toDouble(-1.0);
    const double width = settings.value(QStringLiteral("layoutWidthPt")).toDouble() - 2 * padding;
    const double fontSize = settings.value(QStringLiteral("fontSize")).toDouble();
    const double borderWidth = settings.value(QStringLiteral("borderWidthPt")).toDouble(-1.0);
    const QColor color(settings.value(QStringLiteral("color")).toString());
    const QString fillName = settings.value(QStringLiteral("fillColor")).toString();
    const QColor fill = fillName.isEmpty() ? QColor(Qt::transparent) : QColor(fillName);
    const QColor border(settings.value(QStringLiteral("borderColor")).toString());
    if (!editSource.isString() || !editDocument.isString() || source.size() > 250000 || source.contains(QChar(u'\0')) || padding < 0 || padding > 144 || width < 1 || width > 14400
        || fontSize < 1 || fontSize > 200 || borderWidth < 0 || borderWidth > 24 || !color.isValid() || !fill.isValid() || !border.isValid()) {
        return i18n("The LaTeX editor returned invalid note settings.");
    }

    const QJsonObject model {{QStringLiteral("document"), editDocument}, {QStringLiteral("settings"), settings}};
    const QString editorData = QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact));
    // Check the model before starting the annotation's undo transaction.
    Okular::StampAnnotation candidate;
    candidate.setOkularLatex(true);
    candidate.setContents(source);
    candidate.setLatexEditorData(editorData);
    if (candidate.latexEditorData().isEmpty()) {
        return i18n("The LaTeX editor returned an invalid or oversized editable document.");
    }
    const RenderResult appearance = storeAppearancePdf(output.pdfPath);
    if (!appearance.ok) {
        return appearance.errorMessage;
    }

    const bool boxed = annotation->latexNoteType() != Okular::Annotation::LatexNotePlain || borderWidth > 0 || fill.alpha() > 0;
    document->prepareToModifyAnnotationProperties(annotation);
    annotation->setContents(source);
    annotation->setLatexEditorData(editorData);
    annotation->setLatexFontSize(fontSize);
    annotation->setLatexPadding(padding);
    annotation->style().setWidth(borderWidth);
    applyRenderedLatexStampAnnotationAppearance(parent, document, pageNumber, annotation, color, fill, border, width, boxed, false, appearance, false);
    return {};
}

bool openMathJaxEditor(QWidget *parent, Okular::Document *document, int pageNumber, Okular::Annotation *annotation, const QDomElement &creationTool)
{
    auto *stamp = annotationAsLatexStampAnnotation(annotation);
    if (!stamp || !document || !document->isAllowed(Okular::AllowNotes) || !document->canModifyPageAnnotation(stamp)) {
        return false;
    }
    const QString editorData = stamp->latexEditorData();
    if (editorData.isEmpty() && !GuiUtils::mathJaxSelected()) {
        return false;
    }
    const Okular::Page *page = document->page(pageNumber);
    const QString name = stamp->uniqueName();
    if (!page || name.isEmpty()) {
        return false;
    }

    const QString processName = QStringLiteral("mathjax-editor-%1-%2").arg(pageNumber).arg(name);
    if (document->findChild<QProcess *>(processName)) {
        return true;
    }
    QJsonObject model = QJsonDocument::fromJson(editorData.toUtf8()).object();
    QJsonObject settings = model.value(QStringLiteral("settings")).toObject();
    // Legacy notes may also lack editor data. Only seed a newly created note.
    if (!creationTool.isNull() && editorData.isEmpty()) {
        settings.insert(QStringLiteral("bodyFont"), creationTool.attribute(QStringLiteral("latexBodyFont")));
        const QString font = creationTool.attribute(QStringLiteral("latexMathFont"));
        for (const auto &entry : mathFonts()) {
            if (entry.first == font) {
                settings.insert(QStringLiteral("mathFont"), font);
                break;
            }
        }
        settings.insert(QStringLiteral("lineSpacing"), creationTool.attribute(QStringLiteral("latexLineSpacing"), QStringLiteral("1.2")).toDouble());
    }
    const QColor fillColor = fillColorForLatexAnnotation(stamp);
    const QColor borderColor = borderColorForLatexAnnotation(stamp);
    const bool boxed = stamp->latexNoteType() != Okular::Annotation::LatexNotePlain;
    settings.insert(QStringLiteral("paddingPt"), paddingForLatexAnnotation(stamp));
    settings.insert(QStringLiteral("fillColor"), boxed && fillColor.alpha() > 0 ? fillColor.name() : QString());
    settings.insert(QStringLiteral("borderColor"), borderColor.name());
    settings.insert(QStringLiteral("borderWidthPt"), boxed ? stamp->style().width() : 0.0);
    model.insert(QStringLiteral("settings"), settings);

    const auto session = std::make_shared<GuiUtils::MathJaxSession>(GuiUtils::LatexRenderRequest {
        stamp->contents(), colorForLatexAnnotation(stamp), layoutWidthForLatexAnnotation(stamp, page), fontSizeForLatexAnnotation(stamp), QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact))});
    if (!session->error().isEmpty()) {
        KMessageBox::error(parent, session->error());
        return true;
    }

    auto *request = new RenderRequest(document, pageNumber, name);
    auto *process = new QProcess(request);
    process->setObjectName(processName);
    const QPointer<QWidget> parentGuard(parent);
    QObject::connect(process, &QProcess::errorOccurred, request, [request, process, parentGuard](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && request->finish()) {
            KMessageBox::error(parentGuard, i18n("Could not start the LaTeX editor: %1", process->errorString()));
        }
    });
    QObject::connect(process, &QProcess::finished, request, [request, session, parentGuard, document, pageNumber, name](int, QProcess::ExitStatus) {
        const bool current = request->finish();
        const auto output = session->result();
        if (output.cancelled) {
            return;
        }
        if (!current) {
            KMessageBox::error(parentGuard, i18n("The annotation changed while its LaTeX editor was open. Open it again before saving."));
            return;
        }
        const Okular::Page *currentPage = document->page(pageNumber);
        auto *stamp = currentPage ? annotationAsLatexStampAnnotation(currentPage->annotation(name)) : nullptr;
        if (stamp) {
            const QString error = output.error.isEmpty() ? applyMathJaxEdit(parentGuard, document, pageNumber, stamp, output) : output.error;
            if (!error.isEmpty()) {
                KMessageBox::error(parentGuard, error);
            }
        }
    });
    session->start(*process, true, parent ? parent->window()->winId() : 0);
    return true;
}

bool updateLatexStampAnnotationAppearance(QWidget *parent,
                                          Okular::Document *document,
                                          int pageNumber,
                                          Okular::StampAnnotation *stampAnnotation,
                                          const QColor &textColor,
                                          const QColor &fillColor,
                                          const QColor &borderColor,
                                          double layoutWidthPoints,
                                          bool boxed,
                                          bool prepareModification)
{
    if (!document || pageNumber == -1 || !stampAnnotation) {
        return false;
    }

    const Okular::Page *page = document->page(pageNumber);
    if (!page) {
        return false;
    }
    if (!std::isfinite(layoutWidthPoints) || layoutWidthPoints < 0.0) {
        const double storedWidth = stampAnnotation->latexLayoutWidth();
        layoutWidthPoints = std::isfinite(storedWidth) && storedWidth > 0.0 ? storedWidth : 0.0;
    }
    const RenderResult rendered = renderAppearancePdf(stampAnnotation->contents(), textColor, layoutWidthPoints, fontSizeForLatexAnnotation(stampAnnotation), stampAnnotation->latexEditorData());
    return applyRenderedLatexStampAnnotationAppearance(parent, document, pageNumber, stampAnnotation, textColor, fillColor, borderColor, layoutWidthPoints, boxed, prepareModification, rendered, true);
}

void updateLatexStampAnnotationAppearanceAsync(QWidget *parent,
                                               Okular::Document *document,
                                               int pageNumber,
                                               const QString &annotationUniqueName,
                                               const QString &latexInput,
                                               const QColor &textColor,
                                               const QColor &fillColor,
                                               const QColor &borderColor,
                                               double layoutWidthPoints,
                                               bool boxed,
                                               bool mergeProperties)
{
    if (!document || pageNumber == -1 || annotationUniqueName.isEmpty()) {
        return;
    }

    const Okular::Page *annotationPage = document->page(pageNumber);
    const Okular::Annotation *annotation = annotationPage ? annotationPage->annotation(annotationUniqueName) : nullptr;
    const double fontSizePoints = fontSizeForLatexAnnotation(annotation);
    const QString editorData = annotation ? annotation->latexEditorData() : QString();
    QPointer<QWidget> parentGuard(parent);
    QPointer<Okular::Document> documentGuard(document);
    QPointer<QCoreApplication> applicationGuard(QCoreApplication::instance());
    if (!applicationGuard) {
        return;
    }
    QPointer<RenderRequest> request = new RenderRequest(document, pageNumber, annotationUniqueName);
    const bool started = startDetachedRenderWorker(parent, [request, applicationGuard, parentGuard, documentGuard, pageNumber, annotationUniqueName, latexInput, textColor, fillColor, borderColor, layoutWidthPoints, boxed, fontSizePoints, editorData, mergeProperties]() mutable noexcept {
        try {
            RenderResult rendered = renderAppearancePdfNoThrow(latexInput, textColor, layoutWidthPoints, fontSizePoints, editorData);
            if (!applicationGuard) {
                return;
            }
            const bool queued = QMetaObject::invokeMethod(
                applicationGuard.data(),
                [request, parentGuard, documentGuard, pageNumber, annotationUniqueName, latexInput, textColor, fillColor, borderColor, layoutWidthPoints, boxed, fontSizePoints, rendered, mergeProperties]() mutable {
                    if (!request || !request->finish() || !documentGuard) {
                        return;
                    }
                    const Okular::Page *page = documentGuard->page(pageNumber);
                    Okular::Annotation *annotation = page ? page->annotation(annotationUniqueName) : nullptr;
                    auto *stampAnnotation = annotationAsLatexStampAnnotation(annotation);
                    if (!stampAnnotation || stampAnnotation->contents() != latexInput || qAbs(fontSizeForLatexAnnotation(stampAnnotation) - fontSizePoints) > 1e-6) {
                        return;
                    }
                    applyRenderedLatexStampAnnotationAppearance(parentGuard.data(), documentGuard.data(), pageNumber, stampAnnotation, textColor, fillColor, borderColor, layoutWidthPoints, boxed, true, rendered, false, mergeProperties);
                },
                Qt::QueuedConnection);
            if (!queued) {
                qCWarning(OkularUiDebug) << "Could not queue the LaTeX stamp annotation update";
            }
        } catch (const std::exception &exception) {
            qCCritical(OkularUiDebug) << "Unhandled exception in LaTeX stamp annotation worker:" << exception.what();
        } catch (...) {
            qCCritical(OkularUiDebug) << "Unknown exception in LaTeX stamp annotation worker";
        }
    });
    if (!started && request)
        request->finish();
}

QString warningText(const GuiUtils::LatexRenderWarning &warning)
{
    return warning.isValid() ? warning.message : QString();
}

void showRenderWarning(QWidget *parent, const QString &warningMessage)
{
    showRenderWarning(parent, warningMessage, QCursor::pos());
}

void showRenderWarning(QWidget *parent, const GuiUtils::LatexRenderWarning &warning)
{
    showRenderWarning(parent, warningText(warning));
}

void showRenderWarning(QWidget *parent, const QString &warningMessage, const QPoint &globalPosition)
{
    if (warningMessage.isEmpty()) {
        return;
    }

    QToolTip::showText(globalPosition, warningMessage, parent, QRect(), 7000);
}

void showRenderWarning(QWidget *parent, const GuiUtils::LatexRenderWarning &warning, const QPoint &globalPosition)
{
    showRenderWarning(parent, warningText(warning), globalPosition);
}
}
