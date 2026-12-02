// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/pdfcompression.h"
#include <QDialog>
#include <QFutureWatcher>

class PdfCompressionDialog : public QDialog
{
public:
    PdfCompressionDialog(Okular::PdfCompressor compressor, const QString &snapshot, const QString &original, QWidget *parent = nullptr);
    ~PdfCompressionDialog() override;
    void reject() override;

private:
    QFutureWatcher<Okular::PdfCompressionResult> m_watcher;
};
