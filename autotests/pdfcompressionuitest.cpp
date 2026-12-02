// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/document.h"
#include "part/part.h"
#include <KActionCollection>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSpinBox>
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
    void compressFromMenu_data()
    {
        QTest::addColumn<bool>("downsample");
        QTest::newRow("lossless") << false;
        QTest::newRow("downsample") << true;
    }
    void compressFromMenu()
    {
        QFETCH(bool, downsample);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString input = directory.filePath(QStringLiteral("source.pdf"));
        const QString output = directory.filePath(QStringLiteral("result.pdf"));
        {
            QPdfWriter writer(input);
            writer.setResolution(72);
            QPainter painter(&writer);
            painter.drawText(60, 60, QStringLiteral("PDF compression UI test"));
            QImage image(1400, 1400, QImage::Format_RGB32);
            image.fill(Qt::cyan);
            {
                QPainter pattern(&image);
                pattern.setPen(Qt::black);
                pattern.drawEllipse(50, 50, 1200, 1200);
            }
            painter.drawImage(QRect(60, 100, 240, 240), image);
        }
        Part part(nullptr, {});
        part.widget()->resize(1000, 900);
        part.widget()->show();
        auto *action = part.actionCollection()->action(QStringLiteral("file_compress_pdf"));
        QVERIFY(action);
        QVERIFY(!action->isEnabled());
        QVERIFY(part.openUrl(QUrl::fromLocalFile(input)));
        QVERIFY(action->isEnabled());
        bool completed = false;
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            QCOMPARE(dialog->objectName(), QStringLiteral("pdfCompressionDialog"));
            auto *mode = dialog->findChild<QComboBox *>(QStringLiteral("compressionMode"));
            auto *dpi = dialog->findChild<QSpinBox *>(QStringLiteral("imageDpi"));
            auto *quality = dialog->findChild<QSpinBox *>(QStringLiteral("jpegQuality"));
            auto *destination = dialog->findChild<QLineEdit *>(QStringLiteral("compressionOutput"));
            auto *start = dialog->findChild<QPushButton *>(QStringLiteral("compressPdf"));
            auto *status = dialog->findChild<QLabel *>(QStringLiteral("compressionStatus"));
            QVERIFY(mode && dpi && quality && destination && start && status);
            QCOMPARE(mode->currentIndex(), 0);
            QVERIFY(!dpi->isEnabled());
            QVERIFY(!quality->isEnabled());
            destination->setText(input);
            QTest::mouseClick(start, Qt::LeftButton);
            QVERIFY(status->text().contains(QStringLiteral("different file")));
            destination->setText(output);
            mode->setCurrentIndex(downsample ? 1 : 0);
            QCOMPARE(dpi->isEnabled(), downsample);
            QCOMPARE(quality->isEnabled(), downsample);
            dpi->setValue(144);
            quality->setValue(80);
            QTest::mouseClick(start, Qt::LeftButton);
            QTRY_VERIFY_WITH_TIMEOUT(start->isEnabled(), 30000);
            QVERIFY2(status->text().contains(QStringLiteral("Saved copy:")), qPrintable(status->text()));
            QVERIFY(QFileInfo(output).size() > 0);
            if (const QString screenshots = qEnvironmentVariable("MENGSHEE_TEST_SCREENSHOTS"); !screenshots.isEmpty())
                dialog->grab().save(screenshots + (downsample ? QStringLiteral("/downsample.png") : QStringLiteral("/lossless.png")));
            completed = true;
        });
        action->trigger();
        QVERIFY(completed);
        part.closeUrl();
        QVERIFY(!action->isEnabled());
    }
};
}
int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("LANGUAGE", "en_US");
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    Okular::PartTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "pdfcompressionuitest.moc"
