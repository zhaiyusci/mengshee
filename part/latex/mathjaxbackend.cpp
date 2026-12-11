/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "mathjaxbackend.h"
#include "../latexrenderguards.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMutex>
#include <QPointer>
#include <QProcess>

namespace GuiUtils
{
namespace
{
#ifdef Q_OS_WIN
struct ServiceLocation {
    QString program;
    QString directory;
};

QMutex serviceMutex;
ServiceLocation editService;
ServiceLocation renderService;

class PreloadedMathJax final : public QObject
{
public:
    PreloadedMathJax(const QString &program, QObject *parent)
        : QObject(parent)
        , m_root(QDir::temp().filePath(QStringLiteral("mengshee-mathjax-XXXXXX")))
    {
        if (m_root.isValid()) {
            start(m_editor, editService, program, QStringLiteral("edit"));
            start(m_renderer, renderService, program, QStringLiteral("render"));
        }
    }

    ~PreloadedMathJax() override
    {
        for (auto *process : {&m_editor, &m_renderer}) {
            process->closeWriteChannel();
        }
        for (auto *process : {&m_editor, &m_renderer}) {
            if (process->state() != QProcess::NotRunning && !process->waitForFinished(350)) {
                process->kill();
                process->waitForFinished(650);
            }
        }
    }

private:
    void start(QProcess &process, ServiceLocation &service, const QString &program, const QString &mode)
    {
        if (!QDir(m_root.path()).mkdir(mode)) {
            return;
        }
        const QString directory = m_root.filePath(mode);
        {
            const QMutexLocker lock(&serviceMutex);
            service = {program, directory};
        }

        const auto clearLocation = [&service, directory] {
            const QMutexLocker lock(&serviceMutex);
            if (service.directory == directory) {
                service = {};
            }
        };
        connect(&process, &QProcess::finished, this, clearLocation);
        connect(&process, &QProcess::errorOccurred, this, [clearLocation](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                clearLocation();
            }
        });
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(program, {QStringLiteral("--latex-service"), directory, mode});
    }

    QTemporaryDir m_root;
    QProcess m_editor;
    QProcess m_renderer;
};
#endif
}

QString findTauriHelperExecutable()
{
    const QString overridePath = qEnvironmentVariable("MENGSHEE_AI_CHAT");
    if (QFileInfo(overridePath).isFile()) {
        return QFileInfo(overridePath).absoluteFilePath();
    }
#ifdef Q_OS_WIN
    const auto name = QStringLiteral("mengshee-ai-chat.exe");
#else
    const auto name = QStringLiteral("mengshee-ai-chat");
#endif
    QDir directory(QCoreApplication::applicationDirPath());
    for (int depth = 0; depth < 6; ++depth) {
        for (const QString &prefix : {QString(), QStringLiteral("ai-chat/src-tauri/target/release/"), QStringLiteral("ai-chat/src-tauri/target/debug/")}) {
            const QString candidate = directory.filePath(prefix + name);
            if (QFileInfo(candidate).isFile()) {
                return candidate;
            }
        }
        if (!directory.cdUp()) {
            break;
        }
    }
    return {};
}

bool mathJaxSelected()
{
    return qgetenv("MENGSHEE_LATEX_ENGINE") == QByteArrayLiteral("mathjax");
}

MathJaxSession::MathJaxSession(const LatexRenderRequest &request)
    : m_directory(QDir::temp().filePath(QStringLiteral("mengshee-latex-editor-XXXXXX")))
    , m_program(findTauriHelperExecutable())
{
    if (m_program.isEmpty()) {
        m_error = i18n("The Mengshee Tauri helper was not found. Build the LaTeX editor as described in the README.");
        return;
    }
    if (!m_directory.isValid()) {
        m_error = i18n("Could not create the LaTeX editor session.");
        return;
    }

    const QJsonObject editor = QJsonDocument::fromJson(request.editorData.toUtf8()).object();
    const QJsonObject input {
        {QStringLiteral("source"), request.source},
        {QStringLiteral("document"), editor.value(QStringLiteral("document")).toString()},
        {QStringLiteral("settings"), editor.value(QStringLiteral("settings")).toObject()},
        {QStringLiteral("color"), request.textColor.isValid() ? request.textColor.name() : QStringLiteral("#000000")},
        {QStringLiteral("widthPoints"), request.widthPoints > 0 ? request.widthPoints : 360.0},
        {QStringLiteral("fontSizePoints"), request.fontSizePoints > 0 ? request.fontSizePoints : 10.0},
    };
    const QByteArray data = QJsonDocument(input).toJson(QJsonDocument::Compact);
    QFile file(m_directory.filePath(QStringLiteral("request.json")));
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush()) {
        m_error = i18n("Could not send the note to the LaTeX editor.");
    }
}

QString MathJaxSession::error() const
{
    return m_error;
}

void MathJaxSession::start(QProcess &process, bool interactive, quintptr parentWindow) const
{
    QStringList arguments {interactive ? QStringLiteral("--latex-editor") : QStringLiteral("--latex-render"), m_directory.path()};
    if (parentWindow != 0) {
        arguments << QStringLiteral("--parent-hwnd") << QString::number(parentWindow);
    }
#ifdef Q_OS_WIN
    ServiceLocation service;
    {
        const QMutexLocker lock(&serviceMutex);
        service = interactive ? editService : renderService;
    }
    if (service.program == m_program && !service.directory.isEmpty()) {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(interactive ? QStringLiteral("MENGSHEE_LATEX_EDIT_SERVICE") : QStringLiteral("MENGSHEE_LATEX_RENDER_SERVICE"), service.directory);
        process.setProcessEnvironment(environment);
    }
#endif
    process.start(m_program, arguments);
}

MathJaxSession::Result MathJaxSession::result() const
{
    Result result;
    QFile response(m_directory.filePath(QStringLiteral("response.json")));
    constexpr qint64 maxResponseSize = 6 * 1024 * 1024;
    if (!response.open(QIODevice::ReadOnly) || response.size() > maxResponseSize) {
        result.error = i18n("The LaTeX editor closed without a valid response.");
        return result;
    }
    const QJsonObject object = QJsonDocument::fromJson(response.read(maxResponseSize + 1)).object();
    result.error = object.value(QStringLiteral("error")).toString();
    result.cancelled = object.value(QStringLiteral("cancelled")).toBool();
    if (!result.error.isEmpty() || result.cancelled) {
        return result;
    }
    result.edited = object.value(QStringLiteral("result")).isObject() ? object.value(QStringLiteral("result")).toObject() : object;
    result.pdfPath = m_directory.filePath(QStringLiteral("appearance.pdf"));
    if (!LatexRenderGuards::isUsablePdfArtifact(result.pdfPath)) {
        result.error = i18n("The LaTeX editor did not produce a usable PDF appearance.");
        result.pdfPath.clear();
    }
    return result;
}

QString MathJaxBackend::id() const
{
    return QStringLiteral("MathJax");
}

void MathJaxBackend::prewarm()
{
#ifdef Q_OS_WIN
    if (auto *application = QCoreApplication::instance()) {
        QMetaObject::invokeMethod(application, [application] {
            static QPointer<PreloadedMathJax> preloaded;
            if (preloaded || QCoreApplication::closingDown()) {
                return;
            }
            const QString program = findTauriHelperExecutable();
            if (!program.isEmpty()) {
                preloaded = new PreloadedMathJax(program, application);
            }
        }, Qt::QueuedConnection);
    }
#endif
}

LatexBackendResult MathJaxBackend::render(const LatexRenderRequest &request)
{
    const MathJaxSession session(request);
    LatexBackendResult result;
    result.diagnostic = session.error();
    if (!result.diagnostic.isEmpty()) {
        return result;
    }
    QProcess helper;
    session.start(helper, false);
    if (!helper.waitForStarted(3000)) {
        result.diagnostic = i18n("Could not start the LaTeX renderer: %1", helper.errorString());
        return result;
    }
    if (!helper.waitForFinished(45000)) {
        helper.kill();
        helper.waitForFinished(2000);
        result.diagnostic = i18n("The LaTeX renderer timed out.");
        return result;
    }
    const auto output = session.result();
    result.diagnostic = output.error;
    if (!output.error.isEmpty() || output.cancelled) {
        return result;
    }
    QFile pdf(output.pdfPath);
    if (pdf.open(QIODevice::ReadOnly)) {
        result.pdf = pdf.read(LatexRenderGuards::maxPdfBytes + 1);
        result.success = result.pdf.startsWith("%PDF-") && result.pdf.size() <= LatexRenderGuards::maxPdfBytes;
    }
    return result;
}
}
