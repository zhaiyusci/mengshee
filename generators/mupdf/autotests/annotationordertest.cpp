// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../../part/annotationpopup.h"
#include "../../../part/pageview.h"
#include "../../../part/part.h"
#include "settings.h"
#include <QMenu>
#include <QMimeDatabase>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <core/annotations.h>
#include <core/document.h>
#include <core/page.h>

namespace Okular
{
class PartTest : public QObject
{
    Q_OBJECT
    using Order = Document::AnnotationOrder;
    QTemporaryDir m_dir;
    QString m_blank;

    static bool open(Document &document, const QString &file)
    {
        return document.openDocument(file, QUrl::fromLocalFile(file), QMimeDatabase().mimeTypeForName(QStringLiteral("application/pdf"))) == Document::OpenSuccess;
    }

    static GeomAnnotation *square(Document &document, const QColor &color)
    {
        auto *annotation = new GeomAnnotation;
        annotation->setGeometricalType(GeomAnnotation::InscribedSquare);
        annotation->setGeometricalInnerColor(color);
        annotation->setContents(color.name());
        annotation->style().setColor(color);
        annotation->setBoundingRectangle({.15, .15, .85, .85});
        document.addPageAnnotation(0, annotation);
        return annotation;
    }

    static HighlightAnnotation *markup(Document &document, HighlightAnnotation::HighlightType type)
    {
        auto *annotation = new HighlightAnnotation;
        annotation->setHighlightType(type);
        annotation->setBoundingRectangle({.2, .4, .8, .6});
        HighlightAnnotation::Quad quad;
        quad.setPoint({.2, .6}, 0);
        quad.setPoint({.8, .6}, 1);
        quad.setPoint({.8, .4}, 2);
        quad.setPoint({.2, .4}, 3);
        annotation->highlightQuads().append(quad);
        annotation->style().setColor(Qt::yellow);
        document.addPageAnnotation(0, annotation);
        return annotation;
    }

    static TextAnnotation *note(Document &document, TextAnnotation::TextType type = TextAnnotation::InPlace)
    {
        auto *annotation = new TextAnnotation;
        annotation->setTextType(type);
        annotation->setBoundingRectangle(type == TextAnnotation::Linked ? NormalizedRect(.03, .03, .1, .1) : NormalizedRect(.25, .25, .75, .75));
        annotation->setContents(QStringLiteral("Note"));
        annotation->setTextFontPointSize(12);
        annotation->style().setColor(Qt::green);
        document.addPageAnnotation(0, annotation);
        return annotation;
    }

    static void checkStack(Document &document, const QList<Annotation *> &bottomFirst)
    {
        const auto *page = document.page(0);
        QCOMPARE(page->annotations(), bottomFirst);
        const auto hits = page->objectRects(ObjectRect::OAnnotation, .5, .5, 300, 300);
        QCOMPARE(hits.size(), bottomFirst.size());
        for (int i = 0; i < hits.size(); ++i) {
            QCOMPARE(hits.at(i)->object(), bottomFirst.at(bottomFirst.size() - 1 - i));
        }
        QCOMPARE(page->objectRect(ObjectRect::OAnnotation, .5, .5, 300, 300), hits.constFirst());
    }

    static void checkColor(Document &document, const QColor &color)
    {
        QString error;
        const QImage image = document.renderToImage(0, 72, true, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.pixelColor(image.width() / 2, image.height() / 2).name(), color.name());
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
        Settings::instance(m_dir.filePath(QStringLiteral("annotation-order-rc")));
        m_blank = m_dir.filePath(QStringLiteral("empty.pdf"));
        QPdfWriter writer(m_blank);
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(300, 300), QPageSize::Point));
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.fillRect(0, 0, 300, 300, Qt::white);
    }

    void insertionAndDeletion()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *red = square(document, Qt::red);
        auto *blue = square(document, Qt::blue);
        auto *yellow = markup(document, HighlightAnnotation::Highlight);
        checkStack(document, {yellow, red, blue});
        checkColor(document, Qt::blue);
        document.undo();
        checkStack(document, {red, blue});
        document.redo();
        checkStack(document, {yellow, red, blue});

        auto *underline = markup(document, HighlightAnnotation::Underline);
        auto *strike = markup(document, HighlightAnnotation::StrikeOut);
        auto *wave = markup(document, HighlightAnnotation::Squiggly);
        auto *another = markup(document, HighlightAnnotation::Highlight);
        checkStack(document, {another, yellow, underline, strike, wave, red, blue});

        QVERIFY(document.reorderPageAnnotation(0, yellow, Order::BringForward));
        const QList<Annotation *> expected{another, underline, yellow, strike, wave, red, blue};
        checkStack(document, expected);
        document.removePageAnnotation(0, yellow);
        document.undo();
        checkStack(document, expected);
        document.redo();
        checkStack(document, {another, underline, strike, wave, red, blue});
        document.undo();
        document.removePageAnnotations(0, {red, another, underline, yellow});
        checkStack(document, {strike, wave, blue});
        document.undo();
        checkStack(document, expected);
        document.redo();
        document.undo();
        checkStack(document, expected);
    }

    void notesAboveTextMarkup()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *first = note(document);
        auto *strike = markup(document, HighlightAnnotation::StrikeOut);
        checkStack(document, {strike, first});
        auto *red = square(document, Qt::red);
        auto *second = note(document);
        auto *blue = square(document, Qt::blue);
        auto *underline = markup(document, HighlightAnnotation::Underline);
        auto *highlight = markup(document, HighlightAnnotation::Highlight);
        auto *wave = markup(document, HighlightAnnotation::Squiggly);
        const QList<Annotation *> expected{highlight, strike, underline, wave, red, blue, first, second};
        checkStack(document, expected);
        document.undo();
        checkStack(document, {highlight, strike, underline, red, blue, first, second});
        document.redo();
        checkStack(document, expected);
        document.removePageAnnotations(0, {first, underline, blue});
        document.undo();
        checkStack(document, expected);

        QStringList names;
        for (auto *annotation : expected)
            names.append(annotation->uniqueName());
        const QString path = m_dir.filePath(QStringLiteral("notes-above-markup.pdf"));
        QString error;
        QVERIFY2(document.saveChanges(path, &error), qPrintable(error));
        document.closeDocument();
        QVERIFY(open(document, path));
        QList<Annotation *> reopened;
        for (const auto &name : names)
            reopened.append(document.page(0)->annotation(name));
        checkStack(document, reopened);

        // A deliberate override survives further insertions and undo.
        auto *raised = reopened.at(1);
        QVERIFY(document.reorderPageAnnotation(0, raised, Order::BringToFront));
        reopened.move(1, reopened.size() - 1);
        auto *extra = markup(document, HighlightAnnotation::StrikeOut);
        reopened.insert(3, extra);
        checkStack(document, reopened);
        document.removePageAnnotation(0, raised);
        document.undo();
        checkStack(document, reopened);
    }

    void actionsAndUndo()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *red = square(document, Qt::red);
        QVERIFY(!document.canReorderPageAnnotation(0, red, Order::SendToBack));
        auto *green = square(document, Qt::green);
        auto *blue = square(document, Qt::blue);
        checkColor(document, Qt::blue);
        QVERIFY(!document.reorderPageAnnotation(0, blue, Order::BringForward));
        QVERIFY(!document.reorderPageAnnotation(0, red, Order::SendBackward));
        QVERIFY(!document.reorderPageAnnotation(1, blue, Order::SendToBack));
        GeomAnnotation detached;
        QVERIFY(!document.reorderPageAnnotation(0, &detached, Order::BringToFront));
        document.setAnnotationEditingEnabled(false);
        QVERIFY(!document.reorderPageAnnotation(0, red, Order::BringToFront));
        document.setAnnotationEditingEnabled(true);

        AnnotationPopup popup(&document, AnnotationPopup::MultiAnnotationMode);
        popup.addAnnotation(blue, 0);
        popup.addAnnotation(red, 0);
        QMenu menu;
        popup.addActionsToMenu(&menu);
        const auto submenus = menu.findChildren<QMenu *>(QStringLiteral("annotation_arrange"));
        QCOMPARE(submenus.size(), 2);
        QCOMPARE(submenus.at(0)->actions().size(), 4);
        QVERIFY(!submenus.at(0)->actions().first()->isEnabled());
        QVERIFY(!submenus.at(1)->actions().last()->isEnabled());
        submenus.at(1)->actions().first()->trigger();
        checkStack(document, {green, blue, red});
        checkColor(document, Qt::red);
        document.undo();
        checkStack(document, {red, green, blue});
        checkColor(document, Qt::blue);
        document.redo();
        checkColor(document, Qt::red);
        QVERIFY(document.reorderPageAnnotation(0, red, Order::SendBackward));
        checkStack(document, {green, red, blue});
        QVERIFY(document.reorderPageAnnotation(0, red, Order::BringForward));
        checkStack(document, {green, blue, red});
        QVERIFY(document.reorderPageAnnotation(0, red, Order::SendToBack));
        checkStack(document, {red, green, blue});
        document.translatePageAnnotation(0, red, {.01, 0});
        document.adjustPageAnnotation(0, red, {.02, 0}, {0, .02});
        document.prepareToModifyAnnotationProperties(red);
        red->style().setWidth(2);
        document.modifyPageAnnotationProperties(0, red);
        checkStack(document, {red, green, blue});
        document.removePageAnnotation(0, red);
        document.undo();
        checkStack(document, {red, green, blue});
        checkColor(document, Qt::blue);
    }

    void nativeOutput()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *red = square(document, Qt::red);
        auto *blue = square(document, Qt::blue);
        checkColor(document, Qt::blue);
        QVERIFY(document.reorderPageAnnotation(0, red, Order::BringToFront));
        document.removePageAnnotation(0, blue);
        document.undo();
        checkStack(document, {blue, red});
        checkColor(document, Qt::red);

        const auto printed = m_dir.filePath(QStringLiteral("printed.pdf"));
        QPrinter printer;
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(printed);
        printer.setResolution(72);
        QCOMPARE(document.print(printer), Document::NoPrintError);
        const auto flat = m_dir.filePath(QStringLiteral("flat.pdf"));
        int flattened = 0;
        QString error;
        QVERIFY2(document.exportFlattenedPdf(flat, &error, &flattened), qPrintable(error));
        QCOMPARE(flattened, 2);
        for (const auto &file : {printed, flat}) {
            Document output(nullptr);
            QVERIFY(open(output, file));
            QVERIFY(output.page(0)->annotations().isEmpty());
            checkColor(output, Qt::red);
        }

        const auto saved = m_dir.filePath(QStringLiteral("saved.pdf"));
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        QVERIFY(document.swapBackingFile(saved, QUrl::fromLocalFile(saved)));
        checkColor(document, Qt::red);
        document.undo();
        checkColor(document, Qt::blue);
        document.redo();
        checkColor(document, Qt::red);
        document.closeDocument();
        QVERIFY(open(document, saved));
        const auto list = document.page(0)->annotations();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.constFirst()->contents(), QColor(Qt::blue).name());
        QCOMPARE(list.constLast()->contents(), QColor(Qt::red).name());
        checkStack(document, list);
        checkColor(document, Qt::red);
    }

    void editedHighlightSurvivesReopen()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        square(document, Qt::blue);
        auto *yellow = markup(document, HighlightAnnotation::Highlight);
        QVERIFY(document.reorderPageAnnotation(0, yellow, Order::BringToFront));
        const QString id = yellow->uniqueName();
        const auto file = m_dir.filePath(QStringLiteral("highlight.pdf"));
        QString error;
        QVERIFY2(document.saveChanges(file, &error), qPrintable(error));
        document.closeDocument();
        QVERIFY(open(document, file));
        const auto ordered = document.page(0)->annotations();
        QCOMPARE(ordered.size(), 2);
        QCOMPARE(ordered.last()->uniqueName(), id);
        checkStack(document, ordered);
        document.removePageAnnotation(0, ordered.last());
        document.undo();
        checkStack(document, ordered);
    }

    void interleavedLink()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *red = square(document, Qt::red);
        QString error;
        const PdfLinkAppearance label{PdfLinkAppearance::NoteLabel, QStringLiteral("Link")};
        QVERIFY2(document.createInternalLink(1, .3, .4, .7, .6, {}, 1, 0, 0, &error, label), qPrintable(error));
        const auto before = document.renderToImage(0, 72, true);
        QVERIFY(!before.isNull());
        QVERIFY(before.pixelColor(before.rect().center()) != QColor(Qt::red));
        const auto *link = document.page(0)->objectRect(ObjectRect::Action, .5, .5, 300, 300);
        QVERIFY(link);
        document.removePageAnnotation(0, red);
        document.undo();
        QCOMPARE(document.renderToImage(0, 72, true), before);
        auto *yellow = markup(document, HighlightAnnotation::Highlight);
        checkStack(document, {yellow, red});
        QCOMPARE(document.renderToImage(0, 72, true), before);
        QVERIFY(document.reorderPageAnnotation(0, yellow, Order::BringToFront));
        document.undo();
        QCOMPARE(document.renderToImage(0, 72, true), before);
        QCOMPARE(document.page(0)->objectRect(ObjectRect::Action, .5, .5, 300, 300), link);

        // The link is below the blue square in the PDF, but absent from the
        // annotation list. Inserting a shape below a note must not expose it.
        auto *blue = square(document, Qt::blue);
        auto *sticky = note(document, TextAnnotation::Linked);
        checkColor(document, Qt::blue);
        auto *corner = new GeomAnnotation;
        corner->setGeometricalType(GeomAnnotation::InscribedSquare);
        corner->setBoundingRectangle({.8, .8, .9, .9});
        corner->style().setColor(Qt::red);
        document.addPageAnnotation(0, corner);
        const QList<Annotation *> expected{yellow, red, blue, corner, sticky};
        QCOMPARE(document.page(0)->annotations(), expected);
        checkColor(document, Qt::blue);
        document.undo();
        document.redo();
        QCOMPARE(document.page(0)->annotations(), expected);
        checkColor(document, Qt::blue);
    }

    void deleteAcrossSave()
    {
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *red = square(document, Qt::red);
        auto *blue = square(document, Qt::blue);
        auto *yellow = markup(document, HighlightAnnotation::Highlight);
        QVERIFY(document.reorderPageAnnotation(0, yellow, Order::BringForward));
        const auto redId = red->uniqueName(), blueId = blue->uniqueName(), yellowId = yellow->uniqueName();
        document.removePageAnnotations(0, {yellow, red});
        const auto deleted = m_dir.filePath(QStringLiteral("deleted.pdf"));
        QString error;
        QVERIFY2(document.saveChanges(deleted, &error), qPrintable(error));
        QVERIFY(document.swapBackingFile(deleted, QUrl::fromLocalFile(deleted)));
        document.undo();
        const auto *page = document.page(0);
        checkStack(document, {page->annotation(redId), page->annotation(yellowId), page->annotation(blueId)});
        document.undo();
        checkStack(document, {page->annotation(yellowId), page->annotation(redId), page->annotation(blueId)});
        document.undo();
        checkStack(document, {page->annotation(redId), page->annotation(blueId)});
        document.redo();
        document.redo();

        const auto restored = m_dir.filePath(QStringLiteral("restored.pdf"));
        QVERIFY2(document.saveChanges(restored, &error), qPrintable(error));
        QVERIFY(document.swapBackingFile(restored, QUrl::fromLocalFile(restored)));
        page = document.page(0);
        document.redo();
        checkStack(document, {page->annotation(blueId)});
        document.undo();
        checkStack(document, {page->annotation(redId), page->annotation(yellowId), page->annotation(blueId)});
    }

    void unnamedAnnotations()
    {
        // Imported annotations are allowed to omit the optional PDF name /NM.
        const auto file = m_dir.filePath(QStringLiteral("unnamed.pdf"));
        const auto saved = m_dir.filePath(QStringLiteral("reordered.pdf"));
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        square(document, Qt::red);
        square(document, Qt::blue);
        QString error;
        QVERIFY2(document.saveChanges(file, &error), qPrintable(error));
        document.closeDocument();
        QFile pdf(file);
        QVERIFY(pdf.open(QIODevice::ReadWrite));
        auto bytes = pdf.readAll();
        // Substitute an unknown key of the same size so the xref stays valid.
        QVERIFY(bytes.contains("/NM"));
        bytes.replace("/NM", "/XX");
        QVERIFY(pdf.seek(0));
        QCOMPARE(pdf.write(bytes), bytes.size());
        pdf.close();
        QVERIFY(open(document, file));
        auto *red = document.page(0)->annotations().constFirst();
        QVERIFY(document.reorderPageAnnotation(0, red, Order::BringToFront));
        checkColor(document, Qt::red);
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        QVERIFY(document.swapBackingFile(saved, QUrl::fromLocalFile(saved)));
        document.undo();
        checkColor(document, Qt::blue);
        document.redo();
        checkColor(document, Qt::red);
    }

    void stampAppearance_data()
    {
        QTest::addColumn<bool>("latex");
        QTest::addColumn<bool>("imageNote");
        QTest::newRow("stamp") << false << false;
        QTest::newRow("image-note") << false << true;
        QTest::newRow("latex-vector") << true << false;
    }

    void stampAppearance()
    {
        QFETCH(bool, latex);
        QFETCH(bool, imageNote);
        Document document(nullptr);
        QVERIFY(open(document, m_blank));
        auto *stamp = new StampAnnotation;
        stamp->setBoundingRectangle({.2, .2, .8, .8});
        {
            QTemporaryDir source;
            if (latex) {
                const auto path = source.filePath(QStringLiteral("appearance.pdf"));
                QPdfWriter writer(path);
                writer.setResolution(72);
                writer.setPageSize(QPageSize(QSizeF(180, 180), QPageSize::Point));
                writer.setPageMargins(QMarginsF());
                QPainter painter(&writer);
                painter.fillRect(0, 0, 180, 180, Qt::red);
                stamp->setOkularLatex(true);
                stamp->setContents(QStringLiteral("$x$"));
                stamp->setLatexAppearancePdfFileName(path);
            } else {
                QImage image(80, 80, QImage::Format_RGB32);
                image.fill(Qt::red);
                const auto path = source.filePath(QStringLiteral("stamp.png"));
                QVERIFY(image.save(path));
                if (imageNote)
                    stamp->setStampIconName(QStringLiteral("Image"));
                stamp->setStampImagePath(path);
            }
            document.addPageAnnotation(0, stamp);
        }
        // The source file is gone. Layer edits must use the embedded AP.
        const auto original = document.renderToImage(0, 72, true);
        checkColor(document, Qt::red);
        if (latex || imageNote) {
            auto *strike = markup(document, HighlightAnnotation::StrikeOut);
            checkStack(document, {strike, stamp});
            const QRect center = original.rect().adjusted(75, 75, -75, -75);
            QCOMPARE(document.renderToImage(0, 72, true).copy(center), original.copy(center));
            document.undo();
        }
        auto *blue = square(document, Qt::blue);
        if (latex || imageNote) {
            checkStack(document, {blue, stamp});
            checkColor(document, Qt::red);
            QVERIFY(document.reorderPageAnnotation(0, stamp, Order::SendToBack));
        }
        checkStack(document, {stamp, blue});
        checkColor(document, Qt::blue);
        QVERIFY(document.reorderPageAnnotation(0, stamp, Order::BringToFront));
        checkColor(document, Qt::red);
        document.removePageAnnotation(0, stamp);
        checkColor(document, Qt::blue);
        document.undo();
        checkStack(document, {blue, stamp});
        checkColor(document, Qt::red);
        document.removePageAnnotation(0, blue);
        QCOMPARE(document.renderToImage(0, 72, true), original);
        document.undo();
        document.removePageAnnotation(0, stamp);
        const auto saved = m_dir.filePath(QStringLiteral("without-image.pdf"));
        QString error;
        QVERIFY2(document.saveChanges(saved, &error), qPrintable(error));
        QVERIFY(document.swapBackingFile(saved, QUrl::fromLocalFile(saved)));
        document.undo();
        QCOMPARE(document.page(0)->annotations().last(), stamp);
        checkColor(document, Qt::red);
    }

    void cycleOverlappingAnnotations()
    {
        Part part(nullptr, {});
        part.widget()->resize(800, 600);
        part.widget()->show();
        QVERIFY(part.openUrl(QUrl::fromLocalFile(m_blank)));
        QTRY_COMPARE(part.m_document->pages(), 1u);
        auto &document = *part.m_document;
        auto *red = square(document, Qt::red);
        auto *blue = square(document, Qt::blue);
        auto *yellow = markup(document, HighlightAnnotation::Highlight);
        auto *view = part.m_pageView.data();
        auto *viewport = view->viewport();
        QTRY_VERIFY(view->displayedPageUncroppedSize(0).width() > 100);
        int page = -1;
        NormalizedPoint pos;
        QTRY_VERIFY(view->mapGlobalPosToPagePoint(viewport->mapToGlobal(viewport->rect().center()), &page, &pos));
        QCOMPARE(page, 0);
        const auto size = view->displayedPageUncroppedSize(0);
        const QPoint center = viewport->rect().center() + QPoint(qRound((.5 - pos.x) * size.width()), qRound((.5 - pos.y) * size.height()));
        QVERIFY(viewport->rect().contains(center));
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::AltModifier, center);
        checkStack(document, {yellow, red, blue});
        QTest::keyClick(view, Qt::Key_Delete);
        checkStack(document, {yellow, blue});
        document.undo();
        checkStack(document, {yellow, red, blue});

        QTest::mouseClick(viewport, Qt::LeftButton, Qt::AltModifier, center);
        QTest::mouseDClick(viewport, Qt::LeftButton, Qt::AltModifier, center);
        QTest::mouseRelease(viewport, Qt::LeftButton, Qt::AltModifier, center);
        QTest::mouseClick(viewport, Qt::LeftButton, Qt::AltModifier, center);
        QTest::keyClick(view, Qt::Key_Delete);
        checkStack(document, {red, blue});
        document.undo();
        checkStack(document, {yellow, red, blue});
        part.closeUrl(false);
    }
};
}

QTEST_MAIN(Okular::PartTest)
#include "annotationordertest.moc"
