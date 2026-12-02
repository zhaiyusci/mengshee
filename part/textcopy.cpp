/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "textcopy.h"
#include "core/document.h"
#include "core/observer.h"
#include "core/page.h"
#include "core/textreflow.h"
#include <KLocalizedString>
#include <QApplication>
#include <QClipboard>
#include <QElapsedTimer>
#include <QPointer>
#include <QProgressDialog>

namespace
{
class CopyDocumentGuard : public Okular::DocumentObserver
{
public:
    explicit CopyDocumentGuard(Okular::Document *document)
        : document(document)
    {
        document->addObserver(this);
        changed = false; // addObserver immediately supplies the current layout.
    }
    ~CopyDocumentGuard() override
    {
        if (document)
            document->removeObserver(this);
    }
    void notifySetup(const QList<Okular::Page *> &, int flags) override
    {
        if (flags & (DocumentChanged | NewLayoutForPages))
            changed = true;
    }
    QPointer<Okular::Document> document;
    bool changed = false;
};
}

bool copyReflowedText(Okular::Document *document, const QString &text, bool forceJoinHyphens, QWidget *owner, bool copySelection)
{
    if (!document || !document->isAllowed(Okular::AllowCopy))
        return false;
    Okular::TextReflowContext context;
    context.addText(text);
    if (!forceJoinHyphens && Okular::hasLineEndHyphen(text)) {
        CopyDocumentGuard guard(document);
        const QPointer<QWidget> ownerGuard(owner);
        const int count = document->pages();
        // No long-lived index: inserted/deleted pages and OCR edits must be
        // reflected in the next copy. Document already caches extracted pages.
        QProgressDialog progress(i18n("Checking document words…"), i18n("Cancel"), 0, count);
        progress.setWindowModality(Qt::ApplicationModal);
        progress.setMinimumDuration(500);
        progress.setAutoClose(false);
        progress.setAutoReset(false);
        QElapsedTimer elapsed;
        elapsed.start();
        for (int pageNumber = 0; pageNumber < count; ++pageNumber) {
            if (pageNumber == 0 || elapsed.elapsed() >= 50) {
                progress.setValue(pageNumber);
                QApplication::processEvents();
                elapsed.restart();
            }
            if (!guard.document || guard.changed || (owner && !ownerGuard) || progress.wasCanceled())
                return false;
            const auto *page = document->page(pageNumber);
            if (!page->hasTextPage())
                document->requestTextPage(pageNumber);
            if (!guard.document || guard.changed || (owner && !ownerGuard))
                return false;
            context.addText(page->text());
        }
        if (!guard.document || guard.changed || (owner && !ownerGuard) || progress.wasCanceled())
            return false;
    }
    if (!document->isAllowed(Okular::AllowCopy))
        return false;
    const QString result = Okular::removeLineBreaks(text, context, forceJoinHyphens);
    auto *clipboard = QApplication::clipboard();
    clipboard->setText(result, QClipboard::Clipboard);
    if (copySelection && clipboard->supportsSelection())
        clipboard->setText(result, QClipboard::Selection);
    return true;
}
