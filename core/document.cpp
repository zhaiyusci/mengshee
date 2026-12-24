/*
    SPDX-FileCopyrightText: 2004-2005 Enrico Ros <eros.kde@email.it>
    SPDX-FileCopyrightText: 2004-2008 Albert Astals Cid <aacid@kde.org>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017, 2018 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "document.h"
#include "document_p.h"
#include "documentcommands_p.h"
#include "readingvieweditinginterface.h"
#include "numberedcalloutnumberinginterface.h"
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits.h>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_FREEBSD)
// clang-format off
// FreeBSD really wants this include order
#include <sys/types.h>
#include <sys/sysctl.h>
// clang-format on
#include <vm/vm_param.h>
#endif

// qt/kde/system includes
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <filesystem>
#include <QLabel>
#include <QMap>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QPageSize>
#include <QPointer>
#include <QPrintDialog>
#include <QRegularExpression>
#include <QScreen>
#include <QStack>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUndoCommand>
#include <QWindow>
#include <QtAlgorithms>

#include <KApplicationTrader>
#include <KAuthorized>
#include <KConfigDialog>
#include <KFormat>
#include <KIO/Global>
#include <KIO/JobUiDelegate>
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KMacroExpander>
#include <KPluginMetaData>
#include <KProcess>
#include <KShell>
#include <kzip.h>

// local includes
#include "action.h"
#include "annotations.h"
#include "annotations_p.h"
#include "audioplayer.h"
#include "bookmarkmanager.h"
#include "chooseenginedialog_p.h"
#include "debug_p.h"
#include "form.h"
#include "generator_p.h"
#include "interfaces/configinterface.h"
#include "interfaces/guiinterface.h"
#include "interfaces/printinterface.h"
#include "interfaces/saveinterface.h"
#include "misc.h"
#include "observer.h"
#include "page.h"
#include "page_p.h"
#include "pagecontroller_p.h"
#include "script/event_p.h"
#include "scripter.h"
#include "settings_core.h"
#include "sourcereference.h"
#include "sourcereference_p.h"
#include "texteditors_p.h"
#include "tile.h"
#include "tilesmanager_p.h"
#include "utils.h"
#include "utils_p.h"
#include "view.h"
#include "view_p.h"

#include <config-okular.h>

#if HAVE_MALLOC_TRIM
#include "malloc.h"
#endif

using namespace Okular;

struct AllocatedPixmap {
    // owner of the page
    DocumentObserver *observer;
    int page;
    qulonglong memory;
    // public constructor: initialize data
    AllocatedPixmap(DocumentObserver *o, int p, qulonglong m)
        : observer(o)
        , page(p)
        , memory(m)
    {
    }
};

struct ArchiveData {
    ArchiveData()
    {
    }

    QString originalFileName;
    QTemporaryFile document;
    QTemporaryFile metadataFile;
};

struct RunningSearch {
    // store search properties
    int continueOnPage;
    RegularAreaRect continueOnMatch;
    QSet<int> highlightedPages;

    // fields related to previous searches (used for 'continueSearch')
    QString cachedString;
    Document::SearchType cachedType;
    Qt::CaseSensitivity cachedCaseSensitivity;
    bool cachedViewportMove : 1;
    bool isCurrentlySearching : 1;
    bool cachedUsesViewSession : 1;
    QColor cachedColor;
    DocumentViewSession *cachedViewSession;
    std::weak_ptr<void> cachedViewSessionLifetime;
    int pagesDone;
    quint64 generation;
    quint64 documentGeneration;
};

class Okular::DocumentViewSession::Private
{
public:
    Private(Document *owner, const DocumentViewport &initialViewport)
        : document(owner)
    {
        viewportIterator = viewportHistory.insert(viewportHistory.end(), initialViewport);
    }

    Document *document;
    std::list<DocumentViewport> viewportHistory;
    std::list<DocumentViewport>::iterator viewportIterator;
    QSet<DocumentObserver *> observers;
    std::shared_ptr<void> lifetimeToken = std::make_shared<char>();
    quint64 navigationGeneration = 0;
};

bool DocumentPrivate::observerUsesViewSession(DocumentObserver *observer) const
{
    for (const DocumentViewSession *session : std::as_const(m_viewSessions)) {
        if (session->d->observers.contains(observer)) {
            return true;
        }
    }
    return false;
}

void DocumentPrivate::notifyDefaultViewportObservers(DocumentObserver *excludeObserver, bool smoothMove, int oldPageNumber, int currentPageNumber)
{
    QList<DocumentObserver *> observers;
    for (DocumentObserver *observer : std::as_const(m_observers)) {
        if (!observerUsesViewSession(observer)) {
            observers.append(observer);
        }
    }

    // A synchronous observer callback may unregister observers or destroy the
    // Document itself. Work from a snapshot, but validate each observer against
    // the live Document before every callback and never touch this Private
    // object again after a callback without first checking the guard.
    QPointer<Document> documentGuard(m_parent);
    for (DocumentObserver *observer : std::as_const(observers)) {
        if (!documentGuard) {
            break;
        }
        Document *document = documentGuard.data();
        if (!document->d->m_observers.contains(observer) || document->d->observerUsesViewSession(observer)) {
            continue;
        }

        if (observer != excludeObserver) {
            observer->notifyViewportChanged(smoothMove);
        }

        if (!documentGuard) {
            break;
        }
        document = documentGuard.data();
        if (oldPageNumber != currentPageNumber && document->d->m_observers.contains(observer) && !document->d->observerUsesViewSession(observer)) {
            observer->notifyCurrentPageChanged(oldPageNumber, currentPageNumber);
        }
    }
}

#define foreachObserver(cmd)                                                                                                                                                                                                                   \
    {                                                                                                                                                                                                                                          \
        for (auto *it : std::as_const(d->m_observers)) {                                                                                                                                                                                       \
            it->cmd;                                                                                                                                                                                                                           \
        }                                                                                                                                                                                                                                      \
    }

#define foreachObserverD(cmd)                                                                                                                                                                                                                  \
    {                                                                                                                                                                                                                                          \
        for (auto *it : std::as_const(m_observers)) {                                                                                                                                                                                          \
            it->cmd;                                                                                                                                                                                                                           \
        }                                                                                                                                                                                                                                      \
    }

#define OKULAR_HISTORY_MAXSTEPS 100
#define OKULAR_HISTORY_SAVEDSTEPS 10

// how often to run slotTimedMemoryCheck
constexpr int kMemCheckTime = 2000; // in msec
// getFreeMemory is called every two seconds when checking to see if the system is low on memory. If this timeout was left at kMemCheckTime, half of these checks are useless (when okular is idle) since the cache is used when the cache is
// <=2 seconds old. This means that after the system is out of memory, up to 4 seconds (instead of 2) could go by before okular starts to free memory.
constexpr int kFreeMemCacheTimeout = kMemCheckTime - 100;

static bool isValidPageIndex(const QList<Page *> &pages, int page)
{
    return page >= 0 && page < pages.count();
}

static void clampViewportHistoryToPageCount(DocumentPrivate *d, int pageCount)
{
    if (!d || pageCount <= 0 || d->m_viewportHistory.empty()) {
        return;
    }

    const int lastPage = pageCount - 1;
    for (DocumentViewport &viewport : d->m_viewportHistory) {
        viewport.pageNumber = qBound(0, viewport.pageNumber, lastPage);
    }

    if (d->m_nextDocumentViewport.isValid()) {
        d->m_nextDocumentViewport.pageNumber = qBound(0, d->m_nextDocumentViewport.pageNumber, lastPage);
    }
}

/***** Document ******/

QString DocumentPrivate::pagesSizeString() const
{
    if (m_generator) {
        if (m_generator->pagesSizeMetric() != Generator::None) {
            QSizeF size = m_parent->allPagesSize();
            // Single page size
            if (size.isValid()) {
                return localizedSize(size);
            }

            // Multiple page sizes
            QHash<QString, int> pageSizeFrequencies;

            // Compute frequencies of each page size
            for (const Page *page : std::as_const(m_pagesVector)) {
                QString sizeString = localizedSize(QSizeF(page->width(), page->height()));
                pageSizeFrequencies[sizeString] = pageSizeFrequencies.value(sizeString, 0) + 1;
            }

            // Figure out which page size is most frequent
            int largestFrequencySeen = 0;
            QString mostCommonPageSize;
            for (const auto &[key, value] : pageSizeFrequencies.asKeyValueRange()) {
                if (value > largestFrequencySeen) {
                    largestFrequencySeen = value;
                    mostCommonPageSize = key;
                }
            }
            QString finalText = i18nc("@info %1 is a page size", "Most pages are %1.", mostCommonPageSize);

            return finalText;
        } else {
            return QString();
        }
    } else {
        return QString();
    }
}

QString DocumentPrivate::namePaperSize(double inchesWidth, double inchesHeight) const
{
    const QPageLayout::Orientation orientation = inchesWidth > inchesHeight ? QPageLayout::Landscape : QPageLayout::Portrait;

    const QSize pointsSize(inchesWidth * 72.0, inchesHeight * 72.0);
    const QPageSize::PageSizeId paperSize = QPageSize::id(pointsSize, QPageSize::FuzzyOrientationMatch);

    const QString paperName = QPageSize::name(paperSize);

    if (orientation == QPageLayout::Portrait) {
        return i18nc("paper type and orientation (eg: Portrait A4)", "Portrait %1", paperName);
    } else {
        return i18nc("paper type and orientation (eg: Portrait A4)", "Landscape %1", paperName);
    }
}

QString DocumentPrivate::localizedSize(const QSizeF size) const
{
    double inchesWidth = 0, inchesHeight = 0;
    switch (m_generator->pagesSizeMetric()) {
    case Generator::Points:
        inchesWidth = size.width() / 72.0;
        inchesHeight = size.height() / 72.0;
        break;

    case Generator::Pixels: {
        const QSizeF dpi = m_generator->dpi();
        inchesWidth = size.width() / dpi.width();
        inchesHeight = size.height() / dpi.height();
    } break;

    case Generator::None:
        break;
    }
    if (QLocale::system().measurementSystem() == QLocale::ImperialSystem) {
        return i18nc("%1 is width, %2 is height, %3 is paper size name", "%1 × %2 in (%3)", inchesWidth, inchesHeight, namePaperSize(inchesWidth, inchesHeight));
    } else {
        return i18nc("%1 is width, %2 is height, %3 is paper size name", "%1 × %2 mm (%3)", QString::number(inchesWidth * 25.4, 'd', 0), QString::number(inchesHeight * 25.4, 'd', 0), namePaperSize(inchesWidth, inchesHeight));
    }
}

qulonglong DocumentPrivate::calculateMemoryToFree()
{
    // [MEM] choose memory parameters based on configuration profile
    qulonglong clipValue = 0;
    qulonglong memoryToFree = 0;

    switch (SettingsCore::memoryLevel()) {
    case SettingsCore::EnumMemoryLevel::Low:
        memoryToFree = m_allocatedPixmapsTotalMemory;
        break;

    case SettingsCore::EnumMemoryLevel::Normal: {
        qulonglong thirdTotalMemory = getTotalMemory() / 3;
        qulonglong freeMemory = getFreeMemory();
        if (m_allocatedPixmapsTotalMemory > thirdTotalMemory) {
            memoryToFree = m_allocatedPixmapsTotalMemory - thirdTotalMemory;
        }
        if (m_allocatedPixmapsTotalMemory > freeMemory) {
            clipValue = (m_allocatedPixmapsTotalMemory - freeMemory) / 2;
        }
    } break;

    case SettingsCore::EnumMemoryLevel::Aggressive: {
        qulonglong freeMemory = getFreeMemory();
        if (m_allocatedPixmapsTotalMemory > freeMemory) {
            clipValue = (m_allocatedPixmapsTotalMemory - freeMemory) / 2;
        }
    } break;
    case SettingsCore::EnumMemoryLevel::Greedy: {
        qulonglong freeSwap;
        qulonglong freeMemory = getFreeMemory(&freeSwap);
        const qulonglong memoryLimit = qMin(qMax(freeMemory, getTotalMemory() / 2), freeMemory + freeSwap);
        if (m_allocatedPixmapsTotalMemory > memoryLimit) {
            clipValue = (m_allocatedPixmapsTotalMemory - memoryLimit) / 2;
        }
    } break;
    }

    if (clipValue > memoryToFree) {
        memoryToFree = clipValue;
    }

    return memoryToFree;
}

void DocumentPrivate::cleanupPixmapMemory()
{
    cleanupPixmapMemory(calculateMemoryToFree());
}

void DocumentPrivate::cleanupPixmapMemory(qulonglong memoryToFree)
{
    if (memoryToFree < 1) {
        return;
    }

    const int currentViewportPage = (*m_viewportIterator).pageNumber;

    // Create a QMap of visible rects, indexed by page number
    QMap<int, VisiblePageRect *> visibleRects;
    for (auto *it : std::as_const(m_pageRects)) {
        visibleRects.insert(it->pageNumber, it);
    }

    // Free memory starting from pages that are farthest from the current one
    int pagesFreed = 0;
    while (memoryToFree > 0) {
        AllocatedPixmap *p = searchLowestPriorityPixmap(true, true);
        if (!p) { // No pixmap to remove
            break;
        }

        qCDebug(OkularCoreDebug).nospace() << "Evicting cache pixmap observer=" << p->observer << " page=" << p->page;

        // m_allocatedPixmapsTotalMemory can't underflow because we always add or remove
        // the memory used by the AllocatedPixmap so at most it can reach zero
        m_allocatedPixmapsTotalMemory -= p->memory;
        // Make sure memoryToFree does not underflow
        if (p->memory > memoryToFree) {
            memoryToFree = 0;
        } else {
            memoryToFree -= p->memory;
        }
        pagesFreed++;
        // delete pixmap
        m_pagesVector.at(p->page)->deletePixmap(p->observer);
        // delete allocation descriptor
        delete p;
    }

    // If we're still on low memory, try to free individual tiles

    // Store pages that weren't completely removed

    std::list<AllocatedPixmap *> pixmapsToKeep;
    while (memoryToFree > 0) {
        int clean_hits = 0;
        for (DocumentObserver *observer : std::as_const(m_observers)) {
            AllocatedPixmap *p = searchLowestPriorityPixmap(false, true, observer);
            if (!p) { // No pixmap to remove
                continue;
            }

            clean_hits++;

            TilesManager *tilesManager = m_pagesVector.at(p->page)->d->tilesManager(observer);
            if (tilesManager && tilesManager->totalMemory() > 0) {
                qulonglong memoryDiff = p->memory;
                NormalizedRect visibleRect;
                if (visibleRects.contains(p->page)) {
                    visibleRect = visibleRects[p->page]->rect;
                }

                // Free non visible tiles
                tilesManager->cleanupPixmapMemory(memoryToFree, visibleRect, currentViewportPage);

                p->memory = tilesManager->totalMemory();
                memoryDiff -= p->memory;
                memoryToFree = (memoryDiff < memoryToFree) ? (memoryToFree - memoryDiff) : 0;
                m_allocatedPixmapsTotalMemory -= memoryDiff;

                if (p->memory > 0) {
                    pixmapsToKeep.push_back(p);
                } else {
                    delete p;
                }
            } else {
                pixmapsToKeep.push_back(p);
            }
        }

        if (clean_hits == 0) {
            break;
        }
    }

    m_allocatedPixmaps.splice(m_allocatedPixmaps.end(), pixmapsToKeep);
    Q_UNUSED(pagesFreed);
    // p--rintf("freeMemory A:[%d -%d = %d] \n", m_allocatedPixmaps.count() + pagesFreed, pagesFreed, m_allocatedPixmaps.count() );
}

/* Returns the next pixmap to evict from cache, or NULL if no suitable pixmap
 * if found. If unloadableOnly is set, only unloadable pixmaps are returned. If
 * thenRemoveIt is set, the pixmap is removed from m_allocatedPixmaps before
 * returning it
 */
AllocatedPixmap *DocumentPrivate::searchLowestPriorityPixmap(bool unloadableOnly, bool thenRemoveIt, DocumentObserver *observer)
{
    auto pIt = m_allocatedPixmaps.begin();
    auto pEnd = m_allocatedPixmaps.end();
    auto farthestPixmap = pEnd;
    const int currentViewportPage = m_viewportIterator->pageNumber;

    /* Find the pixmap that is farthest from the current viewport */
    int maxDistance = -1;
    while (pIt != pEnd) {
        const AllocatedPixmap *p = *pIt;
        // Filter by observer
        if (observer == nullptr || p->observer == observer) {
            const int distance = qAbs(p->page - currentViewportPage);
            if (maxDistance < distance && (!unloadableOnly || p->observer->canUnloadPixmap(p->page))) {
                maxDistance = distance;
                farthestPixmap = pIt;
            }
        }
        ++pIt;
    }

    /* No pixmap to remove */
    if (farthestPixmap == pEnd) {
        return nullptr;
    }

    AllocatedPixmap *selectedPixmap = *farthestPixmap;
    if (thenRemoveIt) {
        m_allocatedPixmaps.erase(farthestPixmap);
    }
    return selectedPixmap;
}

qulonglong DocumentPrivate::getTotalMemory()
{
    static qulonglong cachedValue = 0;
    if (cachedValue) {
        return cachedValue;
    }

#if defined(Q_OS_LINUX)
    // if /proc/meminfo doesn't exist, return 128MB
    QFile memFile(QStringLiteral("/proc/meminfo"));
    if (!memFile.open(QIODevice::ReadOnly)) {
        return (cachedValue = 134217728);
    }

    QTextStream readStream(&memFile);
    while (true) {
        QString entry = readStream.readLine();
        if (entry.isNull()) {
            break;
        }
        if (entry.startsWith(QLatin1String("MemTotal:"))) {
            return (cachedValue = (Q_UINT64_C(1024) * entry.section(QLatin1Char(' '), -2, -2).toULongLong()));
        }
    }
#elif defined(Q_OS_FREEBSD)
    qulonglong physmem;
    int mib[] = {CTL_HW, HW_PHYSMEM};
    size_t len = sizeof(physmem);
    if (sysctl(mib, 2, &physmem, &len, NULL, 0) == 0) {
        return (cachedValue = physmem);
    }
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX stat;
    stat.dwLength = sizeof(stat);
    GlobalMemoryStatusEx(&stat);

    return (cachedValue = stat.ullTotalPhys);
#endif
    return (cachedValue = 134217728);
}

qulonglong DocumentPrivate::getFreeMemory(qulonglong *freeSwap)
{
    static QDeadlineTimer cacheTimer(0);
    static qulonglong cachedValue = 0;
    static qulonglong cachedFreeSwap = 0;

    if (!cacheTimer.hasExpired()) {
        if (freeSwap) {
            *freeSwap = cachedFreeSwap;
        }
        return cachedValue;
    }

    /* Initialize the returned free swap value to 0. It is overwritten if the
     * actual value is available */
    if (freeSwap) {
        *freeSwap = 0;
    }

#if defined(Q_OS_LINUX)
    // if /proc/meminfo doesn't exist, return MEMORY FULL
    QFile memFile(QStringLiteral("/proc/meminfo"));
    if (!memFile.open(QIODevice::ReadOnly)) {
        return 0;
    }

    // read /proc/meminfo and sum up the contents of 'MemFree', 'Buffers'
    // and 'Cached' fields. consider swapped memory as used memory.
    qulonglong memoryFree = 0;
    QString entry;
    QTextStream readStream(&memFile);
    static const int nElems = 5;
    const QString names[nElems] = {QStringLiteral("MemFree:"), QStringLiteral("Buffers:"), QStringLiteral("Cached:"), QStringLiteral("SwapFree:"), QStringLiteral("SwapTotal:")};
    qulonglong values[nElems] = {0, 0, 0, 0, 0};
    bool foundValues[nElems] = {false, false, false, false, false};
    while (true) {
        entry = readStream.readLine();
        if (entry.isNull()) {
            break;
        }
        for (int i = 0; i < nElems; ++i) {
            if (entry.startsWith(names[i])) {
                values[i] = entry.section(QLatin1Char(' '), -2, -2).toULongLong(&foundValues[i]);
            }
        }
    }
    memFile.close();
    bool found = true;
    for (int i = 0; found && i < nElems; ++i) {
        found = found && foundValues[i];
    }
    if (found) {
        /* MemFree + Buffers + Cached - SwapUsed =
         * = MemFree + Buffers + Cached - (SwapTotal - SwapFree) =
         * = MemFree + Buffers + Cached + SwapFree - SwapTotal */
        memoryFree = values[0] + values[1] + values[2] + values[3];
        if (values[4] > memoryFree) {
            memoryFree = 0;
        } else {
            memoryFree -= values[4];
        }
    } else {
        return 0;
    }

    cacheTimer.setRemainingTime(kFreeMemCacheTimeout);

    if (freeSwap) {
        *freeSwap = (cachedFreeSwap = (Q_UINT64_C(1024) * values[3]));
    }
    return (cachedValue = (Q_UINT64_C(1024) * memoryFree));
#elif defined(Q_OS_FREEBSD)
    qulonglong cache, inact, free, psize;
    size_t cachelen, inactlen, freelen, psizelen;
    cachelen = sizeof(cache);
    inactlen = sizeof(inact);
    freelen = sizeof(free);
    psizelen = sizeof(psize);
    // sum up inactive, cached and free memory
    if (sysctlbyname("vm.stats.vm.v_cache_count", &cache, &cachelen, NULL, 0) == 0 && sysctlbyname("vm.stats.vm.v_inactive_count", &inact, &inactlen, NULL, 0) == 0 &&
        sysctlbyname("vm.stats.vm.v_free_count", &free, &freelen, NULL, 0) == 0 && sysctlbyname("vm.stats.vm.v_page_size", &psize, &psizelen, NULL, 0) == 0) {
        cacheTimer.setRemainingTime(kFreeMemCacheTimeout);
        return (cachedValue = (cache + inact + free) * psize);
    } else {
        return 0;
    }
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX stat;
    stat.dwLength = sizeof(stat);
    GlobalMemoryStatusEx(&stat);

    cacheTimer.setRemainingTime(kFreeMemCacheTimeout);

    if (freeSwap)
        *freeSwap = (cachedFreeSwap = stat.ullAvailPageFile);
    return (cachedValue = stat.ullAvailPhys);
#else
    // tell the memory is full.. will act as in LOW profile
    return 0;
#endif
}

bool DocumentPrivate::loadDocumentInfo(LoadDocumentInfoFlags loadWhat)
// note: load data and stores it internally (document or pages). observers
// are still uninitialized at this point so don't access them
{
    // qCDebug(OkularCoreDebug).nospace() << "Using '" << d->m_xmlFileName << "' as document info file.";
    if (m_xmlFileName.isEmpty()) {
        return false;
    }

    QFile infoFile(m_xmlFileName);
    return loadDocumentInfo(infoFile, loadWhat);
}

bool DocumentPrivate::loadDocumentInfo(QFile &infoFile, LoadDocumentInfoFlags loadWhat)
{
    if (!infoFile.exists() || !infoFile.open(QIODevice::ReadOnly)) {
        // Use the default layout provided by the generator
        if (loadWhat & LoadGeneralInfo) {
            Generator::PageLayout defaultViewMode = m_generator->defaultPageLayout();
            if (defaultViewMode == Generator::NoLayout) {
                return false;
            }

            for (View *view : std::as_const(m_views)) {
                setDefaultViewMode(view, defaultViewMode);
            }
        }
        return false;
    }

    // Load DOM from XML file
    QDomDocument doc(QStringLiteral("documentInfo"));
    if (!doc.setContent(&infoFile)) {
        qCDebug(OkularCoreDebug) << "Can't load XML pair! Check for broken xml.";
        infoFile.close();
        return false;
    }
    infoFile.close();

    QDomElement root = doc.documentElement();

    if (root.tagName() != QLatin1String("documentInfo")) {
        return false;
    }

    bool loadedAnything = false; // set if something gets actually loaded

    // Parse the DOM tree
    QDomNode topLevelNode = root.firstChild();
    while (topLevelNode.isElement()) {
        QString catName = topLevelNode.toElement().tagName();

        // Restore page attributes (bookmark, annotations, ...) from the DOM
        if (catName == QLatin1String("pageList") && (loadWhat & LoadPageInfo)) {
            QDomNode pageNode = topLevelNode.firstChild();
            while (pageNode.isElement()) {
                QDomElement pageElement = pageNode.toElement();
                if (pageElement.hasAttribute(QStringLiteral("number"))) {
                    // get page number (node's attribute)
                    bool ok;
                    int pageNumber = pageElement.attribute(QStringLiteral("number")).toInt(&ok);

                    // pass the domElement to the right page, to read config data from
                    if (ok && pageNumber >= 0 && pageNumber < (int)m_pagesVector.count()) {
                        if (m_pagesVector[pageNumber]->d->restoreLocalContents(pageElement)) {
                            loadedAnything = true;
                        }
                    }
                }
                pageNode = pageNode.nextSibling();
            }
        }

        // Restore 'general info' from the DOM
        else if (catName == QLatin1String("generalInfo") && (loadWhat & LoadGeneralInfo)) {
            QDomNode infoNode = topLevelNode.firstChild();
            while (infoNode.isElement()) {
                QDomElement infoElement = infoNode.toElement();

                // restore viewports history
                if (infoElement.tagName() == QLatin1String("history") && SettingsCore::continueFromLastViewedPage()) {
                    // clear history
                    m_viewportHistory.clear();
                    // append old viewports
                    QDomNode historyNode = infoNode.firstChild();
                    while (historyNode.isElement()) {
                        QDomElement historyElement = historyNode.toElement();
                        if (historyElement.hasAttribute(QStringLiteral("viewport"))) {
                            QString vpString = historyElement.attribute(QStringLiteral("viewport"));
                            m_viewportIterator = m_viewportHistory.insert(m_viewportHistory.end(), DocumentViewport(vpString));
                            loadedAnything = true;
                        }
                        historyNode = historyNode.nextSibling();
                    }
                    // consistency check
                    if (m_viewportHistory.empty()) {
                        m_viewportIterator = m_viewportHistory.insert(m_viewportHistory.end(), DocumentViewport());
                    }
                } else if (infoElement.tagName() == QLatin1String("rotation")) {
                    QString str = infoElement.text();
                    bool ok = true;
                    int newrotation = !str.isEmpty() ? (str.toInt(&ok) % 4) : 0;
                    if (ok && newrotation != 0) {
                        setRotationInternal(newrotation, false);
                        loadedAnything = true;
                    }
                } else if (infoElement.tagName() == QLatin1String("views")) {
                    QDomNode viewNode = infoNode.firstChild();
                    while (viewNode.isElement()) {
                        QDomElement viewElement = viewNode.toElement();
                        if (viewElement.tagName() == QLatin1String("view")) {
                            const QString viewName = viewElement.attribute(QStringLiteral("name"));
                            for (View *view : std::as_const(m_views)) {
                                if (view->name() == viewName) {
                                    loadViewsInfo(view, viewElement);
                                    loadedAnything = true;
                                    break;
                                }
                            }
                        }
                        viewNode = viewNode.nextSibling();
                    }
                }
                infoNode = infoNode.nextSibling();
            }
        }

        topLevelNode = topLevelNode.nextSibling();
    } // </documentInfo>

    return loadedAnything;
}

void DocumentPrivate::loadViewsInfo(View *view, const QDomElement &e)
{
    QDomNode viewNode = e.firstChild();
    while (viewNode.isElement()) {
        QDomElement viewElement = viewNode.toElement();

        if (viewElement.tagName() == QLatin1String("zoom")) {
            const QString valueString = viewElement.attribute(QStringLiteral("value"));
            bool newzoom_ok = true;
            const double newzoom = !valueString.isEmpty() ? valueString.toDouble(&newzoom_ok) : 1.0;
            if (newzoom_ok && newzoom != 0 && view->supportsCapability(View::Zoom) && (view->capabilityFlags(View::Zoom) & (View::CapabilityRead | View::CapabilitySerializable))) {
                view->setCapability(View::Zoom, newzoom);
            }
            const QString modeString = viewElement.attribute(QStringLiteral("mode"));
            bool newmode_ok = true;
            const int newmode = !modeString.isEmpty() ? modeString.toInt(&newmode_ok) : 2;
            if (newmode_ok && view->supportsCapability(View::ZoomModality) && (view->capabilityFlags(View::ZoomModality) & (View::CapabilityRead | View::CapabilitySerializable))) {
                view->setCapability(View::ZoomModality, newmode);
            }
        } else if (viewElement.tagName() == QLatin1String("viewMode")) {
            const QString modeString = viewElement.attribute(QStringLiteral("mode"));
            bool newmode_ok = true;
            const int newmode = !modeString.isEmpty() ? modeString.toInt(&newmode_ok) : 2;
            if (newmode_ok && view->supportsCapability(View::ViewModeModality) && (view->capabilityFlags(View::ViewModeModality) & (View::CapabilityRead | View::CapabilitySerializable))) {
                view->setCapability(View::ViewModeModality, newmode);
            }
        } else if (viewElement.tagName() == QLatin1String("continuous")) {
            const QString modeString = viewElement.attribute(QStringLiteral("mode"));
            bool newmode_ok = true;
            const int newmode = !modeString.isEmpty() ? modeString.toInt(&newmode_ok) : 2;
            if (newmode_ok && view->supportsCapability(View::Continuous) && (view->capabilityFlags(View::Continuous) & (View::CapabilityRead | View::CapabilitySerializable))) {
                view->setCapability(View::Continuous, newmode);
            }
        } else if (viewElement.tagName() == QLatin1String("trimMargins")) {
            const QString valueString = viewElement.attribute(QStringLiteral("value"));
            bool newmode_ok = true;
            const int newmode = !valueString.isEmpty() ? valueString.toInt(&newmode_ok) : 2;
            if (newmode_ok && view->supportsCapability(View::TrimMargins) && (view->capabilityFlags(View::TrimMargins) & (View::CapabilityRead | View::CapabilitySerializable))) {
                view->setCapability(View::TrimMargins, newmode);
            }
        }

        viewNode = viewNode.nextSibling();
    }
}

void DocumentPrivate::setDefaultViewMode(View *view, Generator::PageLayout defaultViewMode)
{
    if (view->supportsCapability(View::ViewModeModality) && (view->capabilityFlags(View::ViewModeModality) & (View::CapabilityRead | View::CapabilitySerializable))) {
        view->setCapability(View::ViewModeModality, (int)defaultViewMode);
    }

    if (SettingsCore::useFileInfoForViewContinuous()) {
        if (view->supportsCapability(View::Continuous) && (view->capabilityFlags(View::Continuous) & (View::CapabilityRead | View::CapabilitySerializable))) {
            view->setCapability(View::Continuous, (int)m_generator->defaultPageContinuous());
        }
    }
}

void DocumentPrivate::saveViewsInfo(View *view, QDomElement &e) const
{
    if (view->supportsCapability(View::Zoom) && (view->capabilityFlags(View::Zoom) & (View::CapabilityRead | View::CapabilitySerializable)) && view->supportsCapability(View::ZoomModality) &&
        (view->capabilityFlags(View::ZoomModality) & (View::CapabilityRead | View::CapabilitySerializable))) {
        QDomElement zoomEl = e.ownerDocument().createElement(QStringLiteral("zoom"));
        e.appendChild(zoomEl);
        bool ok = true;
        const double zoom = view->capability(View::Zoom).toDouble(&ok);
        if (ok && zoom != 0) {
            zoomEl.setAttribute(QStringLiteral("value"), QString::number(zoom));
        }
        const int mode = view->capability(View::ZoomModality).toInt(&ok);
        if (ok) {
            zoomEl.setAttribute(QStringLiteral("mode"), mode);
        }
    }
    if (view->supportsCapability(View::Continuous) && (view->capabilityFlags(View::Continuous) & (View::CapabilityRead | View::CapabilitySerializable))) {
        QDomElement contEl = e.ownerDocument().createElement(QStringLiteral("continuous"));
        e.appendChild(contEl);
        const bool mode = view->capability(View::Continuous).toBool();
        contEl.setAttribute(QStringLiteral("mode"), mode);
    }
    if (view->supportsCapability(View::ViewModeModality) && (view->capabilityFlags(View::ViewModeModality) & (View::CapabilityRead | View::CapabilitySerializable))) {
        QDomElement viewEl = e.ownerDocument().createElement(QStringLiteral("viewMode"));
        e.appendChild(viewEl);
        bool ok = true;
        const int mode = view->capability(View::ViewModeModality).toInt(&ok);
        if (ok) {
            viewEl.setAttribute(QStringLiteral("mode"), mode);
        }
    }
    if (view->supportsCapability(View::TrimMargins) && (view->capabilityFlags(View::TrimMargins) & (View::CapabilityRead | View::CapabilitySerializable))) {
        QDomElement contEl = e.ownerDocument().createElement(QStringLiteral("trimMargins"));
        e.appendChild(contEl);
        const bool value = view->capability(View::TrimMargins).toBool();
        contEl.setAttribute(QStringLiteral("value"), value);
    }
}

QUrl DocumentPrivate::giveAbsoluteUrl(const QString &fileName) const
{
    if (!QDir::isRelativePath(fileName)) {
        return QUrl::fromLocalFile(fileName);
    }

    if (!m_url.isValid()) {
        return QUrl();
    }

    return QUrl(KIO::upUrl(m_url).toString() + fileName);
}

bool DocumentPrivate::openRelativeFile(const QString &fileName)
{
    const QUrl newUrl = giveAbsoluteUrl(fileName);
    if (newUrl.isEmpty()) {
        return false;
    }

    qCDebug(OkularCoreDebug).nospace() << "openRelativeFile: '" << newUrl << "'";

    QPointer<Document> documentGuard(m_parent);
    Q_EMIT m_parent->openUrl(newUrl);
    return documentGuard && documentGuard->d->m_url == newUrl;
}

Generator *DocumentPrivate::loadGeneratorLibrary(const KPluginMetaData &service)
{
    const auto result = KPluginFactory::instantiatePlugin<Okular::Generator>(service);

    if (!result) {
        qCWarning(OkularCoreDebug).nospace() << "Failed to load plugin " << service.fileName() << ": " << result.errorText;
        return nullptr;
    }

    GeneratorInfo info(result.plugin, service);
    m_loadedGenerators.insert(service.pluginId(), info);
    return result.plugin;
}

void DocumentPrivate::loadServiceList(const QList<KPluginMetaData> &offers)
{
    int count = offers.count();
    if (count <= 0) {
        return;
    }

    for (const auto &offer : std::as_const(offers)) {
        auto id = offer.pluginId();
        // don't load already loaded generators
        if (m_loadedGenerators.contains(id)) {
            continue;
        }

        auto *g = loadGeneratorLibrary(offer);
        (void)g;
    }
}

void DocumentPrivate::cacheExportFormats()
{
    if (m_exportCached) {
        return;
    }

    const auto formats = m_generator->exportFormats();
    for (const auto &format : formats) {
        if (format.mimeType().name() == QLatin1String("text/plain")) {
            m_exportToText = format;
        } else {
            m_exportFormats.append(format);
        }
    }

    m_exportCached = true;
}

ConfigInterface *DocumentPrivate::generatorConfig(GeneratorInfo &info)
{
    return qobject_cast<Okular::ConfigInterface *>(info.generator);
}

SaveInterface *DocumentPrivate::generatorSave(GeneratorInfo &info)
{
    return qobject_cast<Okular::SaveInterface *>(info.generator);
}

Document::OpenResult DocumentPrivate::openDocumentInternal(const KPluginMetaData &offer, bool isstdin, const QString &docFile, const QByteArray &filedata, const QString &password)
{
    QString propName = offer.pluginId();
    QHash<QString, GeneratorInfo>::const_iterator genIt = m_loadedGenerators.constFind(propName);
    m_walletGenerator = nullptr;
    if (genIt != m_loadedGenerators.constEnd()) {
        m_generator = genIt.value().generator;
    } else {
        m_generator = loadGeneratorLibrary(offer);
        if (!m_generator) {
            return Document::OpenError;
        }
        genIt = m_loadedGenerators.constFind(propName);
        Q_ASSERT(genIt != m_loadedGenerators.constEnd());
    }
    Q_ASSERT_X(m_generator, "Document::load()", "null generator?!");

    m_generator->d_func()->m_document = this;

    // connect error reporting signals
    m_openError.clear();
    QMetaObject::Connection errorToOpenErrorConnection = QObject::connect(m_generator, &Generator::error, m_parent, [this](const QString &message) { m_openError = message; });
    QObject::connect(m_generator, &Generator::warning, m_parent, &Document::warning);
    QObject::connect(m_generator, &Generator::notice, m_parent, &Document::notice);

    QApplication::setOverrideCursor(Qt::WaitCursor);

    const QWindow *window = m_widget && m_widget->window() ? m_widget->window()->windowHandle() : nullptr;
    const QSizeF dpi = Utils::realDpi(window);
    qCDebug(OkularCoreDebug) << "Output DPI:" << dpi;
    m_generator->setDPI(dpi);

    Document::OpenResult openResult = Document::OpenError;
    if (!isstdin) {
        openResult = m_generator->loadDocumentWithPassword(docFile, m_pagesVector, password);
    } else if (!filedata.isEmpty()) {
        if (m_generator->hasFeature(Generator::ReadRawData)) {
            openResult = m_generator->loadDocumentFromDataWithPassword(filedata, m_pagesVector, password);
        } else {
            m_tempFile = new QTemporaryFile();
            if (!m_tempFile->open()) {
                delete m_tempFile;
                m_tempFile = nullptr;
            } else {
                m_tempFile->write(filedata);
                QString tmpFileName = m_tempFile->fileName();
                m_tempFile->close();
                openResult = m_generator->loadDocumentWithPassword(tmpFileName, m_pagesVector, password);
            }
        }
    }

    QApplication::restoreOverrideCursor();
    if (openResult != Document::OpenSuccess || m_pagesVector.size() <= 0) {
        m_generator->d_func()->m_document = nullptr;
        QObject::disconnect(m_generator, nullptr, m_parent, nullptr);

        // TODO this is a bit of a hack, since basically means that
        // you can only call walletDataForFile after calling openDocument
        // but since in reality it's what happens I've decided not to refactor/break API
        // One solution is just kill walletDataForFile and make OpenResult be an object
        // where the wallet data is also returned when OpenNeedsPassword
        m_walletGenerator = m_generator;
        m_generator = nullptr;

        qDeleteAll(m_pagesVector);
        m_pagesVector.clear();
        delete m_tempFile;
        m_tempFile = nullptr;

        // TODO: Q_EMIT a message telling the document is empty
        if (openResult == Document::OpenSuccess) {
            openResult = Document::OpenError;
        }
    } else {
        /*
         * Now that the document is opened, the tab (if using tabs) is visible, which means that
         * we can now connect the error reporting signal directly to the parent
         */

        QObject::disconnect(errorToOpenErrorConnection);
        QObject::connect(m_generator, &Generator::error, m_parent, &Document::error);
    }

    return openResult;
}

bool DocumentPrivate::savePageDocumentInfo(QTemporaryFile *infoFile, int what) const
{
    if (infoFile->open()) {
        // 1. Create DOM
        QDomDocument doc(QStringLiteral("documentInfo"));
        QDomProcessingInstruction xmlPi = doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"utf-8\""));
        doc.appendChild(xmlPi);
        QDomElement root = doc.createElement(QStringLiteral("documentInfo"));
        doc.appendChild(root);

        // 2.1. Save page attributes (bookmark state, annotations, ... ) to DOM
        QDomElement pageList = doc.createElement(QStringLiteral("pageList"));
        root.appendChild(pageList);
        // <page list><page number='x'>.... </page> save pages that hold data
        for (Page *const page : m_pagesVector) {
            page->d->saveLocalContents(pageList, doc, PageItems(what));
        }

        // 3. Save DOM to XML file
        QString xml = doc.toString();

        QTextStream os(infoFile);
        os.setEncoding(QStringConverter::Utf8);
        os << xml;
        return true;
    }
    return false;
}

DocumentViewport DocumentPrivate::nextDocumentViewport() const
{
    DocumentViewport ret = m_nextDocumentViewport;
    if (!m_nextDocumentDestination.isEmpty() && m_generator) {
        DocumentViewport vp(m_parent->metaData(QStringLiteral("NamedViewport"), m_nextDocumentDestination).toString());
        if (vp.isValid()) {
            ret = vp;
        }
    }
    if (m_alignNextDocumentTarget && ret.rePos.enabled) {
        ret.rePos.pos = DocumentViewport::TopInset;
    }
    return ret;
}

void DocumentPrivate::performAddPageAnnotation(int page, Annotation *annotation, int index)
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);
    AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;

    // find out the page to attach annotation
    Page *kp = m_pagesVector.value(page, nullptr);
    if (!m_generator || !kp || !annotation) {
        return;
    }

    // the annotation belongs already to a page
    if (annotation->d_ptr->m_page) {
        return;
    }

    // add annotation to the page
    kp->addAnnotation(annotation);

    // tell the annotation proxy
    if (proxy && proxy->supports(AnnotationProxy::Addition)) {
        proxy->notifyAddition(annotation, page);
    }

    // The generator has created its native object. Finish insertion before
    // observers see the page, without recording a separate order change.
    if (index >= 0) {
        setAnnotationPosition(page, annotation, index, true);
    }

    // notify observers about the change
    notifyAnnotationChanges(page);

    if (annotation->flags() & Annotation::ExternallyDrawn) {
        // Redraw everything, including ExternallyDrawn annotations
        refreshPixmaps(page);
    }
}

bool DocumentPrivate::setAnnotationPosition(int page, Annotation *annotation, int index, bool inserting)
{
    Page *kp = m_pagesVector.value(page);
    if (!kp || !annotation || index < 0 || index >= kp->m_annotations.size()) {
        return false;
    }
    const int from = kp->m_annotations.indexOf(annotation);
    if (from < 0 || (from == index && !inserting)) {
        return false;
    }

    if (annotation->flags() & Annotation::ExternallyDrawn) {
        auto *iface = qobject_cast<SaveInterface *>(m_generator);
        AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;
        if (!proxy || !proxy->supports(AnnotationProxy::Reordering)) {
            return false;
        }
        auto order = kp->m_annotations;
        order.move(from, index);
        if (!proxy->reorderAnnotations(page, order, inserting ? annotation : nullptr)) {
            return false;
        }
    }
    if (from != index) {
        kp->d->moveAnnotation(from, index);
    }
    return true;
}

bool DocumentPrivate::performReorderPageAnnotation(int page, Annotation *annotation, int index)
{
    if (!setAnnotationPosition(page, annotation, index, false)) {
        return false;
    }
    notifyAnnotationChanges(page);
    refreshPixmaps(page);
    return true;
}

void DocumentPrivate::performRemovePageAnnotation(int page, Annotation *annotation)
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);
    AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;
    bool isExternallyDrawn;

    // find out the page
    Page *kp = m_pagesVector.value(page, nullptr);
    if (!m_generator || !kp || !annotation) {
        return;
    }

    if (annotation->flags() & Annotation::ExternallyDrawn) {
        isExternallyDrawn = true;
    } else {
        isExternallyDrawn = false;
    }

    // try to remove the annotation
    if (m_parent->canRemovePageAnnotation(annotation)) {
        // tell the annotation proxy
        if (proxy && proxy->supports(AnnotationProxy::Removal)) {
            proxy->notifyRemoval(annotation, page);
        }

        kp->removeAnnotation(annotation); // The undo command owns the detached object.

        // in case of success, notify observers about the change
        notifyAnnotationChanges(page);

        if (isExternallyDrawn) {
            // Redraw everything, including ExternallyDrawn annotations
            refreshPixmaps(page);
        }
    }
}

void DocumentPrivate::performModifyPageAnnotation(int page, Annotation *annotation, bool appearanceChanged)
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);
    AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;

    // find out the page
    const Page *kp = m_pagesVector.value(page, nullptr);
    if (!m_generator || !kp || !annotation) {
        return;
    }

    // tell the annotation proxy
    if (proxy && proxy->supports(AnnotationProxy::Modification)) {
        proxy->notifyModification(annotation, page, appearanceChanged);
    }

    // notify observers about the change
    notifyAnnotationChanges(page);
    if (appearanceChanged || (annotation->flags() & Annotation::ExternallyDrawn)) {
        if (annotation->flags() & (Annotation::BeingMoved | Annotation::BeingResized)) {
            // The generator suppresses externally drawn annotations while they
            // are being moved or resized. Redrawing the page pixmap here only
            // produces an intermediate image that is replaced on release.
            return;
        }

        // Redraw everything, including ExternallyDrawn annotations
        qCDebug(OkularCoreDebug) << "Refreshing Pixmaps";
        refreshPixmaps(page);
    }
}

void DocumentPrivate::performSetAnnotationContents(const QString &newContents, Annotation *annot, int pageNumber)
{
    if (!annot) {
        return;
    }

    bool appearanceChanged = false;

    // Check if appearanceChanged should be true
    switch (annot->subType()) {
    // If it's an in-place TextAnnotation, set the inplace text
    case Okular::Annotation::AText: {
        const Okular::TextAnnotation *txtann = static_cast<Okular::TextAnnotation *>(annot);
        if (txtann->textType() == Okular::TextAnnotation::InPlace && !txtann->isOkularLatex()) {
            appearanceChanged = true;
        }
        break;
    }
    // If it's a LineAnnotation, check if caption text is visible
    case Okular::Annotation::ALine: {
        const Okular::LineAnnotation *lineann = static_cast<Okular::LineAnnotation *>(annot);
        if (lineann->showCaption()) {
            appearanceChanged = true;
        }
        break;
    }
    default:
        break;
    }

    // Set contents
    annot->setContents(newContents);

    // Tell the document the annotation has been modified
    performModifyPageAnnotation(pageNumber, annot, appearanceChanged);
}

void DocumentPrivate::recalculateForms()
{
    const QVariant fco = m_parent->metaData(QStringLiteral("FormCalculateOrder"));
    const QList<int> formCalculateOrder = fco.value<QList<int>>();
    for (int formId : formCalculateOrder) {
        for (Page *const page : std::as_const(m_pagesVector)) {
            if (page) {
                bool pageNeedsRefresh = false;
                const QList<Okular::FormField *> forms = page->formFields();
                for (FormField *form : forms) {
                    if (form->id() == formId) {
                        const Action *action = form->additionalAction(FormField::CalculateField);
                        if (action) {
                            std::shared_ptr<Event> event;
                            if (dynamic_cast<FormFieldText *>(form) || dynamic_cast<FormFieldChoice *>(form)) {
                                // Prepare text calculate event
                                event = Event::createFormCalculateEvent(form, page);
                                const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);
                                executeScriptEvent(event, *linkscript);
                                // The value maybe changed in javascript so save it first.
                                QString oldVal = form->value().toString();

                                if (event) {
                                    // Update text field from calculate
                                    const QString newVal = event->value().toString();
                                    if (newVal != oldVal) {
                                        form->setValue(QVariant(newVal));
                                        form->setAppearanceValue(QVariant(newVal));
                                        bool returnCode = true;
                                        if (form->additionalAction(Okular::FormField::FieldModified) && !form->isReadOnly()) {
                                            m_parent->processKeystrokeCommitAction(form->additionalAction(Okular::FormField::FieldModified), form, returnCode);
                                        }
                                        if (const Okular::Action *validateAction = form->additionalAction(Okular::FormField::ValidateField)) {
                                            if (returnCode) {
                                                m_parent->processValidateAction(validateAction, form, returnCode);
                                            }
                                        }
                                        if (!returnCode) {
                                            continue;
                                        } else {
                                            form->commitValue(form->value().toString());
                                        }
                                        if (const Okular::Action *formatAction = form->additionalAction(Okular::FormField::FormatField)) {
                                            // The format action handles the refresh.
                                            m_parent->processFormatAction(formatAction, form);
                                        } else {
                                            form->commitFormattedValue(form->value().toString());
                                            Q_EMIT m_parent->refreshFormWidget(form);
                                            pageNeedsRefresh = true;
                                        }
                                    }
                                }
                            }
                        } else {
                            qWarning() << "Form that is part of calculate order doesn't have a calculate action";
                        }
                    }
                }
                if (pageNeedsRefresh) {
                    refreshPixmaps(page->number());
                }
            }
        }
    }
}

void DocumentPrivate::saveDocumentInfo() const
{
    if (m_xmlFileName.isEmpty()) {
        return;
    }
    for (const Page *page : std::as_const(m_pagesVector)) {
        for (const Annotation *annotation : page->annotations()) {
            if (annotation->flags() & (Annotation::BeingMoved | Annotation::BeingResized)) {
                qCDebug(OkularCoreDebug) << "Skipping document info save while an annotation is being modified";
                return;
            }
        }
    }

    QFile infoFile(m_xmlFileName);
    qCDebug(OkularCoreDebug) << "About to save document info to" << m_xmlFileName;
    if (!infoFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qCWarning(OkularCoreDebug) << "Failed to open docdata file" << m_xmlFileName;
        return;
    }
    // 1. Create DOM
    QDomDocument doc(QStringLiteral("documentInfo"));
    QDomProcessingInstruction xmlPi = doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"utf-8\""));
    doc.appendChild(xmlPi);
    QDomElement root = doc.createElement(QStringLiteral("documentInfo"));
    root.setAttribute(QStringLiteral("url"), m_url.toDisplayString(QUrl::PreferLocalFile));
    doc.appendChild(root);

    // 2.1. Save page attributes (bookmark state, annotations, ... ) to DOM
    //  -> do this if there are not-yet-migrated annots or forms in docdata/
    if (m_docdataMigrationNeeded) {
        QDomElement pageList = doc.createElement(QStringLiteral("pageList"));
        root.appendChild(pageList);
        // OriginalAnnotationPageItems and OriginalFormFieldPageItems tell to
        // store the same unmodified annotation list and form contents that we
        // read when we opened the file and ignore any change made by the user.
        // Since we don't store annotations and forms in docdata/ any more, this is
        // necessary to preserve annotations/forms that previous Okular version
        // had stored there.
        const PageItems saveWhat = AllPageItems | OriginalAnnotationPageItems | OriginalFormFieldPageItems;
        // <page list><page number='x'>.... </page> save pages that hold data
        for (Page *const page : std::as_const(m_pagesVector)) {
            page->d->saveLocalContents(pageList, doc, saveWhat);
        }
    }

    // 2.2. Save document info (current viewport, history, ... ) to DOM
    QDomElement generalInfo = doc.createElement(QStringLiteral("generalInfo"));
    root.appendChild(generalInfo);
    // create rotation node
    if (m_rotation != Rotation0) {
        QDomElement rotationNode = doc.createElement(QStringLiteral("rotation"));
        generalInfo.appendChild(rotationNode);
        rotationNode.appendChild(doc.createTextNode(QString::number((int)m_rotation)));
    }
    // <general info><history> ... </history> save history up to OKULAR_HISTORY_SAVEDSTEPS viewports
    const auto currentViewportIterator = std::list<DocumentViewport>::const_iterator(m_viewportIterator);
    std::list<DocumentViewport>::const_iterator backIterator = currentViewportIterator;
    if (backIterator != m_viewportHistory.end()) {
        // go back up to OKULAR_HISTORY_SAVEDSTEPS steps from the current viewportIterator
        int backSteps = OKULAR_HISTORY_SAVEDSTEPS;
        while (backSteps-- && backIterator != m_viewportHistory.begin()) {
            --backIterator;
        }

        // create history root node
        QDomElement historyNode = doc.createElement(QStringLiteral("history"));
        generalInfo.appendChild(historyNode);

        // add old[backIterator] and present[viewportIterator] items
        auto endIt = currentViewportIterator;
        ++endIt;
        while (backIterator != endIt) {
            QString name = (backIterator == currentViewportIterator) ? QStringLiteral("current") : QStringLiteral("oldPage");
            QDomElement historyEntry = doc.createElement(name);
            historyEntry.setAttribute(QStringLiteral("viewport"), (*backIterator).toString());
            historyNode.appendChild(historyEntry);
            ++backIterator;
        }
    }
    // create views root node
    QDomElement viewsNode = doc.createElement(QStringLiteral("views"));
    generalInfo.appendChild(viewsNode);
    for (View *view : std::as_const(m_views)) {
        QDomElement viewEntry = doc.createElement(QStringLiteral("view"));
        viewEntry.setAttribute(QStringLiteral("name"), view->name());
        viewsNode.appendChild(viewEntry);
        saveViewsInfo(view, viewEntry);
    }

    // 3. Save DOM to XML file
    QString xml = doc.toString();
    QTextStream os(&infoFile);
    os.setEncoding(QStringConverter::Utf8);
    os << xml;
    infoFile.close();
}

void DocumentPrivate::slotTimedMemoryCheck()
{
    // [MEM] clean memory (for 'free mem dependent' profiles only)
    if (SettingsCore::memoryLevel() != SettingsCore::EnumMemoryLevel::Low && m_allocatedPixmapsTotalMemory > 1024 * 1024) {
        cleanupPixmapMemory();
    }
}

void DocumentPrivate::sendGeneratorPixmapRequest()
{
    /* If the pixmap cache will have to be cleaned in order to make room for the
     * next request, get the distance from the current viewport of the page
     * whose pixmap will be removed. We will ignore preload requests for pages
     * that are at the same distance or farther */
    const qulonglong memoryToFree = calculateMemoryToFree();
    const int currentViewportPage = (*m_viewportIterator).pageNumber;
    int maxDistance = INT_MAX; // Default: No maximum
    if (memoryToFree) {
        const AllocatedPixmap *pixmapToReplace = searchLowestPriorityPixmap(true);
        if (pixmapToReplace) {
            maxDistance = qAbs(pixmapToReplace->page - currentViewportPage);
        }
    }

    // find a request
    PixmapRequest *request = nullptr;
    m_pixmapRequestsMutex.lock();
    while (!m_pixmapRequestsStack.empty() && !request) {
        PixmapRequest *r = m_pixmapRequestsStack.back();
        if (!r) {
            m_pixmapRequestsStack.pop_back();
            continue;
        }

        // A PixmapRequest caches the Page it was queued for. If that page is no
        // longer the one its page number refers to, the page was removed or
        // replaced after the request was queued, and dispatching the request
        // would touch a freed page.
        if (r->pageNumber() < 0 || r->pageNumber() >= m_pagesVector.size() || m_pagesVector.at(r->pageNumber()) != r->page()) {
            m_pixmapRequestsStack.pop_back();
            delete r;
            continue;
        }

        QRect requestRect = r->isTile() ? r->normalizedRect().geometry(r->width(), r->height()) : QRect(0, 0, r->width(), r->height());
        TilesManager *tilesManager = r->d->tilesManager();
        const double normalizedArea = r->normalizedRect().width() * r->normalizedRect().height();
        const QScreen *screen = nullptr;
        if (m_widget) {
            const QWindow *window = m_widget->window()->windowHandle();
            if (window) {
                screen = window->screen();
            }
        }
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const qint64 screenSize = qint64(screen->devicePixelRatio() * screen->size().width() * screen->devicePixelRatio() * screen->size().height());

        // Make sure the page is the right size to receive the pixmap
        r->page()->setPageSize(r->observer(), r->width(), r->height());

        // If it's a preload but the generator is not threaded no point in trying to preload
        if (r->preload() && !m_generator->hasFeature(Generator::Threaded)) {
            m_pixmapRequestsStack.pop_back();
            delete r;
        }
        // request only if page isn't already present and request has valid id
        else if ((!r->d->mForce && r->page()->hasPixmap(r->observer(), r->width(), r->height(), r->normalizedRect())) || !m_observers.contains(r->observer())) {
            m_pixmapRequestsStack.pop_back();
            delete r;
        } else if (!r->d->mForce && r->preload() && qAbs(r->pageNumber() - currentViewportPage) >= maxDistance) {
            m_pixmapRequestsStack.pop_back();
            // qCDebug(OkularCoreDebug) << "Ignoring request that doesn't fit in cache";
            delete r;
        }
        // Ignore requests for pixmaps that are already being generated
        else if (tilesManager && tilesManager->isRequesting(r->normalizedRect(), r->width(), r->height())) {
            m_pixmapRequestsStack.pop_back();
            delete r;
        }
        // If the requested area is above 4*screenSize pixels, and we're not rendering most of the page,  switch on the tile manager
        else if (!tilesManager && m_generator->hasFeature(Generator::TiledRendering) && qint64(r->width()) * r->height() > 4 * screenSize && normalizedArea < 0.75) {
            // if the image is too big. start using tiles
            qCDebug(OkularCoreDebug).nospace() << "Start using tiles on page " << r->pageNumber() << " (" << r->width() << "x" << r->height() << " px);";

            // fill the tiles manager with the last rendered pixmap
            const QPixmap *pixmap = r->page()->_o_nearestPixmap(r->observer(), r->width(), r->height());
            if (pixmap) {
                tilesManager = new TilesManager(r->pageNumber(), pixmap->width(), pixmap->height(), r->page()->rotation());
                tilesManager->setPixmap(pixmap, NormalizedRect(0, 0, 1, 1), true /*isPartialPixmap*/);
                tilesManager->setSize(r->width(), r->height());
            } else {
                // create new tiles manager
                tilesManager = new TilesManager(r->pageNumber(), r->width(), r->height(), r->page()->rotation());
            }
            tilesManager->setRequest(r->normalizedRect(), r->width(), r->height());
            r->page()->deletePixmap(r->observer());
            r->page()->d->setTilesManager(r->observer(), tilesManager);
            r->setTile(true);

            // Change normalizedRect to the smallest rect that contains all
            // visible tiles.
            if (!r->normalizedRect().isNull()) {
                NormalizedRect tilesRect;
                const auto tiles = tilesManager->tilesAt(r->normalizedRect(), TilesManager::TerminalTile);
                for (const Tile &tile : tiles) {
                    if (tilesRect.isNull()) {
                        tilesRect = tile.rect();
                    } else {
                        tilesRect |= tile.rect();
                    }
                }

                r->setNormalizedRect(tilesRect);
                request = r;
            } else {
                // Discard request if normalizedRect is null. This happens in
                // preload requests issued by PageView if the requested page is
                // not visible and the user has just switched from a non-tiled
                // zoom level to a tiled one
                m_pixmapRequestsStack.pop_back();
                delete r;
            }
        }
        // If the requested area is below 3*screenSize pixels, switch off the tile manager
        else if (tilesManager && qint64(r->width()) * r->height() < 3 * screenSize) {
            qCDebug(OkularCoreDebug).nospace() << "Stop using tiles on page " << r->pageNumber() << " (" << r->width() << "x" << r->height() << " px);";

            // page is too small. stop using tiles.
            r->page()->deletePixmap(r->observer());
            r->setTile(false);

            request = r;
        } else if (qint64(requestRect.width()) * requestRect.height() > 100 * screenSize && (SettingsCore::memoryLevel() != SettingsCore::EnumMemoryLevel::Greedy)) {
            m_pixmapRequestsStack.pop_back();
            if (!m_warnedOutOfMemory) {
                qCWarning(OkularCoreDebug).nospace() << "Running out of memory on page " << r->pageNumber() << " (" << r->width() << "x" << r->height() << " px);";
                qCWarning(OkularCoreDebug) << "this message will be reported only once.";
                m_warnedOutOfMemory = true;
            }
            delete r;
        } else {
            request = r;
        }
    }

    // if no request found (or already generated), return
    if (!request) {
        m_pixmapRequestsMutex.unlock();
        return;
    }

    // [MEM] preventive memory freeing
    qulonglong pixmapBytes = 0;
    TilesManager *tm = request->d->tilesManager();
    if (tm) {
        pixmapBytes = tm->totalMemory();
    } else {
        pixmapBytes = 4 * qulonglong(request->width()) * request->height();
    }

    if (pixmapBytes > (1024 * 1024)) {
        cleanupPixmapMemory(memoryToFree /* previously calculated value */);
    }

    // submit the request to the generator
    if (m_generator->canGeneratePixmap()) {
        QRect requestRect = !request->isTile() ? QRect(0, 0, request->width(), request->height()) : request->normalizedRect().geometry(request->width(), request->height());
        qCDebug(OkularCoreDebug).nospace() << "sending request observer=" << request->observer() << " " << requestRect.width() << "x" << requestRect.height() << "@" << request->pageNumber() << " async == " << request->asynchronous()
                                           << " isTile == " << request->isTile();
        m_pixmapRequestsStack.remove(request);

        if (tm) {
            tm->setRequest(request->normalizedRect(), request->width(), request->height());
        }

        if ((int)m_rotation % 2) {
            request->d->swap();
        }

        if (m_rotation != Rotation0 && !request->normalizedRect().isNull()) {
            request->setNormalizedRect(TilesManager::fromRotatedRect(request->normalizedRect(), m_rotation));
        }

        // If set elsewhere we already know we want it to be partial
        if (!request->partialUpdatesWanted()) {
            request->setPartialUpdatesWanted(request->asynchronous() && !request->page()->hasPixmap(request->observer()));
        }

        // we always have to unlock _before_ the generatePixmap() because
        // a sync generation would end with requestDone() -> deadlock, and
        // we can not really know if the generator can do async requests
        m_executingPixmapRequests.push_back(request);
        m_pixmapRequestsMutex.unlock();
        m_generator->generatePixmap(request);
    } else {
        m_pixmapRequestsMutex.unlock();
        // pino (7/4/2006): set the polling interval from 10 to 30
        QTimer::singleShot(30, m_parent, [this] { sendGeneratorPixmapRequest(); });
    }
}

void DocumentPrivate::rotationFinished(int page, Okular::Page *okularPage)
{
    const Okular::Page *wantedPage = m_pagesVector.value(page, nullptr);
    if (!wantedPage || wantedPage != okularPage) {
        return;
    }

    for (DocumentObserver *o : std::as_const(m_observers)) {
        o->notifyPageChanged(page, DocumentObserver::Pixmap | DocumentObserver::Annotations);
    }
}

void DocumentPrivate::slotFontReadingProgress(int page)
{
    Q_EMIT m_parent->fontReadingProgress(page);

    if (page >= (int)m_parent->pages() - 1) {
        Q_EMIT m_parent->fontReadingEnded();
        m_fontThread = nullptr;
        m_fontsCached = true;
    }
}

void DocumentPrivate::fontReadingGotFont(const Okular::FontInfo &font)
{
    // Try to avoid duplicate fonts
    if (m_fontsCache.indexOf(font) == -1) {
        m_fontsCache.append(font);

        Q_EMIT m_parent->gotFont(font);
    }
}

void DocumentPrivate::slotGeneratorConfigChanged()
{
    if (!m_generator) {
        return;
    }

    // reparse generator config and if something changed clear Pages
    bool configchanged = false;
    for (const auto &[key, value] : m_loadedGenerators.asKeyValueRange()) {
        Okular::ConfigInterface *iface = generatorConfig(value);
        if (iface) {
            bool it_changed = iface->reparseConfig();
            if (it_changed && (m_generator == value.generator)) {
                configchanged = true;
            }
        }
    }
    if (configchanged) {
        // invalidate pixmaps
        for (Page *const page : std::as_const(m_pagesVector)) {
            page->deletePixmaps();
        }

        // [MEM] remove allocation descriptors
        qDeleteAll(m_allocatedPixmaps);
        m_allocatedPixmaps.clear();
        m_allocatedPixmapsTotalMemory = 0;

        // send reload signals to observers
        foreachObserverD(notifyContentsCleared(DocumentObserver::Pixmap));
    }

    // free memory if in 'low' profile
    if (SettingsCore::memoryLevel() == SettingsCore::EnumMemoryLevel::Low && !m_allocatedPixmaps.empty() && !m_pagesVector.isEmpty()) {
        cleanupPixmapMemory();
    }
}

void DocumentPrivate::refreshPixmaps(int pageNumber)
{
    Page *page = m_pagesVector.value(pageNumber, nullptr);
    if (!page) {
        return;
    }

    QSet<DocumentObserver *> inactiveObservers;
    QSet<DocumentObserver *> unusedPixmaps;
    for (DocumentObserver *observer : std::as_const(m_observers)) {
        NormalizedRect visibleRect;
        if (observer->visiblePixmapRect(pageNumber, &visibleRect) && !(visibleRect.width() > 0 && visibleRect.height() > 0)) {
            inactiveObservers.insert(observer);
        }
    }
    // Invalidation-only must also retire work queued before the document edit;
    // otherwise a late result can repopulate the cache with stale page contents.
    if (!inactiveObservers.isEmpty()) {
        m_pixmapRequestsMutex.lock();
        for (auto it = m_pixmapRequestsStack.begin(); it != m_pixmapRequestsStack.end();) {
            PixmapRequest *request = *it;
            if (request && request->pageNumber() == pageNumber && inactiveObservers.contains(request->observer())) {
                it = m_pixmapRequestsStack.erase(it);
                delete request;
            } else {
                ++it;
            }
        }
        for (PixmapRequest *request : std::as_const(m_executingPixmapRequests)) {
            if (request->pageNumber() == pageNumber && inactiveObservers.contains(request->observer())) {
                if (page->d->m_pixmaps.contains(request->observer())) {
                    unusedPixmaps.insert(request->observer());
                }
                cancelRenderingBecauseOf(request, nullptr);
                // cancelRenderingBecauseOf normally lets a finished image be
                // published. Here even that image predates the document edit.
                request->abortRender();
            }
        }
        m_pixmapRequestsMutex.unlock();
    }

    QList<Okular::PixmapRequest *> pixmapsToRequest;
    for (const auto &[key, value] : page->d->m_pixmaps.asKeyValueRange()) {
        NormalizedRect visibleRect;
        if (!m_observers.contains(key)) {
            unusedPixmaps.insert(key);
            continue;
        }
        const bool ownVisibleRect = key->visiblePixmapRect(pageNumber, &visibleRect);
        if (ownVisibleRect && !(visibleRect.width() > 0 && visibleRect.height() > 0)) {
            unusedPixmaps.insert(key);
            continue;
        }
        const QSize size = value.m_pixmap->size();
        PixmapRequest *p = new PixmapRequest(key, pageNumber, size.width(), size.height(), 1 /* dpr */, 1, PixmapRequest::Asynchronous);
        if (ownVisibleRect) {
            p->setNormalizedRect(visibleRect);
        }
        p->d->mForce = true;
        pixmapsToRequest << p;
    }
    // Delete outside the pixmap-map traversal and retire its memory accounting.
    for (DocumentObserver *observer : std::as_const(unusedPixmaps)) {
        page->deletePixmap(observer);
    }
    for (auto it = m_allocatedPixmaps.begin(); it != m_allocatedPixmaps.end();) {
        AllocatedPixmap *allocation = *it;
        if (allocation->page == pageNumber && unusedPixmaps.contains(allocation->observer)) {
            m_allocatedPixmapsTotalMemory -= allocation->memory;
            it = m_allocatedPixmaps.erase(it);
            delete allocation;
        } else {
            ++it;
        }
    }

    // Need to do this ↑↓ in two steps since requestPixmaps can end up calling cancelRenderingBecauseOf
    // which changes m_pixmaps and thus breaks the loop above
    for (PixmapRequest *pr : std::as_const(pixmapsToRequest)) {
        const QList<Okular::PixmapRequest *> requestedPixmaps {pr};
        // TODO: Can it be called directly with the list, without the loop?
        m_parent->requestPixmaps(requestedPixmaps, Okular::Document::NoOption);
    }

    for (DocumentObserver *observer : std::as_const(m_observers)) {
        QList<Okular::PixmapRequest *> requestedPixmaps;

        TilesManager *tilesManager = page->d->tilesManager(observer);
        if (tilesManager) {
            tilesManager->markDirty();

            PixmapRequest *p = new PixmapRequest(observer, pageNumber, tilesManager->width(), tilesManager->height(), 1 /* dpr */, 1, PixmapRequest::Asynchronous);

            // Render only this observer's own region when provided. Different
            // projections of one page may use very different raster scales.
            NormalizedRect visibleRect;
            const bool ownVisibleRect = observer->visiblePixmapRect(pageNumber, &visibleRect);
            if (!ownVisibleRect) {
                for (const auto *it : std::as_const(m_pageRects)) {
                    if (it->pageNumber == pageNumber) {
                        visibleRect = it->rect;
                        break;
                    }
                }
            }

            const bool needsRender = ownVisibleRect ? visibleRect.width() > 0 && visibleRect.height() > 0 : !visibleRect.isNull();
            if (needsRender) {
                p->setNormalizedRect(visibleRect);
                p->setTile(true);
                p->d->mForce = true;
                requestedPixmaps.push_back(p);
            } else {
                delete p;
            }
        }

        m_parent->requestPixmaps(requestedPixmaps, Okular::Document::NoOption);
    }
}

void DocumentPrivate::_o_configChanged()
{
    // free text pages if needed
    calculateMaxTextPages();
    while (m_allocatedTextPagesFifo.count() > m_maxAllocatedTextPages) {
        int pageToKick = m_allocatedTextPagesFifo.takeFirst();
        m_pagesVector.at(pageToKick)->setTextPage(nullptr); // deletes the textpage
    }
}

void DocumentPrivate::doContinueDirectionMatchSearch(DoContinueDirectionMatchSearchStruct *searchStruct)
{
    const auto discardWorker = [searchStruct] {
        delete searchStruct->match;
        delete searchStruct->pagesToNotify;
        delete searchStruct;
    };

    RunningSearch *search = m_searches.value(searchStruct->searchID);
    const bool staleDocument = searchStruct->documentGeneration != m_documentGeneration;
    const bool staleGeneration = staleDocument || !search || search->generation != searchStruct->generation || search->documentGeneration != searchStruct->documentGeneration;

    if (staleGeneration || (m_searchCancelled && !searchStruct->match)) {
        // if the user cancelled but he just got a match, give him the match!
        QApplication::restoreOverrideCursor();

        const int searchID = searchStruct->searchID;
        const quint64 generation = searchStruct->generation;
        const quint64 documentGeneration = searchStruct->documentGeneration;
        const QSet<int> pagesToNotify = *searchStruct->pagesToNotify;
        if (!staleGeneration) {
            search->isCurrentlySearching = false;
        }
        delete searchStruct->match;
        delete searchStruct->pagesToNotify;
        delete searchStruct;

        // Observer notifications and searchFinished are synchronous and may
        // destroy the Document. Release the worker state first, then guard the
        // only callback sequence and never touch DocumentPrivate afterwards.
        QPointer<Document> documentGuard(m_parent);
        if (!staleDocument) {
            notifySearchPagesChanged(pagesToNotify, -1, 0, documentGeneration);
        }
        if (documentGuard && !staleGeneration) {
            Document *document = documentGuard.data();
            search = document->d->m_searches.value(searchID);
            if (search && search->generation == generation && search->documentGeneration == document->d->m_documentGeneration) {
                Q_EMIT document->searchFinished(searchID, Document::SearchCancelled);
            }
        }
        return;
    }

    const bool forward = search->cachedType == Document::NextMatch;
    bool doContinue = false;
    // if no match found, loop through the whole doc, starting from currentPage
    if (!searchStruct->match) {
        const int pageCount = m_pagesVector.count();
        if (search->pagesDone < pageCount) {
            doContinue = true;
            if (searchStruct->currentPage >= pageCount) {
                searchStruct->currentPage = 0;
                QPointer<Document> documentGuard(m_parent);
                Q_EMIT m_parent->notice(i18n("Continuing search from beginning"), 3000);
                if (!documentGuard) {
                    QApplication::restoreOverrideCursor();
                    discardWorker();
                    return;
                }
                documentGuard->d->doContinueDirectionMatchSearch(searchStruct);
                return;
            } else if (searchStruct->currentPage < 0) {
                searchStruct->currentPage = pageCount - 1;
                QPointer<Document> documentGuard(m_parent);
                Q_EMIT m_parent->notice(i18n("Continuing search from bottom"), 3000);
                if (!documentGuard) {
                    QApplication::restoreOverrideCursor();
                    discardWorker();
                    return;
                }
                documentGuard->d->doContinueDirectionMatchSearch(searchStruct);
                return;
            }
        }
    }

    if (doContinue) {
        // get page
        const Page *page = m_pagesVector[searchStruct->currentPage];
        // request search page if needed
        if (!page->hasTextPage()) {
            const int pageNumber = page->number();
            QPointer<Document> documentGuard(m_parent);
            m_parent->requestTextPage(pageNumber);
            if (!documentGuard) {
                QApplication::restoreOverrideCursor();
                discardWorker();
                return;
            }

            DocumentPrivate *documentPrivate = documentGuard->d;
            search = documentPrivate->m_searches.value(searchStruct->searchID);
            if (!search || search->generation != searchStruct->generation || search->documentGeneration != searchStruct->documentGeneration || documentPrivate->m_documentGeneration != searchStruct->documentGeneration ||
                documentPrivate->m_searchCancelled) {
                documentPrivate->doContinueDirectionMatchSearch(searchStruct);
                return;
            }
            if (searchStruct->currentPage < 0 || searchStruct->currentPage >= documentPrivate->m_pagesVector.count()) {
                documentPrivate->doContinueDirectionMatchSearch(searchStruct);
                return;
            }
            page = documentPrivate->m_pagesVector.at(searchStruct->currentPage);
        }

        // if found a match on the current page, end the loop
        searchStruct->match = page->findText(searchStruct->searchID, search->cachedString, forward ? FromTop : FromBottom, search->cachedCaseSensitivity);
        if (!searchStruct->match) {
            if (forward) {
                searchStruct->currentPage++;
            } else {
                searchStruct->currentPage--;
            }
            search->pagesDone++;
        } else {
            search->pagesDone = 1;
        }

        // Both of the previous if branches need to call doContinueDirectionMatchSearch
        QTimer::singleShot(0, m_parent, [this, searchStruct] { doContinueDirectionMatchSearch(searchStruct); });
    } else {
        doProcessSearchMatch(searchStruct->match, searchStruct->pagesToNotify, searchStruct->currentPage, searchStruct->searchID, searchStruct->generation, searchStruct->documentGeneration, search->cachedViewportMove, search->cachedColor);
        delete searchStruct;
    }
}

void DocumentPrivate::notifySearchPagesChanged(const QSet<int> &pages, int searchID, quint64 generation, quint64 documentGeneration)
{
    const quint64 expectedDocumentGeneration = documentGeneration != 0 ? documentGeneration : m_documentGeneration;
    const QList<DocumentObserver *> observers = m_observers.values();
    QPointer<Document> documentGuard(m_parent);
    for (int pageNumber : pages) {
        for (DocumentObserver *observer : observers) {
            if (!documentGuard) {
                return;
            }
            Document *document = documentGuard.data();
            if (document->d->m_documentGeneration != expectedDocumentGeneration) {
                return;
            }
            if (generation != 0) {
                const RunningSearch *search = document->d->m_searches.value(searchID);
                if (!search || search->generation != generation || search->documentGeneration != document->d->m_documentGeneration) {
                    return;
                }
            }
            if (document->d->m_observers.contains(observer)) {
                observer->notifyPageChanged(pageNumber, DocumentObserver::Highlights);
                if (!documentGuard || documentGuard->d->m_documentGeneration != expectedDocumentGeneration) {
                    return;
                }
            }
        }
    }
}

void DocumentPrivate::notifySearchSetupChanged(int searchID, quint64 generation, quint64 documentGeneration)
{
    const quint64 expectedDocumentGeneration = documentGeneration != 0 ? documentGeneration : m_documentGeneration;
    const QList<DocumentObserver *> observers = m_observers.values();
    QPointer<Document> documentGuard(m_parent);
    for (DocumentObserver *observer : observers) {
        if (!documentGuard) {
            return;
        }
        Document *document = documentGuard.data();
        if (document->d->m_documentGeneration != expectedDocumentGeneration) {
            return;
        }
        if (generation != 0) {
            const RunningSearch *search = document->d->m_searches.value(searchID);
            if (!search || search->generation != generation || search->documentGeneration != document->d->m_documentGeneration) {
                return;
            }
        }
        if (document->d->m_observers.contains(observer)) {
            observer->notifySetup(document->d->m_pagesVector, 0);
            if (!documentGuard || documentGuard->d->m_documentGeneration != expectedDocumentGeneration) {
                return;
            }
        }
    }
}

void DocumentPrivate::doProcessSearchMatch(RegularAreaRect *match, QSet<int> *pagesToNotify, int currentPage, int searchID, quint64 generation, quint64 documentGeneration, bool moveViewport, const QColor &color)
{
    // reset cursor to previous shape
    QApplication::restoreOverrideCursor();

    RunningSearch *search = m_searches.value(searchID);
    const bool staleDocument = documentGeneration != m_documentGeneration;
    if (staleDocument || !search || search->generation != generation || search->documentGeneration != documentGeneration) {
        const QSet<int> changedPages = *pagesToNotify;
        delete match;
        delete pagesToNotify;
        if (!staleDocument) {
            notifySearchPagesChanged(changedPages, -1, 0, documentGeneration);
        }
        return;
    }

    bool foundAMatch = false;
    bool shouldMoveViewport = false;
    bool usesViewSession = false;
    DocumentViewport searchViewport;
    DocumentViewSession *viewSession = nullptr;
    std::weak_ptr<void> viewSessionLifetime;

    search->isCurrentlySearching = false;

    // if a match has been found..
    if (match) {
        // update the RunningSearch structure adding this match..
        foundAMatch = true;
        search->continueOnPage = currentPage;
        search->continueOnMatch = *match;
        search->highlightedPages.insert(currentPage);
        // ..add highlight to the page..
        m_pagesVector[currentPage]->d->setHighlight(*match, color, searchID);

        // ..queue page for notifying changes..
        pagesToNotify->insert(currentPage);

        // Create a normalized rectangle around the search match that includes a 5% buffer on all sides.
        const Okular::NormalizedRect matchRectWithBuffer = Okular::NormalizedRect(match->first().left - 0.05, match->first().top - 0.05, match->first().right + 0.05, match->first().bottom + 0.05);

        usesViewSession = search->cachedUsesViewSession;
        if (usesViewSession && !search->cachedViewSessionLifetime.expired()) {
            viewSession = search->cachedViewSession;
            viewSessionLifetime = search->cachedViewSessionLifetime;
        }
        const bool matchRectFullyVisible = !usesViewSession && isNormalizedRectangleFullyVisible(matchRectWithBuffer, currentPage);

        // ..move the viewport to show the first of the searched word sequence centered
        shouldMoveViewport = moveViewport && ((usesViewSession && viewSession) || (!usesViewSession && !matchRectFullyVisible));
        if (shouldMoveViewport) {
            searchViewport = DocumentViewport(currentPage);
            searchViewport.rePos.enabled = true;
            searchViewport.rePos.normalizedX = (match->first().left + match->first().right) / 2.0;
            searchViewport.rePos.normalizedY = (match->first().top + match->first().bottom) / 2.0;
        }
        delete match;
    }

    // Viewport and observer callbacks below are synchronous. Release the
    // worker-owned state before making any of them, then only continue while
    // both the Document and this exact search generation still exist.
    const QSet<int> changedPages = *pagesToNotify;
    delete pagesToNotify;

    QPointer<Document> documentGuard(m_parent);
    if (shouldMoveViewport) {
        if (viewSession && !viewSessionLifetime.expired()) {
            // Visible rectangles are legacy Document-global state and can
            // have been published by any frame. Always center a
            // session-owned match instead of consulting that shared cache.
            viewSession->setViewport(searchViewport, nullptr, true);
        } else if (!usesViewSession) {
            documentGuard->setViewport(searchViewport, nullptr, true);
        }
    }

    if (!documentGuard) {
        return;
    }
    Document *document = documentGuard.data();
    search = document->d->m_searches.value(searchID);
    if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
        return;
    }

    document->d->notifySearchPagesChanged(changedPages, searchID, generation, documentGeneration);

    if (!documentGuard) {
        return;
    }
    document = documentGuard.data();
    search = document->d->m_searches.value(searchID);
    if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
        return;
    }

    Q_EMIT document->searchFinished(searchID, foundAMatch ? Document::MatchFound : Document::NoMatchFound);
}

void DocumentPrivate::doContinueAllDocumentSearch(QSet<int> *pagesToNotify, QHash<Page *, QList<RegularAreaRect *>> *pageMatches, int currentPage, int searchID, quint64 generation, quint64 documentGeneration)
{
    RunningSearch *search = m_searches.value(searchID);
    const bool staleDocument = documentGeneration != m_documentGeneration;
    const bool staleGeneration = staleDocument || !search || search->generation != generation || search->documentGeneration != documentGeneration;

    if (m_searchCancelled || staleGeneration) {
        typedef QList<RegularAreaRect *> Matches;

        QApplication::restoreOverrideCursor();

        const QSet<int> changedPages = *pagesToNotify;
        if (!staleGeneration) {
            search->isCurrentlySearching = false;
        }
        for (const Matches &mv : std::as_const(*pageMatches)) {
            qDeleteAll(mv);
        }
        delete pageMatches;
        delete pagesToNotify;

        QPointer<Document> documentGuard(m_parent);
        if (!staleDocument) {
            notifySearchPagesChanged(changedPages, -1, 0, documentGeneration);
        }
        if (documentGuard && !staleGeneration) {
            Document *document = documentGuard.data();
            search = document->d->m_searches.value(searchID);
            if (search && search->generation == generation && search->documentGeneration == documentGeneration && document->d->m_documentGeneration == documentGeneration) {
                Q_EMIT document->searchFinished(searchID, Document::SearchCancelled);
            }
        }
        return;
    }

    if (currentPage < m_pagesVector.count()) {
        // get page (from the first to the last)
        Page *page = m_pagesVector.at(currentPage);

        // request search page if needed
        if (!page->hasTextPage()) {
            const int pageNumber = page->number(); // redundant? is it == currentPage ?
            QPointer<Document> documentGuard(m_parent);
            m_parent->requestTextPage(pageNumber);
            if (!documentGuard) {
                QApplication::restoreOverrideCursor();
                for (const auto &matches : std::as_const(*pageMatches)) {
                    qDeleteAll(matches);
                }
                delete pageMatches;
                delete pagesToNotify;
                return;
            }

            DocumentPrivate *documentPrivate = documentGuard->d;
            search = documentPrivate->m_searches.value(searchID);
            if (!search || search->generation != generation || search->documentGeneration != documentGeneration || documentPrivate->m_documentGeneration != documentGeneration || documentPrivate->m_searchCancelled) {
                documentPrivate->doContinueAllDocumentSearch(pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration);
                return;
            }
            if (currentPage >= documentPrivate->m_pagesVector.count()) {
                documentPrivate->doContinueAllDocumentSearch(pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration);
                return;
            }
            page = documentPrivate->m_pagesVector.at(currentPage);
        }

        // loop on a page adding highlights for all found items
        RegularAreaRect *lastMatch = nullptr;
        while (true) {
            if (lastMatch) {
                lastMatch = page->findText(searchID, search->cachedString, NextResult, search->cachedCaseSensitivity, lastMatch);
            } else {
                lastMatch = page->findText(searchID, search->cachedString, FromTop, search->cachedCaseSensitivity);
            }

            if (!lastMatch) {
                break;
            }

            // add highlight rect to the matches map
            (*pageMatches)[page].append(lastMatch);
        }
        delete lastMatch;

        QTimer::singleShot(
            0, m_parent, [this, pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration] { doContinueAllDocumentSearch(pagesToNotify, pageMatches, currentPage + 1, searchID, generation, documentGeneration); });
    } else {
        // reset cursor to previous shape
        QApplication::restoreOverrideCursor();

        search->isCurrentlySearching = false;
        const bool foundAMatch = !pageMatches->isEmpty();
        for (auto it = pageMatches->begin(); it != pageMatches->end(); ++it) {
            Page *page = it.key();
            for (RegularAreaRect *match : std::as_const(it.value())) {
                page->d->setHighlight(*match, search->cachedColor, searchID);
                delete match;
            }
            search->highlightedPages.insert(page->number());
            pagesToNotify->insert(page->number());
        }

        const QSet<int> changedPages = *pagesToNotify;
        delete pageMatches;
        delete pagesToNotify;

        // Both observer kinds are synchronous and may reset/reuse this search
        // ID or destroy the Document. Do not let this completed worker report
        // results for a newer generation.
        QPointer<Document> documentGuard(m_parent);
        notifySearchSetupChanged(searchID, generation);
        if (!documentGuard) {
            return;
        }
        Document *document = documentGuard.data();
        search = document->d->m_searches.value(searchID);
        if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
            return;
        }

        document->d->notifySearchPagesChanged(changedPages, searchID, generation, documentGeneration);
        if (!documentGuard) {
            return;
        }
        document = documentGuard.data();
        search = document->d->m_searches.value(searchID);
        if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
            return;
        }

        Q_EMIT document->searchFinished(searchID, foundAMatch ? Document::MatchFound : Document::NoMatchFound);
    }
}

void DocumentPrivate::doContinueGooglesDocumentSearch(QSet<int> *pagesToNotify, QHash<Page *, QList<MatchColor>> *pageMatches, int currentPage, int searchID, quint64 generation, quint64 documentGeneration, const QStringList &words)
{
    RunningSearch *search = m_searches.value(searchID);
    const bool staleDocument = documentGeneration != m_documentGeneration;
    const bool staleGeneration = staleDocument || !search || search->generation != generation || search->documentGeneration != documentGeneration;

    if (m_searchCancelled || staleGeneration) {
        using Matches = QList<MatchColor>;

        QApplication::restoreOverrideCursor();

        const QSet<int> changedPages = *pagesToNotify;
        if (!staleGeneration) {
            search->isCurrentlySearching = false;
        }
        for (Matches &mv : *pageMatches) {
            for (auto &[area, color] : mv) {
                delete area;
                area = nullptr;
            }
        }
        delete pageMatches;
        delete pagesToNotify;

        QPointer<Document> documentGuard(m_parent);
        if (!staleDocument) {
            notifySearchPagesChanged(changedPages, -1, 0, documentGeneration);
        }
        if (documentGuard && !staleGeneration) {
            Document *document = documentGuard.data();
            search = document->d->m_searches.value(searchID);
            if (search && search->generation == generation && search->documentGeneration == documentGeneration && document->d->m_documentGeneration == documentGeneration) {
                Q_EMIT document->searchFinished(searchID, Document::SearchCancelled);
            }
        }
        return;
    }

    const int wordCount = words.count();
    const int hueStep = (wordCount > 1) ? (60 / (wordCount - 1)) : 60;
    int baseHue, baseSat, baseVal;
    search->cachedColor.getHsv(&baseHue, &baseSat, &baseVal);

    if (currentPage < m_pagesVector.count()) {
        // get page (from the first to the last)
        Page *page = m_pagesVector.at(currentPage);

        // request search page if needed
        if (!page->hasTextPage()) {
            const int pageNumber = page->number(); // redundant? is it == currentPage ?
            QPointer<Document> documentGuard(m_parent);
            m_parent->requestTextPage(pageNumber);
            if (!documentGuard) {
                QApplication::restoreOverrideCursor();
                for (const auto &matches : std::as_const(*pageMatches)) {
                    for (const MatchColor &match : matches) {
                        delete match.first;
                    }
                }
                delete pageMatches;
                delete pagesToNotify;
                return;
            }

            DocumentPrivate *documentPrivate = documentGuard->d;
            search = documentPrivate->m_searches.value(searchID);
            if (!search || search->generation != generation || search->documentGeneration != documentGeneration || documentPrivate->m_documentGeneration != documentGeneration || documentPrivate->m_searchCancelled) {
                documentPrivate->doContinueGooglesDocumentSearch(pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration, words);
                return;
            }
            if (currentPage >= documentPrivate->m_pagesVector.count()) {
                documentPrivate->doContinueGooglesDocumentSearch(pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration, words);
                return;
            }
            page = documentPrivate->m_pagesVector.at(currentPage);
        }

        // loop on a page adding highlights for all found items
        bool allMatched = wordCount > 0, anyMatched = false;
        for (int w = 0; w < wordCount; w++) {
            const QString &word = words[w];
            int newHue = baseHue - w * hueStep;
            if (newHue < 0) {
                newHue += 360;
            }
            QColor wordColor = QColor::fromHsv(newHue, baseSat, baseVal);
            RegularAreaRect *lastMatch = nullptr;
            // add all highlights for current word
            bool wordMatched = false;
            while (true) {
                if (lastMatch) {
                    lastMatch = page->findText(searchID, word, NextResult, search->cachedCaseSensitivity, lastMatch);
                } else {
                    lastMatch = page->findText(searchID, word, FromTop, search->cachedCaseSensitivity);
                }

                if (!lastMatch) {
                    break;
                }

                // add highlight rect to the matches map
                (*pageMatches)[page].append(MatchColor(lastMatch, wordColor));
                wordMatched = true;
            }
            allMatched = allMatched && wordMatched;
            anyMatched = anyMatched || wordMatched;
        }

        // if not all words are present in page, remove partial highlights
        const bool matchAll = search->cachedType == Document::GoogleAll;
        if (!allMatched && matchAll) {
            auto &matches = (*pageMatches)[page];
            for (auto &[area, color] : matches) {
                delete area;
                area = nullptr;
            }
            pageMatches->remove(page);
        }

        QTimer::singleShot(0, m_parent, [this, pagesToNotify, pageMatches, currentPage, searchID, generation, documentGeneration, words] {
            doContinueGooglesDocumentSearch(pagesToNotify, pageMatches, currentPage + 1, searchID, generation, documentGeneration, words);
        });
    } else {
        // reset cursor to previous shape
        QApplication::restoreOverrideCursor();

        search->isCurrentlySearching = false;
        const bool foundAMatch = !pageMatches->isEmpty();
        for (auto it = pageMatches->begin(); it != pageMatches->end(); ++it) {
            Page *page = it.key();
            for (auto &[area, color] : it.value()) {
                page->d->setHighlight(*area, color, searchID);
                delete area;
                area = nullptr;
            }
            search->highlightedPages.insert(page->number());
            pagesToNotify->insert(page->number());
        }

        const QSet<int> changedPages = *pagesToNotify;
        delete pageMatches;
        delete pagesToNotify;

        // send page lists to update observers (since some filter on matches),
        // but stop immediately if a callback replaces this search generation.
        QPointer<Document> documentGuard(m_parent);
        notifySearchSetupChanged(searchID, generation);
        if (!documentGuard) {
            return;
        }
        Document *document = documentGuard.data();
        search = document->d->m_searches.value(searchID);
        if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
            return;
        }

        document->d->notifySearchPagesChanged(changedPages, searchID, generation, documentGeneration);
        if (!documentGuard) {
            return;
        }
        document = documentGuard.data();
        search = document->d->m_searches.value(searchID);
        if (!search || search->generation != generation || search->documentGeneration != documentGeneration || document->d->m_documentGeneration != documentGeneration) {
            return;
        }

        Q_EMIT document->searchFinished(searchID, foundAMatch ? Document::MatchFound : Document::NoMatchFound);
    }
}

QVariant DocumentPrivate::documentMetaData(const Generator::DocumentMetaDataKey key, const QVariant &option) const
{
    switch (key) {
    case Generator::PaperColorMetaData: {
        bool giveDefault = option.toBool();
        QColor color;
        if ((SettingsCore::renderMode() == SettingsCore::EnumRenderMode::Paper) && SettingsCore::changeColors()) {
            color = SettingsCore::paperColor();
        } else if (giveDefault) {
            color = Qt::white;
        }
        return color;
    }

    case Generator::TextAntialiasMetaData:
        switch (SettingsCore::textAntialias()) {
        case SettingsCore::EnumTextAntialias::Enabled:
            return true;
        case SettingsCore::EnumTextAntialias::Disabled:
            return false;
        }
        break;

    case Generator::GraphicsAntialiasMetaData:
        switch (SettingsCore::graphicsAntialias()) {
        case SettingsCore::EnumGraphicsAntialias::Enabled:
            return true;
        case SettingsCore::EnumGraphicsAntialias::Disabled:
            return false;
        }
        break;

    case Generator::TextHintingMetaData:
        switch (SettingsCore::textHinting()) {
        case SettingsCore::EnumTextHinting::Enabled:
            return true;
        case SettingsCore::EnumTextHinting::Disabled:
            return false;
        }
        break;
    }
    return QVariant();
}

bool DocumentPrivate::isNormalizedRectangleFullyVisible(const Okular::NormalizedRect &rectOfInterest, int rectPage)
{
    const auto &visibleRects = m_parent->visiblePageRects();
    return std::ranges::any_of(visibleRects, [&](VisiblePageRect *const it) {
        return it->pageNumber == rectPage                                 //
            && it->rect.contains(rectOfInterest.left, rectOfInterest.top) //
            && it->rect.contains(rectOfInterest.right, rectOfInterest.bottom);
    });
}

struct pdfsyncpoint {
    QString file;
    qlonglong x;
    qlonglong y;
    int row;
    int column;
    int page;
};

void DocumentPrivate::loadSyncFile(const QString &filePath)
{
    QFile f(filePath + QLatin1String("sync"));
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    QTextStream ts(&f);
    // first row: core name of the pdf output
    const QString coreName = ts.readLine();
    // second row: version string, in the form 'Version %u'
    const QString versionstr = ts.readLine();
    // anchor the pattern with \A and \z to match the entire subject string
    // TODO: with Qt 5.12 QRegularExpression::anchoredPattern() can be used instead
    static QRegularExpression versionre(QStringLiteral("\\AVersion \\d+\\z"), QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match = versionre.match(versionstr);
    if (!match.hasMatch()) {
        return;
    }

    QHash<int, pdfsyncpoint> points;
    QStack<QString> fileStack;
    int currentpage = -1;
    const QLatin1String texStr(".tex");
    const QChar spaceChar = QChar::fromLatin1(' ');

    fileStack.push(coreName + texStr);

    const QSizeF dpi = m_generator->dpi();

    QString line;
    while (!ts.atEnd()) {
        line = ts.readLine();
        const QStringList tokens = line.split(spaceChar, Qt::SkipEmptyParts);
        const int tokenSize = tokens.count();
        if (tokenSize < 1) {
            continue;
        }
        if (tokens.first() == QLatin1String("l") && tokenSize >= 3) {
            int id = tokens.at(1).toInt();
            QHash<int, pdfsyncpoint>::const_iterator it = points.constFind(id);
            if (it == points.constEnd()) {
                pdfsyncpoint pt;
                pt.x = 0;
                pt.y = 0;
                pt.row = tokens.at(2).toInt();
                pt.column = 0; // TODO
                pt.page = -1;
                pt.file = fileStack.top();
                points[id] = pt;
            }
        } else if (tokens.first() == QLatin1String("s") && tokenSize >= 2) {
            currentpage = tokens.at(1).toInt() - 1;
        } else if (tokens.first() == QLatin1String("p*") && tokenSize >= 4) {
            // TODO
            qCDebug(OkularCoreDebug) << "PdfSync: 'p*' line ignored";
        } else if (tokens.first() == QLatin1String("p") && tokenSize >= 4) {
            int id = tokens.at(1).toInt();
            QHash<int, pdfsyncpoint>::iterator it = points.find(id);
            if (it != points.end()) {
                it->x = tokens.at(2).toInt();
                it->y = tokens.at(3).toInt();
                it->page = currentpage;
            }
        } else if (line.startsWith(QLatin1Char('(')) && tokenSize == 1) {
            QString newfile = line;
            // chop the leading '('
            newfile.remove(0, 1);
            if (!newfile.endsWith(texStr)) {
                newfile += texStr;
            }
            fileStack.push(newfile);
        } else if (line == QLatin1String(")")) {
            if (!fileStack.isEmpty()) {
                fileStack.pop();
            } else {
                qCDebug(OkularCoreDebug) << "PdfSync: going one level down too much";
            }
        } else {
            qCDebug(OkularCoreDebug).nospace() << "PdfSync: unknown line format: '" << line << "'";
        }
    }

    QList<QList<Okular::SourceRefObjectRect *>> refRects(m_pagesVector.size());
    for (const pdfsyncpoint &pt : std::as_const(points)) {
        // drop pdfsync points not completely valid
        if (pt.page < 0 || pt.page >= m_pagesVector.size()) {
            continue;
        }

        // magic numbers for TeX's RSU's (Ridiculously Small Units) conversion to pixels
        Okular::NormalizedPoint p((pt.x * dpi.width()) / (72.27 * 65536.0 * m_pagesVector[pt.page]->width()), (pt.y * dpi.height()) / (72.27 * 65536.0 * m_pagesVector[pt.page]->height()));
        QString file = pt.file;
        Okular::SourceReference *sourceRef = new Okular::SourceReference(file, pt.row, pt.column);
        refRects[pt.page].append(new Okular::SourceRefObjectRect(p, sourceRef));
    }
    for (int i = 0; i < refRects.size(); ++i) {
        if (!refRects.at(i).isEmpty()) {
            m_pagesVector[i]->setSourceReferences(refRects.at(i));
        }
    }
}

void DocumentPrivate::clearAndWaitForRequests()
{
    m_pixmapRequestsMutex.lock();
    qDeleteAll(m_pixmapRequestsStack);
    m_pixmapRequestsStack.clear();
    m_pixmapRequestsMutex.unlock();

    QEventLoop loop;
    bool startEventLoop = false;
    do {
        m_pixmapRequestsMutex.lock();
        // Text extraction has its own queued completion and retains a Page pointer.
        // Drain it too before page replacement/removal, even if rasterization ended.
        startEventLoop = !m_executingPixmapRequests.empty() || !m_generator->canGenerateTextPage();

        if (m_generator->hasFeature(Generator::SupportsCancelling)) {
            for (PixmapRequest *executingRequest : std::as_const(m_executingPixmapRequests)) {
                executingRequest->abortRender();
            }

            if (m_generator->d_ptr->mTextPageGenerationThread) {
                m_generator->d_ptr->mTextPageGenerationThread->abortExtraction();
            }
        }

        m_pixmapRequestsMutex.unlock();
        if (startEventLoop) {
            m_closingLoop = &loop;
            loop.exec();
            m_closingLoop = nullptr;
        }
    } while (startEventLoop);
}

static bool refreshUndoCommandReferences(const QUndoCommand *command, const QList<Page *> &pages)
{
    // QUndoStack::beginMacro wraps e.g. a batch deletion in a plain
    // QUndoCommand. Its children also need the new page/annotation pointers.
    if (auto *edit = dynamic_cast<OkularUndoCommand *>(const_cast<QUndoCommand *>(command))) {
        return edit->refreshInternalPageReferences(pages);
    }
    bool valid = true;
    for (int i = 0; i < command->childCount(); ++i) {
        if (!refreshUndoCommandReferences(command->child(i), pages)) {
            valid = false;
        }
    }
    return valid;
}

void DocumentPrivate::publishPageTopologyChange(Page *retiredPage)
{
    // FIFO entries are page indices; insertions/removals invalidate those indices.
    m_allocatedTextPagesFifo.clear();
    for (int pageIndex = 0; pageIndex < m_pagesVector.size(); ++pageIndex) {
        Page *page = m_pagesVector.at(pageIndex);
        page->d->m_number = pageIndex;
        page->d->m_doc = this;
        if (page->hasTextPage())
            m_allocatedTextPagesFifo.append(pageIndex);
    }

    bool undoReferencesValid = true;
    for (int i = 0; i < m_undoStack->count(); ++i) {
        if (!refreshUndoCommandReferences(m_undoStack->command(i), m_pagesVector)) {
            undoReferencesValid = false;
        }
    }
    // Waiting for the executing requests above runs an event loop, and a view
    // can queue a new request for the page that is about to be retired while
    // that loop runs. Such a request caches the retired Page, so drop it before
    // the page is freed. This happens whenever a page is removed while a frame
    // is showing it, such as undoing a note page.
    {
        m_pixmapRequestsMutex.lock();
        for (auto it = m_pixmapRequestsStack.begin(); it != m_pixmapRequestsStack.end();) {
            if (*it && (*it)->page() == retiredPage) {
                delete *it;
                it = m_pixmapRequestsStack.erase(it);
            } else {
                ++it;
            }
        }
        m_pixmapRequestsMutex.unlock();
    }
    if (!undoReferencesValid) {
        QMetaObject::invokeMethod(m_parent, [this] { m_undoStack->clear(); }, Qt::QueuedConnection);
    }

    m_documentInfo = DocumentInfo();
    m_documentInfoAskedKeys.clear();
    ++m_documentGeneration;
    const QList<int> searchIDs = m_searches.keys();
    for (Page *page : std::as_const(m_pagesVector)) {
        for (int searchID : searchIDs) {
            page->d->deleteHighlights(searchID);
        }
    }
    qDeleteAll(m_searches);
    m_searches.clear();

    for (DocumentObserver *observer : std::as_const(m_observers)) {
        observer->notifySetup(m_pagesVector, DocumentObserver::DocumentChanged);
    }
    // PageView's selection and annotation editors still reference the old page
    // during notifySetup. Let every observer release those references before
    // destroying its annotations (reset() can query their virtual geometry).
    delete retiredPage;
}

int DocumentPrivate::findFieldPageNumber(Okular::FormField *field)
{
    // Lookup the page of the FormField
    int foundPage = -1;
    for (uint pageIdx = 0, nPages = m_parent->pages(); pageIdx < nPages; pageIdx++) {
        const Page *p = m_parent->page(pageIdx);
        if (p && p->formFields().contains(field)) {
            foundPage = static_cast<int>(pageIdx);
            break;
        }
    }
    return foundPage;
}

void DocumentPrivate::executeScriptEvent(const std::shared_ptr<Event> &event, const Okular::ScriptAction &linkscript)
{
    executeScriptEvent(event, linkscript.scriptType(), linkscript.script());
}

void DocumentPrivate::executeScriptEvent(const std::shared_ptr<Event> &event, ScriptType type, const QString &script)
{
    if (!m_scripter) {
        m_scripter = new Scripter(this);
    }
    m_scripter->execute(event, type, script);
}

Document::Document(QWidget *widget)
    : QObject(nullptr)
    , d(new DocumentPrivate(this))
{
    d->m_widget = widget;
    d->m_bookmarkManager = new BookmarkManager(d);
    d->m_viewportIterator = d->m_viewportHistory.insert(d->m_viewportHistory.end(), DocumentViewport());
    d->m_undoStack = new QUndoStack(this);

    connect(SettingsCore::self(), &SettingsCore::configChanged, this, [this] { d->_o_configChanged(); });
    connect(d->m_undoStack, &QUndoStack::canUndoChanged, this, &Document::canUndoChanged);
    connect(d->m_undoStack, &QUndoStack::canRedoChanged, this, &Document::canRedoChanged);
    connect(d->m_undoStack, &QUndoStack::cleanChanged, this, &Document::undoHistoryCleanChanged);

    qRegisterMetaType<Okular::FontInfo>();
}

Document::~Document()
{
    // delete generator, pages, and related stuff
    closeDocument();

    for (View *view : std::as_const(d->m_views)) {
        view->d_func()->document = nullptr;
    }

    // View sessions are owned by their callers and are allowed to outlive the
    // document.  Detach them before deleting DocumentPrivate so their
    // destructors cannot access freed state.
    for (DocumentViewSession *session : std::as_const(d->m_viewSessions)) {
        session->d->document = nullptr;
        session->d->observers.clear();
        session->d->lifetimeToken.reset();
    }
    d->m_viewSessions.clear();

    // delete the bookmark manager
    delete d->m_bookmarkManager;

    // delete the loaded generators
    for (auto &generator : d->m_loadedGenerators) {
        delete generator.generator;
    }
    d->m_loadedGenerators.clear();

    // delete the private structure
    delete d;
}

QString DocumentPrivate::docDataFileName(const QUrl &url, qint64 document_size)
{
    QString fn = url.fileName();
    fn = QString::number(document_size) + QLatin1Char('.') + fn + QStringLiteral(".xml");
    QString docdataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mengshee/docdata");
    // make sure that the mengshee/docdata/ directory exists (probably this used to be handled by KStandardDirs)
    if (!QFileInfo::exists(docdataDir)) {
        qCDebug(OkularCoreDebug) << "creating docdata folder" << docdataDir;
        QDir().mkpath(docdataDir);
    }
    QString newokularfile = docdataDir + QLatin1Char('/') + fn;

    return newokularfile;
}

QList<KPluginMetaData> DocumentPrivate::availableGenerators()
{
    static QList<KPluginMetaData> result;
    if (result.isEmpty()) {
        result = KPluginMetaData::findPlugins(QStringLiteral("okular_generators"));
    }
    return result;
}

KPluginMetaData DocumentPrivate::generatorForMimeType(const QMimeType &type, QWidget *widget, const QList<KPluginMetaData> &triedOffers)
{
    // First try to find an exact match, and then look for more general ones (e. g. the plain text one)
    // Ideally we would rank these by "closeness", but that might be overdoing it

    const QList<KPluginMetaData> available = availableGenerators();
    QList<KPluginMetaData> offers;
    QList<KPluginMetaData> exactMatches;

    QMimeDatabase mimeDatabase;

    for (const KPluginMetaData &md : available) {
        if (triedOffers.contains(md)) {
            continue;
        }

        const QStringList mimetypes = md.mimeTypes();
        for (const QString &supported : mimetypes) {
            QMimeType mimeType = mimeDatabase.mimeTypeForName(supported);
            if (mimeType == type && !exactMatches.contains(md)) {
                exactMatches << md;
            }

            if (type.inherits(supported) && !offers.contains(md)) {
                offers << md;
            }
        }
    }

    if (!exactMatches.isEmpty()) {
        offers = exactMatches;
    }

    if (offers.isEmpty()) {
        return KPluginMetaData();
    }
    int hRank = 0;
    // best ranked offer search
    if (offers.size() > 1) {
        // sort the offers: the offers with an higher priority come before
        auto cmp = [](const KPluginMetaData &s1, const KPluginMetaData &s2) {
            const QString property = QStringLiteral("X-KDE-Priority");
            return s1.rawData().value(property).toInt() > s2.rawData().value(property).toInt();
        };
        std::stable_sort(offers.begin(), offers.end(), cmp);

        if (SettingsCore::chooseGenerators()) {
            QStringList list;
            list.reserve(offers.size());
            for (const auto &offer : std::as_const(offers)) {
                list << offer.pluginId();
            }
            ChooseEngineDialog choose(list, type, widget);

            if (choose.exec() == QDialog::Rejected) {
                return KPluginMetaData();
            }

            hRank = choose.selectedGenerator();
        }
    }
    Q_ASSERT(hRank < offers.size());
    return offers.at(hRank);
}

Document::OpenResult Document::openDocument(const QString &docFile, const QUrl &url, const QMimeType &_mime, const QString &password)
{
    QMimeDatabase db;
    QMimeType mime = _mime;
    QByteArray filedata;
    int fd = -1;
    if (url.scheme() == QLatin1String("fd")) {
        bool ok;
        fd = QStringView {url.path()}.mid(1).toInt(&ok);
        if (!ok) {
            return OpenError;
        }
    } else if (url.fileName() == QLatin1String("-")) {
        fd = 0;
    }
    bool triedMimeFromFileContent = false;
    if (fd < 0) {
        if (!mime.isValid()) {
            return OpenError;
        }

        d->m_url = url;
        d->m_docFileName = docFile;

        if (!d->updateMetadataXmlNameAndDocSize()) {
            return OpenError;
        }
    } else {
        QFile qstdin;
        const bool ret = qstdin.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle);
        if (!ret) {
            qWarning() << "failed to read" << url << filedata;
            return OpenError;
        }

        filedata = qstdin.readAll();
        mime = db.mimeTypeForData(filedata);
        if (!mime.isValid() || mime.isDefault()) {
            return OpenError;
        }
        d->m_docSize = filedata.size();
        triedMimeFromFileContent = true;
    }

    const bool fromFileDescriptor = fd >= 0;

    // 0. load Generator
    // request only valid non-disabled plugins suitable for the mimetype
    KPluginMetaData offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget);
    if (!offer.isValid() && !triedMimeFromFileContent) {
        QMimeType newmime = db.mimeTypeForFile(docFile, QMimeDatabase::MatchContent);
        triedMimeFromFileContent = true;
        if (newmime != mime) {
            mime = newmime;
            offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget);
        }
        if (!offer.isValid()) {
            // There's still no offers, do a final mime search based on the filename
            // We need this because sometimes (e.g. when downloading from a webserver) the mimetype we
            // use is the one fed by the server, that may be wrong
            newmime = db.mimeTypeForUrl(url);

            if (!newmime.isDefault() && newmime != mime) {
                mime = newmime;
                offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget);
            }
        }
    }
    if (!offer.isValid()) {
        d->m_openError = i18n("Can not find a plugin which is able to handle the document being passed.");
        Q_EMIT error(d->m_openError, -1);
        qCWarning(OkularCoreDebug).nospace() << "No plugin for mimetype '" << mime.name() << "'.";
        return OpenError;
    }

    // 1. load Document
    OpenResult openResult = d->openDocumentInternal(offer, fromFileDescriptor, docFile, filedata, password);
    if (openResult == OpenError) {
        QList<KPluginMetaData> triedOffers;
        triedOffers << offer;
        offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget, triedOffers);

        while (offer.isValid()) {
            openResult = d->openDocumentInternal(offer, fromFileDescriptor, docFile, filedata, password);

            if (openResult == OpenError) {
                triedOffers << offer;
                offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget, triedOffers);
            } else {
                break;
            }
        }

        if (openResult == OpenError && !triedMimeFromFileContent) {
            QMimeType newmime = db.mimeTypeForFile(docFile, QMimeDatabase::MatchContent);
            triedMimeFromFileContent = true;
            if (newmime != mime) {
                mime = newmime;
                offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget, triedOffers);
                while (offer.isValid()) {
                    openResult = d->openDocumentInternal(offer, fromFileDescriptor, docFile, filedata, password);

                    if (openResult == OpenError) {
                        triedOffers << offer;
                        offer = DocumentPrivate::generatorForMimeType(mime, d->m_widget, triedOffers);
                    } else {
                        break;
                    }
                }
            }
        }

        if (openResult == OpenSuccess) {
            // Clear errors, since we're trying various generators, maybe one of them errored out
            // but we finally succeeded
            // TODO one can still see the error message animating out but since this is a very rare
            //      condition we can leave this for future work
            Q_EMIT error(QString(), -1);
        }
    }
    if (openResult != OpenSuccess) {
        return openResult;
    }

    // no need to check for the existence of a synctex file, no parser will be
    // created if none exists
    d->m_synctex_scanner = synctex_scanner_new_with_output_file(QFile::encodeName(docFile).constData(), nullptr, 1);
    if (!d->m_synctex_scanner && QFile::exists(docFile + QLatin1String("sync"))) {
        d->loadSyncFile(docFile);
    }

    d->m_generatorName = offer.pluginId();
    d->m_pageController = new PageController();
    connect(d->m_pageController, &PageController::rotationFinished, this, [this](int p, Okular::Page *op) { d->rotationFinished(p, op); });

    for (Page *p : std::as_const(d->m_pagesVector)) {
        p->d->m_doc = d;
    }

    d->m_docdataMigrationNeeded = false;

    // 2. load Additional Data (bookmarks, local annotations and metadata) about the document
    if (d->m_archiveData) {
        // QTemporaryFile is weird and will return false in exists if fileName wasn't called before
        d->m_archiveData->metadataFile.fileName();
        d->loadDocumentInfo(d->m_archiveData->metadataFile, LoadPageInfo);
        d->loadDocumentInfo(LoadGeneralInfo);
    } else {
        if (d->loadDocumentInfo(LoadPageInfo)) {
            d->m_docdataMigrationNeeded = true;
        }
        d->loadDocumentInfo(LoadGeneralInfo);
    }

    d->m_bookmarkManager->setUrl(d->m_url);

    // A successful open establishes a new page topology. Queued search
    // continuations from any previous topology must not address these pages.
    ++d->m_documentGeneration;

    // 3. setup observers internal lists and data
    foreachObserver(notifySetup(d->m_pagesVector, DocumentObserver::DocumentChanged | DocumentObserver::UrlChanged));

    // 4. set initial page (restoring the page saved in xml if loaded)
    DocumentViewport loadedViewport = (*d->m_viewportIterator);
    if (loadedViewport.isValid()) {
        (*d->m_viewportIterator) = DocumentViewport();
        if (loadedViewport.pageNumber >= (int)d->m_pagesVector.size()) {
            loadedViewport.pageNumber = d->m_pagesVector.size() - 1;
        }
    } else {
        loadedViewport.pageNumber = 0;
    }
    setViewport(loadedViewport);

    // start bookmark saver timer
    if (!d->m_saveBookmarksTimer) {
        d->m_saveBookmarksTimer = new QTimer(this);
        connect(d->m_saveBookmarksTimer, &QTimer::timeout, this, [this] { d->saveDocumentInfo(); });
    }
    d->m_saveBookmarksTimer->start(5 * 60 * 1000);

    // start memory check timer
    if (!d->m_memCheckTimer) {
        d->m_memCheckTimer = new QTimer(this);
        connect(d->m_memCheckTimer, &QTimer::timeout, this, [this] { d->slotTimedMemoryCheck(); });
    }
    d->m_memCheckTimer->start(kMemCheckTime);

    const DocumentViewport nextViewport = d->nextDocumentViewport();
    if (nextViewport.isValid()) {
        setViewport(nextViewport);
        d->m_nextDocumentViewport = DocumentViewport();
        d->m_nextDocumentDestination = QString();
        d->m_alignNextDocumentTarget = false;
    }

    AudioPlayer::instance()->setDocument(fromFileDescriptor ? QUrl() : d->m_url, this);

    const QStringList docScripts = d->m_generator->metaData(QStringLiteral("DocumentScripts"), QStringLiteral("JavaScript")).toStringList();
    if (!docScripts.isEmpty()) {
        d->m_scripter = new Scripter(d);
        for (const QString &docscript : docScripts) {
            std::shared_ptr<Event> event = Event::createDocEvent(Event::DocOpen);
            d->executeScriptEvent(event, Okular::JavaScript, docscript);
        }
    }

    // Sessions that were created before the document was opened start from
    // the final default position, including a pending explicit viewport,
    // named destination, or document-open action, but diverge as soon as
    // either view moves.
    const DocumentViewport initialSessionViewport = viewport();
    for (DocumentViewSession *session : std::as_const(d->m_viewSessions)) {
        session->reset(initialSessionViewport);
    }

    return OpenSuccess;
}

bool DocumentPrivate::updateMetadataXmlNameAndDocSize()
{
    // m_docFileName is always local so we can use QFileInfo on it
    QFileInfo fileReadTest(m_docFileName);
    if (!fileReadTest.isFile() && !fileReadTest.isReadable()) {
        return false;
    }

    m_docSize = fileReadTest.size();

    // determine the related "xml document-info" filename
    if (m_url.isLocalFile()) {
        const QString filePath = docDataFileName(m_url, m_docSize);
        qCDebug(OkularCoreDebug) << "Metadata file is now:" << filePath;
        m_xmlFileName = filePath;
    } else {
        qCDebug(OkularCoreDebug) << "Metadata file: disabled";
        m_xmlFileName = QString();
    }

    return true;
}

KXMLGUIClient *Document::guiClient()
{
    if (d->m_generator) {
        Okular::GuiInterface *iface = qobject_cast<Okular::GuiInterface *>(d->m_generator);
        if (iface) {
            return iface->guiClient();
        }
    }
    return nullptr;
}

void Document::closeDocument()
{
    // check if there's anything to close...
    if (!d->m_generator) {
        return;
    }

    // Invalidate queued search workers before the first close callback. This
    // prevents reentrant event processing from reporting old page numbers to
    // observers while the topology is being torn down or replaced.
    ++d->m_documentGeneration;

    if (const Okular::Action *action = d->m_generator->additionalDocumentAction(CloseDocument)) {
        processDocumentAction(action, CloseDocument);
    }

    Q_EMIT aboutToClose();

    delete d->m_pageController;
    d->m_pageController = nullptr;

    delete d->m_scripter;
    d->m_scripter = nullptr;

    // remove requests left in queue
    d->clearAndWaitForRequests();

    if (d->m_fontThread) {
        disconnect(d->m_fontThread, nullptr, this, nullptr);
        d->m_fontThread->stopExtraction();
        d->m_fontThread->wait();
        d->m_fontThread = nullptr;
    }

    // stop any audio playback
    AudioPlayer::instance()->stopPlaybacks();

    // close the current document and save document info if a document is still opened
    if (d->m_generator && d->m_pagesVector.size() > 0) {
        d->saveDocumentInfo();

        // free the content of the opaque backend actions (if any)
        // this is a bit awkward since backends can store "random stuff" in the
        // BackendOpaqueAction nativeId qvariant so we need to tell them to free it
        // ideally we would just do that in the BackendOpaqueAction destructor
        // but that's too late in the cleanup process, i.e. the generator has already closed its document
        // and the document generator is nullptr
        for (const Page *p : std::as_const(d->m_pagesVector)) {
            const QList<ObjectRect *> &oRects = p->objectRects();
            for (const ObjectRect *oRect : oRects) {
                if (oRect->objectType() == ObjectRect::Action) {
                    const Action *a = static_cast<const Action *>(oRect->object());
                    const BackendOpaqueAction *backendAction = dynamic_cast<const BackendOpaqueAction *>(a);
                    if (backendAction) {
                        d->m_generator->freeOpaqueActionContents(*backendAction);
                    }
                }
            }

            const QList<FormField *> forms = p->formFields();
            for (const FormField *form : forms) {
                const QList<Action *> additionalActions = form->additionalActions();
                for (const Action *a : additionalActions) {
                    const BackendOpaqueAction *backendAction = dynamic_cast<const BackendOpaqueAction *>(a);
                    if (backendAction) {
                        d->m_generator->freeOpaqueActionContents(*backendAction);
                    }
                }
            }
        }

        d->m_generator->closeDocument();
    }

    if (d->m_synctex_scanner) {
        synctex_scanner_free(d->m_synctex_scanner);
        d->m_synctex_scanner = nullptr;
    }

    // stop timers
    if (d->m_memCheckTimer) {
        d->m_memCheckTimer->stop();
    }
    if (d->m_saveBookmarksTimer) {
        d->m_saveBookmarksTimer->stop();
    }

    if (d->m_generator) {
        // disconnect the generator from this document ...
        d->m_generator->d_func()->m_document = nullptr;
        // .. and this document from the generator signals
        disconnect(d->m_generator, nullptr, this, nullptr);

        Q_ASSERT(d->m_loadedGenerators.contains(d->m_generatorName));
    }
    d->m_generator = nullptr;
    d->m_generatorName = QString();
    d->m_url = QUrl();
    d->m_walletGenerator = nullptr;
    d->m_docFileName = QString();
    d->m_xmlFileName = QString();
    delete d->m_tempFile;
    d->m_tempFile = nullptr;
    delete d->m_archiveData;
    d->m_archiveData = nullptr;
    d->m_docSize = -1;
    d->m_exportCached = false;
    d->m_exportFormats.clear();
    d->m_exportToText = ExportFormat();
    d->m_fontsCached = false;
    d->m_fontsCache.clear();
    d->m_rotation = Rotation0;

    // Also invalidate searches that a synchronous close callback may have
    // started against the still-live old pages.
    ++d->m_documentGeneration;

    // send an empty list to observers (to free their data)
    foreachObserver(notifySetup({}, DocumentObserver::DocumentChanged | DocumentObserver::UrlChanged));

    // delete pages and clear 'd->m_pagesVector' container
    qDeleteAll(d->m_pagesVector);
    d->m_pagesVector.clear();

    // clear 'memory allocation' descriptors
    qDeleteAll(d->m_allocatedPixmaps);
    d->m_allocatedPixmaps.clear();

    // clear 'running searches' descriptors
    qDeleteAll(d->m_searches);
    d->m_searches.clear();

    // clear the visible areas and notify the observers
    qDeleteAll(d->m_pageRects);
    d->m_pageRects.clear();
    foreachObserver(notifyVisibleRectsChanged());

    // reset internal variables

    d->m_viewportHistory.clear();
    d->m_viewportHistory.emplace_back();
    d->m_viewportIterator = d->m_viewportHistory.begin();
    for (DocumentViewSession *session : std::as_const(d->m_viewSessions)) {
        session->reset(DocumentViewport());
    }
    d->m_allocatedPixmapsTotalMemory = 0;
    d->m_allocatedTextPagesFifo.clear();
    d->m_pageSize = PageSize();
    d->m_pageSizes.clear();

    d->m_documentInfo = DocumentInfo();
    d->m_documentInfoAskedKeys.clear();

    AudioPlayer::instance()->resetDocument();

    d->m_undoStack->clear();
    d->m_docdataMigrationNeeded = false;

#if HAVE_MALLOC_TRIM
    // trim unused memory, glibc should do this but it seems it does not
    // this can greatly decrease the [perceived] memory consumption of okular
    // see: https://sourceware.org/bugzilla/show_bug.cgi?id=14827
    malloc_trim(0);
#endif
}

void Document::addObserver(DocumentObserver *pObserver)
{
    Q_ASSERT(!d->m_observers.contains(pObserver));
    d->m_observers << pObserver;

    // if the observer is added while a document is already opened, tell it
    if (!d->m_pagesVector.isEmpty()) {
        pObserver->notifySetup(d->m_pagesVector, DocumentObserver::DocumentChanged | DocumentObserver::UrlChanged);
        pObserver->notifyViewportChanged(false /*disables smoothMove*/);
    }
}

void Document::removeObserver(DocumentObserver *pObserver)
{
    // remove observer from the set. it won't receive notifications anymore
    if (d->m_observers.contains(pObserver)) {
        // free observer's pixmap data
        for (Page *const page : std::as_const(d->m_pagesVector)) {
            page->deletePixmap(pObserver);
        }

        // [MEM] free observer's allocation descriptors
        auto aIt = d->m_allocatedPixmaps.begin();
        auto aEnd = d->m_allocatedPixmaps.end();
        while (aIt != aEnd) {
            AllocatedPixmap *p = *aIt;
            if (p->observer == pObserver) {
                aIt = d->m_allocatedPixmaps.erase(aIt);
                delete p;
            } else {
                ++aIt;
            }
        }

        for (PixmapRequest *executingRequest : std::as_const(d->m_executingPixmapRequests)) {
            if (executingRequest->observer() == pObserver) {
                d->cancelRenderingBecauseOf(executingRequest, nullptr);
            }
        }

        // remove observer entry from the set
        d->m_observers.remove(pObserver);
        for (DocumentViewSession *session : std::as_const(d->m_viewSessions)) {
            session->removeObserver(pObserver);
        }
    }
}

std::unique_ptr<DocumentViewSession> Document::createViewSession(DocumentObserver *observer)
{
    auto session = std::unique_ptr<DocumentViewSession>(new DocumentViewSession(this));
    if (observer) {
        session->addObserver(observer);
    }
    d->m_viewSessions.insert(session.get());
    return session;
}

void Document::reparseConfig()
{
    // reparse generator config and if something changed clear Pages
    bool configchanged = false;
    if (d->m_generator) {
        Okular::ConfigInterface *iface = qobject_cast<Okular::ConfigInterface *>(d->m_generator);
        if (iface) {
            configchanged = iface->reparseConfig();
        }
    }
    if (configchanged) {
        // invalidate pixmaps
        for (Page *const page : std::as_const(d->m_pagesVector)) {
            page->deletePixmaps();
        }

        // [MEM] remove allocation descriptors
        qDeleteAll(d->m_allocatedPixmaps);
        d->m_allocatedPixmaps.clear();
        d->m_allocatedPixmapsTotalMemory = 0;

        // send reload signals to observers
        foreachObserver(notifyContentsCleared(DocumentObserver::Pixmap));
    }

    // free memory if in 'low' profile
    if (SettingsCore::memoryLevel() == SettingsCore::EnumMemoryLevel::Low && !d->m_allocatedPixmaps.empty() && !d->m_pagesVector.isEmpty()) {
        d->cleanupPixmapMemory();
    }
}

bool Document::isOpened() const
{
    return d->m_generator;
}

bool Document::canConfigurePrinter() const
{
    if (d->m_generator) {
        const Okular::PrintInterface *iface = qobject_cast<Okular::PrintInterface *>(d->m_generator);
        return iface ? true : false;
    } else {
        return false;
    }
}

std::pair<SigningResult, QString> Document::sign(const NewSignatureData &data, const QString &newPath)
{
    if (d->m_generator->canSign()) {
        return d->m_generator->sign(data, newPath);
    } else {
        return {GenericSigningError, i18nc("Unsupported action", "Signing not implemented for this document type")};
    }
}

Okular::CertificateStore *Document::certificateStore() const
{
    return d->m_generator ? d->m_generator->certificateStore() : nullptr;
}

void Document::setEditorCommandOverride(const QString &editCmd)
{
    d->editorCommandOverride = editCmd;
}

QString Document::editorCommandOverride() const
{
    return d->editorCommandOverride;
}

DocumentInfo Document::documentInfo() const
{
    QSet<DocumentInfo::Key> keys;
    for (Okular::DocumentInfo::Key ks = Okular::DocumentInfo::Title; ks < Okular::DocumentInfo::Invalid; ks = Okular::DocumentInfo::Key(ks + 1)) {
        keys << ks;
    }

    return documentInfo(keys);
}

DocumentInfo Document::documentInfo(const QSet<DocumentInfo::Key> &keys) const
{
    DocumentInfo result = d->m_documentInfo;
    const QSet<DocumentInfo::Key> missingKeys = keys - d->m_documentInfoAskedKeys;

    if (d->m_generator && !missingKeys.isEmpty()) {
        DocumentInfo info = d->m_generator->generateDocumentInfo(missingKeys);

        if (missingKeys.contains(DocumentInfo::FilePath)) {
            info.set(DocumentInfo::FilePath, currentDocument().toDisplayString());
        }

        if (d->m_docSize != -1 && missingKeys.contains(DocumentInfo::DocumentSize)) {
            const QString sizeString = KFormat().formatByteSize(d->m_docSize);
            info.set(DocumentInfo::DocumentSize, sizeString);
        }
        if (missingKeys.contains(DocumentInfo::PagesSize)) {
            const QString pagesSize = d->pagesSizeString();
            if (!pagesSize.isEmpty()) {
                info.set(DocumentInfo::PagesSize, pagesSize);
            }
        }

        if (missingKeys.contains(DocumentInfo::Pages) && info.get(DocumentInfo::Pages).isEmpty()) {
            info.set(DocumentInfo::Pages, QString::number(this->pages()));
        }

        d->m_documentInfo.d->values.insert(info.d->values);
        d->m_documentInfo.d->titles.insert(info.d->titles);
        result.d->values.insert(info.d->values);
        result.d->titles.insert(info.d->titles);
    }
    d->m_documentInfoAskedKeys += keys;

    return result;
}

const DocumentSynopsis *Document::documentSynopsis() const
{
    return d->m_generator ? d->m_generator->generateDocumentSynopsis() : nullptr;
}

bool Document::setDocumentSynopsis(const DocumentSynopsis &synopsis, QString *errorText)
{
    if (!d->m_generator) {
        return false;
    }

    const bool success = d->m_generator->setDocumentSynopsis(synopsis, errorText);
    if (success) {
        setHistoryClean(false);
        foreachObserver(notifySetup(d->m_pagesVector, DocumentObserver::DocumentChanged));
    }
    return success;
}

void Document::startFontReading()
{
    if (!d->m_generator || !d->m_generator->hasFeature(Generator::FontInfo) || d->m_fontThread) {
        return;
    }

    if (d->m_fontsCached) {
        // in case we have cached fonts, simulate a reading
        // this way the API is the same, and users no need to care about the
        // internal caching
        for (int i = 0; i < d->m_fontsCache.count(); ++i) {
            Q_EMIT gotFont(d->m_fontsCache.at(i));
            Q_EMIT fontReadingProgress(i / pages());
        }
        Q_EMIT fontReadingEnded();
        return;
    }

    d->m_fontThread = new FontExtractionThread(d->m_generator, pages());
    connect(d->m_fontThread, &FontExtractionThread::gotFont, this, [this](const Okular::FontInfo &f) { d->fontReadingGotFont(f); });
    connect(d->m_fontThread.data(), &FontExtractionThread::progress, this, [this](int p) { d->slotFontReadingProgress(p); });

    d->m_fontThread->startExtraction(/*d->m_generator->hasFeature( Generator::Threaded )*/ true);
}

void Document::stopFontReading()
{
    if (!d->m_fontThread) {
        return;
    }

    disconnect(d->m_fontThread, nullptr, this, nullptr);
    d->m_fontThread->stopExtraction();
    d->m_fontThread = nullptr;
    d->m_fontsCache.clear();
}

bool Document::canProvideFontInformation() const
{
    return d->m_generator ? d->m_generator->hasFeature(Generator::FontInfo) : false;
}

bool Document::canSign() const
{
    return d->m_generator ? d->m_generator->canSign() : false;
}

const QList<EmbeddedFile *> *Document::embeddedFiles() const
{
    return d->m_generator ? d->m_generator->embeddedFiles() : nullptr;
}

const Page *Document::page(int n) const
{
    return (n >= 0 && n < d->m_pagesVector.count()) ? d->m_pagesVector.at(n) : nullptr;
}

const DocumentViewport &Document::viewport() const
{
    return (*d->m_viewportIterator);
}

const QList<VisiblePageRect *> &Document::visiblePageRects() const
{
    return d->m_pageRects;
}

void Document::setVisiblePageRects(const QList<VisiblePageRect *> &visiblePageRects, DocumentObserver *excludeObserver)
{
    qDeleteAll(d->m_pageRects);
    d->m_pageRects = visiblePageRects;
    // notify change to all other (different from id) observers
    for (DocumentObserver *o : std::as_const(d->m_observers)) {
        if (o != excludeObserver) {
            o->notifyVisibleRectsChanged();
        }
    }
}

uint Document::currentPage() const
{
    return (*d->m_viewportIterator).pageNumber;
}

uint Document::pages() const
{
    return d->m_pagesVector.size();
}

QUrl Document::currentDocument() const
{
    return d->m_url;
}

bool Document::isAllowed(Permission action) const
{
    if (action == Okular::AllowNotes && (d->m_docdataMigrationNeeded || !d->m_annotationEditingEnabled)) {
        return false;
    }
    if (action == Okular::AllowFillForms && d->m_docdataMigrationNeeded) {
        return false;
    }

#if !OKULAR_FORCE_DRM
    if (KAuthorized::authorize(QStringLiteral("skip_drm")) && !SettingsCore::obeyDRM()) {
        return true;
    }
#endif

    return d->m_generator ? d->m_generator->isAllowed(action) : false;
}

bool Document::supportsSearching() const
{
    return d->m_generator ? d->m_generator->hasFeature(Generator::TextExtraction) : false;
}

bool Document::supportsPageSizes() const
{
    return d->m_generator ? d->m_generator->hasFeature(Generator::PageSizes) : false;
}

bool Document::supportsTiles() const
{
    return d->m_generator ? d->m_generator->hasFeature(Generator::TiledRendering) : false;
}

PageSize::List Document::pageSizes() const
{
    if (d->m_generator) {
        if (d->m_pageSizes.isEmpty()) {
            d->m_pageSizes = d->m_generator->pageSizes();
        }
        return d->m_pageSizes;
    }
    return PageSize::List();
}

bool Document::canExportToText() const
{
    if (!d->m_generator) {
        return false;
    }

    d->cacheExportFormats();
    return !d->m_exportToText.isNull();
}

bool Document::exportToText(const QString &fileName) const
{
    if (!d->m_generator) {
        return false;
    }

    d->cacheExportFormats();
    if (d->m_exportToText.isNull()) {
        return false;
    }

    return d->m_generator->exportTo(fileName, d->m_exportToText);
}

ExportFormat::List Document::exportFormats() const
{
    if (!d->m_generator) {
        return ExportFormat::List();
    }

    d->cacheExportFormats();
    return d->m_exportFormats;
}

bool Document::exportTo(const QString &fileName, const ExportFormat &format) const
{
    return d->m_generator ? d->m_generator->exportTo(fileName, format) : false;
}

PdfCompressor Document::pdfCompressor() const
{
    return QThread::currentThread() == thread() && d->m_generator ? d->m_generator->pdfCompressor() : PdfCompressor{};
}

bool Document::canExportFlattenedPdf() const
{
    return QThread::currentThread() == thread() && d->m_generator && d->m_generator->canExportFlattenedPdf();
}

bool Document::exportFlattenedPdf(const QString &fileName, QString *errorText, int *flattenedAnnotations, int *preservedAnnotations)
{
    if (errorText) {
        errorText->clear();
    }
    if (flattenedAnnotations) {
        *flattenedAnnotations = 0;
    }
    if (preservedAnnotations) {
        *preservedAnnotations = 0;
    }
    const auto fail = [errorText](const QString &message) {
        if (errorText) {
            *errorText = message;
        }
        return false;
    };
    if (QThread::currentThread() != thread()) {
        return fail(i18n("PDF export must run on the document's owning thread."));
    }
    if (!canExportFlattenedPdf()) {
        return fail(i18n("This document backend does not support flattened PDF export."));
    }
    const QFileInfo target(fileName);
    if (fileName.isEmpty() || target.isSymLink() || (target.exists() && !target.isFile())) {
        return fail(i18n("Choose a regular output file for the flattened PDF."));
    }
    const auto nativePath = [](const QString &path) {
#ifdef Q_OS_WIN
        return std::filesystem::path(path.toStdWString());
#else
        return std::filesystem::path(QFile::encodeName(path).constData());
#endif
    };
    // Check both the current backing file and the original local URL, including
    // hard-link aliases. This API may only produce a separate, non-destructive copy.
    QStringList sources{d->m_docFileName};
    if (d->m_url.isLocalFile()) {
        sources.append(d->m_url.toLocalFile());
    }
    for (const QString &source : std::as_const(sources)) {
        if (target.exists() && QFileInfo::exists(source)) {
            std::error_code ec;
            const bool equivalent = std::filesystem::equivalent(nativePath(source), nativePath(fileName), ec);
            if (ec) {
                return fail(i18n("Could not verify that the output is different from the source PDF."));
            }
            if (equivalent) {
                return fail(i18n("The flattened PDF must be saved to a different file. Your editable source will not be overwritten."));
            }
        }
    }
    return d->m_generator->exportFlattenedPdf(fileName, errorText, flattenedAnnotations, preservedAnnotations);
}

bool Document::canRenderToImage() const
{
    return QThread::currentThread() == thread() && d->m_generator && d->m_generator->canRenderToImage();
}

QImage Document::renderToImage(int page, int dpi, bool includeAnnotations, QString *error)
{
    if (error) {
        error->clear();
    }
    const auto fail = [error](const QString &message) -> QImage {
        if (error) {
            *error = message;
        }
        return {};
    };
    // Check affinity before touching mutable document/backend state.
    if (QThread::currentThread() != thread()) {
        return fail(i18n("Page image export must run on the document's owning thread."));
    }
    if (!d->m_generator) {
        return fail(i18n("No document is open."));
    }
    if (page < 0 || page >= d->m_pagesVector.size()) {
        return fail(i18n("The requested page does not exist."));
    }
    if (dpi <= 0) {
        return fail(i18n("The image resolution must be positive."));
    }
    if (!d->m_generator->canRenderToImage()) {
        return fail(i18n("This document backend does not support image export."));
    }
    return d->m_generator->renderToImage(page, dpi, includeAnnotations, error);
}

bool Document::historyAtBegin() const
{
    return d->m_viewportIterator == d->m_viewportHistory.begin();
}

bool Document::historyAtEnd() const
{
    return d->m_viewportIterator == --(d->m_viewportHistory.end());
}

QVariant Document::metaData(const QString &key, const QVariant &option) const
{
    // if option starts with "src:" assume that we are handling a
    // source reference
    if (key == QLatin1String("NamedViewport") && option.toString().startsWith(QLatin1String("src:"), Qt::CaseInsensitive) && d->m_synctex_scanner) {
        const QString reference = option.toString();

        // The reference is of form "src:1111Filename", where "1111"
        // points to line number 1111 in the file "Filename".
        // Extract the file name and the numeral part from the reference string.
        // This will fail if Filename starts with a digit.
        QString name, lineString;
        // Remove "src:". Presence of substring has been checked before this
        // function is called.
        name = reference.mid(4);
        // split
        int nameLength = name.length();
        int i = 0;
        for (i = 0; i < nameLength; ++i) {
            if (!name[i].isDigit()) {
                break;
            }
        }
        lineString = name.left(i);
        name = name.mid(i);
        // Remove spaces.
        name = name.trimmed();
        lineString = lineString.trimmed();
        // Convert line to integer.
        bool ok;
        int line = lineString.toInt(&ok);
        if (!ok) {
            line = -1;
        }

        // Use column == -1 for now.
        if (synctex_display_query(d->m_synctex_scanner, QFile::encodeName(name).constData(), line, -1, 0) > 0) {
            synctex_node_p node;
            // For now use the first hit. Could possibly be made smarter
            // in case there are multiple hits.
            while ((node = synctex_scanner_next_result(d->m_synctex_scanner))) {
                Okular::DocumentViewport view;

                // TeX pages start at 1.
                view.pageNumber = synctex_node_page(node) - 1;

                if (view.pageNumber >= 0) {
                    const QSizeF dpi = d->m_generator->dpi();

                    // TeX small points ...
                    double px = (synctex_node_visible_h(node) * dpi.width()) / 72.27;
                    double py = (synctex_node_visible_v(node) * dpi.height()) / 72.27;
                    view.rePos.normalizedX = px / page(view.pageNumber)->width();
                    view.rePos.normalizedY = (py + 0.5) / page(view.pageNumber)->height();
                    view.rePos.enabled = true;
                    view.rePos.pos = Okular::DocumentViewport::Center;

                    return view.toString();
                }
            }
        }
    }
    return d->m_generator ? d->m_generator->metaData(key, option) : QVariant();
}

Rotation Document::rotation() const
{
    return d->m_rotation;
}

QSizeF Document::allPagesSize() const
{
    const auto getSize = [](const Page *page) { return QSizeF(page->width(), page->height()); };
    if (d->m_pagesVector.count() != 0) {
        const auto sample = getSize(d->m_pagesVector[0]);
        const auto isSameSize = [&](const Page *page) { return getSize(page) == sample; };
        if (std::ranges::all_of(d->m_pagesVector, isSameSize)) {
            return sample;
        }
    }
    return QSizeF();
}

QString Document::pageSizeString(int page) const
{
    if (d->m_generator) {
        if (d->m_generator->pagesSizeMetric() != Generator::None) {
            const Page *p = d->m_pagesVector.at(page);
            return d->localizedSize(QSizeF(p->width(), p->height()));
        }
    }
    return QString();
}

QSizeF Document::pageSizeInPoints(int page) const
{
    if (!d->m_generator || page < 0 || page >= d->m_pagesVector.size()) return {};
    const QSizeF dpi = d->m_generator->dpi();
    if (dpi.width() <= 0 || dpi.height() <= 0) return {};
    const Page *p = d->m_pagesVector.at(page);
    double width = p->width(), height = p->height();
    if (int(p->rotation()) % 2) std::swap(width, height);
    return QSizeF(width * 72.0 / dpi.width(), height * 72.0 / dpi.height());
}

static bool shouldCancelRenderingBecauseOf(const PixmapRequest &executingRequest, const PixmapRequest &otherRequest)
{
    // New request has higher priority -> cancel
    if (executingRequest.priority() > otherRequest.priority()) {
        return true;
    }

    // New request has lower priority -> don't cancel
    if (executingRequest.priority() < otherRequest.priority()) {
        return false;
    }

    // New request has same priority and is from a different observer -> don't cancel
    // AFAIK this never happens since all observers have different priorities
    if (executingRequest.observer() != otherRequest.observer()) {
        return false;
    }

    // Same priority and observer, different page number -> don't cancel
    // may still end up cancelled later in the parent caller if none of the requests
    // is of the executingRequest page and RemoveAllPrevious is specified
    if (executingRequest.pageNumber() != otherRequest.pageNumber()) {
        return false;
    }

    // Same priority, observer, page, different size -> cancel
    if (executingRequest.width() != otherRequest.width()) {
        return true;
    }

    // Same priority, observer, page, different size -> cancel
    if (executingRequest.height() != otherRequest.height()) {
        return true;
    }

    // Same priority, observer, page, different tiling -> cancel
    if (executingRequest.isTile() != otherRequest.isTile()) {
        return true;
    }

    // Same priority, observer, page, different tiling -> cancel
    if (executingRequest.isTile()) {
        const NormalizedRect bothRequestsRect = executingRequest.normalizedRect() | otherRequest.normalizedRect();
        if (!(bothRequestsRect == executingRequest.normalizedRect())) {
            return true;
        }
    }

    return false;
}

bool DocumentPrivate::cancelRenderingBecauseOf(PixmapRequest *executingRequest, PixmapRequest *newRequest)
{
    // No point in aborting the rendering already finished, let it go through
    if (!executingRequest->d->mResultImage.isNull()) {
        return false;
    }

    if (newRequest && newRequest->asynchronous() && executingRequest->partialUpdatesWanted()) {
        newRequest->setPartialUpdatesWanted(true);
    }

    TilesManager *tm = executingRequest->d->tilesManager();
    if (tm) {
        tm->setPixmap(nullptr, executingRequest->normalizedRect(), true /*isPartialPixmap*/);
        tm->setRequest(NormalizedRect(), 0, 0);
    }
    PagePrivate::PixmapObject object = executingRequest->page()->d->m_pixmaps.take(executingRequest->observer());
    delete object.m_pixmap;
    object.m_pixmap = nullptr;

    if (executingRequest->d->mShouldAbortRender != 0) {
        return false;
    }

    executingRequest->abortRender();

    if (m_generator->d_ptr->mTextPageGenerationThread && m_generator->d_ptr->mTextPageGenerationThread->page() == executingRequest->page()) {
        m_generator->d_ptr->mTextPageGenerationThread->abortExtraction();
    }

    return true;
}

void Document::requestPixmaps(const QList<PixmapRequest *> &requests)
{
    requestPixmaps(requests, RemoveAllPrevious);
}

void Document::requestPixmaps(const QList<PixmapRequest *> &requests, PixmapRequestFlags reqOptions)
{
    if (requests.isEmpty()) {
        return;
    }

    if (!d->m_pageController) {
        // delete requests..
        qDeleteAll(requests);
        // ..and return
        return;
    }

    QSet<DocumentObserver *> observersPixmapCleared;

    // 1. [CLEAN STACK] remove previous requests of requesterID
    const DocumentObserver *requesterObserver = requests.first()->observer();
    QSet<int> requestedPages;
    {
        for (const PixmapRequest *request : requests) {
            Q_ASSERT(request->observer() == requesterObserver);
            requestedPages.insert(request->pageNumber());
        }
    }
    const bool removeAllPrevious = reqOptions & RemoveAllPrevious;
    d->m_pixmapRequestsMutex.lock();
    auto sIt = d->m_pixmapRequestsStack.begin();
    auto sEnd = d->m_pixmapRequestsStack.end();
    while (sIt != sEnd) {
        if ((*sIt)->observer() == requesterObserver && (removeAllPrevious || requestedPages.contains((*sIt)->pageNumber()))) {
            // delete request and remove it from stack
            delete *sIt;
            sIt = d->m_pixmapRequestsStack.erase(sIt);
        } else {
            ++sIt;
        }
    }

    // 1.B [PREPROCESS REQUESTS] tweak some values of the requests
    // Requests for a page that no longer exists are collected out of 'requests'
    // instead of being deleted in place: the list is walked again below, and a
    // request that stayed in it after being deleted would be pushed on the stack
    // as a freed object. A view can still ask for a page that a topology change
    // removed, for instance a frame showing a page that is then detached.
    QList<PixmapRequest *> validRequests;
    validRequests.reserve(requests.size());
    for (PixmapRequest *request : requests) {
        // set the 'page field' (see PixmapRequest) and check if it is valid
        qCDebug(OkularCoreDebug).nospace() << "request observer=" << request->observer() << " " << request->width() << "x" << request->height() << "@" << request->pageNumber();
        if (d->m_pagesVector.value(request->pageNumber()) == nullptr) {
            // skip requests referencing an invalid page (must not happen)
            delete request;
            continue;
        }

        request->d->mPage = d->m_pagesVector.value(request->pageNumber());

        if (request->isTile()) {
            // Cache validity belongs to its raster size. A tile rendered before
            // a zoom change cannot satisfy a request at the new resolution.
            // Do not resize the manager here: an older request may still run.
            auto *manager = request->d->tilesManager();
            const bool sizeChanged = manager->width() != request->width() || manager->height() != request->height();
            NormalizedRect tilesRect;
            const QList<Tile> tiles = manager->tilesAt(request->normalizedRect(), TilesManager::TerminalTile);
            for (const Tile &tile : tiles) {
                if (sizeChanged || !tile.isValid()) {
                    if (tilesRect.isNull()) {
                        tilesRect = tile.rect();
                    } else {
                        tilesRect |= tile.rect();
                    }
                }
            }

            request->setNormalizedRect(tilesRect);
        }

        if (!request->asynchronous()) {
            request->d->mPriority = 0;
        }
        validRequests.append(request);
    }

    // 1.C [CANCEL REQUESTS] cancel those requests that are running and should be cancelled because of the new requests coming in
    if (d->m_generator->hasFeature(Generator::SupportsCancelling)) {
        for (PixmapRequest *executingRequest : std::as_const(d->m_executingPixmapRequests)) {
            bool newRequestsContainExecutingRequestPage = false;
            bool requestCancelled = false;
            for (PixmapRequest *newRequest : std::as_const(validRequests)) {
                if (newRequest->pageNumber() == executingRequest->pageNumber() && requesterObserver == executingRequest->observer()) {
                    newRequestsContainExecutingRequestPage = true;
                }

                if (shouldCancelRenderingBecauseOf(*executingRequest, *newRequest)) {
                    requestCancelled = d->cancelRenderingBecauseOf(executingRequest, newRequest);
                }
            }

            // If we were told to remove all the previous requests and the executing request page is not part of the new requests, cancel it
            if (!requestCancelled && removeAllPrevious && requesterObserver == executingRequest->observer() && !newRequestsContainExecutingRequestPage) {
                requestCancelled = d->cancelRenderingBecauseOf(executingRequest, nullptr);
            }

            if (requestCancelled) {
                observersPixmapCleared << executingRequest->observer();
            }
        }
    }

    // 2. [ADD TO STACK] add requests to stack
    for (PixmapRequest *request : std::as_const(validRequests)) {
        // add request to the 'stack' at the right place
        if (request->priority() == 0) {
            // add priority zero requests to the top of the stack
            d->m_pixmapRequestsStack.push_back(request);
        } else {
            // insert in stack sorted by priority
            auto it = std::ranges::find_if(d->m_pixmapRequestsStack, [&](const auto &it) { //
                return it->priority() <= request->priority();
            });
            d->m_pixmapRequestsStack.insert(it, request);
        }
    }
    d->m_pixmapRequestsMutex.unlock();

    // 3. [START FIRST GENERATION] if <NO>generator is ready, start a new generation,
    // or else (if gen is running) it will be started when the new contents will
    // come from generator (in requestDone())</NO>
    // all handling of requests put into sendGeneratorPixmapRequest
    //    if ( generator->canRequestPixmap() )
    d->sendGeneratorPixmapRequest();

    for (DocumentObserver *o : std::as_const(observersPixmapCleared)) {
        o->notifyContentsCleared(Okular::DocumentObserver::Pixmap);
    }
}

void Document::requestTextPage(uint pageNumber)
{
    Page *kp = d->m_pagesVector[pageNumber];
    if (!d->m_generator || !kp) {
        return;
    }

    // Memory management for TextPages

    d->m_generator->generateTextPage(kp);
}

void DocumentPrivate::notifyAnnotationChanges(int page)
{
    foreachObserverD(notifyPageChanged(page, DocumentObserver::Annotations));
}

void DocumentPrivate::notifyFormChanges(int /*page*/)
{
    recalculateForms();
}

void Document::recalculateForms()
{
    d->recalculateForms();
}

namespace {
bool validNumberedCalloutPattern(const QString &pattern)
{
    if (pattern.size() > 256 || !pattern.contains(QStringLiteral("{n}"))) {
        return false;
    }
    QString literals = pattern;
    literals.replace(QStringLiteral("{n}"), QString());
    literals.replace(QStringLiteral("{page}"), QString());
    if (literals.contains(QLatin1Char('{')) || literals.contains(QLatin1Char('}'))) {
        return false;
    }
    for (QChar ch : pattern) {
        if (ch.category() == QChar::Other_Control || ch == QChar(0x2028) || ch == QChar(0x2029)) {
            return false;
        }
    }
    return true;
}

QString numberedCalloutLabelFor(const QString &pattern, int page, int number)
{
    QString label = pattern;
    label.replace(QStringLiteral("{page}"), QString::number(page + 1));
    label.replace(QStringLiteral("{n}"), QString::number(number));
    return label;
}
}

QString Document::numberedCalloutNumberingPattern() const
{
    const auto *editor = dynamic_cast<const NumberedCalloutNumberingInterface *>(d->m_generator);
    const auto config = editor ? QJsonDocument::fromJson(editor->numberedCalloutNumberingJson().toUtf8()).object() : QJsonObject();
    const QString pattern = config.value(QStringLiteral("pattern")).toString();
    return validNumberedCalloutPattern(pattern) ? pattern : QStringLiteral("{n}");
}

bool Document::numberedCalloutNumberingRestartsPerPage() const
{
    const auto *editor = dynamic_cast<const NumberedCalloutNumberingInterface *>(d->m_generator);
    const auto config = editor ? QJsonDocument::fromJson(editor->numberedCalloutNumberingJson().toUtf8()).object() : QJsonObject();
    return config.value(QStringLiteral("restartPerPage")).toBool(false);
}

bool Document::canEditNumberedCalloutNumbering() const
{
    const auto *editor = dynamic_cast<const NumberedCalloutNumberingInterface *>(d->m_generator);
    return isOpened() && d->m_annotationEditingEnabled && isAllowed(AllowNotes) && editor && editor->canEditNumberedCalloutNumbering();
}

bool Document::canRenderNumberedCalloutNumbering(QString *errorText) const
{
    const auto *editor = dynamic_cast<const NumberedCalloutNumberingInterface *>(d->m_generator);
    return !editor || editor->validateNumberedCalloutLabel(numberedCalloutLabelFor(numberedCalloutNumberingPattern(), 0, 1), errorText);
}

int Document::nextNumberedCalloutNumber(int page) const
{
    if (!isValidPageIndex(d->m_pagesVector, page)) {
        return 0;
    }
    if (!numberedCalloutNumberingRestartsPerPage()) {
        return nextOrderedCalloutNumber();
    }
    int maximum = 0;
    for (const Annotation *annotation : d->m_pagesVector[page]->annotations()) {
        if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isNumberedCallout()) {
            maximum = std::max(maximum, annotation->orderedCalloutNumber());
        }
    }
    return maximum == INT_MAX ? 0 : maximum + 1;
}

int Document::nextOrderedCalloutNumber() const
{
    int maximum = 0;
    for (const Page *page : std::as_const(d->m_pagesVector)) {
        for (const Annotation *annotation : page->annotations()) {
            if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isOrderedCallout()) {
                maximum = std::max(maximum, annotation->orderedCalloutNumber());
            }
        }
    }
    return maximum == INT_MAX ? 0 : maximum + 1;
}

int Document::nextNumberedCalloutId() const
{
    int maximum = 0;
    for (const Page *page : std::as_const(d->m_pagesVector)) {
        for (const Annotation *annotation : page->annotations()) {
            if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isNumberedCallout()) {
                maximum = std::max(maximum, annotation->numberedCalloutId());
            }
        }
    }
    return maximum == INT_MAX ? 0 : maximum + 1;
}

bool Document::exportNumberedCalloutsCsv(const QString &fileName, QString *errorText) const
{
    if (errorText) {
        errorText->clear();
    }
    const auto fail = [errorText](const QString &message) {
        if (errorText) {
            *errorText = message;
        }
        return false;
    };
    if (QThread::currentThread() != thread() || !isOpened()) {
        return fail(i18n("Open a document before exporting Numbered Callouts."));
    }
    const QFileInfo target(fileName);
    if (fileName.isEmpty() || target.isSymLink() || (target.exists() && !target.isFile())) {
        return fail(i18n("Choose a regular output file for the CSV."));
    }
    const auto nativePath = [](const QString &path) {
#ifdef Q_OS_WIN
        return std::filesystem::path(path.toStdWString());
#else
        return std::filesystem::path(QFile::encodeName(path).constData());
#endif
    };
    QStringList sources{d->m_docFileName};
    if (d->m_url.isLocalFile()) {
        sources.append(d->m_url.toLocalFile());
    }
    for (const QString &source : std::as_const(sources)) {
        if (target.exists() && QFileInfo::exists(source)) {
            std::error_code ec;
            const bool equivalent = std::filesystem::equivalent(nativePath(source), nativePath(fileName), ec);
            if (ec || equivalent) {
                return fail(i18n("The CSV must be saved to a different file. Your source document will not be overwritten."));
            }
        }
    }
    // Quote source verbatim except the leading apostrophe required to prevent
    // spreadsheet formula execution. Quoting alone does not neutralize formulas.
    const auto sourceCell = [](QString source) -> QString {
        qsizetype first = 0;
        while (first < source.size() && (source[first].isSpace() || source[first].unicode() < 0x20 || source[first].unicode() == 0xfeff)) {
            ++first;
        }
        const bool formula = first < source.size() && QStringLiteral("=+-@").contains(source[first]);
        const bool leadingControl = !source.isEmpty() && QStringLiteral("\t\r\n").contains(source.front());
        if (formula || leadingControl) {
            source.prepend(QLatin1Char('\''));
        }
        source.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QLatin1Char('"') + source + QLatin1Char('"');
    };
    QSaveFile output(fileName);
    if (!output.open(QIODevice::WriteOnly)) {
        return fail(output.errorString());
    }
    const QByteArray header = QByteArray::fromHex("efbbbf") + QByteArrayLiteral("Page,Internal ID,Number,LaTeX\r\n");
    if (output.write(header) != header.size()) {
        return fail(output.errorString());
    }
    for (int page = 0; page < d->m_pagesVector.size(); ++page) {
        QList<const Annotation *> notes;
        for (const Annotation *annotation : d->m_pagesVector[page]->annotations()) {
            if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isNumberedCallout()) {
                notes.append(annotation);
            }
        }
        std::stable_sort(notes.begin(), notes.end(), [](const Annotation *a, const Annotation *b) { return a->orderedCalloutNumber() < b->orderedCalloutNumber(); });
        for (const Annotation *annotation : std::as_const(notes)) {
            const QString sequence = QString::number(annotation->orderedCalloutNumber());
            const QString label = annotation->numberedCalloutLabel();
            // Preserve custom labels such as 1-1 as text rather than Excel dates.
            const QString numberCell = label == sequence ? sequence : sourceCell(QLatin1Char('\'') + label);
            const QByteArray row = (QString::number(page + 1) + QLatin1Char(',') + QString::number(annotation->numberedCalloutId()) + QLatin1Char(',')
                + numberCell + QLatin1Char(',') + sourceCell(annotation->contents()) + QStringLiteral("\r\n")).toUtf8();
            if (output.write(row) != row.size()) {
                return fail(output.errorString());
            }
        }
    }
    if (!output.commit()) {
        return fail(output.errorString());
    }
    return true;
}

bool Document::renumberNumberedCallouts(QString *errorText)
{
    return setNumberedCalloutNumbering(numberedCalloutNumberingPattern(), numberedCalloutNumberingRestartsPerPage(), errorText);
}

bool Document::reorderNumberedCallouts(const QList<QPair<int, Annotation *>> &orderedAnnotations, int pageNumber, QString *errorText)
{
    if (errorText) {
        errorText->clear();
    }
    const auto fail = [errorText](const QString &message) {
        if (errorText) {
            *errorText = message;
        }
        return false;
    };
    if (QThread::currentThread() != thread() || !isOpened()) {
        return fail(i18n("Open a document before reordering Numbered Callouts."));
    }
    if (!isValidPageIndex(d->m_pagesVector, pageNumber)) {
        return fail(i18n("The Numbered Callout page is not valid."));
    }
    if (orderedAnnotations.isEmpty()) {
        return true;
    }
    if (!d->m_annotationEditingEnabled || !isAllowed(AllowNotes)) {
        return fail(i18n("Numbered Callouts cannot be edited in this document."));
    }
    if (!d->m_prevPropsOfAnnotBeingModified.isNull()) {
        return fail(i18n("Finish editing the annotation before reordering Numbered Callouts."));
    }

    const bool restartPerPage = numberedCalloutNumberingRestartsPerPage();
    QHash<Annotation *, qsizetype> prefixRanks;
    for (qsizetype rank = 0; rank < orderedAnnotations.size(); ++rank) {
        const auto &entry = orderedAnnotations[rank];
        const int page = entry.first;
        Annotation *annotation = entry.second;
        // A stale pointer must never be dereferenced: prove membership in the
        // current page first. Internal IDs are editable and may be duplicated.
        if (!annotation || !isValidPageIndex(d->m_pagesVector, page) || (restartPerPage && page != pageNumber)
            || !d->m_pagesVector[page]->annotations().contains(annotation)) {
            return fail(i18n("A selected Numbered Callout no longer exists on the specified page in the numbering scope."));
        }
        if (prefixRanks.contains(annotation)) {
            return fail(i18n("Each Numbered Callout may appear only once in the clicked sequence."));
        }
        if (annotation->subType() != Annotation::AStamp || !annotation->isOkularLatex() || !annotation->isNumberedCallout()) {
            return fail(i18n("A selected annotation is not a Numbered Callout."));
        }
        prefixRanks.insert(annotation, rank);
    }
    struct Callout {
        int page;
        Annotation *annotation;
    };
    QList<Callout> callouts;
    for (int page = 0; page < d->m_pagesVector.size(); ++page) {
        if (restartPerPage && page != pageNumber) {
            continue;
        }
        for (Annotation *annotation : d->m_pagesVector[page]->annotations()) {
            if (annotation->subType() != Annotation::AStamp || !annotation->isOkularLatex() || !annotation->isNumberedCallout()) {
                continue;
            }
            if (callouts.size() == INT_MAX) {
                return fail(i18n("The Numbered Callout number limit has been reached."));
            }
            callouts.append({page, annotation});
        }
    }
    // Stable sorting also preserves annotation-list order for exact ties.
    std::stable_sort(callouts.begin(), callouts.end(), [&prefixRanks](const Callout &a, const Callout &b) {
        const auto aRank = prefixRanks.constFind(a.annotation);
        const auto bRank = prefixRanks.constFind(b.annotation);
        if (aRank != prefixRanks.cend() || bRank != prefixRanks.cend()) {
            if (aRank == prefixRanks.cend()) {
                return false;
            }
            if (bRank == prefixRanks.cend()) {
                return true;
            }
            return aRank.value() < bRank.value();
        }
        if (a.annotation->orderedCalloutNumber() != b.annotation->orderedCalloutNumber()) {
            return a.annotation->orderedCalloutNumber() < b.annotation->orderedCalloutNumber();
        }
        if (a.page != b.page) {
            return a.page < b.page;
        }
        return a.annotation->numberedCalloutId() < b.annotation->numberedCalloutId();
    });

    struct Change {
        int page;
        Annotation *annotation;
        int number;
        QString label;
    };
    QList<Change> changes;
    const QString pattern = numberedCalloutNumberingPattern();
    const auto *editor = dynamic_cast<const NumberedCalloutNumberingInterface *>(d->m_generator);
    qint64 next = 0;
    for (const Callout &callout : std::as_const(callouts)) {
        if (++next > INT_MAX) {
            return fail(i18n("The Numbered Callout number limit has been reached."));
        }
        const int number = static_cast<int>(next);
        const QString label = numberedCalloutLabelFor(pattern, callout.page, number);
        Annotation *annotation = callout.annotation;
        if (annotation->orderedCalloutNumber() == number && annotation->numberedCalloutLabel() == label) {
            continue;
        }
        if (editor && !editor->validateNumberedCalloutLabel(label, errorText)) {
            return false;
        }
        if (!canModifyPageAnnotation(annotation)) {
            return fail(i18n("Cannot reorder a locked or read-only Numbered Callout."));
        }
        changes.append({callout.page, annotation, number, label});
    }
    // Complete the preflight before any mutation, and avoid empty undo entries.
    if (changes.isEmpty()) {
        return true;
    }
    d->m_undoStack->beginMacro(i18n("Reorder Numbered Callouts"));
    for (const Change &change : std::as_const(changes)) {
        prepareToModifyAnnotationProperties(change.annotation);
        change.annotation->setOrderedCalloutNumber(change.number);
        change.annotation->setNumberedCalloutLabel(change.label);
        change.annotation->setModificationDate(QDateTime::currentDateTime());
        modifyPageAnnotationProperties(change.page, change.annotation);
    }
    d->m_undoStack->endMacro();
    return true;
}

bool Document::setNumberedCalloutNumbering(const QString &pattern, bool restartPerPage, QString *errorText)
{
    if (errorText) {
        errorText->clear();
    }
    if (!validNumberedCalloutPattern(pattern)) {
        if (errorText) {
            *errorText = i18n("Use at most 256 characters, include {n}, and use only {page} and {n} placeholders without line breaks.");
        }
        return false;
    }
    const bool changeFormat = pattern != numberedCalloutNumberingPattern() || restartPerPage != numberedCalloutNumberingRestartsPerPage();
    auto *editor = dynamic_cast<NumberedCalloutNumberingInterface *>(d->m_generator);
    if (!isOpened() || (changeFormat && !canEditNumberedCalloutNumbering())) {
        if (errorText) {
            *errorText = i18n("Numbered Callout format cannot be changed in this document.");
        }
        return false;
    }
    if (editor && !editor->validateNumberedCalloutLabel(numberedCalloutLabelFor(pattern, 0, 1), errorText)) {
        return false;
    }
    struct Change {
        int page;
        Annotation *annotation;
        int number;
        QString label;
    };
    QList<Change> changes;
    qint64 next = 0;
    for (int pageNumber = 0; pageNumber < d->m_pagesVector.size(); ++pageNumber) {
        if (restartPerPage) {
            next = 0;
        }
        QList<Annotation *> notes;
        for (Annotation *annotation : d->m_pagesVector[pageNumber]->annotations()) {
            if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isNumberedCallout()) {
                if (annotation->numberedCalloutId() <= 0) {
                    if (errorText) *errorText = i18n("A Numbered Callout has no valid internal ID.");
                    return false;
                }
                notes.append(annotation);
            }
        }
        std::stable_sort(notes.begin(), notes.end(), [](const Annotation *a, const Annotation *b) { return a->numberedCalloutId() < b->numberedCalloutId(); });
        for (Annotation *annotation : std::as_const(notes)) {
            if (++next > INT_MAX) {
                if (errorText) *errorText = i18n("The Numbered Callout number limit has been reached.");
                return false;
            }
            const QString label = numberedCalloutLabelFor(pattern, pageNumber, static_cast<int>(next));
            if (annotation->orderedCalloutNumber() != next || annotation->numberedCalloutLabel() != label) {
                if (editor && !editor->validateNumberedCalloutLabel(label, errorText)) {
                    return false;
                }
                if (!canModifyPageAnnotation(annotation)) {
                    if (errorText) *errorText = i18n("Cannot renumber a locked or read-only Numbered Callout.");
                    return false;
                }
                changes.append({pageNumber, annotation, static_cast<int>(next), label});
            }
        }
    }
    // Validate the entire operation first, and avoid an empty undo entry.
    if (changes.isEmpty() && !changeFormat) {
        return true;
    }
    QString beforeJson;
    QString afterJson;
    if (changeFormat) {
        beforeJson = editor->numberedCalloutNumberingJson();
        QJsonObject config;
        config.insert(QStringLiteral("version"), 1);
        config.insert(QStringLiteral("pattern"), pattern);
        config.insert(QStringLiteral("restartPerPage"), restartPerPage);
        afterJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
        // Fail before changing annotations or creating an undo item.
        if (!editor->setNumberedCalloutNumberingJson(afterJson, errorText)) {
            return false;
        }
    }
    d->m_undoStack->beginMacro(changeFormat ? i18n("Change Numbered Callout Format") : i18n("Renumber Callouts"));
    if (changeFormat) {
        d->m_undoStack->push(new NumberedCalloutNumberingCommand(d, beforeJson, afterJson));
    }
    for (const Change &change : std::as_const(changes)) {
        prepareToModifyAnnotationProperties(change.annotation);
        change.annotation->setOrderedCalloutNumber(change.number);
        change.annotation->setNumberedCalloutLabel(change.label);
        change.annotation->setModificationDate(QDateTime::currentDateTime());
        modifyPageAnnotationProperties(change.page, change.annotation);
    }
    d->m_undoStack->endMacro();
    return true;
}

void Document::addPageAnnotation(int page, Annotation *annotation)
{
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    // Allocate only for a new insertion, including pasted copies. The undo
    // command retains this number on redo; reopening a PDF does not come here.
    if (annotation->subType() == Annotation::AStamp && annotation->isOkularLatex() && annotation->isOrderedCallout()) {
        const int number = nextNumberedCalloutNumber(page);
        if (!number) {
            Q_EMIT error(i18n("The Numbered Callout number limit has been reached."), 5000);
            return;
        }
        const int id = nextNumberedCalloutId();
        if (!id) {
            Q_EMIT error(i18n("The Numbered Callout ID limit has been reached."), 5000);
            return;
        }
        annotation->setOrderedCalloutNumber(number);
        annotation->setNumberedCalloutId(id);
        annotation->setNumberedCalloutLabel(numberedCalloutLabelFor(numberedCalloutNumberingPattern(), page, number));
    }

    // Transform annotation's base boundary rectangle into unrotated coordinates
    Page *p = d->m_pagesVector[page];
    QTransform t = p->d->rotationMatrix();
    annotation->d_ptr->baseTransform(t.inverted());
    QUndoCommand *uc = new AddAnnotationCommand(this->d, annotation, page);
    d->m_undoStack->push(uc);
}

static int annotationOrderDestination(int from, int count, Document::AnnotationOrder operation)
{
    switch (operation) {
    case Document::AnnotationOrder::BringToFront:
        return count - 1;
    case Document::AnnotationOrder::BringForward:
        return from + 1;
    case Document::AnnotationOrder::SendBackward:
        return from - 1;
    case Document::AnnotationOrder::SendToBack:
        return 0;
    }
    return -1;
}

bool Document::canReorderPageAnnotation(int page, const Annotation *annotation, AnnotationOrder operation) const
{
    const Page *kp = d->m_pagesVector.value(page);
    if (!kp || !annotation) {
        return false;
    }
    const int from = kp->m_annotations.indexOf(annotation);
    const int to = annotationOrderDestination(from, kp->m_annotations.size(), operation);
    if (from < 0 || from == to || to < 0 || to >= kp->m_annotations.size() || !canModifyPageAnnotation(annotation)
        || annotation->subType() == Annotation::AWidget || (annotation->flags() & (Annotation::DenyDelete | Annotation::Hidden))) {
        return false;
    }
    auto *iface = qobject_cast<SaveInterface *>(d->m_generator);
    AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;
    return proxy && proxy->supports(AnnotationProxy::Reordering);
}

bool Document::reorderPageAnnotation(int page, Annotation *annotation, AnnotationOrder operation)
{
    if (!canReorderPageAnnotation(page, annotation, operation)) {
        return false;
    }
    const auto &annotations = d->m_pagesVector.at(page)->m_annotations;
    const int from = annotations.indexOf(annotation);
    const int to = annotationOrderDestination(from, annotations.size(), operation);
    if (!d->performReorderPageAnnotation(page, annotation, to)) {
        return false;
    }
    d->m_undoStack->push(new ReorderAnnotationCommand(d, annotation, page, from, to));
    return true;
}

std::shared_ptr<void> Document::annotationAppearance(const Annotation *annotation) const
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(d->m_generator);
    AnnotationProxy *proxy = iface ? iface->annotationProxy() : nullptr;
    return proxy ? proxy->annotationAppearance(annotation) : std::shared_ptr<void>();
}

bool Document::canModifyPageAnnotation(const Annotation *annotation) const
{
    if (!annotation || (annotation->flags() & Annotation::DenyWrite)) {
        return false;
    }

    if (!isAllowed(Okular::AllowNotes)) {
        return false;
    }

    if ((annotation->flags() & Annotation::External) && !d->canModifyExternalAnnotations()) {
        return false;
    }

    switch (annotation->subType()) {
    case Annotation::AText:
    case Annotation::ALine:
    case Annotation::AGeom:
    case Annotation::AHighlight:
    case Annotation::AStamp:
    case Annotation::AInk:
        return true;
    case Annotation::AWidget:
#if HAVE_NEW_SIGNATURE_API
        return dynamic_cast<const SignatureAnnotation *>(annotation);
#endif
        return false;
    default:
        return false;
    }
}

void Document::prepareToModifyAnnotationProperties(Annotation *annotation)
{
    if (!annotation) {
        return;
    }

    Q_ASSERT(d->m_prevPropsOfAnnotBeingModified.isNull());
    if (!d->m_prevPropsOfAnnotBeingModified.isNull()) {
        qCCritical(OkularCoreDebug) << "Error: Document::prepareToModifyAnnotationProperties has already been called since last call to Document::modifyPageAnnotationProperties";
        return;
    }
    d->m_prevPropsOfAnnotBeingModified = annotation->getAnnotationPropertiesDomNode(true);
}

void Document::modifyPageAnnotationProperties(int page, Annotation *annotation)
{
    modifyPageAnnotationProperties(page, annotation, false);
}

void Document::modifyPageAnnotationProperties(int page, Annotation *annotation, bool mergeWithPrevious)
{
    Q_ASSERT(!d->m_prevPropsOfAnnotBeingModified.isNull());
    if (d->m_prevPropsOfAnnotBeingModified.isNull()) {
        qCCritical(OkularCoreDebug) << "Error: Document::prepareToModifyAnnotationProperties must be called before Annotation is modified";
        return;
    }
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        d->m_prevPropsOfAnnotBeingModified.clear();
        return;
    }
    QDomNode prevProps = d->m_prevPropsOfAnnotBeingModified;
    QUndoCommand *uc = new Okular::ModifyAnnotationPropertiesCommand(d, annotation, page, prevProps, annotation->getAnnotationPropertiesDomNode(true), mergeWithPrevious);
    d->m_undoStack->push(uc);
    d->m_prevPropsOfAnnotBeingModified.clear();
}

void Document::translatePageAnnotation(int page, Annotation *annotation, const NormalizedPoint &delta)
{
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    int complete = (annotation->flags() & Okular::Annotation::BeingMoved) == 0;
    QUndoCommand *uc = new Okular::TranslateAnnotationCommand(d, annotation, page, delta, complete);
    d->m_undoStack->push(uc);
}

void Document::adjustPageAnnotation(int page, Annotation *annotation, const Okular::NormalizedPoint &delta1, const Okular::NormalizedPoint &delta2)
{
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    const bool complete = (annotation->flags() & Okular::Annotation::BeingResized) == 0;
    QUndoCommand *uc = new Okular::AdjustAnnotationCommand(d, annotation, page, delta1, delta2, complete);
    d->m_undoStack->push(uc);
}

void Document::editPageAnnotationContents(int page, Annotation *annotation, const QString &newContents, int newCursorPos, int prevCursorPos, int prevAnchorPos)
{
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    QString prevContents = annotation->contents();
    QUndoCommand *uc = new EditAnnotationContentsCommand(d, annotation, page, newContents, newCursorPos, prevContents, prevCursorPos, prevAnchorPos);
    d->m_undoStack->push(uc);
}

bool Document::canRemovePageAnnotation(const Annotation *annotation) const
{
    if (!annotation || (annotation->flags() & Annotation::DenyDelete)) {
        return false;
    }

    if ((annotation->flags() & Annotation::External) && !d->canRemoveExternalAnnotations()) {
        return false;
    }

    switch (annotation->subType()) {
    case Annotation::AText:
    case Annotation::ALine:
    case Annotation::AGeom:
    case Annotation::AHighlight:
    case Annotation::AStamp:
    case Annotation::AInk:
    case Annotation::ACaret:
        return true;
    default:
        return false;
    }
}

void Document::removePageAnnotation(int page, Annotation *annotation)
{
    if (!annotation || !isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    QUndoCommand *uc = new RemoveAnnotationCommand(this->d, annotation, page);
    d->m_undoStack->push(uc);
}

void Document::removePageAnnotations(int page, const QList<Annotation *> &annotations)
{
    if (!isValidPageIndex(d->m_pagesVector, page)) {
        return;
    }

    d->m_undoStack->beginMacro(i18nc("remove a collection of annotations from the page", "remove annotations"));
    for (Annotation *annotation : annotations) {
        if (!annotation) {
            continue;
        }
        QUndoCommand *uc = new RemoveAnnotationCommand(this->d, annotation, page);
        d->m_undoStack->push(uc);
    }
    d->m_undoStack->endMacro();
}

bool DocumentPrivate::canAddAnnotationsNatively() const
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);

    if (iface && iface->supportsOption(Okular::SaveInterface::SaveChanges) && iface->annotationProxy() && iface->annotationProxy()->supports(AnnotationProxy::Addition)) {
        return true;
    }

    return false;
}

bool DocumentPrivate::canModifyExternalAnnotations() const
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);

    if (iface && iface->supportsOption(Okular::SaveInterface::SaveChanges) && iface->annotationProxy() && iface->annotationProxy()->supports(AnnotationProxy::Modification)) {
        return true;
    }

    return false;
}

bool DocumentPrivate::canRemoveExternalAnnotations() const
{
    Okular::SaveInterface *iface = qobject_cast<Okular::SaveInterface *>(m_generator);

    if (iface && iface->supportsOption(Okular::SaveInterface::SaveChanges) && iface->annotationProxy() && iface->annotationProxy()->supports(AnnotationProxy::Removal)) {
        return true;
    }

    return false;
}

void Document::setPageTextSelection(int page, std::unique_ptr<RegularAreaRect> &&rect, const QColor &color)
{
    Page *kp = d->m_pagesVector[page];
    if (!d->m_generator || !kp) {
        return;
    }

    // add or remove the selection basing whether rect is null or not
    if (rect) {
        kp->d->setTextSelections(*rect, color);
    } else {
        kp->d->deleteTextSelections();
    }

    // notify observers about the change
    foreachObserver(notifyPageChanged(page, DocumentObserver::TextSelection));
}

bool Document::canUndo() const
{
    return d->m_undoStack->canUndo();
}

bool Document::canRedo() const
{
    return d->m_undoStack->canRedo();
}

/* REFERENCE IMPLEMENTATION: better calling setViewport from other code
void Document::setNextPage()
{
    // advance page and set viewport on observers
    if ( (*d->m_viewportIterator).pageNumber < (int)d->m_pagesVector.count() - 1 )
        setViewport( DocumentViewport( (*d->m_viewportIterator).pageNumber + 1 ) );
}

void Document::setPrevPage()
{
    // go to previous page and set viewport on observers
    if ( (*d->m_viewportIterator).pageNumber > 0 )
        setViewport( DocumentViewport( (*d->m_viewportIterator).pageNumber - 1 ) );
}
*/

void Document::setViewport(const DocumentViewport &viewport, DocumentObserver *excludeObserver, bool smoothMove, bool updateHistory)
{
    DocumentViewport sanitizedViewport = viewport;
    if (sanitizedViewport.rePos.enabled) {
        if (!std::isfinite(sanitizedViewport.rePos.normalizedX)) {
            sanitizedViewport.rePos.normalizedX = 0.5;
        }
        if (!std::isfinite(sanitizedViewport.rePos.normalizedY)) {
            sanitizedViewport.rePos.normalizedY = 0.0;
        }
    }

    if (!sanitizedViewport.isValid()) {
        qCDebug(OkularCoreDebug) << "invalid viewport:" << sanitizedViewport.toString();
        return;
    }
    if (sanitizedViewport.pageNumber >= int(d->m_pagesVector.count())) {
        // qCDebug(OkularCoreDebug) << "viewport out of document:" << sanitizedViewport.toString();
        return;
    }

    // if already broadcasted, don't redo it
    DocumentViewport &oldViewport = *d->m_viewportIterator;
    // disabled by enrico on 2005-03-18 (less debug output)
    // if ( viewport == oldViewport )
    //    qCDebug(OkularCoreDebug) << "setViewport with the same viewport.";

    const int oldPageNumber = oldViewport.pageNumber;

    // set internal viewport taking care of history
    if (oldViewport.pageNumber == sanitizedViewport.pageNumber || !oldViewport.isValid() || !updateHistory) {
        // if page is unchanged save the viewport at current position in queue
        oldViewport = sanitizedViewport;
    } else {
        // remove elements after viewportIterator in queue
        d->m_viewportHistory.erase(++d->m_viewportIterator, d->m_viewportHistory.end());

        // keep the list to a reasonable size by removing head when needed
        if (d->m_viewportHistory.size() >= OKULAR_HISTORY_MAXSTEPS) {
            d->m_viewportHistory.pop_front();
        }

        // add the item at the end of the queue
        d->m_viewportIterator = d->m_viewportHistory.insert(d->m_viewportHistory.end(), sanitizedViewport);
    }

    const int currentViewportPage = (*d->m_viewportIterator).pageNumber;

    const bool currentPageChanged = (oldPageNumber != currentViewportPage);

    // Session observers receive shared content changes through Document, but
    // navigation notifications are delivered only by their own session.
    d->notifyDefaultViewportObservers(excludeObserver, smoothMove, oldPageNumber, currentPageChanged ? currentViewportPage : oldPageNumber);
}

void Document::setViewportPage(int page, DocumentObserver *excludeObserver, bool smoothMove)
{
    // clamp page in range [0 ... numPages-1]
    if (page < 0) {
        page = 0;
    } else if (page > (int)d->m_pagesVector.count()) {
        page = d->m_pagesVector.count() - 1;
    }

    // make a viewport from the page and broadcast it
    setViewport(DocumentViewport(page), excludeObserver, smoothMove);
}

void Document::setZoom(int factor, DocumentObserver *excludeObserver)
{
    // notify change to all other (different from id) observers
    for (DocumentObserver *o : std::as_const(d->m_observers)) {
        if (o != excludeObserver) {
            o->notifyZoom(factor);
        }
    }
}

void Document::setPrevViewport()
// restore viewport from the history
{
    if (d->m_viewportIterator != d->m_viewportHistory.begin()) {
        const int oldViewportPage = d->m_viewportIterator->pageNumber;

        // restore previous viewport and notify it to observers
        --d->m_viewportIterator;
        const int currentViewportPage = d->m_viewportIterator->pageNumber;
        d->notifyDefaultViewportObservers(nullptr, true, oldViewportPage, currentViewportPage);
    }
}

void Document::setNextViewport()
// restore next viewport from the history
{
    std::list<DocumentViewport>::const_iterator nextIterator = d->m_viewportIterator;
    ++nextIterator;
    if (nextIterator != d->m_viewportHistory.end()) {
        const int oldViewportPage = d->m_viewportIterator->pageNumber;

        // restore next viewport and notify it to observers
        ++d->m_viewportIterator;
        const int currentViewportPage = d->m_viewportIterator->pageNumber;
        d->notifyDefaultViewportObservers(nullptr, true, oldViewportPage, currentViewportPage);
    }
}

void Document::setNextDocumentViewport(const DocumentViewport &viewport)
{
    d->m_nextDocumentViewport = viewport;
    d->m_alignNextDocumentTarget = false;
}

void Document::setNextDocumentDestination(const QString &namedDestination)
{
    d->m_nextDocumentDestination = namedDestination;
    d->m_alignNextDocumentTarget = true;
}

void Document::searchText(int searchID, const QString &text, bool fromStart, Qt::CaseSensitivity caseSensitivity, SearchType type, bool moveViewport, const QColor &color)
{
    searchText(searchID, text, fromStart, caseSensitivity, type, moveViewport, color, nullptr);
}

void Document::searchText(int searchID, const QString &text, bool fromStart, Qt::CaseSensitivity caseSensitivity, SearchType type, bool moveViewport, const QColor &color, DocumentViewSession *viewSession)
{
    d->m_searchCancelled = false;

    // safety checks: don't perform searches on empty or unsearchable docs
    if (!d->m_generator || !d->m_generator->hasFeature(Generator::TextExtraction) || d->m_pagesVector.isEmpty()) {
        Q_EMIT searchFinished(searchID, NoMatchFound);
        return;
    }

    if (viewSession && viewSession->d->document != this) {
        Q_EMIT searchFinished(searchID, NoMatchFound);
        return;
    }

    // if searchID search not recorded, create new descriptor and init params
    auto searchIt = d->m_searches.find(searchID);
    if (searchIt == d->m_searches.end()) {
        RunningSearch *search = new RunningSearch();
        search->continueOnPage = -1;
        searchIt = d->m_searches.insert(searchID, search);
    }
    RunningSearch *s = *searchIt;

    // update search structure
    bool newText = text != s->cachedString;
    s->cachedString = text;
    s->cachedType = type;
    s->cachedCaseSensitivity = caseSensitivity;
    s->cachedViewportMove = moveViewport;
    s->cachedColor = color;
    s->isCurrentlySearching = true;
    s->cachedUsesViewSession = viewSession != nullptr;
    s->cachedViewSession = viewSession;
    s->cachedViewSessionLifetime = viewSession ? std::weak_ptr<void>(viewSession->d->lifetimeToken) : std::weak_ptr<void>();
    s->generation = ++d->m_nextSearchGeneration;
    s->documentGeneration = d->m_documentGeneration;

    // global data for search
    QSet<int> *pagesToNotify = new QSet<int>;

    // remove highlights from pages and queue them for notifying changes
    *pagesToNotify += s->highlightedPages;
    for (const int pageNumber : std::as_const(s->highlightedPages)) {
        d->m_pagesVector.at(pageNumber)->d->deleteHighlights(searchID);
    }
    s->highlightedPages.clear();

    // set hourglass cursor
    QApplication::setOverrideCursor(Qt::WaitCursor);

    // 1. ALLDOC - process all document marking pages
    if (type == AllDocument) {
        QHash<Page *, QList<RegularAreaRect *>> *pageMatches = new QHash<Page *, QList<RegularAreaRect *>>;

        // search and highlight 'text' (as a solid phrase) on all pages
        const quint64 generation = s->generation;
        const quint64 documentGeneration = s->documentGeneration;
        QTimer::singleShot(0, this, [this, pagesToNotify, pageMatches, searchID, generation, documentGeneration] { d->doContinueAllDocumentSearch(pagesToNotify, pageMatches, 0, searchID, generation, documentGeneration); });
    }
    // 2. NEXTMATCH - find next matching item (or start from top)
    // 3. PREVMATCH - find previous matching item (or start from bottom)
    else if (type == NextMatch || type == PreviousMatch) {
        // find out from where to start/resume search from
        const bool forward = type == NextMatch;
        const int viewportPage = viewSession ? viewSession->viewport().pageNumber : (*d->m_viewportIterator).pageNumber;
        const int fromStartSearchPage = forward ? 0 : d->m_pagesVector.count() - 1;
        int currentPageNumber = fromStart ? fromStartSearchPage : ((s->continueOnPage != -1) ? s->continueOnPage : viewportPage);
        const Page *lastPage = fromStart ? nullptr : d->m_pagesVector[currentPageNumber];
        int pagesDone = 0;

        // continue checking last TextPage first (if it is the current page)
        RegularAreaRect *match = nullptr;
        if (lastPage && lastPage->number() == s->continueOnPage) {
            if (newText) {
                match = lastPage->findText(searchID, text, forward ? FromTop : FromBottom, caseSensitivity);
            } else {
                match = lastPage->findText(searchID, text, forward ? NextResult : PreviousResult, caseSensitivity, &s->continueOnMatch);
            }
            if (!match) {
                if (forward) {
                    currentPageNumber++;
                } else {
                    currentPageNumber--;
                }
                pagesDone++;
            }
        }

        s->pagesDone = pagesDone;

        DoContinueDirectionMatchSearchStruct *searchStruct = new DoContinueDirectionMatchSearchStruct();
        searchStruct->pagesToNotify = pagesToNotify;
        searchStruct->match = match;
        searchStruct->currentPage = currentPageNumber;
        searchStruct->searchID = searchID;
        searchStruct->generation = s->generation;
        searchStruct->documentGeneration = s->documentGeneration;

        QTimer::singleShot(0, this, [this, searchStruct] { d->doContinueDirectionMatchSearch(searchStruct); });
    }
    // 4. GOOGLE* - process all document marking pages
    else if (type == GoogleAll || type == GoogleAny) {
        QHash<Page *, QList<QPair<RegularAreaRect *, QColor>>> *pageMatches = new QHash<Page *, QList<QPair<RegularAreaRect *, QColor>>>;
        const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);

        // search and highlight every word in 'text' on all pages
        const quint64 generation = s->generation;
        const quint64 documentGeneration = s->documentGeneration;
        QTimer::singleShot(
            0, this, [this, pagesToNotify, pageMatches, searchID, generation, documentGeneration, words] { d->doContinueGooglesDocumentSearch(pagesToNotify, pageMatches, 0, searchID, generation, documentGeneration, words); });
    }
}

void Document::continueSearch(int searchID)
{
    // check if searchID is present in runningSearches
    auto it = d->m_searches.constFind(searchID);
    if (it == d->m_searches.constEnd()) {
        Q_EMIT searchFinished(searchID, NoMatchFound);
        return;
    }

    // start search with cached parameters from last search by searchID
    RunningSearch *p = *it;
    if (!p->isCurrentlySearching) {
        if (p->cachedUsesViewSession && p->cachedViewSessionLifetime.expired()) {
            Q_EMIT searchFinished(searchID, SearchCancelled);
            return;
        }
        searchText(searchID, p->cachedString, false, p->cachedCaseSensitivity, p->cachedType, p->cachedViewportMove, p->cachedColor, p->cachedUsesViewSession ? p->cachedViewSession : nullptr);
    }
}

void Document::continueSearch(int searchID, SearchType type)
{
    // check if searchID is present in runningSearches
    auto it = d->m_searches.constFind(searchID);
    if (it == d->m_searches.constEnd()) {
        Q_EMIT searchFinished(searchID, NoMatchFound);
        return;
    }

    // start search with cached parameters from last search by searchID
    RunningSearch *p = *it;
    if (!p->isCurrentlySearching) {
        if (p->cachedUsesViewSession && p->cachedViewSessionLifetime.expired()) {
            Q_EMIT searchFinished(searchID, SearchCancelled);
            return;
        }
        searchText(searchID, p->cachedString, false, p->cachedCaseSensitivity, type, p->cachedViewportMove, p->cachedColor, p->cachedUsesViewSession ? p->cachedViewSession : nullptr);
    }
}

void Document::resetSearch(int searchID)
{
    // if we are closing down, don't bother doing anything
    if (!d->m_generator) {
        return;
    }

    // check if searchID is present in runningSearches
    auto searchIt = d->m_searches.find(searchID);
    if (searchIt == d->m_searches.end()) {
        return;
    }

    // Remove the descriptor before invoking any observer. A callback can call
    // resetSearch() again, reuse the same ID, or destroy this Document; none of
    // those paths may see or delete this generation a second time.
    RunningSearch *s = *searchIt;
    const QSet<int> highlightedPages = s->highlightedPages;
    d->m_searches.erase(searchIt);
    delete s;

    // Unhighlight every page before notifying so a callback starting a new
    // search cannot have its highlights removed by the old reset operation.
    for (const int pageNumber : highlightedPages) {
        d->m_pagesVector.at(pageNumber)->d->deleteHighlights(searchID);
    }

    const quint64 documentGeneration = d->m_documentGeneration;
    QPointer<Document> documentGuard(this);
    d->notifySearchPagesChanged(highlightedPages, -1, 0, documentGeneration);
    if (!documentGuard || documentGuard->d->m_documentGeneration != documentGeneration) {
        return;
    }

    // Send the setup signal too (to update views that filter on matches).
    documentGuard->d->notifySearchSetupChanged(-1, 0, documentGeneration);
}

bool Document::setPageHighlights(int id, int pageNumber, const QList<NormalizedRect> &rectangles, const QColor &color)
{
    if (pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    Page *page = d->m_pagesVector.at(pageNumber);
    for (const NormalizedRect &rectangle : rectangles) {
        if (rectangle.isNull()) {
            continue;
        }
        RegularAreaRect area;
        area.appendShape(rectangle);
        page->d->setHighlight(area, color, id);
    }

    const QList<DocumentObserver *> observers = d->m_observers.values();
    QPointer<Document> documentGuard(this);
    for (DocumentObserver *observer : observers) {
        if (!documentGuard) {
            return true;
        }
        if (documentGuard->d->m_observers.contains(observer)) {
            observer->notifyPageChanged(pageNumber, DocumentObserver::Highlights);
        }
    }
    return true;
}

void Document::clearPageHighlights(int id)
{
    QList<int> changedPages;
    for (Page *page : std::as_const(d->m_pagesVector)) {
        if (!page->hasHighlights(id)) {
            continue;
        }
        page->d->deleteHighlights(id);
        changedPages.append(page->number());
    }
    if (changedPages.isEmpty()) {
        return;
    }

    const QList<DocumentObserver *> observers = d->m_observers.values();
    QPointer<Document> documentGuard(this);
    for (const int pageNumber : std::as_const(changedPages)) {
        for (DocumentObserver *observer : observers) {
            if (!documentGuard) {
                return;
            }
            if (documentGuard->d->m_observers.contains(observer)) {
                observer->notifyPageChanged(pageNumber, DocumentObserver::Highlights);
            }
        }
    }
}

void Document::cancelSearch()
{
    d->m_searchCancelled = true;
}

void Document::undo()
{
    d->m_undoStack->undo();
}

void Document::redo()
{
    d->m_undoStack->redo();
}

void Document::pushUndoCommand(QUndoCommand *command)
{
    d->m_undoStack->push(command);
}

void Document::editFormText(int pageNumber, Okular::FormFieldText *form, const QString &newContents, int newCursorPos, int prevCursorPos, int prevAnchorPos)
{
    QUndoCommand *uc = new EditFormTextCommand(this->d, form, pageNumber, newContents, newCursorPos, form->text(), prevCursorPos, prevAnchorPos);
    d->m_undoStack->push(uc);
}

void Document::editFormText(int pageNumber, Okular::FormFieldText *form, const QString &newContents, int newCursorPos, int prevCursorPos, int prevAnchorPos, const QString &oldContents)
{
    QUndoCommand *uc = new EditFormTextCommand(this->d, form, pageNumber, newContents, newCursorPos, oldContents, prevCursorPos, prevAnchorPos);
    d->m_undoStack->push(uc);
}

void Document::editFormList(int pageNumber, FormFieldChoice *form, const QList<int> &newChoices)
{
    const QList<int> prevChoices = form->currentChoices();
    QUndoCommand *uc = new EditFormListCommand(this->d, form, pageNumber, newChoices, prevChoices);
    d->m_undoStack->push(uc);
}

void Document::editFormCombo(int pageNumber, FormFieldChoice *form, const QString &newText, int newCursorPos, int prevCursorPos, int prevAnchorPos)
{
    QString prevText;
    if (form->currentChoices().isEmpty()) {
        prevText = form->editChoice();
    } else {
        prevText = form->choices().at(form->currentChoices().constFirst());
    }

    QUndoCommand *uc = new EditFormComboCommand(this->d, form, pageNumber, newText, newCursorPos, prevText, prevCursorPos, prevAnchorPos);
    d->m_undoStack->push(uc);
}

void Document::editFormButtons(int pageNumber, const QList<FormFieldButton *> &formButtons, const QList<bool> &newButtonStates)
{
    QUndoCommand *uc = new EditFormButtonsCommand(this->d, pageNumber, formButtons, newButtonStates);
    d->m_undoStack->push(uc);
}

void Document::reloadDocument() const
{
    const int numOfPages = pages();
    for (int i = currentPage(); i >= 0; i--) {
        d->refreshPixmaps(i);
    }
    for (int i = currentPage() + 1; i < numOfPages; i++) {
        d->refreshPixmaps(i);
    }
}

BookmarkManager *Document::bookmarkManager() const
{
    return d->m_bookmarkManager;
}

QList<int> Document::bookmarkedPageList() const
{
    QList<int> list;
    uint docPages = pages();

    // pages are 0-indexed internally, but 1-indexed externally
    for (uint i = 0; i < docPages; i++) {
        if (bookmarkManager()->isBookmarked(i)) {
            list << i + 1;
        }
    }
    return list;
}

QString Document::bookmarkedPageRange() const
{
    // Code formerly in Part::slotPrint()
    // range detecting
    QString range;
    uint docPages = pages();
    int startId = -1;
    int endId = -1;

    for (uint i = 0; i < docPages; ++i) {
        if (bookmarkManager()->isBookmarked(i)) {
            if (startId < 0) {
                startId = i;
            }
            if (endId < 0) {
                endId = startId;
            } else {
                ++endId;
            }
        } else if (startId >= 0 && endId >= 0) {
            if (!range.isEmpty()) {
                range += QLatin1Char(',');
            }

            if (endId - startId > 0) {
                range += QStringLiteral("%1-%2").arg(startId + 1).arg(endId + 1);
            } else {
                range += QString::number(startId + 1);
            }
            startId = -1;
            endId = -1;
        }
    }
    if (startId >= 0 && endId >= 0) {
        if (!range.isEmpty()) {
            range += QLatin1Char(',');
        }

        if (endId - startId > 0) {
            range += QStringLiteral("%1-%2").arg(startId + 1).arg(endId + 1);
        } else {
            range += QString::number(startId + 1);
        }
    }
    return range;
}

struct ExecuteNextActionsHelper : public QObject, private DocumentObserver {
    Q_OBJECT
public:
    explicit ExecuteNextActionsHelper(Document *doc)
        : m_doc(doc)
    {
        doc->addObserver(this);
        connect(doc, &Document::aboutToClose, this, [this] { b = false; });
    }

    ~ExecuteNextActionsHelper() override
    {
        if (m_doc) {
            m_doc->removeObserver(this);
        }
    }

    void notifySetup(const QList<Okular::Page *> & /*pages*/, int setupFlags) override
    {
        if (setupFlags == DocumentChanged || setupFlags == UrlChanged) {
            b = false;
        }
    }

    bool shouldExecuteNextAction() const
    {
        return b;
    }

private:
    QPointer<Document> m_doc;
    bool b = true;
};

void Document::processAction(const Action *action)
{
    processAction(action, nullptr);
}

void Document::processAction(const Action *action, DocumentViewSession *viewSession)
{
    if (!action) {
        return;
    }

    Q_ASSERT(!viewSession || viewSession->d->document == this);
    const std::weak_ptr<void> viewSessionLifetime = viewSession ? viewSession->d->lifetimeToken : std::weak_ptr<void>();
    QPointer<Document> documentGuard(this);

    // The action is commonly owned by a Page and can disappear when a
    // synchronous callback closes or reloads the document. Snapshot its chain
    // before executing anything so we never dereference the initiating action
    // after such a callback.
    const Action::ActionType actionType = action->actionType();
    const QList<Action *> nextActions = action->nextActions();

    // Don't execute next actions if the action itself caused the closing of the document
    const ExecuteNextActionsHelper executeNextActionsHelper(this);

    switch (actionType) {
    case Action::Goto: {
        const GotoAction *go = static_cast<const GotoAction *>(action);

        if (viewSession && !go->isExternal()) {
            DocumentViewport target = gotoTarget(go);
            if (target.rePos.enabled) {
                target.rePos.pos = DocumentViewport::TopInset;
            }
            if (target.isValid() && target.pageNumber >= 0 && target.pageNumber < int(d->m_pagesVector.count())) {
                viewSession->setViewport(target, nullptr, true);
            }
            break;
        }

        d->m_nextDocumentViewport = gotoTarget(go);
        d->m_nextDocumentDestination = go->destinationName();
        d->m_alignNextDocumentTarget = true;

        // Explanation of why d->m_nextDocumentViewport is needed:
        // all openRelativeFile does is launch a signal telling we
        // want to open another URL, the problem is that when the file is
        // non local, the loading is done asynchronously so you can't
        // do a setViewport after the if as it was because you are doing the setViewport
        // on the old file and when the new arrives there is no setViewport for it and
        // it does not show anything

        // first open filename if link is pointing outside this document
        const QString filename = go->fileName();
        // A destination in another file: say so when the file it names is not there, instead of
        // leaving the reader with a link that appears to do nothing.
        if (go->isExternal()) {
            const QUrl targetUrl = d->giveAbsoluteUrl(filename);
            if (targetUrl.isEmpty() || (targetUrl.isLocalFile() && !QFileInfo::exists(targetUrl.toLocalFile()))) {
                Q_EMIT error(i18n("Could not open \"%1\": the file was not found.", filename), 5000);
                break;
            }
        }

        if (go->isExternal() && !d->openRelativeFile(filename)) {
            if (!documentGuard) {
                return;
            }
            qCWarning(OkularCoreDebug).nospace() << "Action: Error opening '" << filename << "'.";
            break;
        } else {
            if (!documentGuard) {
                return;
            }
            const DocumentViewport nextViewport = d->nextDocumentViewport();
            // skip local links that point to nowhere (broken ones)
            if (!nextViewport.isValid()) {
                break;
            }

            setViewport(nextViewport, nullptr, true);
            if (!documentGuard) {
                return;
            }
            d->m_nextDocumentViewport = DocumentViewport();
            d->m_nextDocumentDestination = QString();
            d->m_alignNextDocumentTarget = false;
        }

    } break;

    case Action::Execute: {
        const ExecuteAction *exe = static_cast<const ExecuteAction *>(action);
        const QString fileName = exe->fileName();
        if (fileName.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)) {
            d->openRelativeFile(fileName);
            break;
        }

        // Albert: the only pdf i have that has that kind of link don't define
        // an application and use the fileName as the file to open
        QUrl url = d->giveAbsoluteUrl(fileName);
        QMimeDatabase db;
        QMimeType mime = db.mimeTypeForUrl(url);
        // Check executables
        if (KIO::OpenUrlJob::isExecutableFile(url, mime.name())) {
            // Don't have any pdf that uses this code path, just a guess on how it should work
            if (!exe->parameters().isEmpty()) {
                url = d->giveAbsoluteUrl(exe->parameters());
                mime = db.mimeTypeForUrl(url);

                if (KIO::OpenUrlJob::isExecutableFile(url, mime.name())) {
                    // this case is a link pointing to an executable with a parameter
                    // that also is an executable, possibly a hand-crafted pdf
                    Q_EMIT error(i18n("The document is trying to execute an external application and, for your safety, Okular does not allow that."), -1);
                    break;
                }
            } else {
                // this case is a link pointing to an executable with no parameters
                // core developers find unacceptable executing it even after asking the user
                Q_EMIT error(i18n("The document is trying to execute an external application and, for your safety, Okular does not allow that."), -1);
                break;
            }
        }

        KIO::OpenUrlJob *job = new KIO::OpenUrlJob(url, mime.name());
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, d->m_widget));
        job->start();
        connect(job, &KIO::OpenUrlJob::result, this, [this, mime](KJob *job) {
            if (job->error()) {
                Q_EMIT error(i18n("No application found for opening file of mimetype %1.", mime.name()), -1);
            }
        });
    } break;

    case Action::DocAction: {
        const DocumentAction *docaction = static_cast<const DocumentAction *>(action);
        switch (docaction->documentActionType()) {
        case DocumentAction::PageFirst:
            if (viewSession) {
                viewSession->setViewportPage(0);
            } else {
                setViewportPage(0);
            }
            break;
        case DocumentAction::PagePrev:
            if (viewSession) {
                if (viewSession->viewport().pageNumber > 0) {
                    viewSession->setViewportPage(viewSession->viewport().pageNumber - 1);
                }
            } else if ((*d->m_viewportIterator).pageNumber > 0) {
                setViewportPage((*d->m_viewportIterator).pageNumber - 1);
            }
            break;
        case DocumentAction::PageNext:
            if (viewSession) {
                if (viewSession->viewport().pageNumber < int(d->m_pagesVector.count()) - 1) {
                    viewSession->setViewportPage(viewSession->viewport().pageNumber + 1);
                }
            } else if ((*d->m_viewportIterator).pageNumber < (int)d->m_pagesVector.count() - 1) {
                setViewportPage((*d->m_viewportIterator).pageNumber + 1);
            }
            break;
        case DocumentAction::PageLast:
            if (viewSession) {
                viewSession->setViewportPage(d->m_pagesVector.count() - 1);
            } else {
                setViewportPage(d->m_pagesVector.count() - 1);
            }
            break;
        case DocumentAction::HistoryBack:
            if (viewSession) {
                viewSession->setPrevViewport();
            } else {
                setPrevViewport();
            }
            break;
        case DocumentAction::HistoryForward:
            if (viewSession) {
                viewSession->setNextViewport();
            } else {
                setNextViewport();
            }
            break;
        case DocumentAction::Quit:
            Q_EMIT quit();
            break;
        case DocumentAction::Presentation:
            Q_EMIT linkPresentation();
            break;
        case DocumentAction::EndPresentation:
            Q_EMIT linkEndPresentation();
            break;
        case DocumentAction::Find:
            Q_EMIT linkFind();
            break;
        case DocumentAction::GoToPage:
            Q_EMIT linkGoToPage();
            break;
        case DocumentAction::Close:
            Q_EMIT close();
            break;
        case DocumentAction::Print:
            Q_EMIT requestPrint();
            break;
        case DocumentAction::SaveAs:
            Q_EMIT requestSaveAs();
            break;
        }
    } break;

    case Action::Browse: {
        const BrowseAction *browse = static_cast<const BrowseAction *>(action);
        // if the url is a mailto one, invoke mailer
        if (browse->url().scheme() == QLatin1String("mailto")) {
            QDesktopServices::openUrl(browse->url());
        } else if (auto ref = extractLilyPondSourceReference(browse->url())) {
            processSourceReference(*ref);
        } else {
            const QUrl url = browse->url();

            // fix for #100366, documents with relative links that are the form of http:foo.pdf
            if ((url.scheme() == QLatin1String("http")) && url.host().isEmpty() && url.fileName().endsWith(QLatin1String("pdf"))) {
                d->openRelativeFile(url.fileName());
                break;
            }

            // handle documents with relative path
            QUrl realUrl;
            if (d->m_url.isValid()) {
                realUrl = KIO::upUrl(d->m_url).resolved(url);
            } else if (!url.isRelative()) {
                realUrl = url;
            }
            if (realUrl.isValid()) {
                auto *job = new KIO::OpenUrlJob(realUrl);
                job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, d->m_widget.data()));
                job->start();
            }
        }
    } break;

    case Action::Sound: {
        const SoundAction *linksound = static_cast<const SoundAction *>(action);
        AudioPlayer::instance()->playSound(linksound->sound(), linksound);
    } break;

    case Action::Script: {
        const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);
        if (!d->m_scripter) {
            d->m_scripter = new Scripter(d);
        }
        d->m_scripter->execute(nullptr, linkscript->scriptType(), linkscript->script());
    } break;

    case Action::Movie:
        Q_EMIT processMovieAction(static_cast<const MovieAction *>(action));
        break;
    case Action::Rendition: {
        const RenditionAction *linkrendition = static_cast<const RenditionAction *>(action);
        const QString script = linkrendition->script();
        const ScriptType scriptType = linkrendition->scriptType();
        if (!script.isEmpty()) {
            if (!d->m_scripter) {
                d->m_scripter = new Scripter(d);
            }
            d->m_scripter->execute(nullptr, scriptType, script);
            if (!documentGuard || !executeNextActionsHelper.shouldExecuteNextAction()) {
                return;
            }
        }

        Q_EMIT processRenditionAction(static_cast<const RenditionAction *>(action));
    } break;
    case Action::BackendOpaque: {
        const BackendOpaqueAction *backendOpaqueAction = static_cast<const BackendOpaqueAction *>(action);
        Okular::BackendOpaqueAction::OpaqueActionResult res = d->m_generator->opaqueAction(backendOpaqueAction);
        if (!documentGuard || !executeNextActionsHelper.shouldExecuteNextAction()) {
            return;
        }
        if (res & Okular::BackendOpaqueAction::RefreshForms) {
            for (const Page *p : std::as_const(d->m_pagesVector)) {
                const QList<Okular::FormField *> forms = p->formFields();
                for (FormField *form : forms) {
                    Q_EMIT refreshFormWidget(form);
                    if (!documentGuard || !executeNextActionsHelper.shouldExecuteNextAction()) {
                        return;
                    }
                }
                d->refreshPixmaps(p->number());
                if (!documentGuard || !executeNextActionsHelper.shouldExecuteNextAction()) {
                    return;
                }
            }
        }
    } break;
    }

    // A session observer may destroy its session while handling the viewport
    // notification generated by this action. Do not pass that stale pointer
    // into a chained action.
    if (documentGuard && executeNextActionsHelper.shouldExecuteNextAction() && (!viewSession || !viewSessionLifetime.expired())) {
        for (const Action *a : nextActions) {
            if (!documentGuard || !executeNextActionsHelper.shouldExecuteNextAction() || (viewSession && viewSessionLifetime.expired())) {
                break;
            }
            documentGuard->processAction(a, viewSession);
        }
    }
}

void Document::processFormatAction(const Action *action, Okular::FormFieldText *fft)
{
    processFormatAction(action, static_cast<FormField *>(fft));
}

void Document::processFormatAction(const Action *action, Okular::FormField *ff)
{
    if (action->actionType() != Action::Script) {
        qCDebug(OkularCoreDebug) << "Unsupported action type" << action->actionType() << "for formatting.";
        return;
    }

    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(ff);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    const QString unformattedText = ff->value().toString();

    std::shared_ptr<Event> event = Event::createFormatEvent(ff, d->m_pagesVector[foundPage]);

    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);

    const QString formattedText = event->value().toString();
    ff->commitFormattedValue(formattedText);
    if (formattedText != unformattedText) {
        // We set the formattedText, because when we call refreshFormWidget
        // It will set the QLineEdit to this formattedText
        ff->setValue(QVariant(formattedText));
        ff->setAppearanceValue(QVariant(formattedText));
        Q_EMIT refreshFormWidget(ff);
        d->refreshPixmaps(foundPage);
        // Then we make the form have the unformatted text, to use
        // in calculations and other things
        ff->setValue(QVariant(unformattedText));
    } else if (ff->additionalAction(FormField::CalculateField)) {
        // When the field was calculated we need to refresh even
        // if the format script changed nothing. e.g. on error.
        // This is because the recalculateForms function delegated
        // the responsibility for the refresh to us.
        Q_EMIT refreshFormWidget(ff);
        d->refreshPixmaps(foundPage);
    }
}

QString DocumentPrivate::evaluateKeystrokeEventChange(const QString &oldVal, const QString &newVal, int selStart, int selEnd)
{
    /*
        The change needs to be evaluated here in accordance with code points.
        selStart and selEnd parameters passed to this method should be been adjusted accordingly.

        Since QString methods work in terms of code units, we convert the strings to UTF-32.
    */
    const std::u32string oldUcs4 = oldVal.toStdU32String();
    const std::u32string newUcs4 = newVal.toStdU32String();
    if (selStart < 0 || selEnd < 0 || (selEnd - selStart) + (static_cast<int>(newUcs4.size()) - static_cast<int>(oldUcs4.size())) < 0) {
        // Prevent Okular from crashing if incorrect parameters are passed or some bug causes incorrect calculation
        return {};
    }
    const size_t changeLength = (selEnd - selStart) + (newUcs4.size() - oldUcs4.size());
    if (selStart + changeLength > newUcs4.size()) {
        return {};
    }
    auto subview = std::u32string_view {newUcs4}.substr(selStart, changeLength);
    if (subview.empty()) {
        // If subview is empty (in scenarios when selStart is at end and changeLength is non-zero) fromUcs4 returns \u0000.
        // This should not happen, but just a guard.
        return {};
    }
    Q_ASSERT(subview.length() == changeLength);
    return QString::fromUcs4(subview.data(), subview.length());
}

void Document::processKeystrokeAction(const Action *action, Okular::FormField *ff, const QVariant &newValue, int prevCursorPos, int prevAnchorPos)
{
    if (action->actionType() != Action::Script) {
        qCDebug(OkularCoreDebug) << "Unsupported action type" << action->actionType() << "for keystroke.";
        return;
    }
    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(ff);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    std::shared_ptr<Event> event = Event::createKeystrokeEvent(ff, d->m_pagesVector[foundPage]);

    /* Set the selStart and selEnd event properties

       QString using UTF-16 counts a code point as made up of 1 or 2 16-bit code units.

       When encoded using 2 code units, the units are referred to as surrogate pairs.
       selectionStart() and selectionEnd() methods evaluate prevCursorPos and prevAnchorPos based on code units during selection.

       While this unit-based evaluation is suitable for detecting changes, for providing consistency with Adobe Reader for values of selStart and selEnd,
       it would be best to evaluate in terms of code points rather than the code units.

       To correct the values of selStart and selEnd accordingly, we iterate over the code units. If a surrogate pair is encountered, then selStart and
       selEnd are accordingly decremented.
    */
    int selStart = std::min(prevCursorPos, prevAnchorPos);
    int selEnd = std::max(prevCursorPos, prevAnchorPos);
    int codeUnit;
    int initialSelStart = selStart;
    int initialSelEnd = selEnd;
    QString inputString = ff->value().toString();
    for (codeUnit = 0; codeUnit < initialSelStart && codeUnit < inputString.size(); codeUnit++) {
        if (inputString.at(codeUnit).isHighSurrogate()) {
            // skip the low surrogate and decrement selStart and selEnd
            codeUnit++;
            selStart--;
            selEnd--;
        }
    }
    for (; codeUnit < initialSelEnd && codeUnit < inputString.size(); codeUnit++) {
        if (inputString.at(codeUnit).isHighSurrogate()) {
            // skip the low surrogate and decrement selEnd
            codeUnit++;
            selEnd--;
        }
    }
    std::u32string oldUcs4 = inputString.toStdU32String();
    std::u32string newUcs4 = newValue.toString().toStdU32String();
    // It is necessary to count size in terms of code points rather than code units for deletion.
    if (oldUcs4.size() - newUcs4.size() == 1 && selStart == selEnd) {
        // consider a one character removal as selection of that character and then its removal.
        selStart--;
    }
    event->setSelStart(selStart);
    event->setSelEnd(selEnd);
    // Use the corrected selStart and selEnd for evaluating the change.
    event->setChange(DocumentPrivate::evaluateKeystrokeEventChange(inputString, newValue.toString(), selStart, selEnd));
    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);

    if (event->returnCode()) {
        ff->setValue(newValue);
    } else {
        Q_EMIT refreshFormWidget(ff);
    }
}

void Document::processKeystrokeAction(const Action *action, Okular::FormFieldText *fft, const QVariant &newValue)
{
    // use -1 as default
    processKeystrokeAction(action, fft, newValue, -1, -1);
}

void Document::processKeystrokeCommitAction(const Action *action, Okular::FormFieldText *fft)
{
    bool returnCode = false;
    processKeystrokeCommitAction(action, fft, returnCode);
}

void Document::processKeystrokeCommitAction(const Action *action, Okular::FormField *ff, bool &returnCode)
{
    if (action->actionType() != Action::Script) {
        qCDebug(OkularCoreDebug) << "Unsupported action type" << action->actionType() << "for keystroke.";
        return;
    }
    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(ff);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    std::shared_ptr<Event> event = Event::createKeystrokeEvent(ff, d->m_pagesVector[foundPage]);
    event->setWillCommit(true);

    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);

    if (!event->returnCode()) {
        ff->setValue(QVariant(ff->committedFormattedValue()));
        Q_EMIT refreshFormWidget(ff);
        ff->setValue(QVariant(ff->committedValue()));
    } else {
        ff->setValue(QVariant(event->value().toString()));
        Q_EMIT refreshFormWidget(ff);
    }
    returnCode = event->returnCode();
}

void Document::processFocusAction(const Action *action, Okular::FormField *field)
{
    if (!action || action->actionType() != Action::Script) {
        return;
    }

    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(field);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    std::shared_ptr<Event> event = Event::createFormFocusEvent(field, d->m_pagesVector[foundPage]);

    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);
}

void Document::processValidateAction(const Action *action, Okular::FormFieldText *fft, bool &returnCode)
{
    processValidateAction(action, static_cast<FormField *>(fft), returnCode);
}

void Document::processValidateAction(const Action *action, Okular::FormField *ff, bool &returnCode)
{
    if (!action || action->actionType() != Action::Script) {
        return;
    }

    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(ff);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    std::shared_ptr<Event> event = Event::createFormValidateEvent(ff, d->m_pagesVector[foundPage]);

    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);
    if (!event->returnCode()) {
        ff->setValue(QVariant(ff->committedFormattedValue()));
        Q_EMIT refreshFormWidget(ff);
        ff->setValue(QVariant(ff->committedValue()));
    } else {
        ff->setValue(QVariant(event->value().toString()));
        Q_EMIT refreshFormWidget(ff);
    }
    returnCode = event->returnCode();
}

void Document::processKVCFActions(Okular::FormField *ff)
{
    if (ff->value().toString() == ff->committedValue()) {
        ff->setValue(QVariant(ff->committedFormattedValue()));
        Q_EMIT refreshFormWidget(ff);
        ff->setValue(QVariant(ff->committedValue()));
        return;
    }

    bool returnCode = true;
    if (ff->additionalAction(Okular::FormField::FieldModified) && !ff->isReadOnly()) {
        processKeystrokeCommitAction(ff->additionalAction(Okular::FormField::FieldModified), ff, returnCode);
    }

    if (const Okular::Action *action = ff->additionalAction(Okular::FormField::ValidateField)) {
        if (returnCode) {
            processValidateAction(action, ff, returnCode);
        }
    }

    if (!returnCode) {
        return;
    } else {
        ff->commitValue(ff->value().toString());
    }

    recalculateForms();

    if (const Okular::Action *action = ff->additionalAction(Okular::FormField::FormatField)) {
        processFormatAction(action, ff);
    } else {
        ff->commitFormattedValue(ff->value().toString());
    }
}

QList<Document::DocumentAdditionalActionType> Document::documentAdditionalActionTypes() const
{
    QList<DocumentAdditionalActionType> types;
    if (!Scripter::canExecuteScripts()) {
        return types;
    }
    if (d->m_generator->additionalDocumentAction(Document::CloseDocument)) {
        types << Document::CloseDocument;
    }
    if (d->m_generator->additionalDocumentAction(Document::PrintDocumentStart)) {
        types << Document::PrintDocumentStart;
    }
    if (d->m_generator->additionalDocumentAction(Document::PrintDocumentFinish)) {
        types << Document::PrintDocumentFinish;
    }
    if (d->m_generator->additionalDocumentAction(Document::SaveDocumentStart)) {
        types << Document::SaveDocumentStart;
    }
    if (d->m_generator->additionalDocumentAction(Document::SaveDocumentFinish)) {
        types << Document::SaveDocumentFinish;
    }
    return types;
}

void Document::processDocumentAction(const Action *action, DocumentAdditionalActionType type)
{
    if (!action || action->actionType() != Action::Script) {
        return;
    }

    Event::EventType eventType = Okular::Event::UnknownEvent;

    switch (type) {
    case Document::CloseDocument:
        eventType = Okular::Event::DocWillClose;
        break;
    case Document::SaveDocumentStart:
        eventType = Okular::Event::DocWillSave;
        break;
    case Document::SaveDocumentFinish:
        eventType = Okular::Event::DocDidSave;
        break;
    case Document::PrintDocumentStart:
        eventType = Okular::Event::DocWillPrint;
        break;
    case Document::PrintDocumentFinish:
        eventType = Okular::Event::DocDidPrint;
        break;
    }

    std::shared_ptr<Event> event = Event::createDocEvent(eventType);

    const ScriptAction *linkScript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkScript);
}

void Document::processFormMouseScriptAction(const Action *action, Okular::FormField *ff, MouseEventType fieldMouseEventType)
{
    if (!action || action->actionType() != Action::Script) {
        return;
    }

    Okular::Event::EventType eventType = Okular::Event::UnknownEvent;

    switch (fieldMouseEventType) {
    case Document::FieldMouseDown:
        eventType = Okular::Event::FieldMouseDown;
        break;
    case Document::FieldMouseEnter:
        eventType = Okular::Event::FieldMouseEnter;
        break;
    case Document::FieldMouseExit:
        eventType = Okular::Event::FieldMouseExit;
        break;
    case Document::FieldMouseUp:
        eventType = Okular::Event::FieldMouseUp;
        break;
    }

    // Lookup the page of the FormFieldText
    int foundPage = d->findFieldPageNumber(ff);

    if (foundPage == -1) {
        qCDebug(OkularCoreDebug) << "Could not find page for formfield!";
        return;
    }

    std::shared_ptr<Event> event = Event::createFieldMouseEvent(ff, d->m_pagesVector[foundPage], eventType);

    const ScriptAction *linkscript = static_cast<const ScriptAction *>(action);

    d->executeScriptEvent(event, *linkscript);
}

void Document::processFormMouseUpScripAction(const Action *action, Okular::FormField *ff)
{
    processFormMouseScriptAction(action, ff, FieldMouseUp);
}

void Document::processSourceReference(const SourceReference *ref)
{
    if (ref) {
        processSourceReference(*ref);
    }
}

void Document::processSourceReference(const SourceReference &ref)
{
    const QUrl url = d->giveAbsoluteUrl(ref.fileName());
    const int row = ref.row();
    const int column = ref.column();
    if (!url.isLocalFile()) {
        qCDebug(OkularCoreDebug) << url.url() << "is not a local file.";
        return;
    }

    const QString absFileName = url.toLocalFile();
    if (!QFile::exists(absFileName)) {
        qCDebug(OkularCoreDebug) << "No such file:" << absFileName;
        return;
    }

    bool handled = false;
    QPointer<Document> documentGuard(this);
    Q_EMIT sourceReferenceActivated(absFileName, row, column, &handled);
    if (!documentGuard || handled) {
        return;
    }

    static const QHash<int, QString> editors = buildEditorsMap();

    // prefer the editor from the command line
    QString p = documentGuard->d->editorCommandOverride;
    if (p.isEmpty()) {
        p = editors.value(SettingsCore::externalEditor());
    }
    if (p.isEmpty()) {
        p = SettingsCore::externalEditorCommand();
    }
    // custom editor not yet configured
    if (p.isEmpty()) {
        return;
    }

    // manually append the %f placeholder if not specified
    if (!p.contains(QLatin1String("%f"))) {
        p.append(QLatin1String(" %f"));
    }

    // replacing the placeholders
    QHash<QChar, QString> map;
    map.insert(QLatin1Char('f'), absFileName);
    map.insert(QLatin1Char('c'), QString::number(column));
    map.insert(QLatin1Char('l'), QString::number(row));
    const QString cmd = KMacroExpander::expandMacrosShellQuote(p, map);
    if (cmd.isEmpty()) {
        return;
    }
    QStringList args = KShell::splitArgs(cmd);
    if (args.isEmpty()) {
        return;
    }

    const QString prog = args.takeFirst();
    // Make sure prog is in PATH and not just in the CWD
    const QString progFullPath = QStandardPaths::findExecutable(prog);
    if (progFullPath.isEmpty()) {
        return;
    }

    KProcess::startDetached(progFullPath, args);
}

const SourceReference *Document::dynamicSourceReference(int pageNr, double absX, double absY)
{
    if (!d->m_synctex_scanner) {
        return nullptr;
    }

    const QSizeF dpi = d->m_generator->dpi();

    if (synctex_edit_query(d->m_synctex_scanner, pageNr + 1, absX * 72. / dpi.width(), absY * 72. / dpi.height()) > 0) {
        synctex_node_p node;
        // TODO what should we do if there is really more than one node?
        while ((node = synctex_scanner_next_result(d->m_synctex_scanner))) {
            int line = synctex_node_line(node);
            int col = synctex_node_column(node);
            // column extraction does not seem to be implemented in synctex so far. set the SourceReference default value.
            if (col == -1) {
                col = 0;
            }
            const char *name = synctex_scanner_get_name(d->m_synctex_scanner, synctex_node_tag(node));

            return new Okular::SourceReference(QFile::decodeName(name), line, col);
        }
    }
    return nullptr;
}

Document::PrintingType Document::printingSupport() const
{
    if (d->m_generator) {
        if (d->m_generator->hasFeature(Generator::PrintNative)) {
            return NativePrinting;
        }

#ifndef Q_OS_WIN
        if (d->m_generator->hasFeature(Generator::PrintPostscript)) {
            return PostscriptPrinting;
        }
#endif
    }

    return NoPrinting;
}

bool Document::supportsPrintToFile() const
{
    return d->m_generator ? d->m_generator->hasFeature(Generator::PrintToFile) : false;
}

PrintPreviewRenderer Document::createPrintPreviewRenderer(QString *error)
{
    if (!isAllowed(AllowPrint)) {
        if (error) *error = QStringLiteral("Printing this document is not allowed.");
        return {};
    }
    auto *preview = dynamic_cast<PrintPreviewInterface *>(d->m_generator);
    return preview ? preview->createPrintPreviewRenderer(error) : PrintPreviewRenderer();
}

Document::PrintError Document::print(QPrinter &printer)
{
    if (const Okular::Action *action = d->m_generator->additionalDocumentAction(PrintDocumentStart)) {
        processDocumentAction(action, PrintDocumentStart);
    }
    const Document::PrintError printError = d->m_generator ? d->m_generator->print(printer) : Document::UnknownPrintError;
    if (printError == Document::NoPrintError) {
        if (const Okular::Action *action = d->m_generator->additionalDocumentAction(PrintDocumentFinish)) {
            processDocumentAction(action, PrintDocumentFinish);
        }
    }
    return printError;
}

QString Document::printErrorString(PrintError error)
{
    switch (error) {
    case TemporaryFileOpenPrintError:
        return i18n("Could not open a temporary file");
    case FileConversionPrintError:
        return i18n("Print conversion failed");
    case PrintingProcessCrashPrintError:
        return i18n("Printing process crashed");
    case PrintingProcessStartPrintError:
        return i18n("Printing process could not start");
    case PrintToFilePrintError:
        return i18n("Printing to file failed");
    case InvalidPrinterStatePrintError:
        return i18n("Printer was in invalid state");
    case UnableToFindFilePrintError:
        return i18n("Unable to find file to print");
    case NoFileToPrintError:
        return i18n("There was no file to print");
    case NoBinaryToPrintError:
        return i18n("Could not find a suitable binary for printing. Make sure CUPS lpr binary is available");
    case InvalidPageSizePrintError:
        return i18n("The page print size is invalid");
    case NoPrintError:
        return QString();
    case UnknownPrintError:
        return QString();
    }

    return QString();
}

QWidget *Document::printConfigurationWidget() const
{
    if (d->m_generator) {
        PrintInterface *iface = qobject_cast<Okular::PrintInterface *>(d->m_generator);
        return iface ? iface->printConfigurationWidget() : nullptr;
    } else {
        return nullptr;
    }
}

void Document::fillConfigDialog(KConfigDialog *dialog)
{
    if (!dialog) {
        return;
    }

    // ensure that we have all the generators with settings loaded
    QList<KPluginMetaData> offers = DocumentPrivate::availableGenerators();
    d->loadServiceList(offers);

    // We want the generators to be sorted by name so let's fill in a QMap
    // this sorts by internal id which is not awesome, but at least the sorting
    // is stable between runs that before it wasn't
    QMap<QString, GeneratorInfo> sortedGenerators;
    for (const auto &[key, value] : d->m_loadedGenerators.asKeyValueRange()) {
        sortedGenerators.insert(key, value);
    }

    bool pagesAdded = false;
    for (const auto &[key, value] : sortedGenerators.asKeyValueRange()) {
        Okular::ConfigInterface *iface = d->generatorConfig(value);
        if (iface) {
            iface->addPages(dialog);
            pagesAdded = true;
        }
    }
    if (pagesAdded) {
        connect(dialog, &KConfigDialog::settingsChanged, this, [this] { d->slotGeneratorConfigChanged(); });
    }
}

KPluginMetaData Document::generatorInfo() const
{
    if (!d->m_generator) {
        return KPluginMetaData();
    }

    auto genIt = d->m_loadedGenerators.constFind(d->m_generatorName);
    Q_ASSERT(genIt != d->m_loadedGenerators.constEnd());
    return genIt.value().metadata;
}

QString Document::generatorBackend() const
{
    return d->m_generator ? d->m_generator->property("mengsheePdfEngine").toString() : QString();
}

int Document::configurableGenerators() const
{
    int configurableGenerators = 0;
    for (auto generator : std::as_const(d->m_loadedGenerators)) {
        if (d->generatorConfig(generator)) {
            configurableGenerators++;
        }
    }
    return configurableGenerators;
}

QStringList Document::supportedMimeTypes() const
{
    // TODO: make it a static member of DocumentPrivate?
    QStringList result = d->m_supportedMimeTypes;
    if (result.isEmpty()) {
        const QList<KPluginMetaData> available = DocumentPrivate::availableGenerators();
        for (const KPluginMetaData &md : available) {
            result << md.mimeTypes();
        }

        // Remove duplicate mimetypes represented by different names
        QMimeDatabase mimeDatabase;
        QSet<QMimeType> uniqueMimetypes;
        for (const QString &mimeName : std::as_const(result)) {
            uniqueMimetypes.insert(mimeDatabase.mimeTypeForName(mimeName));
        }
        result.clear();
        for (const QMimeType &mimeType : uniqueMimetypes) {
            result.append(mimeType.name());
        }

        // Add the Okular archive mimetype
        result << QStringLiteral("application/vnd.kde.okular-archive");

        // Sorting by mimetype name doesn't make a ton of sense,
        // but ensures that the list is ordered the same way every time
        std::sort(result.begin(), result.end());

        d->m_supportedMimeTypes = result;
    }
    return result;
}

bool Document::canSwapBackingFile() const
{
    if (!d->m_generator) {
        return false;
    }

    return d->m_generator->hasFeature(Generator::SwapBackingFile);
}

bool Document::swapBackingFile(const QString &newFileName, const QUrl &url, bool forcePageTopologyChanged)
{
    if (!d->m_generator) {
        return false;
    }

    if (!d->m_generator->hasFeature(Generator::SwapBackingFile)) {
        return false;
    }

    const auto clearUnsafeUndoHistoryLater = [this] {
        QMetaObject::invokeMethod(
            this,
            [this] {
                qCritical() << "Document::swapBackingFile: clearing unsafe undo history";
                d->m_undoStack->clear();
            },
            Qt::QueuedConnection);
    };

    // Save metadata about the file we're about to close
    d->saveDocumentInfo();

    d->clearAndWaitForRequests();

    qCDebug(OkularCoreDebug) << "Swapping backing file to" << newFileName;
    QList<Page *> newPagesVector;
    QList<ObjectRect *> rectsToDelete;
    QList<Annotation *> annotationsToDelete;
    QSet<PagePrivate *> pagePrivatesToDelete;
    int oldAnnotationCount = 0;
    int oldObjectRectCount = 0;
    for (const Page *page : std::as_const(d->m_pagesVector)) {
        if (page) {
            oldAnnotationCount += page->m_annotations.count();
            oldObjectRectCount += page->m_rects.count();
        }
    }
    annotationsToDelete.reserve(oldAnnotationCount);
    rectsToDelete.reserve(oldObjectRectCount);
    pagePrivatesToDelete.reserve(d->m_pagesVector.count());

    Generator::SwapBackingFileResult result;
    try {
        result = d->m_generator->swapBackingFile(newFileName, newPagesVector);
    } catch (const std::exception &exception) {
        qCritical() << "Document::swapBackingFile: generator failed:" << exception.what();
        qDeleteAll(newPagesVector);
        return false;
    } catch (...) {
        qCritical() << "Document::swapBackingFile: generator failed with an unknown exception";
        qDeleteAll(newPagesVector);
        return false;
    }
    if (result != Generator::SwapBackingFileError) {
        bool pageTopologyChanged = forcePageTopologyChanged;

        if (result == Generator::SwapBackingFileReloadInternalData) {
            // Here we need to replace everything that the old generator
            // had created with what the new one has without making it look like
            // we have actually closed and opened the file again

            // Update undo commands while both old and new page objects are still alive.
            // Page-sequence edits may temporarily remove a page that an older command
            // refers to; those commands keep stable object identifiers and will bind
            // back when the page-edit command is undone.
            bool undoReferencesValid = true;
            for (int i = 0; i < d->m_undoStack->count(); ++i) {
                const auto *command = d->m_undoStack->command(i);
                try {
                    if (!refreshUndoCommandReferences(command, newPagesVector)) {
                        qWarning() << "Document::swapBackingFile: refreshInternalPageReferences failed" << command;
                        undoReferencesValid = false;
                    }
                } catch (const std::exception &exception) {
                    qCritical() << "Document::swapBackingFile: refreshing undo references failed:" << exception.what();
                    undoReferencesValid = false;
                } catch (...) {
                    qCritical() << "Document::swapBackingFile: refreshing undo references failed with an unknown exception";
                    undoReferencesValid = false;
                }
            }
            if (!undoReferencesValid) {
                clearUnsafeUndoHistoryLater();
            }

            bool canAdoptReplacementData = newPagesVector.count() == d->m_pagesVector.count() && !pageTopologyChanged;
            if (!canAdoptReplacementData) {
                pageTopologyChanged = true;
            }
            if (canAdoptReplacementData) {
                for (int i = 0; i < d->m_pagesVector.count(); ++i) {
                    const Page *oldPage = d->m_pagesVector.value(i, nullptr);
                    const Page *newPage = newPagesVector.value(i, nullptr);
                    if (!oldPage || !newPage || !oldPage->d || !newPage->d) {
                        qCritical() << "Document::swapBackingFile: replacement page data is incomplete at page" << i;
                        canAdoptReplacementData = false;
                        pageTopologyChanged = true;
                        break;
                    }
                }
            }

            if (canAdoptReplacementData) {
                for (int i = 0; i < d->m_pagesVector.count(); ++i) {
                    // switch the PagePrivate* from newPage to oldPage
                    // this way everyone still holding Page* doesn't get
                    // disturbed by it
                    Page *oldPage = d->m_pagesVector[i];
                    Page *newPage = newPagesVector[i];
                    newPage->d->adoptGeneratedContents(oldPage->d);

                    pagePrivatesToDelete.insert(oldPage->d);
                    oldPage->d = newPage->d;
                    oldPage->d->m_page = oldPage;
                    oldPage->d->m_doc = d;
                    newPage->d = nullptr;

                    annotationsToDelete << oldPage->m_annotations;
                    rectsToDelete << oldPage->m_rects;
                    oldPage->m_annotations = std::move(newPage->m_annotations);
                    oldPage->m_rects = std::move(newPage->m_rects);
                }
                qDeleteAll(newPagesVector);
                newPagesVector.clear();
            }
            if (pageTopologyChanged) {
                ++d->m_documentGeneration;
                for (DocumentObserver *observer : std::as_const(d->m_observers)) {
                    try {
                        observer->notifySetup({}, DocumentObserver::DocumentChanged);
                    } catch (const std::exception &exception) {
                        qCritical() << "Document::swapBackingFile: an observer failed while releasing old pages:" << exception.what();
                    } catch (...) {
                        qCritical() << "Document::swapBackingFile: an observer failed while releasing old pages with an unknown exception";
                    }
                }

                // Release callbacks above may have started searches while the
                // old pages were still present. They belong to that topology,
                // not to the replacement adopted below.
                ++d->m_documentGeneration;
                qDeleteAll(d->m_allocatedPixmaps);
                d->m_allocatedPixmaps.clear();
                d->m_allocatedPixmapsTotalMemory = 0;
                d->m_allocatedTextPagesFifo.clear();
                qDeleteAll(d->m_searches);
                d->m_searches.clear();

                qDeleteAll(d->m_pagesVector);
                d->m_pagesVector = std::move(newPagesVector);

                for (Page *page : std::as_const(d->m_pagesVector)) {
                    page->d->m_doc = d;
                }

                clampViewportHistoryToPageCount(d, d->m_pagesVector.count());
                for (DocumentViewSession *session : std::as_const(d->m_viewSessions)) {
                    session->clampToPageCount(d->m_pagesVector.count());
                }
            }
        }

        d->m_url = url;
        d->m_docFileName = newFileName;
        d->updateMetadataXmlNameAndDocSize();
        d->m_bookmarkManager->setUrl(d->m_url);
        d->m_documentInfo = DocumentInfo();
        d->m_documentInfoAskedKeys.clear();

        if (d->m_synctex_scanner) {
            synctex_scanner_free(d->m_synctex_scanner);
            d->m_synctex_scanner = synctex_scanner_new_with_output_file(QFile::encodeName(newFileName).constData(), nullptr, 1);
            if (!d->m_synctex_scanner && QFile::exists(newFileName + QLatin1String("sync"))) {
                d->loadSyncFile(newFileName);
            }
        }

        const int setupFlags = DocumentObserver::UrlChanged | (pageTopologyChanged ? DocumentObserver::DocumentChanged : 0);
        for (DocumentObserver *observer : std::as_const(d->m_observers)) {
            try {
                observer->notifySetup(d->m_pagesVector, setupFlags);
            } catch (const std::exception &exception) {
                qCritical() << "Document::swapBackingFile: an observer failed while loading replacement pages:" << exception.what();
            } catch (...) {
                qCritical() << "Document::swapBackingFile: an observer failed while loading replacement pages with an unknown exception";
            }
        }

        qDeleteAll(annotationsToDelete);
        qDeleteAll(rectsToDelete);
        qDeleteAll(pagePrivatesToDelete);

        return true;
    } else {
        qDeleteAll(newPagesVector);
        return false;
    }
}

bool Document::swapBackingFileArchive(const QString &newFileName, const QUrl &url)
{
    qCDebug(OkularCoreDebug) << "Swapping backing archive to" << newFileName;

    ArchiveData *newArchive = DocumentPrivate::unpackDocumentArchive(newFileName);
    if (!newArchive) {
        return false;
    }

    const QString tempFileName = newArchive->document.fileName();

    const bool success = swapBackingFile(tempFileName, url);

    if (success) {
        delete d->m_archiveData;
        d->m_archiveData = newArchive;
    }

    return success;
}

bool Document::canInsertBlankPage() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canInsertBlankPage();
}

bool Document::insertBlankPage(int insertAfterPageNumber, double width, double height, quint64 *editId, QString *errorText, const QString &heading)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || !editId || insertAfterPageNumber < -1 || insertAfterPageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *insertedPage = nullptr;
    if (!pageInsertion->insertBlankPageInDocument(insertAfterPageNumber, width, height, &insertedPage, editId, errorText, heading) || !insertedPage) {
        return false;
    }
    d->m_pagesVector.insert(insertAfterPageNumber + 1, insertedPage);
    d->publishPageTopologyChange();
    return true;
}

bool Document::canInsertPageFromPdf() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canInsertPageFromPdf();
}

bool Document::duplicatePage(int pageNumber, bool resolveDestinationConflicts, quint64 *editId, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || !editId || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *insertedPage = nullptr;
    if (!pageInsertion->duplicatePageInDocument(pageNumber, resolveDestinationConflicts, &insertedPage, editId, errorText) || !insertedPage) {
        return false;
    }
    d->m_pagesVector.insert(pageNumber + 1, insertedPage);
    d->publishPageTopologyChange();
    return true;
}

bool Document::insertPdfPage(int insertAfterPageNumber, const QString &insertedFileName, int pageToInsert, bool resolveDestinationConflicts, quint64 *editId, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || !editId || insertedFileName.isEmpty() || insertAfterPageNumber < -1 || insertAfterPageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *insertedPage = nullptr;
    if (!pageInsertion->insertPdfPageInDocument(insertAfterPageNumber, insertedFileName, pageToInsert, resolveDestinationConflicts, &insertedPage, editId, errorText) || !insertedPage) {
        return false;
    }
    d->m_pagesVector.insert(insertAfterPageNumber + 1, insertedPage);
    d->publishPageTopologyChange();
    return true;
}

bool Document::canAppendPdfFile() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canInsertPageFromPdf();
}

bool Document::appendPdfFile(const QString &appendedFileName, bool resolveDestinationConflicts, QList<quint64> *editIds, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || !editIds || appendedFileName.isEmpty() || !pageInsertion->canInsertPageFromPdf()) {
        return false;
    }

    editIds->clear();
    if (pageInsertion->canAppendPdfFile()) {
        QList<Page *> appendedPages;
        QList<quint64> appendedIds;
        d->clearAndWaitForRequests();
        if (!pageInsertion->appendPdfFileInDocument(appendedFileName, resolveDestinationConflicts, &appendedPages, &appendedIds, errorText) || appendedPages.isEmpty()
            || appendedPages.size() != appendedIds.size()) {
            return false;
        }
        for (Page *page : appendedPages) {
            d->m_pagesVector.append(page);
        }
        d->publishPageTopologyChange();
        *editIds = appendedIds;
        return true;
    }

    // Backends without a batch append import one page at a time.
    const int pageCount = pageInsertion->pdfPageCount(appendedFileName, errorText);
    if (pageCount <= 0) {
        return false;
    }
    QList<quint64> appendedIds;
    for (int page = 1; page <= pageCount; ++page) {
        quint64 editId = 0;
        if (!insertPdfPage(int(d->m_pagesVector.size()) - 1, appendedFileName, page, resolveDestinationConflicts, &editId, errorText)) {
            for (int i = int(appendedIds.size()) - 1; i >= 0; --i) {
                QString rollbackError;
                detachPage(int(d->m_pagesVector.size()) - 1, appendedIds.at(i), &rollbackError);
            }
            return false;
        }
        appendedIds.append(editId);
    }
    *editIds = appendedIds;
    return true;
}

bool Document::canCombinePdfFiles() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canCombinePdfFiles();
}

int Document::pdfPageCount(const QString &inputFileName, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || inputFileName.isEmpty()) {
        if (errorText) {
            *errorText = QString();
        }
        return -1;
    }

    return pageInsertion->pdfPageCount(inputFileName, errorText);
}

bool Document::combinePdfFiles(const QStringList &inputFileNames, const QString &outputFileName, bool resolveDestinationConflicts, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || inputFileNames.size() < 2 || outputFileName.isEmpty()) {
        if (errorText) {
            *errorText = QString();
        }
        return false;
    }

    return pageInsertion->combinePdfFiles(inputFileNames, outputFileName, resolveDestinationConflicts, errorText);
}

bool Document::canDeletePage() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canDeletePage();
}

bool Document::detachPage(int pageNumber, quint64 *editId, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || !editId || d->m_pagesVector.size() <= 1 || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *retiredPage = d->m_pagesVector.at(pageNumber);
    if (!pageInsertion->detachPageInDocument(retiredPage, pageNumber, editId, errorText)) {
        return false;
    }
    d->m_pagesVector.removeAt(pageNumber);
    d->publishPageTopologyChange(retiredPage);
    return true;
}

bool Document::detachPage(int pageNumber, quint64 editId, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || editId == 0 || d->m_pagesVector.size() <= 1 || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *retiredPage = d->m_pagesVector.at(pageNumber);
    if (!pageInsertion->detachPageInDocument(retiredPage, pageNumber, editId, errorText)) {
        return false;
    }
    d->m_pagesVector.removeAt(pageNumber);
    d->publishPageTopologyChange(retiredPage);
    return true;
}

bool Document::attachPage(int insertAfterPageNumber, quint64 editId, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || editId == 0 || insertAfterPageNumber < -1 || insertAfterPageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *insertedPage = nullptr;
    if (!pageInsertion->attachPageInDocument(insertAfterPageNumber, editId, &insertedPage, errorText) || !insertedPage) {
        return false;
    }
    d->m_pagesVector.insert(insertAfterPageNumber + 1, insertedPage);
    d->publishPageTopologyChange();
    return true;
}

bool Document::canMovePage() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canMovePage();
}

bool Document::movePage(int sourcePageNumber, int destinationPageNumber, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    const int pageCount = d->m_pagesVector.count();
    if (!pageInsertion || !pageInsertion->canMovePageInDocument() || sourcePageNumber < 0 || sourcePageNumber >= pageCount || destinationPageNumber < 0 || destinationPageNumber >= pageCount) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    if (sourcePageNumber == destinationPageNumber) {
        if (errorText) {
            errorText->clear();
        }
        return true;
    }

    bool backendMoved = false;
    bool modelMoved = false;

    const auto clearUnsafeUndoHistoryLater = [this] {
        QMetaObject::invokeMethod(
            this,
            [this] {
                qCritical() << "Document::movePage: clearing unsafe undo history";
                d->m_undoStack->clear();
            },
            Qt::QueuedConnection);
    };

    const auto renumberPages = [this] {
        for (int pageIndex = 0; pageIndex < d->m_pagesVector.count(); ++pageIndex) {
            Page *page = d->m_pagesVector.value(pageIndex, nullptr);
            if (page) {
                page->d->m_number = pageIndex;
                page->d->m_doc = d;
                // The page's link objects are rebuilt from the file, which still names the
                // same page objects; clearing them here only lost their boxes and the
                // current selection until the next render.
            }
        }
    };

    const auto refreshUndoReferences = [this]() -> bool {
        bool success = true;
        for (int i = 0; i < d->m_undoStack->count(); ++i) {
            const auto *command = d->m_undoStack->command(i);
            if (!refreshUndoCommandReferences(command, d->m_pagesVector)) {
                qWarning() << "Document::movePage: refreshInternalPageReferences failed" << command;
                success = false;
            }
        }
        return success;
    };

    const auto restoreOriginalOrder = [&]() noexcept {
        bool restored = true;
        try {
            if (backendMoved) {
                QString rollbackError;
                if (!pageInsertion->movePageInDocument(destinationPageNumber, sourcePageNumber, &rollbackError)) {
                    qCritical() << "Document::movePage: backend rollback failed:" << rollbackError;
                    return false;
                } else {
                    backendMoved = false;
                }
            }
            if (modelMoved) {
                Page *movedPage = d->m_pagesVector.takeAt(destinationPageNumber);
                d->m_pagesVector.insert(sourcePageNumber, movedPage);
                renumberPages();
                modelMoved = false;
            }
            if (!refreshUndoReferences()) {
                qCritical() << "Document::movePage: undo reference rollback failed";
                restored = false;
            }
        } catch (const std::exception &exception) {
            qCritical() << "Document::movePage: rollback threw an exception:" << exception.what();
            restored = false;
        } catch (...) {
            qCritical() << "Document::movePage: rollback threw an unknown exception";
            restored = false;
        }
        return restored;
    };

    try {
        d->clearAndWaitForRequests();

        if (!pageInsertion->movePageInDocument(sourcePageNumber, destinationPageNumber, errorText)) {
            return false;
        }
        backendMoved = true;

        Page *movedPage = d->m_pagesVector.takeAt(sourcePageNumber);
        d->m_pagesVector.insert(destinationPageNumber, movedPage);
        modelMoved = true;
        renumberPages();

        if (!refreshUndoReferences()) {
            if (!restoreOriginalOrder()) {
                clearUnsafeUndoHistoryLater();
            }
            if (errorText) {
                *errorText = i18n("Could not safely update page references after reordering the document.");
            }
            return false;
        }

        d->m_documentInfo = DocumentInfo();
        d->m_documentInfoAskedKeys.clear();
    } catch (const std::exception &exception) {
        if (!restoreOriginalOrder()) {
            clearUnsafeUndoHistoryLater();
        }
        if (errorText) {
            *errorText = i18n("Could not reorder pages because of an unexpected internal error: %1", QString::fromLocal8Bit(exception.what()));
        }
        qCritical() << "Document::movePage failed:" << exception.what();
        return false;
    } catch (...) {
        if (!restoreOriginalOrder()) {
            clearUnsafeUndoHistoryLater();
        }
        if (errorText) {
            *errorText = i18n("Could not reorder pages because of an unknown internal error.");
        }
        qCritical() << "Document::movePage failed with an unknown exception";
        return false;
    }

    // Page numbers now refer to a different topology. Drop completed and
    // queued searches before publishing the reordered model; queued workers
    // carry the previous generation and will only release their private data.
    ++d->m_documentGeneration;
    const QList<int> searchIDs = d->m_searches.keys();
    for (Page *page : std::as_const(d->m_pagesVector)) {
        for (int searchID : searchIDs) {
            page->d->deleteHighlights(searchID);
        }
    }
    qDeleteAll(d->m_searches);
    d->m_searches.clear();

    for (DocumentObserver *observer : std::as_const(d->m_observers)) {
        try {
            observer->notifySetup(d->m_pagesVector, DocumentObserver::DocumentChanged);
        } catch (const std::exception &exception) {
            qCritical() << "Document::movePage: an observer failed after the page move:" << exception.what();
        } catch (...) {
            qCritical() << "Document::movePage: an observer failed after the page move with an unknown exception";
        }
    }
    if (errorText) {
        errorText->clear();
    }
    return true;
}

bool Document::canRotatePage() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canRotatePage();
}

bool Document::canChangePageSize() const
{
    const auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    return pageInsertion && pageInsertion->canSetPageSize();
}

bool Document::changePageSize(int pageNumber, double width, double height, QString *errorText)
{
    // Taking a size keeps the lower-left corner: only the right and the top edge
    // move, which is the same operation the border drag uses.
    const QSizeF currentSize = pageSizeInPoints(pageNumber);
    if (!currentSize.isValid()) {
        return false;
    }
    return adjustPageBox(pageNumber, 0.0, 0.0, width - currentSize.width(), height - currentSize.height(), errorText);
}

DocumentViewport Document::gotoTarget(const Action *action) const
{
    if (!action || action->actionType() != Action::Goto) {
        return DocumentViewport();
    }
    const auto *gotoAction = static_cast<const GotoAction *>(action);
    DocumentViewport target = gotoAction->destViewport();
    if (gotoAction->isExternal()) {
        // The viewport belongs to the file that is about to be opened, so it is handed on
        // as it is rather than resolved against this document.
        return target;
    }
    // An action that carries a viewport needs no resolving. A page identity is resolved
    // against the current page order, so editing pages cannot leave it pointing at the
    // wrong page, and a named destination is resolved through the named viewports.
    if (target.isValid()) {
        return target;
    }
    const QString pageToken = gotoAction->pageToken();
    if (!pageToken.isEmpty()) {
        const int pageNumber = d->m_generator ? d->m_generator->pageNumberForPageToken(pageToken) : -1;
        if (pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
            // The page is gone: report no target rather than a wrong one.
            return DocumentViewport();
        }
        target.pageNumber = pageNumber;
        return target;
    }
    const QString destinationName = gotoAction->destinationName();
    if (!destinationName.isEmpty()) {
        return DocumentViewport(metaData(QStringLiteral("NamedViewport"), destinationName).toString());
    }
    return DocumentViewport();
}

bool Document::adjustPageBox(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *retiredPage = d->m_pagesVector.at(pageNumber);
    Page *replacementPage = nullptr;
    if (!pageInsertion->adjustPageBoxInDocument(retiredPage, pageNumber, x1Delta, y1Delta, x2Delta, y2Delta, &replacementPage, errorText) || !replacementPage) {
        return false;
    }
    d->m_pagesVector[pageNumber] = replacementPage;
    d->publishPageTopologyChange(retiredPage);
    return true;
}

bool Document::rotatePage(int pageNumber, int rotationDegrees, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *retiredPage = d->m_pagesVector.at(pageNumber);
    Page *replacementPage = nullptr;
    if (!pageInsertion->rotatePageInDocument(retiredPage, pageNumber, rotationDegrees, &replacementPage, errorText) || !replacementPage) {
        return false;
    }
    d->m_pagesVector[pageNumber] = replacementPage;
    d->publishPageTopologyChange(retiredPage);
    return true;
}

bool Document::rotatePageWithAnnotations(int pageNumber, int rotationDegrees, bool followPage, QString *errorText)
{
    auto pageInsertion = dynamic_cast<PageInsertionInterface *>(d->m_generator);
    if (!pageInsertion || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    Page *retiredPage = d->m_pagesVector.at(pageNumber);
    Page *replacementPage = nullptr;
    if (!pageInsertion->rotatePageWithAnnotationsInDocument(retiredPage, pageNumber, rotationDegrees, followPage, &replacementPage, errorText) || !replacementPage) {
        return false;
    }
    d->m_pagesVector[pageNumber] = replacementPage;
    d->publishPageTopologyChange(retiredPage);
    return true;
}

bool Document::canEditReadingViews() const
{
    const auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    return editor && isAllowed(AllowModify) && editor->canEditReadingViews();
}

bool Document::canGenerateReadingViews() const
{
    const auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    return editor && canEditReadingViews() && editor->canGenerateReadingViews();
}

ReadingViewGenerationResult Document::generateReadingViews(const QString &sourceFileName,
                                                           const QList<int> &pageNumbers,
                                                           const ReadingViewEditingInterface::ProgressCallback &progress)
{
    auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    if (!editor || sourceFileName.isEmpty() || pageNumbers.isEmpty()) {
        ReadingViewGenerationResult result;
        result.errorText = QStringLiteral("Automatic View generation requires a supported backend, a saved snapshot and selected pages.");
        return result;
    }
    // Like saveWithEnglishOcr, this can run on a worker. Do not inspect or
    // modify live pages, emit UI signals, or call GUI-thread edit capabilities.
    return editor->generateReadingViews(sourceFileName, pageNumbers, progress);
}

QList<ReadingView> Document::readingViews(int pageNumber, QString *errorText) const
{
    if (errorText) {
        errorText->clear();
    }
    const auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    if (!editor || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        if (errorText) {
            *errorText = i18n("View definitions are unavailable for this page.");
        }
        return {};
    }
    return editor->readingViews(pageNumber, errorText);
}

bool Document::setReadingViews(int pageNumber, const QList<ReadingView> &views, QString *errorText)
{
    if (errorText) {
        errorText->clear();
    }
    auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    if (!editor || !canEditReadingViews() || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        if (errorText) {
            *errorText = i18n("View definitions cannot be edited on this page.");
        }
        return false;
    }
    if (!editor->setReadingViews(pageNumber, views, errorText)) {
        return false;
    }
    Q_EMIT readingViewsChanged(pageNumber);
    return true;
}

QString Document::readingViewPageToken(int pageNumber) const
{
    const auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    return editor && pageNumber >= 0 && pageNumber < d->m_pagesVector.size() ? editor->readingViewPageToken(pageNumber) : QString();
}

int Document::readingViewPageForToken(const QString &token) const
{
    const auto *editor = dynamic_cast<ReadingViewEditingInterface *>(d->m_generator);
    return editor && !token.isEmpty() ? editor->readingViewPageForToken(token) : -1;
}

bool Document::canEditPdfLinks() const
{
    const auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    return editor && editor->canEditPdfLinks();
}

bool Document::setNamedDestination(const QString &name, int pageNumber, double normalizedX, double normalizedY, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    if (!editor || name.isEmpty()) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    return editor->setNamedDestination(name, pageNumber, normalizedX, normalizedY, errorText);
}

bool Document::renameNamedDestination(const QString &oldName, const QString &newName, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    if (!editor || oldName.isEmpty() || newName.isEmpty()) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->renameNamedDestination(oldName, newName, errorText);
    if (changed) {
        // The rename rewrote every reference to the old name in the file, and the model's
        // link actions still spell the old name, so every page rebuilds its link objects and
        // tells the views. Their rectangles come from the same sources, so they do not move;
        // clearing every page's objects instead dropped every link box on every page, and
        // reporting a full document change dropped the selection as well.
        for (int pageNumber = 0; pageNumber < d->m_pagesVector.size(); ++pageNumber) {
            Page *page = d->m_pagesVector.at(pageNumber);
            if (!page) {
                continue;
            }
            QString refreshError;
            editor->refreshPageLinks(page, pageNumber, &refreshError);
            d->notifyAnnotationChanges(pageNumber);
        }
    }
    return changed;
}

bool Document::deleteNamedDestination(const QString &name, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    if (!editor || name.isEmpty()) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    return editor->deleteNamedDestination(name, errorText);
}

bool Document::editInternalLinkDestination(int sourcePageNumber,
                                           double linkLeft,
                                           double linkTop,
                                           double linkRight,
                                           double linkBottom,
                                           const QString &destinationName,
                                           int destinationPageNumber,
                                           double destinationX,
                                           double destinationY,
                                           QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->editInternalLinkDestination(sourcePage, linkLeft, linkTop, linkRight, linkBottom, destinationName, destinationPageNumber, destinationX, destinationY, errorText);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::createInternalLink(int sourcePageNumber,
                                  double linkLeft,
                                  double linkTop,
                                  double linkRight,
                                  double linkBottom,
                                  const QString &destinationName,
                                  int destinationPageNumber,
                                  double destinationX,
                                  double destinationY,
                                  QString *errorText,
                                  PdfLinkAppearance appearance)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->createInternalLink(sourcePage, linkLeft, linkTop, linkRight, linkBottom, destinationName, destinationPageNumber, destinationX, destinationY, errorText, appearance);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::editExternalLinkDestination(int sourcePageNumber, double linkLeft, double linkTop, double linkRight, double linkBottom, const QString &url, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage || url.isEmpty()) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->editExternalLinkDestination(sourcePage, linkLeft, linkTop, linkRight, linkBottom, url, errorText);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::createExternalLink(int sourcePageNumber, double linkLeft, double linkTop, double linkRight, double linkBottom, const QString &url, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage || url.isEmpty()) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->createExternalLink(sourcePage, linkLeft, linkTop, linkRight, linkBottom, url, errorText);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::editRemoteLinkDestination(int sourcePageNumber,
                                         double linkLeft,
                                         double linkTop,
                                         double linkRight,
                                         double linkBottom,
                                         const QString &fileName,
                                         int destinationPageNumber,
                                         double destinationX,
                                         double destinationY,
                                         QString *errorText,
                                         const QString &remoteDestinationName)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    // A named destination of the other file says where the link lands, so a page number
    // is only required when no name was given.
    if (!editor || !sourcePage || fileName.isEmpty() || (remoteDestinationName.isEmpty() && destinationPageNumber < 1)) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->editRemoteLinkDestination(sourcePage, linkLeft, linkTop, linkRight, linkBottom, fileName, destinationPageNumber, destinationX, destinationY, errorText, remoteDestinationName);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::createRemoteLink(int sourcePageNumber,
                                double linkLeft,
                                double linkTop,
                                double linkRight,
                                double linkBottom,
                                const QString &fileName,
                                int destinationPageNumber,
                                double destinationX,
                                double destinationY,
                                QString *errorText,
                                const QString &remoteDestinationName)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    // See editRemoteLinkDestination: a destination name stands in for the page number.
    if (!editor || !sourcePage || fileName.isEmpty() || (remoteDestinationName.isEmpty() && destinationPageNumber < 1)) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->createRemoteLink(sourcePage, linkLeft, linkTop, linkRight, linkBottom, fileName, destinationPageNumber, destinationX, destinationY, errorText, remoteDestinationName);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::editPdfLinkRectangle(int sourcePageNumber,
                                    double oldLinkLeft,
                                    double oldLinkTop,
                                    double oldLinkRight,
                                    double oldLinkBottom,
                                    double newLinkLeft,
                                    double newLinkTop,
                                    double newLinkRight,
                                    double newLinkBottom,
                                    QString *errorText,
                                    PdfLinkAppearance appearance)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->editPdfLinkRectangle(sourcePage, oldLinkLeft, oldLinkTop, oldLinkRight, oldLinkBottom, newLinkLeft, newLinkTop, newLinkRight, newLinkBottom, errorText, appearance);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::deletePdfLink(int sourcePageNumber, double linkLeft, double linkTop, double linkRight, double linkBottom, QString *errorText)
{
    auto editor = dynamic_cast<PdfLinkEditingInterface *>(d->m_generator);
    Page *sourcePage = d->m_pagesVector.value(sourcePageNumber - 1, nullptr);
    if (!editor || !sourcePage) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    const bool changed = editor->deletePdfLink(sourcePage, linkLeft, linkTop, linkRight, linkBottom, errorText);
    if (changed) {
        d->notifyAnnotationChanges(sourcePageNumber - 1);
    }
    return changed;
}

bool Document::readOcrTextLayer(int pageNumber, QList<OcrTextWord> *words, QString *errorText)
{
    auto *editor = dynamic_cast<PdfOcrInterface *>(d->m_generator);
    return editor && words && pageNumber >= 0 && pageNumber < d->m_pagesVector.size() && editor->readOcrTextLayer(pageNumber, words, errorText);
}

bool Document::replaceOcrTextLayer(int pageNumber, const QList<OcrTextWord> &words, QString *errorText)
{
    auto *editor = dynamic_cast<PdfOcrInterface *>(d->m_generator);
    if (!editor || pageNumber < 0 || pageNumber >= d->m_pagesVector.size()) {
        return false;
    }
    d->clearAndWaitForRequests();
    if (!editor->replaceOcrTextLayer(pageNumber, words, errorText)) {
        return false;
    }
    Page *page = d->m_pagesVector[pageNumber];
    const auto searchIds = d->m_searches.keys();
    for (int searchId : searchIds) {
        resetSearch(searchId);
    }
    page->d->deleteTextSelections();
    page->setTextPage(nullptr);
    d->m_allocatedTextPagesFifo.removeAll(pageNumber);
    requestTextPage(pageNumber);
    for (DocumentObserver *observer : std::as_const(d->m_observers)) {
        observer->notifyPageChanged(pageNumber, DocumentObserver::TextSelection | DocumentObserver::Highlights);
    }
    return true;
}

bool Document::canPerformEnglishOcr() const
{
    const auto ocr = dynamic_cast<const PdfOcrInterface *>(d->m_generator);
    return ocr && ocr->canPerformEnglishOcr();
}

OcrResult Document::saveWithEnglishOcr(const QString &sourceFileName,
                                       const QString &outputFileName,
                                       const QList<int> &pageNumbers,
                                       bool skipPagesWithText,
                                       const std::function<bool(int, int, int)> &progress)
{
    auto ocr = dynamic_cast<PdfOcrInterface *>(d->m_generator);
    if (!ocr || sourceFileName.isEmpty() || outputFileName.isEmpty() || pageNumbers.isEmpty()) {
        OcrResult result;
        result.errorText = QStringLiteral("English OCR is not available for this document.");
        return result;
    }
    return ocr->saveWithEnglishOcr(sourceFileName, outputFileName, pageNumbers, skipPagesWithText, progress);
}

void Document::setHistoryClean(bool clean)
{
    if (clean) {
        d->m_undoStack->setClean();
    } else {
        d->m_undoStack->resetClean();
    }
}

bool Document::isHistoryClean() const
{
    return d->m_undoStack->isClean();
}

void Document::clearHistory()
{
    d->m_undoStack->clear();
}

bool Document::canSaveChanges() const
{
    if (!d->m_generator) {
        return false;
    }
    Q_ASSERT(!d->m_generatorName.isEmpty());

    auto genIt = d->m_loadedGenerators.find(d->m_generatorName);
    Q_ASSERT(genIt != d->m_loadedGenerators.end());
    SaveInterface *saveIface = d->generatorSave(genIt.value());
    if (!saveIface) {
        return false;
    }

    return saveIface->supportsOption(SaveInterface::SaveChanges);
}

bool Document::canSaveChanges(SaveCapability cap) const
{
    switch (cap) {
    case SaveFormsCapability:
        /* Assume that if the generator supports saving, forms can be saved.
         * We have no means to actually query the generator at the moment
         * TODO: Add some method to query the generator in SaveInterface */
        return canSaveChanges();

    case SaveAnnotationsCapability:
        return d->canAddAnnotationsNatively();
    }

    return false;
}

bool Document::saveChanges(const QString &fileName)
{
    QString errorText;
    return saveChanges(fileName, &errorText);
}

bool Document::saveChanges(const QString &fileName, QString *errorText)
{
    if (!d->m_generator || fileName.isEmpty()) {
        return false;
    }
    Q_ASSERT(!d->m_generatorName.isEmpty());

    auto genIt = d->m_loadedGenerators.find(d->m_generatorName);
    Q_ASSERT(genIt != d->m_loadedGenerators.end());
    SaveInterface *saveIface = d->generatorSave(genIt.value());
    if (!saveIface || !saveIface->supportsOption(SaveInterface::SaveChanges)) {
        return false;
    }

    if (const Okular::Action *action = d->m_generator->additionalDocumentAction(SaveDocumentStart)) {
        processDocumentAction(action, SaveDocumentStart);
    }

    const bool success = saveIface->save(fileName, SaveInterface::SaveChanges, errorText);
    if (success) {
        if (const Okular::Action *action = d->m_generator->additionalDocumentAction(SaveDocumentFinish)) {
            processDocumentAction(action, SaveDocumentFinish);
        }
    }
    return success;
}

void Document::registerView(View *view)
{
    if (!view) {
        return;
    }

    Document *viewDoc = view->viewDocument();
    if (viewDoc) {
        // check if already registered for this document
        if (viewDoc == this) {
            return;
        }

        viewDoc->unregisterView(view);
    }

    d->m_views.insert(view);
    view->d_func()->document = d;
}

void Document::unregisterView(View *view)
{
    if (!view) {
        return;
    }

    const Document *viewDoc = view->viewDocument();
    if (!viewDoc || viewDoc != this) {
        return;
    }

    view->d_func()->document = nullptr;
    d->m_views.remove(view);
}

QByteArray Document::fontData(const FontInfo &font) const
{
    if (d->m_generator) {
        return d->m_generator->requestFontData(font);
    }

    return {};
}

ArchiveData *DocumentPrivate::unpackDocumentArchive(const QString &archivePath)
{
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(archivePath, QMimeDatabase::MatchExtension);
    if (!mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
        return nullptr;
    }

    KZip okularArchive(archivePath);
    if (!okularArchive.open(QIODevice::ReadOnly)) {
        return nullptr;
    }

    const KArchiveDirectory *mainDir = okularArchive.directory();

    // Check the archive doesn't have folders, we don't create them when saving the archive
    // and folders mean paths and paths mean path traversal issues
    const QStringList mainDirEntries = mainDir->entries();
    for (const QString &entry : mainDirEntries) {
        if (mainDir->entry(entry)->isDirectory()) {
            qWarning() << "Warning: Found a directory inside" << archivePath << " - Okular does not create files like that so it is most probably forged.";
            return nullptr;
        }
    }

    const KArchiveEntry *mainEntry = mainDir->entry(QStringLiteral("content.xml"));
    if (!mainEntry || !mainEntry->isFile()) {
        return nullptr;
    }

    std::unique_ptr<QIODevice> mainEntryDevice(static_cast<const KZipFileEntry *>(mainEntry)->createDevice());
    QDomDocument doc;
    if (!doc.setContent(mainEntryDevice.get())) {
        return nullptr;
    }
    mainEntryDevice.reset();

    QDomElement root = doc.documentElement();
    if (root.tagName() != QLatin1String("OkularArchive")) {
        return nullptr;
    }

    QString documentFileName;
    QString metadataFileName;
    QDomElement el = root.firstChild().toElement();
    for (; !el.isNull(); el = el.nextSibling().toElement()) {
        if (el.tagName() == QLatin1String("Files")) {
            QDomElement fileEl = el.firstChild().toElement();
            for (; !fileEl.isNull(); fileEl = fileEl.nextSibling().toElement()) {
                if (fileEl.tagName() == QLatin1String("DocumentFileName")) {
                    documentFileName = fileEl.text();
                } else if (fileEl.tagName() == QLatin1String("MetadataFileName")) {
                    metadataFileName = fileEl.text();
                }
            }
        }
    }
    if (documentFileName.isEmpty()) {
        return nullptr;
    }

    const KArchiveEntry *docEntry = mainDir->entry(documentFileName);
    if (!docEntry || !docEntry->isFile()) {
        return nullptr;
    }

    std::unique_ptr<ArchiveData> archiveData = std::make_unique<ArchiveData>();
    const int dotPos = documentFileName.indexOf(QLatin1Char('.'));
    if (dotPos != -1) {
        archiveData->document.setFileTemplate(QDir::tempPath() + QLatin1String("/mengshee_XXXXXX") + documentFileName.mid(dotPos));
    }
    if (!archiveData->document.open()) {
        return nullptr;
    }

    archiveData->originalFileName = std::move(documentFileName);

    {
        std::unique_ptr<QIODevice> docEntryDevice(static_cast<const KZipFileEntry *>(docEntry)->createDevice());
        copyQIODevice(docEntryDevice.get(), &archiveData->document);
        archiveData->document.close();
    }

    const KArchiveEntry *metadataEntry = mainDir->entry(metadataFileName);
    if (metadataEntry && metadataEntry->isFile()) {
        std::unique_ptr<QIODevice> metadataEntryDevice(static_cast<const KZipFileEntry *>(metadataEntry)->createDevice());
        archiveData->metadataFile.setFileTemplate(QDir::tempPath() + QLatin1String("/mengshee_XXXXXX.xml"));
        if (archiveData->metadataFile.open()) {
            copyQIODevice(metadataEntryDevice.get(), &archiveData->metadataFile);
            archiveData->metadataFile.close();
        }
    }

    return archiveData.release();
}

Document::OpenResult Document::openDocumentArchive(const QString &docFile, const QUrl &url, const QString &password)
{
    d->m_archiveData = DocumentPrivate::unpackDocumentArchive(docFile);
    if (!d->m_archiveData) {
        return OpenError;
    }

    const QString tempFileName = d->m_archiveData->document.fileName();
    QMimeDatabase db;
    const QMimeType docMime = db.mimeTypeForFile(tempFileName, QMimeDatabase::MatchExtension);
    const OpenResult ret = openDocument(tempFileName, url, docMime, password);

    if (ret != OpenSuccess) {
        delete d->m_archiveData;
        d->m_archiveData = nullptr;
    }

    return ret;
}

bool Document::saveDocumentArchive(const QString &fileName)
{
    if (!d->m_generator) {
        return false;
    }

    /* If we opened an archive, use the name of original file (eg foo.pdf)
     * instead of the archive's one (eg foo.okular) */
    QString docFileName = d->m_archiveData ? d->m_archiveData->originalFileName : d->m_url.fileName();
    if (docFileName == QLatin1String("-")) {
        return false;
    }

    QString docPath = d->m_docFileName;
    const QFileInfo fi(docPath);
    if (fi.isSymLink()) {
        docPath = fi.symLinkTarget();
    }

    KZip okularArchive(fileName);
    if (!okularArchive.open(QIODevice::WriteOnly)) {
        return false;
    }

    const KUser user;
#ifndef Q_OS_WIN
    const KUserGroup userGroup(user.groupId());
#else
    const KUserGroup userGroup(QStringLiteral(""));
#endif

    QDomDocument contentDoc(QStringLiteral("OkularArchive"));
    QDomProcessingInstruction xmlPi = contentDoc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"utf-8\""));
    contentDoc.appendChild(xmlPi);
    QDomElement root = contentDoc.createElement(QStringLiteral("OkularArchive"));
    contentDoc.appendChild(root);

    QDomElement filesNode = contentDoc.createElement(QStringLiteral("Files"));
    root.appendChild(filesNode);

    QDomElement fileNameNode = contentDoc.createElement(QStringLiteral("DocumentFileName"));
    filesNode.appendChild(fileNameNode);
    fileNameNode.appendChild(contentDoc.createTextNode(docFileName));

    QDomElement metadataFileNameNode = contentDoc.createElement(QStringLiteral("MetadataFileName"));
    filesNode.appendChild(metadataFileNameNode);
    metadataFileNameNode.appendChild(contentDoc.createTextNode(QStringLiteral("metadata.xml")));

    // If the generator can save annotations natively, do it
    QTemporaryFile modifiedFile;
    bool annotationsSavedNatively = false;
    bool formsSavedNatively = false;
    if (d->canAddAnnotationsNatively() || canSaveChanges(SaveFormsCapability)) {
        if (!modifiedFile.open()) {
            return false;
        }

        const QString modifiedFileName = modifiedFile.fileName();

        modifiedFile.close(); // We're only interested in the file name

        QString errorText;
        if (saveChanges(modifiedFileName, &errorText)) {
            docPath = modifiedFileName; // Save this instead of the original file
            annotationsSavedNatively = d->canAddAnnotationsNatively();
            formsSavedNatively = canSaveChanges(SaveFormsCapability);
        } else {
            qCWarning(OkularCoreDebug) << "saveChanges failed: " << errorText;
            qCDebug(OkularCoreDebug) << "Falling back to saving a copy of the original file";
        }
    }

    PageItems saveWhat = None;
    if (!annotationsSavedNatively) {
        saveWhat |= AnnotationPageItems;
    }
    if (!formsSavedNatively) {
        saveWhat |= FormFieldPageItems;
    }

    QTemporaryFile metadataFile;
    if (!d->savePageDocumentInfo(&metadataFile, saveWhat)) {
        return false;
    }

    const QByteArray contentDocXml = contentDoc.toByteArray();
    const mode_t perm = 0100644;
    okularArchive.writeFile(QStringLiteral("content.xml"), contentDocXml, perm, user.loginName(), userGroup.name());

    okularArchive.addLocalFile(docPath, docFileName);
    okularArchive.addLocalFile(metadataFile.fileName(), QStringLiteral("metadata.xml"));

    if (!okularArchive.close()) {
        return false;
    }

    return true;
}

bool Document::extractArchivedFile(const QString &destFileName)
{
    if (!d->m_archiveData) {
        return false;
    }

    // Remove existing file, if present (QFile::copy doesn't overwrite by itself)
    QFile::remove(destFileName);

    return d->m_archiveData->document.copy(destFileName);
}

QPageLayout::Orientation Document::orientation() const
{
    int landscape, portrait;

    // if some pages are landscape and others are not, the most common wins, as
    // QPrinter does not accept a per-page setting
    landscape = 0;
    portrait = 0;
    for (Page *const current : std::as_const(d->m_pagesVector)) {
        double width = current->width();
        double height = current->height();
        if (current->orientation() == Okular::Rotation90 || current->orientation() == Okular::Rotation270) {
            std::swap(width, height);
        }
        if (width > height) {
            landscape++;
        } else {
            portrait++;
        }
    }
    return (landscape > portrait) ? QPageLayout::Landscape : QPageLayout::Portrait;
}

void Document::setAnnotationEditingEnabled(bool enable)
{
    d->m_annotationEditingEnabled = enable;
    foreachObserver(notifySetup(d->m_pagesVector, 0));
}

void Document::walletDataForFile(const QString &fileName, QString *walletName, QString *walletFolder, QString *walletKey) const
{
    if (d->m_generator) {
        d->m_generator->walletDataForFile(fileName, walletName, walletFolder, walletKey);
    } else if (d->m_walletGenerator) {
        d->m_walletGenerator->walletDataForFile(fileName, walletName, walletFolder, walletKey);
    }
}

bool Document::isDocdataMigrationNeeded() const
{
    return d->m_docdataMigrationNeeded;
}

void Document::docdataMigrationDone()
{
    if (d->m_docdataMigrationNeeded) {
        d->m_docdataMigrationNeeded = false;
        foreachObserver(notifySetup(d->m_pagesVector, 0));
    }
}

QAbstractItemModel *Document::layersModel() const
{
    return d->m_generator ? d->m_generator->layersModel() : nullptr;
}

QString Document::openError() const
{
    return d->m_openError;
}

QByteArray Document::requestSignedRevisionData(const Okular::SignatureInfo &info)
{
    QFile f(d->m_docFileName);
    if (!f.open(QIODevice::ReadOnly)) {
        Q_EMIT error(i18n("Could not open '%1'. File does not exist", d->m_docFileName), -1);
        return {};
    }

    const QList<qint64> byteRange = info.signedRangeBounds();
    f.seek(byteRange.first());
    QByteArray data = f.read(byteRange.last() - byteRange.first());
    f.close();

    return data;
}

void Document::refreshPixmaps(int pageNumber)
{
    d->refreshPixmaps(pageNumber);
}

void DocumentPrivate::executeScript(const QString &function)
{
    if (!m_scripter) {
        m_scripter = new Scripter(this);
    }
    m_scripter->execute(nullptr, JavaScript, function);
}

void DocumentPrivate::requestDone(PixmapRequest *req)
{
    if (!req) {
        return;
    }

    if (!m_generator || m_closingLoop) {
        m_pixmapRequestsMutex.lock();
        m_executingPixmapRequests.remove(req);
        m_pixmapRequestsMutex.unlock();

        delete req;
        req = nullptr;

        if (m_closingLoop) {
            m_closingLoop->exit();
        }
        return;
    }

#ifndef NDEBUG
    if (!m_generator->canGeneratePixmap()) {
        qCDebug(OkularCoreDebug) << "requestDone with generator not in READY state.";
    }
#endif

    if (!req->shouldAbortRender()) {
        // [MEM] 1.1 find and remove a previous entry for the same page and id
        auto it = std::ranges::find_if(m_allocatedPixmaps, [&](AllocatedPixmap *const p) { //
            return p->page == req->pageNumber() && p->observer == req->observer();
        });
        if (it != m_allocatedPixmaps.end()) {
            AllocatedPixmap *p = *it;
            m_allocatedPixmaps.erase(it);
            m_allocatedPixmapsTotalMemory -= p->memory;
            delete p;
        }

        DocumentObserver *observer = req->observer();
        if (m_observers.contains(observer)) {
            // [MEM] 1.2 append memory allocation descriptor to the FIFO
            qulonglong memoryBytes = 0;
            const TilesManager *tm = req->d->tilesManager();
            if (tm) {
                memoryBytes = tm->totalMemory();
            } else {
                memoryBytes = 4 * qulonglong(req->width()) * req->height();
            }

            AllocatedPixmap *memoryPage = new AllocatedPixmap(req->observer(), req->pageNumber(), memoryBytes);
            m_allocatedPixmaps.push_back(memoryPage);
            m_allocatedPixmapsTotalMemory += memoryBytes;

            // 2. notify an observer that its pixmap changed
            observer->notifyPageChanged(req->pageNumber(), DocumentObserver::Pixmap);
        }
#ifndef NDEBUG
        else {
            qCWarning(OkularCoreDebug) << "Receiving a done request for the defunct observer" << observer;
        }
#endif
    }

    // 3. delete request
    m_pixmapRequestsMutex.lock();
    m_executingPixmapRequests.remove(req);
    m_pixmapRequestsMutex.unlock();

    delete req;
    req = nullptr;

    // 4. start a new generation if some is pending
    m_pixmapRequestsMutex.lock();
    bool hasPixmaps = !m_pixmapRequestsStack.empty();
    m_pixmapRequestsMutex.unlock();
    if (hasPixmaps) {
        sendGeneratorPixmapRequest();
    }
}

void DocumentPrivate::setPageBoundingBox(int page, const NormalizedRect &boundingBox)
{
    Page *kp = m_pagesVector[page];
    if (!m_generator || !kp) {
        return;
    }

    if (kp->boundingBox() == boundingBox) {
        return;
    }
    kp->setBoundingBox(boundingBox);

    // notify observers about the change
    foreachObserverD(notifyPageChanged(page, DocumentObserver::BoundingBox));

    // TODO: For generators that generate the bbox by pixmap scanning, if the first generated pixmap is very small, the bounding box will forever be inaccurate.
    // TODO: Crop computation should also consider annotations, actions, etc. to make sure they're not cropped away.
    // TODO: Help compute bounding box for generators that create a QPixmap without a QImage, like text and plucker.
    // TODO: Don't compute the bounding box if no one needs it (e.g., Trim Borders is off).
}

void DocumentPrivate::calculateMaxTextPages()
{
    int multipliers = qMax(1, qRound(getTotalMemory() / 536870912.0)); // 512 MB
    switch (SettingsCore::memoryLevel()) {
    case SettingsCore::EnumMemoryLevel::Low:
        m_maxAllocatedTextPages = multipliers * 2;
        break;

    case SettingsCore::EnumMemoryLevel::Normal:
        m_maxAllocatedTextPages = multipliers * 50;
        break;

    case SettingsCore::EnumMemoryLevel::Aggressive:
        m_maxAllocatedTextPages = multipliers * 250;
        break;

    case SettingsCore::EnumMemoryLevel::Greedy:
        m_maxAllocatedTextPages = multipliers * 1250;
        break;
    }
}

void DocumentPrivate::textGenerationDone(Page *page)
{
    if (!m_pageController) {
        return;
    }

    // 1. If we reached the cache limit, delete the first text page from the fifo
    if (m_allocatedTextPagesFifo.size() == m_maxAllocatedTextPages) {
        int pageToKick = m_allocatedTextPagesFifo.takeFirst();
        if (pageToKick != page->number()) // this should never happen but better be safe than sorry
        {
            m_pagesVector.at(pageToKick)->setTextPage(nullptr); // deletes the textpage
        }
    }

    // 2. Add the page to the fifo of generated text pages
    m_allocatedTextPagesFifo.append(page->number());
}

void Document::setRotation(int r)
{
    d->setRotationInternal(r, true);
}

void DocumentPrivate::setRotationInternal(int r, bool notify)
{
    Rotation rotation = (Rotation)r;
    if (!m_generator || (m_rotation == rotation)) {
        return;
    }

    // tell the pages to rotate
    for (Page *const page : std::as_const(m_pagesVector)) {
        page->d->rotateAt(rotation);
    }
    if (notify) {
        // notify the generator that the current rotation has changed
        m_generator->rotationChanged(rotation, m_rotation);
    }
    // set the new rotation
    m_rotation = rotation;

    if (notify) {
        foreachObserverD(notifySetup(m_pagesVector, DocumentObserver::NewLayoutForPages));
        foreachObserverD(notifyContentsCleared(DocumentObserver::Pixmap | DocumentObserver::Highlights | DocumentObserver::Annotations));
    }
    qCDebug(OkularCoreDebug) << "Rotated:" << r;
}

void Document::setPageSize(const PageSize &size)
{
    if (!d->m_generator || !d->m_generator->hasFeature(Generator::PageSizes)) {
        return;
    }

    if (d->m_pageSizes.isEmpty()) {
        d->m_pageSizes = d->m_generator->pageSizes();
    }
    int sizeid = d->m_pageSizes.indexOf(size);
    if (sizeid == -1) {
        return;
    }

    // tell the pages to change size
    for (Page *const page : std::as_const(d->m_pagesVector)) {
        page->d->changeSize(size);
    }
    // clear 'memory allocation' descriptors
    qDeleteAll(d->m_allocatedPixmaps);
    d->m_allocatedPixmaps.clear();
    d->m_allocatedPixmapsTotalMemory = 0;
    // notify the generator that the current page size has changed
    d->m_generator->pageSizeChanged(size, d->m_pageSize);
    // set the new page size
    d->m_pageSize = size;

    foreachObserver(notifySetup(d->m_pagesVector, DocumentObserver::NewLayoutForPages));
    foreachObserver(notifyContentsCleared(DocumentObserver::Pixmap | DocumentObserver::Highlights));
    qCDebug(OkularCoreDebug) << "New PageSize id:" << sizeid;
}

/** DocumentViewSession **/

DocumentViewSession::DocumentViewSession(Document *document)
    : d(std::make_shared<Private>(document, document ? document->viewport() : DocumentViewport()))
{
}

DocumentViewSession::~DocumentViewSession()
{
    const std::shared_ptr<Private> state = d;
    if (state->document) {
        state->document->d->m_viewSessions.remove(this);
    }
    state->document = nullptr;
    state->lifetimeToken.reset();
}

bool DocumentViewSession::isAttached() const
{
    return d->document != nullptr;
}

const DocumentViewport &DocumentViewSession::viewport() const
{
    return *d->viewportIterator;
}

uint DocumentViewSession::currentPage() const
{
    return d->viewportIterator->pageNumber;
}

bool DocumentViewSession::historyAtBegin() const
{
    return d->viewportIterator == d->viewportHistory.begin();
}

bool DocumentViewSession::historyAtEnd() const
{
    return std::next(d->viewportIterator) == d->viewportHistory.end();
}

void DocumentViewSession::addObserver(DocumentObserver *observer)
{
    if (observer) {
        d->observers.insert(observer);
    }
}

void DocumentViewSession::removeObserver(DocumentObserver *observer)
{
    d->observers.remove(observer);
}

void DocumentViewSession::synchronizeFromDefault()
{
    const std::shared_ptr<Private> state = d;
    Document *document = state->document;
    if (!document || document->d->m_viewportHistory.empty()) {
        return;
    }

    const auto currentIndex = std::distance(document->d->m_viewportHistory.begin(), document->d->m_viewportIterator);
    state->viewportHistory = document->d->m_viewportHistory;
    state->viewportIterator = state->viewportHistory.begin();
    std::advance(state->viewportIterator, currentIndex);
    ++state->navigationGeneration;
}

void DocumentViewSession::synchronizeToDefault()
{
    // An observer may destroy this session synchronously. Keep its state alive
    // until the Document history has been copied and all notifications finish.
    const std::shared_ptr<Private> state = d;
    Document *document = state->document;
    if (!document || state->viewportHistory.empty() || document->d->m_viewportHistory.empty()) {
        return;
    }

    const auto currentIndex = std::distance(state->viewportHistory.begin(), state->viewportIterator);
    const int oldPageNumber = document->d->m_viewportIterator->pageNumber;
    document->d->m_viewportHistory = state->viewportHistory;
    document->d->m_viewportIterator = document->d->m_viewportHistory.begin();
    std::advance(document->d->m_viewportIterator, currentIndex);
    const int currentPageNumber = document->d->m_viewportIterator->pageNumber;

    QList<DocumentObserver *> defaultObservers;
    for (DocumentObserver *observer : std::as_const(document->d->m_observers)) {
        if (!document->d->observerUsesViewSession(observer)) {
            defaultObservers.append(observer);
        }
    }

    QPointer<Document> documentGuard(document);
    for (DocumentObserver *observer : std::as_const(defaultObservers)) {
        if (!documentGuard) {
            break;
        }
        document = documentGuard.data();
        if (!document->d->m_observers.contains(observer) || document->d->observerUsesViewSession(observer)) {
            continue;
        }

        observer->notifyViewportChanged(false);
        if (!documentGuard) {
            break;
        }
        document = documentGuard.data();
        if (oldPageNumber != currentPageNumber && document->d->m_observers.contains(observer) && !document->d->observerUsesViewSession(observer)) {
            observer->notifyCurrentPageChanged(oldPageNumber, currentPageNumber);
        }
    }
}

void DocumentViewSession::setViewport(const DocumentViewport &viewport, DocumentObserver *excludeObserver, bool smoothMove, bool updateHistory)
{
    const std::shared_ptr<Private> state = d;
    Document *const owner = state->document;
    if (!owner) {
        return;
    }
    QPointer<Document> documentGuard(owner);

    DocumentViewport sanitizedViewport = viewport;
    if (sanitizedViewport.rePos.enabled) {
        if (!std::isfinite(sanitizedViewport.rePos.normalizedX)) {
            sanitizedViewport.rePos.normalizedX = 0.5;
        }
        if (!std::isfinite(sanitizedViewport.rePos.normalizedY)) {
            sanitizedViewport.rePos.normalizedY = 0.0;
        }
    }

    if (!sanitizedViewport.isValid()) {
        qCDebug(OkularCoreDebug) << "invalid session viewport:" << sanitizedViewport.toString();
        return;
    }
    if (sanitizedViewport.pageNumber >= int(owner->pages())) {
        return;
    }

    DocumentViewport &oldViewport = *state->viewportIterator;
    const int oldPageNumber = oldViewport.pageNumber;

    if (oldViewport.pageNumber == sanitizedViewport.pageNumber || !oldViewport.isValid() || !updateHistory) {
        oldViewport = sanitizedViewport;
    } else {
        state->viewportHistory.erase(std::next(state->viewportIterator), state->viewportHistory.end());

        if (state->viewportHistory.size() >= OKULAR_HISTORY_MAXSTEPS) {
            state->viewportHistory.pop_front();
        }

        state->viewportIterator = state->viewportHistory.insert(state->viewportHistory.end(), sanitizedViewport);
    }

    const int currentViewportPage = state->viewportIterator->pageNumber;
    const bool currentPageChanged = oldPageNumber != currentViewportPage;
    const quint64 notificationGeneration = ++state->navigationGeneration;
    // Observers may remove themselves, or even destroy this session, from a
    // synchronous callback. Snapshot everything needed before notifying so
    // callbacks cannot invalidate the QSet iterator or leave this method
    // accessing a destroyed Private object.
    const std::weak_ptr<void> lifetime = state->lifetimeToken;
    const QList<DocumentObserver *> observers = state->observers.values();
    for (DocumentObserver *observer : observers) {
        if (lifetime.expired() || !documentGuard || state->document != owner || state->navigationGeneration != notificationGeneration) {
            break;
        }
        if (!state->observers.contains(observer)) {
            continue;
        }
        if (observer != excludeObserver) {
            observer->notifyViewportChanged(smoothMove);
        }
        if (!lifetime.expired() && documentGuard && state->document == owner && state->navigationGeneration == notificationGeneration && currentPageChanged && state->observers.contains(observer)) {
            observer->notifyCurrentPageChanged(oldPageNumber, currentViewportPage);
        }
    }
}

void DocumentViewSession::setViewportPage(int page, DocumentObserver *excludeObserver, bool smoothMove)
{
    if (!d->document || d->document->pages() == 0) {
        return;
    }

    page = qBound(0, page, int(d->document->pages()) - 1);
    setViewport(DocumentViewport(page), excludeObserver, smoothMove);
}

void DocumentViewSession::setPrevViewport()
{
    const std::shared_ptr<Private> state = d;
    Document *const owner = state->document;
    if (!owner || state->viewportIterator == state->viewportHistory.begin()) {
        return;
    }
    QPointer<Document> documentGuard(owner);

    const int oldViewportPage = state->viewportIterator->pageNumber;
    --state->viewportIterator;
    const int currentViewportPage = state->viewportIterator->pageNumber;
    const bool currentPageChanged = oldViewportPage != currentViewportPage;
    const quint64 notificationGeneration = ++state->navigationGeneration;
    const std::weak_ptr<void> lifetime = state->lifetimeToken;
    const QList<DocumentObserver *> observers = state->observers.values();
    for (DocumentObserver *observer : observers) {
        if (lifetime.expired() || !documentGuard || state->document != owner || state->navigationGeneration != notificationGeneration) {
            break;
        }
        if (!state->observers.contains(observer)) {
            continue;
        }
        observer->notifyViewportChanged(true);
        if (!lifetime.expired() && documentGuard && state->document == owner && state->navigationGeneration == notificationGeneration && currentPageChanged && state->observers.contains(observer)) {
            observer->notifyCurrentPageChanged(oldViewportPage, currentViewportPage);
        }
    }
}

void DocumentViewSession::setNextViewport()
{
    const std::shared_ptr<Private> state = d;
    Document *const owner = state->document;
    if (!owner || std::next(state->viewportIterator) == state->viewportHistory.end()) {
        return;
    }
    QPointer<Document> documentGuard(owner);

    const int oldViewportPage = state->viewportIterator->pageNumber;
    ++state->viewportIterator;
    const int currentViewportPage = state->viewportIterator->pageNumber;
    const bool currentPageChanged = oldViewportPage != currentViewportPage;
    const quint64 notificationGeneration = ++state->navigationGeneration;
    const std::weak_ptr<void> lifetime = state->lifetimeToken;
    const QList<DocumentObserver *> observers = state->observers.values();
    for (DocumentObserver *observer : observers) {
        if (lifetime.expired() || !documentGuard || state->document != owner || state->navigationGeneration != notificationGeneration) {
            break;
        }
        if (!state->observers.contains(observer)) {
            continue;
        }
        observer->notifyViewportChanged(true);
        if (!lifetime.expired() && documentGuard && state->document == owner && state->navigationGeneration == notificationGeneration && currentPageChanged && state->observers.contains(observer)) {
            observer->notifyCurrentPageChanged(oldViewportPage, currentViewportPage);
        }
    }
}

void DocumentViewSession::processAction(const Action *action)
{
    const std::shared_ptr<Private> state = d;
    Document *document = state->document;
    if (document) {
        document->processAction(action, this);
    }
}

void DocumentViewSession::reset(const DocumentViewport &viewport)
{
    d->viewportHistory.clear();
    d->viewportIterator = d->viewportHistory.insert(d->viewportHistory.end(), viewport);
    ++d->navigationGeneration;
}

void DocumentViewSession::clampToPageCount(int pageCount)
{
    ++d->navigationGeneration;
    if (pageCount <= 0) {
        reset(DocumentViewport());
        return;
    }

    const int lastPage = pageCount - 1;
    for (DocumentViewport &viewport : d->viewportHistory) {
        viewport.pageNumber = qBound(0, viewport.pageNumber, lastPage);
    }
}

/** DocumentViewport **/

DocumentViewport::DocumentViewport(int n)
    : pageNumber(n)
{
    // default settings
    rePos.enabled = false;
    rePos.normalizedX = 0.5;
    rePos.normalizedY = 0.0;
    rePos.pos = Center;
    autoFit.enabled = false;
    autoFit.width = false;
    autoFit.height = false;
}

DocumentViewport::DocumentViewport(const QString &xmlDesc)
    : pageNumber(-1)
{
    // default settings (maybe overridden below)
    rePos.enabled = false;
    rePos.normalizedX = 0.5;
    rePos.normalizedY = 0.0;
    rePos.pos = Center;
    autoFit.enabled = false;
    autoFit.width = false;
    autoFit.height = false;

    // check for string presence
    if (xmlDesc.isEmpty()) {
        return;
    }

    // decode the string
    bool ok;
    int field = 0;
    QString token = xmlDesc.section(QLatin1Char(';'), field, field);
    while (!token.isEmpty()) {
        // decode the current token
        if (field == 0) {
            pageNumber = token.toInt(&ok);
            if (!ok) {
                return;
            }
        } else if (token.startsWith(QLatin1String("C1"))) {
            rePos.enabled = true;
            rePos.normalizedX = token.section(QLatin1Char(':'), 1, 1).toDouble();
            rePos.normalizedY = token.section(QLatin1Char(':'), 2, 2).toDouble();
            rePos.pos = Center;
        } else if (token.startsWith(QLatin1String("C2"))) {
            rePos.enabled = true;
            rePos.normalizedX = token.section(QLatin1Char(':'), 1, 1).toDouble();
            rePos.normalizedY = token.section(QLatin1Char(':'), 2, 2).toDouble();
            const int position = token.section(QLatin1Char(':'), 3, 3).toInt();
            if (position == Center) {
                rePos.pos = Center;
            } else if (position == TopInset) {
                rePos.pos = TopInset;
            } else {
                rePos.pos = TopLeft;
            }
        } else if (token.startsWith(QLatin1String("AF1"))) {
            autoFit.enabled = true;
            autoFit.width = token.section(QLatin1Char(':'), 1, 1) == QLatin1String("T");
            autoFit.height = token.section(QLatin1Char(':'), 2, 2) == QLatin1String("T");
        }
        // proceed tokenizing string
        field++;
        token = xmlDesc.section(QLatin1Char(';'), field, field);
    }
}

QString DocumentViewport::toString() const
{
    // start string with page number
    QString s = QString::number(pageNumber);
    // if has center coordinates, save them on string
    if (rePos.enabled) {
        s += QStringLiteral(";C2:") + QString::number(rePos.normalizedX) + QLatin1Char(':') + QString::number(rePos.normalizedY) + QLatin1Char(':') + QString::number(rePos.pos);
    }
    // if has autofit enabled, save its state on string
    if (autoFit.enabled) {
        s += QStringLiteral(";AF1:") + (autoFit.width ? QLatin1Char('T') : QLatin1Char('F')) + QLatin1Char(':') + (autoFit.height ? QLatin1Char('T') : QLatin1Char('F'));
    }
    return s;
}

bool DocumentViewport::isValid() const
{
    return pageNumber >= 0;
}

bool DocumentViewport::operator==(const DocumentViewport &other) const
{
    bool equal = (pageNumber == other.pageNumber) && (rePos.enabled == other.rePos.enabled) && (autoFit.enabled == other.autoFit.enabled);
    if (!equal) {
        return false;
    }
    if (rePos.enabled && ((rePos.normalizedX != other.rePos.normalizedX) || (rePos.normalizedY != other.rePos.normalizedY) || rePos.pos != other.rePos.pos)) {
        return false;
    }
    if (autoFit.enabled && ((autoFit.width != other.autoFit.width) || (autoFit.height != other.autoFit.height))) {
        return false;
    }
    return true;
}

bool DocumentViewport::operator<(const DocumentViewport &other) const
{
    // TODO: Check autoFit and Position

    if (pageNumber != other.pageNumber) {
        return pageNumber < other.pageNumber;
    }

    if (!rePos.enabled && other.rePos.enabled) {
        return true;
    }

    if (!other.rePos.enabled) {
        return false;
    }

    if (rePos.normalizedY != other.rePos.normalizedY) {
        return rePos.normalizedY < other.rePos.normalizedY;
    }

    return rePos.normalizedX < other.rePos.normalizedX;
}

/** DocumentInfo **/

DocumentInfo::DocumentInfo()
    : d(new DocumentInfoPrivate())
{
}

DocumentInfo::DocumentInfo(const DocumentInfo &info)
    : d(new DocumentInfoPrivate())
{
    *this = info;
}

DocumentInfo &DocumentInfo::operator=(const DocumentInfo &info)
{
    if (this != &info) {
        d->values = info.d->values;
        d->titles = info.d->titles;
    }
    return *this;
}

DocumentInfo::~DocumentInfo()
{
    delete d;
}

void DocumentInfo::set(const QString &key, const QString &value, const QString &title)
{
    d->values[key] = value;
    d->titles[key] = title;
}

void DocumentInfo::set(Key key, const QString &value)
{
    d->values[getKeyString(key)] = value;
}

QStringList DocumentInfo::keys() const
{
    return d->values.keys();
}

QString DocumentInfo::get(Key key) const
{
    return get(getKeyString(key));
}

QString DocumentInfo::get(const QString &key) const
{
    return d->values[key];
}

QString DocumentInfo::getKeyString(Key key) // const
{
    switch (key) {
    case Title:
        return QStringLiteral("title");
        break;
    case Subject:
        return QStringLiteral("subject");
        break;
    case Description:
        return QStringLiteral("description");
        break;
    case Author:
        return QStringLiteral("author");
        break;
    case Creator:
        return QStringLiteral("creator");
        break;
    case Producer:
        return QStringLiteral("producer");
        break;
    case Copyright:
        return QStringLiteral("copyright");
        break;
    case Pages:
        return QStringLiteral("pages");
        break;
    case CreationDate:
        return QStringLiteral("creationDate");
        break;
    case ModificationDate:
        return QStringLiteral("modificationDate");
        break;
    case MimeType:
        return QStringLiteral("mimeType");
        break;
    case Category:
        return QStringLiteral("category");
        break;
    case Keywords:
        return QStringLiteral("keywords");
        break;
    case FilePath:
        return QStringLiteral("filePath");
        break;
    case DocumentSize:
        return QStringLiteral("documentSize");
        break;
    case PagesSize:
        return QStringLiteral("pageSize");
        break;
    default:
        qCWarning(OkularCoreDebug) << "Unknown" << key;
        return QString();
        break;
    }
}

DocumentInfo::Key DocumentInfo::getKeyFromString(const QString &key) // const
{
    if (key == QLatin1String("title")) {
        return Title;
    } else if (key == QLatin1String("subject")) {
        return Subject;
    } else if (key == QLatin1String("description")) {
        return Description;
    } else if (key == QLatin1String("author")) {
        return Author;
    } else if (key == QLatin1String("creator")) {
        return Creator;
    } else if (key == QLatin1String("producer")) {
        return Producer;
    } else if (key == QLatin1String("copyright")) {
        return Copyright;
    } else if (key == QLatin1String("pages")) {
        return Pages;
    } else if (key == QLatin1String("creationDate")) {
        return CreationDate;
    } else if (key == QLatin1String("modificationDate")) {
        return ModificationDate;
    } else if (key == QLatin1String("mimeType")) {
        return MimeType;
    } else if (key == QLatin1String("category")) {
        return Category;
    } else if (key == QLatin1String("keywords")) {
        return Keywords;
    } else if (key == QLatin1String("filePath")) {
        return FilePath;
    } else if (key == QLatin1String("documentSize")) {
        return DocumentSize;
    } else if (key == QLatin1String("pageSize")) {
        return PagesSize;
    } else {
        return Invalid;
    }
}

QString DocumentInfo::getKeyTitle(Key key) // const
{
    switch (key) {
    case Title:
        return i18n("Title");
        break;
    case Subject:
        return i18n("Subject");
        break;
    case Description:
        return i18n("Description");
        break;
    case Author:
        return i18n("Author");
        break;
    case Creator:
        return i18n("Creator");
        break;
    case Producer:
        return i18n("Producer");
        break;
    case Copyright:
        return i18n("Copyright");
        break;
    case Pages:
        return i18n("Pages");
        break;
    case CreationDate:
        return i18n("Created");
        break;
    case ModificationDate:
        return i18n("Modified");
        break;
    case MimeType:
        return i18n("MIME Type");
        break;
    case Category:
        return i18n("Category");
        break;
    case Keywords:
        return i18n("Keywords");
        break;
    case FilePath:
        return i18n("File Path");
        break;
    case DocumentSize:
        return i18n("File Size");
        break;
    case PagesSize:
        return i18n("Page Size");
        break;
    default:
        return QString();
        break;
    }
}

QString DocumentInfo::getKeyTitle(const QString &key) const
{
    QString title = getKeyTitle(getKeyFromString(key));
    if (title.isEmpty()) {
        title = d->titles[key];
    }
    return title;
}

/** DocumentSynopsis **/

DocumentSynopsis::DocumentSynopsis()
    : QDomDocument(QStringLiteral("DocumentSynopsis"))
{
    // void implementation, only subclassed for naming
}

DocumentSynopsis::DocumentSynopsis(const QDomDocument &document)
    : QDomDocument(document)
{
}

/** EmbeddedFile **/

EmbeddedFile::EmbeddedFile()
{
}

EmbeddedFile::~EmbeddedFile()
{
}

VisiblePageRect::VisiblePageRect(int page, const NormalizedRect &rectangle)
    : pageNumber(page)
    , rect(rectangle)
{
}

/** NewSignatureData **/

struct Okular::NewSignatureDataPrivate {
    NewSignatureDataPrivate() = default;

    QString certNickname;
    QString certSubjectCommonName;
    QString password;
    QString documentPassword;
    QString location;
    QString reason;
    QString backgroundImagePath;
    double fontSize = 10;
    double leftFontSize = 20;
    int page = -1;
    NormalizedRect boundingRectangle;
    CertificateInfo::SMimeSignatureType requestedType = CertificateInfo::SMimeSignatureType::none;
};

NewSignatureData::NewSignatureData()
    : d(new NewSignatureDataPrivate())
{
}

NewSignatureData::~NewSignatureData()
{
    delete d;
}

QString NewSignatureData::certNickname() const
{
    return d->certNickname;
}

void NewSignatureData::setCertNickname(const QString &certNickname)
{
    d->certNickname = certNickname;
}

QString NewSignatureData::certSubjectCommonName() const
{
    return d->certSubjectCommonName;
}

void NewSignatureData::setCertSubjectCommonName(const QString &certSubjectCommonName)
{
    d->certSubjectCommonName = certSubjectCommonName;
}

QString NewSignatureData::password() const
{
    return d->password;
}

void NewSignatureData::setPassword(const QString &password)
{
    d->password = password;
}

void NewSignatureData::setRequestedSignatureType(CertificateInfo::SMimeSignatureType type)
{
    d->requestedType = type;
}

CertificateInfo::SMimeSignatureType NewSignatureData::requestedSignatureType() const
{
    return d->requestedType;
}

int NewSignatureData::page() const
{
    return d->page;
}

void NewSignatureData::setPage(int page)
{
    d->page = page;
}

NormalizedRect NewSignatureData::boundingRectangle() const
{
    return d->boundingRectangle;
}

void NewSignatureData::setBoundingRectangle(const NormalizedRect &rect)
{
    d->boundingRectangle = rect;
}

QString NewSignatureData::documentPassword() const
{
    return d->documentPassword;
}

void NewSignatureData::setDocumentPassword(const QString &password)
{
    d->documentPassword = password;
}

QString NewSignatureData::location() const
{
    return d->location;
}

void NewSignatureData::setLocation(const QString &location)
{
    d->location = location;
}

QString NewSignatureData::reason() const
{
    return d->reason;
}

void NewSignatureData::setReason(const QString &reason)
{
    d->reason = reason;
}

QString Okular::NewSignatureData::backgroundImagePath() const
{
    return d->backgroundImagePath;
}

void Okular::NewSignatureData::setBackgroundImagePath(const QString &path)
{
    d->backgroundImagePath = path;
}

double Okular::NewSignatureData::fontSize() const
{
    return d->fontSize;
}

void Okular::NewSignatureData::setFontSize(double fontSize)
{
    d->fontSize = fontSize;
}

double Okular::NewSignatureData::leftFontSize() const
{
    return d->leftFontSize;
}

void Okular::NewSignatureData::setLeftFontSize(double fontSize)
{
    d->leftFontSize = fontSize;
}

#undef foreachObserver
#undef foreachObserverD

#include "document.moc"
#include "moc_document.cpp"
