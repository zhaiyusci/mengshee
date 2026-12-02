// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include <functional>
namespace Okular
{
struct PdfCompressionOptions {
    enum Mode { Lossless, DownsampleImages };
    Mode mode = Lossless;
    int imageDpi = 150;
    int jpegQuality = 85;
};
struct PdfCompressionResult {
    bool success = false;
    bool keptOriginal = false;
    qint64 inputBytes = 0;
    qint64 outputBytes = 0;
    QString error;
};
// A stateless, worker-thread-safe operation on an independent PDF snapshot.
// Must survive destruction of the generator; never captures its live document.
// Output is atomic; errors leave an existing destination unchanged.
using PdfCompressor = std::function<PdfCompressionResult(const QString &, const QString &, const PdfCompressionOptions &)>;
}
