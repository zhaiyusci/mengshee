// SPDX-License-Identifier: GPL-2.0-or-later
#include "../part/part.h"
#include "settings.h"
#include <KActionCollection>
#include <KConfigGroup>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLineEdit>
#include <QPainter>
#include <QPdfWriter>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QToolBar>
#include <core/document.h>
#include <core/page.h>
namespace Okular
{
class PartTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void latexSettingsFollowEngine_data()
    {
        QTest::addColumn<QByteArray>("engine");
        QTest::addColumn<bool>("hasStemTeXSettings");
        QTest::newRow("vulgar") << QByteArrayLiteral("mathjax") << false;
        QTest::newRow("stemtex") << QByteArrayLiteral("stemtex") << true;
    }

    void latexSettingsFollowEngine()
    {
        QFETCH(QByteArray, engine);
        QFETCH(bool, hasStemTeXSettings);

        QStandardPaths::setTestModeEnabled(true);
        Settings::instance(QStringLiteral("mengshee-annotation-defaults-test"));
        QTemporaryDir emptyRuntime;
        QVERIFY(emptyRuntime.isValid());
        const QByteArray originalEngine = qgetenv("MENGSHEE_LATEX_ENGINE");
        const QByteArray originalRuntime = qgetenv("MENGSHEE_STEMTEX_RUNTIME_ROOT");
        const auto restoreEnvironment = qScopeGuard([&] {
            if (originalEngine.isNull()) {
                qunsetenv("MENGSHEE_LATEX_ENGINE");
            } else {
                qputenv("MENGSHEE_LATEX_ENGINE", originalEngine);
            }
            if (originalRuntime.isNull()) {
                qunsetenv("MENGSHEE_STEMTEX_RUNTIME_ROOT");
            } else {
                qputenv("MENGSHEE_STEMTEX_RUNTIME_ROOT", originalRuntime);
            }
        });
        qputenv("MENGSHEE_STEMTEX_RUNTIME_ROOT", QFile::encodeName(emptyRuntime.path()));
        // Avoid starting StemTeX when constructing the part. Select the engine
        // for the settings action with an empty runtime for the legacy case.
        qputenv("MENGSHEE_LATEX_ENGINE", "mathjax");
        Part part(nullptr, {});
        qputenv("MENGSHEE_LATEX_ENGINE", engine);

        auto *action = part.actionCollection()->action(QStringLiteral("options_configure_annotations"));
        QVERIFY(action);
        action->trigger();
        auto *dialog = part.widget()->findChild<QDialog *>(QStringLiteral("preferences"));
        QVERIFY(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("kcfg_IdentityAuthor")));
        QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("kcfg_AnnotationPopupTextFontSize")));
        QVERIFY(dialog->findChild<QWidget *>(QStringLiteral("kcfg_QuickAnnotationTools")));
        QCOMPARE(dialog->findChild<QWidget *>(QStringLiteral("kcfg_LatexStemtexProfileName")) != nullptr, hasStemTeXSettings);
        QCOMPARE(dialog->findChild<QWidget *>(QStringLiteral("kcfg_LatexStemtexTexmfRoot")) != nullptr, hasStemTeXSettings);
    }

    void defaultsAndContextMenu()
    {
        const auto engine = qgetenv("MENGSHEE_LATEX_ENGINE");
        const auto restoreEngine = qScopeGuard([&] {
            if (engine.isNull())
                qunsetenv("MENGSHEE_LATEX_ENGINE");
            else
                qputenv("MENGSHEE_LATEX_ENGINE", engine);
        });
        qputenv("MENGSHEE_LATEX_ENGINE", "mathjax");
        QStandardPaths::setTestModeEnabled(true);
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mengshee/");
        QVERIFY(QDir().mkpath(data));
        for (const auto &name : {"tools.xml", "toolsQuick.xml", "drawingtools.xml"}) {
            const QString destination = data + QLatin1String(name);
            if (!QFile::exists(destination))
                QVERIFY(QFile::copy(QString::fromUtf8(ANNOTATION_TEST_DATA_DIR) + QLatin1String(name), destination));
        }
        Settings::instance(QStringLiteral("mengshee-annotation-defaults-test"));
        Settings::self()->setDefaults();
        Settings::setIdentityAuthor(QStringLiteral("Test"));
        for (const auto &key : {"latex-note", "latex-inline", "latex-callout", "latex-numbered-callout", "template-note", "image-note"}) {
            KConfigGroup(Settings::self()->config(), QStringLiteral("AnnotationToolDefaults/") + QLatin1String(key)).deleteGroup();
        }
        QTemporaryDir directory;
        const QString file = directory.filePath(QStringLiteral("page.pdf"));
        {
            QPdfWriter writer(file);
            QPainter painter(&writer);
            painter.drawText(100, 100, QStringLiteral("Test"));
        }
        {
            Part part(nullptr, {});
            QVERIFY(part.openUrl(QUrl::fromLocalFile(file)));
            // Edit special tools through real toolbar context events. Switching
            // tools must not borrow defaults from the previously selected tool.
            struct Case {
                const char *action;
                double expected;
                double changed;
                QString expectedFont;
                QString newFont;
                QString expectedMathFont = QStringLiteral("mathjax-newcm");
                QString newMathFont = QStringLiteral("mathjax-newcm");
            };
            const QString serif = QStringLiteral("Georgia, SimSun, serif");
            const QString sans = QStringLiteral("Arial, sans-serif");
            const QString standard = QStringLiteral("mathjax-newcm");
            const QString fira = QStringLiteral("mathjax-fira");
            const QString stix = QStringLiteral("mathjax-stix2");
            const Case cases[] = {{"annotation_add_latex_note", 0, 0, {}, sans, standard, stix},
                                  {"annotation_add_latex_inline_note", 1, 3.5, {}, serif, standard, fira},
                                  {"annotation_add_latex_callout", 1, 2.5, {}, sans, standard, stix},
                                  {"annotation_add_ordered_callout", 1, 2, {}, serif, standard, fira},
                                  {"annotation_add_latex_note", 0, 0, sans, sans, stix, stix},
                                  {"annotation_add_ordered_callout", 2, 2, serif, serif, fira, fira},
                                  {"annotation_add_latex_inline_note", 3.5, 4.5, serif, serif, fira, fira},
                                  {"annotation_add_template_note", -1, -1},
                                  {"annotation_add_latex_callout", 2.5, 2.5, sans, {}, stix, standard},
                                  {"annotation_add_latex_callout", 2.5, 2.5, {}, {}},
                                  {"annotation_add_image_note", -1, -1},
                                  {"annotation_rectangle", -1, -1},
                                  {"annotation_highlighter", -1, -1}};
            for (const auto &item : cases) {
                part.setEditingMode(QLatin1String(item.action) == QLatin1String("annotation_add_ordered_callout") ? EditingMode::Proofread : EditingMode::Reading);
                QAction *action = part.actionCollection()->action(QString::fromLatin1(item.action));
                QVERIFY2(action && action->isEnabled(), item.action);
                QToolBar toolbar;
                toolbar.setContextMenuPolicy(Qt::PreventContextMenu);
                toolbar.addAction(action);
                toolbar.show();
                auto *button = qobject_cast<QToolButton *>(toolbar.widgetForAction(action));
                QVERIFY(button);
                bool seen = false;
                bool valueCorrect = false;
                QTimer timer;
                connect(&timer, &QTimer::timeout, button, [&]() {
                    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (!dialog)
                        return;
                    seen = dialog->windowTitle() == QStringLiteral("Default annotation style") && QByteArray(dialog->metaObject()->className()) == QByteArray("AnnotsPropertiesDialog");
                    valueCorrect = item.expected <= 0; // A plain LaTeX note has no border control.
                    if (auto *width = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("annotationBorderWidth"))) {
                        valueCorrect = width->value() == item.expected;
                        width->setValue(item.changed);
                    }
                    auto *font = dialog->findChild<QLineEdit *>(QStringLiteral("latexBodyFont"));
                    valueCorrect &= item.expected < 0 ? !font : font && font->text() == item.expectedFont;
                    if (font)
                        font->setText(item.newFont);
                    auto *math = dialog->findChild<QComboBox *>(QStringLiteral("latexMathFont"));
                    valueCorrect &= item.expected < 0 ? !math : math && math->count() == 14 && math->currentData().toString() == item.expectedMathFont;
                    if (math)
                        math->setCurrentIndex(math->findData(item.newMathFont));
                    dialog->accept();
                });
                timer.start(10);
                QTest::mouseClick(button, Qt::RightButton);
                QTRY_VERIFY2_WITH_TIMEOUT(seen, item.action, 3000);
                QVERIFY2(valueCorrect, item.action);
                QCOMPARE(part.m_document->page(0)->annotations().size(), 0);
            }
            part.closeUrl(false);
        }
        {
            Part part(nullptr, {});
            QVERIFY(part.openUrl(QUrl::fromLocalFile(file)));
            QToolButton button;
            button.setDefaultAction(part.actionCollection()->action(QStringLiteral("annotation_add_latex_inline_note")));
            bool restored = false;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &button, [&]() {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto *width = dialog->findChild<QDoubleSpinBox *>(QStringLiteral("annotationBorderWidth"));
                auto *font = dialog->findChild<QLineEdit *>(QStringLiteral("latexBodyFont"));
                auto *math = dialog->findChild<QComboBox *>(QStringLiteral("latexMathFont"));
                restored = width && width->value() == 4.5 && font && font->text() == QStringLiteral("Georgia, SimSun, serif")
                    && math && math->currentText() == QStringLiteral("Fira Math");
                dialog->reject();
            });
            timer.start(10);
            QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(2, 2), QPoint(2, 2));
            QApplication::sendEvent(&button, &event);
            QTRY_VERIFY_WITH_TIMEOUT(restored, 5000);
            part.closeUrl(false);
        }
    }
};
}
QTEST_MAIN(Okular::PartTest)
#include "annotationtooldefaultstest.moc"
