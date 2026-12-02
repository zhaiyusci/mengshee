// SPDX-License-Identifier: AGPL-3.0-or-later
#include "context.h"
#include "generator_mupdf.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>

namespace
{
Okular::PdfCompressionResult compress(const QString &input, const QString &output, const Okular::PdfCompressionOptions &settings)
{
    Okular::PdfCompressionResult result;
    const QFileInfo source(input), destination(output);
    if (!source.isFile() || output.isEmpty() || source.absoluteFilePath() == destination.absoluteFilePath() || (!destination.canonicalFilePath().isEmpty() && source.canonicalFilePath() == destination.canonicalFilePath())) {
        result.error = QStringLiteral("Choose a readable source PDF and a different output file.");
        return result;
    }
    if ((settings.mode != Okular::PdfCompressionOptions::Lossless && settings.mode != Okular::PdfCompressionOptions::DownsampleImages) ||
        (settings.mode == Okular::PdfCompressionOptions::DownsampleImages && (settings.imageDpi < 72 || settings.imageDpi > 600 || settings.jpegQuality < 1 || settings.jpegQuality > 100))) {
        result.error = QStringLiteral("Invalid compression settings.");
        return result;
    }
    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        result.error = QStringLiteral("Cannot create compression workspace.");
        return result;
    }
    const QString candidate = temporary.filePath(QStringLiteral("compressed.pdf"));
    const QByteArray inputName = input.toUtf8(), candidateName = candidate.toUtf8();
    QByteArray quality = QByteArray::number(settings.jpegQuality);
    auto *ctx = MengsheePdfRuntime::createContext();
    if (!ctx) {
        result.error = QStringLiteral("Cannot create PDF compression context.");
        return result;
    }
    pdf_document *doc = nullptr;
    fz_var(doc);
    fz_try(ctx)
    {
        doc = pdf_open_document(ctx, inputName.constData());
        if (pdf_needs_password(ctx, doc))
            fz_throw(ctx, FZ_ERROR_ARGUMENT, "Unlock the PDF before compressing it.");
        if (settings.mode == Okular::PdfCompressionOptions::DownsampleImages) {
            pdf_image_rewriter_options images = {};
            images.color_lossless_image_subsample_method = images.color_lossy_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
            images.gray_lossless_image_subsample_method = images.gray_lossy_image_subsample_method = FZ_SUBSAMPLE_BICUBIC;
            images.color_lossless_image_subsample_threshold = images.color_lossy_image_subsample_threshold = settings.imageDpi;
            images.gray_lossless_image_subsample_threshold = images.gray_lossy_image_subsample_threshold = settings.imageDpi;
            images.color_lossless_image_subsample_to = images.color_lossy_image_subsample_to = settings.imageDpi;
            images.gray_lossless_image_subsample_to = images.gray_lossy_image_subsample_to = settings.imageDpi;
            images.color_lossless_image_recompress_method = images.color_lossy_image_recompress_method = FZ_RECOMPRESS_JPEG;
            images.gray_lossless_image_recompress_method = images.gray_lossy_image_recompress_method = FZ_RECOMPRESS_JPEG;
            images.color_lossless_image_recompress_quality = images.color_lossy_image_recompress_quality = quality.data();
            images.gray_lossless_image_recompress_quality = images.gray_lossy_image_recompress_quality = quality.data();
            // Keep bitonal scan/text images at their original resolution and encoding.
            images.recompress_when = FZ_RECOMPRESS_WHEN_SMALLER;
            pdf_rewrite_images(ctx, doc, &images);
        }
        pdf_write_options options = pdf_default_write_options;
        options.do_compress = options.do_compress_images = options.do_compress_fonts = 1;
        options.do_garbage = 4; // Include duplicate streams in object deduplication.
        options.do_use_objstms = 1;
        options.compression_effort = 100;
        pdf_save_document(ctx, doc, candidateName.constData(), &options);
    }
    fz_always(ctx)
    {
        pdf_drop_document(ctx, doc);
    }
    fz_catch(ctx)
    {
        result.error = QString::fromUtf8(fz_caught_message(ctx));
    }
    fz_drop_context(ctx);
    if (!result.error.isEmpty())
        return result;
    result.inputBytes = source.size();
    result.keptOriginal = QFileInfo(candidate).size() >= result.inputBytes;
    QFile selected(result.keptOriginal ? input : candidate);
    QSaveFile target(output);
    if (!selected.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly)) {
        result.error = selected.isOpen() ? target.errorString() : selected.errorString();
        return result;
    }
    while (!selected.atEnd()) {
        const auto block = selected.read(1024 * 1024);
        if (selected.error() != QFileDevice::NoError || target.write(block) != block.size()) {
            result.error = selected.error() != QFileDevice::NoError ? selected.errorString() : target.errorString();
            return result;
        }
    }
    if (!target.commit()) {
        result.error = target.errorString();
        return result;
    }
    result.outputBytes = QFileInfo(output).size();
    result.success = true;
    return result;
}
}

Okular::PdfCompressor MuPDFGenerator::pdfCompressor() const
{
    return compress;
}
