/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MENGSHEE_MATHJAXBACKEND_H
#define MENGSHEE_MATHJAXBACKEND_H

#include "../latexbackend.h"
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>

class QProcess;

namespace GuiUtils
{
QString findTauriHelperExecutable();
bool mathJaxSelected();

// One private directory owns the inputs and outputs of an editor or renderer.
// The helper never needs access to the open PDF or its annotation database.
class MathJaxSession
{
public:
    explicit MathJaxSession(const LatexRenderRequest &request);

    struct Result {
        QString error;
        bool cancelled = false;
        QString pdfPath;
        QJsonObject edited;
    };

    QString error() const;
    void start(QProcess &process, bool interactive, quintptr parentWindow = 0) const;
    Result result() const;

private:
    QTemporaryDir m_directory;
    QString m_program;
    QString m_error;
};

class MathJaxBackend final : public LatexBackend
{
public:
    QString id() const override;
    void prewarm() override;
    LatexBackendResult render(const LatexRenderRequest &request) override;
};
}
#endif
