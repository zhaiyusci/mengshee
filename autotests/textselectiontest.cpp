// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/document.h"
#include "core/misc.h"
#include "core/page.h"
#include "core/textpage.h"
#include "core/textreflow.h"
#include "part/pageview.h"
#include "part/part.h"
#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPdfWriter>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

namespace Okular
{
class PartTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void reflow_data()
    {
        QTest::addColumn<QString>("raw");
        QTest::addColumn<QString>("expected");
        QTest::newRow("english") << QStringLiteral("hello  \n  world") << QStringLiteral("hello world");
        QTest::newRow("chinese") << QStringLiteral("这是\n中文。\n下一句") << QStringLiteral("这是中文。下一句");
        QTest::newRow("soft-hyphen") << QStringLiteral("inter\u00ad\nnational") << QStringLiteral("international");
        QTest::newRow("supported-hard-hyphen") << QStringLiteral("international inter-\nnational") << QStringLiteral("international international");
        QTest::newRow("dictionary-hyphen") << QStringLiteral("inter-\nnational") << QStringLiteral("international");
        QTest::newRow("unknown-hyphen") << QStringLiteral("zorbu-\nlation") << QStringLiteral("zorbu-lation");
        QTest::newRow("dictionary-ambiguity") << QStringLiteral("re-\nsign") << QStringLiteral("re-sign");
        QTest::newRow("unicode-hyphen") << QStringLiteral("inter\u2010\nnational") << QStringLiteral("international");
        QTest::newRow("compound") << QStringLiteral("well-\nknown") << QStringLiteral("well-known");
        QTest::newRow("ambiguous-spellings") << QStringLiteral("resign re-sign re-\nsign") << QStringLiteral("resign re-sign re-sign");
        QTest::newRow("nonbreaking-hyphen") << QStringLiteral("well\u2011\nknown") << QStringLiteral("well\u2011known");
        QTest::newRow("range") << QStringLiteral("10-\n20") << QStringLiteral("10-20");
        QTest::newRow("paragraph") << QStringLiteral("first-\n \nsecond") << QStringLiteral("first-\n\nsecond");
        QTest::newRow("crlf") << QStringLiteral("hello\r\nworld\r\n\r\nnext") << QStringLiteral("hello world\n\nnext");
        QTest::newRow("unicode-line") << QStringLiteral("hello\u2028world") << QStringLiteral("hello world");
        QTest::newRow("empty") << QString() << QString();
    }
    void reflow()
    {
        QFETCH(QString, raw);
        QFETCH(QString, expected);
        QCOMPARE(removeLineBreaks(raw), expected);
    }
    void forceAndEvidence()
    {
        TextReflowContext context;
        context.addText(QStringLiteral("zorbulation"));
        QCOMPARE(removeLineBreaks(QStringLiteral("zorbu-\nlation"), context), QStringLiteral("zorbulation"));
        context.addText(QStringLiteral("zorbu-lation"));
        QCOMPARE(removeLineBreaks(QStringLiteral("zorbu-\nlation"), context), QStringLiteral("zorbu-lation"));
        QCOMPARE(removeLineBreaks(QStringLiteral("zorbu-\nlation"), context, true), QStringLiteral("zorbulation"));
        QCOMPARE(removeLineBreaks(QStringLiteral("re-\nsign"), {}, true), QStringLiteral("resign"));
        QCOMPARE(removeLineBreaks(QStringLiteral("10-\n20"), {}, true), QStringLiteral("10-20"));
        QCOMPARE(removeLineBreaks(QStringLiteral("well\u2011\nknown"), {}, true), QStringLiteral("well\u2011known"));
        QCOMPARE(removeLineBreaks(QStringLiteral("first-\n\nsecond"), {}, true), QStringLiteral("first-\n\nsecond"));
        QCOMPARE(removeLineBreaks(QStringLiteral("中-\n文"), {}, true), QStringLiteral("中-文"));
        QCOMPARE(removeLineBreaks(QStringLiteral("abc1-\nword"), {}, true), QStringLiteral("abc1-word"));
        QCOMPARE(removeLineBreaks(QStringLiteral("inter-\nnational2"), {}, true), QStringLiteral("inter-national2"));
    }
    void multilineClipboard_data()
    {
        QTest::addColumn<QStringList>("lines");
        QTest::addColumn<QString>("expected");
        QTest::addColumn<QString>("forced");
        QTest::addColumn<QString>("evidence");
        QTest::newRow("english") << QStringList {QStringLiteral("Hello"), QStringLiteral("world")} << QStringLiteral("Hello world") << QStringLiteral("Hello world") << QString();
        QTest::newRow("chinese") << QStringList {QStringLiteral("这是"), QStringLiteral("测试")} << QStringLiteral("这是测试") << QStringLiteral("这是测试") << QString();
        QTest::newRow("chinese-punctuation") << QStringList {QStringLiteral("这是，"), QStringLiteral("测试")} << QStringLiteral("这是，测试") << QStringLiteral("这是，测试") << QString();
        QTest::newRow("compound") << QStringList {QStringLiteral("well-"), QStringLiteral("known")} << QStringLiteral("well-known") << QStringLiteral("wellknown") << QString();
        QTest::newRow("dictionary") << QStringList {QStringLiteral("inter-"), QStringLiteral("national")} << QStringLiteral("international") << QStringLiteral("international") << QString();
        QTest::newRow("ambiguity") << QStringList {QStringLiteral("re-"), QStringLiteral("sign")} << QStringLiteral("re-sign") << QStringLiteral("resign") << QString();
        QTest::newRow("unknown") << QStringList {QStringLiteral("zorbu-"), QStringLiteral("lation")} << QStringLiteral("zorbu-lation") << QStringLiteral("zorbulation") << QString();
        QTest::newRow("whole-document") << QStringList {QStringLiteral("zorbu-"), QStringLiteral("lation")} << QStringLiteral("zorbulation") << QStringLiteral("zorbulation") << QStringLiteral("zorbulation");
        QTest::newRow("conflicting-document") << QStringList {QStringLiteral("zorbu-"), QStringLiteral("lation")} << QStringLiteral("zorbu-lation") << QStringLiteral("zorbulation") << QStringLiteral("zorbulation zorbu-lation");
        QTest::newRow("compound-veto") << QStringList {QStringLiteral("re-"), QStringLiteral("sign")} << QStringLiteral("re-sign") << QStringLiteral("resign") << QStringLiteral("resign");
        QTest::newRow("two-columns") << QStringList {QStringLiteral("left first"), QStringLiteral("left second"), QStringLiteral("right first"), QStringLiteral("right second")}
                                     << QStringLiteral("left first left second right first right second") << QStringLiteral("left first left second right first right second") << QString();
    }
    void multilineClipboard()
    {
        QFETCH(QStringList, lines);
        QFETCH(QString, expected);
        QFETCH(QString, forced);
        QFETCH(QString, evidence);
        QTemporaryDir directory;
        const QString input = directory.filePath(QStringLiteral("multiline.pdf"));
        {
            QPdfWriter writer(input);
            writer.setResolution(72);
            writer.setPageSize(QPageSize(QSizeF(600, 800), QPageSize::Point));
            writer.setPageMargins(QMarginsF());
            QPainter painter(&writer);
            painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 20));
            for (int i = 0; i < lines.size(); ++i)
                painter.drawText(i < 2 ? 80 : 350, 200 + (i % 2) * 32, lines[i]);
            if (!evidence.isEmpty()) {
                writer.newPage();
                painter.drawText(80, 200, QStringLiteral("Other page"));
                writer.newPage();
                painter.drawText(80, 200, evidence);
            }
        }
        Part part(nullptr, {});
        part.widget()->resize(1100, 1000);
        part.widget()->show();
        QVERIFY(part.openUrl(QUrl::fromLocalFile(input)));
        part.m_document->requestTextPage(0);
        const auto *page = part.m_document->page(0);
        QTRY_VERIFY(page->hasTextPage());
        QCOMPARE(page->text().trimmed(), lines.join(QLatin1Char('\n')));
        for (auto direction : {FromTop, FromBottom}) {
            // Both spaces and hyphenated words must remain searchable across lines.
            QString query = expected;
            if (lines.first().contains(QStringLiteral("international ")))
                query = QStringLiteral("inter-national");
            std::unique_ptr<RegularAreaRect> found(page->findText(90, query, direction, Qt::CaseSensitive));
            QVERIFY2(found, qPrintable(query));
            if (lines.first().endsWith(QLatin1Char('-'))) {
                std::unique_ptr<RegularAreaRect> joined(page->findText(91, query.remove(QLatin1Char('-')), direction, Qt::CaseSensitive));
                QVERIFY(joined);
            }
        }
        const auto glyphs = page->words(nullptr, TextPage::CentralPixelTextAreaInclusionBehaviour);
        auto *view = part.m_pageView.data();
        auto *viewport = view->viewport();
        QVERIFY(QMetaObject::invokeMethod(view, "slotSetMouseTextSelect"));
        QTRY_VERIFY(page->hasPixmap(view));
        const auto size = view->displayedPageUncroppedSize(0);
        NormalizedPoint center;
        int number = -1;
        const auto middle = viewport->rect().center();
        QVERIFY(view->mapGlobalPosToPagePoint(viewport->mapToGlobal(middle), &number, &center));
        QCOMPARE(number, 0);
        const QPointF origin = QPointF(middle) - QPointF(center.x * size.width(), center.y * size.height());
        const auto position = [&](const NormalizedPoint &p) { return (origin + QPointF(p.x * size.width(), p.y * size.height())).toPoint(); };
        const auto from = position(glyphs.first().area().center()), to = position(glyphs.last().area().center());
        QVERIFY(viewport->rect().contains(from));
        QVERIFY(viewport->rect().contains(to));
        for (bool reverse : {false, true}) {
            const auto start = reverse ? to : from, end = reverse ? from : to;
            QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, start);
            QMouseEvent move(QEvent::MouseMove, QPointF(end), QPointF(viewport->mapToGlobal(end)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(viewport, &move);
            QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, end);
            for (auto mode : {PageView::TextCopyMode::AsProvided, PageView::TextCopyMode::WithoutLineBreaks, PageView::TextCopyMode::JoinLineEndHyphens}) {
                QApplication::clipboard()->clear();
                QVERIFY(QMetaObject::invokeMethod(view, "copyTextSelection", Q_ARG(PageView::TextCopyMode, mode)));
                const QString wanted = mode == PageView::TextCopyMode::AsProvided ? lines.join(QLatin1Char('\n')) : mode == PageView::TextCopyMode::JoinLineEndHyphens ? forced : expected;
                QCOMPARE(QApplication::clipboard()->text(), wanted);
            }
        }
        if (!evidence.isEmpty())
            QVERIFY(part.m_document->page(2)->hasTextPage());
        bool actionClicked = false;
        QTimer::singleShot(100, view, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu)
                return;
            for (auto *action : menu->actions()) {
                if (action->objectName() == QStringLiteral("CopyTextJoinHyphensToClipboard")) {
                    actionClicked = action->isEnabled();
                    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(action).center());
                    return;
                }
            }
            menu->close();
        });
        QTest::mouseClick(viewport, Qt::RightButton, Qt::NoModifier, from);
        QVERIFY(actionClicked);
        QCOMPARE(QApplication::clipboard()->text(), forced);
        if (QByteArray(QTest::currentDataTag()) == "compound") {
            QVERIFY(QMetaObject::invokeMethod(view, "slotSetMouseSelect"));
            NormalizedRect bounds = glyphs.first().area();
            for (const auto &glyph : glyphs)
                bounds = bounds | glyph.area();
            const QPoint topLeft = position({bounds.left, bounds.top}) - QPoint(3, 3);
            const QPoint bottomRight = position({bounds.right, bounds.bottom}) + QPoint(3, 3);
            for (bool force : {false, true}) {
                bool clicked = false;
                QTimer::singleShot(100, view, [&] {
                    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                    if (!menu)
                        return;
                    const QString name = force ? QStringLiteral("CopyTextJoinHyphensToClipboard") : QStringLiteral("CopyTextWithoutLineBreaksToClipboard");
                    for (auto *action : menu->actions()) {
                        if (action->objectName() == name) {
                            clicked = action->isEnabled();
                            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(action).center());
                            return;
                        }
                    }
                    menu->close();
                });
                QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, topLeft);
                QMouseEvent move(QEvent::MouseMove, QPointF(bottomRight), QPointF(viewport->mapToGlobal(bottomRight)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(viewport, &move);
                QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, bottomRight);
                QVERIFY(clicked);
                QCOMPARE(QApplication::clipboard()->text(), force ? forced : expected);
            }
        }
        if (lines.first() == QStringLiteral("Hello")) {
            const QPoint lastLetter = position(glyphs[4].area().center());
            QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, lastLetter);
            QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, lastLetter);
            QVERIFY(QMetaObject::invokeMethod(view, "copyTextSelection", Q_ARG(PageView::TextCopyMode, PageView::TextCopyMode::AsProvided)));
            QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Hello"));
        }
        if (QByteArray(QTest::currentDataTag()) == "whole-document") {
            QApplication::clipboard()->setText(QStringLiteral("unchanged"));
            bool cancelled = false;
            QTimer::singleShot(0, view, [&] {
                for (auto *widget : QApplication::topLevelWidgets()) {
                    if (auto *progress = qobject_cast<QProgressDialog *>(widget)) {
                        progress->cancel();
                        cancelled = true;
                    }
                }
            });
            QVERIFY(QMetaObject::invokeMethod(view, "copyTextSelection", Q_ARG(PageView::TextCopyMode, PageView::TextCopyMode::WithoutLineBreaks)));
            QVERIFY(cancelled);
            QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("unchanged"));
            QTimer::singleShot(0, view, [&] { part.closeUrl(); });
            QVERIFY(QMetaObject::invokeMethod(view, "copyTextSelection", Q_ARG(PageView::TextCopyMode, PageView::TextCopyMode::WithoutLineBreaks)));
            QCOMPARE(part.m_document->pages(), 0u);
            QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("unchanged"));
        }
    }

    void gappedGlyphs()
    {
        TextEntity::List glyphs;
        const QString word = QStringLiteral("Page");
        for (int i = 0; i < word.size(); ++i) {
            // Real glyph bounds may have kerning gaps; these are not word separators.
            glyphs.append(TextEntity(word.mid(i, 1), {0.1 + i * .035, .1, .12 + i * .035, .13}));
        }
        Page page(0, 600, 800, Rotation0);
        page.setTextPage(new TextPage(QList<TextEntity::List> {glyphs}));
        QCOMPARE(page.text(), word);
        QCOMPARE(page.words(nullptr, TextPage::CentralPixelTextAreaInclusionBehaviour).size(), 4);
        std::unique_ptr<RegularAreaRect> full(page.findText(1, word, FromTop, Qt::CaseSensitive));
        QVERIFY(full);
        std::unique_ptr<RegularAreaRect> middle(page.findText(2, QStringLiteral("ag"), FromTop, Qt::CaseSensitive));
        QVERIFY(middle);
        QCOMPARE(page.text(middle.get()), QStringLiteral("ag"));
        auto selectedWord = page.wordAt(glyphs[1].area().center());
        QVERIFY(selectedWord);
        QCOMPARE(page.text(selectedWord.get()), word);
        const auto extracted = page.words(nullptr, TextPage::CentralPixelTextAreaInclusionBehaviour);
        for (int i = 0; i < glyphs.size(); ++i) {
            QCOMPARE(extracted[i].area(), glyphs[i].area());
        }
    }

    void groupedUnicode()
    {
        QList<TextEntity::List> words {{TextEntity(QStringLiteral("A"), {.1, .1, .12, .13}), TextEntity(QString(QChar(0x030a)), {.1, .09, .12, .11})},
                                       {TextEntity(QStringLiteral("中"), {.2, .1, .22, .13}), TextEntity(QStringLiteral("文"), {.23, .1, .25, .13})}};
        Page page(0, 600, 800, Rotation0);
        page.setTextPage(new TextPage(words));
        QCOMPARE(page.text(), QStringLiteral("Å 中文"));
        std::unique_ptr<RegularAreaRect> match(page.findText(1, QStringLiteral("文"), FromTop, Qt::CaseSensitive));
        QVERIFY(match);
        QCOMPARE(page.text(match.get()), QStringLiteral("文"));
    }

    void sameColumnSelection()
    {
        QList<TextEntity::List> lines;
        const auto addLine = [&lines](const QString &text, const NormalizedRect &bounds) {
            TextEntity::List glyphs;
            constexpr double spaceWidth = .25;
            const double glyphCount = text.size() - (1 - spaceWidth) * text.count(QLatin1Char(' '));
            const double advance = (bounds.right - bounds.left) / glyphCount;
            double left = bounds.left;
            for (qsizetype i = 0; i < text.size(); ++i) {
                const double right = left + advance * (text.at(i).isSpace() ? spaceWidth : 1);
                const NormalizedRect glyphBounds(left, bounds.top, right, bounds.bottom);
                glyphs.append(TextEntity(text.mid(i, 1), glyphBounds));
                left = right;
            }
            lines.append(glyphs);
        };
        constexpr double leftColumnEnd = .49;
        addLine(QStringLiteral("before alpha beta"), {.10, .200, leftColumnEnd, .224});
        addLine(QStringLiteral("middle left line"), {.10, .230, leftColumnEnd, .254});
        addLine(QStringLiteral("after gamma omega"), {.10, .260, leftColumnEnd, .284});
        addLine(QStringLiteral("last left line"), {.10, .290, leftColumnEnd, .314});
        addLine(QStringLiteral("right first line"), {.514, .201, .90, .225});
        // Equation fragments can have wider gaps than the gutter and overlap a line in the other column.
        addLine(QStringLiteral("H="), {.55, .232, .59, .253});
        addLine(QStringLiteral("sum"), {.65, .222, .72, .254});
        addLine(QStringLiteral("(2)"), {.87, .232, .91, .253});
        addLine(QStringLiteral("right next line"), {.514, .262, .90, .286});
        addLine(QStringLiteral("right last line"), {.514, .291, .90, .315});

        Page page(0, 600, 800, Rotation0);
        page.setTextPage(new TextPage(lines));
        const auto from = lines.at(0).at(7).area().center();
        const auto to = lines.at(2).at(10).area().center();
        for (bool reverse : {false, true}) {
            const auto selection = page.textArea(reverse ? TextSelection(to, from) : TextSelection(from, to));
            QVERIFY(selection);
            QCOMPARE(page.text(selection.get(), TextPage::CentralPixelTextAreaInclusionBehaviour), QStringLiteral("alpha beta\nmiddle left line\nafter gamma"));
            for (const auto &rect : *selection) {
                QVERIFY(rect.right <= leftColumnEnd + 1e-6);
            }
        }

        const auto left = lines.at(3).first().area().center();
        const auto right = lines.at(4).at(10).area().center();
        const auto acrossColumns = page.textArea(TextSelection(left, right));
        QVERIFY(acrossColumns);
        QCOMPARE(page.text(acrossColumns.get(), TextPage::CentralPixelTextAreaInclusionBehaviour), QStringLiteral("last left line\nright first"));
    }

    void mouseSelection_data()
    {
        QTest::addColumn<bool>("reverse");
        QTest::addColumn<bool>("doubleClick");
        QTest::newRow("drag-forward") << false << false;
        QTest::newRow("drag-backward") << true << false;
        QTest::newRow("double-click-word") << false << true;
    }

    void mouseSelection()
    {
        QFETCH(bool, reverse);
        QFETCH(bool, doubleClick);
        Part part(nullptr, {});
        part.widget()->resize(1100, 1000);
        part.widget()->show();
        QVERIFY(part.openUrl(QUrl::fromLocalFile(QStringLiteral(KDESRCDIR "data/simple-multipage.pdf"))));
        auto *document = part.m_document;
        document->requestTextPage(0);
        const auto *page = document->page(0);
        QTRY_VERIFY(page->hasTextPage());
        QVERIFY2(page->text().contains(QStringLiteral("Page")), qPrintable(page->text()));
        QVERIFY(!page->text().contains(QStringLiteral("P age")));
        std::unique_ptr<RegularAreaRect> match(page->findText(1, QStringLiteral("Page"), FromTop, Qt::CaseSensitive));
        QVERIFY(match);
        const auto glyphs = page->words(match.get(), TextPage::CentralPixelTextAreaInclusionBehaviour);
        QCOMPARE(glyphs.size(), 4);
        QCOMPARE(glyphs[1].text(), QStringLiteral("a"));
        QCOMPARE(glyphs[2].text(), QStringLiteral("g"));
        std::unique_ptr<RegularAreaRect> partial(page->findText(2, QStringLiteral("ag"), FromTop, Qt::CaseSensitive));
        QVERIFY(partial);
        QCOMPARE(page->text(partial.get(), TextPage::CentralPixelTextAreaInclusionBehaviour), QStringLiteral("ag"));

        auto *view = part.m_pageView.data();
        auto *viewport = view->viewport();
        QVERIFY(QMetaObject::invokeMethod(view, "slotSetMouseTextSelect"));
        QTRY_VERIFY(page->hasPixmap(view));
        const QSize displayed = view->displayedPageUncroppedSize(0);
        int pageNumber = -1;
        NormalizedPoint center;
        const QPoint middle = viewport->rect().center();
        QVERIFY(view->mapGlobalPosToPagePoint(viewport->mapToGlobal(middle), &pageNumber, &center));
        QCOMPARE(pageNumber, 0);
        const QPointF origin = QPointF(middle) - QPointF(center.x * displayed.width(), center.y * displayed.height());
        auto position = [&](const NormalizedPoint &p) { return (origin + QPointF(p.x * displayed.width(), p.y * displayed.height())).toPoint(); };
        QPoint from = position(glyphs[1].area().center());
        QPoint to = position(glyphs[2].area().center());
        QVERIFY(viewport->rect().contains(from));
        QVERIFY(viewport->rect().contains(to));
        if (doubleClick) {
            QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, from);
            QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, from);
        } else {
            if (reverse)
                std::swap(from, to);
            QTest::mouseMove(viewport, from);
            QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, from);
            QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(viewport->mapToGlobal(to)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(viewport, &move);
            QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, to);
        }
        QTRY_VERIFY(page->textSelection());
        const QString expected = doubleClick ? QStringLiteral("Page") : QStringLiteral("ag");
        QCOMPARE(page->text(page->textSelection(), TextPage::CentralPixelTextAreaInclusionBehaviour), expected);
        QApplication::clipboard()->clear();
        QVERIFY(QMetaObject::invokeMethod(view, "copyTextSelection", Q_ARG(PageView::TextCopyMode, PageView::TextCopyMode::AsProvided)));
        QCOMPARE(QApplication::clipboard()->text(), expected);
    }
};
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    Okular::PartTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "textselectiontest.moc"
