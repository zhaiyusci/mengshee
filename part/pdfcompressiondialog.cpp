// SPDX-License-Identifier: GPL-2.0-or-later
#include "pdfcompressiondialog.h"
#include <KLocalizedString>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QtConcurrent/QtConcurrentRun>

PdfCompressionDialog::PdfCompressionDialog(Okular::PdfCompressor compressor, const QString &snapshot, const QString &original, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(i18n("Compress PDF"));
    setObjectName(QStringLiteral("pdfCompressionDialog"));
    auto *layout = new QFormLayout(this);
    auto *mode = new QComboBox(this);
    mode->setObjectName(QStringLiteral("compressionMode"));
    mode->addItem(i18n("Lossless"), Okular::PdfCompressionOptions::Lossless);
    mode->addItem(i18n("Downsample images"), Okular::PdfCompressionOptions::DownsampleImages);
    layout->addRow(i18n("Mode:"), mode);
    auto *description = new QLabel(this);
    description->setWordWrap(true);
    layout->addRow(description);
    auto *dpi = new QSpinBox(this);
    dpi->setObjectName(QStringLiteral("imageDpi"));
    dpi->setRange(72, 600);
    dpi->setValue(150);
    dpi->setSuffix(QStringLiteral(" dpi"));
    layout->addRow(i18n("Image resolution:"), dpi);
    auto *quality = new QSpinBox(this);
    quality->setObjectName(QStringLiteral("jpegQuality"));
    quality->setRange(1, 100);
    quality->setValue(85);
    layout->addRow(i18n("JPEG quality:"), quality);
    auto updateMode = [=] {
        const bool downsample = mode->currentIndex() == 1;
        dpi->setEnabled(downsample);
        quality->setEnabled(downsample);
        description->setText(downsample ? i18n("Reduce color and grayscale image resolution and use JPEG compression. This may reduce image quality. Text, vectors and bitonal scans remain at their original resolution.")
                                        : i18n("Remove unused objects, share duplicate resources and compress data without changing image quality."));
    };
    connect(mode, &QComboBox::currentIndexChanged, this, updateMode);
    updateMode();
    const QFileInfo originalInfo(original);
    auto *output = new QLineEdit(originalInfo.absolutePath() + QLatin1Char('/') + originalInfo.completeBaseName() + QStringLiteral("-compressed.pdf"), this);
    output->setObjectName(QStringLiteral("compressionOutput"));
    auto *browse = new QPushButton(i18n("Browse..."), this);
    auto *pathRow = new QHBoxLayout;
    pathRow->addWidget(output);
    pathRow->addWidget(browse);
    layout->addRow(i18n("Save copy to:"), pathRow);
    connect(browse, &QPushButton::clicked, this, [=] {
        const auto path = QFileDialog::getSaveFileName(this, i18n("Save Compressed PDF"), output->text(), i18n("PDF Documents (*.pdf)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty())
            output->setText(path);
    });
    auto *status = new QLabel(this);
    status->setObjectName(QStringLiteral("compressionStatus"));
    status->setWordWrap(true);
    layout->addRow(status);
    auto *progress = new QProgressBar(this);
    progress->setRange(0, 0);
    progress->hide();
    layout->addRow(progress);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *start = buttons->addButton(i18n("Compress and Save Copy"), QDialogButtonBox::ActionRole);
    start->setObjectName(QStringLiteral("compressPdf"));
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(start, &QPushButton::clicked, this, [=, this] {
        QString destination = output->text().trimmed();
        if (destination.isEmpty()) {
            status->setText(i18n("Choose an output file."));
            return;
        }
        if (QFileInfo(destination).suffix().isEmpty())
            destination += QStringLiteral(".pdf");
        output->setText(destination);
        const QFileInfo target(destination);
        if (target.absoluteFilePath() == originalInfo.absoluteFilePath() || (!target.canonicalFilePath().isEmpty() && target.canonicalFilePath() == originalInfo.canonicalFilePath())) {
            status->setText(i18n("Choose a different file to preserve the original PDF."));
            return;
        }
        if (target.exists() && QMessageBox::question(this, i18n("Replace File"), i18n("Replace %1?", destination)) != QMessageBox::Yes)
            return;
        Okular::PdfCompressionOptions options;
        options.mode = static_cast<Okular::PdfCompressionOptions::Mode>(mode->currentData().toInt());
        options.imageDpi = dpi->value();
        options.jpegQuality = quality->value();
        mode->setEnabled(false);
        dpi->setEnabled(false);
        quality->setEnabled(false);
        output->setEnabled(false);
        browse->setEnabled(false);
        buttons->setEnabled(false);
        progress->show();
        status->setText(i18n("Compressing PDF..."));
        m_watcher.setFuture(QtConcurrent::run([compressor, snapshot, destination, options] { return compressor(snapshot, destination, options); }));
    });
    connect(&m_watcher, &QFutureWatcherBase::finished, this, [=, this] {
        progress->hide();
        mode->setEnabled(true);
        updateMode();
        output->setEnabled(true);
        browse->setEnabled(true);
        buttons->setEnabled(true);
        const auto result = m_watcher.result();
        if (!result.success) {
            status->setText(i18n("Compression failed: %1", result.error));
            return;
        }
        const QLocale locale;
        status->setText(i18n("Saved copy: %1 → %2 (%3% smaller).",
                             locale.formattedDataSize(result.inputBytes),
                             locale.formattedDataSize(result.outputBytes),
                             locale.toString(result.inputBytes ? 100.0 * (result.inputBytes - result.outputBytes) / result.inputBytes : 0.0, 'f', 1)) +
                        (result.keptOriginal ? QLatin1Char('\n') + i18n("No size reduction was possible with these settings; the original snapshot was copied unchanged.") : QString()));
    });
    resize(600, sizeHint().height());
}

PdfCompressionDialog::~PdfCompressionDialog()
{
    m_watcher.waitForFinished();
}

void PdfCompressionDialog::reject()
{
    if (!m_watcher.isRunning())
        QDialog::reject();
}
