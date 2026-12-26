/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "part/latexnoteutils.h"
#include "core/annotationframe.h"
#include "core/annotations.h"
#include "core/document.h"
#include "core/document_p.h"
#include "core/generator.h"
#include "core/latexnotegeometry.h"
#include "core/page.h"
#include "core/page_p.h"
#include "part/annotationpopup.h"
#include "part/part.h"
#include "settings.h"
#include <KActionCollection>
#include <KConfigGroup>
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QMimeDatabase>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

namespace Okular
{
class PartTest
{
public:
    static Document *document(const Part &part)
    {
        return part.m_document;
    }
};
}

namespace
{
const auto editorFixtureSource = QStringLiteral("Saved from the visual editor $x^2$");
const auto editorFixtureDocument = QStringLiteral(R"json({"version":1,"value":[{"type":"p","children":[{"text":"Saved from the visual editor ","bold":true},{"type":"inline_equation","id":"x-squared","texExpression":"x^2","children":[{"text":""}]}]}]})json");

int runEditorFixture(const QString &directory, bool interactive)
{
    const QDir session(directory);
    QFile request(session.filePath(QStringLiteral("request.json")));
    if (!request.open(QIODevice::ReadOnly)) {
        return 1;
    }
    const auto input = QJsonDocument::fromJson(request.readAll()).object();
    const auto initialSource = input.value(QStringLiteral("source"));
    if (!initialSource.isString() || (!initialSource.toString().isEmpty() && initialSource.toString() != editorFixtureSource)) {
        return 1;
    }

    // Exercise the actual file protocol and annotation import without opening a native editor.
    {
        QPdfWriter writer(session.filePath(QStringLiteral("appearance.pdf")));
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(120, 25), QPageSize::Point));
        writer.setPageMargins(QMarginsF(), QPageLayout::Point);
        QPainter painter(&writer);
        if (!painter.isActive()) {
            return 2;
        }
        painter.fillRect(QRectF(2, 2, 114, 20), interactive ? Qt::red : Qt::black);
        if (!painter.end()) {
            return 2;
        }
    }

    // Echo the actual typography sent by the tool, as if the editor left it untouched.
    const auto typography = input.value(QStringLiteral("settings")).toObject();
    const QJsonObject settings {{QStringLiteral("paddingPt"), 3}, {QStringLiteral("layoutWidthPt"), 126},
                                {QStringLiteral("fontSize"), input.value(QStringLiteral("fontSizePoints"))}, {QStringLiteral("borderWidthPt"), 0},
                                {QStringLiteral("bodyFont"), typography.value(QStringLiteral("bodyFont"))},
                                {QStringLiteral("mathFont"), typography.value(QStringLiteral("mathFont"))},
                                {QStringLiteral("lineSpacing"), typography.value(QStringLiteral("lineSpacing"))},
                                {QStringLiteral("color"), QStringLiteral("#000000")}, {QStringLiteral("borderColor"), QStringLiteral("#000000")},
                                {QStringLiteral("fillColor"), QString()}};
    const QJsonObject reply {{QStringLiteral("source"), editorFixtureSource}, {QStringLiteral("document"), editorFixtureDocument},
                             {QStringLiteral("settings"), settings}};
    const QByteArray bytes = QJsonDocument(reply).toJson(QJsonDocument::Compact);
    QFile response(session.filePath(QStringLiteral("response.json")));
    return response.open(QIODevice::WriteOnly) && response.write(bytes) == bytes.size() && response.flush() ? 0 : 3;
}
}

class LatexNoteSizeTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_directory;
    QString m_pdf;
    int m_documentNumber = 0;

    bool openFixture(Okular::Document &document, const QSizeF &dpi, int rotation)
    {
        // Each case has its own URL. A previous executable can still have
        // saved view state for the same file name and size, so reset rotation
        // before replacing the generator's unrotated internal dimensions.
        const QString path = m_directory.filePath(QStringLiteral("case-%1.pdf").arg(++m_documentNumber));
        if (!QFile::copy(m_pdf, path) || document.openDocument(path, QUrl::fromLocalFile(path), QMimeDatabase().mimeTypeForFile(path)) != Okular::Document::OpenSuccess)
            return false;
        document.setRotation(0);
        // Change only the generator's internal scale, never any real screen.
        auto *page = Okular::PagePrivate::get(const_cast<Okular::Page *>(document.page(0)));
        page->m_doc->m_generator->setDPI(dpi);
        page->m_width = 600.0 * dpi.width() / 72.0;
        page->m_height = 800.0 * dpi.height() / 72.0;
        document.setRotation(rotation);
        return true;
    }

    static LatexNoteUtils::RenderResult render(const QString &source, double width)
    {
        QElapsedTimer timer;
        timer.start();
        LatexNoteUtils::RenderResult result;
        do {
            result = LatexNoteUtils::renderAppearancePdf(source, Qt::black, width, 10.0);
            if (result.ok && result.errorMessage.isEmpty())
                break;
            QTest::qWait(100);
        } while (timer.elapsed() < 30000);
        return result;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_directory.isValid());
        Okular::Settings::instance(m_directory.filePath(QStringLiteral("latexnotesizetestrc")));
        qputenv("MENGSHEE_LATEX_TEMP_ROOT", m_directory.filePath(QStringLiteral("appearances")).toUtf8());
        m_pdf = m_directory.filePath(QStringLiteral("blank.pdf"));
        QPdfWriter writer(m_pdf);
        writer.setPageSize(QPageSize(QSizeF(600, 800), QPageSize::Point));
        writer.setResolution(72);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.fillRect(QRect(0, 0, 1, 1), Qt::white);
        QVERIFY(painter.end());
    }

    void physicalPageUnits_data()
    {
        QTest::addColumn<QSizeF>("dpi");
        QTest::addColumn<int>("rotation");
        for (const QSizeF &dpi : {QSizeF(72, 72), QSizeF(96, 96), QSizeF(144, 144), QSizeF(96, 120)}) {
            for (int rotation = 0; rotation < 4; ++rotation)
                QTest::newRow(qPrintable(QStringLiteral("dpi-%1-%2-rotation-%3").arg(dpi.width()).arg(dpi.height()).arg(rotation))) << dpi << rotation;
        }
    }

    void physicalPageUnits()
    {
        QFETCH(QSizeF, dpi);
        QFETCH(int, rotation);
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, dpi, rotation));
        const auto *page = document.page(0);
        QCOMPARE(document.pageSizeInPoints(0), QSizeF(600, 800));
        QCOMPARE(page->sizeInPoints(), QSizeF(600, 800));
        Okular::StampAnnotation note;
        note.setBoundingRectangle(Okular::NormalizedRect(0.2, 0.2, 0.7, 0.7));
        QVERIFY(qAbs(LatexNoteUtils::annotationWidthInPoints(&note, page) - 300.0) < 1e-6);
        note.setAppearanceRotation(90);
        QVERIFY(qAbs(LatexNoteUtils::annotationWidthInPoints(&note, page) - 400.0) < 1e-6);
    }

    void frameFitsRenderedSize()
    {
        const QSizeF visual = Okular::LatexNoteGeometry::visualSizeForContent(QSizeF(60, 26), 60, 3);
        QCOMPARE(visual, QSizeF(66, 32));
        const Okular::NormalizedRect frame(0.2, 0.2, 0.5, 0.5);
        const QSizeF page(600, 800);
        const auto fitted = Okular::AnnotationFrame::withLocalSize(frame, page, 0, visual);
        QCOMPARE(Okular::AnnotationFrame::localSize(fitted, page, 0), visual);
        QCOMPARE(fitted.left, frame.left);
        QCOMPARE(fitted.top, frame.top);
    }

    void transparentColorsAndEmptySource()
    {
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        auto *note = new Okular::StampAnnotation;
        note->setOkularLatex(true);
        note->setLatexNoteType(Okular::Annotation::LatexNoteBoxed);
        note->setBoundingRectangle({0.1, 0.1, 0.5, 0.3});
        note->setLatexFillColor(Qt::transparent);
        note->setLatexBorderColor(Qt::transparent);
        // Start with real visible text, then clear its source as the editor does.
        const QString oldPdf = m_directory.filePath(QStringLiteral("old-appearance.pdf"));
        {
            QPdfWriter writer(oldPdf);
            writer.setResolution(72);
            writer.setPageSize(QPageSize(QSizeF(200, 40), QPageSize::Point));
            writer.setPageMargins(QMarginsF());
            QPainter painter(&writer);
            painter.fillRect(QRect(0, 0, 180, 30), Qt::black);
        }
        note->setContents(QStringLiteral("old contents"));
        note->setLatexAppearancePdfFileName(oldPdf);
        document.addPageAnnotation(0, note);
        document.editPageAnnotationContents(0, note, QString(), 0, 0, 0);
        QVERIFY(LatexNoteUtils::annotationIsLatex(note));
        QCOMPARE(LatexNoteUtils::fillColorForLatexAnnotation(note).alpha(), 0);
        QCOMPARE(LatexNoteUtils::borderColorForLatexAnnotation(note).alpha(), 0);
        QVERIFY(LatexNoteUtils::updateLatexStampAnnotationAppearance(nullptr, &document, 0, note, Qt::black,
            LatexNoteUtils::fillColorForLatexAnnotation(note), LatexNoteUtils::borderColorForLatexAnnotation(note), 200, true));
        QVERIFY(QFile::exists(note->latexAppearancePdfFileName()));
        QString error;
        const QImage image = document.renderToImage(0, 72, true, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        for (int y = 70; y < 240; ++y)
            for (int x = 50; x < 330; ++x)
                QVERIFY(image.pixelColor(x, y).lightness() > 250);
        const QString saved = m_directory.filePath(QStringLiteral("empty-note-saved.pdf"));
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        Okular::Document reopened(nullptr);
        QCOMPARE(reopened.openDocument(saved, QUrl::fromLocalFile(saved), QMimeDatabase().mimeTypeForFile(saved)), Okular::Document::OpenSuccess);
        QCOMPARE(reopened.page(0)->annotations().size(), 1);
        const auto *restored = reopened.page(0)->annotations().first();
        QVERIFY(LatexNoteUtils::annotationIsLatex(restored));
        QVERIFY(restored->contents().isEmpty());
        QCOMPARE(restored->latexFillColor().alpha(), 0);
        QCOMPARE(restored->latexBorderColor().alpha(), 0);
        QCOMPARE(reopened.renderToImage(0, 72, true, &error), image);
    }

    void renderRequestsArePerAnnotationAndRejectChanges()
    {
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        auto create = [&] {
            auto *note = new Okular::StampAnnotation;
            note->setOkularLatex(true);
            note->setBoundingRectangle({0.1, 0.1, 0.5, 0.3});
            note->setContents(QStringLiteral("test"));
            document.addPageAnnotation(0, note);
            return note;
        };
        auto *a = create();
        auto *b = create();
        auto *a1 = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        auto *b1 = new LatexNoteUtils::RenderRequest(&document, 0, b->uniqueName());
        QVERIFY(a1->isCurrent());
        QVERIFY(b1->isCurrent());
        auto *a2 = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        QVERIFY(!a1->isCurrent());
        QVERIFY(a2->isCurrent());
        document.translatePageAnnotation(0, a, {0.1, 0.1});
        QVERIFY(!a2->isCurrent());
        document.undo();
        QVERIFY(!a2->isCurrent());
        QVERIFY(b1->isCurrent());
        auto *a3 = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        document.prepareToModifyAnnotationProperties(a);
        a->setLatexFillColor(Qt::transparent);
        document.modifyPageAnnotationProperties(0, a);
        QVERIFY(!a3->isCurrent());
        QVERIFY(b1->isCurrent());
        auto *appearanceRequest = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        a->setLatexAppearancePdfFileName(QStringLiteral("another-appearance.pdf"));
        QVERIFY(!appearanceRequest->isCurrent());
        auto *dragRequest = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        a->setFlags(a->flags() | Okular::Annotation::BeingResized);
        QVERIFY(!dragRequest->isCurrent());
        a->setFlags(a->flags() & ~Okular::Annotation::BeingResized);
        document.removePageAnnotation(0, b);
        QVERIFY(!b1->isCurrent());
        document.undo();
        QVERIFY(!b1->isCurrent());
        QPointer<LatexNoteUtils::RenderRequest> closed = new LatexNoteUtils::RenderRequest(&document, 0, a->uniqueName());
        document.closeDocument();
        QVERIFY(!closed || !closed->isCurrent());
    }

    void independentAsyncEmptyNotes()
    {
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        QList<Okular::StampAnnotation *> notes;
        for (int i = 0; i < 2; ++i) {
            auto *note = new Okular::StampAnnotation;
            note->setOkularLatex(true);
            note->setBoundingRectangle({0.1, 0.1 + i * 0.3, 0.5, 0.3 + i * 0.3});
            document.addPageAnnotation(0, note);
            notes.append(note);
            LatexNoteUtils::updateLatexStampAnnotationAppearanceAsync(nullptr, &document, 0, note->uniqueName(), QString(),
                Qt::black, Qt::transparent, Qt::transparent, 200, false);
        }
        for (auto *note : notes)
            QTRY_VERIFY_WITH_TIMEOUT(!note->latexAppearancePdfFileName().isEmpty(), 5000);
        QVERIFY(notes[0]->latexAppearancePdfFileName() != notes[1]->latexAppearancePdfFileName());
    }

    void asyncCompletionPreservesLaterStyleAndMove()
    {
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        auto *note = new Okular::StampAnnotation;
        note->setOkularLatex(true);
        note->setLatexNoteType(Okular::Annotation::LatexNoteBoxed);
        note->setBoundingRectangle({0.1, 0.1, 0.5, 0.3});
        document.addPageAnnotation(0, note);
        LatexNoteUtils::updateLatexStampAnnotationAppearanceAsync(nullptr, &document, 0, note->uniqueName(), QString(),
            Qt::black, Qt::red, Qt::black, 200, true);
        QPointer<LatexNoteUtils::RenderRequest> request;
        for (QObject *child : document.children())
            if (auto *pending = dynamic_cast<LatexNoteUtils::RenderRequest *>(child))
                request = pending;
        QVERIFY(request);
        document.prepareToModifyAnnotationProperties(note);
        note->setLatexFillColor(Qt::green);
        document.modifyPageAnnotationProperties(0, note);
        document.translatePageAnnotation(0, note, {0.1, 0.1});
        const auto moved = note->boundingRectangle();
        // Wait for the real worker callback, not merely for invalidation.
        QTRY_VERIFY_WITH_TIMEOUT(request.isNull(), 5000);
        QCOMPARE(note->latexFillColor(), QColor(Qt::green));
        QCOMPARE(note->boundingRectangle(), moved);
        QVERIFY(note->latexAppearancePdfFileName().isEmpty());
    }

    void mathJaxEditorCommitsFreshNote()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 to exercise the MathJax annotation action");

        const QByteArray previousEngine = qgetenv("MENGSHEE_LATEX_ENGINE");
        const QByteArray previousHelper = qgetenv("MENGSHEE_AI_CHAT");
        const auto restoreEnvironment = qScopeGuard([&] {
            if (previousEngine.isNull())
                qunsetenv("MENGSHEE_LATEX_ENGINE");
            else
                qputenv("MENGSHEE_LATEX_ENGINE", previousEngine);
            if (previousHelper.isNull())
                qunsetenv("MENGSHEE_AI_CHAT");
            else
                qputenv("MENGSHEE_AI_CHAT", previousHelper);
        });
        qputenv("MENGSHEE_LATEX_ENGINE", QByteArrayLiteral("mathjax"));
        qputenv("MENGSHEE_AI_CHAT", QCoreApplication::applicationFilePath().toUtf8());

        KConfigGroup tool(Okular::Settings::self()->config(), QStringLiteral("AnnotationToolDefaults/latex-inline"));

        Okular::Part part(nullptr, {});
        part.widget()->resize(800, 600);
        part.widget()->show();
        QVERIFY(static_cast<KParts::ReadOnlyPart &>(part).openUrl(QUrl::fromLocalFile(m_pdf)));
        auto *document = Okular::PartTest::document(part);
        QVERIFY(document);
        QTRY_COMPARE(document->pages(), 1u);
        auto *pageView = part.widget()->findChild<QAbstractScrollArea *>(QStringLiteral("okular::pageView"));
        QVERIFY(pageView);
        auto *action = part.actionCollection()->action(QStringLiteral("annotation_add_latex_inline_note"));
        QVERIFY(action);
        QTRY_VERIFY(action->isEnabled());

        // Report a commit error instead of leaving a headless test in a modal loop.
        bool unexpectedDialog = false;
        QTimer dismissDialog;
        connect(&dismissDialog, &QTimer::timeout, [&] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                unexpectedDialog = true;
                dialog->reject();
            }
        });
        action->trigger();
        QTest::qWait(100);
        auto *fontAction = part.actionCollection()->action(QStringLiteral("annotation_settings_font"));
        QVERIFY(fontAction && fontAction->isEnabled());
        const QString fontList = QStringLiteral("Times New Roman, 宋体, serif");
        bool styleEdited = false;
        QTimer::singleShot(0, &part, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto *font = dialog->findChild<QLineEdit *>(QStringLiteral("latexBodyFont"));
            auto *math = dialog->findChild<QComboBox *>(QStringLiteral("latexMathFont"));
            auto *size = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("latexFontSize"));
            auto *spacing = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("latexLineSpacing"));
            if (!font || !font->completer() || !math || math->currentText() != QStringLiteral("New Computer Modern")
                || !size || !spacing || !font->text().isEmpty() || size->value() != 10.0 || spacing->value() != 1.2) {
                dialog->reject();
                return;
            }
            auto *completer = font->completer();
            completer->setCompletionPrefix(QStringLiteral("Times New Roman, sans-seri"));
            styleEdited = completer->currentCompletion() == QStringLiteral("Times New Roman, sans-serif");
            font->setText(QStringLiteral("\"Times New Roman\"， '宋体', , serif"));
            size->setValue(16.5);
            math->setCurrentText(QStringLiteral("STIX Two Math"));
            spacing->setValue(1.45);
            dialog->accept();
        });
        fontAction->trigger();
        QVERIFY(styleEdited);
        Okular::Settings::self()->config()->reparseConfiguration();
        QCOMPARE(tool.readEntry(QStringLiteral("latexBodyFont"), QString()), fontList);
        QCOMPARE(tool.readEntry(QStringLiteral("latexMathFont"), QString()), QStringLiteral("mathjax-stix2"));
        QCOMPARE(tool.readEntry(QStringLiteral("latexFontSize"), -1.0), 16.5);
        QCOMPARE(tool.readEntry(QStringLiteral("latexLineSpacing"), -1.0), 1.45);
        dismissDialog.start(20);
        auto *viewport = pageView->viewport();
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, viewport->rect().center());
        QTRY_COMPARE(document->page(0)->annotations().size(), 1);
        auto *note = document->page(0)->annotations().first();
        QTRY_VERIFY(unexpectedDialog || note->contents() == editorFixtureSource);
        QVERIFY2(!unexpectedDialog, "Writing the visual editor result opened an error dialog");
        QVERIFY(QFile::exists(note->latexAppearancePdfFileName()));
        QVERIFY(!note->latexEditorData().isEmpty());
        const QString editorData = note->latexEditorData();
        const auto editableState = QJsonDocument::fromJson(editorData.toUtf8()).object();
        QCOMPARE(editableState.value(QStringLiteral("document")).toString(), editorFixtureDocument);
        QCOMPARE(note->latexLayoutWidth(), 120.0);
        const auto typography = editableState.value(QStringLiteral("settings")).toObject();
        QCOMPARE(typography.value(QStringLiteral("bodyFont")).toString(), fontList);
        QCOMPARE(typography.value(QStringLiteral("mathFont")).toString(), QStringLiteral("mathjax-stix2"));
        QCOMPARE(typography.value(QStringLiteral("lineSpacing")).toDouble(), 1.45);
        QCOMPARE(note->latexFontSize(), 16.5);

        // Editing the note again must ignore later changes to the tool defaults.
        tool.writeEntry(QStringLiteral("latexBodyFont"), QStringLiteral("Arial"));
        tool.writeEntry(QStringLiteral("latexMathFont"), QStringLiteral("mathjax-fira"));
        tool.writeEntry(QStringLiteral("latexFontSize"), 24.0);
        tool.writeEntry(QStringLiteral("latexLineSpacing"), 2.0);
        const auto previousAppearance = note->latexAppearancePdfFileName();
        QVERIFY(QMetaObject::invokeMethod(pageView, "openAnnotationWindow", Q_ARG(Okular::Annotation *, note), Q_ARG(int, 0)));
        QTRY_VERIFY(unexpectedDialog || note->latexAppearancePdfFileName() != previousAppearance);
        QVERIFY(!unexpectedDialog);
        QCOMPARE(note->latexEditorData(), editorData);

        const QString saved = m_directory.filePath(QStringLiteral("visual-editor-commit.pdf"));
        QString error;
        QVERIFY2(document->saveChanges(saved, &error), qPrintable(error));
        Okular::Document reopened(nullptr);
        QCOMPARE(reopened.openDocument(saved, QUrl::fromLocalFile(saved), QMimeDatabase().mimeTypeForFile(saved)), Okular::Document::OpenSuccess);
        QCOMPARE(reopened.page(0)->annotations().size(), 1);
        const auto *restored = reopened.page(0)->annotations().first();
        QCOMPARE(restored->contents(), editorFixtureSource);
        QCOMPARE(restored->latexEditorData(), editorData);

        const QImage image = reopened.renderToImage(0, 72, true, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        int redPixels = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                if (color.red() > 180 && color.green() < 80 && color.blue() < 80)
                    ++redPixels;
            }
        }
        QVERIFY2(redPixels > 100, "The editor's PDF appearance did not survive writing and reopening the note");

        // A pre-Vulgar note can have source only. It is not a new note.
        auto *legacy = new Okular::StampAnnotation;
        legacy->setOkularLatex(true);
        legacy->setContents(editorFixtureSource);
        legacy->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.4, 0.2));
        document->addPageAnnotation(0, legacy);
        QVERIFY(QMetaObject::invokeMethod(pageView, "openAnnotationWindow", Q_ARG(Okular::Annotation *, legacy), Q_ARG(int, 0)));
        QTRY_VERIFY(unexpectedDialog || !legacy->latexEditorData().isEmpty());
        QVERIFY(!unexpectedDialog);
        const auto legacySettings = QJsonDocument::fromJson(legacy->latexEditorData().toUtf8()).object().value(QStringLiteral("settings")).toObject();
        QVERIFY(!legacySettings.contains(QStringLiteral("bodyFont")));
        QVERIFY(!legacySettings.contains(QStringLiteral("mathFont")));
        QVERIFY(!legacySettings.contains(QStringLiteral("lineSpacing")));
        QCOMPARE(legacy->latexFontSize(), 10.0);
    }

    void mathJaxAppearanceRoundTrip()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 and MENGSHEE_LATEX_ENGINE=mathjax with the Tauri editor available");
        QCOMPARE(qEnvironmentVariable("MENGSHEE_LATEX_ENGINE"), QStringLiteral("mathjax"));

        const auto logoNote = LatexNoteUtils::renderAppearancePdf(QStringLiteral("\\LaTeX"), Qt::black, 360.0, 18.0);
        QVERIFY2(logoNote.ok && logoNote.errorMessage.isEmpty(), qPrintable(logoNote.errorMessage));
        Okular::Document starterAppearance(nullptr);
        QCOMPARE(starterAppearance.openDocument(logoNote.pdfFileName, QUrl::fromLocalFile(logoNote.pdfFileName), QMimeDatabase().mimeTypeForFile(logoNote.pdfFileName)),
                 Okular::Document::OpenSuccess);
        QCOMPARE(starterAppearance.pages(), 1u);
        QString starterError;
        const QImage starterImage = starterAppearance.renderToImage(0, 72, false, &starterError);
        QVERIFY2(!starterImage.isNull(), qPrintable(starterError));
        int starterInk = 0;
        for (int y = 0; y < starterImage.height(); ++y) {
            for (int x = 0; x < starterImage.width(); ++x) {
                const QColor color = starterImage.pixelColor(x, y);
                if (color.alpha() > 170 && color.lightness() < 160)
                    ++starterInk;
            }
        }
        QVERIFY2(starterInk > 10, "The LaTeX logo appearance is blank");

        const QString source = QStringLiteral("\\textbf{Editable MathJax prose with an inline formula }$\\textcolor{red}{\\frac{1}{2}}$.\n"
                                              "\\[\\textcolor{blue}{\\sum_{n=1}^{4} n}\\]");
        const QString visualDocument = QString::fromUtf8(R"json({"version":1,"value":[
            {"type":"p","children":[{"text":"Editable MathJax prose with an inline formula ","bold":true},
                {"type":"inline_equation","id":"inline-1","display":false,"numbered":false,"texExpression":"\\textcolor{red}{\\frac{1}{2}}","children":[{"text":""}]},
                {"text":"."}]},
            {"type":"p","children":[{"text":""},
                {"type":"inline_equation","id":"display-1","display":true,"numbered":false,"texExpression":"\\textcolor{blue}{\\sum_{n=1}^{4} n}","children":[{"text":""}]},
                {"text":""}]}]})json");
        const QJsonObject settings {{QStringLiteral("bodyFont"), QStringLiteral("Arial")}, {QStringLiteral("mathFont"), QStringLiteral("mathjax-newcm")}};
        const QJsonObject visualState {{QStringLiteral("document"), visualDocument}, {QStringLiteral("settings"), settings}};
        const QString editorData = QString::fromUtf8(QJsonDocument(visualState).toJson(QJsonDocument::Compact));
        constexpr double width = 180.0;
        const auto rendered = LatexNoteUtils::renderAppearancePdf(source, Qt::black, width, 10.0);
        QVERIFY2(rendered.ok && rendered.errorMessage.isEmpty(), qPrintable(rendered.errorMessage));
        QVERIFY(rendered.pdfSizePoints.width() <= width + 2.0);
        const auto narrow = LatexNoteUtils::renderAppearancePdf(source, Qt::black, 60.0, 10.0, editorData);
        QVERIFY2(narrow.ok && narrow.errorMessage.isEmpty(), qPrintable(narrow.errorMessage));
        QVERIFY(narrow.pdfSizePoints.width() <= 62.0);
        QVERIFY(narrow.pdfSizePoints.height() > rendered.pdfSizePoints.height());

        QFile appearanceFile(rendered.pdfFileName);
        QVERIFY(appearanceFile.open(QIODevice::ReadOnly));
        QCOMPARE(appearanceFile.read(5), QByteArray("%PDF-"));
        appearanceFile.close();
        Okular::Document appearance(nullptr);
        QCOMPARE(appearance.openDocument(rendered.pdfFileName, QUrl::fromLocalFile(rendered.pdfFileName), QMimeDatabase().mimeTypeForFile(rendered.pdfFileName)),
                 Okular::Document::OpenSuccess);
        QCOMPARE(appearance.pages(), 1u);
        appearance.requestTextPage(0);
        QTRY_VERIFY(appearance.page(0)->hasTextPage());
        QVERIFY(appearance.page(0)->text().contains(QStringLiteral("Editable MathJax prose")));

        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        auto *note = new Okular::StampAnnotation;
        note->setOkularLatex(true);
        note->setLatexNoteType(Okular::Annotation::LatexNotePlain);
        note->setStampIconName(QStringLiteral("latex-notes"));
        note->setContents(source);
        note->setLatexEditorData(editorData);
        const QString storedEditorData = note->latexEditorData();
        QVERIFY(!storedEditorData.isEmpty());
        note->setLatexLayoutWidth(width);
        note->setLatexAppearancePdfFileName(rendered.pdfFileName);
        note->setBoundingRectangle(Okular::AnnotationFrame::withLocalSize({0.1, 0.1, 0.5, 0.3}, document.pageSizeInPoints(0), 0, rendered.pdfSizePoints));
        document.addPageAnnotation(0, note);

        // Undo takes the same property snapshot as edits from the visual editor.
        document.prepareToModifyAnnotationProperties(note);
        note->setContents(QStringLiteral("Replaced source"));
        QVERIFY(note->latexEditorData().isEmpty());
        document.modifyPageAnnotationProperties(0, note);
        document.undo();
        QCOMPARE(note->contents(), source);
        QCOMPARE(note->latexEditorData(), storedEditorData);
        document.redo();
        QCOMPARE(note->contents(), QStringLiteral("Replaced source"));
        QVERIFY(note->latexEditorData().isEmpty());
        document.undo();

        const QString saved = m_directory.filePath(QStringLiteral("mathjax-note.pdf"));
        QString error;
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        Okular::Document reopened(nullptr);
        QCOMPARE(reopened.openDocument(saved, QUrl::fromLocalFile(saved), QMimeDatabase().mimeTypeForFile(saved)), Okular::Document::OpenSuccess);
        QCOMPARE(reopened.page(0)->annotations().size(), 1);
        const auto *restored = reopened.page(0)->annotations().first();
        QVERIFY(LatexNoteUtils::annotationIsLatex(restored));
        QCOMPARE(restored->contents(), source);
        QCOMPARE(restored->latexLayoutWidth(), width);
        QCOMPARE(restored->latexEditorData(), storedEditorData);

        const QImage image = reopened.renderToImage(0, 144, true, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        bool inlineFormulaVisible = false;
        bool displayFormulaVisible = false;
        for (int y = 0; y < image.height() && !(inlineFormulaVisible && displayFormulaVisible); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                inlineFormulaVisible |= color.red() > 180 && color.green() < 100 && color.blue() < 100;
                displayFormulaVisible |= color.blue() > 180 && color.green() < 100 && color.red() < 100;
            }
        }
        QVERIFY(inlineFormulaVisible);
        QVERIFY(displayFormulaVisible);
    }

    void mathJaxAppearanceRecovers_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QStringList>("visibleText");
        QTest::newRow("unknown-commands")
            << QStringLiteral("Prose before \\mengsheeUnsupportedProse{ProseArgument}.\n"
                              "Math before $\\mengsheeUnsupportedMath{MathArgument}$.\n"
                              "\\[\\textcolor{blue}{\\frac{3}{4}}\\]\n"
                              "Prose after.")
            << QStringList {QStringLiteral("Prose before"), QStringLiteral("\\mengsheeUnsupportedProse{ProseArgument}"),
                            QStringLiteral("Math before"), QStringLiteral("\\mengsheeUnsupportedMath{MathArgument}"),
                            QStringLiteral("Prose after.")};
        QTest::newRow("unmatched-delimiter")
            << QStringLiteral("Malformed $x.\n"
                              "\\[\\textcolor{blue}{\\frac{5}{6}}\\]\n"
                              "Prose after.")
            << QStringList {QStringLiteral("Malformed $"), QStringLiteral("x."), QStringLiteral("Prose after.")};
        QTest::newRow("unmatched-brace")
            << QStringLiteral("Malformed $\\frac{1}{$ then $\\textcolor{blue}{\\frac{7}{8}}$. Prose after.")
            << QStringList {QStringLiteral("\\frac{1}{"), QStringLiteral("then"), QStringLiteral("Prose after.")};
    }

    void mathJaxAppearanceRecovers()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 and MENGSHEE_LATEX_ENGINE=mathjax with the Tauri editor available");
        QCOMPARE(qEnvironmentVariable("MENGSHEE_LATEX_ENGINE"), QStringLiteral("mathjax"));
        QFETCH(QString, source);
        QFETCH(QStringList, visibleText);

        const auto rendered = LatexNoteUtils::renderAppearancePdf(source, Qt::black, 560.0, 14.0);
        QVERIFY2(rendered.ok && rendered.errorMessage.isEmpty(), qPrintable(rendered.errorMessage));
        Okular::Document appearance(nullptr);
        QCOMPARE(appearance.openDocument(rendered.pdfFileName, QUrl::fromLocalFile(rendered.pdfFileName), QMimeDatabase().mimeTypeForFile(rendered.pdfFileName)),
                 Okular::Document::OpenSuccess);
        QCOMPARE(appearance.pages(), 1u);
        appearance.requestTextPage(0);
        QTRY_VERIFY(appearance.page(0)->hasTextPage());
        const QString text = appearance.page(0)->text().simplified();
        for (const QString &expected : visibleText)
            QVERIFY2(text.contains(expected), qPrintable(QStringLiteral("Missing '%1' in the rendered PDF text: %2").arg(expected, text)));

        // The blue fraction in each case follows the malformed input. Its
        // visible pixels verify that recovery also preserves the math artwork.
        QString error;
        const QImage image = appearance.renderToImage(0, 144, false, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        bool fractionVisible = false;
        for (int y = 0; y < image.height() && !fractionVisible; ++y) {
            for (int x = 0; x < image.width() && !fractionVisible; ++x) {
                const QColor color = image.pixelColor(x, y);
                fractionVisible = color.blue() > 180 && color.red() < 100 && color.green() < 100;
            }
        }
        QVERIFY(fractionVisible);
    }

    void mathJaxAppearanceUsesSelectedMathFont()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 and MENGSHEE_LATEX_ENGINE=mathjax with the Tauri editor available");
        QCOMPARE(qEnvironmentVariable("MENGSHEE_LATEX_ENGINE"), QStringLiteral("mathjax"));

        // A default-only SDK deployment still preserves the selected font in
        // the editable model. Compare the actual glyphs in the PDF instead.
        const QString source = QStringLiteral("\\[Ax^2 + \\sqrt{y} = \\alpha\\]");
        QList<QImage> images;
        for (const QString &font : {QString(), QStringLiteral("mathjax-newcm"), QStringLiteral("mathjax-fira")}) {
            QJsonObject settings;
            if (!font.isEmpty())
                settings.insert(QStringLiteral("mathFont"), font);
            const QString editorData = QString::fromUtf8(QJsonDocument(QJsonObject {{QStringLiteral("settings"), settings}}).toJson(QJsonDocument::Compact));
            const auto rendered = LatexNoteUtils::renderAppearancePdf(source, Qt::black, 240.0, 18.0, editorData);
            QVERIFY2(rendered.ok && rendered.errorMessage.isEmpty(), qPrintable(rendered.errorMessage));
            Okular::Document appearance(nullptr);
            QCOMPARE(appearance.openDocument(rendered.pdfFileName, QUrl::fromLocalFile(rendered.pdfFileName), QMimeDatabase().mimeTypeForFile(rendered.pdfFileName)),
                     Okular::Document::OpenSuccess);
            QCOMPARE(appearance.pages(), 1u);
            QString error;
            images.append(appearance.renderToImage(0, 144, false, &error));
            QVERIFY2(!images.last().isNull(), qPrintable(error));
        }
        QCOMPARE(images.at(0), images.at(1));
        QVERIFY2(images.at(0) != images.at(2), "Fira Math was rendered with the default math font");
    }

    void mathFontInNoteAppearance_data()
    {
        QTest::addColumn<bool>("sourceOnly");
        QTest::newRow("vulgar") << false;
        QTest::newRow("legacy-source") << true;
    }

    void mathFontInNoteAppearance()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 to exercise the Vulgar renderer");
        QFETCH(bool, sourceOnly);
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, QSizeF(72, 72), 0));
        auto *note = new Okular::StampAnnotation;
        note->setOkularLatex(true);
        note->setLatexNoteType(Okular::Annotation::LatexNotePlain);
        note->setStampIconName(QStringLiteral("latex-notes"));
        note->setContents(editorFixtureSource);
        note->setLatexLayoutWidth(360.0);
        note->setLatexFontSize(16.0);
        note->setLatexPadding(0.0);
        note->setLatexTextColor(Qt::black);
        note->style().setWidth(0);
        auto rich = QJsonDocument::fromJson(editorFixtureDocument.toUtf8()).object();
        QJsonObject typography {{QStringLiteral("mathFont"), QStringLiteral("mathjax-stix2")}, {QStringLiteral("bodyFont"), QStringLiteral("Arial")},
                                {QStringLiteral("bodyPt"), 16.0}, {QStringLiteral("mathPt"), 22.0}};
        if (!sourceOnly) {
            // An older copy in settings must not mask the document's actual font.
            rich.insert(QStringLiteral("typography"), typography);
            const QJsonObject settings {{QStringLiteral("mathFont"), QStringLiteral("mathjax-newcm")}, {QStringLiteral("lineSpacing"), 1.5}};
            const QJsonObject model {{QStringLiteral("document"), QString::fromUtf8(QJsonDocument(rich).toJson(QJsonDocument::Compact))},
                                     {QStringLiteral("settings"), settings}};
            note->setLatexEditorData(QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact)));
        }
        const auto previous = note->latexEditorData();
        const auto rendered = LatexNoteUtils::renderAppearancePdf(note->contents(), Qt::black, 360, 16, previous);
        QVERIFY2(rendered.ok && rendered.errorMessage.isEmpty(), qPrintable(rendered.errorMessage));
        note->setLatexAppearancePdfFileName(rendered.pdfFileName);
        note->setBoundingRectangle(Okular::AnnotationFrame::withLocalSize({0.1, 0.1, 0.7, 0.3}, document.pageSizeInPoints(0), 0, rendered.pdfSizePoints));
        document.addPageAnnotation(0, note);
        const QImage before = document.renderToImage(0, 144, true);
        QVERIFY(!before.isNull());

        AnnotationPopup popup(&document, AnnotationPopup::SingleAnnotationMode);
        popup.addAnnotation(note, 0);
        QMenu menu;
        popup.addActionsToMenu(&menu);
        QAction *properties = nullptr;
        for (QAction *action : menu.actions()) {
            if (action->text().remove(QLatin1Char('&')) == QLatin1String("Properties"))
                properties = action;
        }
        QVERIFY(properties);
        bool applied = false;
        QTimer::singleShot(0, &menu, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto closeDialog = qScopeGuard([dialog] { dialog->reject(); });
            auto *math = dialog->findChild<QComboBox *>(QStringLiteral("latexMathFont"));
            QVERIFY(math);
            QCOMPARE(math->currentText(), sourceOnly ? QStringLiteral("New Computer Modern") : QStringLiteral("STIX Two Math"));
            math->setCurrentText(QStringLiteral("Fira Math"));
            applied = QMetaObject::invokeMethod(dialog, "slotapply", Qt::DirectConnection);
        });
        properties->trigger();
        QVERIFY(applied);
        QTRY_VERIFY_WITH_TIMEOUT(note->latexAppearancePdfFileName() != rendered.pdfFileName, 30000);
        QCOMPARE(note->contents(), editorFixtureSource);
        QCOMPARE(note->latexLayoutWidth(), 360.0);
        const auto edited = note->latexEditorData();
        const auto stored = QJsonDocument::fromJson(edited.toUtf8()).object();
        const auto settings = stored.value(QStringLiteral("settings")).toObject();
        QCOMPARE(settings.value(QStringLiteral("mathFont")).toString(), QStringLiteral("mathjax-fira"));
        if (sourceOnly) {
            QVERIFY(!stored.contains(QStringLiteral("document")));
        } else {
            QCOMPARE(settings.value(QStringLiteral("lineSpacing")).toDouble(), 1.5);
            typography.insert(QStringLiteral("mathFont"), QStringLiteral("mathjax-fira"));
            rich.insert(QStringLiteral("typography"), typography);
            QCOMPARE(QJsonDocument::fromJson(stored.value(QStringLiteral("document")).toString().toUtf8()).object(), rich);
        }
        const QImage after = document.renderToImage(0, 144, true);
        QVERIFY(!after.isNull() && before != after);
        document.undo();
        QCOMPARE(note->latexEditorData(), previous);
        QCOMPARE(document.renderToImage(0, 144, true), before);
        document.redo();
        QCOMPARE(note->latexEditorData(), edited);
        QCOMPARE(document.renderToImage(0, 144, true), after);

        const QString saved = m_directory.filePath(QStringLiteral("math-font-%1.pdf").arg(sourceOnly));
        QString error;
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        Okular::Document reopened(nullptr);
        QCOMPARE(reopened.openDocument(saved, QUrl::fromLocalFile(saved), QMimeDatabase().mimeTypeForFile(saved)), Okular::Document::OpenSuccess);
        QCOMPARE(reopened.page(0)->annotations().size(), 1);
        QCOMPARE(reopened.page(0)->annotations().first()->latexEditorData(), edited);
        QCOMPARE(reopened.renderToImage(0, 144, true), after);
    }

    void mathJaxBlockStyleUsesInnerPdfWidth()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 and MENGSHEE_LATEX_ENGINE=mathjax with the Tauri editor available");
        QCOMPARE(qEnvironmentVariable("MENGSHEE_LATEX_ENGINE"), QStringLiteral("mathjax"));

        const QString document = QString::fromUtf8(R"json({"version":1,"value":[
            {"type":"p","children":[{"text":"Tall"}]},
            {"type":"p","children":[{"text":""},
                {"type":"inline_equation","id":"fira-fraction","display":false,"numbered":false,"texExpression":"\\frac{7}{8}","children":[{"text":""}]},
                {"text":""}]}]})json");
        const QJsonObject settings {{QStringLiteral("layoutWidthPt"), 425}, {QStringLiteral("paddingPt"), 12.75},
                                    {QStringLiteral("borderWidthPt"), 4}, {QStringLiteral("borderColor"), QStringLiteral("#b02020")},
                                    {QStringLiteral("fontSize"), 112}, {QStringLiteral("bodyFont"), QStringLiteral("Mengshee Missing Font, monospace")},
                                    {QStringLiteral("mathFont"), QStringLiteral("mathjax-fira")}, {QStringLiteral("mathFontSize"), 32}};
        const QString editorData = QString::fromUtf8(QJsonDocument(QJsonObject {{QStringLiteral("document"), document}, {QStringLiteral("settings"), settings}}).toJson(QJsonDocument::Compact));
        const QString source = QStringLiteral("Fallback source for the saved note");
        constexpr double innerWidth = 318.375;
        const auto large = LatexNoteUtils::renderAppearancePdf(source, Qt::black, innerWidth, 112.0, editorData);
        QVERIFY2(large.ok && large.errorMessage.isEmpty(), qPrintable(large.errorMessage));
        // The annotation paints its own padding and border. Only the inner
        // width belongs to the appearance PDF, subject to WebView2 rounding.
        QVERIFY2(qAbs(large.pdfSizePoints.width() - innerWidth) <= 0.75, qPrintable(QString::number(large.pdfSizePoints.width())));

        const auto smaller = LatexNoteUtils::renderAppearancePdf(source, Qt::black, innerWidth, 72.0, editorData);
        QVERIFY2(smaller.ok && smaller.errorMessage.isEmpty(), qPrintable(smaller.errorMessage));
        QVERIFY(large.pdfSizePoints.height() > smaller.pdfSizePoints.height() + 35.0);

        Okular::Document appearance(nullptr);
        QCOMPARE(appearance.openDocument(large.pdfFileName, QUrl::fromLocalFile(large.pdfFileName), QMimeDatabase().mimeTypeForFile(large.pdfFileName)),
                 Okular::Document::OpenSuccess);
        QCOMPARE(appearance.pages(), 1u);
        appearance.requestTextPage(0);
        QTRY_VERIFY(appearance.page(0)->hasTextPage());
        QVERIFY(appearance.page(0)->text().contains(QStringLiteral("Tall")));
        QVERIFY(!appearance.page(0)->text().contains(source));
    }

    void mathJaxBlockAppearanceUsesMeasuredHeight()
    {
        if (qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") != 1)
            QSKIP("Set MENGSHEE_TEST_MATHJAX=1 and MENGSHEE_LATEX_ENGINE=mathjax with the Tauri editor available");
        QCOMPARE(qEnvironmentVariable("MENGSHEE_LATEX_ENGINE"), QStringLiteral("mathjax"));

        const QJsonObject settings {{QStringLiteral("paddingPt"), 3}, {QStringLiteral("borderWidthPt"), 1},
                                    {QStringLiteral("borderColor"), QStringLiteral("#ff0000")}, {QStringLiteral("fillColor"), QStringLiteral("#ffff00")}};
        const QString editorData = QString::fromUtf8(QJsonDocument(QJsonObject {{QStringLiteral("settings"), settings}}).toJson(QJsonDocument::Compact));
        const QString source = QStringLiteral("\\(\\LaTeX\\)");
        const auto appearance = LatexNoteUtils::renderAppearancePdf(source, Qt::black, 135., 10., editorData);
        QVERIFY2(appearance.ok && appearance.errorMessage.isEmpty(), qPrintable(appearance.errorMessage));
        // Vulgar's SVG editor measures this 10 pt logo at 14 pt. The 3 pt
        // padding on each side belongs to the annotation, outside the PDF.
        QVERIFY2(qAbs(appearance.pdfSizePoints.height() - 14.) <= 0.75, qPrintable(QString::number(appearance.pdfSizePoints.height())));
        const auto unframed = LatexNoteUtils::renderAppearancePdf(source, Qt::black, 135., 10.);
        QVERIFY2(unframed.ok && unframed.errorMessage.isEmpty(), qPrintable(unframed.errorMessage));
        QCOMPARE(appearance.pdfSizePoints, unframed.pdfSizePoints);
    }

    void renderedFilesAreImmutable()
    {
        if (qEnvironmentVariableIntValue("OKULAR_TEST_LATEX_ASYNC") != 1)
            QSKIP("Set OKULAR_TEST_LATEX_ASYNC=1 to use the installed StemTeX backend");
        const auto first = render(QStringLiteral("immutable output"), 200);
        QVERIFY2(first.ok && first.errorMessage.isEmpty(), qPrintable(first.errorMessage));
        QFile file(first.pdfFileName);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        file.close();
        const auto second = render(QStringLiteral("immutable output"), 200);
        QVERIFY2(second.ok && second.errorMessage.isEmpty(), qPrintable(second.errorMessage));
        QVERIFY(first.pdfFileName != second.pdfFileName);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }

    void trailingBreakHeight_data()
    {
        QTest::addColumn<double>("width");
        for (double width : {198.3, 360.0, 500.0})
            QTest::newRow(qPrintable(QString::number(width))) << width;
    }

    void trailingBreakHeight()
    {
        const bool vulgar = qEnvironmentVariable("MENGSHEE_LATEX_ENGINE") == QStringLiteral("mathjax");
        if (qEnvironmentVariableIntValue("OKULAR_TEST_LATEX_ASYNC") != 1 && !(vulgar && qEnvironmentVariableIntValue("MENGSHEE_TEST_MATHJAX") == 1))
            QSKIP("Enable the installed LaTeX backend tests");
        QFETCH(double, width);
        const QString plain = QStringLiteral("about abandon abuse");
        const auto baseline = render(plain, width);
        QVERIFY2(baseline.ok && baseline.errorMessage.isEmpty(), qPrintable(baseline.errorMessage));
        QVERIFY2(!baseline.warning.isValid(), qPrintable(baseline.warningMessage));
        // A final break ends the current paragraph. Vulgar preserves a
        // space-only paragraph between two breaks at 10 pt x 1.2 leading.
        const double blankLine = vulgar ? 12. : 0.;
        const QPair<QString, double> cases[] = {
            {QStringLiteral("\\\\"), 0.},
            {QStringLiteral("\n"), 0.},
            {QStringLiteral("\\\\   \n"), blankLine},
            {QStringLiteral("\n  \n"), blankLine},
        };
        for (const auto &[suffix, extraHeight] : cases) {
            const auto result = render(plain + suffix, width);
            QVERIFY2(result.ok && result.errorMessage.isEmpty(), qPrintable(result.errorMessage));
            QVERIFY2(!result.warning.isValid(), qPrintable(result.warningMessage));
            QCOMPARE(result.pdfSizePoints.width(), baseline.pdfSizePoints.width());
            // The two PDF page heights are stored independently as floats.
            const double delta = result.pdfSizePoints.height() - baseline.pdfSizePoints.height();
            QVERIFY2(qAbs(delta - extraHeight) < 0.01, qPrintable(QStringLiteral("Height delta %1 pt, expected %2 pt").arg(delta, 0, 'g', 12).arg(extraHeight)));
        }
    }

    void frameMatchesAppearance_data()
    {
        QTest::addColumn<QSizeF>("dpi");
        QTest::addColumn<int>("rotation");
        for (const QSizeF &dpi : {QSizeF(72, 72), QSizeF(96, 96), QSizeF(144, 144), QSizeF(96, 120)}) {
            for (int rotation : {0, 1})
                QTest::newRow(qPrintable(QStringLiteral("dpi-%1-%2-rotation-%3").arg(dpi.width()).arg(dpi.height()).arg(rotation))) << dpi << rotation;
        }
    }

    void frameMatchesAppearance()
    {
        if (qEnvironmentVariableIntValue("OKULAR_TEST_LATEX_ASYNC") != 1)
            QSKIP("Set OKULAR_TEST_LATEX_ASYNC=1 to use the installed StemTeX backend");
        QFETCH(QSizeF, dpi);
        QFETCH(int, rotation);
        Okular::Document document(nullptr);
        QVERIFY(openFixture(document, dpi, 0));
        const QString source = QStringLiteral("about abandon abuse");
        const double width = 240.0;
        const auto rendered = render(source, width);
        QVERIFY2(rendered.ok && rendered.errorMessage.isEmpty(), qPrintable(rendered.errorMessage));
        QVERIFY2(!rendered.warning.isValid(), qPrintable(rendered.warningMessage));
        const QSizeF expected = Okular::LatexNoteGeometry::visualSizeForContent(rendered.pdfSizePoints, width, 3.0);
        auto *note = new Okular::StampAnnotation;
        note->setBoundingRectangle(Okular::NormalizedRect(0.2, 0.2, 0.7, 0.7));
        note->setContents(source);
        note->setOkularLatex(true);
        note->setLatexNoteType(Okular::Annotation::LatexNoteBoxed);
        note->setLatexPadding(3.0);
        note->setLatexFontSize(10.0);
        note->style().setWidth(1.0);
        document.addPageAnnotation(0, note);
        // Edit the same stored annotation after rotating the view. Inserting
        // into an already rotated view would also rotate the annotation itself.
        document.setRotation(rotation);
        QVERIFY(LatexNoteUtils::updateLatexStampAnnotationAppearance(nullptr, &document, 0, note, Qt::black, Qt::yellow, Qt::red, width, true));
        const auto actual = Okular::AnnotationFrame::localSize(note->boundingRectangle(), document.pageSizeInPoints(0), 0);
        QVERIFY2(qAbs(actual.width() - expected.width()) < 0.02, qPrintable(QStringLiteral("Actual width %1; expected %2").arg(actual.width()).arg(expected.width())));
        QVERIFY2(qAbs(actual.height() - expected.height()) < 0.02, qPrintable(QStringLiteral("Actual height %1; expected %2").arg(actual.height()).arg(expected.height())));
        QCOMPARE(note->latexLayoutWidth(), width);
        QVERIFY(qAbs(note->boundingRectangle().left - 0.2) < 1e-6);
        QVERIFY(qAbs(note->boundingRectangle().top - 0.2) < 1e-6);
        // Check the stored PDF appearance in its native orientation. The
        // legacy and unified image-export paths have different view-rotation
        // behavior; neither should affect the annotation we just updated.
        document.setRotation(0);
        QString error;
        const QImage image = document.renderToImage(0, 72, true, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QRect border;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                if (color.red() > 180 && color.green() < 80 && color.blue() < 80)
                    border |= QRect(x, y, 1, 1);
            }
        }
        QVERIFY2(!border.isEmpty(), "The rendered annotation has no visible red frame");
        const QSizeF painted(border.size());
        QVERIFY2(qAbs(painted.width() - expected.width()) < 3.0,
                 qPrintable(QStringLiteral("Painted %1x%2; expected %3x%4; image %5x%6")
                     .arg(painted.width()).arg(painted.height()).arg(expected.width()).arg(expected.height()).arg(image.width()).arg(image.height())));
        QVERIFY2(qAbs(painted.height() - expected.height()) < 3.0,
                 qPrintable(QStringLiteral("Painted height %1; expected %2").arg(painted.height()).arg(expected.height())));
    }
};

int main(int argc, char **argv)
{
    // Never create visible windows or use the user's screen.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    const auto arguments = app.arguments();
    if (arguments.size() == 3 && arguments.at(1) == QLatin1String("--latex-render")) {
        return runEditorFixture(arguments.at(2), false);
    }
    if ((arguments.size() == 3 || (arguments.size() == 5 && arguments.at(3) == QLatin1String("--parent-hwnd"))) && arguments.at(1) == QLatin1String("--latex-editor")) {
        return runEditorFixture(arguments.at(2), true);
    }
    LatexNoteSizeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "latexnotesizetest.moc"
