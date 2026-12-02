#include "pdfcompressiondialog.h"
#include "core/printjob.h"
/*
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2002 Chris Cheney <ccheney@cheney.cx>
    SPDX-FileCopyrightText: 2002 Malcolm Hunter <malcolm.hunter@gmx.co.uk>
    SPDX-FileCopyrightText: 2003-2004 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Daniel Molkentin <molkentin@kde.org>
    SPDX-FileCopyrightText: 2003 Andy Goossens <andygoossens@telenet.be>
    SPDX-FileCopyrightText: 2003 Dirk Mueller <mueller@kde.org>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2004 Dominique Devriese <devriese@kde.org>
    SPDX-FileCopyrightText: 2004 Christoph Cullmann <crossfire@babylon2k.de>
    SPDX-FileCopyrightText: 2004 Henrique Pinto <stampede@coltec.ufmg.br>
    SPDX-FileCopyrightText: 2004 Waldo Bastian <bastian@kde.org>
    SPDX-FileCopyrightText: 2004-2008 Albert Astals Cid <aacid@kde.org>
    SPDX-FileCopyrightText: 2004 Antti Markus <antti.markus@starman.ee>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "part.h"

#include "config-okular.h"
#include "latexrenderer.h"
#include "mengsheeprintdialog.h"
#include "imageexportdialog.h"
#include "flattenedpdfexportdialog.h"

// qt/kde includes
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDir>
#include <QProcess>
#if HAVE_DBUS
#include <QDBusConnection>
#endif // HAVE_DBUS
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QSignalBlocker>
#include <QUuid>
#include <limits>
#include <QJsonArray>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeDatabase>
#include <QPainter>
#include <QPageRanges>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryFile>
#include "closedtemporarypdffile.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <QTimer>
#include <QToolButton>
#include <QUndoCommand>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <memory>
#include <optional>

#include <KAboutPluginDialog>
#include <KActionCollection>
#include <KActionMenu>
#include <KSelectAction>
#include <KBookmarkAction>
#include <KColorSchemeManager>
#include <KColorSchemeMenu>
#include <KCompressionDevice>
#include <KConfigGroup>
#include <KDirWatch>
#include <KFilterBase>
#include <KHamburgerMenu>
#include <KIO/FileCopyJob>
#include <KIO/Global>
#include <KIO/OpenFileManagerWindowJob>
#include <KIO/StatJob>
#include <KJobWidgets>
#include <KMainWindow>
#include <KMessageBox>
#include <KParts/GUIActivateEvent>
#include <KPasswordDialog>
#include <KPluginMetaData>
#include <KSharedConfig>
#include <KSharedDataCache>
#include <KStandardShortcut>
#include <KToggleAction>
#include <KToggleFullScreenAction>
#include <KToolBar>
#if HAVE_KWALLET
#include <KWallet>
#endif
#include <KXMLGUIClient>
#include <KXMLGUIFactory>

#if HAVE_PURPOSE
#include <Purpose/AlternativesModel>
#include <Purpose/Menu>
#endif

// local includes
#include "aboutdata.h"
#include "annotationpopup.h"
#include "bookmarklist.h"
#include "core/action.h"
#include "core/annotations.h"
#include "core/bookmarkmanager.h"
#include "core/document_p.h"
#include "core/form.h"
#include "core/generator.h"
#include "aipageanalysis.h"
#include "aichat.h"
#include "glmocrsettings.h"
#include "aiservicesettings.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include "core/numberedcalloutgeometry_p.h"
#include "core/page.h"
#include "core/printoptionswidget.h"
#include "documentworkspace.h"
#include "drawingtoolactions.h"
#include "embeddedfilesdialog.h"
#include "extensions.h"
#include "fileprinterpreview.h"
#include "findbar.h"
#include "aibridge.h"
#include "gui/signatureguiutils.h"
#include "gui/toolbarbuttonheight.h"
#include "layers.h"
#include "minibar.h"
#include "okmenutitle.h"
#include "pagesizelabel.h"
#include "pageview.h"
#include "pageviewannotator.h"
#include "preferencesdialog.h"
#include "presentationwidget.h"
#include "propertiesdialog.h"
#include "searchwidget.h"
#include "settings.h"
#include "side_reviews.h"
#include "sidebar.h"
#include "signaturepanel.h"
#include "templatenoteutils.h"
#include "thumbnaillist.h"
#include "toc.h"

#include <memory>
#include <type_traits>

namespace
{
class ModeToolsSpacerAction final : public QWidgetAction
{
public:
    using QWidgetAction::QWidgetAction;
protected:
    QWidget *createWidget(QWidget *parent) override
    {
        auto *spacer = new QWidget(parent);
        spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        return spacer;
    }
};
}

#ifdef OKULAR_KEEP_FILE_OPEN
class FileKeeper
{
public:
    FileKeeper()
        : m_handle(nullptr)
    {
    }

    ~FileKeeper()
    {
    }

    void open(const QString &path)
    {
        if (!m_handle)
            m_handle = std::fopen(QFile::encodeName(path).constData(), "r");
    }

    void close()
    {
        if (m_handle) {
            int ret = std::fclose(m_handle);
            Q_UNUSED(ret)
            m_handle = nullptr;
        }
    }

    QTemporaryFile *copyToTemporary() const
    {
        if (!m_handle)
            return nullptr;

        QTemporaryFile *retFile = new QTemporaryFile;
        retFile->open();

        std::rewind(m_handle);
        do {
            int c = std::fgetc(m_handle);
            if (c == EOF)
                break;
            if (!retFile->putChar((char)c))
                break;
        } while (!feof(m_handle));

        retFile->flush();

        return retFile;
    }

private:
    std::FILE *m_handle;
};
#endif

K_PLUGIN_FACTORY_WITH_JSON(OkularPartFactory, "okular_part.json", registerPlugin<Okular::Part>();)

static std::optional<bool> askWhetherToResolveDestinationConflicts(QWidget *parent)
{
    const KMessageBox::ButtonCode choice =
        KMessageBox::questionTwoActionsCancel(parent,
                                              i18n("The copied page may contain named destinations that already exist in this document.\n\n"
                                                   "Add a suffix to give the copied destinations their own names and update matching links, or keep the original names as they are. All links are retained in either mode."),
                                              i18n("Named Destination Conflicts"),
                                              KGuiItem(i18nc("@action:button", "Add Suffixes"), QStringLiteral("edit-rename")),
                                              KGuiItem(i18nc("@action:button", "Keep Names As Is"), QStringLiteral("insert-link")));
    if (choice == KMessageBox::Cancel) {
        return std::nullopt;
    }
    return choice == KMessageBox::PrimaryAction;
}

static QAction *actionForExportFormat(const Okular::ExportFormat &format, QObject *parent = Q_NULLPTR)
{
    QAction *act = new QAction(format.description(), parent);
    if (!format.icon().isNull()) {
        act->setIcon(format.icon());
    }
    return act;
}

static KCompressionDevice::CompressionType compressionTypeFor(const QString &mime_to_check)
{
    // The compressedMimeMap is here in case you have a very old shared mime database
    // that doesn't have inheritance info for things like gzeps, etc
    // Otherwise the "is()" calls below are just good enough
    static QHash<QString, KCompressionDevice::CompressionType> compressedMimeMap;
    static bool supportBzip = false;
    static bool supportXz = false;
    static bool supportZstd = false;

    const QString app_gzip(QStringLiteral("application/x-gzip"));
    const QString app_bzip(QStringLiteral("application/x-bzip"));
    const QString app_xz(QStringLiteral("application/x-xz"));
    const QString app_zstd(QStringLiteral("application/zstd"));
    if (compressedMimeMap.isEmpty()) {
        std::unique_ptr<KFilterBase> f;
        compressedMimeMap[QStringLiteral("image/x-gzeps")] = KCompressionDevice::GZip;
        // check we can read bzip2-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::BZip2));
        if (f.get()) {
            supportBzip = true;
            compressedMimeMap[QStringLiteral("application/x-bzpdf")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("application/x-bzpostscript")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("application/x-bzdvi")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("image/x-bzeps")] = KCompressionDevice::BZip2;
        }
        // check if we can read XZ-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::Xz));
        if (f.get()) {
            supportXz = true;
        }
        // check if we can read zstd-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::Zstd));
        if (f.get()) {
            supportZstd = true;
        }
    }
    QHash<QString, KCompressionDevice::CompressionType>::const_iterator it = compressedMimeMap.constFind(mime_to_check);
    if (it != compressedMimeMap.constEnd()) {
        return it.value();
    }

    QMimeDatabase db;
    QMimeType mime = db.mimeTypeForName(mime_to_check);
    if (mime.isValid()) {
        if (mime.inherits(app_gzip)) {
            return KCompressionDevice::GZip;
        } else if (supportBzip && mime.inherits(app_bzip)) {
            return KCompressionDevice::BZip2;
        } else if (supportXz && mime.inherits(app_xz)) {
            return KCompressionDevice::Xz;
        } else if (supportZstd && mime.inherits(app_zstd)) {
            return KCompressionDevice::Zstd;
        }
    }

    return KCompressionDevice::None;
}

static Okular::EmbedMode detectEmbedMode(QWidget *parentWidget, QObject *parent, const QVariantList &args)
{
    Q_UNUSED(parentWidget);

    if (parent && (parent->objectName().startsWith(QLatin1String("okular::Shell")) || parent->objectName().startsWith(QLatin1String("okular/okular__Shell")))) {
        return Okular::NativeShellMode;
    }

    for (const QVariant &arg : args) {
        if (arg.metaType().id() == QMetaType::QString) {
            if (arg.toString() == QLatin1String("Print/Preview")) {
                return Okular::PrintPreviewMode;
            } else if (arg.toString() == QLatin1String("ViewerWidget")) {
                return Okular::ViewerWidgetMode;
            }
        }
    }

    return Okular::UnknownEmbedMode;
}

static QString detectConfigFileName(const QVariantList &args)
{
    for (const QVariant &arg : args) {
        if (arg.metaType().id() == QMetaType::QString) {
            QString argString = arg.toString();
            int separatorIndex = argString.indexOf(QStringLiteral("="));
            if (separatorIndex >= 0 && argString.left(separatorIndex) == QLatin1String("ConfigFileName")) {
                return argString.mid(separatorIndex + 1);
            }
        }
    }

    return QString();
}

#undef OKULAR_KEEP_FILE_OPEN

#ifdef OKULAR_KEEP_FILE_OPEN
static bool keepFileOpen()
{
    static bool keep_file_open = !qgetenv("OKULAR_NO_KEEP_FILE_OPEN").toInt();
    return keep_file_open;
}
#endif

int Okular::Part::numberOfParts = 0;

namespace Okular
{
Part::Part(QObject *parent, const QVariantList &args)
    : KParts::ReadWritePart(parent)
    , m_tempfile(nullptr)
    , isDocumentArchive(false)
    , m_documentOpenWithPassword(false)
    , m_swapInsteadOfOpening(false)
    , m_tocEnabled(false)
    , m_isReloading(false)
    , m_fileWasRemoved(false)
    , m_showMenuBarAction(nullptr)
    , m_showFullScreenAction(nullptr)
    , m_cliPresentation(false)
    , m_cliPrint(false)
    , m_cliPrintAndExit(false)
    , m_embedMode(detectEmbedMode(widget(), parent, args))
    , m_generatorGuiClient(nullptr)
    , m_keeper(nullptr)
{
    // make sure that the component name is okular otherwise the XMLGUI .rc files are not found
    // when this part is used in an application other than okular (e.g. unit tests)
    setComponentName(QStringLiteral("okular"), QString());
    m_aiDocumentId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    setupConfigSkeleton(args);
    m_latexStemtexProfileName = Okular::Settings::latexStemtexProfileName();
    m_latexStemtexTexmfRoot = Okular::Settings::latexStemtexTexmfRoot();
    GuiUtils::LatexRenderer::prewarm();

#if HAVE_DBUS
    numberOfParts++;
    if (numberOfParts == 1) {
        m_registerDbusName = QStringLiteral("/okular");
    } else {
        m_registerDbusName = QStringLiteral("/okular%1").arg(numberOfParts);
    }
    QDBusConnection::sessionBus().registerObject(m_registerDbusName, this, QDBusConnection::ExportScriptableSlots);
#endif // HAVE_DBUS

    // connect the started signal to tell the job the mimetypes we like,
    // and get some more information from it
    connect(this, &KParts::ReadOnlyPart::started, this, &Part::slotJobStarted);

    // connect the completed signal so we can put the window caption when loading remote files
    connect(this, &Part::completed, this, &Part::setWindowTitleFromDocument);
    connect(this, &KParts::ReadOnlyPart::canceled, this, &Part::loadCancelled);

    // create browser extension (for printing when embedded into browser)
    m_bExtension = new BrowserExtension(this);

    const QStringList iconDirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("mengshee/pics"), QStandardPaths::LocateDirectory);
    QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() << iconDirs);

    m_sidebar = new Sidebar(widget());
    setWidget(m_sidebar);
    connect(m_sidebar, &Sidebar::urlsDropped, this, &Part::handleDroppedUrls);

    // build the document
    m_document = new Okular::Document(widget());
    connect(m_document, &Document::linkFind, this, &Part::slotFind);
    connect(m_document, &Document::linkGoToPage, this, &Part::slotGoToPage);
    connect(m_document, &Document::linkPresentation, this, &Part::slotShowPresentation);
    connect(m_document, &Document::linkEndPresentation, this, &Part::slotHidePresentation);
    connect(m_document, &Document::openUrl, this, &Part::openUrlFromDocument);
    connect(m_document->bookmarkManager(), &BookmarkManager::openUrl, this, &Part::openUrlFromBookmarks);
    connect(m_document, &Document::close, this, &Part::close);
    connect(m_document, &Document::requestPrint, this, &Part::slotPrint);
    connect(m_document, &Document::requestSaveAs, this, [this] { slotSaveFileAs(); });
    connect(m_document, &Document::undoHistoryCleanChanged, this, [this](bool clean) {
        setModified(!clean);
        setWindowTitleFromDocument();
    });

    if (parent && parent->metaObject()->indexOfSlot(QMetaObject::normalizedSignature("slotQuit()").constData()) != -1) {
        connect(m_document, SIGNAL(quit()), parent, SLOT(slotQuit())); // clazy:exclude=old-style-connect
    } else {
        connect(m_document, &Document::quit, this, &Part::cannotQuit);
    }
    // widgets: ^searchbar (toolbar containing label and SearchWidget)
    //      m_searchToolBar = new KToolBar( parentWidget, "searchBar" );
    //      m_searchToolBar->boxLayout()->setSpacing( KDialog::spacingHint() );
    //      QLabel * sLabel = new QLabel( i18n( "&Search:" ), m_searchToolBar, "kde toolbar widget" );
    //      m_searchWidget = new SearchWidget( m_searchToolBar, m_document );
    //      sLabel->setBuddy( m_searchWidget );
    //      m_searchToolBar->setStretchableWidget( m_searchWidget );

    // [left toolbox optional item: Table of Contents] | []
    m_toc = new TOC(nullptr, m_document);
    connect(m_toc.data(), &TOC::hasTOC, this, &Part::enableTOC);
    connect(m_toc.data(), &TOC::rightClick, this, &Part::slotShowTOCMenu);

    // [left toolbox optional item: Layers] | []
    m_layers = new Layers(nullptr, m_document);
    connect(m_layers.data(), &Layers::hasLayers, this, &Part::enableLayers);

    // [left toolbox: Thumbnails and Bookmarks] | []
    QWidget *thumbsBox = new ThumbnailsBox(nullptr);
    thumbsBox->layout()->setSpacing(6);
    m_searchWidget = new SearchWidget(thumbsBox, m_document);
    thumbsBox->layout()->addWidget(m_searchWidget);
    m_thumbnailList = new ThumbnailList(thumbsBox, m_document);
    thumbsBox->layout()->addWidget(m_thumbnailList);
    m_thumbnailController = new ThumbnailController(thumbsBox, m_thumbnailList);
    thumbsBox->layout()->addWidget(m_thumbnailController);
    connect(m_thumbnailList.data(), &ThumbnailList::rightClick, this, &Part::slotShowMenu);
    connect(m_thumbnailList.data(), &ThumbnailList::pageMoveRequested, this, &Part::movePageFromThumbnail);
    m_sidebar->addItem(thumbsBox, QIcon::fromTheme(QStringLiteral("view-preview")), i18n("Thumbnails"));

    m_sidebar->setCurrentItem(thumbsBox);

    // [left toolbox: Reviews] | []
    m_reviewsWidget = new Reviews(nullptr, m_document);
    m_sidebar->addItem(m_reviewsWidget, QIcon::fromTheme(QStringLiteral("draw-freehand")), i18n("Annotations"));

    // [left toolbox: Bookmarks] | []
    m_bookmarkList = new BookmarkList(m_document, nullptr);
    m_sidebar->addItem(m_bookmarkList, QIcon::fromTheme(QStringLiteral("bookmarks")), i18n("Bookmarks"));

    // [left toolbox optional item: Signature Panel] | []
    m_signaturePanel = new SignaturePanel(m_document, nullptr);
    connect(m_signaturePanel.data(), &SignaturePanel::documentHasSignatures, this, &Part::enableSidebarSignaturesItem);

    // widgets: [../miniBarContainer] | []
#ifdef OKULAR_ENABLE_MINIBAR
    QWidget *miniBarContainer = new QWidget(nullptr);
    m_sidebar->setBottomWidget(miniBarContainer);
    QVBoxLayout *miniBarLayout = new QVBoxLayout(miniBarContainer);
    miniBarLayout->setContentsMargins(0, 0, 0, 0);
    // widgets: [../[spacer/..]] | []
    miniBarLayout->addItem(new QSpacerItem(6, 6, QSizePolicy::Fixed, QSizePolicy::Fixed));
    // widgets: [../[../MiniBar]] | []
    QFrame *bevelContainer = new QFrame(miniBarContainer);
    bevelContainer->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
    QVBoxLayout *bevelContainerLayout = new QVBoxLayout(bevelContainer);
    bevelContainerLayout->setContentsMargins(4, 4, 4, 4);
    m_progressWidget = new ProgressWidget(bevelContainer, m_document);
    bevelContainerLayout->addWidget(m_progressWidget);
    miniBarLayout->addWidget(bevelContainer);
    miniBarLayout->addItem(new QSpacerItem(6, 6, QSizePolicy::Fixed, QSizePolicy::Fixed));
#endif

    // widgets: [] | [right 'pageView']
    QWidget *rightContainer = new QWidget(nullptr);
    m_sidebar->setMainWidget(rightContainer);
    QVBoxLayout *rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    //	KToolBar * rtb = new KToolBar( rightContainer, "mainToolBarSS" );
    //	rightLayout->addWidget( rtb );
    m_migrationMessage = new KMessageWidget(rightContainer);
    m_migrationMessage->setVisible(false);
    m_migrationMessage->setWordWrap(true);
    m_migrationMessage->setMessageType(KMessageWidget::Warning);
    m_migrationMessage->setPosition(KMessageWidget::Position::Header);
    m_migrationMessage->setText(
        i18n("This document contains annotations or form data that were saved internally by a previous Okular version. Internal storage is <b>no longer supported</b>.<br/>Please save to a file in order to move them if you want to continue "
             "to edit the document."));
    rightLayout->addWidget(m_migrationMessage);
    m_topMessage = new KMessageWidget(rightContainer);
    m_topMessage->setVisible(false);
    m_topMessage->setWordWrap(true);
    m_topMessage->setMessageType(KMessageWidget::Information);
    m_topMessage->setPosition(KMessageWidget::Position::Header);
    m_topMessage->setText(i18n("This document has embedded files. <a href=\"okular:/embeddedfiles\">Click here to see them</a> or go to File -> Embedded Files."));
    m_topMessage->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
    connect(m_topMessage, &KMessageWidget::linkActivated, this, &Part::slotShowEmbeddedFiles);
    rightLayout->addWidget(m_topMessage);
    m_formsMessage = new KMessageWidget(rightContainer);
    m_formsMessage->setVisible(false);
    m_formsMessage->setWordWrap(true);
    m_formsMessage->setMessageType(KMessageWidget::Information);
    m_formsMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_formsMessage);
    m_infoMessage = new KMessageWidget(rightContainer);
    m_infoMessage->setVisible(false);
    m_infoMessage->setWordWrap(true);
    m_infoMessage->setMessageType(KMessageWidget::Information);
    m_infoMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_infoMessage);
    m_infoTimer = new QTimer();
    m_infoTimer->setSingleShot(true);
    connect(m_infoTimer, &QTimer::timeout, m_infoMessage, &KMessageWidget::animatedHide);
    m_printMightDifferMessage = new KMessageWidget(rightContainer);
    m_printMightDifferMessage->setVisible(false);
    m_printMightDifferMessage->setWordWrap(true);
    m_printMightDifferMessage->setPosition(KMessageWidget::Position::Header);
    m_printMightDifferMessage->setText(
        i18nc("This is a normal pdf feature, but can be abused by hostile parties", "This document has elements that might be hidden or shown differently when printed. For important documents, please verify both."));
    rightLayout->addWidget(m_printMightDifferMessage);
    m_signatureMessage = new KMessageWidget(rightContainer);
    m_signatureMessage->setVisible(false);
    m_signatureMessage->setWordWrap(true);
    m_signatureMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_signatureMessage);
#if HAVE_NEW_SIGNATURE_API
    m_signatureInProgressMessage = new KMessageWidget(rightContainer);
    m_signatureInProgressMessage->setCloseButtonVisible(false);
    m_signatureInProgressMessage->setVisible(false);
    m_signatureInProgressMessage->setWordWrap(true);
    m_signatureInProgressMessage->setText(i18n("Signing in progress. You can adjust the position and size of the signature"));
    m_signatureInProgressMessage->setPosition(KMessageWidget::Position::Header);
    QAction *finishSigningAction = new QAction(QIcon::fromTheme(QStringLiteral("dialog-ok-apply")), i18nc("@action:button finish the signing process", "Finish Signing"), this);
    connect(finishSigningAction, &QAction::triggered, this, &Part::finishSigning);
    m_signatureInProgressMessage->addAction(finishSigningAction);
    rightLayout->addWidget(m_signatureInProgressMessage);
#endif
    m_pageView = new PageView(rightContainer, m_document);
    m_pageView->setWorkspaceMainView(true);
    m_workspaceActionOwner = m_pageView;
    m_workspaceActionView = m_pageView;
    rightContainer->setFocusProxy(m_pageView);
    QMetaObject::invokeMethod(m_pageView, "setFocus", Qt::QueuedConnection); // usability setting
    //    m_splitter->setFocusProxy(m_pageView);
    connect(m_document, &Document::error, this, &Part::errorMessage);
    connect(m_document, &Document::warning, this, &Part::warningMessage);
    connect(m_document, &Document::notice, this, &Part::noticeMessage);
    connect(m_document, &Document::sourceReferenceActivated, this, &Part::slotHandleActivatedSourceReference);
    m_documentWorkspace = new DocumentWorkspace(m_pageView, i18nc("@title:frame", "Document"), rightContainer);
    rightLayout->addWidget(m_documentWorkspace, 1);
    m_layers->setPageView(m_pageView);
    m_toc->setPageView(m_pageView);
    m_thumbnailList->setPageView(m_pageView);
    m_reviewsWidget->setPageView(m_pageView);
    m_bookmarkList->setPageView(m_pageView);
    m_signaturePanel->setPageView(m_pageView);
    m_findBar = new FindBar(m_document, rightContainer);
    m_findBar->setSearchView(m_pageView);
    rightLayout->addWidget(m_findBar);
    // The chat window is this application's own window; it talks to the
    // reader over its standard input and output.
    m_aiBridge = new AiBridge(m_document, AiBridge::Sender(), this);
    m_aiBridge->setPathProvider([this] { return url().toLocalFile(); });
    m_aiBridge->setNavigator([this](const DocumentViewport &viewport) {
        if (PageView *view = workspaceActivePageView()) {
            view->goToDocumentTarget(viewport);
        }
    });
    connectWorkspacePageView(m_pageView);
    m_bottomBar = new QWidget(rightContainer);
    QHBoxLayout *bottomBarLayout = new QHBoxLayout(m_bottomBar);
    m_pageSizeLabel = new PageSizeLabel(m_bottomBar, m_document);
    m_pageSizeLabel->setPageView(m_pageView);
    bottomBarLayout->setContentsMargins(0, 0, 0, 0);
    bottomBarLayout->setSpacing(0);
    bottomBarLayout->addItem(new QSpacerItem(5, 5, QSizePolicy::Expanding, QSizePolicy::Minimum));
    m_miniBarLogic = new MiniBarLogic(this, m_document);
    m_miniBarLogic->setPageView(m_pageView);
    m_miniBar = new MiniBar(m_bottomBar, m_miniBarLogic);
    bottomBarLayout->addWidget(m_miniBar);
    bottomBarLayout->addWidget(m_pageSizeLabel);
    rightLayout->addWidget(m_bottomBar);

    m_pageNumberTool = new MiniBar(nullptr, m_miniBarLogic);

    connect(m_findBar, &FindBar::forwardKeyPressEvent, this, [this](QKeyEvent *event) {
        if (PageView *view = workspaceActivePageView()) {
            view->externalKeyPressEvent(event);
        }
    });
    connect(m_findBar, &FindBar::onCloseButtonPressed, this, [this]() {
        if (PageView *view = workspaceActivePageView()) {
            view->setFocus();
        }
    });
    connect(m_miniBar, &MiniBar::forwardKeyPressEvent, this, [this](QKeyEvent *event) {
        if (PageView *view = workspaceActivePageView()) {
            view->externalKeyPressEvent(event);
        }
    });
    connect(m_pageNumberTool, &MiniBar::forwardKeyPressEvent, this, [this](QKeyEvent *event) {
        if (PageView *view = workspaceActivePageView()) {
            view->externalKeyPressEvent(event);
        }
    });
    connect(m_reviewsWidget.data(), &Reviews::openAnnotationWindow, this, [this](Okular::Annotation *annotation, int pageNumber) {
        if (PageView *view = workspaceActivePageView()) {
            view->openAnnotationWindow(annotation, pageNumber);
        }
    });

    // add document observers
    m_document->addObserver(this);
    m_document->addObserver(m_thumbnailList);
    m_document->addObserver(m_pageView);
    m_document->registerView(m_pageView);
    m_document->addObserver(m_toc);
    m_document->addObserver(m_miniBarLogic);
#ifdef OKULAR_ENABLE_MINIBAR
    m_document->addObserver(m_progressWidget);
#endif
    m_document->addObserver(m_reviewsWidget);
    m_document->addObserver(m_pageSizeLabel);
    m_document->addObserver(m_bookmarkList);
    m_document->addObserver(m_signaturePanel);

    connect(m_documentWorkspace, &DocumentWorkspace::auxiliaryFrameRequested, this, [this](PageView *sourceView, const DocumentViewport &target, const QString &title) {
        openAuxiliaryView(sourceView, target, title);
    });

    connect(m_documentWorkspace, &DocumentWorkspace::mainViewChanged, this, [this](PageView *oldMainView, PageView *newMainView) {
        if (!oldMainView || !newMainView) {
            return;
        }
        // Demoting the old main view first makes both frames session observers.
        // setWorkspaceMainView(true) can then atomically install the promoted
        // frame's complete navigation history as the default state without
        // sending it a fabricated page-closing/page-opening transition.
        oldMainView->setWorkspaceMainView(false);
        newMainView->setWorkspaceMainView(true);
        m_pageView = newMainView;
        if (QWidget *rightContainer = m_documentWorkspace->parentWidget()) {
            rightContainer->setFocusProxy(newMainView);
        }
        updateWorkspacePageViews();
        m_toc->setPageView(newMainView);
        m_thumbnailList->setPageView(newMainView);
        m_reviewsWidget->setPageView(newMainView);
        m_bookmarkList->setPageView(newMainView);
        m_pageSizeLabel->setPageView(newMainView);
        m_signaturePanel->setPageView(newMainView);
        m_findBar->setSearchView(workspaceActivePageView());
        m_miniBarLogic->setPageView(workspaceActivePageView());
        updateViewActions();
    });
    connect(m_documentWorkspace, &DocumentWorkspace::activeViewChanged, this, [this](PageView *view) {
        stopClickNumbering();
        m_documentWorkspace->mainView()->setWorkspaceActiveView(m_documentWorkspace->mainView() == view);
        for (PageView *workspaceView : m_documentWorkspace->auxiliaryViews()) {
            workspaceView->setWorkspaceActiveView(workspaceView == view);
        }
        if (PageViewAnnotator *annotator = view ? view->annotator() : nullptr) {
            annotator->setPageView(view);
        }
        m_findBar->setSearchView(view);
        m_miniBarLogic->setPageView(view);
        m_pageSizeLabel->setPageView(view);
        m_toc->setPageView(view);
        m_thumbnailList->setPageView(view);
        m_reviewsWidget->setPageView(view);
        m_bookmarkList->setPageView(view);
        m_signaturePanel->setPageView(view);
        routeWorkspacePageViewActions(view);
        updateViewActions();
        updatePageEditActions();
    });
    connect(m_documentWorkspace, &DocumentWorkspace::auxiliaryViewAboutToClose, this, [this](PageView *view) {
        PageView *fallback = m_documentWorkspace ? m_documentWorkspace->mainView() : m_pageView.data();
        if (workspaceActivePageView() == view) {
            m_findBar->setSearchView(fallback);
        }
        if (m_workspaceActionView == view) {
            routeWorkspacePageViewActions(fallback);
        }
        PageViewAnnotator *annotator = m_pageView ? m_pageView->annotator() : nullptr;
        if (annotator && annotator->pageView() == view) {
            annotator->detachAnnotation();
            annotator->setPageView(fallback);
        }
#if HAVE_NEW_SIGNATURE_API
        if (view->hasPendingSignature()) {
            view->cancelSigning();
        }
        if (m_signingPageView == view) {
            m_signingPageView = nullptr;
            m_signatureInProgressMessage->setVisible(false);
        }
#endif
        m_document->removeObserver(view);
        m_document->unregisterView(view);
        updateWorkspacePageViews();
    });

    connect(m_document->bookmarkManager(), &BookmarkManager::saved, this, &Part::slotRebuildBookmarkMenu);

    setupViewerActions();

    if (m_embedMode != ViewerWidgetMode) {
        setupActions();
    } else {
        setViewerShortcuts();
    }

    // document watcher and reloader
    m_watcher = new KDirWatch(this);
    connect(m_watcher, &KDirWatch::dirty, this, &Part::slotFileDirty);
    connect(m_watcher, &KDirWatch::created, this, &Part::slotFileDirty);
    connect(m_watcher, &KDirWatch::deleted, this, &Part::slotFileDirty);
    m_dirtyHandler = new QTimer(this);
    m_dirtyHandler->setSingleShot(true);
    connect(m_dirtyHandler, &QTimer::timeout, this, [this] { slotAttemptReload(); });

    m_maxRecentItems = Okular::Settings::maxRecentItems();

    slotNewConfig();

    // keep us informed when the user changes settings
    connect(Okular::Settings::self(), &KCoreConfigSkeleton::configChanged, this, &Part::slotNewConfig);

#if HAVE_SPEECH
    // [SPEECH] check for TTS presence and usability
    Okular::Settings::setUseTTS(true);
    Okular::Settings::self()->save();
#endif

    rebuildBookmarkMenu(false);

    if (m_embedMode == ViewerWidgetMode) {
        // set the XML-UI resource file for the viewer mode
        setXMLFile(QStringLiteral("part-viewermode.rc"));
    } else {
        // set our main XML-UI resource file
        setXMLFile(QStringLiteral("part.rc"));
    }

    m_pageView->setupBaseActions(actionCollection());

    m_sidebar->setSidebarVisibility(false);
    if (m_embedMode != PrintPreviewMode) {
        // now set up actions that are required for all remaining modes
        m_pageView->setupViewerActions(actionCollection());
        // and if we are not in viewer mode, we want the full GUI
        if (m_embedMode != ViewerWidgetMode) {
            unsetDummyMode();
        }
    }

    // ensure history actions are in the correct state
    updateViewActions();

    // also update the state of the actions in the page view
    m_pageView->updateActionState(false, false);
    updatePageEditActions();

    if (m_embedMode == NativeShellMode) {
        m_sidebar->setAutoFillBackground(false);
    }

#ifdef OKULAR_KEEP_FILE_OPEN
    m_keeper = new FileKeeper();
#endif
}

void Part::setupConfigSkeleton(const QVariantList &args)
{
    const QLatin1String configFileName("mengsheerc");

    // first, we check if a config file name has been specified
    QString configFilePath = detectConfigFileName(args);

    if (configFilePath.isEmpty()) {
        configFilePath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QLatin1Char('/') + configFileName;
    }

    KSharedConfigPtr config = KSharedConfig::openConfig(configFilePath);

    // Configuration update: SlidesTransitionsEnabled -> SlidesTransition = NoTransitions.
    // See https://invent.kde.org/graphics/okular/-/merge_requests/357
    KConfigGroup slidesConfigGroup = config.data()->group(QStringLiteral("Dlg Presentation"));
    if (slidesConfigGroup.readEntry<bool>("SlidesTransitionsEnabled", true) == false) {
        slidesConfigGroup.writeEntry("SlidesTransition", "NoTransitions");
    }
    slidesConfigGroup.deleteEntry("SlidesTransitionsEnabled");

    config.data()->sync();

    Okular::Settings::instance(config);
}

void Part::setupViewerActions()
{
    // ACTIONS
    KActionCollection *ac = actionCollection();

    m_openAuxiliaryView = ac->addAction(QStringLiteral("open_auxiliary_view"));
    m_openAuxiliaryView->setText(i18n("Open Current View in Auxiliary Frame"));
    m_openAuxiliaryView->setIconText(i18nc("@action:button", "Auxiliary"));
    m_openAuxiliaryView->setIcon(QIcon::fromTheme(QStringLiteral("view-right-new")));
    m_openAuxiliaryView->setPriority(QAction::LowPriority);
    m_openAuxiliaryView->setEnabled(false);
    connect(m_openAuxiliaryView, &QAction::triggered, this, [this] {
        PageView *sourceView = workspaceActivePageView();
        if (!sourceView || m_document->pages() == 0) {
            return;
        }
        const DocumentViewport target = sourceView->documentViewport();
        openAuxiliaryView(sourceView, target, i18nc("@title Auxiliary document frame", "Page %1", target.pageNumber + 1), false);
    });

    m_readByViews = ac->addAction(QStringLiteral("view_read_by_views"));
    m_readByViews->setText(i18n("Read by Views"));
    m_readByViews->setIcon(QIcon::fromTheme(QStringLiteral("view-pages-single")));
    m_readByViews->setCheckable(true);
    m_readByViews->setEnabled(false);
    m_readByViews->setToolTip(i18n("Display the defined Views as pages; turn off to read the original PDF pages"));
    connect(m_readByViews, &QAction::toggled, this, [this](bool enabled) {
        if (PageView *view = workspaceActivePageView()) {
            view->setReadingViewMode(enabled);
        }
        updateViewActions();
        updatePageEditActions();
    });

    // Page Traversal actions
    m_gotoPage = KStandardAction::gotoPage(this, SLOT(slotGoToPage()), ac);
    ac->setDefaultShortcuts(m_gotoPage, KStandardShortcut::gotoLine());
    // dirty way to activate gotopage when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::gotoPage, m_gotoPage, &QAction::trigger);
    connect(m_pageNumberTool.data(), &MiniBar::gotoPage, m_gotoPage, &QAction::trigger);

    m_prevPage = KStandardAction::prior(this, SLOT(slotPreviousPage()), ac);
    m_prevPage->setIconText(i18nc("Previous page", "Previous"));
    m_prevPage->setToolTip(i18n("Go back to the Previous Page"));
    m_prevPage->setWhatsThis(i18n("Moves to the previous page of the document"));
    ac->setDefaultShortcut(m_prevPage, QKeySequence());
    // dirty way to activate prev page when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::prevPage, m_prevPage, &QAction::trigger);
    connect(m_pageNumberTool.data(), &MiniBar::prevPage, m_prevPage, &QAction::trigger);
#ifdef OKULAR_ENABLE_MINIBAR
    connect(m_progressWidget.data(), &ProgressWidget::prevPage, m_prevPage, &QAction::trigger);
#endif

    m_nextPage = KStandardAction::next(this, SLOT(slotNextPage()), ac);
    m_nextPage->setIconText(i18nc("Next page", "Next"));
    m_nextPage->setToolTip(i18n("Advance to the Next Page"));
    m_nextPage->setWhatsThis(i18n("Moves to the next page of the document"));
    ac->setDefaultShortcut(m_nextPage, QKeySequence());
    // dirty way to activate next page when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::nextPage, m_nextPage, &QAction::trigger);
    connect(m_pageNumberTool.data(), &MiniBar::nextPage, m_nextPage, &QAction::trigger);
#ifdef OKULAR_ENABLE_MINIBAR
    connect(m_progressWidget.data(), &ProgressWidget::nextPage, m_nextPage, &QAction::trigger);
#endif

    m_beginningOfDocument = KStandardAction::firstPage(this, SLOT(slotGotoFirst()), ac);
    ac->addAction(QStringLiteral("first_page"), m_beginningOfDocument);
    m_beginningOfDocument->setText(i18n("Beginning of the document"));
    m_beginningOfDocument->setWhatsThis(i18n("Moves to the beginning of the document"));

    m_endOfDocument = KStandardAction::lastPage(this, SLOT(slotGotoLast()), ac);
    ac->addAction(QStringLiteral("last_page"), m_endOfDocument);
    m_endOfDocument->setText(i18n("End of the document"));
    m_endOfDocument->setWhatsThis(i18n("Moves to the end of the document"));

    // we do not want back and next in history in the dummy mode
    m_historyBack = nullptr;
    m_historyNext = nullptr;

    m_addBookmark = KStandardAction::addBookmark(this, SLOT(slotAddBookmark()), ac);
    m_addBookmarkText = m_addBookmark->text();
    m_addBookmarkIcon = m_addBookmark->icon();
    m_bookmarkList->setAddBookmarkAction(m_addBookmark);

    m_renameBookmark = ac->addAction(QStringLiteral("rename_bookmark"));
    m_renameBookmark->setText(i18n("Rename Bookmark"));
    m_renameBookmark->setIcon(QIcon::fromTheme(QStringLiteral("edit-rename")));
    m_renameBookmark->setWhatsThis(i18n("Rename the current bookmark"));
    connect(m_renameBookmark, &QAction::triggered, this, &Part::slotRenameCurrentViewportBookmark);

    m_prevBookmark = ac->addAction(QStringLiteral("previous_bookmark"));
    m_prevBookmark->setText(i18n("Previous Bookmark"));
    m_prevBookmark->setIcon(QIcon::fromTheme(QStringLiteral("go-up-search")));
    m_prevBookmark->setWhatsThis(i18n("Go to the previous bookmark"));
    connect(m_prevBookmark, &QAction::triggered, this, &Part::slotPreviousBookmark);

    m_nextBookmark = ac->addAction(QStringLiteral("next_bookmark"));
    m_nextBookmark->setText(i18n("Next Bookmark"));
    m_nextBookmark->setIcon(QIcon::fromTheme(QStringLiteral("go-down-search")));
    m_nextBookmark->setWhatsThis(i18n("Go to the next bookmark"));
    connect(m_nextBookmark, &QAction::triggered, this, &Part::slotNextBookmark);

    m_copy = nullptr;
    m_copyWithoutLineBreaks = nullptr;

    m_selectAll = nullptr;
    m_selectCurrentPage = nullptr;

    // Find and other actions
    m_find = KStandardAction::find(this, SLOT(slotShowFindBar()), ac);
    QList<QKeySequence> s = m_find->shortcuts();
    s.append(QKeySequence(Qt::Key_Slash));
    ac->setDefaultShortcuts(m_find, s);
    m_find->setEnabled(false);

    m_findNext = KStandardAction::findNext(this, SLOT(slotFindNext()), ac);
    m_findNext->setEnabled(false);

    m_findPrev = KStandardAction::findPrev(this, SLOT(slotFindPrev()), ac);
    m_findPrev->setEnabled(false);

    m_aiChatWindow = ac->addAction(QStringLiteral("ai_chat"), this, &Part::slotShowAiChatWindow);
    m_aiChatWindow->setText(i18n("AI &Chat Window…"));
    m_aiChatWindow->setIcon(QIcon::fromTheme(QStringLiteral("view-conversation-balloon")));
    m_aiChatWindow->setWhatsThis(i18n("Open the separate chat window that reads this document and can jump to pages"));
    ac->setDefaultShortcut(m_aiChatWindow, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_J));
    m_aiChatWindow->setEnabled(false);

    m_save = nullptr;
    m_saveAs = nullptr;
    m_openContainingFolder = nullptr;

    m_hamburgerMenuAction = nullptr;

    QAction *prefs = KStandardAction::preferences(this, SLOT(slotPreferences()), ac);
    if (m_embedMode == NativeShellMode) {
        prefs->setText(i18n("Configure Okular…"));
    } else {
        // TODO: improve this message
        prefs->setText(i18n("Configure Viewer…"));
    }

    m_printPreview = KStandardAction::printPreview(this, SLOT(slotPrintPreview()), ac);
    m_printPreview->setEnabled(false);

    m_showLeftPanel = nullptr;
    m_showBottomBar = nullptr;
    m_showSignaturePanel = nullptr;

    m_showProperties = ac->addAction(QStringLiteral("properties"));
    m_showProperties->setText(i18n("&Properties"));
    m_showProperties->setIcon(QIcon::fromTheme(QStringLiteral("document-properties")));
    ac->setDefaultShortcuts(m_showProperties, {QKeySequence(Qt::ALT | Qt::Key_Return)});
    connect(m_showProperties, &QAction::triggered, this, &Part::slotShowProperties);
    m_showProperties->setEnabled(false);

    m_showEmbeddedFiles = nullptr;
    m_showPresentation = nullptr;

    m_exportAs = nullptr;
    m_exportAsMenu = nullptr;
    m_exportAsText = nullptr;
    m_exportAsDocArchive = nullptr;

    m_pasteAnnotation = nullptr;

#if HAVE_PURPOSE
    m_share = nullptr;
    m_shareMenu = nullptr;
#endif

    m_presentationDrawingActions = nullptr;

    m_aboutBackend = ac->addAction(QStringLiteral("help_about_backend"));
    m_aboutBackend->setText(i18n("About Backend"));
    m_aboutBackend->setEnabled(false);
    connect(m_aboutBackend, &QAction::triggered, this, &Part::slotAboutBackend);

    QAction *reloadAction = ac->add<QAction>(QStringLiteral("file_reload"));
    reloadAction->setText(i18n("Reloa&d"));
    reloadAction->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    reloadAction->setWhatsThis(i18n("Reload the current document from disk."));
    connect(reloadAction, &QAction::triggered, this, &Part::slotReload);
    ac->setDefaultShortcuts(reloadAction, KStandardShortcut::reload());
    m_reload = reloadAction;

    m_compressPdf = ac->addAction(QStringLiteral("file_compress_pdf"));
    m_compressPdf->setText(i18n("Compress PDF..."));
    m_compressPdf->setEnabled(false);
    connect(m_compressPdf, &QAction::triggered, this, &Part::slotCompressPdf);

    m_combinePdfFiles = ac->addAction(QStringLiteral("file_combine_pdfs"));
    m_combinePdfFiles->setText(i18n("Combine PDF Files..."));
    m_combinePdfFiles->setIcon(QIcon::fromTheme(QStringLiteral("document-merge"), QIcon::fromTheme(QStringLiteral("document-import"))));
    m_combinePdfFiles->setEnabled(true);
    connect(m_combinePdfFiles, &QAction::triggered, this, &Part::slotCombinePdfFiles);

    m_appendPdfFile = ac->addAction(QStringLiteral("file_append_pdf"));
    m_appendPdfFile->setText(i18n("Append PDF File..."));
    m_appendPdfFile->setIcon(QIcon::fromTheme(QStringLiteral("document-import"), QIcon::fromTheme(QStringLiteral("document-open"))));
    m_appendPdfFile->setToolTip(i18n("Append all pages of another PDF to the end of this document"));
    m_appendPdfFile->setEnabled(false);
    connect(m_appendPdfFile, &QAction::triggered, this, &Part::slotAppendPdfFile);

    m_editOcrTextLayer = ac->addAction(QStringLiteral("advanced_edit_ocr_text"));
    m_editOcrTextLayer->setText(i18n("Edit OCR Text Layer"));
    m_editOcrTextLayer->setCheckable(true);
    m_editOcrTextLayer->setToolTip(i18n("Edit OCR text on the current page. Click a word to correct it; double-click blank space to add text. Clear a word to delete it. Turn this off to restore the PDF appearance."));
    m_editOcrTextLayer->setIcon(QIcon::fromTheme(QStringLiteral("document-edit")));
    m_editOcrTextLayer->setEnabled(false);
    m_editOcrTextLayer->setVisible(false);
    connect(m_editOcrTextLayer, &QAction::triggered, this, &Part::editOcrTextLayer);

    m_recognizeContent = ac->addAction(QStringLiteral("recognize_content"));
    m_recognizeContent->setText(i18n("Recognize Content…"));
    m_recognizeContent->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/recognize-text.svg")));
    connect(m_recognizeContent, &QAction::triggered, this, [this] { recognizeText(OcrEngine::Select); });

    m_recognizeEnglishText = ac->addAction(QStringLiteral("advanced_recognize_english_text"));
    m_recognizeEnglishText->setText(i18n("Recognize English Text..."));
    m_recognizeEnglishText->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/recognize-text.svg")));
    m_recognizeEnglishText->setToolTip(i18n("Add a searchable English text layer to scanned PDF pages"));
    m_recognizeEnglishText->setEnabled(false);
    m_recognizeEnglishText->setVisible(false);
    connect(m_recognizeEnglishText, &QAction::triggered, this, [this] { recognizeText(OcrEngine::Local); });

    m_addCurrentPageToContents = ac->addAction(QStringLiteral("tools_add_current_page_to_contents"));
    m_addCurrentPageToContents->setText(i18n("Add Current Page to Contents"));
    m_addCurrentPageToContents->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    m_addCurrentPageToContents->setEnabled(false);
    connect(m_addCurrentPageToContents, &QAction::triggered, m_toc.data(), &TOC::addCurrentPageEntry);

    m_editingModeSelector = new KSelectAction(i18n("Mode"), this);
    m_editingModeSelector->setItems({i18n("Reading and Annotations"), i18n("Cross-references"), i18n("Content Recognition"), i18n("Page Editing"), i18n("Proofread")});
    m_editingModeSelector->setCurrentItem(static_cast<int>(m_editingMode));
    ac->addAction(QStringLiteral("editing_mode_selector"), m_editingModeSelector);
    connect(m_editingModeSelector, &KSelectAction::indexTriggered, this, [this](int index) {
        if (index >= 0 && index <= static_cast<int>(EditingMode::Proofread)) {
            setEditingMode(static_cast<EditingMode>(index));
        }
    });
    // XMLGUI owns the spacer action, so rebuilding a tab's toolbars recreates
    // its expanding widget rather than silently dropping a runtime-only item.
    ac->addAction(QStringLiteral("modeToolsRightSpacerAction"), new ModeToolsSpacerAction(ac));
    m_applyReadingViewsToDocument = ac->addAction(QStringLiteral("view_apply_views_to_document"));
    m_applyReadingViewsToDocument->setText(i18n("Apply Reading Views to Other Pages..."));
    m_applyReadingViewsToDocument->setIconText(i18nc("Compact reading-region toolbar button", "Apply"));
    m_applyReadingViewsToDocument->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-apply.svg")));
    m_applyReadingViewsToDocument->setToolTip(i18n("Apply the current page's Reading Views to other pages"));
    m_applyReadingViewsToDocument->setEnabled(false);
    connect(m_applyReadingViewsToDocument, &QAction::triggered, this, [this] {
        const int sourcePage = workspaceActivePageNumber();
        if (KMessageBox::warningContinueCancel(widget(),
                i18n("Replace the Views on all other pages with the current page's Views? Ranges are applied in relative page proportions. This operation can be undone."),
                i18n("Apply Views to Entire Document")) == KMessageBox::Continue) {
            if (!applyReadingViewsToDocument(sourcePage)) {
                KMessageBox::information(widget(), i18n("Could not apply the Views to the document."));
            }
        }
    });

    m_aiReadingViews = ac->addAction(QStringLiteral("view_ai_reading_views"));
    m_aiReadingViews->setText(i18n("Generate Reading Views with OCR Service…"));
    m_aiReadingViews->setIconText(i18n("OCR Service Views"));
    m_aiReadingViews->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-service.svg")));
    m_aiReadingViews->setToolTip(i18n("Generate Reading Views for selected pages with the selected OCR service"));
    m_chatReadingViews = ac->addAction(QStringLiteral("view_chat_reading_views"));
    m_chatReadingViews->setText(i18n("Generate Reading Views with General AI…"));
    m_chatReadingViews->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-ai.svg")));
    m_chatReadingViews->setVisible(false);
    connect(m_chatReadingViews, &QAction::triggered, this, [this] { generateReadingViews(ViewDetector::Chat); });
    m_glmOcr = ac->addAction(QStringLiteral("advanced_glm_ocr"));
    updateOcrServiceAction();
    m_glmOcr->setVisible(false);
    connect(m_glmOcr, &QAction::triggered, this, [this] { recognizeText(OcrEngine::Service); });
    m_aiOcr = ac->addAction(QStringLiteral("advanced_ai_ocr"));
    m_aiOcr->setText(i18n("Recognize Text with General AI…"));
    m_aiOcr->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/recognize-text-ai.svg")));
    m_aiReadingViews->setVisible(false);
    m_aiOcr->setVisible(false);
    connect(m_aiReadingViews, &QAction::triggered, this, [this] { generateReadingViews(ViewDetector::Glm); });
    connect(m_aiOcr, &QAction::triggered, this, [this] { recognizeText(OcrEngine::Chat); });
    m_generateReadingViews = ac->addAction(QStringLiteral("view_generate_reading_views"));
    m_generateReadingViews->setText(i18n("Auto-generate Reading Views..."));
    m_generateReadingViews->setIconText(i18nc("Compact reading-region toolbar button", "Generate"));
    m_generateReadingViews->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-generate.svg")));
    m_generateReadingViews->setToolTip(i18n("Detect page regions locally and create editable Views"));
    m_generateReadingViews->setEnabled(false);
    m_generateReadingViews->setVisible(false);
    connect(m_generateReadingViews, &QAction::triggered, this, [this] { generateReadingViews(ViewDetector::Local); });

    m_numberByClicking = ac->addAction(QStringLiteral("tools_number_by_clicking"));
    m_numberByClicking->setText(i18n("Click to Number"));
    m_numberByClicking->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-order.svg")));
    m_numberByClicking->setToolTip(i18n("Click Views or Numbered Callouts in the desired order, starting at 1. Click again or press Esc to finish."));
    m_numberByClicking->setCheckable(true);
    m_numberByClicking->setEnabled(false);
    m_numberByClicking->setVisible(false);
    connect(m_numberByClicking, &QAction::triggered, this, [this](bool checked) {
        stopClickNumbering();
        PageView *view = workspaceActivePageView();
        if (checked && view) {
            if (m_editingMode == EditingMode::ContentRecognition) view->setClickNumberingTarget(PageView::ClickNumberingTarget::Views);
            else if (m_editingMode == EditingMode::Proofread) view->setClickNumberingTarget(PageView::ClickNumberingTarget::NumberedCallouts);
        }
        updatePageEditActions();
    });

    m_addReadingView = ac->addAction(QStringLiteral("advanced_add_reading_view"));
    m_addReadingView->setText(i18n("Draw Reading View"));
    m_addReadingView->setIconText(i18nc("Compact reading-region toolbar button", "Draw"));
    m_addReadingView->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/reading-view-draw.svg")));
    m_addReadingView->setToolTip(i18n("Draw rectangles to define automatically numbered Views. Click again or press Esc to finish."));
    m_addReadingView->setCheckable(true);
    m_addReadingView->setEnabled(false);
    m_addReadingView->setVisible(false);
    connect(m_addReadingView, &QAction::triggered, this, [this](bool checked) {
        PageView *view = workspaceActivePageView();
        if (view) {
            if (checked) {
                view->startReadingViewCreation();
            } else {
                view->cancelReadingViewCreation();
            }
        }
        // Starting may be refused; reflect the tool rather than the request.
        const QSignalBlocker blocker(m_addReadingView);
        m_addReadingView->setChecked(view && view->isReadingViewCreationActive());
    });

    m_addNamedDestination = ac->addAction(QStringLiteral("advanced_add_named_destination"));
    m_addNamedDestination->setText(i18n("Add Named Destination"));
    m_addNamedDestination->setIcon(QIcon::fromTheme(QStringLiteral("bookmark-new"), QIcon::fromTheme(QStringLiteral("list-add"))));
    m_addNamedDestination->setToolTip(i18n("Click a position on the page to add a named destination"));
    m_addNamedDestination->setEnabled(false);
    connect(m_addNamedDestination, &QAction::triggered, this, [this] {
        m_batchNamedDestinationCreationActive = false;
        m_batchNamedDestinationExistingViewports.clear();
        if (PageView *view = workspaceActivePageView()) {
            view->startNamedDestinationCreation();
        }
    });

    m_addNamedDestinationsFromTemplate = ac->addAction(QStringLiteral("advanced_add_named_destinations_from_template"));
    m_addNamedDestinationsFromTemplate->setText(i18n("Add Named Destinations from Template"));
    m_addNamedDestinationsFromTemplate->setIcon(QIcon::fromTheme(QStringLiteral("view-list-details"), QIcon::fromTheme(QStringLiteral("list-add"))));
    m_addNamedDestinationsFromTemplate->setToolTip(i18n("Place a numbered sequence of named destinations using a template such as eq-{x}"));
    m_addNamedDestinationsFromTemplate->setEnabled(false);
    connect(m_addNamedDestinationsFromTemplate, &QAction::triggered, this, &Part::startBatchNamedDestinationCreation);

    m_createLink = ac->addAction(QStringLiteral("advanced_create_internal_link"));
    m_createLink->setText(i18n("Create Link"));
    m_createLink->setIcon(QIcon::fromTheme(QStringLiteral("insert-link")));
    m_createLink->setToolTip(i18n("Draw a rectangle on the page to create a link"));
    m_createLink->setEnabled(false);
    connect(m_createLink, &QAction::triggered, this, [this] {
        if (PageView *view = workspaceActivePageView()) {
            view->startLinkCreation();
        }
    });

    m_addNotePage = ac->addAction(QStringLiteral("annotation_add_note_page"));
    m_addNotePage->setText(i18n("Add Note Page"));
    m_addNotePage->setIconText(i18nc("Compact note-page toolbar button", "Note Page"));
    m_addNotePage->setIcon(QIcon(QStringLiteral(":/mengshee/data/icons/annotation-note-page.svg")));
    m_addNotePage->setToolTip(i18n("Click a position on the page to link it to a new blank note page appended to the document. The note page opens in an auxiliary frame."));
    m_addNotePage->setCheckable(true);
    m_addNotePage->setEnabled(false);
    connect(m_addNotePage, &QAction::triggered, this, [this](bool checked) {
        PageView *view = workspaceActivePageView();
        if (view) {
            if (checked) {
                view->startNotePageCreation();
            } else {
                view->cancelNotePageCreation();
            }
        }
        // Starting may be refused; reflect the tool rather than the request.
        const QSignalBlocker blocker(m_addNotePage);
        m_addNotePage->setChecked(view && view->isNotePageCreationActive());
    });

    m_insertPage = ac->addAction(QStringLiteral("tools_insert_page"));
    m_insertPage->setText(i18n("Insert Page..."));
    m_insertPage->setIcon(QIcon::fromTheme(QStringLiteral("document-new")));
    m_insertPage->setEnabled(false);
    connect(m_insertPage, &QAction::triggered, this, &Part::slotInsertPage);

    m_setPageTemplate = ac->addAction(QStringLiteral("tools_set_page_template"));
    m_setPageTemplate->setText(i18n("Set Page Template PDF..."));
    m_setPageTemplate->setIcon(QIcon::fromTheme(QStringLiteral("document-open")));
    connect(m_setPageTemplate, &QAction::triggered, this, &Part::slotSetPageTemplate);

    m_insertPageFromTemplate = ac->addAction(QStringLiteral("tools_insert_page_from_template"));
    m_insertPageFromTemplate->setText(i18n("Insert Page From Template..."));
    m_insertPageFromTemplate->setIcon(QIcon::fromTheme(QStringLiteral("document-import")));
    m_insertPageFromTemplate->setEnabled(false);
    connect(m_insertPageFromTemplate, &QAction::triggered, this, &Part::slotInsertPageFromTemplate);

    m_insertBlankPageAfterCurrentPage = ac->addAction(QStringLiteral("tools_insert_blank_page_after_current"));
    m_insertBlankPageAfterCurrentPage->setText(i18n("Insert Blank Page After Current Page"));
    m_insertBlankPageAfterCurrentPage->setIcon(QIcon::fromTheme(QStringLiteral("document-new")));
    m_insertBlankPageAfterCurrentPage->setEnabled(false);
    connect(m_insertBlankPageAfterCurrentPage, &QAction::triggered, this, &Part::slotInsertBlankPageAfterCurrentPage);

    m_duplicateCurrentPage = ac->addAction(QStringLiteral("tools_duplicate_current_page"));
    m_duplicateCurrentPage->setText(i18n("Duplicate Current Page"));
    m_duplicateCurrentPage->setIcon(QIcon::fromTheme(QStringLiteral("edit-copy")));
    m_duplicateCurrentPage->setEnabled(false);
    connect(m_duplicateCurrentPage, &QAction::triggered, this, &Part::slotDuplicateCurrentPage);

    m_rotateCurrentPage = ac->addAction(QStringLiteral("tools_rotate_current_page"));
    m_rotateCurrentPage->setText(i18n("Rotate Current Page"));
    m_rotateCurrentPage->setIcon(QIcon::fromTheme(QStringLiteral("object-rotate-right")));
    m_rotateCurrentPage->setEnabled(false);

    auto *rotateCurrentPageMenu = new QMenu(widget());
    m_rotateCurrentPageLeft = ac->addAction(QStringLiteral("tools_rotate_current_page_left"));
    m_rotateCurrentPageLeft->setText(i18n("Rotate Left"));
    m_rotateCurrentPageLeft->setIcon(QIcon::fromTheme(QStringLiteral("object-rotate-left")));
    connect(m_rotateCurrentPageLeft, &QAction::triggered, this, [this] {
        const int pageNumber = workspaceActivePageNumber();
        const Okular::Page *page = m_document->page(pageNumber);
        if (page) {
            setPageRotation(pageNumber, (static_cast<int>(page->orientation()) + 3) % 4 * 90);
        }
    });
    rotateCurrentPageMenu->addAction(m_rotateCurrentPageLeft);

    m_rotateCurrentPageRight = ac->addAction(QStringLiteral("tools_rotate_current_page_right"));
    m_rotateCurrentPageRight->setText(i18n("Rotate Right"));
    m_rotateCurrentPageRight->setIcon(QIcon::fromTheme(QStringLiteral("object-rotate-right")));
    connect(m_rotateCurrentPageRight, &QAction::triggered, this, [this] {
        const int pageNumber = workspaceActivePageNumber();
        const Okular::Page *page = m_document->page(pageNumber);
        if (page) {
            setPageRotation(pageNumber, (static_cast<int>(page->orientation()) + 1) % 4 * 90);
        }
    });
    rotateCurrentPageMenu->addAction(m_rotateCurrentPageRight);

    m_resetCurrentPageRotation = ac->addAction(QStringLiteral("tools_reset_current_page_rotation"));
    m_resetCurrentPageRotation->setText(i18n("Reset Orientation"));
    m_resetCurrentPageRotation->setIcon(QIcon::fromTheme(QStringLiteral("document-revert")));
    connect(m_resetCurrentPageRotation, &QAction::triggered, this, [this] { setPageRotation(workspaceActivePageNumber(), 0); });
    rotateCurrentPageMenu->addAction(m_resetCurrentPageRotation);
    m_rotateCurrentPage->setMenu(rotateCurrentPageMenu);

    m_changeCurrentPageSize = ac->addAction(QStringLiteral("tools_change_current_page_size"));
    m_changeCurrentPageSize->setText(i18n("Page Size…"));
    m_changeCurrentPageSize->setIcon(QIcon::fromTheme(QStringLiteral("transform-scale")));
    m_changeCurrentPageSize->setEnabled(false);
    connect(m_changeCurrentPageSize, &QAction::triggered, this, [this] {
        const int pageNumber = workspaceActivePageNumber();
        if (pageNumber >= 0) {
            changePageSizeWithDialog(pageNumber);
        }
    });

    m_deleteCurrentPage = ac->addAction(QStringLiteral("tools_delete_current_page"));    m_deleteCurrentPage->setText(i18n("Delete Current Page"));
    m_deleteCurrentPage->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    m_deleteCurrentPage->setEnabled(false);
    connect(m_deleteCurrentPage, &QAction::triggered, this, &Part::slotDeleteCurrentPage);

    m_thumbnailController->setPageEditActions({m_insertPage,
                                               m_insertBlankPageAfterCurrentPage,
                                               nullptr,
                                               m_duplicateCurrentPage,
                                               m_rotateCurrentPage,
                                               m_changeCurrentPageSize,
                                               nullptr,
                                               m_setPageTemplate,
                                               m_insertPageFromTemplate,
                                               nullptr,
                                               m_deleteCurrentPage});

    m_closeFindBar = ac->addAction(QStringLiteral("close_find_bar"), this, SLOT(slotHideFindBar()));
    m_closeFindBar->setText(i18n("Close &Find Bar"));
    ac->setDefaultShortcut(m_closeFindBar, QKeySequence(Qt::Key_Escape));
    m_closeFindBar->setEnabled(false);

    QWidgetAction *pageno = new QWidgetAction(ac);
    pageno->setText(i18n("Page Number"));
    pageno->setDefaultWidget(m_pageNumberTool);
    ac->addAction(QStringLiteral("page_number"), pageno);

    QAction *configureColorModes = new QAction(i18nc("@action", "Configure Color Modes…"), ac);
    ac->addAction(QStringLiteral("options_configure_color_modes"), configureColorModes);
    configureColorModes->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    connect(configureColorModes, &QAction::triggered, this, &Part::slotAccessibilityPreferences);
}

void Part::setViewerShortcuts()
{
    KActionCollection *ac = actionCollection();

    ac->setDefaultShortcut(m_gotoPage, QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G));
    ac->setDefaultShortcut(m_find, QKeySequence());

    ac->setDefaultShortcut(m_findNext, QKeySequence());
    ac->setDefaultShortcut(m_findPrev, QKeySequence());

    ac->setDefaultShortcut(m_addBookmark, QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_B));

    ac->setDefaultShortcut(m_beginningOfDocument, QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Home));
    ac->setDefaultShortcut(m_endOfDocument, QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_End));

    QAction *action = static_cast<QAction *>(ac->action(QStringLiteral("file_reload")));
    if (action) {
        ac->setDefaultShortcut(action, QKeySequence(Qt::ALT | Qt::Key_F5));
    }
}

void Part::setupActions()
{
    KActionCollection *ac = actionCollection();

    auto manager = new KColorSchemeManager(this);
    KActionMenu *schemeMenu = KColorSchemeMenu::createMenu(manager, this);
    ac->addAction(QStringLiteral("colorscheme_menu"), schemeMenu->menu()->menuAction());

    m_copy = KStandardAction::create(KStandardAction::Copy, nullptr, nullptr, ac);
    connect(m_copy, &QAction::triggered, this, &Part::slotCopyTextSelectionOrAnnotation);

    m_pasteAnnotation = ac->addAction(QStringLiteral("annotation_paste"));
    m_pasteAnnotation->setText(i18n("Paste Annotation"));
    m_pasteAnnotation->setIcon(QIcon::fromTheme(QStringLiteral("edit-paste")));
    ac->setDefaultShortcut(m_pasteAnnotation, QKeySequence(Qt::CTRL | Qt::Key_V));
    connect(m_pasteAnnotation, &QAction::triggered, this, &Part::slotPasteAnnotation);
    m_pasteAnnotation->setEnabled(false);

    // Copy-without-line-breaks action
    m_copyWithoutLineBreaks = ac->addAction(QStringLiteral("edit_copy_without_line_breaks"));
    m_copyWithoutLineBreaks->setText(i18n("Copy Text (Without line breaks)"));
    ac->setDefaultShortcut(m_copyWithoutLineBreaks, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    m_copyWithoutLineBreaks->setIcon(QIcon::fromTheme(QStringLiteral("edit-copy")));
    connect(m_copyWithoutLineBreaks, &QAction::triggered, this, [this]() {
        if (PageView *view = workspaceActivePageView()) {
            view->copyTextSelection(PageView::TextCopyMode::WithoutLineBreaks);
        }
    });
    m_copyWithoutLineBreaks->setEnabled(false);

    m_selectAll = KStandardAction::selectAll(
        this,
        [this]() {
            if (PageView *view = workspaceActivePageView()) {
                view->selectAll();
            }
        },
        ac);

    // Setup select all action for the current page
    m_selectCurrentPage = ac->addAction(QStringLiteral("edit_select_all_current_page"));
    m_selectCurrentPage->setText(i18n("Select All Text on Current Page"));
    connect(m_selectCurrentPage, &QAction::triggered, this, [this]() {
        if (PageView *view = workspaceActivePageView()) {
            view->slotSelectPage();
        }
    });
    m_selectCurrentPage->setEnabled(false);

    m_save = KStandardAction::save(this, [this] { saveFile(); }, ac);

    m_save->setEnabled(false);

    m_saveAs = KStandardAction::saveAs(this, SLOT(slotSaveFileAs()), ac);
    m_saveAs->setEnabled(false);
    m_migrationMessage->addAction(m_saveAs);

    m_showLeftPanel = ac->add<KToggleAction>(QStringLiteral("show_leftpanel"));
    m_showLeftPanel->setText(i18n("Show S&idebar"));
    const QString preferredSidebarIcon = m_sidebar->layoutDirection() == Qt::LeftToRight ? QStringLiteral("sidebar-expand-left") : QStringLiteral("sidebar-expand-right");
    m_showLeftPanel->setIcon(QIcon::fromTheme(preferredSidebarIcon, QIcon::fromTheme(QStringLiteral("view-sidetree"))));
    connect(m_showLeftPanel, &QAction::toggled, this, &Part::slotShowLeftPanel);
    ac->setDefaultShortcut(m_showLeftPanel, QKeySequence(Qt::Key_F7));
    m_showLeftPanel->setChecked(Okular::Settings::showLeftPanel());
    slotShowLeftPanel();

    m_showBottomBar = ac->add<KToggleAction>(QStringLiteral("show_bottombar"));
    m_showBottomBar->setText(i18n("Show &Page Bar"));
    connect(m_showBottomBar, &QAction::toggled, this, &Part::slotShowBottomBar);
    m_showBottomBar->setChecked(Okular::Settings::showBottomBar());
    slotShowBottomBar();

    m_showSignaturePanel = ac->add<QAction>(QStringLiteral("show_signatures"));
    m_showSignaturePanel->setText(i18n("Show &Signatures Panel"));
    connect(m_showSignaturePanel, &QAction::triggered, this, [this] {
        if (m_sidebar->currentItem() != m_signaturePanel) {
            m_sidebar->setCurrentItem(m_signaturePanel);
        }
        if (!m_showLeftPanel->isChecked()) {
            m_showLeftPanel->trigger();
        }
    });

    m_showEmbeddedFiles = ac->addAction(QStringLiteral("embedded_files"));
    m_showEmbeddedFiles->setText(i18n("&Embedded Files"));
    m_showEmbeddedFiles->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
    connect(m_showEmbeddedFiles, &QAction::triggered, this, &Part::slotShowEmbeddedFiles);
    m_showEmbeddedFiles->setEnabled(false);

    m_exportAs = ac->addAction(QStringLiteral("file_export_as"));
    m_exportAs->setText(i18n("E&xport As"));
    m_exportAs->setIcon(QIcon::fromTheme(QStringLiteral("document-export")));
    m_exportAsMenu = new QMenu();
    connect(m_exportAsMenu, &QMenu::triggered, this, &Part::slotExportAs);
    m_exportAs->setMenu(m_exportAsMenu);
    m_exportAsText = actionForExportFormat(Okular::ExportFormat::standardFormat(Okular::ExportFormat::PlainText), m_exportAsMenu);
    m_exportAsMenu->addAction(m_exportAsText);
    m_exportAsImages = ac->addAction(QStringLiteral("file_export_images"));
    m_exportAsImages->setText(i18nc("@action:inmenu", "Images…"));
    m_exportAsImages->setIcon(QIcon::fromTheme(QStringLiteral("image-x-generic")));
    m_exportAsImages->setEnabled(false);
    m_exportAsMenu->addAction(m_exportAsImages);
    m_exportAsFlattenedPdf = ac->addAction(QStringLiteral("file_export_flattened_pdf"));
    m_exportAsFlattenedPdf->setText(i18nc("@action:inmenu", "Flattened PDF…"));
    m_exportAsFlattenedPdf->setIcon(QIcon::fromTheme(QStringLiteral("application-pdf")));
    m_exportAsFlattenedPdf->setEnabled(false);
    m_exportAsMenu->addAction(m_exportAsFlattenedPdf);
    m_exportAs->setEnabled(false);
    m_exportAsText->setEnabled(false);

#if HAVE_PURPOSE
    m_share = ac->addAction(QStringLiteral("file_share"));
    m_share->setText(i18n("S&hare"));
    m_share->setIcon(QIcon::fromTheme(QStringLiteral("document-share")));
    m_share->setEnabled(false);
    m_shareMenu = new Purpose::Menu();
    connect(m_shareMenu, &Purpose::Menu::finished, this, &Part::slotShareActionFinished);
    m_share->setMenu(m_shareMenu);
#endif

    m_showPresentation = ac->addAction(QStringLiteral("presentation"));
    m_showPresentation->setText(i18n("P&resentation"));
    m_showPresentation->setIcon(QIcon::fromTheme(QStringLiteral("view-presentation")));
    connect(m_showPresentation, &QAction::triggered, this, &Part::slotShowPresentation);
    ac->setDefaultShortcut(m_showPresentation, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
    m_showPresentation->setEnabled(false);

    m_openContainingFolder = ac->addAction(QStringLiteral("open_containing_folder"));
    m_openContainingFolder->setText(i18n("Open Con&taining Folder"));
    m_openContainingFolder->setIcon(QIcon::fromTheme(QStringLiteral("document-open-folder")));
    connect(m_openContainingFolder, &QAction::triggered, this, &Part::slotOpenContainingFolder);
    m_openContainingFolder->setEnabled(false);

    if (m_embedMode == Okular::NativeShellMode) { // This hamburger menu is designed to be quite Okular-specific.
        m_hamburgerMenuAction = KStandardAction::hamburgerMenu(nullptr, nullptr, ac);
        if (auto *mainWindow = findMainWindow()) {
            m_hamburgerMenuAction->setMenuBar(mainWindow->menuBar());
        }
        connect(m_hamburgerMenuAction, &KHamburgerMenu::aboutToShowMenu, this, &Part::slotUpdateHamburgerMenu);
    }

    QAction *importPS = ac->addAction(QStringLiteral("import_ps"));
    importPS->setText(i18n("&Import PostScript as PDF…"));
    importPS->setIcon(QIcon::fromTheme(QStringLiteral("document-import")));
    connect(importPS, &QAction::triggered, this, &Part::slotImportPSFile);

    KToggleAction *blackscreenAction = new KToggleAction(i18n("Switch Blackscreen Mode"), ac);
    ac->addAction(QStringLiteral("switch_blackscreen_mode"), blackscreenAction);
    ac->setDefaultShortcut(blackscreenAction, QKeySequence(Qt::Key_B));
    blackscreenAction->setIcon(QIcon::fromTheme(QStringLiteral("view-presentation")));
    blackscreenAction->setEnabled(false);

    m_presentationDrawingActions = new DrawingToolActions(ac);

    QAction *eraseDrawingAction = new QAction(i18n("Erase Drawing"), ac);
    ac->addAction(QStringLiteral("presentation_erase_drawings"), eraseDrawingAction);
    eraseDrawingAction->setIcon(QIcon::fromTheme(QStringLiteral("draw-eraser-delete-objects")));
    eraseDrawingAction->setEnabled(false);

    QAction *configureAnnotations = new QAction(i18n("Configure Annotations…"), ac);
    ac->addAction(QStringLiteral("options_configure_annotations"), configureAnnotations);
    configureAnnotations->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    connect(configureAnnotations, &QAction::triggered, this, &Part::slotAnnotationPreferences);

    QAction *playPauseAction = new QAction(i18n("Play/Pause Presentation"), ac);
    ac->addAction(QStringLiteral("presentation_play_pause"), playPauseAction);
    playPauseAction->setEnabled(false);
}

PageView *Part::workspaceActivePageView() const
{
    if (m_documentWorkspace) {
        if (PageView *view = m_documentWorkspace->activeView()) {
            return view;
        }
    }
    return m_pageView;
}

void Part::connectWorkspacePageView(PageView *view)
{
    connect(view, &PageView::ocrTextEditingChanged, this, [this, view] {
        if (m_editOcrTextLayer && workspaceActivePageView() == view) {
            m_editOcrTextLayer->setChecked(view->isOcrTextEditing());
        }
    });
    connect(view, &PageView::ocrTextLayerChangeRequested, this, &Part::applyOcrTextLayerChange);
    connect(view, &PageView::rightClick, this, &Part::slotShowMenu);
    connect(view, &PageView::editPdfLinkRequested, this, &Part::editPdfLink);
    view->setReadingViewEditingEnabled(m_editingMode == EditingMode::ContentRecognition && canUsePageLevelEditing() && m_document->canEditReadingViews());
    connect(view, &PageView::readingViewEditingChanged, this, [this, view](bool) {
        if (!m_updatingEditingMode && workspaceActivePageView() == view) {
            updatePageEditActions();
        }
    });
    connect(view, &PageView::readingViewNumberingRequested, this, &Part::numberReadingViewByClick);
    connect(view, &PageView::numberedCalloutNumberingRequested, this, &Part::numberCalloutByClick);
    connect(view, &PageView::clickNumberingTargetChanged, this, [this, view](PageView::ClickNumberingTarget target) {
        if (workspaceActivePageView() == view) {
            if (target == PageView::ClickNumberingTarget::None) {
                m_viewNumberingPrefix.clear();
                m_calloutNumberingPrefix.clear();
            }
            if (m_numberByClicking) {
                const QSignalBlocker blocker(m_numberByClicking);
                m_numberByClicking->setChecked(target != PageView::ClickNumberingTarget::None);
            }
        }
    });
    connect(view, &PageView::readingViewCreationChanged, this, [this, view](bool) {
        if (m_addReadingView && workspaceActivePageView() == view) {
            const QSignalBlocker blocker(m_addReadingView);
            m_addReadingView->setChecked(view->isReadingViewCreationActive());
        }
    });
    connect(view, &PageView::createReadingViewRequested, this, &Part::addReadingView);
    connect(view, &PageView::changeReadingViewRectangleRequested, this, &Part::changeReadingViewRectangle);
    connect(view, &PageView::createNamedDestinationRequested, this, &Part::addNamedDestination);
    connect(view, &PageView::notePageCreationCancelled, this, [this, view] {
        if (m_addNotePage && workspaceActivePageView() == view) {
            const QSignalBlocker blocker(m_addNotePage);
            m_addNotePage->setChecked(view->isNotePageCreationActive());
        }
    });
    connect(view, &PageView::notePageCreationChanged, this, [this, view](bool active) {
        if (m_addNotePage && workspaceActivePageView() == view) {
            const QSignalBlocker blocker(m_addNotePage);
            m_addNotePage->setChecked(active);
        }
    });
    connect(view, &PageView::createNotePageRequested, this, [this, view](int pageNumber, const Okular::NormalizedPoint &position) { addNotePage(view, pageNumber, position); });
    connect(view, &PageView::namedDestinationCreationCancelled, this, [this] {
        m_batchNamedDestinationCreationActive = false;
        m_batchNamedDestinationExistingViewports.clear();
    });
    connect(view, &PageView::createPdfLinkRequested, this, &Part::createPdfLink);
    connect(view, &PageView::changePdfLinkRectangleRequested, this, &Part::changePdfLinkRectangle);
    // Dragging a page border in Page Editing mode resizes the page, with one undo
    // step per drag.
    connect(view, &PageView::changePageBoxRequested, this, [this](int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta) { changePageBox(pageNumber, x1Delta, y1Delta, x2Delta, y2Delta); });
    connect(view, &PageView::deletePdfLinkRequested, this, &Part::deletePdfLink);
    connect(view, &PageView::advancedModeChanged, this, &Part::setAdvancedModeEnabled);
    connect(view, &PageView::moveNamedDestinationRequested, this, [this](const QString &name, int pageNumber, const Okular::NormalizedPoint &position) { moveNamedDestination(name, pageNumber, position); });
    connect(view, &PageView::triggerSearch, this, [this, view](const QString &searchText) {
        m_findBar->setSearchView(view);
        m_findBar->startSearch(searchText);
        slotShowFindBar();
    });
    connect(view, &PageView::fitWindowToPage, this, &Part::fitWindowToPage);
    connect(view, &PageView::requestOpenNewlySignedFile, this, &Part::requestOpenNewlySignedFile);
    connect(view, &PageView::escPressed, m_findBar, &FindBar::resetSearch);
    connect(view, &PageView::mouseBackButtonClick, this, &Part::slotHistoryBack);
    connect(view, &PageView::mouseForwardButtonClick, this, &Part::slotHistoryNext);
    const auto refreshReadingNavigation = [this, view] {
        if (workspaceActivePageView() == view) {
            updateViewActions();
            updatePageEditActions();
        }
    };
    connect(view, &PageView::readingViewModeChanged, this, refreshReadingNavigation);
    connect(view, &PageView::displayedPagesChanged, this, refreshReadingNavigation);
    connect(view, &PageView::viewportStateChanged, this, [this, view] {
        if (workspaceActivePageView() == view) {
            updateViewActions();
            updatePageEditActions();
        }
    });
#if HAVE_NEW_SIGNATURE_API
    connect(view, &PageView::signingStarted, this, [this, view] {
        if (m_signingPageView && m_signingPageView != view && m_signingPageView->hasPendingSignature()) {
            m_signingPageView->cancelSigning();
        }
        m_signingPageView = view;
        m_signatureInProgressMessage->setVisible(true);
        m_saveAs->setEnabled(false);
        m_save->setEnabled(false);
    });
#endif
}

void Part::openAuxiliaryView(PageView *sourceView, const DocumentViewport &target, const QString &title, bool alignTarget)
{
    if (!m_documentWorkspace || !target.isValid()) {
        return;
    }

    auto *view = new PageView(nullptr, m_document, true);
    auto *viewActions = new KActionCollection(view);
    viewActions->setObjectName(QStringLiteral("auxiliaryPageViewActions"));
    view->setupBaseActions(viewActions);
    view->setupViewerActions(viewActions);
    if (m_embedMode != ViewerWidgetMode && m_embedMode != PrintPreviewMode) {
        view->setupActions(viewActions, m_pageView->annotator());
        for (const auto &name : {QStringLiteral("edit_undo"), QStringLiteral("edit_redo"), QStringLiteral("annotation_renumber_callouts"), QStringLiteral("annotation_numbered_callout_format")}) {
            if (auto *action = viewActions->action(name)) connect(action, &QAction::triggered, this, &Part::stopClickNumbering);
        }
    }
    const QScopedValueRollback<bool> updatingMode(m_updatingEditingMode, true);
    view->setCrossReferenceModeEnabled(m_editingMode == EditingMode::CrossReferences);
    view->setOcrModeEnabled(m_editingMode == EditingMode::ContentRecognition);
    view->setPageEditModeEnabled(m_editingMode == EditingMode::Pages);
    view->setReadingViewEditingEnabled(m_editingMode == EditingMode::ContentRecognition && canUsePageLevelEditing() && m_document->canEditReadingViews());
    registerWorkspacePageViewActions(view);
    connectWorkspacePageView(view);
    // Seed the new tab from the source frame. For links this makes Back return
    // to the clicked link; direct opens simply start at the current viewport.
    auto destination = target;
    if (alignTarget && destination.rePos.enabled) {
        destination.rePos.pos = DocumentViewport::TopInset;
    }
    view->initializeIndependentNavigation(sourceView ? sourceView->documentViewport() : DocumentViewport(), destination);
    m_document->addObserver(view);
    m_document->registerView(view);
    m_documentWorkspace->addAuxiliaryView(view, title, sourceView);
    updateWorkspacePageViews();
    view->setFocus();
}

void Part::updateWorkspacePageViews()
{
    if (!m_documentWorkspace || !m_layers) {
        return;
    }

    QList<PageView *> views;
    if (PageView *mainView = m_documentWorkspace->mainView()) {
        views.append(mainView);
    }
    views.append(m_documentWorkspace->auxiliaryViews());
    m_layers->setPageViews(views);
}

int Part::workspaceActivePageNumber() const
{
    if (PageView *view = workspaceActivePageView()) {
        return view->documentViewport().pageNumber;
    }

    return static_cast<int>(m_document->currentPage());
}

void Part::registerWorkspacePageViewActions(PageView *view)
{
    if (!view || !view->actionCollection()) {
        return;
    }

    KActionCollection *partActions = actionCollection();
    bool addedActionName = false;
    for (QAction *viewAction : view->actionCollection()->actions()) {
        const QString name = viewAction->objectName();
        if (name.isEmpty() || m_workspaceActionOwnerActions.contains(name)) {
            continue;
        }
        QAction *ownerAction = partActions->action(name);
        if (!ownerAction) {
            continue;
        }
        m_workspaceActionOwnerActions.insert(name, ownerAction);
        m_workspaceRoutedActionNames.append(name);
        addedActionName = true;
    }

    if (addedActionName) {
        PageView *currentView = workspaceActivePageView();
        m_workspaceActionView = nullptr;
        routeWorkspacePageViewActions(currentView);
    }
}

void Part::routeWorkspacePageViewActions(PageView *view)
{
    if (!view || view == m_workspaceActionView || m_workspaceRoutedActionNames.isEmpty()) {
        return;
    }

    KActionCollection *partActions = actionCollection();
    KActionCollection *viewActions = view->actionCollection();
    QHash<QString, QAction *> replacements;
    for (const QString &name : std::as_const(m_workspaceRoutedActionNames)) {
        QAction *target = nullptr;
        if (view == m_workspaceActionOwner) {
            target = m_workspaceActionOwnerActions.value(name);
        } else if (viewActions) {
            target = viewActions->action(name);
        }
        if (target && partActions->action(name) != target) {
            replacements.insert(name, target);
        }
    }

    m_workspaceActionView = view;
    if (!replacements.isEmpty()) {
        KXMLGUIFactory *xmlFactory = factory();
        const bool clientIsPlugged = xmlFactory && xmlFactory->clients().contains(this);
        if (clientIsPlugged) {
            xmlFactory->removeClient(this);
        }
        for (auto it = replacements.constBegin(); it != replacements.constEnd(); ++it) {
            partActions->addAction(it.key(), it.value());
        }
        if (clientIsPlugged) {
            xmlFactory->addClient(this);
        }
    }

    QAction *formsAction = view->toggleFormsAction();
    if (m_formsMessage && formsAction != m_workspaceFormsAction) {
        if (m_workspaceFormsAction) {
            m_formsMessage->removeAction(m_workspaceFormsAction);
        }
        m_workspaceFormsAction = formsAction;
        if (formsAction) {
            m_formsMessage->addAction(formsAction);
        }
    }
}

Part::~Part()
{
    stopAiChatWindow();
#if HAVE_DBUS
    QDBusConnection::sessionBus().unregisterObject(m_registerDbusName);
#endif // HAVE_DBUS

    m_document->removeObserver(this);

    if (m_document->isOpened()) {
        Part::closeUrl(false);
    }

    // Detach surviving controls before destroying the PageViews. Shell may
    // already have destroyed the tab widget and its child controls.
    if (m_findBar) {
        m_findBar->setSearchView(nullptr);
    }
    if (m_miniBarLogic) {
        m_miniBarLogic->setPageView(nullptr);
    }
    if (m_pageSizeLabel) {
        m_pageSizeLabel->setPageView(nullptr);
    }
    if (m_toc) {
        m_toc->setPageView(nullptr);
    }
    if (m_thumbnailList) {
        m_thumbnailList->setPageView(nullptr);
    }
    if (m_reviewsWidget) {
        m_reviewsWidget->setPageView(nullptr);
    }
    if (m_bookmarkList) {
        m_bookmarkList->setPageView(nullptr);
    }
    if (m_layers) {
        m_layers->setPageViews({});
    }
    if (m_signaturePanel) {
        m_signaturePanel->setPageView(nullptr);
    }

    delete m_toc;
    delete m_layers;
    delete m_pageView;
    m_pageView = nullptr;
    delete m_documentWorkspace;
    delete m_thumbnailList;
    delete m_miniBar;
    delete m_pageNumberTool;
    delete m_miniBarLogic;
    delete m_bottomBar;
#ifdef OKULAR_ENABLE_MINIBAR
    delete m_progressWidget;
#endif
    delete m_pageSizeLabel;
    delete m_reviewsWidget;
    delete m_bookmarkList;
    delete m_infoTimer;
    delete m_signaturePanel;

    delete m_document;

    delete m_tempfile;

    qDeleteAll(m_bookmarkActions);

    delete m_exportAsMenu;
#if HAVE_PURPOSE
    delete m_shareMenu;
#endif

#ifdef OKULAR_KEEP_FILE_OPEN
    delete m_keeper;
#endif
}

bool Part::openDocument(const QUrl &url, uint page)
{
    Okular::DocumentViewport vp(page - 1);
    vp.rePos.enabled = true;
    vp.rePos.normalizedX = 0;
    vp.rePos.normalizedY = 0;
    vp.rePos.pos = Okular::DocumentViewport::TopLeft;
    if (vp.isValid()) {
        m_document->setNextDocumentViewport(vp);
    }
    return openUrl(url);
}

void Part::startPresentation()
{
    m_cliPresentation = true;
}

QStringList Part::supportedMimeTypes() const
{
    return m_document->supportedMimeTypes();
}

QUrl Part::realUrl() const
{
    if (!m_realUrl.isEmpty()) {
        return m_realUrl;
    }

    return url();
}

// ViewerInterface

void Part::showSourceLocation(const QString &fileName, int line, int column, bool showGraphically)
{
    Q_UNUSED(column);

    const QString u = QStringLiteral("src:%1 %2").arg(line + 1).arg(fileName);
    GotoAction action(QString(), u);
    m_document->processAction(&action);
    if (showGraphically) {
        m_pageView->setLastSourceLocationViewport(m_document->viewport());
    }
}

void Part::clearLastShownSourceLocation()
{
    m_pageView->clearLastSourceLocationViewport();
}

bool Part::isWatchFileModeEnabled() const
{
    return !m_watcher->signalsBlocked();
}

void Part::setWatchFileModeEnabled(bool enabled)
{
    // Don't call 'KDirWatch::stopScan()' in here (as of KDE Frameworks 5.51.0, see bug 400541)!
    // 'KDirWatch::stopScan' has a bug that may affect other code paths that make use of KDirWatch
    // (other loaded KParts, for example).
    if (isWatchFileModeEnabled() == enabled) {
        return;
    }

    m_watcher->blockSignals(!enabled);

    if (!enabled) {
        m_dirtyHandler->stop();
    }
}

bool Part::areSourceLocationsShownGraphically() const
{
    return m_pageView->areSourceLocationsShownGraphically();
}

void Part::setShowSourceLocationsGraphically(bool show)
{
    m_pageView->setShowSourceLocationsGraphically(show);
}

bool Part::openNewFilesInTabs() const
{
    return Okular::Settings::self()->shellOpenFileInTabs();
}

QWidget *Part::getSideContainer() const
{
    return m_sidebar->getSideContainer();
}

void Part::insertBlankPageAfterCurrentPage()
{
    slotInsertBlankPageAfterCurrentPage();
}

void Part::deleteCurrentPage()
{
    slotDeleteCurrentPage();
}

bool Part::activateTabIfAlreadyOpenFile() const
{
    return Okular::Settings::self()->switchToTabIfOpen();
}

void Part::setModified(bool modified)
{
    KParts::ReadWritePart::setModified(modified);

    if (modified && !m_save->isEnabled()
#if HAVE_NEW_SIGNATURE_API
        && !m_signatureInProgressMessage->isVisible()
#endif
    ) {
        if (!m_warnedAboutModifyingUnsaveableDocument) {
            m_warnedAboutModifyingUnsaveableDocument = true;
            KMessageBox::information(widget(),
                                     i18n("You have just modified the open document, but this kind of document can not be saved.\nAny modification will be lost once Okular is closed."),
                                     i18n("Document can't be saved"),
                                     QStringLiteral("warnAboutUnsaveableDocuments"));
        }
    }
}

void Part::slotHandleActivatedSourceReference(const QString &absFileName, int line, int col, bool *handled)
{
    Q_EMIT openSourceReference(absFileName, line, col);
    if (m_embedMode == Okular::ViewerWidgetMode) {
        *handled = true;
    }
}

void Part::openUrlFromDocument(const QUrl &url)
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    if (url.isLocalFile()) {
        if (!QFile::exists(url.toLocalFile())) {
            KMessageBox::error(widget(), i18n("Could not open '%1'. File does not exist", url.toDisplayString()));
            return;
        }
    } else {
        KIO::StatJob *statJob = KIO::stat(url, KIO::StatJob::SourceSide);
        KJobWidgets::setWindow(statJob, widget());
        if (!statJob->exec() || statJob->error()) {
            KMessageBox::error(widget(), i18n("Could not open '%1' (%2) ", url.toDisplayString(), statJob->errorString()));
            return;
        }
    }

    Q_EMIT m_bExtension->openUrlNotify();
    Q_EMIT m_bExtension->setLocationBarUrl(url.toDisplayString());
    openUrl(url);
}

void Part::openUrlFromBookmarks(const QUrl &_url)
{
    QUrl url = _url;
    Okular::DocumentViewport vp(_url.fragment(QUrl::FullyDecoded));
    if (vp.isValid()) {
        if (vp.rePos.enabled) {
            vp.rePos.pos = DocumentViewport::TopInset;
        }
        m_document->setNextDocumentViewport(vp);
    }
    url.setFragment(QString());
    if (m_document->currentDocument() == url) {
        if (vp.isValid()) {
            if (PageView *view = workspaceActivePageView()) {
                view->goToDocumentTarget(vp, true, true);
            } else {
                m_document->setViewport(vp);
            }
        }
    } else {
        openUrl(url);
    }
}

void Part::handleDroppedUrls(const QList<QUrl> &urls)
{
    if (urls.isEmpty()) {
        return;
    }

    if (m_embedMode != NativeShellMode || !openNewFilesInTabs()) {
        openUrlFromDocument(urls.first());
        return;
    }

    Q_EMIT urlsDropped(urls);
}

void Part::slotJobStarted(KIO::Job *job)
{
    if (job) {
        job->addMetaData(QStringLiteral("accept"), supportedMimeTypes().join(QStringLiteral(", ")) + QStringLiteral(", */*;q=0.5"));

        connect(job, &KJob::result, this, &Part::slotJobFinished);
    }
}

void Part::slotJobFinished(KJob *job)
{
    if (job->error() == KIO::ERR_USER_CANCELED) {
        m_pageView->displayMessage(i18n("The loading of %1 has been canceled.", realUrl().toDisplayString(QUrl::PreferLocalFile)));
    }
}

void Part::loadCancelled(const QString &reason)
{
    Q_EMIT setWindowCaption(QString());
    resetStartArguments();

    // when m_viewportDirty.pageNumber != -1 we come from slotAttemptReload
    // so we don't want to show an ugly messagebox just because the document is
    // taking more than usual to be recreated
    if (m_viewportDirty.pageNumber == -1) {
        if (m_urlWithFragment.isValid() && !m_urlWithFragment.isLocalFile()) {
            tryOpeningUrlWithFragmentAsName();
        } else if (!reason.isEmpty()) {
            KMessageBox::error(widget(), i18n("Could not open %1. Reason: %2", url().toDisplayString(), reason));
        }
    }
}

void Part::setWindowTitleFromDocument()
{
    // If 'DocumentTitle' should be used, check if the document has one. If
    // either case is false, use the file name.
    QString title = Okular::Settings::displayDocumentNameOrPath() == Okular::Settings::EnumDisplayDocumentNameOrPath::Path ? realUrl().toDisplayString(QUrl::PreferLocalFile) : realUrl().fileName();

    if (Okular::Settings::displayDocumentTitle()) {
        const QString docTitle = m_document->metaData(QStringLiteral("DocumentTitle")).toString();
        if (!docTitle.isEmpty() && !docTitle.trimmed().isEmpty()) {
            title = docTitle;
        }
    }

    if (m_aiBridge) {
        m_aiDocumentTitle = title;
        m_aiBridge->setDocumentIdentity(m_aiDocumentId, title);
    }

    Q_EMIT setWindowCaption(title);
}

void Part::notifySetup(const QList<Okular::Page *> & /*pages*/, int setupFlags)
{
    if (m_generatingReadingViews) m_readingViewDetectionInvalidated = true;
    if (setupFlags & Okular::DocumentObserver::DocumentChanged) stopClickNumbering();
    // Hide the migration message if the user has just migrated. Otherwise,
    // if m_migrationMessage is already hidden, this does nothing.
    if (!m_document->isDocdataMigrationNeeded()) {
        m_migrationMessage->animatedHide();
    }

    if (!(setupFlags & Okular::DocumentObserver::DocumentChanged)) {
        return;
    }

    m_batchNamedDestinationCreationActive = false;
    m_batchNamedDestinationExistingViewports.clear();

    rebuildBookmarkMenu();
    updateAboutBackendAction();
    m_findBar->resetSearch();
    m_searchWidget->setEnabled(m_document->supportsSearching());
}

void Part::notifyViewportChanged(bool /*smoothMove*/)
{
    updateViewActions();
}

void Part::notifyPageChanged(int page, int flags)
{
    if (!(flags & Okular::DocumentObserver::Bookmark)) {
        return;
    }

    rebuildBookmarkMenu();
    if (page == workspaceActivePageNumber()) {
        updateBookmarksActions();
    }
}

void Part::goToPage(uint page)
{
    if (page <= m_document->pages()) {
        m_document->setViewportPage(page - 1);
    }
}

void Part::openDocument(const QString &doc)
{
    openUrl(QUrl::fromUserInput(doc));
}

uint Part::pages()
{
    return m_document->pages();
}

uint Part::currentPage()
{
    return m_document->pages() ? m_document->currentPage() + 1 : 0;
}

QString Part::currentDocument()
{
    return m_document->currentDocument().toDisplayString(QUrl::PreferLocalFile);
}

QString Part::documentMetaData(const QString &metaData) const
{
    const Okular::DocumentInfo info = m_document->documentInfo();
    return info.get(metaData);
}

bool Part::slotImportPSFile()
{
    QString app = QStandardPaths::findExecutable(QStringLiteral("ps2pdf"));
    if (app.isEmpty()) {
        // TODO point the user to their distro packages?
        KMessageBox::error(widget(), i18n("The program \"ps2pdf\" was not found, so Okular can not import PS files using it."), i18n("ps2pdf not found"));
        return false;
    }

    QMimeDatabase mimeDatabase;
    QString filter = i18n("PostScript files (%1)", mimeDatabase.mimeTypeForName(QStringLiteral("application/postscript")).globPatterns().join(QLatin1Char(' ')));

    QUrl url = QFileDialog::getOpenFileUrl(widget(), QString(), QUrl(), filter);
    if (url.isLocalFile()) {
        QTemporaryFile tf(QDir::tempPath() + QLatin1String("/mengshee_XXXXXX.pdf"));
        tf.setAutoRemove(false);
        if (!tf.open()) {
            return false;
        }
        m_temporaryLocalFile = tf.fileName();
        tf.close();

        setLocalFilePath(url.toLocalFile());
        const QStringList args {url.toLocalFile(), m_temporaryLocalFile};
        QProcess *p = new QProcess();
        m_pageView->displayMessage(i18n("Importing PS file as PDF (this may take a while)…"));
        connect(p, &QProcess::finished, this, &Part::psTransformEnded);
        p->start(app, args);
        return true;
    }

    m_temporaryLocalFile.clear();
    return false;
}

void Part::setFileToWatch(const QString &filePath)
{
    if (!m_watchedFilePath.isEmpty()) {
        unsetFileToWatch();
    }

    const QFileInfo fi(filePath);

    m_watchedFilePath = filePath;
    m_watcher->addFile(m_watchedFilePath);

    if (fi.isSymLink()) {
        m_watchedFileSymlinkTarget = fi.symLinkTarget();
        m_watcher->addFile(m_watchedFileSymlinkTarget);
    } else {
        m_watchedFileSymlinkTarget.clear();
    }
}

void Part::unsetFileToWatch()
{
    if (m_watchedFilePath.isEmpty()) {
        return;
    }

    m_watcher->removeFile(m_watchedFilePath);

    if (!m_watchedFileSymlinkTarget.isEmpty()) {
        m_watcher->removeFile(m_watchedFileSymlinkTarget);
    }

    m_watchedFilePath.clear();
    m_watchedFileSymlinkTarget.clear();
}

Document::OpenResult Part::doOpenFile(const QMimeType &mimeA, const QString &fileNameToOpenA, bool *isCompressedFile)
{
    QMimeDatabase db;
    Document::OpenResult openResult = Document::OpenError;
    bool uncompressOk = true;
    QMimeType mime = mimeA;
    QString fileNameToOpen = fileNameToOpenA;
    KCompressionDevice::CompressionType compressionType = compressionTypeFor(mime.name());
    if (compressionType != KCompressionDevice::None) {
        *isCompressedFile = true;
        uncompressOk = handleCompressed(fileNameToOpen, localFilePath(), compressionType);
        mime = db.mimeTypeForFile(fileNameToOpen);
    } else {
        *isCompressedFile = false;
    }

    if (m_swapInsteadOfOpening) {
        m_swapInsteadOfOpening = false;

        if (!uncompressOk) {
            return Document::OpenError;
        }

        if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
            isDocumentArchive = true;
            if (!m_document->swapBackingFileArchive(fileNameToOpen, url())) {
                return Document::OpenError;
            }
        } else {
            isDocumentArchive = false;
            if (!m_document->swapBackingFile(fileNameToOpen, url())) {
                return Document::OpenError;
            }
        }

        m_fileLastModified = QFileInfo(localFilePath()).lastModified();
        return Document::OpenSuccess;
    }

    isDocumentArchive = false;
    if (uncompressOk) {
        if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
            openResult = m_document->openDocumentArchive(fileNameToOpen, url());
            isDocumentArchive = true;
        } else {
            openResult = m_document->openDocument(fileNameToOpen, url(), mime);
        }
        m_documentOpenWithPassword = false;

        // if the file didn't open correctly it might be encrypted, so ask for a pass
#if HAVE_KWALLET
        QString walletName, walletFolder, walletKey;
        m_document->walletDataForFile(fileNameToOpen, &walletName, &walletFolder, &walletKey);
        bool triedWallet = false;
        KWallet::Wallet *wallet = nullptr;
        bool keep = true;
#endif
        bool firstInput = true;
        while (openResult == Document::OpenNeedsPassword) {
            QString password;

#if HAVE_KWALLET
            // 1.A. try to retrieve the first password from the kde wallet system
            if (!triedWallet && !walletKey.isNull()) {
                const WId parentwid = widget()->effectiveWinId();
                wallet = KWallet::Wallet::openWallet(walletName, parentwid);
                if (wallet) {
                    // use the KPdf folder (and create if missing)
                    if (!wallet->hasFolder(walletFolder)) {
                        wallet->createFolder(walletFolder);
                    }
                    wallet->setFolder(walletFolder);

                    // look for the pass in that folder
                    QString retrievedPass;
                    if (!wallet->readPassword(walletKey, retrievedPass)) {
                        password = retrievedPass;
                    }
                }
                triedWallet = true;
            }
#endif

            // 1.B. if not retrieved, ask the password using the kde password dialog
            if (password.isNull()) {
                QString prompt;
                if (firstInput) {
                    prompt = i18nc("%1 is filename of the file to open", "Please enter the password to read the document: %1", url().fileName());
                } else {
                    prompt = i18nc("%1 is filename of the file to open", "Incorrect password. Try again: %1", url().fileName());
                }
                firstInput = false;

                // if the user presses cancel, abort opening
#if HAVE_KWALLET
                const KPasswordDialog::KPasswordDialogFlags dlgFlags = wallet ? KPasswordDialog::ShowKeepPassword : KPasswordDialog::KPasswordDialogFlags();
#else
                const KPasswordDialog::KPasswordDialogFlags dlgFlags;
#endif
                KPasswordDialog dlg(widget(), dlgFlags);
                dlg.setWindowTitle(i18n("Document Password"));
                dlg.setPrompt(prompt);
                if (!dlg.exec()) {
                    break;
                }
                password = dlg.password();
#if HAVE_KWALLET
                if (wallet) {
                    keep = dlg.keepPassword();
                }
#endif
            }

            // 2. reopen the document using the password
            if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
                openResult = m_document->openDocumentArchive(fileNameToOpen, url(), password);
                isDocumentArchive = true;
            } else {
                openResult = m_document->openDocument(fileNameToOpen, url(), mime, password);
            }

            if (openResult == Document::OpenSuccess) {
                m_documentOpenWithPassword = true;

#if HAVE_KWALLET
                // 3. if the password is correct and the user chose to remember it, store it to the wallet
                if (wallet && /*safety check*/ wallet->isOpen() && keep) {
                    wallet->writePassword(walletKey, password);
                }
#endif
            }
        }
    }

    if (openResult == Document::OpenSuccess) {
        m_fileLastModified = QFileInfo(localFilePath()).lastModified();
        m_warnedAboutModifyingUnsaveableDocument = false;
    }
    return openResult;
}

bool Part::openFile()
{
    const bool swappedBackingFile = m_swapInsteadOfOpening;
    QList<QMimeType> mimes;
    QString fileNameToOpen = localFilePath();
    const bool isstdin = url().isLocalFile() && url().fileName() == QLatin1String("-");
    const QFileInfo fileInfo(fileNameToOpen);
    if ((!isstdin) && (!fileInfo.exists())) {
        return false;
    }
    QMimeDatabase db;
    QMimeType pathMime = db.mimeTypeForFile(fileNameToOpen);
    if (!arguments().mimeType().isEmpty()) {
        QMimeType argMime = db.mimeTypeForName(arguments().mimeType());

        // Select the "childmost" mimetype, if none of them
        // inherits the other trust more what pathMime says
        // but still do a second try if that one fails
        if (argMime.inherits(pathMime.name())) {
            mimes << argMime;
        } else if (pathMime.inherits(argMime.name())) {
            mimes << pathMime;
        } else {
            mimes << pathMime << argMime;
        }

        // text is super annoying because it always succeeds when opening so try to make sure
        // that we don't set it as first mime unless we're really sure it is that.
        // If it could be something else based on the content we try that first but only if that content itself
        // is not text or if it's a supported text child like markdown
        if (mimes[0].inherits(QStringLiteral("text/plain"))) {
            const QMimeType contentMime = db.mimeTypeForFile(fileNameToOpen, QMimeDatabase::MatchContent);
            if (!contentMime.inherits(QStringLiteral("text/plain"))) {
                mimes.prepend(contentMime);
            } else if (contentMime.name() != QLatin1String("text/plain")) {
                const QStringList supportedMimes = m_document->supportedMimeTypes();
                if (supportedMimes.contains(contentMime.name())) {
                    mimes.prepend(contentMime);
                }
            }
        }
    } else {
        mimes << pathMime;
    }

    QMimeType mime;
    Document::OpenResult openResult = Document::OpenError;
    bool isCompressedFile = false;
    while (!mimes.isEmpty() && openResult == Document::OpenError) {
        mime = mimes.takeFirst();
        openResult = doOpenFile(mime, fileNameToOpen, &isCompressedFile);
    }

    bool canSearch = m_document->supportsSearching();
    Q_EMIT mimeTypeChanged(mime);

    // update one-time actions
    const bool ok = openResult == Document::OpenSuccess;
    Q_EMIT enableCloseAction(ok);
    m_find->setEnabled(ok && canSearch);
    m_findNext->setEnabled(ok && canSearch);
    m_findPrev->setEnabled(ok && canSearch);
    // The chat window belongs to the document it was opened for. Saving with
    // a backing-file swap updates that same document, so keep its chat alive.
    if (!swappedBackingFile) {
        stopAiChatWindow();
    }
    m_aiChatWindow->setEnabled(ok);    if (m_save) {
        m_save->setEnabled(ok && !(isstdin || mime.inherits(QStringLiteral("inode/directory"))));
    }
    if (m_saveAs) {
        m_saveAs->setEnabled(ok && !(isstdin || mime.inherits(QStringLiteral("inode/directory"))));
    }
    if (m_addCurrentPageToContents) {
        m_addCurrentPageToContents->setEnabled(ok && !(isstdin || mime.inherits(QStringLiteral("inode/directory"))) && m_document->currentDocument().isLocalFile());
    }
    updatePageEditActions();
    if (ok) {
        refreshTemplateNotes();
    }
    Q_EMIT enablePrintAction(ok && m_document->printingSupport() != Okular::Document::NoPrinting);
    m_printPreview->setEnabled(ok && m_document->printingSupport() != Okular::Document::NoPrinting);
    m_showProperties->setEnabled(ok);
    if (m_openContainingFolder) {
        m_openContainingFolder->setEnabled(ok);
    }
    bool hasEmbeddedFiles = ok && m_document->embeddedFiles() && m_document->embeddedFiles()->count() > 0;
    if (m_showEmbeddedFiles) {
        m_showEmbeddedFiles->setEnabled(hasEmbeddedFiles);
    }
    m_topMessage->setVisible(hasEmbeddedFiles && Okular::Settings::showEmbeddedContentMessages());
    m_migrationMessage->setVisible(m_document->isDocdataMigrationNeeded());

    // Warn the user that XFA forms are not supported yet (NOTE: poppler generator only)
    if (ok && Okular::Settings::showEmbeddedContentMessages() && m_document->metaData(QStringLiteral("HasUnsupportedXfaForm")).toBool() == true) {
        m_formsMessage->setText(i18n("This document has XFA forms, which are currently <b>unsupported</b>."));
        m_formsMessage->setIcon(QIcon::fromTheme(QStringLiteral("dialog-warning")));
        m_formsMessage->setMessageType(KMessageWidget::Warning);
        m_formsMessage->setVisible(true);
    }
    // m_pageView->toggleFormsAction() may be null on dummy mode
    else if (ok && Okular::Settings::showEmbeddedContentMessages() && m_pageView->toggleFormsAction() && m_pageView->toggleFormsAction()->isEnabled()) {
        m_formsMessage->setText(i18n("This document has forms. Click on the button to interact with them, or use View -> Show Forms."));
        m_formsMessage->setMessageType(KMessageWidget::Information);
        m_formsMessage->setVisible(true);
    } else {
        m_formsMessage->setVisible(false);
    }

    if (ok) {
        auto refreshMessage = [this]() {
            KMessageWidget::MessageType messageType;
            QString message;

            std::tie(messageType, message) = SignatureGuiUtils::documentSignatureMessageWidgetText(m_document);

            if (!message.isEmpty()) {
                if (m_embedMode == PrintPreviewMode) {
                    if (Okular::Settings::showEmbeddedContentMessages()) {
                        m_signatureMessage->setText(i18n("All editing and interactive features for this document are disabled. Please save a copy and reopen to edit this document."));
                        m_signatureMessage->setVisible(true);
                    }
                } else {
                    if (Okular::Settings::showEmbeddedContentMessages() || messageType > KMessageWidget::Information) {
                        m_signatureMessage->setMessageType(messageType);
                        m_signatureMessage->setText(message);
                        m_signatureMessage->setVisible(true);
                    }
                }
            }
        };
        refreshMessage();
        for (uint i = 0; i < m_document->pages(); i++) {
            const QList<Okular::FormField *> formFields = m_document->page(i)->formFields();
            for (Okular::FormField *f : formFields) {
                if (f->type() == Okular::FormField::FormSignature) {
                    static_cast<Okular::FormFieldSignature *>(f)->subscribeUpdates(refreshMessage);
                }
            }
        }

        m_printMightDifferMessage->setVisible(false);

        QList<Document::DocumentAdditionalActionType> actionTypes = m_document->documentAdditionalActionTypes();
        if (actionTypes.contains(Document::PrintDocumentStart) || actionTypes.contains(Document::PrintDocumentFinish)) {
            m_printMightDifferMessage->setVisible(true);
        }

        for (uint i = 0; (i < m_document->pages()) && m_printMightDifferMessage->isHidden(); i++) {
            const auto pageAnnots = m_document->page(i)->annotations();
            for (auto *annot : pageAnnots) {
                if (annot->flags() & Okular::Annotation::DenyPrint && !(annot->flags() & Okular::Annotation::Hidden)) {
                    m_printMightDifferMessage->setVisible(true);
                    break;
                }
                if (!(annot->flags() & Okular::Annotation::DenyPrint) && (annot->flags() & Okular::Annotation::Hidden)) {
                    m_printMightDifferMessage->setVisible(true);
                    break;
                }
            }
        }
    }

    if (m_showPresentation) {
        m_showPresentation->setEnabled(ok);
    }
    if (ok) {
        if (m_exportAs) {
            m_exportFormats = m_document->exportFormats();
            QList<Okular::ExportFormat>::ConstIterator it = m_exportFormats.constBegin();
            QList<Okular::ExportFormat>::ConstIterator itEnd = m_exportFormats.constEnd();
            QMenu *menu = m_exportAs->menu();
            for (; it != itEnd; ++it) {
                menu->addAction(actionForExportFormat(*it));
            }
        }
#if HAVE_PURPOSE
        if (m_share) {
            m_shareMenu->model()->setInputData(QJsonObject {{QStringLiteral("mimeType"), mime.name()}, {QStringLiteral("urls"), QJsonArray {url().toString()}}});
            m_shareMenu->model()->setPluginType(QStringLiteral("Export"));
            m_shareMenu->reload();
        }
#endif
        if (isCompressedFile) {
            m_realUrl = url();
        }
#ifdef OKULAR_KEEP_FILE_OPEN
        if (keepFileOpen())
            m_keeper->open(fileNameToOpen);
#endif

        // Tries to find the text passed from terminal after the file is open
        if (!m_textToFindOnOpen.isEmpty()) {
            m_findBar->startSearch(m_textToFindOnOpen);
            m_textToFindOnOpen = QString();
        }
    }
    if (m_exportAsText) {
        m_exportAsText->setEnabled(ok && m_document->canExportToText());
    }
    if (m_exportAsImages) {
        m_exportAsImages->setEnabled(ok && m_document->canRenderToImage());
    }
    if (m_compressPdf) m_compressPdf->setEnabled(ok && bool(m_document->pdfCompressor()));
    if (m_exportAsFlattenedPdf) {
        m_exportAsFlattenedPdf->setEnabled(ok && m_document->canExportFlattenedPdf());
    }
    if (m_exportAs) {
        m_exportAs->setEnabled(ok);
    }
#if HAVE_PURPOSE
    if (m_share) {
        m_share->setEnabled(ok);
    }
#endif

    // update viewing actions
    updateViewActions();

    m_fileWasRemoved = false;

    if (!ok) {
        // if can't open document, update windows so they display blank contents
        m_pageView->viewport()->update();
        m_thumbnailList->update();
        setUrl(QUrl());
        return false;
    }

    // set the file to the fileWatcher
    if (url().isLocalFile()) {
        setFileToWatch(localFilePath());
    }

    // if the 'OpenTOC' flag is set, open the TOC
    if (m_document->metaData(QStringLiteral("OpenTOC")).toBool() && m_tocEnabled && m_sidebar->currentItem() != m_toc) {
        m_sidebar->setCurrentItem(m_toc);
    }
    // if the 'StartFullScreen' flag is set and we're not in viewer widget mode, or the command line flag was
    // specified, start presentation
    const bool presentationBecauseOfDocumentMetadata = (m_embedMode != ViewerWidgetMode) && m_document->metaData(QStringLiteral("StartFullScreen")).toBool();
    if ((presentationBecauseOfDocumentMetadata || m_cliPresentation) && !m_isReloading) {
        bool goAheadWithPresentationMode = true;
        if (!m_cliPresentation) {
            const QString text = i18n(
                "This document wants to be shown full screen.\n"
                "Leave normal mode and enter presentation mode?");
            const QString caption = i18n("Request to Change Viewing Mode");
            const KGuiItem yesItem = KGuiItem(i18n("Enter Presentation Mode"), QStringLiteral("dialog-ok"));
            const KGuiItem noItem = KGuiItem(i18n("Deny Request"), QStringLiteral("dialog-cancel"));
            const int result = KMessageBox::questionTwoActions(widget(), text, caption, yesItem, noItem);
            if (result == KMessageBox::SecondaryAction) {
                goAheadWithPresentationMode = false;
            }
        }
        m_cliPresentation = false;
        if (goAheadWithPresentationMode) {
            QMetaObject::invokeMethod(this, "slotShowPresentation", Qt::QueuedConnection);
        }
    }
    m_generatorGuiClient = factory() ? m_document->guiClient() : nullptr;
    if (m_generatorGuiClient) {
        factory()->addClient(m_generatorGuiClient);
    }
    if (m_cliPrint) {
        m_cliPrint = false;
        slotPrint();
    } else if (m_cliPrintAndExit) {
        slotPrint();
    }
    return true;
}

bool Part::openUrl(const QUrl &url)
{
    return openUrl(url, false /* swapInsteadOfOpening */);
}

bool Part::openUrl(const QUrl &_url, bool swapInsteadOfOpening)
{
    if (m_generatingReadingViews) return false;
    /* Store swapInsteadOfOpening, so that closeUrl and openFile will be able
     * to read it */
    m_swapInsteadOfOpening = swapInsteadOfOpening;

    // The subsequent call to closeUrl clears the arguments.
    // We want to save them and restore them later.
    const KParts::OpenUrlArguments args = arguments();

    // Close current document if any
    if (!closeUrl()) {
        return false;
    }

    setArguments(args);

    QUrl url(_url);
    if (url.hasFragment()) {
        m_urlWithFragment = _url;
        const QString dest = url.fragment(QUrl::FullyDecoded);
        bool ok = true;
        int page = dest.toInt(&ok);

        if (!ok) {
            const QList<QStringView> parameters = QStringView(dest).split(QLatin1Char('&'));
            for (const QStringView parameter : parameters) {
                if (parameter.startsWith(QLatin1String("page="), Qt::CaseInsensitive)) {
                    page = QStringView(dest).mid(5).toInt(&ok);
                }
            }
        }

        if (ok) {
            Okular::DocumentViewport vp(page - 1);
            vp.rePos.enabled = true;
            vp.rePos.normalizedX = 0;
            vp.rePos.normalizedY = 0;
            vp.rePos.pos = Okular::DocumentViewport::TopLeft;
            m_document->setNextDocumentViewport(vp);
        } else {
            m_document->setNextDocumentDestination(dest);
        }
        url.setFragment(QString());
    } else {
        m_urlWithFragment.clear();
    }

    // this calls in sequence the 'closeUrl' and 'openFile' methods
    bool openOk = KParts::ReadWritePart::openUrl(url);

    if (openOk) {
        m_viewportDirty.pageNumber = -1;

        setWindowTitleFromDocument();
    } else {
        if (m_urlWithFragment.isValid() && m_urlWithFragment.isLocalFile()) {
            openOk = tryOpeningUrlWithFragmentAsName();
        } else {
            resetStartArguments();
            /* TRANSLATORS: Adding the reason (%2) why the opening failed (if any). */
            const QString errorMessageString = i18n("Could not open %1. %2", url.toDisplayString(), QStringLiteral("\n%1").arg(m_document->openError()));
            if (swapInsteadOfOpening) {
                // A modal dialog here would re-enter the event loop while a save
                // is still unwinding its backing-file transition.
                errorMessage(errorMessageString);
            } else {
                KMessageBox::error(widget(), errorMessageString);
            }
        }
    }

    return openOk;
}

bool Part::tryOpeningUrlWithFragmentAsName()
{
    QUrl url = m_urlWithFragment;
    url.setPath(url.path() + QLatin1Char('#') + url.fragment());
    url.setFragment(QString());
    return openUrl(url);
}

bool Part::queryClose()
{
    if (m_generatingReadingViews) return false;
    if (!isReadWrite() || !isModified()) {
        return true;
    }

    // TODO When we get different saving backends we need to query the backend
    // as to if it can save changes even if the open file has been modified,
    // since we only have poppler as saving backend for now we're skipping that check
    if (m_fileLastModified != QFileInfo(localFilePath()).lastModified()) {
        int res;
        if (m_isReloading) {
            res = KMessageBox::warningContinueCancel(widget(),
                                                     xi18nc("@info",
                                                            "The file <filename>%1</filename> has unsaved changes but has been modified by another program. Reloading it "
                                                            "will replace the unsaved changes with the changes made in the other "
                                                            "program.<nl/><nl/>Do you want to continue reloading the file?",
                                                            url().fileName()),
                                                     i18n("File Changed"),
                                                     KGuiItem(i18n("Continue Reloading")), // <- KMessageBox::Continue
                                                     KGuiItem(i18n("Abort Reloading")));
        } else {
            res = KMessageBox::warningContinueCancel(widget(),
                                                     xi18nc("@info",
                                                            "The file <filename>%1</filename> has unsaved changes but has been modified by another program. Closing it "
                                                            "will replace the unsaved changes with the changes made in the other "
                                                            "program.<nl/><nl/>Do you want to continue closing the file?",
                                                            url().fileName()),
                                                     i18n("File Changed"),
                                                     KGuiItem(i18n("Continue Closing")), // <- KMessageBox::Continue
                                                     KGuiItem(i18n("Abort Closing")));
        }
        return res == KMessageBox::Continue;
    }

    // Not all things are saveable (e.g. files opened from stdin, folders)
    if (m_save->isEnabled()) {
        const int res = KMessageBox::warningTwoActionsCancel(widget(), i18n("Do you want to save your changes to \"%1\" or discard them?", url().fileName()), i18n("Close Document"), KStandardGuiItem::save(), KStandardGuiItem::discard());

        switch (res) {
        case KMessageBox::PrimaryAction: // Save
            saveFile();
            return !isModified();          // Only allow closing if file was really saved
        case KMessageBox::SecondaryAction: // Discard
            return true;
        default: // Cancel
            return false;
        }
    } else {
        return true;
    }
}

bool Part::closeUrl(bool promptToSave)
{
    if (m_generatingReadingViews) return false;
    if (m_swapInsteadOfOpening) {
        // If we're swapping the backing file, we don't want to close the
        // current one when openUrl() calls us internally
        return true; // pretend it worked
    }

#if HAVE_NEW_SIGNATURE_API
    if (m_signingPageView) {
        m_signingPageView->cancelSigning();
        m_signingPageView = nullptr;
        m_signatureInProgressMessage->setVisible(false);
    }
#endif

    if (promptToSave && !queryClose()) {
        return false;
    }

    // PageViewItems are destroyed by the upcoming document setup change.
    // End any in-progress gesture first so the shared annotator cannot retain
    // a locked item or engine that points into the old page layout.
    if (m_pageView && m_pageView->annotator()) {
        m_pageView->annotator()->detachAnnotation();
    }

    if (m_documentWorkspace && !m_isReloading) {
        m_documentWorkspace->closeAllAuxiliaryViews();
        m_documentWorkspace->setMainViewTitle(i18nc("@title:frame", "Document"));
        m_reloadWorkspaceViewStates.clear();
        m_reloadWorkspaceActiveView = nullptr;
    }

    m_document->setHistoryClean(true);

    if (!m_temporaryLocalFile.isNull() && m_temporaryLocalFile != localFilePath()) {
        QFile::remove(m_temporaryLocalFile);
        m_temporaryLocalFile.clear();
    }

    slotHidePresentation();
    Q_EMIT enableCloseAction(false);
    m_find->setEnabled(false);
    m_findNext->setEnabled(false);
    m_findPrev->setEnabled(false);
    if (m_aiChatWindow) {
        m_aiChatWindow->setEnabled(false);
    }
    stopAiChatWindow();
    if (m_save) {
        m_save->setEnabled(false);
    }
    if (m_saveAs) {
        m_saveAs->setEnabled(false);
    }
    if (m_addCurrentPageToContents) {
        m_addCurrentPageToContents->setEnabled(false);
    }
    if (m_insertBlankPageAfterCurrentPage) {
        m_insertBlankPageAfterCurrentPage->setEnabled(false);
    }
    if (m_insertPage) {
        m_insertPage->setEnabled(false);
    }
    if (m_duplicateCurrentPage) {
        m_duplicateCurrentPage->setEnabled(false);
    }
    if (m_deleteCurrentPage) {
        m_deleteCurrentPage->setEnabled(false);
    }
    m_printPreview->setEnabled(false);
    m_showProperties->setEnabled(false);
    if (m_showEmbeddedFiles) {
        m_showEmbeddedFiles->setEnabled(false);
    }
    if (m_exportAs) {
        m_exportAs->setEnabled(false);
    }
    if (m_exportAsText) {
        m_exportAsText->setEnabled(false);
    }
    if (m_exportAsImages) {
        m_exportAsImages->setEnabled(false);
    }
    if (m_compressPdf) m_compressPdf->setEnabled(false);
    if (m_exportAsFlattenedPdf) {
        m_exportAsFlattenedPdf->setEnabled(false);
    }
    m_exportFormats.clear();
    if (m_exportAs) {
        QMenu *menu = m_exportAs->menu();
        QList<QAction *> acts = menu->actions();
        int num = acts.count();
        for (int i = 1; i < num; ++i) {
            if (acts.at(i) == m_exportAsImages || acts.at(i) == m_exportAsFlattenedPdf) {
                continue;
            }
            menu->removeAction(acts.at(i));
            delete acts.at(i);
        }
    }
#if HAVE_PURPOSE
    if (m_share) {
        m_share->setEnabled(false);
        m_shareMenu->clear();
    }
#endif
    if (m_showPresentation) {
        m_showPresentation->setEnabled(false);
    }
    Q_EMIT setWindowCaption(QLatin1String(""));
    Q_EMIT enablePrintAction(false);
    m_realUrl = QUrl();
    if (url().isLocalFile()) {
        unsetFileToWatch();
    }
    m_fileWasRemoved = false;
    if (m_generatorGuiClient) {
        factory()->removeClient(m_generatorGuiClient);
    }
    m_generatorGuiClient = nullptr;
    m_document->closeDocument();
    m_fileLastModified = QDateTime();
    updateViewActions();
    delete m_tempfile;
    m_tempfile = nullptr;
    if (widget()) {
        m_searchWidget->clearText();
        m_migrationMessage->setVisible(false);
        m_topMessage->setVisible(false);
        m_formsMessage->setVisible(false);
        m_signatureMessage->setVisible(false);
    }
#ifdef OKULAR_KEEP_FILE_OPEN
    m_keeper->close();
#endif
    bool r = KParts::ReadWritePart::closeUrl();
    setUrl(QUrl());

    return r;
}

bool Part::closeUrl()
{
    return closeUrl(true);
}

void Part::guiActivateEvent(KParts::GUIActivateEvent *event)
{
    updateViewActions();

    KParts::ReadWritePart::guiActivateEvent(event);

    setWindowTitleFromDocument();

    if (event->activated()) {
        QObject::disconnect(m_modeToolBarFactoryConnection);
        if (factory()) {
            m_modeToolBarFactoryConnection = connect(factory(), &KXMLGUIFactory::makingChanges, this, [this](bool changing) {
                // XMLGUI restores saved toolbar positions during merging. Apply
                // our row/order only after that work, and only for active clients.
                if (!changing && factory()) {
                    setEditingMode(m_editingMode);
                }
            }, Qt::QueuedConnection);
        }
        setEditingMode(m_editingMode);
        rebuildBookmarkMenu();
        if (auto *mainWindow = findMainWindow()) {
            for (auto *toolbar : mainWindow->toolBars()) {
                ToolbarButtonHeight::install(toolbar);
            }
        }
    }
}

void Part::close()
{
    if (m_embedMode == NativeShellMode) {
        closeUrl();
    } else {
        KMessageBox::information(widget(), i18n("This link points to a close document action that does not work when using the embedded viewer."), QString(), QStringLiteral("warnNoCloseIfNotInOkular"));
    }
}

void Part::cannotQuit()
{
    KMessageBox::information(widget(), i18n("This link points to a quit application action that does not work when using the embedded viewer."), QString(), QStringLiteral("warnNoQuitIfNotInOkular"));
}

void Part::slotShowLeftPanel()
{
    bool showLeft = m_showLeftPanel->isChecked();
    Okular::Settings::setShowLeftPanel(showLeft);
    Okular::Settings::self()->save();
    // show/hide left panel
    m_sidebar->setSidebarVisibility(showLeft);
}

void Part::slotShowBottomBar()
{
    const bool showBottom = m_showBottomBar->isChecked();
    Okular::Settings::setShowBottomBar(showBottom);
    Okular::Settings::self()->save();
    // show/hide bottom bar
    m_bottomBar->setVisible(showBottom);
}

void Part::slotFileDirty(const QString &path)
{
    // Nested progress/confirmation dialogs still dispatch file-watcher events.
    // Do not publish results from a snapshot if the source changes meanwhile.
    if (m_generatingReadingViews) m_readingViewDetectionInvalidated = true;
    // The beauty of this is that each start cancels the previous one.
    // This means that timeout() is only fired when there have
    // no changes to the file for the last 750 millisecs.
    // This ensures that we don't update on every other byte that gets
    // written to the file.
    if (path == localFilePath()) {
        // Only start watching the file in case if it wasn't removed
        if (QFile::exists(localFilePath())) {
            m_dirtyHandler->start(750);
        } else {
            m_fileWasRemoved = true;
        }
    } else {
        const QFileInfo fi(localFilePath());
        if (fi.absolutePath() == path) {
            // Our parent has been dirtified
            if (!QFile::exists(localFilePath())) {
                m_fileWasRemoved = true;
            } else if (m_fileWasRemoved && QFile::exists(localFilePath())) {
                // we need to watch the new file
                unsetFileToWatch();
                setFileToWatch(localFilePath());
                m_dirtyHandler->start(750);
            }
        } else if (fi.isSymLink() && fi.symLinkTarget() == path) {
            if (QFile::exists(fi.symLinkTarget())) {
                m_dirtyHandler->start(750);
            } else {
                m_fileWasRemoved = true;
            }
        }
    }
}

// Attempt to reload the document, one or more times, optionally from a different URL
bool Part::slotAttemptReload(bool oneShot, const QUrl &newUrl)
{
    if (m_generatingReadingViews) {
        m_readingViewDetectionInvalidated = true;
        if (!oneShot) m_dirtyHandler->start(750);
        return false;
    }
    // Skip reload when another reload is already in progress
    if (m_isReloading) {
        return false;
    }
    QScopedValueRollback<bool> rollback(m_isReloading, true);

    bool tocReloadPrepared = false;

    // do the following the first time the file is reloaded
    if (m_viewportDirty.pageNumber == -1) {
        // store the url of the current document
        m_oldUrl = newUrl.isEmpty() ? url() : newUrl;

        // store the current viewport
        m_viewportDirty = m_document->viewport();

        // Keep the existing workspace alive across a reload so auxiliary tab
        // titles, ordering, promotion state, and action wiring are preserved.
        // Navigation history has always been reset by reload; restore only the
        // current viewport of each frame, matching the legacy main-view rule.
        m_reloadWorkspaceViewStates.clear();
        m_reloadWorkspaceActiveView = m_documentWorkspace ? m_documentWorkspace->activeView() : nullptr;
        if (m_documentWorkspace) {
            auto rememberView = [this](PageView *view) {
                if (view) {
                    m_reloadWorkspaceViewStates.append({view, view->documentViewport()});
                }
            };
            rememberView(m_documentWorkspace->mainView());
            for (PageView *view : m_documentWorkspace->auxiliaryViews()) {
                rememberView(view);
            }
        }

        // store the current toolbox pane
        m_dirtyToolboxItem = m_sidebar->currentItem();
        m_wasSidebarVisible = m_sidebar->isSidebarVisible();

        // store if presentation view was open
        m_wasPresentationOpen = (m_presentationWidget != nullptr);

        // preserves the toc state after reload
        m_toc->prepareForReload();
        tocReloadPrepared = true;

        // store the page rotation
        m_dirtyPageRotation = m_document->rotation();

        // inform the user about the operation in progress
        // TODO: Remove this line and integrate reload info in queryClose
        m_pageView->displayMessage(i18n("Reloading the document…"));
    }

    // close and (try to) reopen the document
    if (!closeUrl()) {
        m_viewportDirty.pageNumber = -1;
        m_reloadWorkspaceViewStates.clear();
        m_reloadWorkspaceActiveView = nullptr;

        if (tocReloadPrepared) {
            m_toc->rollbackReload();
        }
        return false;
    }

    if (tocReloadPrepared) {
        m_toc->finishReload();
    }

#if HAVE_NEW_SIGNATURE_API
    m_signatureInProgressMessage->setVisible(false);
#endif

    // inform the user about the operation in progress
    m_pageView->displayMessage(i18n("Reloading the document…"));

    bool reloadSucceeded = false;

    if (KParts::ReadWritePart::openUrl(m_oldUrl)) {
        // on successful opening, restore the previous viewport
        if (m_viewportDirty.pageNumber >= (int)m_document->pages()) {
            m_viewportDirty.pageNumber = (int)m_document->pages() - 1;
        }
        m_document->setViewport(m_viewportDirty);
        const int lastPage = static_cast<int>(m_document->pages()) - 1;
        if (lastPage >= 0) {
            for (const ReloadWorkspaceViewState &state : std::as_const(m_reloadWorkspaceViewStates)) {
                if (!state.view) {
                    continue;
                }
                DocumentViewport viewport = state.viewport;
                viewport.pageNumber = qBound(0, viewport.pageNumber, lastPage);
                state.view->goToDocumentViewport(viewport, false, false);
                const QPointer<PageView> view = state.view;
                QTimer::singleShot(0, state.view, [view, viewport] {
                    if (!view) {
                        return;
                    }
                    const auto restoreViewport = [view, viewport] {
                        if (view) {
                            view->goToDocumentViewport(viewport, false, false);
                        }
                    };
                    // Reopening a document queues PageView layout work.  In a
                    // split workspace that delayed resize can otherwise run
                    // after the immediate restoration and select a neighboring
                    // page as the new center.  Apply the durable viewport once
                    // the real layout has settled.
                    if (QTimer *resizeTimer = view->findChild<QTimer *>(QStringLiteral("delayResizeEventTimer")); resizeTimer && resizeTimer->isActive()) {
                        connect(resizeTimer, &QTimer::timeout, view, restoreViewport, Qt::SingleShotConnection);
                    } else {
                        restoreViewport();
                    }
                });
            }
        }
        if (m_reloadWorkspaceActiveView) {
            m_reloadWorkspaceActiveView->setFocus(Qt::OtherFocusReason);
        }
        m_reloadWorkspaceViewStates.clear();
        m_reloadWorkspaceActiveView = nullptr;
        m_oldUrl = QUrl();
        m_viewportDirty.pageNumber = -1;
        m_document->setRotation(m_dirtyPageRotation);
        if (m_sidebar->currentItem() != m_dirtyToolboxItem) {
            m_sidebar->setCurrentItem(m_dirtyToolboxItem);
        }
        if (m_sidebar->isSidebarVisible() != m_wasSidebarVisible) {
            m_sidebar->setSidebarVisibility(m_wasSidebarVisible);
        }
        if (m_wasPresentationOpen) {
            slotShowPresentation();
        }
        Q_EMIT enablePrintAction(true && m_document->printingSupport() != Okular::Document::NoPrinting);

        reloadSucceeded = true;
    } else if (!oneShot) {
        // start watching the file again (since we dropped it on close)
        setFileToWatch(localFilePath());
        m_dirtyHandler->start(750);
    }

    return reloadSucceeded;
}

void Part::updateViewActions()
{
    bool opened = m_document->pages() > 0;
    PageView *activeView = workspaceActivePageView();
    m_openAuxiliaryView->setEnabled(opened && activeView);
    if (PageViewAnnotator *annotator = activeView ? activeView->annotator() : nullptr) {
        annotator->setPageView(activeView);
        const bool allowTools = opened && m_document->isAllowed(Okular::AllowNotes);
        annotator->setToolsEnabled(allowTools);
        annotator->setTextToolsEnabled(allowTools && m_document->supportsSearching());
    }
    if (QAction *signature = actionCollection()->action(QStringLiteral("add_digital_signature"))) {
        signature->setEnabled(opened && activeView && m_document->canSign());
    }
    const int currentPage = activeView ? activeView->displayedPageNumber() : static_cast<int>(m_document->currentPage());
    const int pageCount = activeView ? activeView->displayedPageCount() : static_cast<int>(m_document->pages());
    if (m_readByViews) {
        const QSignalBlocker blocker(m_readByViews);
        m_readByViews->setChecked(activeView && activeView->readingViewMode());
        m_readByViews->setEnabled(opened && activeView);
    }
#ifdef OKULAR_ENABLE_MINIBAR
    m_progressWidget->setPageView(activeView);
#endif
    if (opened) {
        m_gotoPage->setEnabled(pageCount > 1);

        // Check if you are at the beginning or not
        if (currentPage != 0) {
            m_beginningOfDocument->setEnabled(true);
            m_prevPage->setEnabled(true);
        } else {
            if (activeView && activeView->verticalScrollBar()->value() != 0) {
                // The page isn't at the very beginning
                m_beginningOfDocument->setEnabled(true);
            } else {
                // The page is at the very beginning of the document
                m_beginningOfDocument->setEnabled(false);
            }
            // The document is at the first page, you can go to a page before
            m_prevPage->setEnabled(false);
        }

        if (pageCount == currentPage + 1) {
            // If you are at the end, disable go to next page
            m_nextPage->setEnabled(false);
            if (activeView && activeView->verticalScrollBar()->value() == activeView->verticalScrollBar()->maximum()) {
                // If you are the end of the page of the last document, you can't go to the last page
                m_endOfDocument->setEnabled(false);
            } else {
                // Otherwise you can move to the endif
                m_endOfDocument->setEnabled(true);
            }
        } else {
            // If you are not at the end, enable go to next page
            m_nextPage->setEnabled(true);
            m_endOfDocument->setEnabled(true);
        }

        if (m_historyBack) {
            m_historyBack->setEnabled(activeView && !activeView->viewportHistoryAtBegin());
        }
        if (m_historyNext) {
            m_historyNext->setEnabled(activeView && !activeView->viewportHistoryAtEnd());
        }
        m_reload->setEnabled(true);
        if (m_copy) {
            m_copy->setEnabled(true);
        }
        if (m_pasteAnnotation) {
            m_pasteAnnotation->setEnabled(true);
        }
        if (m_copyWithoutLineBreaks) {
            m_copyWithoutLineBreaks->setEnabled(true);
        }
        if (m_selectAll) {
            m_selectAll->setEnabled(true);
        }
        if (m_selectCurrentPage) {
            m_selectCurrentPage->setEnabled(true);
        }
    } else {
        m_gotoPage->setEnabled(false);
        m_beginningOfDocument->setEnabled(false);
        m_endOfDocument->setEnabled(false);
        m_prevPage->setEnabled(false);
        m_nextPage->setEnabled(false);
        if (m_historyBack) {
            m_historyBack->setEnabled(false);
        }
        if (m_historyNext) {
            m_historyNext->setEnabled(false);
        }
        m_reload->setEnabled(false);
        if (m_copy) {
            m_copy->setEnabled(false);
        }
        if (m_pasteAnnotation) {
            m_pasteAnnotation->setEnabled(false);
        }
        if (m_copyWithoutLineBreaks) {
            m_copyWithoutLineBreaks->setEnabled(false);
        }
        if (m_selectAll) {
            m_selectAll->setEnabled(false);
        }
        if (m_selectCurrentPage) {
            m_selectCurrentPage->setEnabled(false);
        }
    }

    if (factory()) {
        QWidget *menu = factory()->container(QStringLiteral("menu_okular_part_viewer"), this);
        if (menu) {
            menu->setEnabled(opened);
        }

        menu = factory()->container(QStringLiteral("view_orientation"), this);
        if (menu) {
            menu->setEnabled(opened);
        }
    }
    Q_EMIT viewerMenuStateChange(opened);

    updateBookmarksActions();
}

void Part::updateBookmarksActions()
{
    bool opened = m_document->pages() > 0;
    if (opened) {
        PageView *activeView = workspaceActivePageView();
        const DocumentViewport viewport = activeView ? activeView->documentViewport() : m_document->viewport();
        m_addBookmark->setEnabled(true);
        if (m_document->bookmarkManager()->isBookmarked(viewport)) {
            m_addBookmark->setText(i18n("Remove Bookmark"));
            m_addBookmark->setIcon(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))));
            m_renameBookmark->setEnabled(true);
        } else {
            m_addBookmark->setText(m_addBookmarkText);
            m_addBookmark->setIcon(m_addBookmarkIcon);
            m_renameBookmark->setEnabled(false);
        }
    } else {
        m_addBookmark->setEnabled(false);
        m_addBookmark->setText(m_addBookmarkText);
        m_addBookmark->setIcon(m_addBookmarkIcon);
        m_renameBookmark->setEnabled(false);
    }
}

void Part::enableTOC(bool enable)
{
    if (!enable) {
        m_tocEnabled = false;
        return;
    }

    if (m_tocEnabled) {
        return;
    }

    m_sidebar->addItem(m_toc, QIcon::fromTheme(QApplication::isLeftToRight() ? QStringLiteral("format-justify-left") : QStringLiteral("format-justify-right")), i18n("Contents"));
    m_tocEnabled = true;

    // If present, show the TOC when a document is opened
    if (m_sidebar->currentItem() != m_toc) {
        m_sidebar->setCurrentItem(m_toc);
    }
}

void Part::slotRebuildBookmarkMenu()
{
    rebuildBookmarkMenu();
}

void Part::enableLayers(bool enable)
{
    if (!enable) {
        return;
    }

    m_sidebar->addItem(m_layers, QIcon::fromTheme(QStringLiteral("format-list-unordered")), i18n("Layers"));
}

void Part::enableSidebarSignaturesItem(bool enable)
{
    if (!enable) {
        return;
    }

    m_sidebar->addItem(m_signaturePanel, QIcon::fromTheme(QStringLiteral("application-pkcs7-signature")), i18n("Signatures"));
}

void Part::slotShowFindBar()
{
    m_findBar->show();
    m_findBar->focusAndSetCursor();
    m_closeFindBar->setEnabled(true);
}

void Part::slotHideFindBar()
{
    if (m_findBar->maybeHide()) {
        if (PageView *view = workspaceActivePageView()) {
            view->setFocus();
        }
        m_closeFindBar->setEnabled(false);
    }
}

namespace
{
QString aiDocumentTitle(const QUrl &url)
{
    const QString name = url.fileName();
    return name.isEmpty() ? i18n("Untitled") : name;
}

#ifdef Q_OS_WIN
struct ActivateChatWindowData {
    DWORD processId;
    bool found;
};

BOOL CALLBACK activateChatWindowProc(HWND window, LPARAM parameter)
{
    auto *data = reinterpret_cast<ActivateChatWindowData *>(parameter);
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (processId == data->processId && IsWindowVisible(window)) {
        ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(window);
        BringWindowToTop(window);
        data->found = true;
        return FALSE;
    }
    return TRUE;
}

void activateAiChatWindow(qint64 processId)
{
    if (processId <= 0)
        return;
    ActivateChatWindowData data{DWORD(processId), false};
    EnumWindows(activateChatWindowProc, reinterpret_cast<LPARAM>(&data));
}
#endif

// The chat window ships next to the application once packaged; during
// development it lives in the checkout. Search upward for both layouts.
QString findAiChatExecutable()
{
    const QString fromEnvironment = qEnvironmentVariable("MENGSHEE_AI_CHAT");
    if (!fromEnvironment.isEmpty() && QFileInfo::exists(fromEnvironment)) {
        return fromEnvironment;
    }
    QDir directory(QCoreApplication::applicationDirPath());
    for (int depth = 0; depth < 6; ++depth) {
        const QStringList candidates = {
            directory.filePath(QStringLiteral("mengshee-ai-chat.exe")),
            directory.filePath(QStringLiteral("ai-chat/src-tauri/target/release/mengshee-ai-chat.exe")),
            directory.filePath(QStringLiteral("ai-chat/src-tauri/target/debug/mengshee-ai-chat.exe")),
        };
        for (const QString &candidate : candidates) {
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
        if (!directory.cdUp()) {
            break;
        }
    }
    return {};
}
}

void Part::stopAiChatWindow()
{
    if (!m_aiChatProcess) {
        return;
    }
    if (m_aiBridge) {
        m_aiBridge->setSender(AiBridge::Sender());
    }
    m_aiChatOutput.clear();
    QProcess *process = m_aiChatProcess;
    m_aiChatProcess = nullptr;
    if (process->state() != QProcess::NotRunning) {
        process->terminate();
        if (!process->waitForFinished(1500)) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
    process->deleteLater();
}

void Part::slotShowAiChatWindow()
{
    if (!m_aiBridge) {
        return;
    }
    if (m_aiChatProcess && m_aiChatProcess->state() != QProcess::NotRunning) {
#ifdef Q_OS_WIN
        activateAiChatWindow(m_aiChatProcess->processId());
#endif
        return;
    }
    const QString executable = findAiChatExecutable();
    if (executable.isEmpty()) {
        KMessageBox::information(widget(), i18n("The AI chat window was not found. Set MENGSHEE_AI_CHAT to its path, or build it in ai-chat."));
        return;
    }
    const QString documentPath = url().toLocalFile();
    const QString documentTitle = m_aiDocumentTitle.isEmpty() ? aiDocumentTitle(url()) : m_aiDocumentTitle;
    if (m_aiBridge) {
        m_aiBridge->setDocumentIdentity(m_aiDocumentId, documentTitle);
    }
    m_aiChatProcess = new QProcess(this);
    m_aiChatProcess->setProgram(executable);
    m_aiChatProcess->setWorkingDirectory(QFileInfo(executable).absolutePath());
    QStringList arguments;
    if (!documentPath.isEmpty()) {
        arguments << QStringLiteral("--document") << documentPath;
    }
    arguments << QStringLiteral("--document-id") << m_aiDocumentId;
    arguments << QStringLiteral("--document-title") << documentTitle;
#ifdef Q_OS_WIN
    if (QWidget *topLevel = widget()->window()) {
        arguments << QStringLiteral("--parent-hwnd") << QString::number(quintptr(topLevel->effectiveWinId()));
    }
#endif
    m_aiChatProcess->setArguments(arguments);
    // The window talks to this reader over its standard streams: one JSON
    // object per line. This is the same on every platform.
    QProcess *process = m_aiChatProcess;
    m_aiChatOutput.clear();
    m_aiBridge->setSender([process](const QByteArray &line) {
        if (process->state() == QProcess::Running) {
            process->write(line);
        }
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (m_aiChatProcess != process) {
            return;
        }
        m_aiChatOutput += process->readAllStandardOutput();
        int newline = m_aiChatOutput.indexOf('\n');
        while (newline >= 0) {
            const QByteArray line = m_aiChatOutput.left(newline);
            m_aiChatOutput.remove(0, newline + 1);
            if (m_aiBridge) {
                m_aiBridge->receive(line);
            }
            newline = m_aiChatOutput.indexOf('\n');
        }
    });
    connect(process, &QProcess::readyReadStandardError, this, [process] {
        const QByteArray error = process->readAllStandardError().trimmed();
        if (!error.isEmpty()) {
            qWarning() << "AI chat window:" << error;
        }
    });
    connect(process, &QProcess::finished, this, [this, process] {
        process->deleteLater();
        if (m_aiChatProcess != process) {
            return;
        }
        if (m_aiBridge) {
            m_aiBridge->setSender(AiBridge::Sender());
        }
        m_aiChatOutput.clear();
        m_aiChatProcess = nullptr;
    });
    process->start();
    if (!process->waitForStarted(3000)) {
        m_aiBridge->setSender(AiBridge::Sender());
        KMessageBox::information(widget(), i18n("The AI chat window could not be started."));
        process->deleteLater();
        m_aiChatProcess = nullptr;
    }
}

// BEGIN go to page dialog
class GotoPageDialog : public QDialog
{
    Q_OBJECT

public:
    GotoPageDialog(QWidget *p, int current, int max)
        : QDialog(p)
    {
        setWindowTitle(i18n("Go to Page"));
        buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

        QVBoxLayout *topLayout = new QVBoxLayout(this);
        topLayout->setContentsMargins(6, 6, 6, 6);
        QHBoxLayout *midLayout = new QHBoxLayout();
        spinbox = new QSpinBox(this);
        spinbox->setRange(1, max);
        spinbox->setValue(current);
        spinbox->setFocus();

        slider = new QSlider(Qt::Horizontal, this);
        slider->setRange(1, max);
        slider->setValue(current);
        slider->setSingleStep(1);
        slider->setTickPosition(QSlider::TicksBelow);
        slider->setTickInterval(max / 10);

        connect(slider, &QSlider::valueChanged, spinbox, &QSpinBox::setValue);
        connect(spinbox, &QSpinBox::valueChanged, slider, &QSlider::setValue);

        QLabel *label = new QLabel(i18n("&Page:"), this);
        label->setBuddy(spinbox);
        topLayout->addWidget(label);
        topLayout->addLayout(midLayout);
        midLayout->addWidget(slider);
        midLayout->addWidget(spinbox);

        // A little bit extra space
        topLayout->addStretch(10);
        topLayout->addWidget(buttonBox);
        spinbox->setFocus();
    }

    int getPage() const
    {
        return spinbox->value();
    }

protected:
    QSpinBox *spinbox;
    QSlider *slider;
    QDialogButtonBox *buttonBox;
};
// END go to page dialog

void Part::slotGoToPage()
{
    PageView *activeView = workspaceActivePageView();
    if (!activeView) {
        return;
    }
    if (activeView->displayedPageCount() < 1) {
        return;
    }
    GotoPageDialog pageDialog(activeView, activeView->displayedPageNumber() + 1, activeView->displayedPageCount());
    if (pageDialog.exec() == QDialog::Accepted) {
        activeView->goToDisplayedPage(pageDialog.getPage() - 1);
    }
}

void Part::slotPreviousPage()
{
    PageView *activeView = workspaceActivePageView();
    if (m_document->isOpened() && activeView && activeView->displayedPageNumber() > 0) {
        activeView->goToDisplayedPage(activeView->displayedPageNumber() - 1);
    }
}

void Part::slotNextPage()
{
    PageView *activeView = workspaceActivePageView();
    if (m_document->isOpened() && activeView && activeView->displayedPageNumber() < activeView->displayedPageCount() - 1) {
        activeView->goToDisplayedPage(activeView->displayedPageNumber() + 1);
    }
}

void Part::slotGotoFirst()
{
    if (PageView *activeView = workspaceActivePageView(); m_document->isOpened() && activeView) {
        activeView->goToDisplayedPage(0);
        m_beginningOfDocument->setEnabled(false);
    }
}

void Part::slotGotoLast()
{
    if (PageView *activeView = workspaceActivePageView(); m_document->isOpened() && activeView) {
        activeView->goToDisplayedPage(activeView->displayedPageCount() - 1, true);
        m_endOfDocument->setEnabled(false);
    }
}

void Part::slotHistoryBack()
{
    PageView *activeView = workspaceActivePageView();
    if (activeView) {
        activeView->goToPreviousViewport();
        updateViewActions();
    }
}

void Part::slotHistoryNext()
{
    PageView *activeView = workspaceActivePageView();
    if (activeView) {
        activeView->goToNextViewport();
        updateViewActions();
    }
}

void Part::slotAddBookmark()
{
    PageView *activeView = workspaceActivePageView();
    DocumentViewport vp = activeView ? activeView->documentViewport() : m_document->viewport();
    if (m_document->bookmarkManager()->isBookmarked(vp)) {
        m_document->bookmarkManager()->removeBookmark(vp);
    } else {
        m_document->bookmarkManager()->addBookmark(vp);
    }
}

void Part::slotRenameBookmark(const DocumentViewport &viewport)
{
    Q_ASSERT(m_document->bookmarkManager()->isBookmarked(viewport));
    if (m_document->bookmarkManager()->isBookmarked(viewport)) {
        KBookmark bookmark = m_document->bookmarkManager()->bookmark(viewport);
        const QString newName = QInputDialog::getText(widget(), i18n("Rename Bookmark"), i18n("Enter the new name of the bookmark:"), QLineEdit::Normal, bookmark.fullText());
        if (!newName.isEmpty()) {
            m_document->bookmarkManager()->renameBookmark(&bookmark, newName);
        }
    }
}

void Part::slotRenameBookmarkFromMenu()
{
    QAction *action = dynamic_cast<QAction *>(sender());
    Q_ASSERT(action);
    if (action) {
        DocumentViewport vp(action->data().toString());
        slotRenameBookmark(vp);
    }
}

void Part::slotRemoveBookmarkFromMenu()
{
    QAction *action = dynamic_cast<QAction *>(sender());
    Q_ASSERT(action);
    if (action) {
        DocumentViewport vp(action->data().toString());
        slotRemoveBookmark(vp);
    }
}

void Part::slotRemoveBookmark(const DocumentViewport &viewport)
{
    Q_ASSERT(m_document->bookmarkManager()->isBookmarked(viewport));
    if (m_document->bookmarkManager()->isBookmarked(viewport)) {
        m_document->bookmarkManager()->removeBookmark(viewport);
    }
}

void Part::slotRenameCurrentViewportBookmark()
{
    PageView *activeView = workspaceActivePageView();
    slotRenameBookmark(activeView ? activeView->documentViewport() : m_document->viewport());
}

bool Part::aboutToShowContextMenu(QMenu * /*menu*/, QAction *action, QMenu *contextMenu)
{
    KBookmarkAction *ba = dynamic_cast<KBookmarkAction *>(action);
    if (ba != nullptr) {
        QAction *separatorAction = contextMenu->addSeparator();
        separatorAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
        QAction *renameAction = contextMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename this Bookmark"), this, &Part::slotRenameBookmarkFromMenu);
        renameAction->setData(ba->property("htmlRef").toString());
        renameAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
        QAction *deleteAction = contextMenu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))), i18n("Remove this Bookmark"), this, &Part::slotRemoveBookmarkFromMenu);
        deleteAction->setData(ba->property("htmlRef").toString());
        deleteAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
    }
    return ba;
}

void Part::slotPreviousBookmark()
{
    PageView *activeView = workspaceActivePageView();
    const DocumentViewport currentViewport = activeView ? activeView->documentViewport() : m_document->viewport();
    const KBookmark bookmark = m_document->bookmarkManager()->previousBookmark(currentViewport);

    if (!bookmark.isNull()) {
        DocumentViewport vp(bookmark.url().fragment(QUrl::FullyDecoded));
        if (activeView) {
            activeView->goToDocumentTarget(vp, true, true);
        } else {
            m_document->setViewport(vp, nullptr, true);
        }
    }
}

void Part::slotNextBookmark()
{
    PageView *activeView = workspaceActivePageView();
    const DocumentViewport currentViewport = activeView ? activeView->documentViewport() : m_document->viewport();
    const KBookmark bookmark = m_document->bookmarkManager()->nextBookmark(currentViewport);

    if (!bookmark.isNull()) {
        DocumentViewport vp(bookmark.url().fragment(QUrl::FullyDecoded));
        if (activeView) {
            activeView->goToDocumentTarget(vp, true, true);
        } else {
            m_document->setViewport(vp, nullptr, true);
        }
    }
}

void Part::slotFind()
{
    // when in presentation mode, there's already a search bar, taking care of
    // the 'find' requests
    if (m_presentationWidget != nullptr) {
        m_presentationWidget->slotFind();
    } else {
        slotShowFindBar();
    }
}

void Part::slotFindNext()
{
    if (m_findBar->isHidden()) {
        slotShowFindBar();
    } else {
        m_findBar->findNext();
    }
}

void Part::slotFindPrev()
{
    if (m_findBar->isHidden()) {
        slotShowFindBar();
    } else {
        m_findBar->findPrev();
    }
}

bool Part::saveFile()
{
    for (PageView *view : widget()->findChildren<PageView *>()) {
        view->finishOcrWordEditing();
    }
    if (!isModified()) {
        return true;
    } else {
        return saveAs(url());
    }
}

bool Part::slotSaveFileAs(bool showOkularArchiveAsDefaultFormat)
{
    if (m_embedMode == PrintPreviewMode) {
        return false;
    }

    // Determine the document's mimetype
    QMimeDatabase db;
    QMimeType originalMimeType;
    const QString typeName = m_document->documentInfo().get(DocumentInfo::MimeType);
    if (!typeName.isEmpty()) {
        originalMimeType = db.mimeTypeForName(typeName);
    }

    // What data would we lose if we saved natively?
    bool wontSaveForms, wontSaveAnnotations;
    checkNativeSaveDataLoss(&wontSaveForms, &wontSaveAnnotations);

    const QMimeType okularArchiveMimeType = db.mimeTypeForName(QStringLiteral("application/vnd.kde.okular-archive"));

    // Prepare "Save As" dialog
    const QString originalMimeTypeFilter = i18nc("File type name and pattern", "%1 (%2)", originalMimeType.comment(), originalMimeType.globPatterns().join(QLatin1Char(' ')));
    const QString okularArchiveMimeTypeFilter = i18nc("File type name and pattern", "%1 (%2)", okularArchiveMimeType.comment(), okularArchiveMimeType.globPatterns().join(QLatin1Char(' ')));

    // What format choice should we show as default?
    QString selectedFilter = (isDocumentArchive || showOkularArchiveAsDefaultFormat || wontSaveForms || wontSaveAnnotations) ? okularArchiveMimeTypeFilter : originalMimeTypeFilter;

    QString filter = originalMimeTypeFilter + QStringLiteral(";;") + okularArchiveMimeTypeFilter;

    const QUrl saveUrl = QFileDialog::getSaveFileUrl(widget(), i18n("Save As"), url(), filter, &selectedFilter);

    if (!saveUrl.isValid() || saveUrl.isEmpty()) {
        return false;
    }

    // Has the user chosen to save in .okular archive format?
    const bool saveAsOkularArchive = (selectedFilter == okularArchiveMimeTypeFilter);

    if (saveAsOkularArchive) {
        // Non Plasma file dialogs are terrible and it's very easy to select saving a file as okular archive and call it hello.md
        // and that's bad because it is *not* an .md file so tell the user to fix it
        Q_ASSERT(okularArchiveMimeType.suffixes().count() == 1);
        Q_ASSERT(okularArchiveMimeType.suffixes().at(0) == okularArchiveMimeType.preferredSuffix());
        const QString wantedExtension = QLatin1Char('.') + okularArchiveMimeType.preferredSuffix();
        if (!saveUrl.path().endsWith(wantedExtension)) {
            const auto button = KMessageBox::questionTwoActions(widget(),
                                                                i18n("You have chosen to save an Okular Archive without the file name ending with the '%1' extension. That is not allowed, do you want to choose a new name?", wantedExtension),
                                                                i18n("Unsupported extension"),
                                                                KGuiItem(i18nc("@action:button", "Choose New Name"), QStringLiteral("edit-rename")),
                                                                KStandardGuiItem::cancel());

            return button == KMessageBox::PrimaryAction ? slotSaveFileAs(showOkularArchiveAsDefaultFormat) : false;
        }
    }

    return saveAs(saveUrl, saveAsOkularArchive ? SaveAsOkularArchive : NoSaveAsFlags);
}

bool Part::saveAs(const QUrl &saveUrl)
{
    for (PageView *view : widget()->findChildren<PageView *>()) {
        view->finishOcrWordEditing();
    }
    // Save in the same format (.okular vs native) as the current file
    return saveAs(saveUrl, isDocumentArchive ? SaveAsOkularArchive : NoSaveAsFlags);
}

static QUrl resolveSymlinksIfFileExists(const QUrl &saveUrl)
{
    if (saveUrl.isLocalFile()) {
        const QFileInfo fi(saveUrl.toLocalFile());
        return fi.exists() ? QUrl::fromLocalFile(fi.canonicalFilePath()) : saveUrl;
    } else {
        return saveUrl;
    }
}

static ClosedTemporaryPdfFile *createClosedTemporaryPdfFile(const QString &prefix, bool autoRemove = true)
{
    return ClosedTemporaryPdfFile::create(QDir::tempPath() + QLatin1Char('/') + prefix + QLatin1String("-XXXXXX.pdf"), autoRemove).release();
}

static ClosedTemporaryPdfFile *createClosedOcrTemporaryPdfFile(const QString &prefix)
{
    const QString dataRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dataRoot.isEmpty()) {
        return nullptr;
    }

    const QString jobsDirectory = QDir(dataRoot).filePath(QStringLiteral("ocr/jobs"));
    if (!QDir().mkpath(jobsDirectory)) {
        return nullptr;
    }

    return ClosedTemporaryPdfFile::create(QDir(jobsDirectory).filePath(prefix + QStringLiteral("-XXXXXX.pdf"))).release();
}

enum class PageEditSourceSnapshotResult {
    Success,
    TemporaryFileError,
    SaveError,
};

static PageEditSourceSnapshotResult createPageEditSourceSnapshot(Document *document, const QString &prefix, std::unique_ptr<ClosedTemporaryPdfFile> &snapshotFile, QString &sourceFileName, QString &errorText)
{
    sourceFileName.clear();
    errorText.clear();

    snapshotFile.reset(createClosedTemporaryPdfFile(prefix));
    if (!snapshotFile) {
        return PageEditSourceSnapshotResult::TemporaryFileError;
    }

    if (!document->saveChanges(snapshotFile->fileName(), &errorText)) {
        snapshotFile.reset();
        return PageEditSourceSnapshotResult::SaveError;
    }

    sourceFileName = snapshotFile->fileName();
    return PageEditSourceSnapshotResult::Success;
}

static QString PageTemplateGroupKey()
{
    return QStringLiteral("Page Templates");
}

static QString PageTemplateFileKey()
{
    return QStringLiteral("TemplatePdfFile");
}

class PageBackingFileCommand : public QUndoCommand
{
public:
    PageBackingFileCommand(Part *part,
                           const QString &text,
                           std::unique_ptr<ClosedTemporaryPdfFile> beforeTempFile,
                           const QString &beforeFileName,
                           std::unique_ptr<ClosedTemporaryPdfFile> afterTempFile,
                           const QString &afterFileName,
                           int beforePage,
                           int afterPage,
                           bool forcePageTopologyChanged = false,
                           bool preserveViewport = false)
        : QUndoCommand(text)
        , m_part(part)
        , m_beforeTempFile(std::move(beforeTempFile))
        , m_afterTempFile(std::move(afterTempFile))
        , m_beforeFileName(beforeFileName)
        , m_afterFileName(afterFileName)
        , m_beforePage(beforePage)
        , m_afterPage(afterPage)
        , m_forcePageTopologyChanged(forcePageTopologyChanged)
        , m_preserveViewport(preserveViewport)
    {
    }

    void undo() override
    {
        if (m_part) {
            try {
                m_part->applyPageEditBackingFile(m_beforeFileName, m_beforePage, m_forcePageTopologyChanged, m_preserveViewport);
            } catch (const std::exception &exception) {
                qCritical() << "Page edit undo failed:" << exception.what();
            } catch (...) {
                qCritical() << "Page edit undo failed with an unknown exception";
            }
        }
    }

    void redo() override
    {
        if (m_part) {
            try {
                m_part->applyPageEditBackingFile(m_afterFileName, m_afterPage, m_forcePageTopologyChanged, m_preserveViewport);
            } catch (const std::exception &exception) {
                qCritical() << "Page edit redo failed:" << exception.what();
            } catch (...) {
                qCritical() << "Page edit redo failed with an unknown exception";
            }
        }
    }

private:
    QPointer<Part> m_part;
    std::unique_ptr<ClosedTemporaryPdfFile> m_beforeTempFile;
    std::unique_ptr<ClosedTemporaryPdfFile> m_afterTempFile;
    QString m_beforeFileName;
    QString m_afterFileName;
    int m_beforePage = 0;
    int m_afterPage = 0;
    bool m_forcePageTopologyChanged = false;
    bool m_preserveViewport = false;
};

class LivePageMoveCommand : public QUndoCommand
{
public:
    LivePageMoveCommand(Part *part, int sourcePage, int destinationPage)
        : QUndoCommand(i18nc("Undo action", "Move Page"))
        , m_part(part)
        , m_sourcePage(sourcePage)
        , m_destinationPage(destinationPage)
    {
    }

    void undo() override
    {
        if (m_part) {
            try {
                m_part->applyLivePageMove(m_destinationPage, m_sourcePage);
            } catch (const std::exception &exception) {
                qCritical() << "Page move undo failed:" << exception.what();
            } catch (...) {
                qCritical() << "Page move undo failed with an unknown exception";
            }
        }
    }

    void redo() override
    {
        if (m_part) {
            try {
                m_part->applyLivePageMove(m_sourcePage, m_destinationPage);
            } catch (const std::exception &exception) {
                qCritical() << "Page move redo failed:" << exception.what();
            } catch (...) {
                qCritical() << "Page move redo failed with an unknown exception";
            }
        }
    }

private:
    QPointer<Part> m_part;
    int m_sourcePage = 0;
    int m_destinationPage = 0;
};

class LivePageAttachmentCommand : public QUndoCommand
{
public:
    LivePageAttachmentCommand(Part *part, const QString &text, int insertAfterPage, quint64 editId, bool attachedAfterRedo)
        : QUndoCommand(text)
        , m_part(part)
        , m_insertAfterPage(insertAfterPage)
        , m_editId(editId)
        , m_attachedAfterRedo(attachedAfterRedo)
    {
    }

    void undo() override
    {
        apply(!m_attachedAfterRedo);
    }

    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(m_attachedAfterRedo);
    }

private:
    void apply(bool attach)
    {
        if (m_part && !m_part->applyLivePageAttachment(attach, m_insertAfterPage, m_editId)) {
            qWarning() << "Page insertion/deletion undo/redo failed";
        }
    }

    QPointer<Part> m_part;
    int m_insertAfterPage = -1;
    quint64 m_editId = 0;
    bool m_attachedAfterRedo = true;
    bool m_firstRedo = true;
};

// Appending a PDF appends its pages as one batch, so it is one undo step even
// though every page keeps its own backend edit identity.
class LivePageAppendCommand : public QUndoCommand
{
public:
    LivePageAppendCommand(Part *part, const QString &text, int firstInsertAfterPage, const QList<quint64> &editIds)
        : QUndoCommand(text)
        , m_part(part)
        , m_firstInsertAfterPage(firstInsertAfterPage)
        , m_editIds(editIds)
    {
    }

    void undo() override
    {
        apply(false);
    }

    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(true);
    }

private:
    void apply(bool attach)
    {
        if (m_part && !m_part->applyLivePageAttachments(attach, m_firstInsertAfterPage, m_editIds)) {
            qWarning() << "Appended page undo/redo failed";
        }
    }

    QPointer<Part> m_part;
    int m_firstInsertAfterPage = -1;
    QList<quint64> m_editIds;
    bool m_firstRedo = true;
};

class LivePageRotationCommand : public QUndoCommand
{
public:
    LivePageRotationCommand(Part *part, int pageNumber, int beforeRotation, int afterRotation, bool followPage)
        : QUndoCommand(i18nc("Undo action", "Rotate Page"))
        , m_part(part)
        , m_pageNumber(pageNumber)
        , m_beforeRotation(beforeRotation)
        , m_afterRotation(afterRotation)
        , m_followPage(followPage)
    {
    }

    void undo() override
    {
        apply(m_beforeRotation);
    }

    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(m_afterRotation);
    }

private:
    void apply(int rotation)
    {
        if (m_part && !m_part->applyLivePageRotation(m_pageNumber, rotation, m_followPage)) {
            qWarning() << "Page rotation undo/redo failed";
        }
    }

    QPointer<Part> m_part;
    int m_pageNumber = 0;
    int m_beforeRotation = 0;
    int m_afterRotation = 0;
    bool m_followPage = true;
    bool m_firstRedo = true;
};

class LivePageBoxCommand : public QUndoCommand
{
public:
    // Undo is the same edge deltas with the opposite sign, which is exact: the
    // page editor rejects a result it cannot apply instead of clamping it.
    LivePageBoxCommand(Part *part, int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta)
        : QUndoCommand(i18nc("Undo action", "Change Page Size"))
        , m_part(part)
        , m_pageNumber(pageNumber)
        , m_x1Delta(x1Delta)
        , m_y1Delta(y1Delta)
        , m_x2Delta(x2Delta)
        , m_y2Delta(y2Delta)
    {
    }

    void undo() override
    {
        apply(-m_x1Delta, -m_y1Delta, -m_x2Delta, -m_y2Delta);
    }

    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(m_x1Delta, m_y1Delta, m_x2Delta, m_y2Delta);
    }

private:
    void apply(double x1Delta, double y1Delta, double x2Delta, double y2Delta)
    {
        if (m_part && !m_part->applyLivePageBox(m_pageNumber, x1Delta, y1Delta, x2Delta, y2Delta)) {
            qWarning() << "Page size undo/redo failed";
        }
    }

    QPointer<Part> m_part;
    int m_pageNumber = 0;
    double m_x1Delta = 0.0;
    double m_y1Delta = 0.0;
    double m_x2Delta = 0.0;
    double m_y2Delta = 0.0;
    bool m_firstRedo = true;
};

class LiveNamedDestinationCommand : public QUndoCommand
{
public:
    LiveNamedDestinationCommand(Part *part,
                                const QString &text,
                                const QString &name,
                                std::optional<DocumentViewport> before,
                                std::optional<DocumentViewport> after)
        : QUndoCommand(text)
        , m_part(part)
        , m_name(name)
        , m_before(std::move(before))
        , m_after(std::move(after))
    {
    }

    void undo() override
    {
        apply(m_before);
    }

    void redo() override
    {
        // The edit is applied before the command is pushed so a backend error
        // cannot leave a failed command on the undo stack.
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(m_after);
    }

private:
    void apply(const std::optional<DocumentViewport> &destination)
    {
        if (!m_part) {
            return;
        }
        QString errorText;
        if (!m_part->applyLiveNamedDestination(m_name, destination, &errorText)) {
            qWarning() << "Named destination undo/redo failed:" << errorText;
        }
    }

    QPointer<Part> m_part;
    QString m_name;
    std::optional<DocumentViewport> m_before;
    std::optional<DocumentViewport> m_after;
    bool m_firstRedo = true;
};

class LiveNamedDestinationRenameCommand : public QUndoCommand
{
public:
    LiveNamedDestinationRenameCommand(Part *part, QString oldName, QString newName, std::optional<DocumentViewport> replacedDestination)
        : QUndoCommand(i18nc("Undo action", "Rename Named Destination"))
        , m_part(part)
        , m_oldName(std::move(oldName))
        , m_newName(std::move(newName))
        , m_replacedDestination(std::move(replacedDestination))
    {
    }

    void undo() override
    {
        if (!m_part) {
            return;
        }
        QString errorText;
        if (!m_part->applyLiveNamedDestinationRename(m_newName, m_oldName, &errorText)) {
            qWarning() << "Named destination rename undo failed:" << errorText;
            return;
        }
        if (m_replacedDestination && !m_part->applyLiveNamedDestination(m_newName, m_replacedDestination, &errorText)) {
            qWarning() << "Could not restore the replaced named destination:" << errorText;
        }
    }

    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        QString errorText;
        if (!m_part || !m_part->applyLiveNamedDestinationRename(m_oldName, m_newName, &errorText)) {
            qWarning() << "Named destination rename redo failed:" << errorText;
        }
    }

private:
    QPointer<Part> m_part;
    QString m_oldName;
    QString m_newName;
    std::optional<DocumentViewport> m_replacedDestination;
    bool m_firstRedo = true;
};

struct PdfLinkTarget {
    bool external = false;
    QString destinationName;
    int destinationPageNumber = 1;
    double destinationX = 0.0;
    double destinationY = 0.0;
    QString externalUrl;
    // Set when the target is a destination in another file. That file name and either the
    // page or the named destination go into the link as they are, unlike an internal
    // destination, which is resolved here.
    QString remoteFileName;
    // A named destination of the other file, which stands in for the page number.
    QString remoteDestinationName;
};

static bool applyLivePdfLinkTarget(Document *document, bool create, int sourcePageNumber, const QRectF &rectangle, const PdfLinkTarget &target, QString *errorText)
{
    if (!document) {
        if (errorText) {
            errorText->clear();
        }
        return false;
    }
    if (target.external) {
        if (create) {
            return document->createExternalLink(sourcePageNumber,
                                                rectangle.left(),
                                                rectangle.top(),
                                                rectangle.right(),
                                                rectangle.bottom(),
                                                target.externalUrl,
                                                errorText);
        }
        return document->editExternalLinkDestination(sourcePageNumber,
                                                     rectangle.left(),
                                                     rectangle.top(),
                                                     rectangle.right(),
                                                     rectangle.bottom(),
                                                     target.externalUrl,
                                                     errorText);
    }
    if (!target.remoteFileName.isEmpty()) {
        if (create) {
            return document->createRemoteLink(sourcePageNumber,
                                              rectangle.left(),
                                              rectangle.top(),
                                              rectangle.right(),
                                              rectangle.bottom(),
                                              target.remoteFileName,
                                              target.destinationPageNumber,
                                              target.destinationX,
                                              target.destinationY,
                                              errorText,
                                              target.remoteDestinationName);
        }
        return document->editRemoteLinkDestination(sourcePageNumber,
                                                   rectangle.left(),
                                                   rectangle.top(),
                                                   rectangle.right(),
                                                   rectangle.bottom(),
                                                   target.remoteFileName,
                                                   target.destinationPageNumber,
                                                   target.destinationX,
                                                   target.destinationY,
                                                   errorText,
                                                   target.remoteDestinationName);
    }
    if (create) {
        // A link that points at a note page carries that note's label, so
        // recreating one (undoing its deletion, or pointing a new link at a note
        // page) gives it the same visible appearance the note tool writes.
        const QString noteLabel = Okular::NumberedCalloutGeometry::NoteLabel::markTextForDestination(target.destinationName);
        const Okular::PdfLinkAppearance appearance = noteLabel.isEmpty() ? Okular::PdfLinkAppearance() : Okular::PdfLinkAppearance {Okular::PdfLinkAppearance::NoteLabel, noteLabel};
        return document->createInternalLink(sourcePageNumber,
                                            rectangle.left(),
                                            rectangle.top(),
                                            rectangle.right(),
                                            rectangle.bottom(),
                                            target.destinationName,
                                            target.destinationPageNumber,
                                            target.destinationX,
                                            target.destinationY,
                                            errorText,
                                            appearance);
    }
    return document->editInternalLinkDestination(sourcePageNumber,
                                                 rectangle.left(),
                                                 rectangle.top(),
                                                 rectangle.right(),
                                                 rectangle.bottom(),
                                                 target.destinationName,
                                                 target.destinationPageNumber,
                                                 target.destinationX,
                                                 target.destinationY,
                                                 errorText);
}

class LivePdfLinkCommand : public QUndoCommand
{
public:
    using Operation = std::function<bool(QString *)>;

    LivePdfLinkCommand(const QString &text, Operation undoOperation, Operation redoOperation)
        : QUndoCommand(text)
        , m_undoOperation(std::move(undoOperation))
        , m_redoOperation(std::move(redoOperation))
    {
    }

    void undo() override
    {
        apply(m_undoOperation);
    }

    void redo() override
    {
        // The initial edit is completed before the command is pushed.
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        apply(m_redoOperation);
    }

private:
    static void apply(const Operation &operation)
    {
        QString errorText;
        if (!operation || !operation(&errorText)) {
            qWarning() << "PDF link undo/redo failed:" << errorText;
        }
    }

    Operation m_undoOperation;
    Operation m_redoOperation;
    bool m_firstRedo = true;
};

// One undo step for the whole "Add Note Page" operation: the appended blank
// page, its named destination and the note link on the source page are created
// and removed together, so undo never leaves a dangling link or destination.
class LiveNotePageCommand : public QUndoCommand
{
public:
    using Operation = std::function<bool(QString *)>;

    LiveNotePageCommand(Part *part, int insertAfterPage, int sourcePage, quint64 editId, const QString &destinationName, const DocumentViewport &destination, Operation createLink, Operation deleteLink)
        : QUndoCommand(i18nc("Undo action", "Add Note Page"))
        , m_part(part)
        , m_insertAfterPage(insertAfterPage)
        , m_sourcePage(sourcePage)
        , m_editId(editId)
        , m_destinationName(destinationName)
        , m_destination(destination)
        , m_createLink(std::move(createLink))
        , m_deleteLink(std::move(deleteLink))
    {
    }

    void undo() override
    {
        QString errorText;
        if (m_deleteLink && !m_deleteLink(&errorText)) {
            qWarning() << "Note-page link removal failed:" << errorText;
        }
        if (m_part && !m_part->applyLiveNamedDestination(m_destinationName, std::nullopt, &errorText)) {
            qWarning() << "Note-page destination removal failed:" << errorText;
        }
        if (m_part && !m_part->applyLiveNotePageAttachment(false, m_insertAfterPage, m_editId)) {
            qWarning() << "Note-page page removal failed";
        }
        // Removing the page waits for the running renders and throws away the
        // queued ones, so a refresh made while the link was removed would be
        // discarded and the label would stay in the page image. Refresh the page
        // that carried the label only now, once the whole undo step is applied.
        if (m_part && m_part->m_document) {
            m_part->m_document->refreshPixmaps(m_sourcePage);
        }
    }

    void redo() override
    {
        // The initial edit is completed before the command is pushed.
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        QString errorText;
        if (m_part && !m_part->applyLiveNotePageAttachment(true, m_insertAfterPage, m_editId)) {
            qWarning() << "Note-page page re-insertion failed";
            return;
        }
        if (m_part && !m_part->applyLiveNamedDestination(m_destinationName, m_destination, &errorText)) {
            qWarning() << "Note-page destination re-creation failed:" << errorText;
        }
        if (m_createLink && !m_createLink(&errorText)) {
            qWarning() << "Note-page link re-creation failed:" << errorText;
        }
    }

private:
    QPointer<Part> m_part;
    int m_insertAfterPage = -1;
    int m_sourcePage = -1;
    quint64 m_editId = 0;
    QString m_destinationName;
    DocumentViewport m_destination;
    Operation m_createLink;
    Operation m_deleteLink;
    bool m_firstRedo = true;
};

bool Part::saveAs(const QUrl &saveUrl, SaveAsFlags flags)
{
    // TODO When we get different saving backends we need to query the backend
    // as to if it can save changes even if the open file has been modified,
    // since we only have poppler as saving backend for now we're skipping that check

    // Don't warn the user about external changes if what actually happened was that
    // the file on disk was deleted for some reason; in this case just go on normally
    // to avoid confusion or data loss.
    // Also don't warn if the file was modified on disk but the user is doing a Save As
    // with a different URL, since the original changed document is safe so there's
    // nothing to warn about.
    {
        const QFileInfo fi(localFilePath());
        if (fi.exists() && m_fileLastModified != fi.lastModified() && saveUrl == realUrl()) {
            const int res = KMessageBox::warningTwoActionsCancel(widget(),
                                                                 xi18nc("@info",
                                                                        "The file <filename>%1</filename> has been modified by another program. If you save now, any "
                                                                        "changes made in the other program will be lost. Are you sure you want to continue?",
                                                                        realUrl().fileName()),
                                                                 i18n("Save - Warning"),
                                                                 KStandardGuiItem::cont(),                // <- KMessageBox::PrimaryAction
                                                                 KGuiItem(i18n("Save a Copy Elsewhere")), // <- KMessageBox::SecondaryAction
                                                                 KStandardGuiItem::cancel());             // <- KMessageBox::Cancel

            if (res == KMessageBox::SecondaryAction) {
                slotSaveFileAs(false);
            }
            if (res != KMessageBox::PrimaryAction) {
                return false;
            }
        }
    }

    bool hasUserAcceptedReload = false;
    if (m_documentOpenWithPassword) {
        const int res = KMessageBox::warningContinueCancel(
            widget(),
            i18n("The current document is protected with a password.<br />In order to save, the file needs to be reloaded. You will be asked for the password again and your undo/redo history will be lost.<br />Do you want to continue?"),
            i18n("Save - Warning"),
            KStandardGuiItem::cont(),
            KStandardGuiItem::cancel());

        switch (res) {
        case KMessageBox::Continue:
            hasUserAcceptedReload = true;
            // do nothing
            break;
        case KMessageBox::Cancel: // User said no to continue, so return true even if save didn't happen otherwise we will get an error
            return true;
        }
    }

    bool setModifiedAfterSave = false;
    refreshTemplateNotes();

    QString tmpFileName;
    // don't turn the file_copy that use this to a file_move
    // doesn't work on Windows
    bool deleteTmpFileName = false;
    {
        // Own scope for the QTemporaryFile since we only care about the random name
        // we need to destroy it so the file gets deleted otherwise windows will complain
        // when trying to save over it because the file is still open
        QTemporaryFile tf;
        if (!tf.open()) {
            KMessageBox::information(widget(), i18n("Could not open the temporary file for saving."));
            return false;
        }
        tmpFileName = tf.fileName();
    }

    // Figure out the real save url, for symlinks we don't want to copy over the symlink but over the target file
    const QUrl realSaveUrl = resolveSymlinksIfFileExists(saveUrl);

    // Due to the way we write we can overwrite readonly files so check if it's one and just bail out early
    if (realSaveUrl.isLocalFile()) {
        const QFileInfo fi(realSaveUrl.toLocalFile());
        if (fi.exists() && !fi.isWritable()) {
            KMessageBox::information(widget(), xi18nc("@info", "Could not overwrite <filename>%1</filename> because that file is read-only. Try saving to another location or changing that file's permissions.", realSaveUrl.toLocalFile()));
            return false;
        }
    }

    QScopedPointer<QTemporaryFile> tempFile;
    KIO::Job *copyJob = nullptr; // this will be filled with the job that writes to saveUrl

    // Does the user want a .okular archive?
    if (flags & SaveAsOkularArchive) {
        if (!hasUserAcceptedReload && !m_document->canSwapBackingFile()) {
            const int res = KMessageBox::warningContinueCancel(widget(),
                                                               i18n("After saving, the current document format requires the file to be reloaded. Your undo/redo history will be lost.<br />Do you want to continue?"),
                                                               i18n("Save - Warning"),
                                                               KStandardGuiItem::cont(),
                                                               KStandardGuiItem::cancel());

            switch (res) {
            case KMessageBox::Continue:
                // do nothing
                break;
            case KMessageBox::Cancel: // User said no to continue, so return true even if save didn't happen otherwise we will get an error
                return true;
            }
        }

        if (!m_document->saveDocumentArchive(tmpFileName)) {
            KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
            return false;
        }

        copyJob = KIO::file_copy(QUrl::fromLocalFile(tmpFileName), realSaveUrl, -1, KIO::Overwrite);
        deleteTmpFileName = true;
    } else {
        bool wontSaveForms, wontSaveAnnotations;
        checkNativeSaveDataLoss(&wontSaveForms, &wontSaveAnnotations);

        // If something can't be saved in this format, ask for confirmation
        QStringList listOfwontSaves;
        if (wontSaveForms) {
            listOfwontSaves << i18n("Filled form contents");
        }
        if (wontSaveAnnotations) {
            listOfwontSaves << i18n("User annotations");
        }
        if (!listOfwontSaves.isEmpty()) {
            if (saveUrl == url()) {
                // Save
                const QString warningMessageString = i18n("You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Okular document archive</i> format to preserve them.");
                const int result = KMessageBox::warningContinueCancelList(widget(),
                                                                          warningMessageString,
                                                                          listOfwontSaves,
                                                                          i18n("Warning"),
                                                                          KGuiItem(i18n("Save as Okular document archive…"), QStringLiteral("document-save-as")), // <- KMessageBox::Continue
                                                                          KStandardGuiItem::cancel());

                switch (result) {
                case KMessageBox::Continue: // -> Save as Okular document archive
                    return slotSaveFileAs(true /* showOkularArchiveAsDefaultFormat */);
                default:
                    return false;
                }
            } else {
                // Save as
                const QString warningMessageString = m_document->canSwapBackingFile() ? i18n(
                                                                                            "You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Okular document "
                                                                                            "archive</i> format to preserve them. Click <i>Continue</i> to save the document and discard these elements.")
                                                                                      : i18n(
                                                                                            "You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Okular document "
                                                                                            "archive</i> format to preserve them. Click <i>Continue</i> to save, but you will lose these elements as well as the undo/redo history.");
                const QString continueMessage = m_document->canSwapBackingFile() ? i18n("Continue") : i18n("Continue losing changes");
                const int result = KMessageBox::warningTwoActionsCancelList(widget(),
                                                                            warningMessageString,
                                                                            listOfwontSaves,
                                                                            i18n("Warning"),
                                                                            KGuiItem(i18n("Save as Okular document archive…"), QStringLiteral("document-save-as")), // <- KMessageBox::PrimaryAction
                                                                            KGuiItem(continueMessage, QStringLiteral("arrow-right")));                              // <- KMessageBox::SecondaryAction

                switch (result) {
                case KMessageBox::PrimaryAction: // -> Save as Okular document archive
                    return slotSaveFileAs(true /* showOkularArchiveAsDefaultFormat */);
                case KMessageBox::SecondaryAction: // -> Continue
                    setModifiedAfterSave = m_document->canSwapBackingFile();
                    break;
                case KMessageBox::Cancel:
                    return false;
                }
            }
        }

        if (m_document->canSaveChanges()) {
            // If the generator supports saving changes, save them

            QString errorText;
            if (!m_document->saveChanges(tmpFileName, &errorText)) {
                if (errorText.isEmpty()) {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
                } else {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. %2", tmpFileName, errorText));
                }

                return false;
            }

            copyJob = KIO::file_copy(QUrl::fromLocalFile(tmpFileName), realSaveUrl, -1, KIO::Overwrite);
            deleteTmpFileName = true;
        } else {
            // If the generators doesn't support saving changes, we will
            // just copy the original file.

            if (isDocumentArchive) {
                // Special case: if the user is extracting the contents of a
                // .okular archive back to the native format, we can't just copy
                // the open file (which is a .okular). So let's ask to core to
                // extract and give us the real file

                if (!m_document->extractArchivedFile(tmpFileName)) {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
                    return false;
                }

                copyJob = KIO::file_copy(QUrl::fromLocalFile(tmpFileName), realSaveUrl, -1, KIO::Overwrite);
                deleteTmpFileName = true;
            } else {
                // Otherwise just copy the open file.
                // make use of the already downloaded (in case of remote URLs) file,
                // no point in downloading that again
                QUrl srcUrl = QUrl::fromLocalFile(localFilePath());
                // duh, our local file disappeared...
                if (!QFile::exists(localFilePath())) {
                    if (url().isLocalFile()) {
#ifdef OKULAR_KEEP_FILE_OPEN
                        // local file: try to get it back from the open handle on it
                        tempFile.reset(m_keeper->copyToTemporary());
                        if (tempFile)
                            srcUrl = KUrl::fromPath(tempFile->fileName());
#else
                        const QString msg = i18n("Okular cannot copy %1 to the specified location.\n\nThe document does not exist anymore.", localFilePath());
                        KMessageBox::error(widget(), msg);
                        return false;
#endif
                    } else {
                        // we still have the original remote URL of the document,
                        // so copy the document from there
                        srcUrl = url();
                    }
                }

                if (srcUrl != saveUrl) {
                    copyJob = KIO::file_copy(srcUrl, realSaveUrl, -1, KIO::Overwrite);
                } else {
                    // Don't do a real copy in this case, just update the timestamps
                    copyJob = KIO::setModificationTime(realSaveUrl, QDateTime::currentDateTime());
                }
            }
        }
    }

    // Stop watching for changes while we write the new file (useful when
    // overwriting)
    if (url().isLocalFile()) {
        unsetFileToWatch();
    }

    const auto deleteTmpFileFunction = [deleteTmpFileName, tmpFileName] {
        Q_ASSERT(deleteTmpFileName == QFile::exists(tmpFileName));
        if (deleteTmpFileName) {
            QFile::remove(tmpFileName);
        }
    };

    KJobWidgets::setWindow(copyJob, widget());
    if (!copyJob->exec()) {
        KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Error: '%2'. Try to save it to another location.", saveUrl.toDisplayString(), copyJob->errorString()));

        // Restore watcher
        if (url().isLocalFile()) {
            setFileToWatch(localFilePath());
        }

        deleteTmpFileFunction();

        return false;
    }
    deleteTmpFileFunction();
    m_dirtyHandler->stop();

    if (m_document->isDocdataMigrationNeeded()) {
        m_document->docdataMigrationDone();
    }

    bool reloadedCorrectly = true;

    // Make the generator use the new file instead of the old one
    if (m_document->canSwapBackingFile() && !m_documentOpenWithPassword) {
        QWidget *currentSidebarItem = m_sidebar->currentItem();
        // this calls openFile internally, which in turn actually calls
        // m_document->swapBackingFile() instead of the regular loadDocument
        if (openUrl(saveUrl, true /* swapInsteadOfOpening */)) {
        } else {
            reloadedCorrectly = false;
        }

        if (m_sidebar->currentItem() != currentSidebarItem) {
            m_sidebar->setCurrentItem(currentSidebarItem);
        }
    } else {
        // If the generator doesn't support swapping file, then just reload
        // the document from the new location
        if (!slotAttemptReload(true, saveUrl)) {
            reloadedCorrectly = false;
        }
    }

    // In case of file swapping errors, close the document to avoid inconsistencies
    if (!reloadedCorrectly) {
        qWarning() << "The document hasn't been reloaded/swapped correctly";
        closeUrl();
    }

    // Set correct permission taking into account the umask value
#ifndef Q_OS_WIN
    const QString saveFilePath = saveUrl.toLocalFile();
    if (QFile::exists(saveFilePath)) {
        const mode_t mask = umask(0);
        umask(mask);
        const mode_t fileMode = 0666 & ~mask;
        chmod(QFile::encodeName(saveFilePath).constData(), fileMode);
    }
#endif

    // Restore watcher
    if (url().isLocalFile()) {
        setFileToWatch(localFilePath());
    }

    if (reloadedCorrectly) {
        m_document->setHistoryClean(!setModifiedAfterSave);
        if (url().isLocalFile()) {
            m_fileLastModified = QFileInfo(localFilePath()).lastModified();
        }
    }

    return true;
}

bool Part::applyPageEditBackingFile(const QString &fileName, int pageNumber, bool forcePageTopologyChanged, bool preserveViewport)
{
    if (fileName.isEmpty() || !QFileInfo::exists(fileName)) {
        return false;
    }

    const QPointer<PageView> initiatingView = workspaceActivePageView();
    const DocumentViewport previousViewport = initiatingView ? initiatingView->documentViewport() : m_document->viewport();
    const QString previousLocalFilePath = localFilePath();
    setLocalFilePath(fileName);
    if (!m_document->swapBackingFile(fileName, url(), forcePageTopologyChanged)) {
        setLocalFilePath(previousLocalFilePath);
        return false;
    }

    if (url().isLocalFile()) {
        m_fileLastModified = QFileInfo(fileName).lastModified();
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount > 0) {
        Okular::DocumentViewport targetViewport;
        if (preserveViewport && previousViewport.isValid()) {
            targetViewport = previousViewport;
            targetViewport.pageNumber = qBound(0, targetViewport.pageNumber, pageCount - 1);
        } else {
            targetViewport = Okular::DocumentViewport(qBound(0, pageNumber, pageCount - 1));
            targetViewport.rePos.enabled = true;
            targetViewport.rePos.normalizedX = 0;
            targetViewport.rePos.normalizedY = 0;
            targetViewport.rePos.pos = Okular::DocumentViewport::TopLeft;
        }
        if (initiatingView) {
            initiatingView->goToDocumentViewport(targetViewport, true, true);
        } else {
            m_document->setViewport(targetViewport, nullptr, true);
        }
    }

    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::applyLivePageMove(int sourcePage, int destinationPage)
{
    const QPointer<PageView> initiatingView = workspaceActivePageView();
    QString errorText;
    if (!m_document->movePage(sourcePage, destinationPage, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not reorder pages."));
        } else {
            KMessageBox::information(widget(), i18n("Could not reorder pages. %1", errorText));
        }
        return false;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount > 0) {
        Okular::DocumentViewport targetViewport(qBound(0, destinationPage, pageCount - 1));
        targetViewport.rePos.enabled = true;
        targetViewport.rePos.normalizedX = 0;
        targetViewport.rePos.normalizedY = 0;
        targetViewport.rePos.pos = Okular::DocumentViewport::TopLeft;
        if (initiatingView) {
            initiatingView->goToDocumentViewport(targetViewport, true, true);
        } else {
            m_document->setViewport(targetViewport, nullptr, true);
        }
    }

    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::canUsePageLevelEditing() const
{
    return m_document->isOpened() && url().isLocalFile() && !isDocumentArchive && m_document->currentDocument().isLocalFile();
}

bool Part::documentHasTemplateNotes() const
{
    if (!m_document || !m_document->isOpened()) {
        return false;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    for (int pageIndex = 0; pageIndex < pageCount; ++pageIndex) {
        const Okular::Page *page = m_document->page(pageIndex);
        if (!page) {
            continue;
        }

        const QList<Okular::Annotation *> annotations = page->annotations();
        for (const Okular::Annotation *annotation : annotations) {
            if (TemplateNoteUtils::annotationIsTemplateNote(annotation)) {
                return true;
            }
        }
    }
    return false;
}

void Part::refreshTemplateNotes()
{
    if (!m_document || !m_document->isOpened()) {
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    for (int pageIndex = 0; pageIndex < pageCount; ++pageIndex) {
        const Okular::Page *page = m_document->page(pageIndex);
        if (!page) {
            continue;
        }

        const QList<Okular::Annotation *> annotations = page->annotations();
        for (Okular::Annotation *annotation : annotations) {
            auto *templateText = TemplateNoteUtils::annotationAsTemplateTextAnnotation(annotation);
            if (!templateText) {
                continue;
            }

            QString errorMessage;
            const QString expanded = TemplateNoteUtils::expandTemplate(m_document, pageIndex, templateText, &errorMessage);
            if (!errorMessage.isEmpty() || expanded == templateText->contents()) {
                continue;
            }

            m_document->prepareToModifyAnnotationProperties(templateText);
            templateText->setContents(expanded);
            m_document->modifyPageAnnotationProperties(pageIndex, templateText);
        }
    }
}

void Part::updatePageEditActions()
{
    const bool canEditPages = canUsePageLevelEditing();
    const bool showPageActions = m_editingMode == EditingMode::Pages;
    const bool showCrossReferenceActions = m_editingMode == EditingMode::CrossReferences;
    const bool showOcrActions = m_editingMode == EditingMode::ContentRecognition;
    const bool editingViews = m_editingMode == EditingMode::ContentRecognition;
    // Modes organize entry points, not annotation editing permissions. Existing
    // Numbered Callouts remain editable in every mode, including Read by Views.
    for (const char *name : {"annotation_add_ordered_callout", "annotation_numbered_callout_format", "annotation_renumber_callouts", "annotation_export_numbered_callouts"}) {
        if (QAction *action = actionCollection()->action(QString::fromLatin1(name))) {
            action->setVisible(m_editingMode == EditingMode::Proofread);
        }
    }
    const bool canEditLinks = showCrossReferenceActions && canEditPages && m_document->canEditPdfLinks();
    const bool canEditViews = editingViews && canEditPages && m_document->canEditReadingViews();
    const QScopedValueRollback<bool> updatingMode(m_updatingEditingMode, true);
    const auto syncFrame = [=](PageView *view) {
        if (view) {
            view->setCrossReferenceModeEnabled(showCrossReferenceActions);
            view->setOcrModeEnabled(showOcrActions);
            view->setPageEditModeEnabled(showPageActions);
            view->setReadingViewEditingEnabled(canEditViews);
        }
    };
    if (m_documentWorkspace) {
        syncFrame(m_documentWorkspace->mainView());
        for (PageView *view : m_documentWorkspace->auxiliaryViews()) {
            syncFrame(view);
        }
    } else {
        syncFrame(m_pageView);
    }
    if (m_editingModeSelector) {
        const QSignalBlocker blocker(m_editingModeSelector);
        m_editingModeSelector->setCurrentItem(static_cast<int>(m_editingMode));
    }
    if (m_addReadingView) {
        const QSignalBlocker blocker(m_addReadingView);
        PageView *view = workspaceActivePageView();
        m_addReadingView->setChecked(view && view->isReadingViewCreationActive());
        m_addReadingView->setVisible(editingViews);
        m_addReadingView->setEnabled(canEditViews && editingViews);
    }
    if (m_numberByClicking) {
        const bool available = canEditViews || (m_editingMode == EditingMode::Proofread && m_document->pages() && m_document->isAllowed(Okular::AllowNotes));
        m_numberByClicking->setIconText(editingViews ? i18nc("Compact reading-region toolbar button", "Order") : i18n("Click to Number"));
        m_numberByClicking->setVisible(editingViews || m_editingMode == EditingMode::Proofread);
        m_numberByClicking->setEnabled(available);
        if (!available) stopClickNumbering();
        const QSignalBlocker blocker(m_numberByClicking);
        m_numberByClicking->setChecked(workspaceActivePageView() && workspaceActivePageView()->clickNumberingTarget() != PageView::ClickNumberingTarget::None);
    }
    if (m_aiReadingViews && m_aiOcr) {
        const bool canAnalyze = canEditPages && m_document->canRenderToImage() && m_document->isAllowed(AllowCopy) && m_document->isAllowed(AllowModify);
        m_aiReadingViews->setVisible(editingViews);
        m_aiReadingViews->setEnabled(canEditViews && canAnalyze);
        m_chatReadingViews->setVisible(editingViews);
        m_chatReadingViews->setEnabled(canEditViews && canAnalyze);
        m_glmOcr->setVisible(showOcrActions);
        m_glmOcr->setEnabled(showOcrActions && canAnalyze);
        m_aiOcr->setVisible(showOcrActions);
        m_aiOcr->setEnabled(showOcrActions && canAnalyze);
    }
    if (m_generateReadingViews) {
        m_generateReadingViews->setVisible(editingViews);
        m_generateReadingViews->setEnabled(canEditViews && m_document->canGenerateReadingViews());
    }
    if (m_applyReadingViewsToDocument) {
        QString error;
        const int page = workspaceActivePageNumber();
        const bool hasViews = canEditViews && page >= 0 && page < int(m_document->pages()) && !m_document->readingViews(page, &error).isEmpty() && error.isEmpty();
        m_applyReadingViewsToDocument->setVisible(editingViews);
        m_applyReadingViewsToDocument->setEnabled(hasViews);
    }
    if (m_editOcrTextLayer) {
        m_editOcrTextLayer->setChecked(workspaceActivePageView() && workspaceActivePageView()->isOcrTextEditing());
        m_editOcrTextLayer->setVisible(showOcrActions);
        m_editOcrTextLayer->setEnabled(showOcrActions && canEditPages);
    }
    const int currentPageNumber = workspaceActivePageNumber();
    const Okular::Page *currentPage = currentPageNumber >= 0 && currentPageNumber < static_cast<int>(m_document->pages()) ? m_document->page(currentPageNumber) : nullptr;
    const bool canRotateCurrentPage = showPageActions && canEditPages && currentPage && m_document->canRotatePage();
    const bool canChangeCurrentPageSize = showPageActions && canEditPages && currentPage && m_document->canChangePageSize();
    if (m_combinePdfFiles) {
        m_combinePdfFiles->setEnabled(!m_document->isOpened() || m_document->canCombinePdfFiles());
    }
    if (m_appendPdfFile) {
        m_appendPdfFile->setEnabled(canEditPages && m_document->canAppendPdfFile());
    }
    if (m_recognizeContent) {
        m_recognizeContent->setVisible(showOcrActions);
        m_recognizeContent->setEnabled(canEditPages && (m_document->canPerformEnglishOcr() || m_document->canGenerateReadingViews() || m_document->canRenderToImage()));
    }
    if (m_recognizeEnglishText) {
        m_recognizeEnglishText->setVisible(showOcrActions);
        m_recognizeEnglishText->setEnabled(showOcrActions && canEditPages && m_document->canPerformEnglishOcr());
    }
    if (m_addCurrentPageToContents) {
        m_addCurrentPageToContents->setVisible(showCrossReferenceActions);
        m_addCurrentPageToContents->setEnabled(showCrossReferenceActions && canEditPages);
    }
    if (m_addNamedDestination) {
        m_addNamedDestination->setVisible(showCrossReferenceActions);
        m_addNamedDestination->setEnabled(canEditLinks);
    }
    if (m_addNamedDestinationsFromTemplate) {
        m_addNamedDestinationsFromTemplate->setVisible(showCrossReferenceActions);
        m_addNamedDestinationsFromTemplate->setEnabled(canEditLinks);
    }
    if (m_createLink) {
        m_createLink->setVisible(showCrossReferenceActions);
        m_createLink->setEnabled(canEditLinks);
    }
    if (m_addNotePage) {
        // The note-page tool lives on the always-visible annotation toolbar, so
        // it is gated by capability rather than by the current editing mode.
        const bool canAddNotePage = canEditPages && m_document->canEditPdfLinks() && m_document->canInsertBlankPage();
        m_addNotePage->setEnabled(canAddNotePage);
        if (!canAddNotePage) {
            PageView *view = workspaceActivePageView();
            if (view && view->isNotePageCreationActive()) {
                view->cancelNotePageCreation();
            }
        }
        const QSignalBlocker blocker(m_addNotePage);
        PageView *view = workspaceActivePageView();
        m_addNotePage->setChecked(view && view->isNotePageCreationActive());
    }
    if (m_insertPage) {
        m_insertPage->setVisible(showPageActions);
        m_insertPage->setEnabled(showPageActions && canEditPages && (m_document->canInsertBlankPage() || m_document->canInsertPageFromPdf()));
    }
    if (m_setPageTemplate) {
        m_setPageTemplate->setVisible(showPageActions);
        m_setPageTemplate->setEnabled(showPageActions);
    }
    if (m_insertPageFromTemplate) {
        m_insertPageFromTemplate->setVisible(showPageActions);
        m_insertPageFromTemplate->setEnabled(showPageActions && canEditPages && m_document->canInsertPageFromPdf());
    }
    if (m_insertBlankPageAfterCurrentPage) {
        m_insertBlankPageAfterCurrentPage->setVisible(showPageActions);
        m_insertBlankPageAfterCurrentPage->setEnabled(showPageActions && canEditPages && m_document->canInsertBlankPage());
    }
    if (m_duplicateCurrentPage) {
        m_duplicateCurrentPage->setVisible(showPageActions);
        m_duplicateCurrentPage->setEnabled(showPageActions && canEditPages && m_document->canInsertPageFromPdf());
    }
    if (m_rotateCurrentPage) {
        m_rotateCurrentPage->setVisible(showPageActions);
        m_rotateCurrentPage->setEnabled(canRotateCurrentPage);
    }
    if (m_rotateCurrentPageLeft) {
        m_rotateCurrentPageLeft->setEnabled(canRotateCurrentPage);
    }
    if (m_rotateCurrentPageRight) {
        m_rotateCurrentPageRight->setEnabled(canRotateCurrentPage);
    }
    if (m_resetCurrentPageRotation) {
        m_resetCurrentPageRotation->setEnabled(canRotateCurrentPage && currentPage->orientation() != Okular::Rotation0);
    }
    if (m_changeCurrentPageSize) {
        m_changeCurrentPageSize->setVisible(showPageActions);
        m_changeCurrentPageSize->setEnabled(canChangeCurrentPageSize);
    }
    if (m_deleteCurrentPage) {
        m_deleteCurrentPage->setVisible(showPageActions);
        m_deleteCurrentPage->setEnabled(showPageActions && canEditPages && m_document->canDeletePage() && m_document->pages() > 1);
    }
    if (m_toc) {
        m_toc->setEditingEnabled(showCrossReferenceActions && canEditPages);
    }
    if (m_thumbnailList) {
        m_thumbnailList->setPageReorderingEnabled(showPageActions && canEditPages && m_document->canMovePage() && m_document->pages() > 1);
    }
    if (m_thumbnailController) {
        m_thumbnailController->setAdvancedModeEnabled(showPageActions);
    }
}

void Part::setAdvancedModeEnabled(bool enabled)
{
    if (!m_updatingEditingMode) {
        setEditingMode(enabled ? EditingMode::CrossReferences : EditingMode::Reading);
    }
}

void Part::setEditingMode(EditingMode mode)
{
    if (m_updatingEditingMode) {
        return;
    }
    const QScopedValueRollback<bool> updatingMode(m_updatingEditingMode, true);
    if (m_editingMode != mode) {
        stopClickNumbering();
        m_batchNamedDestinationCreationActive = false;
        m_batchNamedDestinationExistingViewports.clear();
    }
    m_editingMode = mode;
    m_advancedModeEnabled = mode == EditingMode::CrossReferences;
    const bool enabled = mode != EditingMode::Reading;
    const auto updateToolBars = [this, enabled] {
        if (factory()) {
            if (auto *advancedMenu = qobject_cast<QMenu *>(factory()->container(QStringLiteral("editing_mode_tools"), this))) {
                advancedMenu->menuAction()->setVisible(enabled);
            }
        }
        if (m_thumbnailController) {
            m_thumbnailController->setAdvancedModeEnabled(m_editingMode == EditingMode::Pages);
        }
        if (auto *mainWindow = findMainWindow()) {
            const auto configureModeToolBar = [](KToolBar *toolBar, bool visible) {
                if (!toolBar) {
                    return;
                }
                toolBar->setMovable(false);
                toolBar->setFloatable(false);
                toolBar->setContextMenuPolicy(Qt::PreventContextMenu);
                toolBar->toggleViewAction()->setVisible(false);
                toolBar->toggleViewAction()->setEnabled(false);
                toolBar->setVisible(visible);
            };
            KToolBar *annotationToolBar = mainWindow->toolBar(QStringLiteral("annotationToolBar"));
            KToolBar *advancedToolBar = mainWindow->toolBar(QStringLiteral("advancedToolBar"));

            mainWindow->removeToolBarBreak(annotationToolBar);
            mainWindow->removeToolBarBreak(advancedToolBar);
            // Annotation tools occupy the flexible left side; reserve the
            // compact mode group's natural width at the right edge.
            if (annotationToolBar) {
                mainWindow->addToolBar(Qt::TopToolBarArea, annotationToolBar);
                mainWindow->insertToolBarBreak(annotationToolBar);
                annotationToolBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            }
            if (advancedToolBar) {
                mainWindow->addToolBar(Qt::TopToolBarArea, advancedToolBar);
                if (!annotationToolBar) mainWindow->insertToolBarBreak(advancedToolBar);
            }

            configureModeToolBar(annotationToolBar, true);
            configureModeToolBar(advancedToolBar, enabled);
            if (advancedToolBar) {
                advancedToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
                advancedToolBar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                // QMainWindow stretches the last toolbar in a row. Put that
                // spare width BEFORE the commands, rather than after them.
                auto *spacerAction = actionCollection()->action(QStringLiteral("modeToolsRightSpacerAction"));
                if (spacerAction && (advancedToolBar->actions().isEmpty() || advancedToolBar->actions().constFirst() != spacerAction)) {
                    advancedToolBar->removeAction(spacerAction);
                    const auto actions = advancedToolBar->actions();
                    advancedToolBar->insertAction(actions.isEmpty() ? nullptr : actions.constFirst(), spacerAction);
                }
                // Reserve the commands' natural width so the annotation bar
                // overflows first, instead of hiding the mode's primary tools.
                advancedToolBar->setMinimumWidth(0);
                advancedToolBar->setMaximumWidth(QWIDGETSIZE_MAX);
                advancedToolBar->setMinimumWidth(advancedToolBar->sizeHint().width());
            }
            configureModeToolBar(mainWindow->toolBar(QStringLiteral("quickAnnotationToolBar")), false);
        }
    };

    QList<PageView *> views;
    if (m_documentWorkspace) {
        if (PageView *mainView = m_documentWorkspace->mainView()) {
            views.append(mainView);
        }
        views.append(m_documentWorkspace->auxiliaryViews());
    } else if (m_pageView) {
        views.append(m_pageView);
    }
    for (PageView *view : std::as_const(views)) {
        view->setCrossReferenceModeEnabled(mode == EditingMode::CrossReferences);
        view->setOcrModeEnabled(mode == EditingMode::ContentRecognition);
        view->setPageEditModeEnabled(mode == EditingMode::Pages);
        view->setReadingViewEditingEnabled(mode == EditingMode::ContentRecognition && canUsePageLevelEditing() && m_document->canEditReadingViews());
    }
    updatePageEditActions();
    updateToolBars();
}

void Part::editOcrTextLayer()
{
    PageView *view = workspaceActivePageView();
    if (!view || m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing()) {
        return;
    }
    if (view->isOcrTextEditing()) {
        view->stopOcrTextEditing();
    } else if (!view->startOcrTextEditing(workspaceActivePageNumber())) {
        KMessageBox::information(widget(), i18n("This page has no supported OCR text layer. Text recognized by Mengshee can be edited here."));
    }
    m_editOcrTextLayer->setChecked(view->isOcrTextEditing());
}

void Part::applyOcrTextLayerChange(int pageNumber, const QList<OcrTextWord> &before, const QList<OcrTextWord> &after)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing()) {
        return;
    }
    QString error;
    if (!m_document->replaceOcrTextLayer(pageNumber, after, &error)) {
        KMessageBox::error(widget(), i18n("Could not update the OCR text layer. %1", error));
        return;
    }
    auto undo = [document = m_document, pageNumber, before](QString *error) { return document->replaceOcrTextLayer(pageNumber, before, error); };
    auto redo = [document = m_document, pageNumber, after](QString *error) { return document->replaceOcrTextLayer(pageNumber, after, error); };
    m_document->pushUndoCommand(new LivePdfLinkCommand(i18nc("Undo action", "Edit OCR Text Layer"), undo, redo));
}

void Part::updateOcrServiceAction()
{
    GlmOcrSettings settings;
    settings.load();
    const bool mathpix = settings.useMathpixForOcr();
    m_glmOcr->setText(mathpix ? i18n("Mathpix OCR") : i18n("Recognize Text with OCR Service…"));
    m_glmOcr->setIcon(QIcon(mathpix ? QStringLiteral(":/mengshee/data/icons/recognize-text-mathpix.svg")
                                   : QStringLiteral(":/mengshee/data/icons/recognize-text-service.svg")));
}

void Part::recognizeText(OcrEngine engine)
{
    const bool select = engine == OcrEngine::Select;
    bool remote = !select && engine != OcrEngine::Local;
    if (m_editingMode != EditingMode::ContentRecognition || m_generatingReadingViews || !canUsePageLevelEditing()
        || (!select && (remote ? (!m_document->canRenderToImage() || !m_document->isAllowed(AllowCopy) || !m_document->isAllowed(AllowModify)) : !m_document->canPerformEnglishOcr()))) {
        return;
    }
    stopClickNumbering();
    if (auto *view = workspaceActivePageView()) view->finishOcrWordEditing();
    QScopedValueRollback<bool> generationGuard(m_generatingReadingViews, true);
    QScopedValueRollback<bool> invalidationGuard(m_readingViewDetectionInvalidated, false);
    const auto *action = select ? m_recognizeContent : engine == OcrEngine::Chat ? m_aiOcr : remote ? m_glmOcr : m_recognizeEnglishText;
    auto service = remote ? AiPageAnalysis::ocrService(engine == OcrEngine::Service, m_glmOcrBaseUrl, m_mathpixBaseUrl) : AiPageAnalysis::OcrService{};
    const int pageCount = static_cast<int>(m_document->pages());
    const int currentPage = qBound(0, workspaceActivePageNumber(), std::max(0, pageCount - 1));
    if (pageCount <= 0) {
        return;
    }

    QDialog dialog(widget());
    dialog.setWindowTitle(action->text().remove(QChar(0x2026)));
    dialog.setWindowIcon(action->icon());
    dialog.setObjectName(QStringLiteral("recognizeTextDialog"));
    auto *layout = new QVBoxLayout(&dialog);

    auto *engines = new QComboBox(&dialog);
    engines->setObjectName(QStringLiteral("recognitionEngine"));
    engines->addItems({QStringLiteral("Tesseract"), QStringLiteral("GLM-OCR"), QStringLiteral("Mathpix")});
    auto *engineLabel = new QLabel(i18n("Recognition engine"), &dialog);
    engineLabel->setBuddy(engines);
    if (select) {
        layout->addWidget(engineLabel);
        layout->addWidget(engines);
    } else {
        engineLabel->hide();
        engines->hide();
    }
    auto *textOutput = new QCheckBox(i18n("Add searchable text (OCR)"), &dialog);
    auto *viewOutput = new QCheckBox(i18n("Generate Reading Views"), &dialog);
    textOutput->setObjectName(QStringLiteral("recognitionTextOutput"));
    viewOutput->setObjectName(QStringLiteral("recognitionViewOutput"));
    textOutput->setChecked(!select);
    if (select) {
        viewOutput->setChecked(true);
        layout->addWidget(textOutput);
        layout->addWidget(viewOutput);
    } else {
        textOutput->hide();
        viewOutput->hide();
    }

    auto *description = new QLabel(remote ? i18n("Send images of the selected pages to %1 (%2) to recognize searchable text.", QUrl(service.base).host(), service.model) : i18n("Add an invisible, searchable English text layer to scanned pages. The page image is not changed."), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *pagesGroup = new QGroupBox(i18n("Pages"), &dialog);
    auto *pagesLayout = new QVBoxLayout(pagesGroup);
    auto *allPages = new QRadioButton(i18n("All pages"), pagesGroup);
    auto *currentPageOnly = new QRadioButton(i18n("Current page (%1)", currentPage + 1), pagesGroup);
    auto *pageRange = new QRadioButton(i18n("Pages:"), pagesGroup);
    auto *rangeEdit = new QLineEdit(pagesGroup);
    rangeEdit->setPlaceholderText(i18n("For example: 1-3, 5, 8-10"));
    rangeEdit->setEnabled(false);
    currentPageOnly->setChecked(true);
    pagesLayout->addWidget(allPages);
    pagesLayout->addWidget(currentPageOnly);
    auto *rangeRow = new QHBoxLayout;
    rangeRow->addWidget(pageRange);
    rangeRow->addWidget(rangeEdit, 1);
    pagesLayout->addLayout(rangeRow);
    layout->addWidget(pagesGroup);

    auto *languageLabel = new QLabel(i18n("Recognition language: English"), &dialog);
    layout->addWidget(languageLabel);
    languageLabel->setVisible(!remote);
    auto *skipExistingText = new QCheckBox(i18n("Skip pages that already contain selectable text"), &dialog);
    skipExistingText->setObjectName(QStringLiteral("skipRecognizedText"));
    skipExistingText->setChecked(true);
    layout->addWidget(skipExistingText);

    auto *skipViews = new QCheckBox(i18n("Skip pages that already have Views"), &dialog);
    skipViews->setChecked(true);
    skipViews->setVisible(select);
    layout->addWidget(skipViews);
    auto *review = new QCheckBox(i18n("Review recognized boxes before applying"), &dialog);
    review->setVisible(remote);
    layout->addWidget(review);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto *recognizeButton = buttons->addButton(i18nc("@action:button", "Recognize"), QDialogButtonBox::AcceptRole);
    recognizeButton->setIcon(action->icon());
    if (!service.error.isEmpty()) {
        description->setText(service.error);
        recognizeButton->setEnabled(false);
    }
    if (select) {
        const auto update = [=, &service, &remote, this] {
            remote = engines->currentIndex() != 0;
            service = remote ? AiPageAnalysis::ocrService(true, m_glmOcrBaseUrl, m_mathpixBaseUrl, engines->currentText()) : AiPageAnalysis::OcrService{};
            const bool text = textOutput->isChecked(), views = viewOutput->isChecked();
            languageLabel->setVisible(text && !remote);
            skipExistingText->setEnabled(text);
            skipViews->setEnabled(views);
            review->setVisible(remote && text);
            description->setText(!service.error.isEmpty() ? service.error : remote
                ? i18n("Send the selected page images to %1 (%2).", QUrl(service.base).host(), service.model)
                : i18n("Process the selected pages locally with Tesseract."));
            const bool available = remote ? m_document->canRenderToImage() && m_document->isAllowed(AllowCopy) && m_document->isAllowed(AllowModify)
                : (!text || m_document->canPerformEnglishOcr()) && (!views || m_document->canGenerateReadingViews());
            recognizeButton->setEnabled((text || views) && available && service.error.isEmpty());
        };
        connect(engines, &QComboBox::currentIndexChanged, &dialog, update);
        connect(textOutput, &QCheckBox::toggled, &dialog, update);
        connect(viewOutput, &QCheckBox::toggled, &dialog, update);
        update();
    }
    layout->addWidget(buttons);

    connect(pageRange, &QRadioButton::toggled, rangeEdit, &QWidget::setEnabled);
    connect(pageRange, &QRadioButton::toggled, &dialog, [=](bool enabled) {
        if (enabled) {
            rangeEdit->setFocus();
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    QList<int> selectedPages;
    while (selectedPages.isEmpty()) {
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        if (allPages->isChecked()) {
            selectedPages.reserve(pageCount);
            for (int page = 1; page <= pageCount; ++page) {
                selectedPages.append(page);
            }
        } else if (currentPageOnly->isChecked()) {
            selectedPages.append(currentPage + 1);
        } else {
            const QPageRanges ranges = QPageRanges::fromString(rangeEdit->text());
            if (!ranges.isEmpty() && ranges.firstPage() >= 1 && ranges.lastPage() <= pageCount) {
                for (const QPageRanges::Range &range : ranges.toRangeList()) {
                    for (int page = range.from; page <= range.to; ++page) {
                        selectedPages.append(page);
                    }
                }
            }
            if (selectedPages.isEmpty()) {
                KMessageBox::information(&dialog, i18n("Enter a valid page range between 1 and %1.", pageCount));
            }
        }
    }

    if (m_readingViewDetectionInvalidated) return;
    const QUrl documentUrl = url();
    std::unique_ptr<ClosedTemporaryPdfFile> sourceFile(createClosedOcrTemporaryPdfFile(QStringLiteral("source")));
    std::unique_ptr<ClosedTemporaryPdfFile> outputFile(createClosedOcrTemporaryPdfFile(QStringLiteral("output")));
    if (!sourceFile || !outputFile) {
        KMessageBox::information(widget(), i18n("Could not create the Mengshee OCR working files."));
        return;
    }

    QString snapshotError;
    if (!m_document->saveChanges(sourceFile->fileName(), &snapshotError)) {
        KMessageBox::information(widget(), snapshotError.isEmpty() ? i18n("Could not prepare the current document for text recognition.") : i18n("Could not prepare the current document for text recognition. %1", snapshotError));
        return;
    }

    const QString sourceFileName = sourceFile->fileName();
    QList<QPair<int, QList<ReadingView>>> generated;
    int viewCount = 0, replacedViews = 0;
    const auto appendViews = [&](int page, const auto &rectangles, bool replaced) {
        QList<ReadingView> views;
        for (const auto &r : rectangles) views.append({QUuid::createUuid().toString(QUuid::WithoutBraces), int(views.size()) + 1, r});
        if (!views.isEmpty()) {
            viewCount += views.size();
            replacedViews += replaced;
            generated.append({page, views});
        }
    };
    Okular::OcrResult ocrResult;
    if (remote) {
        Document working(widget());
        if (working.openDocument(sourceFileName, QUrl::fromLocalFile(sourceFileName), QMimeDatabase().mimeTypeForName(QStringLiteral("application/pdf"))) != Document::OpenSuccess) {
            KMessageBox::information(widget(), i18n("Could not prepare the current document for text recognition."));
            return;
        }
        for (const int number : selectedPages) {
            const int index = number - 1;
            const auto previous = viewOutput->isChecked() ? working.readingViews(index, &ocrResult.errorText) : QList<ReadingView>();
            if (!ocrResult.errorText.isEmpty()) break;
            const bool needViews = viewOutput->isChecked() && (!skipViews->isChecked() || previous.isEmpty());
            bool needText = textOutput->isChecked();
            if (needText && skipExistingText->isChecked()) {
                working.requestTextPage(index);
                if (!working.page(index)->text().trimmed().isEmpty()) {
                    ++ocrResult.skippedPages;
                    needText = false;
                }
            }
            if (!needText && !needViews) continue;
            const auto size = working.pageSizeInPoints(index);
            const int dpi = size.isEmpty() ? 0 : int(std::min(216.0, 2048.0 * 72.0 / std::max(size.width(), size.height())));
            if (dpi < 1) {
                ocrResult.errorText = i18n("This page is too large for whole-page AI analysis.");
                break;
            }
            const auto image = working.renderToImage(index, dpi, false, &ocrResult.errorText);
            if (image.isNull()) {
                if (ocrResult.errorText.isEmpty()) ocrResult.errorText = i18n("Could not render page %1.", number);
                break;
            }
            QList<AiPageAnalysis::Region> regions;
            QList<AiPageAnalysis::Region> boxes;
            if (!AiPageAnalysis::reviewOcr(widget(), index, image, service, needText && review->isChecked(), regions, ocrResult.errorText, needText, needViews ? &boxes : nullptr) || m_readingViewDetectionInvalidated) return;
            if (!ocrResult.errorText.isEmpty()) break;
            QList<NormalizedRect> rectangles;
            for (const auto &box : boxes) {
                const auto &r = box.rectangle;
                rectangles.append({r.left(), r.top(), r.right(), r.bottom()});
            }
            appendViews(index, rectangles, !previous.isEmpty());
            if (!needText || regions.isEmpty()) continue;
            QList<OcrTextWord> words;
            for (const auto &region : regions) words.append({region.text, region.rectangle});
            if (!working.replaceOcrTextLayer(index, words, &ocrResult.errorText)) {
                if (ocrResult.errorText.isEmpty()) ocrResult.errorText = i18n("Could not update the OCR text layer.");
                break;
            }
            ++ocrResult.recognizedPages;
            ocrResult.recognizedWords += words.size();
        }
        ocrResult.success = ocrResult.errorText.isEmpty() && (!ocrResult.recognizedPages || working.saveChanges(outputFile->fileName(), &ocrResult.errorText));
    } else if (textOutput->isChecked()) {
        QProgressDialog progressDialog(i18n("Preparing English text recognition..."), i18n("Cancel"), 0, selectedPages.size(), widget());
        progressDialog.setWindowTitle(i18n("Recognize English Text"));
        progressDialog.setWindowModality(Qt::ApplicationModal);
        progressDialog.setMinimumDuration(0);
        progressDialog.setAutoClose(false);
        progressDialog.setAutoReset(false);

        std::atomic_bool cancelRequested = false;
        bool userCancelled = false;
        connect(&progressDialog, &QProgressDialog::canceled, &dialog, [&cancelRequested, &userCancelled] {
            userCancelled = true;
            cancelRequested.store(true);
        });

        const QString outputFileName = outputFile->fileName();
        QPointer<QProgressDialog> progressPointer(&progressDialog);
        QFutureWatcher<Okular::OcrResult> watcher;
        const QFuture<Okular::OcrResult> future = QtConcurrent::run([document = m_document,
                                                                     sourceFileName,
                                                                     outputFileName,
                                                                     selectedPages,
                                                                     skipExisting = skipExistingText->isChecked(),
                                                                     &cancelRequested,
                                                                     progressPointer] {
            return document->saveWithEnglishOcr(sourceFileName, outputFileName, selectedPages, skipExisting, [&cancelRequested, progressPointer](int completed, int total, int currentPageNumber) {
                if (progressPointer) {
                    QMetaObject::invokeMethod(
                        progressPointer,
                        [progressPointer, completed, total, currentPageNumber] {
                            if (progressPointer) {
                                progressPointer->setMaximum(total);
                                progressPointer->setValue(completed);
                                progressPointer->setLabelText(i18n("Recognizing English text on page %1...", currentPageNumber));
                            }
                        },
                        Qt::QueuedConnection);
                }
                return !cancelRequested.load();
            });
        });
        connect(&watcher, &QFutureWatcher<Okular::OcrResult>::finished, &progressDialog, &QDialog::accept);
        watcher.setFuture(future);
        progressDialog.exec();
        if (watcher.isRunning()) {
            userCancelled = true;
            cancelRequested.store(true);
            watcher.waitForFinished();
        }

        ocrResult = watcher.result();
        if (ocrResult.cancelled || userCancelled) {
            return;
        }
    } else {
        ocrResult.success = true;
    }
    if (!remote && viewOutput->isChecked() && ocrResult.success) {
        QList<int> pages;
        QSet<int> replaced;
        for (int number : selectedPages) {
            const auto previous = m_document->readingViews(number - 1, &snapshotError);
            if (!snapshotError.isEmpty()) { KMessageBox::information(widget(), snapshotError); return; }
            if (!previous.isEmpty()) {
                if (skipViews->isChecked()) continue;
                replaced.insert(number - 1);
            }
            pages.append(number - 1);
        }
        if (!pages.isEmpty()) {
            QProgressDialog progress(i18n("Preparing View detection..."), i18n("Cancel"), 0, pages.size(), widget());
            progress.setWindowModality(Qt::ApplicationModal);
            progress.setAutoClose(false);
            progress.setAutoReset(false);
            std::atomic_bool cancelled = false;
            connect(&progress, &QProgressDialog::canceled, &dialog, [&] { cancelled.store(true); });
            QFutureWatcher<ReadingViewGenerationResult> watcher;
            connect(&watcher, &QFutureWatcherBase::finished, &progress, &QDialog::accept);
            watcher.setFuture(QtConcurrent::run([&, document = m_document] {
                return document->generateReadingViews(sourceFileName, pages, [&](int done, int, int) {
                    QMetaObject::invokeMethod(&progress, [&progress, done] { progress.setValue(done); }, Qt::QueuedConnection);
                    return !cancelled.load();
                });
            }));
            if (!watcher.isFinished()) progress.exec();
            watcher.waitForFinished();
            const auto result = watcher.result();
            if (cancelled || result.cancelled) return;
            if (!result.success) { KMessageBox::information(widget(), result.errorText); return; }
            for (int page : pages) appendViews(page, result.rectangles.value(page), replaced.contains(page));
        }
    }
    if (m_readingViewDetectionInvalidated || url() != documentUrl) return;
    if (!ocrResult.success) {
        KMessageBox::information(widget(), ocrResult.errorText.isEmpty() ? i18n("Text recognition failed.") : i18n("Text recognition failed. %1", ocrResult.errorText));
        return;
    }
    if (!generated.isEmpty()) {
        if (!reviewGeneratedViews(generated, viewCount, replacedViews, dialog.windowTitle(), documentUrl) || m_readingViewDetectionInvalidated || url() != documentUrl) return;
        if (!ocrResult.recognizedPages) {
            if (!commitReadingViewBatch(generated, i18n("Content Recognition"), &snapshotError)) KMessageBox::information(widget(), snapshotError);
            return;
        }
        // Stage both outputs together so cancellation and undo cover the entire batch.
        auto combined = std::unique_ptr<ClosedTemporaryPdfFile>(createClosedOcrTemporaryPdfFile(QStringLiteral("recognized")));
        Document working(widget());
        if (!combined || working.openDocument(outputFile->fileName(), QUrl::fromLocalFile(outputFile->fileName()), QMimeDatabase().mimeTypeForName(QStringLiteral("application/pdf"))) != Document::OpenSuccess) {
            KMessageBox::information(widget(), i18n("Could not prepare the current document for text recognition."));
            return;
        }
        for (const auto &entry : generated) {
            if (!working.setReadingViews(entry.first, entry.second, &snapshotError)) { KMessageBox::information(widget(), snapshotError); return; }
        }
        if (!working.saveChanges(combined->fileName(), &snapshotError)) { KMessageBox::information(widget(), snapshotError); return; }
        working.closeDocument();
        outputFile = std::move(combined);
    }
    if (ocrResult.recognizedPages == 0) {
        const QString message = viewOutput->isChecked() ? i18n("No new content was recognized on the selected pages.") : ocrResult.skippedPages == selectedPages.size() ? i18n("All selected pages already contain selectable text.") : i18n("No text was recognized on the selected pages.");
        KMessageBox::information(widget(), message);
        return;
    }

    m_generatingReadingViews = false; // Allow the undo command to switch to the completed snapshot.
    setUrl(documentUrl);
    KParts::OpenUrlArguments args = arguments();
    args.setMimeType(QStringLiteral("application/pdf"));
    setArguments(args);

    const QString editedFileName = outputFile->fileName();
    auto command = std::make_unique<PageBackingFileCommand>(this,
                                                            select ? i18n("Content Recognition") : i18nc("Undo action", "Recognize Text"),
                                                            std::move(sourceFile),
                                                            sourceFileName,
                                                            std::move(outputFile),
                                                            editedFileName,
                                                            currentPage,
                                                            currentPage,
                                                            true,
                                                            true);
    m_document->pushUndoCommand(command.release());
    if (PageView *view = workspaceActivePageView()) {
        view->displayMessage(remote ? i18np("Recognized text on %1 page.", "Recognized text on %1 pages.", ocrResult.recognizedPages) : i18np("Recognized English text on %1 page (%2 words).",
                                   "Recognized English text on %1 pages (%2 words).",
                                   ocrResult.recognizedPages,
                                   ocrResult.recognizedWords));
    }
}

void Part::slotCompressPdf()
{
    const auto compressor = m_document->pdfCompressor();
    if (!compressor) return;
    if (documentHasTemplateNotes()) refreshTemplateNotes();
    std::unique_ptr<ClosedTemporaryPdfFile> snapshot;
    QString fileName, error;
    if (createPageEditSourceSnapshot(m_document, QStringLiteral("mengshee-compress-source"), snapshot, fileName, error) != PageEditSourceSnapshotResult::Success) {
        KMessageBox::information(widget(), i18n("Could not prepare the current PDF for compression. %1", error));
        return;
    }
    PdfCompressionDialog dialog(compressor, fileName, localFilePath(), widget());
    dialog.exec();
}

void Part::slotCombinePdfFiles()
{
    const bool includeCurrentDocument = canUsePageLevelEditing() && m_document->canCombinePdfFiles();
    const QString currentFileName = includeCurrentDocument ? QFileInfo(url().toLocalFile()).absoluteFilePath() : QString();
    if (includeCurrentDocument && (currentFileName.isEmpty() || !QFileInfo::exists(currentFileName))) {
        KMessageBox::information(widget(), i18n("The current PDF file could not be found on disk."));
        return;
    }

    std::unique_ptr<Document> standaloneBackendDocument;
    Document *backendDocument = m_document->canCombinePdfFiles() ? m_document : nullptr;
    QString backendFileName = currentFileName;

    auto sameFile = [](const QString &left, const QString &right) {
        const QFileInfo leftInfo(left);
        const QFileInfo rightInfo(right);
        const QString leftPath = leftInfo.exists() ? leftInfo.canonicalFilePath() : leftInfo.absoluteFilePath();
        const QString rightPath = rightInfo.exists() ? rightInfo.canonicalFilePath() : rightInfo.absoluteFilePath();
        return leftPath.compare(rightPath, Qt::CaseInsensitive) == 0;
    };

    QDialog dialog(widget());
    dialog.setWindowTitle(i18n("Combine PDF Files"));
    dialog.resize(900, 560);
    auto *layout = new QVBoxLayout(&dialog);

    auto *heading = new QLabel(i18n("Arrange the PDF files in the order they should appear in the new document."), &dialog);
    heading->setWordWrap(true);
    layout->addWidget(heading);

    auto *toolRow = new QHBoxLayout;
    auto *addButton = new QToolButton(&dialog);
    addButton->setText(i18n("Add Files..."));
    addButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    addButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolRow->addWidget(addButton);

    auto *removeButton = new QToolButton(&dialog);
    removeButton->setText(i18n("Remove"));
    removeButton->setIcon(QIcon::fromTheme(QStringLiteral("list-remove")));
    removeButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolRow->addWidget(removeButton);

    auto *moveLeftButton = new QToolButton(&dialog);
    moveLeftButton->setText(i18n("Move Left"));
    moveLeftButton->setIcon(QIcon::fromTheme(QStringLiteral("arrow-left")));
    moveLeftButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolRow->addWidget(moveLeftButton);

    auto *moveRightButton = new QToolButton(&dialog);
    moveRightButton->setText(i18n("Move Right"));
    moveRightButton->setIcon(QIcon::fromTheme(QStringLiteral("arrow-right")));
    moveRightButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolRow->addWidget(moveRightButton);
    toolRow->addStretch();
    layout->addLayout(toolRow);

    auto *fileList = new QListWidget(&dialog);
    fileList->setViewMode(QListView::IconMode);
    fileList->setFlow(QListView::LeftToRight);
    fileList->setWrapping(true);
    fileList->setResizeMode(QListView::Adjust);
    fileList->setMovement(QListView::Snap);
    fileList->setDragDropMode(QAbstractItemView::InternalMove);
    fileList->setDefaultDropAction(Qt::MoveAction);
    fileList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    fileList->setIconSize(QSize(72, 72));
    fileList->setGridSize(QSize(205, 140));
    fileList->setSpacing(8);
    layout->addWidget(fileList, 1);

    auto *optionsRow = new QHBoxLayout;
    optionsRow->addWidget(new QLabel(i18n("Named destinations:"), &dialog));
    auto *destinationConflictPolicy = new QComboBox(&dialog);
    destinationConflictPolicy->addItem(i18n("Add a separate suffix for each PDF"), true);
    destinationConflictPolicy->addItem(i18n("Keep destination names as they are"), false);
    destinationConflictPolicy->setToolTip(i18n("All links are retained. Adding suffixes isolates each PDF's named destinations and rewrites its matching internal links."));
    optionsRow->addWidget(destinationConflictPolicy, 1);
    layout->addLayout(optionsRow);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto *combineButton = buttonBox->addButton(i18nc("@action:button", "Combine"), QDialogButtonBox::AcceptRole);
    combineButton->setIcon(QIcon::fromTheme(QStringLiteral("document-save")));
    layout->addWidget(buttonBox);

    QFileIconProvider iconProvider;
    const QIcon pdfIcon = QIcon::fromTheme(QStringLiteral("application-pdf"), iconProvider.icon(QFileIconProvider::File));
    auto ensureCombineBackend = [&](const QFileInfo &info, QString *errorText) {
        if (backendDocument && backendDocument->canCombinePdfFiles()) {
            return true;
        }
        if (!info.exists() || !info.isFile()) {
            *errorText = i18n("The file no longer exists.");
            return false;
        }

        auto candidate = std::make_unique<Document>(widget());
        QMimeDatabase mimeDatabase;
        const QMimeType mimeType = mimeDatabase.mimeTypeForFile(info.absoluteFilePath(), QMimeDatabase::MatchContent);
        const Document::OpenResult openResult = candidate->openDocument(info.absoluteFilePath(), QUrl::fromLocalFile(info.absoluteFilePath()), mimeType);
        if (openResult != Document::OpenSuccess) {
            if (openResult == Document::OpenNeedsPassword) {
                *errorText = i18n("The PDF is password-protected.");
            } else {
                *errorText = candidate->openError().isEmpty() ? i18n("The PDF backend could not open the file.") : candidate->openError();
            }
            return false;
        }
        if (!candidate->canCombinePdfFiles()) {
            *errorText = i18n("The selected file is not supported by the PDF combine backend.");
            return false;
        }

        backendFileName = info.absoluteFilePath();
        backendDocument = candidate.get();
        standaloneBackendDocument = std::move(candidate);
        return true;
    };
    auto addPdf = [&](const QString &fileName) {
        const QFileInfo info(fileName);
        QString errorText;
        if (!ensureCombineBackend(info, &errorText)) {
            KMessageBox::information(&dialog, i18n("Could not add %1. %2", info.fileName(), errorText));
            return;
        }

        const int pageCount = !backendFileName.isEmpty() && sameFile(info.absoluteFilePath(), backendFileName) ? static_cast<int>(backendDocument->pages()) : backendDocument->pdfPageCount(info.absoluteFilePath(), &errorText);
        if (pageCount < 1) {
            const QString detail = errorText.isEmpty() ? i18n("The file could not be read as a PDF.") : errorText;
            KMessageBox::information(&dialog, i18n("Could not add %1. %2", info.fileName(), detail));
            return;
        }

        auto *item = new QListWidgetItem(pdfIcon, i18np("%2\n%1 page", "%2\n%1 pages", pageCount, info.fileName()), fileList);
        item->setData(Qt::UserRole, info.absoluteFilePath());
        item->setToolTip(i18np("%2\n%1 page", "%2\n%1 pages", pageCount, info.absoluteFilePath()));
        item->setTextAlignment(Qt::AlignHCenter);
        item->setSizeHint(fileList->gridSize());
        fileList->setCurrentItem(item);
    };

    auto updateButtons = [&] {
        const int row = fileList->currentRow();
        const bool hasSelection = !fileList->selectedItems().isEmpty();
        removeButton->setEnabled(hasSelection);
        moveLeftButton->setEnabled(fileList->selectedItems().size() == 1 && row > 0);
        moveRightButton->setEnabled(fileList->selectedItems().size() == 1 && row >= 0 && row + 1 < fileList->count());
        combineButton->setEnabled(fileList->count() >= 2);
    };

    connect(addButton, &QToolButton::clicked, &dialog, [&] {
        QString initialDirectory;
        if (fileList->count() > 0) {
            initialDirectory = QFileInfo(fileList->item(fileList->count() - 1)->data(Qt::UserRole).toString()).absolutePath();
        } else if (!currentFileName.isEmpty()) {
            initialDirectory = QFileInfo(currentFileName).absolutePath();
        } else {
            initialDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        }
        const QStringList fileNames = QFileDialog::getOpenFileNames(&dialog, i18n("Add PDF Files"), initialDirectory, i18n("PDF Documents (*.pdf)"));
        for (const QString &fileName : fileNames) {
            addPdf(fileName);
        }
        updateButtons();
    });
    connect(removeButton, &QToolButton::clicked, &dialog, [&] {
        const QList<QListWidgetItem *> selected = fileList->selectedItems();
        for (QListWidgetItem *item : selected) {
            delete fileList->takeItem(fileList->row(item));
        }
        updateButtons();
    });
    auto moveCurrentItem = [&](int offset) {
        const int row = fileList->currentRow();
        const int destination = row + offset;
        if (row < 0 || destination < 0 || destination >= fileList->count()) {
            return;
        }
        QListWidgetItem *item = fileList->takeItem(row);
        fileList->insertItem(destination, item);
        fileList->setCurrentItem(item);
        updateButtons();
    };
    connect(moveLeftButton, &QToolButton::clicked, &dialog, [&] { moveCurrentItem(-1); });
    connect(moveRightButton, &QToolButton::clicked, &dialog, [&] { moveCurrentItem(1); });
    connect(fileList, &QListWidget::itemSelectionChanged, &dialog, updateButtons);
    connect(fileList->model(), &QAbstractItemModel::rowsMoved, &dialog, [&] { updateButtons(); });
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (!currentFileName.isEmpty()) {
        addPdf(currentFileName);
    }
    updateButtons();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    QStringList inputFiles;
    inputFiles.reserve(fileList->count());
    for (int row = 0; row < fileList->count(); ++row) {
        inputFiles.append(fileList->item(row)->data(Qt::UserRole).toString());
    }
    if (inputFiles.size() < 2) {
        return;
    }

    const QString suggestedOutput = QFileInfo(inputFiles.constFirst()).absolutePath() + QLatin1String("/Combined.pdf");
    QString outputFileName = QFileDialog::getSaveFileName(widget(), i18n("Save Combined PDF"), suggestedOutput, i18n("PDF Documents (*.pdf)"));
    if (outputFileName.isEmpty()) {
        return;
    }
    if (QFileInfo(outputFileName).suffix().isEmpty()) {
        outputFileName += QStringLiteral(".pdf");
    }

    for (const QString &inputFile : std::as_const(inputFiles)) {
        if (sameFile(inputFile, outputFileName)) {
            KMessageBox::information(widget(), i18n("The combined PDF must be saved to a different file from every input PDF."));
            return;
        }
    }

    std::unique_ptr<ClosedTemporaryPdfFile> currentSnapshot;
    QString snapshotFileName;
    if (!currentFileName.isEmpty()) {
        if (documentHasTemplateNotes()) {
            refreshTemplateNotes();
        }
        QString snapshotErrorText;
        const PageEditSourceSnapshotResult snapshotResult = createPageEditSourceSnapshot(m_document, QStringLiteral("mengshee-combine-source"), currentSnapshot, snapshotFileName, snapshotErrorText);
        if (snapshotResult != PageEditSourceSnapshotResult::Success) {
            const QString detail = snapshotErrorText.isEmpty() ? i18n("Could not create a snapshot of the current PDF.") : snapshotErrorText;
            KMessageBox::information(widget(), i18n("Could not prepare the current PDF for combining. %1", detail));
            return;
        }
        for (QString &inputFile : inputFiles) {
            if (sameFile(inputFile, currentFileName)) {
                inputFile = snapshotFileName;
            }
        }
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString errorText;
    const bool combined = backendDocument && backendDocument->combinePdfFiles(inputFiles, outputFileName, destinationConflictPolicy->currentData().toBool(), &errorText);
    QApplication::restoreOverrideCursor();
    if (!combined) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not combine the selected PDF files."));
        } else {
            KMessageBox::information(widget(), i18n("Could not combine the selected PDF files. %1", errorText));
        }
        return;
    }

    Q_EMIT requestOpenNewFile(QFileInfo(outputFileName).absoluteFilePath());
}

void Part::slotInsertBlankPageAfterCurrentPage()
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }
    insertBlankPageAfterPage(workspaceActivePageNumber());
}

void Part::slotDuplicateCurrentPage()
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }
    duplicatePage(workspaceActivePageNumber());
}

void Part::slotInsertPage()
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }
    insertPageWithDialog(workspaceActivePageNumber());
}

void Part::slotAppendPdfFile()
{
    if (!canUsePageLevelEditing() || !m_document->canAppendPdfFile()) {
        KMessageBox::information(widget(), i18n("PDF files can only be appended to local PDF documents."));
        return;
    }

    const QString currentFile = url().toLocalFile();
    const QString startDirectory = currentFile.isEmpty() ? QString() : QFileInfo(currentFile).absolutePath();
    const QString fileName = QFileDialog::getOpenFileName(widget(), i18n("Append PDF File"), startDirectory, i18n("PDF Documents (*.pdf)"));
    if (fileName.isEmpty()) {
        return;
    }

    const QFileInfo sourceInfo(fileName);
    if (sourceInfo.canonicalFilePath() == QFileInfo(currentFile).canonicalFilePath()) {
        KMessageBox::information(widget(), i18n("A document cannot be appended to itself."));
        return;
    }

    const std::optional<bool> resolveDestinationConflicts = askWhetherToResolveDestinationConflicts(widget());
    if (!resolveDestinationConflicts) {
        return;
    }

    QString errorText;
    const int appendedPages = appendPdfFile(fileName, *resolveDestinationConflicts, &errorText);
    if (appendedPages <= 0) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not append the PDF file."));
        } else {
            KMessageBox::information(widget(), i18n("Could not append the PDF file. %1", errorText));
        }
        return;
    }

    if (PageView *view = workspaceActivePageView()) {
        view->displayMessage(i18np("Appended %1 page from %2.", "Appended %1 pages from %2.", appendedPages, sourceInfo.fileName()));
    }
}

void Part::slotSetPageTemplate()
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }
    const QString currentTemplate = pageTemplateFileName();
    const QString startDirectory = currentTemplate.isEmpty() ? QString() : QFileInfo(currentTemplate).absolutePath();
    const QString fileName = QFileDialog::getOpenFileName(widget(), i18n("Select Page Template PDF"), startDirectory, i18n("PDF Documents (*.pdf)"));
    if (fileName.isEmpty()) {
        return;
    }

    setPageTemplateFileName(fileName);
    updatePageEditActions();
    if (m_pageView) {
        m_pageView->displayMessage(i18n("Page template PDF set to %1.", QFileInfo(fileName).fileName()));
    }
}

void Part::slotInsertPageFromTemplate()
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }
    insertPageFromTemplateWithDialog(workspaceActivePageNumber());
}

void Part::insertPageWithDialog(int pageNumber)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || (!m_document->canInsertBlankPage() && !m_document->canInsertPageFromPdf())) {
        KMessageBox::information(widget(), i18n("Pages can only be inserted into local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount <= 0) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const int referencePage = qBound(0, pageNumber, pageCount - 1);
    // The spins are labelled in PDF points, so they are seeded from the point
    // size, not from Page::width()/height() (device pixels at the document DPI).
    const QSizeF defaultSize = blankPageSizeForReference(referencePage);

    QDialog dialog(widget());
    dialog.setWindowTitle(i18n("Insert Page"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);

    auto *positionCombo = new QComboBox(&dialog);
    positionCombo->addItem(i18n("Before First Page"), -1);
    positionCombo->addItem(i18n("After Current Page"), referencePage);
    positionCombo->addItem(i18n("After Page:"), -2);
    auto *afterPageSpin = new QSpinBox(&dialog);
    afterPageSpin->setRange(1, pageCount);
    afterPageSpin->setValue(referencePage + 1);
    auto *positionRow = new QHBoxLayout;
    positionRow->addWidget(positionCombo);
    positionRow->addWidget(afterPageSpin);
    form->addRow(i18n("Position:"), positionRow);

    auto *blankRadio = new QRadioButton(i18n("Blank Page"), &dialog);
    auto *pdfRadio = new QRadioButton(i18n("Page From PDF"), &dialog);
    blankRadio->setChecked(m_document->canInsertBlankPage());
    pdfRadio->setChecked(!m_document->canInsertBlankPage());
    blankRadio->setEnabled(m_document->canInsertBlankPage());
    pdfRadio->setEnabled(m_document->canInsertPageFromPdf());
    auto *sourceRow = new QHBoxLayout;
    sourceRow->addWidget(blankRadio);
    sourceRow->addWidget(pdfRadio);
    sourceRow->addStretch();
    form->addRow(i18n("Source:"), sourceRow);

    auto *widthSpin = new QDoubleSpinBox(&dialog);
    widthSpin->setRange(1.0, 20000.0);
    widthSpin->setDecimals(2);
    widthSpin->setSuffix(i18n(" pt"));
    widthSpin->setValue(defaultSize.width());
    auto *heightSpin = new QDoubleSpinBox(&dialog);
    heightSpin->setRange(1.0, 20000.0);
    heightSpin->setDecimals(2);
    heightSpin->setSuffix(i18n(" pt"));
    heightSpin->setValue(defaultSize.height());
    auto *blankSizeRow = new QHBoxLayout;
    blankSizeRow->addWidget(widthSpin);
    blankSizeRow->addWidget(heightSpin);
    form->addRow(i18n("Blank size:"), blankSizeRow);

    auto *pdfFileEdit = new QLineEdit(&dialog);
    pdfFileEdit->setText(pageTemplateFileName());
    auto *browseButton = new QPushButton(i18n("Browse..."), &dialog);
    auto *pdfFileRow = new QHBoxLayout;
    pdfFileRow->addWidget(pdfFileEdit);
    pdfFileRow->addWidget(browseButton);
    form->addRow(i18n("PDF file:"), pdfFileRow);

    auto *pdfPageSpin = new QSpinBox(&dialog);
    pdfPageSpin->setRange(1, 999999);
    pdfPageSpin->setValue(1);
    form->addRow(i18n("PDF page:"), pdfPageSpin);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);

    auto updateDialogState = [=]() {
        afterPageSpin->setEnabled(positionCombo->currentData().toInt() == -2);
        const bool blank = blankRadio->isChecked();
        widthSpin->setEnabled(blank);
        heightSpin->setEnabled(blank);
        pdfFileEdit->setEnabled(!blank);
        browseButton->setEnabled(!blank);
        pdfPageSpin->setEnabled(!blank);
    };
    connect(positionCombo, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, updateDialogState);
    connect(blankRadio, &QRadioButton::toggled, &dialog, updateDialogState);
    connect(browseButton, &QPushButton::clicked, &dialog, [=, &dialog]() {
        const QString fileName = QFileDialog::getOpenFileName(&dialog, i18n("Select PDF Page Source"), QString(), i18n("PDF Documents (*.pdf)"));
        if (!fileName.isEmpty()) {
            pdfFileEdit->setText(fileName);
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateDialogState();

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    int insertAfterPage = positionCombo->currentData().toInt();
    if (insertAfterPage == -2) {
        insertAfterPage = afterPageSpin->value() - 1;
    }

    if (blankRadio->isChecked()) {
        insertBlankPage(insertAfterPage, QSizeF(widthSpin->value(), heightSpin->value()));
    } else {
        const QString pdfFileName = pdfFileEdit->text();
        if (pdfFileName.isEmpty()) {
            KMessageBox::information(widget(), i18n("Select a PDF file to import a page from."));
            return;
        }
        setPageTemplateFileName(pdfFileName);
        insertPdfPage(insertAfterPage, pdfFileName, pdfPageSpin->value());
    }
}

void Part::insertPageFromTemplateWithDialog(int pageNumber)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canInsertPageFromPdf()) {
        KMessageBox::information(widget(), i18n("Pages can only be inserted into local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount <= 0) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    QString templateFileName = pageTemplateFileName();
    if (templateFileName.isEmpty() || !QFileInfo(templateFileName).exists()) {
        templateFileName = QFileDialog::getOpenFileName(widget(), i18n("Select Page Template PDF"), QString(), i18n("PDF Documents (*.pdf)"));
        if (templateFileName.isEmpty()) {
            return;
        }
        setPageTemplateFileName(templateFileName);
    }

    const int referencePage = qBound(0, pageNumber, pageCount - 1);

    QDialog dialog(widget());
    dialog.setWindowTitle(i18n("Insert Page From Template"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);

    auto *templateLabel = new QLabel(QDir::toNativeSeparators(templateFileName), &dialog);
    templateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    templateLabel->setWordWrap(true);
    form->addRow(i18n("Template PDF:"), templateLabel);

    auto *positionCombo = new QComboBox(&dialog);
    positionCombo->addItem(i18n("Before First Page"), -1);
    positionCombo->addItem(i18n("After Current Page"), referencePage);
    positionCombo->addItem(i18n("After Page:"), -2);
    auto *afterPageSpin = new QSpinBox(&dialog);
    afterPageSpin->setRange(1, pageCount);
    afterPageSpin->setValue(referencePage + 1);
    auto *positionRow = new QHBoxLayout;
    positionRow->addWidget(positionCombo);
    positionRow->addWidget(afterPageSpin);
    form->addRow(i18n("Position:"), positionRow);

    auto *templatePageSpin = new QSpinBox(&dialog);
    templatePageSpin->setRange(1, 999999);
    templatePageSpin->setValue(1);
    form->addRow(i18n("Template page:"), templatePageSpin);

    auto *changeTemplateButton = new QPushButton(i18n("Choose Another Template..."), &dialog);
    form->addRow(QString(), changeTemplateButton);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);

    auto updateDialogState = [=]() { afterPageSpin->setEnabled(positionCombo->currentData().toInt() == -2); };
    connect(positionCombo, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, updateDialogState);
    connect(changeTemplateButton, &QPushButton::clicked, &dialog, [=, &dialog, &templateFileName]() {
        const QString fileName = QFileDialog::getOpenFileName(&dialog, i18n("Select Page Template PDF"), QFileInfo(templateFileName).absolutePath(), i18n("PDF Documents (*.pdf)"));
        if (!fileName.isEmpty()) {
            templateFileName = fileName;
            templateLabel->setText(QDir::toNativeSeparators(templateFileName));
            setPageTemplateFileName(templateFileName);
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updateDialogState();

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    int insertAfterPage = positionCombo->currentData().toInt();
    if (insertAfterPage == -2) {
        insertAfterPage = afterPageSpin->value() - 1;
    }

    insertPdfPage(insertAfterPage, templateFileName, templatePageSpin->value());
}

void Part::insertBlankPageAfterPage(int pageNumber)
{
    const int pageCount = static_cast<int>(m_document->pages());
    const int referencePage = pageCount > 0 ? qBound(0, pageNumber, pageCount - 1) : 0;
    insertBlankPage(pageNumber, blankPageSizeForReference(referencePage));
}

// Page::width()/height() are device pixels at the document DPI, while the page
// editor writes PDF points, so a new page has to be sized from the point size.
// Passing the pixel size would make it dpi/72 times too large.
QSizeF Part::blankPageSizeForReference(int referencePage) const
{
    if (referencePage >= 0 && referencePage < static_cast<int>(m_document->pages())) {
        const QSizeF sizePt = m_document->pageSizeInPoints(referencePage);
        if (sizePt.width() > 0.0 && sizePt.height() > 0.0) {
            return sizePt;
        }
    }
    return QSizeF(595.0, 842.0); // A4
}

void Part::duplicatePage(int pageNumber)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canInsertPageFromPdf()) {
        KMessageBox::information(widget(), i18n("Pages can only be duplicated in local PDF files."));
        return;
    }

    const std::optional<bool> resolveDestinationConflicts = askWhetherToResolveDestinationConflicts(widget());
    if (!resolveDestinationConflicts) {
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    quint64 editId = 0;
    QString errorText;
    if (!m_document->duplicatePage(pageNumber, *resolveDestinationConflicts, &editId, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not duplicate the page."));
        } else {
            KMessageBox::information(widget(), i18n("Could not duplicate the page. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageAttachmentCommand(this, i18nc("Undo action", "Duplicate Page"), pageNumber, editId, true));
    refreshTemplateNotes();

    if (m_pageView) {
        m_pageView->displayMessage(i18n("Duplicated page %1.", pageNumber + 1));
    }
}

namespace {
Okular::NormalizedRect canonicalReadingViewRectangle(const Okular::Page *page, const QRectF &rectangle)
{
    const double l = rectangle.left(), t = rectangle.top(), r = rectangle.right(), b = rectangle.bottom();
    switch (page ? page->rotation() : Okular::Rotation0) {
    case Okular::Rotation90:
        return {t, 1.0 - r, b, 1.0 - l};
    case Okular::Rotation180:
        return {1.0 - r, 1.0 - b, 1.0 - l, 1.0 - t};
    case Okular::Rotation270:
        return {1.0 - b, l, 1.0 - t, r};
    case Okular::Rotation0:
        return {l, t, r, b};
    }
    return {l, t, r, b};
}
}

namespace {
using ReadingViewBatch = QList<QPair<int, QList<Okular::ReadingView>>>;

bool applyReadingViewBatch(Okular::Document *document, const ReadingViewBatch &batch, QString *error)
{
    ReadingViewBatch previous;
    for (const auto &entry : batch) {
        QString readError;
        const auto views = document->readingViews(entry.first, &readError);
        if (!readError.isEmpty()) {
            if (error) {
                *error = readError;
            }
            return false;
        }
        previous.append({entry.first, views});
    }
    // Publishing each intermediate page would rebuild every projection N times.
    // The caller refreshes once, and pushes the undo command outside this block.
    const QSignalBlocker blocker(document);
    for (qsizetype i = 0; i < batch.size(); ++i) {
        if (!document->setReadingViews(batch[i].first, batch[i].second, error)) {
            QString rollbackErrors;
            for (qsizetype j = i; j >= 0; --j) {
                QString rollbackError;
                if (!document->setReadingViews(previous[j].first, previous[j].second, &rollbackError)) {
                    rollbackErrors += rollbackError + QLatin1Char('\n');
                }
            }
            if (error && !rollbackErrors.isEmpty()) {
                *error += QLatin1Char('\n') + i18n("Could not restore all original Views: %1", rollbackErrors);
            }
            return false;
        }
    }
    return true;
}
}

bool Part::applyReadingViewsToDocument(int sourcePage)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews() || sourcePage < 0 || sourcePage >= int(m_document->pages())) {
        return false;
    }
    // Preflight every page before making any changes, including malformed data
    // on pages that would otherwise simply be overwritten.
    QList<QList<Okular::ReadingView>> original;
    for (int page = 0; page < int(m_document->pages()); ++page) {
        QString error;
        original.append(m_document->readingViews(page, &error));
        if (!error.isEmpty()) {
            return false;
        }
    }
    const auto source = original[sourcePage];
    if (source.isEmpty()) {
        return false;
    }
    ReadingViewBatch before;
    ReadingViewBatch after;
    for (int page = 0; page < original.size(); ++page) {
        if (page == sourcePage) {
            continue;
        }
        auto views = source;
        for (auto &view : views) {
            view.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        before.append({page, original[page]});
        after.append({page, views});
    }
    if (after.isEmpty()) {
        return true;
    }
    QString error;
    if (!applyReadingViewBatch(m_document, after, &error)) {
        refreshReadingViews();
        return false;
    }
    QStringList tokens;
    for (const auto &entry : after) {
        const QString token = m_document->readingViewPageToken(entry.first);
        if (token.isEmpty()) {
            applyReadingViewBatch(m_document, before, &error);
            refreshReadingViews();
            return false;
        }
        tokens.append(token);
    }
    QPointer<Part> self(this);
    const auto apply = [self, tokens](const ReadingViewBatch &saved, QString *operationError) {
        if (!self) {
            return false;
        }
        QHash<QString, int> pagesByToken;
        for (int page = 0; page < int(self->m_document->pages()); ++page) {
            const QString token = self->m_document->readingViewPageToken(page);
            if (!token.isEmpty()) {
                pagesByToken.insert(token, page);
            }
        }
        ReadingViewBatch resolved;
        for (qsizetype i = 0; i < tokens.size(); ++i) {
            const auto page = pagesByToken.constFind(tokens[i]);
            if (page == pagesByToken.cend()) {
                if (operationError) {
                    *operationError = i18n("The page containing these Views is no longer available.");
                }
                return false;
            }
            resolved.append({page.value(), saved[i].second});
        }
        const bool success = applyReadingViewBatch(self->m_document, resolved, operationError);
        self->refreshReadingViews();
        return success;
    };
    m_document->pushUndoCommand(new LivePdfLinkCommand(i18nc("Undo action", "Apply Views to Entire Document"),
        [apply, before](QString *e) { return apply(before, e); }, [apply, after](QString *e) { return apply(after, e); }));
    refreshReadingViews();
    return true;
}

void Part::stopClickNumbering()
{
    m_viewNumberingPrefix.clear();
    m_calloutNumberingPrefix.clear();
    if (m_documentWorkspace) {
        if (auto *view = m_documentWorkspace->mainView()) view->setClickNumberingTarget(PageView::ClickNumberingTarget::None);
        for (auto *view : m_documentWorkspace->auxiliaryViews()) view->setClickNumberingTarget(PageView::ClickNumberingTarget::None);
    } else if (m_pageView) {
        m_pageView->setClickNumberingTarget(PageView::ClickNumberingTarget::None);
    }
    if (m_numberByClicking) {
        const QSignalBlocker blocker(m_numberByClicking);
        m_numberByClicking->setChecked(false);
    }
}

void Part::numberReadingViewByClick(int pageNumber, const QString &viewId)
{
    auto *view = workspaceActivePageView();
    if (!view || view->clickNumberingTarget() != PageView::ClickNumberingTarget::Views || m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing()) return;
    QString error;
    const auto before = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        view->displayMessage(error);
        return;
    }
    auto ordered = before;
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) { return a.number < b.number; });
    const auto find = [&ordered](const QString &id) {
        return std::find_if(ordered.cbegin(), ordered.cend(), [&id](const auto &candidate) { return candidate.id == id; });
    };
    if (find(viewId) == ordered.cend()) return;
    auto prefix = m_viewNumberingPrefix.value(pageNumber);
    for (qsizetype i = 0; i < prefix.size(); ++i) {
        const auto previous = find(prefix[i]);
        if (previous == ordered.cend() || previous->number != i + 1) {
            prefix.clear(); // An external edit/undo invalidated the old sequence.
            break;
        }
    }
    if (prefix.contains(viewId)) {
        view->displayMessage(i18n("This View is already in the clicked sequence. Next number on this page: %1.", prefix.size() + 1));
        return;
    }
    prefix.append(viewId);
    QStringList sequence = prefix;
    for (const auto &definition : std::as_const(ordered)) {
        if (!sequence.contains(definition.id)) sequence.append(definition.id);
    }
    auto after = before;
    for (auto &definition : after) definition.number = int(sequence.indexOf(definition.id)) + 1;
    if (after != before && !commitReadingViews(pageNumber, after, i18nc("Undo action", "Number View by Clicking"))) {
        view->displayMessage(i18n("Could not reorder the Views. No click was added to the sequence."));
        return;
    }
    m_viewNumberingPrefix.insert(pageNumber, prefix);
    view->displayMessage(i18n("View numbered %1. Next number on this page: %2. Esc finishes numbering.", prefix.size(), prefix.size() + 1));
}

void Part::numberCalloutByClick(int pageNumber, Okular::Annotation *clickedAnnotation)
{
    auto *view = workspaceActivePageView();
    if (!view || view->clickNumberingTarget() != PageView::ClickNumberingTarget::NumberedCallouts || m_editingMode != EditingMode::Proofread || pageNumber < 0 || pageNumber >= int(m_document->pages())) return;
    const bool perPage = m_document->numberedCalloutNumberingRestartsPerPage();
    const int scope = perPage ? pageNumber : -1;
    auto prefix = m_calloutNumberingPrefix.value(scope);
    for (qsizetype i = 0; i < prefix.size(); ++i) {
        int matches = 0;
        bool stillOrdered = false;
        const int first = perPage ? pageNumber : 0;
        const int last = perPage ? pageNumber + 1 : int(m_document->pages());
        for (int page = first; page < last; ++page) {
            for (const auto *annotation : m_document->page(page)->annotations()) {
                if (page == prefix[i].first && annotation == prefix[i].second && annotation->isNumberedCallout()) {
                    ++matches;
                    stillOrdered = annotation->orderedCalloutNumber() == i + 1;
                }
            }
        }
        if (matches != 1 || !stillOrdered) {
            prefix.clear();
            break;
        }
    }
    const QPair<int, Okular::Annotation *> clicked(pageNumber, clickedAnnotation);
    if (prefix.contains(clicked)) {
        view->displayMessage(i18n("This Numbered Callout is already in the clicked sequence. Next number: %1.", prefix.size() + 1));
        return;
    }
    prefix.append(clicked);
    QString error;
    if (!m_document->reorderNumberedCallouts(prefix, pageNumber, &error)) {
        view->displayMessage(error.isEmpty() ? i18n("Could not reorder the Numbered Callouts.") : error);
        return;
    }
    m_calloutNumberingPrefix.insert(scope, prefix);
    view->displayMessage(perPage
        ? i18n("Callout numbered %1. Next number on this page: %2. Esc finishes numbering.", prefix.size(), prefix.size() + 1)
        : i18n("Callout numbered %1. Next number in this document: %2. Esc finishes numbering.", prefix.size(), prefix.size() + 1));
}

bool Part::commitReadingViewBatch(const QList<QPair<int, QList<Okular::ReadingView>>> &batch, const QString &undoText, QString *error)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews() || batch.isEmpty()) {
        return false;
    }
    ReadingViewBatch before;
    QSet<int> pages;
    for (const auto &entry : batch) {
        if (entry.first < 0 || entry.first >= int(m_document->pages()) || pages.contains(entry.first)) {
            if (error) *error = i18n("Invalid page selection for Views.");
            return false;
        }
        pages.insert(entry.first);
        QString readError;
        before.append({entry.first, m_document->readingViews(entry.first, &readError)});
        if (!readError.isEmpty()) {
            if (error) *error = readError;
            return false;
        }
    }
    if (!applyReadingViewBatch(m_document, batch, error)) {
        refreshReadingViews();
        return false;
    }
    QStringList tokens;
    for (const auto &entry : batch) {
        const QString token = m_document->readingViewPageToken(entry.first);
        if (token.isEmpty()) {
            QString rollbackError;
            applyReadingViewBatch(m_document, before, &rollbackError);
            if (error) *error = i18n("Could not identify the pages containing the generated Views.") + QLatin1Char('\n') + rollbackError;
            refreshReadingViews();
            return false;
        }
        tokens.append(token);
    }
    QPointer<Part> self(this);
    const auto apply = [self, tokens](const ReadingViewBatch &saved, QString *operationError) {
        if (!self) return false;
        ReadingViewBatch resolved;
        for (qsizetype i = 0; i < tokens.size(); ++i) {
            const int page = self->m_document->readingViewPageForToken(tokens[i]);
            if (page < 0) {
                if (operationError) *operationError = i18n("The page containing these Views is no longer available.");
                return false;
            }
            resolved.append({page, saved[i].second});
        }
        const bool success = applyReadingViewBatch(self->m_document, resolved, operationError);
        self->refreshReadingViews();
        return success;
    };
    m_document->pushUndoCommand(new LivePdfLinkCommand(undoText,
        [apply, before](QString *e) { return apply(before, e); },
        [apply, batch](QString *e) { return apply(batch, e); }));
    refreshReadingViews();
    return true;
}


void Part::generateReadingViews(ViewDetector detector)
{
    const bool useAi = detector != ViewDetector::Local;
    if (m_generatingReadingViews || m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || (useAi ? (!m_document->canRenderToImage() || !m_document->isAllowed(AllowCopy) || !m_document->isAllowed(AllowModify)) : !m_document->canGenerateReadingViews())) return;
    stopClickNumbering();
    // Keep the live backend alive until the worker has joined and the user has
    // accepted/rejected the batch. File reloads are deferred during this scope.
    QScopedValueRollback<bool> generationGuard(m_generatingReadingViews, true);
    QScopedValueRollback<bool> invalidationGuard(m_readingViewDetectionInvalidated, false);
    const int pageCount = int(m_document->pages());
    if (!pageCount) return;
    const int currentPage = qBound(0, workspaceActivePageNumber(), pageCount - 1);
    const auto title = (detector == ViewDetector::Chat ? m_chatReadingViews : useAi ? m_aiReadingViews : m_generateReadingViews)->text().remove(QChar(0x2026));
    QString base, model, layoutKey;
    bool glmLayout = false;
    if (detector == ViewDetector::Glm) {
        GlmOcrSettings settings;
        settings.load();
        glmLayout = settings.layoutProvider() == GlmOcrSettings::EnumLayoutProvider::ZhipuGlmOcr;
        layoutKey = glmLayout ? settings.layoutApiKey() : settings.siliconFlowApiKey();
        base = glmLayout ? m_glmOcrBaseUrl : AiPageAnalysis::siliconFlowBase;
        model = glmLayout ? QStringLiteral("glm-ocr") : AiPageAnalysis::siliconFlowModel;
    } else if (detector == ViewDetector::Chat) {
        AiServiceSettings settings;
        settings.load();
        base = settings.baseUrl();
        model = settings.modelId();
        layoutKey = settings.apiKey();
    }
    QDialog dialog(widget());
    dialog.setWindowTitle(title);
    dialog.setObjectName(QStringLiteral("generateReadingViewsDialog"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *description = new QLabel(useAi
        ? i18n("Send images of the selected pages to %1 (%2) to detect reading regions. Review the results before applying them.", QUrl(base).host(), model)
        : i18n("Detect page regions locally and create editable Views. Detection can be imperfect; you can adjust the ranges and numbers afterwards. PDF content and annotations are not changed."), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *pagesGroup = new QGroupBox(i18n("Pages"), &dialog);
    auto *pagesLayout = new QVBoxLayout(pagesGroup);
    auto *current = new QRadioButton(i18n("Current page (%1)", currentPage + 1), pagesGroup);
    auto *all = new QRadioButton(i18n("All pages"), pagesGroup);
    auto *range = new QRadioButton(i18n("Pages:"), pagesGroup);
    auto *rangeEdit = new QLineEdit(pagesGroup);
    current->setObjectName(QStringLiteral("generateViewsCurrentPage"));
    all->setObjectName(QStringLiteral("generateViewsAllPages"));
    range->setObjectName(QStringLiteral("generateViewsPageRange"));
    rangeEdit->setObjectName(QStringLiteral("generateViewsRangeEdit"));
    rangeEdit->setPlaceholderText(i18n("For example: 1-3, 5, 8-10"));
    rangeEdit->setEnabled(false);
    current->setChecked(true);
    pagesLayout->addWidget(current);
    pagesLayout->addWidget(all);
    auto *rangeRow = new QHBoxLayout;
    rangeRow->addWidget(range);
    rangeRow->addWidget(rangeEdit);
    pagesLayout->addLayout(rangeRow);
    layout->addWidget(pagesGroup);
    auto *skipExisting = new QCheckBox(i18n("Skip pages that already have Views"), &dialog);
    skipExisting->setObjectName(QStringLiteral("generateViewsSkipExisting"));
    skipExisting->setChecked(true);
    layout->addWidget(skipExisting);
    auto *note = new QLabel(i18n("Pages without detected regions are left unchanged. Applying the generated Views can be undone in one step."), &dialog);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto *generate = buttons->addButton(useAi ? i18n("Send and generate") : i18nc("@action:button", "Generate"), QDialogButtonBox::AcceptRole);
    if (detector == ViewDetector::Glm && layoutKey.trimmed().isEmpty()) {
        description->setText(i18n("Enter the selected provider’s API key in OCR and Layout Services settings."));
        generate->setEnabled(false);
    } else if (detector == ViewDetector::Chat && (base.trimmed().isEmpty() || model.trimmed().isEmpty())) {
        description->setText(i18n("Set the model and API base URL in General AI settings."));
        generate->setEnabled(false);
    }
    layout->addWidget(buttons);
    connect(range, &QRadioButton::toggled, rangeEdit, &QWidget::setEnabled);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QList<int> selected;
    while (selected.isEmpty()) {
        if (dialog.exec() != QDialog::Accepted) return;
        if (current->isChecked()) selected.append(currentPage);
        else if (all->isChecked()) {
            for (int page = 0; page < pageCount; ++page) selected.append(page);
        } else {
            const QPageRanges ranges = QPageRanges::fromString(rangeEdit->text());
            if (!ranges.isEmpty() && ranges.firstPage() >= 1 && ranges.lastPage() <= pageCount) {
                for (const auto &r : ranges.toRangeList())
                    for (int page = r.from; page <= r.to; ++page) selected.append(page - 1);
            }
            if (selected.isEmpty()) KMessageBox::information(&dialog, i18n("Enter a valid page range between 1 and %1.", pageCount));
        }
    }
    QMap<int, QList<Okular::ReadingView>> original;
    QList<int> requested;
    for (int page : selected) {
        QString error;
        const auto views = m_document->readingViews(page, &error);
        if (!error.isEmpty()) {
            KMessageBox::information(widget(), error);
            return;
        }
        if (skipExisting->isChecked() && !views.isEmpty()) continue;
        original.insert(page, views);
        requested.append(page);
    }
    if (requested.isEmpty()) {
        KMessageBox::information(widget(), i18n("All selected pages already have Views. No changes were made."));
        return;
    }
    const QUrl documentUrl = url();
    QString error;
    ReadingViewGenerationResult result;
    QProgressDialog progress(i18n("Preparing View detection..."), i18n("Cancel"), 0, requested.size(), widget());
    progress.setWindowTitle(title);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    std::atomic_bool cancelled = false;
    if (useAi) {
        QNetworkAccessManager network;
        progress.show();
        for (int i = 0; i < requested.size(); ++i) {
            const int page = requested[i];
            progress.setValue(i);
            progress.setLabelText(i18n("Detecting Views on page %1...", page + 1));
            if (progress.wasCanceled() || m_readingViewDetectionInvalidated || url() != documentUrl) break;
            const auto size = m_document->pageSizeInPoints(page);
            const int dpi = size.isEmpty() ? 0 : int(std::min(216.0, 1600.0 * 72 / std::max(size.width(), size.height())));
            if (dpi < 1) {
                error = i18n("This page is too large for whole-page AI analysis.");
                break;
            }
            const auto image = m_document->renderToImage(page, dpi, false, &error);
            if (image.isNull()) break;
            auto *reply = glmLayout ? AiPageAnalysis::requestLayout(network, base, layoutKey, image, error)
                                                       : detector == ViewDetector::Glm ? AiPageAnalysis::requestSiliconFlowOcr(network, layoutKey, image, AiPageAnalysis::SiliconTask::Views, error)
                                                       : AiPageAnalysis::requestChatViews(network, base, model, layoutKey, image, error);
            if (!reply) break;
            QEventLoop wait;
            connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
            connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
            if (!reply->isFinished()) wait.exec();
            if (progress.wasCanceled()) break;
            QList<AiPageAnalysis::Region> regions;
            if (glmLayout) {
                const auto response = AiChat::response(reply, error);
                if (error.isEmpty()) regions = AiPageAnalysis::layoutViews(response, error);
            } else {
                const auto answer = AiChat::answer(reply, error);
                if (error.isEmpty()) regions = detector == ViewDetector::Glm ? AiPageAnalysis::siliconRegions(answer, true, error) : AiPageAnalysis::chatRegions(answer, error, false);
            }
            reply->deleteLater();
            if (!error.isEmpty()) break;
            auto &rectangles = result.rectangles[page];
            for (const auto &region : regions) {
                const auto &r = region.rectangle;
                rectangles.append({r.left(), r.top(), r.right(), r.bottom()});
            }
        }
        result.cancelled = progress.wasCanceled();
        result.success = result.rectangles.size() == requested.size();
        result.errorText = m_readingViewDetectionInvalidated ? i18n("The document changed during detection. No Views were applied.") : error;
        progress.hide();
    } else {
        std::unique_ptr<ClosedTemporaryPdfFile> snapshot(createClosedOcrTemporaryPdfFile(QStringLiteral("views")));
        if (!snapshot || !m_document->saveChanges(snapshot->fileName(), &error)) {
            KMessageBox::information(widget(), i18n("Could not prepare the current document for View detection. %1", error));
            return;
        }
        connect(&progress, &QProgressDialog::canceled, &dialog, [&cancelled] { cancelled.store(true); });
        QPointer<QProgressDialog> progressPointer(&progress);
        QFutureWatcher<Okular::ReadingViewGenerationResult> watcher;
        connect(&watcher, &QFutureWatcher<Okular::ReadingViewGenerationResult>::finished, &progress, &QDialog::accept);
        watcher.setFuture(QtConcurrent::run([document = m_document, source = snapshot->fileName(), requested, &cancelled, progressPointer] {
            return document->generateReadingViews(source, requested, [&cancelled, progressPointer](int completed, int total, int page) {
                if (progressPointer) QMetaObject::invokeMethod(progressPointer, [progressPointer, completed, total, page] {
                    if (progressPointer) {
                        progressPointer->setMaximum(total);
                        progressPointer->setValue(completed);
                        progressPointer->setLabelText(i18n("Detecting Views on page %1...", page));
                    }
                }, Qt::QueuedConnection);
                return !cancelled.load();
            });
        }));
        if (!watcher.isFinished()) progress.exec();
        if (watcher.isRunning()) {
            cancelled.store(true);
            watcher.waitForFinished();
        }
        result = watcher.result();
        progress.hide();
    }
    if (cancelled.load() || result.cancelled) return;
    if (!result.success) {
        KMessageBox::information(widget(), result.errorText.isEmpty() ? i18n("Could not detect Views.") : result.errorText);
        return;
    }
    if (m_readingViewDetectionInvalidated || url() != documentUrl || int(m_document->pages()) != pageCount) {
        KMessageBox::information(widget(), i18n("The document changed during detection. No Views were applied."));
        return;
    }
    ReadingViewBatch batch;
    int count = 0, replaced = 0;
    for (int page : requested) {
        const auto previous = m_document->readingViews(page, &error);
        if (!error.isEmpty() || previous != original.value(page)) {
            KMessageBox::information(widget(), i18n("The Views changed during detection. No generated Views were applied."));
            return;
        }
        const auto rectangles = result.rectangles.value(page);
        if (rectangles.isEmpty()) continue;
        QList<Okular::ReadingView> views;
        for (const auto &rect : rectangles) views.append({QUuid::createUuid().toString(QUuid::WithoutBraces), int(views.size()) + 1, rect});
        count += views.size();
        if (!previous.isEmpty()) ++replaced;
        batch.append({page, views});
    }
    if (batch.isEmpty()) {
        KMessageBox::information(widget(), i18n("No page regions were detected. No changes were made."));
        return;
    }
    if (!reviewGeneratedViews(batch, count, replaced, title, documentUrl)) return;
    // The confirmation itself runs an event loop; revalidate after it closes.
    if (m_readingViewDetectionInvalidated || url() != documentUrl || int(m_document->pages()) != pageCount) {
        KMessageBox::information(widget(), i18n("The document changed during detection. No Views were applied."));
        return;
    }
    for (int page : requested) {
        const auto previous = m_document->readingViews(page, &error);
        if (!error.isEmpty() || previous != original.value(page)) {
            KMessageBox::information(widget(), i18n("The Views changed during detection. No generated Views were applied."));
            return;
        }
    }
    if (!commitReadingViewBatch(batch, i18nc("Undo action", "Auto-generate Reading Views"), &error))
        KMessageBox::information(widget(), error.isEmpty() ? i18n("Could not apply the generated Views.") : error);
}

bool Part::reviewGeneratedViews(const QList<QPair<int, QList<Okular::ReadingView>>> &batch, int count, int replaced, const QString &title, const QUrl &documentUrl)
{
    QDialog confirm(widget());
    confirm.setObjectName(QStringLiteral("confirmReadingViewsDialog"));
    confirm.setWindowTitle(title);
    auto *reviewLayout = new QVBoxLayout(&confirm);
    auto *summary = new QLabel(i18n("Apply %1 generated Views to %2 pages? Existing Views will be replaced on %3 pages. You can adjust the results manually or undo this operation.", count, batch.size(), replaced), &confirm);
    summary->setWordWrap(true);
    reviewLayout->addWidget(summary);
    auto *pageChoice = new QComboBox(&confirm);
    for (const auto &entry : batch)
        pageChoice->addItem(i18n("Page %1", entry.first + 1));
    reviewLayout->addWidget(pageChoice);
    auto *preview = new QLabel(&confirm);
    preview->setAlignment(Qt::AlignCenter);
    reviewLayout->addWidget(preview);
    const auto showPreview = [&](int row) {
        if (m_readingViewDetectionInvalidated || url() != documentUrl) {
            preview->clear();
            return;
        }
        const auto &[page, views] = batch.at(row);
        const auto size = m_document->pageSizeInPoints(page);
        const int dpi = size.isEmpty() ? 0 : int(std::min({144.0, 640.0 * 72 / size.width(), 440.0 * 72 / size.height()}));
        const auto image = dpi > 0 ? m_document->renderToImage(page, dpi, false) : QImage();
        if (image.isNull()) {
            preview->clear();
            return;
        }
        auto thumbnail = QPixmap::fromImage(image);
        QPainter painter(&thumbnail);
        painter.setPen(QPen(Qt::blue, 1));
        for (const auto &view : views) {
            const auto &r = view.rectangle;
            const QRectF box(QPointF(r.left * image.width(), r.top * image.height()), QPointF(r.right * image.width(), r.bottom * image.height()));
            painter.drawRect(box);
            painter.drawText(box, Qt::AlignTop | Qt::AlignLeft, QString::number(view.number));
        }
        painter.end();
        preview->setPixmap(thumbnail);
    };
    connect(pageChoice, &QComboBox::currentIndexChanged, &confirm, showPreview);
    showPreview(0);
    auto *reviewButtons = new QDialogButtonBox(QDialogButtonBox::Cancel, &confirm);
    reviewButtons->addButton(i18nc("@action:button", "Apply"), QDialogButtonBox::AcceptRole);
    connect(reviewButtons, &QDialogButtonBox::accepted, &confirm, &QDialog::accept);
    connect(reviewButtons, &QDialogButtonBox::rejected, &confirm, &QDialog::reject);
    reviewLayout->addWidget(reviewButtons);
    return confirm.exec() == QDialog::Accepted;
}

void Part::refreshReadingViews()
{
    if (m_documentWorkspace) {
        if (PageView *view = m_documentWorkspace->mainView()) {
            view->refreshReadingViews();
        }
        for (PageView *view : m_documentWorkspace->auxiliaryViews()) {
            view->refreshReadingViews();
        }
    } else if (m_pageView) {
        m_pageView->refreshReadingViews();
    }
    updatePageEditActions();
}

bool Part::commitReadingViews(int pageNumber, const QList<Okular::ReadingView> &views, const QString &undoText)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews() || pageNumber < 0 || pageNumber >= int(m_document->pages())) {
        return false;
    }
    QString error;
    const auto before = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return false;
    }
    if (!m_document->setReadingViews(pageNumber, views, &error)) {
        KMessageBox::information(widget(), error.isEmpty() ? i18n("Could not update the Views.") : error);
        return false;
    }
    // The backend assigns a persistent page identity on the first successful edit.
    // Resolve it again on undo/redo, rather than assuming a logical page number
    // still denotes the same page after insertions, moves or a save/reopen swap.
    const QString token = m_document->readingViewPageToken(pageNumber);
    QPointer<Part> self(this);
    const auto apply = [self, token](const QList<Okular::ReadingView> &items, QString *operationError) {
        if (!self || token.isEmpty()) {
            return false;
        }
        const int page = self->m_document->readingViewPageForToken(token);
        if (page < 0) {
            if (operationError) {
                *operationError = i18n("The page containing these Views is no longer available.");
            }
            return false;
        }
        if (!self->m_document->setReadingViews(page, items, operationError)) {
            return false;
        }
        self->refreshReadingViews();
        return true;
    };
    m_document->pushUndoCommand(new LivePdfLinkCommand(undoText, [apply, before](QString *e) { return apply(before, e); }, [apply, views](QString *e) { return apply(views, e); }));
    refreshReadingViews();
    return true;
}

void Part::addReadingView(int pageNumber, const QRectF &displayRectangle)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews()) {
        return;
    }
    QString error;
    const auto views = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return;
    }
    int maximum = 0;
    for (const auto &view : views) {
        maximum = qMax(maximum, view.number);
    }
    if (maximum == std::numeric_limits<int>::max()) {
        KMessageBox::information(widget(), i18n("Cannot add another View: the maximum View number has been reached. Renumber an existing View first."));
        return;
    }
    addReadingViewWithNumber(pageNumber, displayRectangle, maximum + 1);
}

bool Part::addReadingViewWithNumber(int pageNumber, const QRectF &displayRectangle, int number)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews()
        || pageNumber < 0 || pageNumber >= int(m_document->pages()) || number <= 0 || !displayRectangle.isValid()) {
        return false;
    }
    QString error;
    auto views = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return false;
    }
    Okular::ReadingView view;
    view.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    view.number = number;
    view.rectangle = canonicalReadingViewRectangle(m_document->page(pageNumber), displayRectangle);
    views.append(view);
    return commitReadingViews(pageNumber, views, i18nc("Undo action", "Add View"));
}

void Part::editReadingViewNumber(int pageNumber, const QString &id)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews()) {
        return;
    }
    QString error;
    auto views = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return;
    }
    for (auto &view : views) {
        if (view.id != id) {
            continue;
        }
        bool accepted = false;
        const int number = QInputDialog::getInt(widget(), i18n("Edit View Number"), i18n("View number:"), view.number, 1, std::numeric_limits<int>::max(), 1, &accepted);
        if (accepted && number != view.number) {
            view.number = number;
            commitReadingViews(pageNumber, views, i18nc("Undo action", "Edit View Number"));
        }
        return;
    }
}

void Part::deleteReadingView(int pageNumber, const QString &id)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews()) {
        return;
    }
    QString error;
    auto views = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return;
    }
    const auto count = views.removeIf([&id](const Okular::ReadingView &view) { return view.id == id; });
    if (count) {
        commitReadingViews(pageNumber, views, i18nc("Undo action", "Delete View"));
    }
}

void Part::changeReadingViewRectangle(int pageNumber, const QString &id, const QRectF &displayRectangle)
{
    if (m_editingMode != EditingMode::ContentRecognition || !canUsePageLevelEditing() || !m_document->canEditReadingViews()
        || pageNumber < 0 || pageNumber >= int(m_document->pages()) || !displayRectangle.isValid()) {
        return;
    }
    QString error;
    auto views = m_document->readingViews(pageNumber, &error);
    if (!error.isEmpty()) {
        KMessageBox::information(widget(), error);
        return;
    }
    for (auto &view : views) {
        if (view.id == id) {
            view.rectangle = canonicalReadingViewRectangle(m_document->page(pageNumber), displayRectangle);
            commitReadingViews(pageNumber, views, i18nc("Undo action", "Change View Range"));
            return;
        }
    }
}

void Part::startBatchNamedDestinationCreation()
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks()) {
        KMessageBox::information(widget(), i18n("Named destinations cannot be added to this document."));
        return;
    }

    QDialog dialog(widget());
    dialog.setWindowTitle(i18n("Add Named Destinations from Template"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *templateEdit = new QLineEdit(m_batchNamedDestinationTemplate, &dialog);
    templateEdit->setPlaceholderText(QStringLiteral("eq-{x}"));
    auto *firstNumber = new QSpinBox(&dialog);
    firstNumber->setRange(0, 1000000000);
    firstNumber->setValue(m_batchNamedDestinationNextNumber);
    form->addRow(i18n("Name template:"), templateEdit);
    form->addRow(i18n("First number:"), firstNumber);
    layout->addLayout(form);
    auto *hint = new QLabel(i18n("Use exactly one {x} placeholder. Each page click replaces it with the next number."), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto updateAcceptButton = [templateEdit, buttons] {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(templateEdit->text().count(QStringLiteral("{x}")) == 1);
    };
    connect(templateEdit, &QLineEdit::textChanged, &dialog, [updateAcceptButton] { updateAcceptButton(); });
    updateAcceptButton();

    QHash<QString, QString> existingDestinationViewports;
    const QVariantList existingDestinations = m_document->metaData(QStringLiteral("NamedViewports")).toList();
    for (const QVariant &value : existingDestinations) {
        const QVariantMap destination = value.toMap();
        const QString name = destination.value(QStringLiteral("name")).toString();
        const QString viewport = destination.value(QStringLiteral("viewport")).toString();
        if (!name.isEmpty() && Okular::DocumentViewport(viewport).isValid()) {
            existingDestinationViewports.insert(name, viewport);
        }
    }

    bool replaceConflicts = false;
    while (true) {
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }

        const QString nameTemplate = templateEdit->text().trimmed();
        const int startNumber = firstNumber->value();
        const int placeholder = nameTemplate.indexOf(QStringLiteral("{x}"));
        const QString prefix = nameTemplate.left(placeholder);
        const QString suffix = nameTemplate.mid(placeholder + 3);
        QList<QPair<int, QString>> numberedConflicts;
        for (auto existing = existingDestinationViewports.cbegin(); existing != existingDestinationViewports.cend(); ++existing) {
            const QString &existingName = existing.key();
            if (!existingName.startsWith(prefix) || !existingName.endsWith(suffix) || existingName.size() < prefix.size() + suffix.size()) {
                continue;
            }
            const QString numberText = existingName.mid(prefix.size(), existingName.size() - prefix.size() - suffix.size());
            bool isNumber = false;
            const int number = numberText.toInt(&isNumber);
            QString generatedName = nameTemplate;
            generatedName.replace(QStringLiteral("{x}"), QString::number(number));
            if (isNumber && number >= startNumber && generatedName == existingName) {
                numberedConflicts.append(qMakePair(number, existingName));
            }
        }
        std::sort(numberedConflicts.begin(), numberedConflicts.end(), [](const auto &left, const auto &right) { return left.first < right.first; });

        if (numberedConflicts.isEmpty()) {
            replaceConflicts = false;
            break;
        }

        QStringList conflictNames;
        constexpr int maximumShownConflicts = 10;
        const int shownConflictCount = std::min(maximumShownConflicts, static_cast<int>(numberedConflicts.size()));
        for (int index = 0; index < shownConflictCount; ++index) {
            conflictNames.append(numberedConflicts.at(index).second);
        }
        QString conflictSummary = conflictNames.join(QStringLiteral(", "));
        if (numberedConflicts.size() > maximumShownConflicts) {
            conflictSummary += i18n(" and %1 more", numberedConflicts.size() - maximumShownConflicts);
        }
        const auto choice = KMessageBox::questionTwoActionsCancel(
            &dialog,
            i18np("This sequence conflicts with an existing named destination: %2\n\nContinuing will replace it when that number is placed.",
                  "This sequence conflicts with %1 existing named destinations: %2\n\nContinuing will replace them when those numbers are placed.",
                  numberedConflicts.size(),
                  conflictSummary),
            i18n("Named Destination Conflicts"),
            KGuiItem(i18n("Replace on Conflict"), QStringLiteral("edit-redo")),
            KGuiItem(i18n("Change Template"), QStringLiteral("edit-rename")));
        if (choice == KMessageBox::Cancel) {
            return;
        }
        if (choice == KMessageBox::SecondaryAction) {
            continue;
        }
        replaceConflicts = true;
        break;
    }

    m_batchNamedDestinationTemplate = templateEdit->text().trimmed();
    m_batchNamedDestinationNextNumber = firstNumber->value();
    m_batchNamedDestinationReplaceConflicts = replaceConflicts;
    m_batchNamedDestinationCreationActive = true;
    m_batchNamedDestinationExistingViewports = std::move(existingDestinationViewports);
    if (PageView *view = workspaceActivePageView()) {
        QString firstName = m_batchNamedDestinationTemplate;
        firstName.replace(QStringLiteral("{x}"), QString::number(m_batchNamedDestinationNextNumber));
        view->startNamedDestinationCreation(true);
        view->displayMessage(i18n("Click to place '%1'. Each further click uses the next number; press Esc or right-click to finish.", firstName));
    }
}

void Part::addNamedDestination(int pageNumber, const Okular::NormalizedPoint &displayPosition)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || pageNumber < 0 || pageNumber >= static_cast<int>(m_document->pages())) {
        KMessageBox::information(widget(), i18n("A named destination cannot be added here."));
        return;
    }

    if (m_batchNamedDestinationCreationActive) {
        PageView *placementView = qobject_cast<PageView *>(sender());
        QString name = m_batchNamedDestinationTemplate;
        name.replace(QStringLiteral("{x}"), QString::number(m_batchNamedDestinationNextNumber));
        if (!addNamedDestinationWithName(pageNumber, displayPosition, name, m_batchNamedDestinationReplaceConflicts)) {
            m_batchNamedDestinationCreationActive = false;
            m_batchNamedDestinationExistingViewports.clear();
            if (placementView) {
                placementView->cancelNamedDestinationCreation();
            }
            return;
        }
        ++m_batchNamedDestinationNextNumber;
        QString nextName = m_batchNamedDestinationTemplate;
        nextName.replace(QStringLiteral("{x}"), QString::number(m_batchNamedDestinationNextNumber));
        if (placementView) {
            placementView->displayMessage(i18n("Added '%1'. Next: '%2'. Press Esc or right-click to finish.", name, nextName));
        }
        return;
    }

    bool accepted = false;
    QString name = QInputDialog::getText(widget(), i18n("Add Named Destination"), i18n("Name:"), QLineEdit::Normal, QString(), &accepted).trimmed();
    if (!accepted || name.isEmpty()) {
        return;
    }

    addNamedDestinationWithName(pageNumber, displayPosition, name, false);
}

bool Part::addNamedDestinationWithName(int pageNumber, const Okular::NormalizedPoint &displayPosition, const QString &name, bool replaceExistingWithoutPrompt)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || pageNumber < 0 || pageNumber >= static_cast<int>(m_document->pages()) || name.isEmpty()) {
        return false;
    }

    std::optional<Okular::DocumentViewport> previousDestination;
    bool nameExists = false;
    if (m_batchNamedDestinationCreationActive) {
        const auto existing = m_batchNamedDestinationExistingViewports.constFind(name);
        if (existing != m_batchNamedDestinationExistingViewports.cend()) {
            const Okular::DocumentViewport viewport(existing.value());
            if (viewport.isValid()) {
                previousDestination = viewport;
                nameExists = true;
            }
        }
    } else {
        const QVariantList existingDestinations = m_document->metaData(QStringLiteral("NamedViewports")).toList();
        for (const QVariant &value : existingDestinations) {
            const QVariantMap destination = value.toMap();
            if (destination.value(QStringLiteral("name")).toString() != name) {
                continue;
            }
            const Okular::DocumentViewport viewport(destination.value(QStringLiteral("viewport")).toString());
            if (viewport.isValid()) {
                previousDestination = viewport;
                nameExists = true;
            }
            break;
        }
    }
    if (nameExists && !replaceExistingWithoutPrompt) {
        const auto answer = KMessageBox::questionTwoActions(
            widget(), i18n("A named destination called '%1' already exists. Replace it?", name), i18n("Replace Named Destination"), KGuiItem(i18n("Replace"), QStringLiteral("edit-redo")), KStandardGuiItem::cancel());
        if (answer != KMessageBox::PrimaryAction) {
            return false;
        }
    }

    Okular::NormalizedPoint position = displayPosition;
    const Okular::Page *page = m_document->page(pageNumber);
    if (page) {
        switch (page->rotation()) {
        case Okular::Rotation90:
            position = Okular::NormalizedPoint(displayPosition.y, 1.0 - displayPosition.x);
            break;
        case Okular::Rotation180:
            position = Okular::NormalizedPoint(1.0 - displayPosition.x, 1.0 - displayPosition.y);
            break;
        case Okular::Rotation270:
            position = Okular::NormalizedPoint(1.0 - displayPosition.y, displayPosition.x);
            break;
        case Okular::Rotation0:
            break;
        }
    }

    Okular::DocumentViewport destination(pageNumber);
    destination.rePos.enabled = true;
    destination.rePos.normalizedX = position.x;
    destination.rePos.normalizedY = position.y;
    destination.rePos.pos = Okular::DocumentViewport::TopLeft;

    QString errorText;
    if (!applyLiveNamedDestination(name, destination, &errorText)) {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not add the named destination.") : i18n("Could not add the named destination. %1", errorText));
        return false;
    }
    m_document->pushUndoCommand(new LiveNamedDestinationCommand(this, i18nc("Undo action", "Add Named Destination"), name, previousDestination, destination));

    if (QAction *showDestinations = actionCollection()->action(QStringLiteral("view_toggle_named_destinations"))) {
        showDestinations->setChecked(true);
    }
    if (PageView *view = workspaceActivePageView()) {
        view->displayMessage(i18n("Added named destination '%1'.", name));
    }
    return true;
}

namespace {
// Converts a point from the displayed viewer orientation to the page's native
// PDF origin and rotation. The page editor builds user-space coordinates from
// native page geometry, so a position taken from the viewport must be
// un-rotated first. This mirrors the conversion the named-destination tool
// already applies before writing a canonical normalized position.
Okular::NormalizedPoint displayToNativePagePoint(const Okular::Page *page, const Okular::NormalizedPoint &display)
{
    if (!page) {
        return display;
    }
    switch (page->rotation()) {
    case Okular::Rotation90:
        return Okular::NormalizedPoint(display.y, 1.0 - display.x);
    case Okular::Rotation180:
        return Okular::NormalizedPoint(1.0 - display.x, 1.0 - display.y);
    case Okular::Rotation270:
        return Okular::NormalizedPoint(1.0 - display.y, display.x);
    case Okular::Rotation0:
        break;
    }
    return display;
}
}

QString Part::nextNotePageDestinationName(int sourcePageNumberOneBased) const
{
    const QString prefix = Okular::NumberedCalloutGeometry::NoteLabel::destinationPrefix(sourcePageNumberOneBased);
    int highestSequence = 0;
    const QVariantList existingDestinations = m_document->metaData(QStringLiteral("NamedViewports")).toList();
    for (const QVariant &value : existingDestinations) {
        const QString name = value.toMap().value(QStringLiteral("name")).toString();
        if (!name.startsWith(prefix)) {
            continue;
        }
        bool isNumber = false;
        const int sequence = name.mid(prefix.size()).toInt(&isNumber);
        if (isNumber && sequence > highestSequence) {
            highestSequence = sequence;
        }
    }
    return prefix + QString::number(highestSequence + 1);
}

void Part::addNotePage(PageView *sourceView, int pageNumber, const Okular::NormalizedPoint &displayPosition)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive) {
        KMessageBox::information(widget(), i18n("Note pages can only be added to local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }
    if (!m_document->canInsertBlankPage() || !m_document->canEditPdfLinks()) {
        KMessageBox::information(widget(), i18n("This document does not support adding a note page."));
        return;
    }

    const Okular::Page *sourcePage = m_document->page(pageNumber);
    if (!sourcePage) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    // Okular page sizes are device pixels at the document DPI, while the page
    // editor writes PDF points. pageSizeInPoints() is already in points, in
    // canonical page axes; the native rotation is re-applied for the mark,
    // which is positioned in the displayed page box.
    const QSizeF canonicalSizePt = m_document->pageSizeInPoints(pageNumber);
    if (canonicalSizePt.width() <= 0.0 || canonicalSizePt.height() <= 0.0) {
        KMessageBox::information(widget(), i18n("The size of the note page could not be determined."));
        return;
    }
    QSizeF displayedSizePt = canonicalSizePt;
    if (static_cast<int>(sourcePage->rotation()) % 2) {
        displayedSizePt.transpose();
    }

    const QString destinationName = nextNotePageDestinationName(pageNumber + 1);
    // The visible numbering follows the destination's per-page sequence, so the
    // link, the note page heading and the name all say the same thing. The name
    // is read back with the same parser that labels an existing note link, so
    // the two can never disagree.
    const int noteNumber = Okular::NumberedCalloutGeometry::NoteLabel::noteNumberForDestination(destinationName);
    if (noteNumber <= 0) {
        KMessageBox::information(widget(), i18n("The note page number could not be determined."));
        return;
    }
    const QString markLabel = Okular::NumberedCalloutGeometry::NoteLabel::markText(noteNumber);
    const QString pageHeading = Okular::NumberedCalloutGeometry::NoteLabel::pageHeading(noteNumber);
    // The label is drawn horizontally in the page's own coordinate system, so on
    // a rotated page its long axis runs along the other displayed axis. The box
    // is transposed before normalizing so the text is never clipped; it then
    // reads with the page, like every other piece of page content.
    QSizeF labelBoxPt = Okular::NumberedCalloutGeometry::NoteLabel::markBoxSize(markLabel);
    if (static_cast<int>(sourcePage->rotation()) % 2) {
        labelBoxPt.transpose();
    }

    // The label is the link itself, so it is placed at the click and kept inside
    // the page rather than clamped afterwards.
    const double markWidthNorm = qBound(0.002, labelBoxPt.width() / displayedSizePt.width(), 1.0);
    const double markHeightNorm = qBound(0.002, labelBoxPt.height() / displayedSizePt.height(), 1.0);
    const double halfMarkWidth = markWidthNorm / 2.0;
    const double halfMarkHeight = markHeightNorm / 2.0;
    const double centerX = qBound(halfMarkWidth, displayPosition.x, 1.0 - halfMarkWidth);
    const double centerY = qBound(halfMarkHeight, displayPosition.y, 1.0 - halfMarkHeight);
    const Okular::NormalizedPoint displayFirst(centerX - halfMarkWidth, centerY - halfMarkHeight);
    const Okular::NormalizedPoint displaySecond(centerX + halfMarkWidth, centerY + halfMarkHeight);
    const Okular::NormalizedPoint nativeFirst = displayToNativePagePoint(sourcePage, displayFirst);
    const Okular::NormalizedPoint nativeSecond = displayToNativePagePoint(sourcePage, displaySecond);
    const QRectF linkRectangle = QRectF(QPointF(nativeFirst.x, nativeFirst.y), QPointF(nativeSecond.x, nativeSecond.y)).normalized();
    if (linkRectangle.width() <= 0.0 || linkRectangle.height() <= 0.0 || linkRectangle.left() < 0.0 || linkRectangle.top() < 0.0 || linkRectangle.right() > 1.0 || linkRectangle.bottom() > 1.0) {
        return;
    }

    if (documentHasTemplateNotes()) {
        refreshTemplateNotes();
    }

    // 1. Append a blank page as large as the page the user clicked, headed with
    //    the note it holds.
    quint64 editId = 0;
    QString errorText;
    const int insertAfterPageNumber = pageCount - 1;
    if (!m_document->insertBlankPage(insertAfterPageNumber, canonicalSizePt.width(), canonicalSizePt.height(), &editId, &errorText, pageHeading)) {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not append the note page.") : i18n("Could not append the note page. %1", errorText));
        return;
    }

    // The blank page was appended at the end, so it is the last page and the
    // source page keeps its number.
    const int notePageNumber = static_cast<int>(m_document->pages()) - 1;
    DocumentViewport destination(notePageNumber);
    destination.rePos.enabled = true;
    destination.rePos.normalizedX = 0.0;
    destination.rePos.normalizedY = 0.0;
    destination.rePos.pos = DocumentViewport::TopLeft;

    // 2. Name the new page.
    if (!applyLiveNamedDestination(destinationName, destination, &errorText)) {
        const QString destinationError = errorText;
        m_document->detachPage(insertAfterPageNumber + 1, editId, &errorText);
        KMessageBox::information(widget(), i18n("Could not add the note page destination.") + (destinationError.isEmpty() ? QString() : QStringLiteral("\n") + destinationError));
        return;
    }

    // 3. Label the clicked position with a link to the note page.
    QPointer<Document> document = m_document;
    const auto createLink = [document, pageNumber, linkRectangle, destinationName, markLabel](QString *linkError) {
        const Okular::PdfLinkAppearance appearance {Okular::PdfLinkAppearance::NoteLabel, markLabel};
        if (!document || !document->createInternalLink(pageNumber + 1, linkRectangle.left(), linkRectangle.top(), linkRectangle.right(), linkRectangle.bottom(), destinationName, 0, 0.0, 0.0, linkError, appearance)) {
            return false;
        }
        // The label is drawn as part of the page image, so the view's cached copy
        // of that page has to be replaced rather than merely repainted: adding a
        // further note opens no auxiliary pane, so nothing else resizes this view.
        document->refreshPixmaps(pageNumber);
        return true;
    };
    const auto deleteLink = [document, pageNumber, linkRectangle](QString *linkError) {
        if (!document || !document->deletePdfLink(pageNumber + 1, linkRectangle.left(), linkRectangle.top(), linkRectangle.right(), linkRectangle.bottom(), linkError)) {
            return false;
        }
        return true;
    };
    if (!createLink(&errorText)) {
        applyLiveNamedDestination(destinationName, std::nullopt, &errorText);
        m_document->detachPage(insertAfterPageNumber + 1, editId, &errorText);
        KMessageBox::information(widget(), i18n("Could not create the note link."));
        return;
    }

    // One undo step restores the link, the destination and the blank page.
    m_document->pushUndoCommand(new LiveNotePageCommand(this, insertAfterPageNumber, pageNumber, editId, destinationName, destination, createLink, deleteLink));

    // 4. Open the new note page in an auxiliary frame so it can be written on
    //    immediately, without leaving the reading position.
    openAuxiliaryView(sourceView, destination, destinationName);

    if (sourceView) {
        sourceView->displayMessage(i18n("Added note page '%1'.", destinationName));
    }
    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
}

bool Part::applyLivePageAttachment(bool attach, int insertAfterPage, quint64 editId)
{
    const QPointer<PageView> initiatingView = workspaceActivePageView();
    QString errorText;
    const bool changed = attach ? m_document->attachPage(insertAfterPage, editId, &errorText) : m_document->detachPage(insertAfterPage + 1, editId, &errorText);
    if (!changed) {
        qWarning() << "Could not apply the page insertion/deletion:" << errorText;
        return false;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount > 0) {
        const int targetPage = attach ? insertAfterPage + 1 : qMin(insertAfterPage + 1, pageCount - 1);
        DocumentViewport viewport(qBound(0, targetPage, pageCount - 1));
        viewport.rePos.enabled = true;
        viewport.rePos.normalizedX = 0;
        viewport.rePos.normalizedY = 0;
        viewport.rePos.pos = DocumentViewport::TopLeft;
        if (initiatingView) {
            initiatingView->goToDocumentViewport(viewport, true, true);
        } else {
            m_document->setViewport(viewport, nullptr, true);
        }
    }
    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::applyLivePageAttachments(bool attach, int firstInsertAfterPage, const QList<quint64> &editIds)
{
    if (editIds.isEmpty()) {
        return false;
    }

    const QPointer<PageView> initiatingView = workspaceActivePageView();
    QString errorText;
    const int count = int(editIds.size());
    // Appended pages are consecutive, so attaching them in order and detaching
    // them in reverse order keeps every index valid.
    if (attach) {
        for (int i = 0; i < count; ++i) {
            if (!m_document->attachPage(firstInsertAfterPage + i, editIds.at(i), &errorText)) {
                qWarning() << "Could not restore an appended page:" << errorText;
                return false;
            }
        }
    } else {
        for (int i = count - 1; i >= 0; --i) {
            if (!m_document->detachPage(firstInsertAfterPage + i + 1, editIds.at(i), &errorText)) {
                qWarning() << "Could not remove an appended page:" << errorText;
                return false;
            }
        }
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount > 0) {
        DocumentViewport viewport(qBound(0, firstInsertAfterPage + 1, pageCount - 1));
        viewport.rePos.enabled = true;
        viewport.rePos.normalizedX = 0;
        viewport.rePos.normalizedY = 0;
        viewport.rePos.pos = DocumentViewport::TopLeft;
        if (initiatingView) {
            initiatingView->goToDocumentViewport(viewport, true, true);
        } else {
            m_document->setViewport(viewport, nullptr, true);
        }
    }
    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::applyLiveNotePageAttachment(bool attach, int insertAfterPage, quint64 editId)
{
    // A note page appearing or disappearing must not move the reader, in any
    // pane. The page-level helper follows the affected page, which is right for
    // page editing and wrong here: the note page is appended at the end.
    QList<PageView *> views;
    if (m_documentWorkspace) {
        if (PageView *mainView = m_documentWorkspace->mainView()) {
            views.append(mainView);
        }
        views.append(m_documentWorkspace->auxiliaryViews());
    } else if (m_pageView) {
        views.append(m_pageView);
    }
    QList<QPair<PageView *, DocumentViewport>> positions;
    positions.reserve(views.size());
    for (PageView *view : std::as_const(views)) {
        positions.append({view, view->documentViewport()});
    }

    if (!attach) {
        // A frame that is still showing the page about to be removed would keep
        // queueing pixmap work for it while it is being freed. Move those frames
        // to a page that survives the removal first; the positions captured above
        // are restored below for every frame that keeps a valid page.
        const int lastPageAfterRemoval = static_cast<int>(m_document->pages()) - 2;
        for (PageView *view : std::as_const(views)) {
            if (view->documentViewport().pageNumber > lastPageAfterRemoval) {
                view->goToDocumentViewport(DocumentViewport(qMax(0, lastPageAfterRemoval)), false, false);
            }
        }
    }

    if (!applyLivePageAttachment(attach, insertAfterPage, editId)) {
        return false;
    }

    // Restoring is not navigation, so it does not touch the back/forward history.
    // A frame showing the note page itself has no valid position left; it keeps
    // the position the page-level helper chose.
    const int pageCount = static_cast<int>(m_document->pages());
    for (const auto &[view, viewport] : std::as_const(positions)) {
        if (view && viewport.isValid() && viewport.pageNumber < pageCount) {
            view->goToDocumentViewport(viewport, false, false);
        }
    }
    return true;
}

bool Part::applyLivePageRotation(int pageNumber, int rotationDegrees, bool followPage)
{
    const QPointer<PageView> initiatingView = workspaceActivePageView();
    const DocumentViewport previousViewport = initiatingView ? initiatingView->documentViewport() : m_document->viewport();
    QString errorText;
    if (!m_document->rotatePageWithAnnotations(pageNumber, rotationDegrees, followPage, &errorText)) {
        qWarning() << "Could not rotate the page:" << errorText;
        return false;
    }
    if (previousViewport.isValid()) {
        if (initiatingView) {
            initiatingView->goToDocumentViewport(previousViewport, true, true);
        } else {
            m_document->setViewport(previousViewport, nullptr, true);
        }
    }
    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::applyLivePageBox(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta)
{
    const QPointer<PageView> initiatingView = workspaceActivePageView();
    const DocumentViewport previousViewport = initiatingView ? initiatingView->documentViewport() : m_document->viewport();
    QString errorText;
    if (!m_document->adjustPageBox(pageNumber, x1Delta, y1Delta, x2Delta, y2Delta, &errorText)) {
        qWarning() << "Could not change the page size:" << errorText;
        return false;
    }
    if (previousViewport.isValid()) {
        if (initiatingView) {
            initiatingView->goToDocumentViewport(previousViewport, true, true);
        } else {
            m_document->setViewport(previousViewport, nullptr, true);
        }
    }
    updateViewActions();
    updatePageEditActions();
    refreshTemplateNotes();
    setWindowTitleFromDocument();
    return true;
}

bool Part::applyLiveNamedDestination(const QString &name, const std::optional<DocumentViewport> &destination, QString *errorText)
{
    const bool changed = destination ? m_document->setNamedDestination(name,
                                                                       destination->pageNumber + 1,
                                                                       destination->rePos.enabled ? destination->rePos.normalizedX : 0.0,
                                                                       destination->rePos.enabled ? destination->rePos.normalizedY : 0.0,
                                                                       errorText)
                                     : m_document->deleteNamedDestination(name, errorText);
    if (!changed) {
        return false;
    }

    QList<PageView *> views;
    if (m_documentWorkspace) {
        if (PageView *mainView = m_documentWorkspace->mainView()) {
            views.append(mainView);
        }
        views.append(m_documentWorkspace->auxiliaryViews());
    } else if (m_pageView) {
        views.append(m_pageView);
    }

    for (PageView *view : std::as_const(views)) {
        if (destination) {
            const Okular::NormalizedPoint position(destination->rePos.enabled ? destination->rePos.normalizedX : 0.0, destination->rePos.enabled ? destination->rePos.normalizedY : 0.0);
            view->setNamedDestinationMarker(name, destination->pageNumber, position);
        } else {
            view->removeNamedDestinationMarker(name);
        }
    }
    return true;
}

bool Part::applyLiveNamedDestinationRename(const QString &oldName, const QString &newName, QString *errorText)
{
    if (!m_document->renameNamedDestination(oldName, newName, errorText)) {
        return false;
    }
    const DocumentViewport destination(m_document->metaData(QStringLiteral("NamedViewport"), newName).toString());
    QList<PageView *> views;
    if (m_documentWorkspace) {
        if (PageView *mainView = m_documentWorkspace->mainView()) {
            views.append(mainView);
        }
        views.append(m_documentWorkspace->auxiliaryViews());
    } else if (m_pageView) {
        views.append(m_pageView);
    }
    for (PageView *view : std::as_const(views)) {
        view->removeNamedDestinationMarker(oldName);
        if (destination.isValid()) {
            view->setNamedDestinationMarker(newName,
                                            destination.pageNumber,
                                            NormalizedPoint(destination.rePos.enabled ? destination.rePos.normalizedX : 0.0,
                                                            destination.rePos.enabled ? destination.rePos.normalizedY : 0.0));
        }
    }
    return true;
}

void Part::renameNamedDestination(const QString &oldName)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || oldName.isEmpty()) {
        KMessageBox::information(widget(), i18n("This named destination cannot be edited."));
        return;
    }

    bool accepted = false;
    const QString newName = QInputDialog::getText(widget(), i18n("Rename Named Destination"), i18n("New name:"), QLineEdit::Normal, oldName, &accepted).trimmed();
    if (!accepted || newName.isEmpty() || newName == oldName) {
        return;
    }

    const QVariantList destinations = m_document->metaData(QStringLiteral("NamedViewports")).toList();
    std::optional<DocumentViewport> replacedDestination;
    for (const QVariant &value : destinations) {
        const QVariantMap destination = value.toMap();
        if (destination.value(QStringLiteral("name")).toString() == newName) {
            const DocumentViewport viewport(destination.value(QStringLiteral("viewport")).toString());
            if (viewport.isValid()) {
                replacedDestination = viewport;
            }
            break;
        }
    }
    const bool nameExists = replacedDestination.has_value();
    if (nameExists) {
        const auto answer = KMessageBox::questionTwoActions(widget(),
                                                            i18n("A named destination called '%1' already exists. Replacing it will make references to both names point to this destination. Continue?", newName),
                                                            i18n("Replace Named Destination"),
                                                            KGuiItem(i18n("Replace"), QStringLiteral("edit-redo")),
                                                            KStandardGuiItem::cancel());
        if (answer != KMessageBox::PrimaryAction) {
            return;
        }
    }

    QString errorText;
    if (applyLiveNamedDestinationRename(oldName, newName, &errorText)) {
        m_document->pushUndoCommand(new LiveNamedDestinationRenameCommand(this, oldName, newName, replacedDestination));
        if (PageView *view = workspaceActivePageView()) {
            view->displayMessage(i18n("Renamed named destination '%1' to '%2'.", oldName, newName));
        }
    } else {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not rename the named destination.") : i18n("Could not rename the named destination. %1", errorText));
    }
}

void Part::deleteNamedDestination(const QString &name)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || name.isEmpty()) {
        KMessageBox::information(widget(), i18n("This named destination cannot be edited."));
        return;
    }

    const auto answer =
        KMessageBox::warningTwoActions(widget(),
                                       i18n("Delete the named destination '%1'? Existing links that refer to this name will be kept, but they will no longer resolve unless another destination with this name is added later.", name),
                                       i18n("Delete Named Destination"),
                                       KStandardGuiItem::del(),
                                       KStandardGuiItem::cancel());
    if (answer != KMessageBox::PrimaryAction) {
        return;
    }

    std::optional<Okular::DocumentViewport> previousDestination;
    const QVariantList destinations = m_document->metaData(QStringLiteral("NamedViewports")).toList();
    for (const QVariant &value : destinations) {
        const QVariantMap destination = value.toMap();
        if (destination.value(QStringLiteral("name")).toString() == name) {
            const Okular::DocumentViewport viewport(destination.value(QStringLiteral("viewport")).toString());
            if (viewport.isValid()) {
                previousDestination = viewport;
            }
            break;
        }
    }

    QString errorText;
    if (previousDestination && applyLiveNamedDestination(name, std::nullopt, &errorText)) {
        m_document->pushUndoCommand(new LiveNamedDestinationCommand(this, i18nc("Undo action", "Delete Named Destination"), name, previousDestination, std::nullopt));
        if (PageView *view = workspaceActivePageView()) {
            view->displayMessage(i18n("Deleted named destination '%1'. Existing references were left unchanged.", name));
        }
    } else {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not delete the named destination.") : i18n("Could not delete the named destination. %1", errorText));
    }
}

void Part::moveNamedDestination(const QString &name, int pageNumber, const Okular::NormalizedPoint &displayPosition)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || name.isEmpty() || pageNumber < 0 || pageNumber >= static_cast<int>(m_document->pages())) {
        KMessageBox::information(widget(), i18n("This named destination cannot be moved here."));
        return;
    }

    const Okular::DocumentViewport previousDestination(m_document->metaData(QStringLiteral("NamedViewport"), name).toString());
    if (!previousDestination.isValid()) {
        KMessageBox::information(widget(), i18n("This named destination cannot be moved here."));
        return;
    }

    Okular::NormalizedPoint position = displayPosition;
    const Okular::Page *page = m_document->page(pageNumber);
    if (page) {
        switch (page->rotation()) {
        case Okular::Rotation90:
            position = Okular::NormalizedPoint(displayPosition.y, 1.0 - displayPosition.x);
            break;
        case Okular::Rotation180:
            position = Okular::NormalizedPoint(1.0 - displayPosition.x, 1.0 - displayPosition.y);
            break;
        case Okular::Rotation270:
            position = Okular::NormalizedPoint(1.0 - displayPosition.y, displayPosition.x);
            break;
        case Okular::Rotation0:
            break;
        }
    }

    Okular::DocumentViewport destination(pageNumber);
    destination.rePos.enabled = true;
    destination.rePos.normalizedX = position.x;
    destination.rePos.normalizedY = position.y;
    destination.rePos.pos = Okular::DocumentViewport::TopLeft;

    QString errorText;
    if (applyLiveNamedDestination(name, destination, &errorText)) {
        m_document->pushUndoCommand(new LiveNamedDestinationCommand(this, i18nc("Undo action", "Move Named Destination"), name, previousDestination, destination));
        if (PageView *view = workspaceActivePageView()) {
            view->displayMessage(i18n("Moved named destination '%1'.", name));
        }
    } else {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not move the named destination.") : i18n("Could not move the named destination. %1", errorText));
    }
}

void Part::editPdfLink(int sourcePageNumber, const QRectF &normalizedLinkRectangle, const QString &currentDestinationName, const Okular::DocumentViewport &currentDestination, const QUrl &currentExternalUrl, const QString &currentRemoteFileName, const QString &currentRemoteDestinationName)
{
    configurePdfLink(sourcePageNumber, normalizedLinkRectangle, currentDestinationName, currentDestination, currentExternalUrl, currentRemoteFileName, currentRemoteDestinationName, false);
}

void Part::createPdfLink(int sourcePageNumber, const QRectF &normalizedLinkRectangle)
{
    configurePdfLink(sourcePageNumber, normalizedLinkRectangle, QString(), Okular::DocumentViewport(), QUrl(), QString(), QString(), true);
}

namespace {
// A link's visible label is its annotation appearance, and the backend drops
// that appearance whenever the link's rectangle changes. The destination a link
// points at is what survives such an edit, so a note link is recognised by its
// destination name and asks for its label again from there.
Okular::PdfLinkAppearance noteLinkAppearanceAtRectangle(const Okular::Document *document, int pageNumber, const QRectF &normalizedRectangle)
{
    const Okular::Page *page = document ? document->page(pageNumber) : nullptr;
    if (!page) {
        return {};
    }
    // The rectangle a drag starts from is an object rect's own bounding box, but
    // the page objects may have been regenerated since, so compare with the
    // tolerance the view uses for object rects.
    const auto sameRectangle = [](const QRectF &first, const QRectF &second) {
        return qAbs(first.left() - second.left()) < 0.005 && qAbs(first.top() - second.top()) < 0.005 && qAbs(first.right() - second.right()) < 0.005 && qAbs(first.bottom() - second.bottom()) < 0.005;
    };
    for (const Okular::ObjectRect *rect : page->objectRects()) {
        if (!rect || rect->objectType() != Okular::ObjectRect::Action || !rect->object() || !sameRectangle(rect->region().boundingRect(), normalizedRectangle)) {
            continue;
        }
        const auto *action = static_cast<const Okular::Action *>(rect->object());
        if (action->actionType() != Okular::Action::Goto) {
            continue;
        }
        const QString label = Okular::NumberedCalloutGeometry::NoteLabel::markTextForDestination(static_cast<const Okular::GotoAction *>(action)->destinationName());
        if (!label.isEmpty()) {
            return Okular::PdfLinkAppearance {Okular::PdfLinkAppearance::NoteLabel, label};
        }
    }
    return {};
}
}

void Part::changePdfLinkRectangle(int sourcePageNumber, const QRectF &oldNormalizedRectangle, const QRectF &newNormalizedRectangle)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || sourcePageNumber < 0 || sourcePageNumber >= static_cast<int>(m_document->pages()) || !oldNormalizedRectangle.isValid() || !newNormalizedRectangle.isValid()) {
        KMessageBox::information(widget(), i18n("This link cannot be resized."));
        return;
    }

    QPointer<Document> document = m_document;
    const int pageNumberOneBased = sourcePageNumber + 1;
    // The destination of the moved link does not change, so the label it carries
    // is derived once and reused by the undo and redo steps as well.
    const Okular::PdfLinkAppearance appearance = noteLinkAppearanceAtRectangle(document, sourcePageNumber, oldNormalizedRectangle);
    const auto changeRectangle = [document, pageNumberOneBased, sourcePageNumber, appearance](const QRectF &from, const QRectF &to, QString *errorText) {
        if (!document || !document->editPdfLinkRectangle(pageNumberOneBased, from.left(), from.top(), from.right(), from.bottom(), to.left(), to.top(), to.right(), to.bottom(), errorText, appearance)) {
            return false;
        }
        // The label is drawn as part of the page image, so the view's cached copy
        // of that page has to be replaced rather than repainted, exactly as when
        // the note link is created.
        document->refreshPixmaps(sourcePageNumber);
        return true;
    };
    QString errorText;
    const bool edited = changeRectangle(oldNormalizedRectangle, newNormalizedRectangle, &errorText);
    if (edited) {
        const auto undo = [changeRectangle, oldNormalizedRectangle, newNormalizedRectangle](QString *operationError) { return changeRectangle(newNormalizedRectangle, oldNormalizedRectangle, operationError); };
        const auto redo = [changeRectangle, oldNormalizedRectangle, newNormalizedRectangle](QString *operationError) { return changeRectangle(oldNormalizedRectangle, newNormalizedRectangle, operationError); };
        m_document->pushUndoCommand(new LivePdfLinkCommand(i18nc("Undo action", "Resize Link"), undo, redo));
        if (PageView *view = workspaceActivePageView()) {
            view->displayMessage(i18n("Updated the link area."));
        }
    } else {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not resize the link.") : i18n("Could not resize the link. %1", errorText));
    }
}

void Part::deletePdfLink(int sourcePageNumber,
                         const QRectF &normalizedLinkRectangle,
                         const QString &currentDestinationName,
                         const Okular::DocumentViewport &currentDestination,
                         const QUrl &currentExternalUrl,
                         const QString &currentRemoteFileName)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || sourcePageNumber < 0 || sourcePageNumber >= static_cast<int>(m_document->pages())) {
        KMessageBox::information(widget(), i18n("This link cannot be deleted."));
        return;
    }

    const auto answer = KMessageBox::warningTwoActions(widget(), i18n("Delete this link?"), i18n("Delete Link"), KStandardGuiItem::del(), KStandardGuiItem::cancel());
    if (answer != KMessageBox::PrimaryAction) {
        return;
    }

    PdfLinkTarget target;
    target.external = !currentExternalUrl.isEmpty();
    target.externalUrl = QString::fromLatin1(currentExternalUrl.toEncoded(QUrl::FullyEncoded));
    target.destinationName = currentDestinationName;
    target.destinationPageNumber = currentDestination.isValid() ? currentDestination.pageNumber + 1 : sourcePageNumber + 1;
    target.destinationX = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedX : 0.0;
    target.destinationY = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedY : 0.0;
    target.remoteFileName = currentRemoteFileName;

    QPointer<Document> document = m_document;
    const int pageNumberOneBased = sourcePageNumber + 1;
    const auto remove = [document, pageNumberOneBased, normalizedLinkRectangle](QString *errorText) {
        return document && document->deletePdfLink(pageNumberOneBased,
                                                   normalizedLinkRectangle.left(),
                                                   normalizedLinkRectangle.top(),
                                                   normalizedLinkRectangle.right(),
                                                   normalizedLinkRectangle.bottom(),
                                                   errorText);
    };
    const auto restore = [document, pageNumberOneBased, normalizedLinkRectangle, target](QString *errorText) {
        return applyLivePdfLinkTarget(document, true, pageNumberOneBased, normalizedLinkRectangle, target, errorText);
    };
    QString errorText;
    const bool edited = remove(&errorText);
    if (edited) {
        m_document->pushUndoCommand(new LivePdfLinkCommand(i18nc("Undo action", "Delete Link"), restore, remove));
        if (PageView *view = workspaceActivePageView()) {
            view->displayMessage(i18n("Deleted the link."));
        }
    } else {
        KMessageBox::information(widget(), errorText.isEmpty() ? i18n("Could not delete the link.") : i18n("Could not delete the link. %1", errorText));
    }
}

void Part::configurePdfLink(int sourcePageNumber,
                            const QRectF &normalizedLinkRectangle,
                            const QString &currentDestinationName,
                            const Okular::DocumentViewport &currentDestination,
                            const QUrl &currentExternalUrl,
                            const QString &currentRemoteFileName,
                            const QString &currentRemoteDestinationName,
                            bool creating)
{
    if (m_editingMode != EditingMode::CrossReferences || !m_document->canEditPdfLinks() || sourcePageNumber < 0 || sourcePageNumber >= static_cast<int>(m_document->pages())) {
        KMessageBox::information(widget(), creating ? i18n("A link cannot be created here.") : i18n("This link cannot be edited."));
        return;
    }

    Okular::DocumentViewport effectiveDestination = currentDestination;
    if (!effectiveDestination.isValid()) {
        effectiveDestination = Okular::DocumentViewport(sourcePageNumber);
        effectiveDestination.rePos.enabled = true;
        effectiveDestination.rePos.normalizedX = 0.0;
        effectiveDestination.rePos.normalizedY = 0.0;
        effectiveDestination.rePos.pos = Okular::DocumentViewport::TopLeft;
    }

    struct DestinationChoice {
        QString name;
        Okular::DocumentViewport viewport;
    };
    QList<DestinationChoice> destinations;
    const QVariantList destinationValues = m_document->metaData(QStringLiteral("NamedViewports")).toList();
    for (const QVariant &value : destinationValues) {
        const QVariantMap destination = value.toMap();
        const QString name = destination.value(QStringLiteral("name")).toString();
        const Okular::DocumentViewport viewport(destination.value(QStringLiteral("viewport")).toString());
        if (!name.isEmpty() && viewport.isValid()) {
            destinations.append({name, viewport});
        }
    }

    QDialog dialog(widget());
    dialog.setObjectName(creating ? QStringLiteral("CreateLinkDialog") : QStringLiteral("EditLinkDestinationDialog"));
    dialog.setWindowTitle(creating ? i18n("Create Link") : i18n("Edit Link Destination"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);

    auto *namedRadio = new QRadioButton(i18n("Named destination (preferred)"), &dialog);
    auto *namedControls = new QWidget(&dialog);
    auto *namedLayout = new QVBoxLayout(namedControls);
    namedLayout->setContentsMargins(0, 0, 0, 0);
    auto *destinationSearch = new QLineEdit(namedControls);
    destinationSearch->setObjectName(QStringLiteral("NamedDestinationSearch"));
    destinationSearch->setPlaceholderText(i18n("Search by name or page..."));
    destinationSearch->setClearButtonEnabled(true);
    namedLayout->addWidget(destinationSearch);
    auto *destinationList = new QListWidget(namedControls);
    destinationList->setObjectName(QStringLiteral("NamedDestinationList"));
    destinationList->setSelectionMode(QAbstractItemView::SingleSelection);
    destinationList->setMinimumHeight(180);
    namedLayout->addWidget(destinationList);
    int currentNamedIndex = -1;
    int matchingNamedIndex = -1;
    for (int index = 0; index < destinations.size(); ++index) {
        const DestinationChoice &destination = destinations.at(index);
        auto *item = new QListWidgetItem(i18n("%1 — page %2", destination.name, destination.viewport.pageNumber + 1), destinationList);
        item->setData(Qt::UserRole, destination.name);
        item->setData(Qt::UserRole + 1, index);
        if (destination.name == currentDestinationName) {
            currentNamedIndex = index;
        }
        const double targetX = effectiveDestination.rePos.enabled ? effectiveDestination.rePos.normalizedX : 0.0;
        const double targetY = effectiveDestination.rePos.enabled ? effectiveDestination.rePos.normalizedY : 0.0;
        const double candidateX = destination.viewport.rePos.enabled ? destination.viewport.rePos.normalizedX : 0.0;
        const double candidateY = destination.viewport.rePos.enabled ? destination.viewport.rePos.normalizedY : 0.0;
        if (matchingNamedIndex < 0 && destination.viewport.pageNumber == effectiveDestination.pageNumber && qAbs(candidateX - targetX) <= 0.005 && qAbs(candidateY - targetY) <= 0.005) {
            matchingNamedIndex = index;
        }
    }
    if (currentNamedIndex >= 0) {
        destinationList->setCurrentRow(currentNamedIndex);
    } else if (matchingNamedIndex >= 0) {
        destinationList->setCurrentRow(matchingNamedIndex);
    } else if (destinationList->count() > 0) {
        destinationList->setCurrentRow(0);
    }
    namedRadio->setEnabled(!destinations.isEmpty());
    namedControls->setEnabled(!destinations.isEmpty());
    form->addRow(namedRadio, namedControls);

    auto *directRadio = new QRadioButton(i18n("Direct page position"), &dialog);
    auto *directControls = new QWidget(&dialog);
    auto *directLayout = new QHBoxLayout(directControls);
    directLayout->setContentsMargins(0, 0, 0, 0);
    auto *pageSpin = new QSpinBox(directControls);
    pageSpin->setRange(1, static_cast<int>(m_document->pages()));
    pageSpin->setValue(effectiveDestination.pageNumber + 1);
    auto *horizontalSpin = new QDoubleSpinBox(directControls);
    horizontalSpin->setRange(0.0, 100.0);
    horizontalSpin->setDecimals(1);
    horizontalSpin->setSuffix(i18n("% x"));
    horizontalSpin->setValue((effectiveDestination.rePos.enabled ? effectiveDestination.rePos.normalizedX : 0.0) * 100.0);
    auto *verticalSpin = new QDoubleSpinBox(directControls);
    verticalSpin->setRange(0.0, 100.0);
    verticalSpin->setDecimals(1);
    verticalSpin->setSuffix(i18n("% y"));
    verticalSpin->setValue((effectiveDestination.rePos.enabled ? effectiveDestination.rePos.normalizedY : 0.0) * 100.0);
    directLayout->addWidget(new QLabel(i18n("Page:"), directControls));
    directLayout->addWidget(pageSpin);
    directLayout->addWidget(horizontalSpin);
    directLayout->addWidget(verticalSpin);
    form->addRow(directRadio, directControls);

    auto *externalRadio = new QRadioButton(i18n("External URL"), &dialog);
    auto *externalUrlEdit = new QLineEdit(&dialog);
    externalUrlEdit->setObjectName(QStringLiteral("ExternalLinkUrl"));
    externalUrlEdit->setPlaceholderText(QStringLiteral("https://example.com"));
    externalUrlEdit->setClearButtonEnabled(true);
    externalUrlEdit->setText(currentExternalUrl.toDisplayString());
    form->addRow(externalRadio, externalUrlEdit);

    // A cross-file link is offered for a new link as well as for an existing one: the format
    // stores only a file name, which is exactly what makes such a link fragile, and creating
    // one is sometimes the only way to produce what another tool expects to receive.
    const bool remoteLink = creating || !currentRemoteFileName.isEmpty();
    QRadioButton *remoteRadio = nullptr;
    QLineEdit *remoteFileEdit = nullptr;
    QSpinBox *remotePageSpin = nullptr;
    QLineEdit *remoteNameEdit = nullptr;
    QRadioButton *remotePageRadio = nullptr;
    QRadioButton *remoteNameRadio = nullptr;
    QLabel *remoteMarker = nullptr;
    if (remoteLink) {
        remoteRadio = new QRadioButton(i18n("File in another document"), &dialog);
        remoteRadio->setObjectName(QStringLiteral("RemoteLinkTargetRadio"));
        const QString remoteWarning = i18nc("@info:tooltip why a link into another file is discouraged",
                                            "Not recommended.\n"
                                            "The link stores only the other file's name, so renaming or moving that file breaks it.\n"
                                            "Merging the documents and using internal links is the robust option.");
        remoteRadio->setToolTip(remoteWarning);
        auto *remoteControls = new QWidget(&dialog);
        auto *remoteLayout = new QVBoxLayout(remoteControls);
        remoteLayout->setContentsMargins(0, 0, 0, 0);
        auto *remoteFileRow = new QWidget(remoteControls);
        auto *remoteFileLayout = new QHBoxLayout(remoteFileRow);
        remoteFileLayout->setContentsMargins(0, 0, 0, 0);
        remoteFileEdit = new QLineEdit(remoteFileRow);
        remoteFileEdit->setObjectName(QStringLiteral("RemoteLinkFileName"));
        // The name is what the file stores, not what it resolves to here: that is the
        // only value a re-point has to replace, and showing a resolved path would hide
        // what a receiver of this document will try to open.
        remoteFileEdit->setText(currentRemoteFileName);
        auto *locateButton = new QPushButton(i18n("Locate File…"), remoteFileRow);
        locateButton->setObjectName(QStringLiteral("LocateRemoteLinkFile"));
        remoteFileLayout->addWidget(new QLabel(i18n("File:"), remoteFileRow));
        remoteFileLayout->addWidget(remoteFileEdit, 1);
        remoteFileLayout->addWidget(locateButton);
        remoteLayout->addWidget(remoteFileRow);

        // The other file can be addressed either by a page or by one of its named
        // destinations. A named destination survives pages being inserted or removed in
        // that file, which a page number does not, so it is offered as the sturdier of
        // the two even though it has to be typed without that file being open here.
        auto *remoteDestinationRow = new QWidget(remoteControls);
        auto *remoteDestinationLayout = new QHBoxLayout(remoteDestinationRow);
        remoteDestinationLayout->setContentsMargins(0, 0, 0, 0);
        remotePageRadio = new QRadioButton(i18n("Page:"), remoteDestinationRow);
        remotePageRadio->setObjectName(QStringLiteral("RemoteLinkPageRadio"));
        remotePageSpin = new QSpinBox(remoteDestinationRow);
        remotePageSpin->setObjectName(QStringLiteral("RemoteLinkPage"));
        // The page belongs to the other file, whose length is unknown here, so the
        // range only has to be wide enough to name any page that file could have.
        remotePageSpin->setRange(1, 100000);
        remotePageSpin->setValue(effectiveDestination.isValid() ? effectiveDestination.pageNumber + 1 : 1);
        remoteNameRadio = new QRadioButton(i18n("Named destination:"), remoteDestinationRow);
        remoteNameRadio->setObjectName(QStringLiteral("RemoteLinkNameRadio"));
        remoteNameEdit = new QLineEdit(remoteDestinationRow);
        remoteNameEdit->setObjectName(QStringLiteral("RemoteLinkNamedDestination"));
        remoteNameEdit->setPlaceholderText(i18n("Name used in the other document"));
        remoteNameEdit->setClearButtonEnabled(true);
        remoteNameEdit->setText(currentRemoteDestinationName);
        remoteDestinationLayout->addWidget(remotePageRadio);
        remoteDestinationLayout->addWidget(remotePageSpin);
        remoteDestinationLayout->addSpacing(12);
        remoteDestinationLayout->addWidget(remoteNameRadio);
        remoteDestinationLayout->addWidget(remoteNameEdit, 1);
        remoteLayout->addWidget(remoteDestinationRow);
        // The marker sits next to the choice it warns about, with the warning itself in a
        // tooltip shared with the option: the choice keeps its width and the explanation is
        // only read when it is asked for. The row is laid out to span the form, because the
        // radio button and the marker have to stand together.
        auto *remoteChoiceRow = new QWidget(&dialog);
        auto *remoteChoiceLayout = new QHBoxLayout(remoteChoiceRow);
        remoteChoiceLayout->setContentsMargins(0, 0, 0, 0);
        remoteChoiceLayout->addWidget(remoteRadio);
        remoteMarker = new QLabel(remoteChoiceRow);
        remoteMarker->setObjectName(QStringLiteral("RemoteLinkWarningMarker"));
        remoteMarker->setToolTip(remoteWarning);
        const QIcon remoteWarningIcon = QIcon::fromTheme(QStringLiteral("dialog-warning"));
        if (!remoteWarningIcon.isNull()) {
            // About the height of the option's own text: enough to be noticed as a note and
            // not enough to draw the eye away from the choice.
            remoteMarker->setPixmap(remoteWarningIcon.pixmap(QSize(14, 14)));
        } else {
            // No icon theme is no reason to lose the warning: the glyph is what is left.
            remoteMarker->setText(QStringLiteral("(!)"));
        }
        remoteChoiceLayout->addWidget(remoteMarker);
        remoteChoiceLayout->addStretch(1);
        form->addRow(remoteChoiceRow);
        form->addRow(QString(), remoteControls);
        // A radio button that is disabled while it is the checked one of its group is
        // unchecked by Qt, and the choice would then read as the other one. The option is
        // therefore chosen before the controls are enabled from it, which happens after the
        // kind of target has been settled.
        if (currentRemoteDestinationName.isEmpty()) {
            remotePageRadio->setChecked(true);
        } else {
            remoteNameRadio->setChecked(true);
        }
        // Selected here as well, so that the controls are enabled from a settled choice; the
        // block that picks the kind of target finds this option already checked.
        if (currentExternalUrl.isEmpty() && !creating) {
            remoteRadio->setChecked(true);
        }

        connect(locateButton, &QPushButton::clicked, &dialog, [this, &dialog, remoteFileEdit]() {
            const QString chosen = QFileDialog::getOpenFileName(&dialog, i18n("Locate Linked File"), QFileInfo(url().toLocalFile()).absolutePath(), i18n("PDF Documents (*.pdf);;All Files (*)"));
            if (chosen.isEmpty()) {
                return;
            }
            // A file lying next to this document is stored by name, the way the tools
            // that write these links do, so moving the two together keeps working; a
            // file anywhere else can only be found by its full path.
            const QDir documentDirectory(QFileInfo(url().toLocalFile()).absolutePath());
            const QFileInfo chosenInfo(chosen);
            remoteFileEdit->setText(chosenInfo.absolutePath() == documentDirectory.absolutePath() ? chosenInfo.fileName() : chosenInfo.absoluteFilePath());
        });
    }

    if (!currentExternalUrl.isEmpty()) {
        externalRadio->setChecked(true);
    } else if (remoteLink && !creating) {
        remoteRadio->setChecked(true);
    } else if ((creating && !destinations.isEmpty()) || currentNamedIndex >= 0 || (currentDestinationName.isEmpty() && matchingNamedIndex >= 0)) {
        namedRadio->setChecked(true);
    } else {
        directRadio->setChecked(true);
    }
    if (destinations.isEmpty()) {
        auto *hint = new QLabel(i18n("Create a named destination from the page context menu to use a stable, readable link target."), &dialog);
        hint->setWordWrap(true);
        layout->addWidget(hint);
    }

    const auto updateControls = [=]() {
        namedControls->setEnabled(namedRadio->isChecked() && !destinations.isEmpty());
        directControls->setEnabled(directRadio->isChecked());
        externalUrlEdit->setEnabled(externalRadio->isChecked());
        if (remoteLink) {
            const bool remoteTarget = remoteRadio->isChecked();
            remoteFileEdit->setEnabled(remoteTarget);
            remotePageRadio->setEnabled(remoteTarget);
            remoteNameRadio->setEnabled(remoteTarget);
            remotePageSpin->setEnabled(remoteTarget && remotePageRadio->isChecked());
            remoteNameEdit->setEnabled(remoteTarget && remoteNameRadio->isChecked());
        }
    };
    connect(namedRadio, &QRadioButton::toggled, &dialog, updateControls);
    connect(directRadio, &QRadioButton::toggled, &dialog, updateControls);
    connect(externalRadio, &QRadioButton::toggled, &dialog, updateControls);
    if (remoteLink) {
        connect(remoteRadio, &QRadioButton::toggled, &dialog, updateControls);
        connect(remotePageRadio, &QRadioButton::toggled, &dialog, updateControls);
        connect(remoteNameRadio, &QRadioButton::toggled, &dialog, updateControls);
    }
    connect(destinationList, &QListWidget::itemClicked, &dialog, [namedRadio](QListWidgetItem *) { namedRadio->setChecked(true); });
    connect(destinationList, &QListWidget::itemDoubleClicked, &dialog, [&dialog, namedRadio](QListWidgetItem *) {
        namedRadio->setChecked(true);
        dialog.accept();
    });
    connect(destinationSearch, &QLineEdit::textChanged, &dialog, [destinationList](const QString &text) {
        QListWidgetItem *firstVisible = nullptr;
        for (int row = 0; row < destinationList->count(); ++row) {
            QListWidgetItem *item = destinationList->item(row);
            const bool matches = text.trimmed().isEmpty() || item->text().contains(text.trimmed(), Qt::CaseInsensitive);
            item->setHidden(!matches);
            if (matches && !firstVisible) {
                firstVisible = item;
            }
        }
        if (!destinationList->currentItem() || destinationList->currentItem()->isHidden()) {
            destinationList->setCurrentItem(firstVisible);
        }
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    // The dialog decides by itself when Ok may be pressed, and it is the button the whole
    // dialog is for: Qt makes the default button out of the first button that accepts, and
    // a button box that has no default button disables the ones it holds.
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto externalUrl = [externalUrlEdit]() {
        const QString text = externalUrlEdit->text().trimmed();
        QUrl url(text, QUrl::StrictMode);
        if (url.scheme().isEmpty()) {
            url = QUrl::fromUserInput(text);
        }
        return url;
    };
    const auto updateAcceptButton = [=]() {
        const bool namedChoiceValid = !namedRadio->isChecked() || (destinationList->currentItem() && !destinationList->currentItem()->isHidden());
        const QUrl url = externalUrl();
        const bool externalChoiceValid = !externalRadio->isChecked() || (!url.isEmpty() && url.isValid() && !url.scheme().isEmpty());
        // The other file can only be addressed by a page number or by a name, and the
        // backend rejects a link that names neither.
        const bool remoteChoiceValid = !remoteLink || !remoteRadio->isChecked()
            || (!remoteFileEdit->text().trimmed().isEmpty() && (remotePageRadio->isChecked() || !remoteNameEdit->text().trimmed().isEmpty()));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(namedChoiceValid && externalChoiceValid && remoteChoiceValid);
    };
    connect(namedRadio, &QRadioButton::toggled, &dialog, updateAcceptButton);
    connect(externalRadio, &QRadioButton::toggled, &dialog, updateAcceptButton);
    if (remoteLink) {
        connect(remoteRadio, &QRadioButton::toggled, &dialog, updateAcceptButton);
        connect(remotePageRadio, &QRadioButton::toggled, &dialog, updateAcceptButton);
        connect(remoteNameRadio, &QRadioButton::toggled, &dialog, updateAcceptButton);
        connect(remoteFileEdit, &QLineEdit::textChanged, &dialog, [updateAcceptButton](const QString &) { updateAcceptButton(); });
        connect(remoteNameEdit, &QLineEdit::textChanged, &dialog, [updateAcceptButton](const QString &) { updateAcceptButton(); });
    }
    connect(destinationList, &QListWidget::currentItemChanged, &dialog, [updateAcceptButton](QListWidgetItem *, QListWidgetItem *) { updateAcceptButton(); });
    connect(destinationSearch, &QLineEdit::textChanged, &dialog, [updateAcceptButton](const QString &) { updateAcceptButton(); });
    connect(externalUrlEdit, &QLineEdit::textChanged, &dialog, [updateAcceptButton](const QString &) { updateAcceptButton(); });
    updateControls();
    updateAcceptButton();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    QString destinationName;
    int destinationPageNumber = pageSpin->value();
    double destinationX = horizontalSpin->value() / 100.0;
    double destinationY = verticalSpin->value() / 100.0;
    const bool externalTarget = externalRadio->isChecked();
    const QString externalUrlText = externalTarget ? QString::fromLatin1(externalUrl().toEncoded(QUrl::FullyEncoded)) : QString();
    const bool remoteTarget = remoteLink && remoteRadio->isChecked();
    const QString remoteFileNameText = remoteTarget ? remoteFileEdit->text().trimmed() : QString();
    // Only a name that was asked for is written as one: the page stays the target of a
    // link that names no destination, and leaving it in place keeps the two apart.
    const QString remoteDestinationNameText = remoteTarget && remoteNameRadio->isChecked() ? remoteNameEdit->text().trimmed() : QString();
    if (namedRadio->isChecked() && destinationList->currentItem()) {
        destinationName = destinationList->currentItem()->data(Qt::UserRole).toString();
        const int destinationIndex = destinationList->currentItem()->data(Qt::UserRole + 1).toInt();
        const DestinationChoice &choice = destinations.at(destinationIndex);
        destinationPageNumber = choice.viewport.pageNumber + 1;
        destinationX = choice.viewport.rePos.enabled ? choice.viewport.rePos.normalizedX : 0.0;
        destinationY = choice.viewport.rePos.enabled ? choice.viewport.rePos.normalizedY : 0.0;
    } else if (remoteTarget) {
        // A position on a page in another file is not something this dialog can show,
        // so the stored one is kept and only the file and the destination are replaced.
        destinationPageNumber = remotePageSpin->value();
        destinationX = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedX : 0.0;
        destinationY = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedY : 0.0;
    }

    PdfLinkTarget newTarget;
    newTarget.external = externalTarget;
    newTarget.externalUrl = externalUrlText;
    newTarget.destinationName = destinationName;
    newTarget.destinationPageNumber = destinationPageNumber;
    newTarget.destinationX = destinationX;
    newTarget.destinationY = destinationY;
    newTarget.remoteFileName = remoteFileNameText;
    newTarget.remoteDestinationName = remoteDestinationNameText;

    PdfLinkTarget oldTarget;
    oldTarget.external = !currentExternalUrl.isEmpty();
    oldTarget.externalUrl = QString::fromLatin1(currentExternalUrl.toEncoded(QUrl::FullyEncoded));
    oldTarget.destinationName = currentDestinationName;
    oldTarget.destinationPageNumber = currentDestination.isValid() ? currentDestination.pageNumber + 1 : sourcePageNumber + 1;
    oldTarget.destinationX = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedX : 0.0;
    oldTarget.destinationY = currentDestination.rePos.enabled ? currentDestination.rePos.normalizedY : 0.0;
    oldTarget.remoteFileName = currentRemoteFileName;
    oldTarget.remoteDestinationName = currentRemoteDestinationName;

    QPointer<Document> document = m_document;
    const int pageNumberOneBased = sourcePageNumber + 1;
    const auto applyNewTarget = [document, creating, pageNumberOneBased, normalizedLinkRectangle, newTarget](QString *errorText) {
        return applyLivePdfLinkTarget(document, creating, pageNumberOneBased, normalizedLinkRectangle, newTarget, errorText);
    };
    const auto undoEdit = [document, pageNumberOneBased, normalizedLinkRectangle, oldTarget](QString *errorText) {
        return applyLivePdfLinkTarget(document, false, pageNumberOneBased, normalizedLinkRectangle, oldTarget, errorText);
    };
    const auto removeCreatedLink = [document, pageNumberOneBased, normalizedLinkRectangle](QString *errorText) {
        return document && document->deletePdfLink(pageNumberOneBased,
                                                   normalizedLinkRectangle.left(),
                                                   normalizedLinkRectangle.top(),
                                                   normalizedLinkRectangle.right(),
                                                   normalizedLinkRectangle.bottom(),
                                                   errorText);
    };

    QString errorText;
    const bool edited = applyNewTarget(&errorText);
    if (edited) {
        LivePdfLinkCommand::Operation undoOperation = creating ? LivePdfLinkCommand::Operation(removeCreatedLink) : LivePdfLinkCommand::Operation(undoEdit);
        m_document->pushUndoCommand(new LivePdfLinkCommand(creating ? i18nc("Undo action", "Create Link") : i18nc("Undo action", "Edit Link Destination"), std::move(undoOperation), applyNewTarget));
        if (PageView *view = workspaceActivePageView()) {
            if (remoteTarget) {
                // A link that names a destination in the other file is worth saying out
                // loud, because nothing here can check that the name exists there.
                view->displayMessage(remoteDestinationNameText.isEmpty() ? i18n("Updated the link to '%1'.", newTarget.remoteFileName)
                                                                        : i18n("Linked to '%1' in '%2'.", remoteDestinationNameText, newTarget.remoteFileName));
            } else if (externalTarget) {
                view->displayMessage(creating ? i18n("Created the external link.") : i18n("Updated the external link."));
            } else if (creating) {
                view->displayMessage(destinationName.isEmpty() ? i18n("Created the internal link.")
                                                               : i18n("Created a link to named destination '%1'.", destinationName));
            } else {
                view->displayMessage(destinationName.isEmpty() ? i18n("Updated the internal link.") : i18n("Linked to named destination '%1'.", destinationName));
            }
        }
    } else {
        const QString failureText = creating ? i18n("Could not create the link.") : i18n("Could not edit the link destination.");
        KMessageBox::information(widget(), errorText.isEmpty() ? failureText : i18n("%1 %2", failureText, errorText));
    }
}

QString Part::pageTemplateFileName() const
{
    KSharedConfigPtr config = KSharedConfig::openConfig();
    const KConfigGroup group(config, PageTemplateGroupKey());
    return group.readEntry(PageTemplateFileKey(), QString());
}

void Part::setPageTemplateFileName(const QString &fileName)
{
    KSharedConfigPtr config = KSharedConfig::openConfig();
    KConfigGroup group(config, PageTemplateGroupKey());
    group.writeEntry(PageTemplateFileKey(), fileName);
    group.sync();
}

void Part::insertBlankPage(int insertAfterPageNumber, const QSizeF &pageSize)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canInsertBlankPage()) {
        KMessageBox::information(widget(), i18n("Blank pages can only be inserted into local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (insertAfterPageNumber < -1 || insertAfterPageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    quint64 editId = 0;
    QString errorText;
    if (!m_document->insertBlankPage(insertAfterPageNumber, pageSize.width(), pageSize.height(), &editId, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not insert a blank page."));
        } else {
            KMessageBox::information(widget(), i18n("Could not insert a blank page. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageAttachmentCommand(this, i18nc("Undo action", "Insert Blank Page"), insertAfterPageNumber, editId, true));
    refreshTemplateNotes();

    if (m_pageView) {
        m_pageView->displayMessage(insertAfterPageNumber < 0 ? i18n("Inserted a blank page before the first page.")
                                                             : i18n("Inserted a blank page after page %1.", insertAfterPageNumber + 1));
    }
}

void Part::insertPdfPage(int insertAfterPageNumber, const QString &insertedFileName, int pageToInsert)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canInsertPageFromPdf()) {
        KMessageBox::information(widget(), i18n("Pages can only be inserted into local PDF files."));
        return;
    }

    const std::optional<bool> resolveDestinationConflicts = askWhetherToResolveDestinationConflicts(widget());
    if (!resolveDestinationConflicts) {
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (insertAfterPageNumber < -1 || insertAfterPageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const QFileInfo insertedInfo(insertedFileName);
    if (!insertedInfo.exists()) {
        KMessageBox::information(widget(), i18n("The PDF file to import from could not be found."));
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    quint64 editId = 0;
    QString errorText;
    if (!m_document->insertPdfPage(insertAfterPageNumber, insertedFileName, pageToInsert, *resolveDestinationConflicts, &editId, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not insert the PDF page."));
        } else {
            KMessageBox::information(widget(), i18n("Could not insert the PDF page. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageAttachmentCommand(this, i18nc("Undo action", "Insert PDF Page"), insertAfterPageNumber, editId, true));
    refreshTemplateNotes();

    if (m_pageView) {
        m_pageView->displayMessage(insertAfterPageNumber < 0 ? i18n("Inserted a PDF page before the first page.")
                                                             : i18n("Inserted a PDF page after page %1.", insertAfterPageNumber + 1));
    }
}

int Part::appendPdfFile(const QString &fileName, bool resolveDestinationConflicts, QString *errorText)
{
    if (!m_document->isOpened() || !canUsePageLevelEditing() || !m_document->canAppendPdfFile()) {
        return 0;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    const int firstInsertAfterPage = static_cast<int>(m_document->pages()) - 1;
    QList<quint64> editIds;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool appended = m_document->appendPdfFile(fileName, resolveDestinationConflicts, &editIds, errorText);
    QApplication::restoreOverrideCursor();
    if (!appended || editIds.isEmpty()) {
        return 0;
    }

    // Template-note text follows the page count, so refresh it before pushing
    // the append command: the append then stays the top entry on the undo stack
    // and one undo step still removes the appended pages.
    refreshTemplateNotes();
    m_document->pushUndoCommand(new LivePageAppendCommand(this, i18nc("Undo action", "Append PDF File"), firstInsertAfterPage, editIds));
    updateViewActions();
    updatePageEditActions();
    setWindowTitleFromDocument();

    // Open the first appended page, so the result of the append is visible.
    if (PageView *view = workspaceActivePageView()) {
        DocumentViewport viewport(qBound(0, firstInsertAfterPage + 1, static_cast<int>(m_document->pages()) - 1));
        viewport.rePos.enabled = true;
        viewport.rePos.normalizedX = 0;
        viewport.rePos.normalizedY = 0;
        viewport.rePos.pos = DocumentViewport::TopLeft;
        view->goToDocumentViewport(viewport, true, true);
    }
    return int(editIds.size());
}

void Part::slotDeleteCurrentPage()
{
    deletePage(workspaceActivePageNumber());
}

void Part::deletePage(int pageNumber)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canDeletePage()) {
        KMessageBox::information(widget(), i18n("Pages can only be deleted from local PDF files."));
        return;
    }

    if (m_document->pages() <= 1) {
        KMessageBox::information(widget(), i18n("The only page in the document cannot be deleted."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    quint64 editId = 0;
    QString errorText;
    if (!m_document->detachPage(pageNumber, &editId, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not delete the current page."));
        } else {
            KMessageBox::information(widget(), i18n("Could not delete the current page. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageAttachmentCommand(this, i18nc("Undo action", "Delete Page"), pageNumber - 1, editId, false));
    refreshTemplateNotes();

    if (m_pageView) {
        m_pageView->displayMessage(i18n("Deleted page %1.", pageNumber + 1));
    }
}

void Part::setPageRotation(int pageNumber, int rotationDegrees)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canRotatePage()) {
        KMessageBox::information(widget(), i18n("Pages can only be rotated individually in local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const int normalizedRotation = ((rotationDegrees % 360) + 360) % 360;
    if (normalizedRotation % 90 != 0) {
        KMessageBox::information(widget(), i18n("A page can only be rotated in 90-degree increments."));
        return;
    }

    const Okular::Page *page = m_document->page(pageNumber);
    const int currentRotation = static_cast<int>(page->orientation()) * 90;
    if (currentRotation == normalizedRotation) {
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    QString errorText;
    if (!m_document->rotatePageWithAnnotations(pageNumber, normalizedRotation, true, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not rotate the page."));
        } else {
            KMessageBox::information(widget(), i18n("Could not rotate the page. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageRotationCommand(this, pageNumber, currentRotation, normalizedRotation, true));
    refreshTemplateNotes();

    if (m_pageView) {
        m_pageView->displayMessage(i18n("Rotated page %1.", pageNumber + 1));
    }
}

void Part::changePageSize(int pageNumber, const QSizeF &sizeInPoints)
{
    if (!sizeInPoints.isValid() || sizeInPoints.width() <= 0.0 || sizeInPoints.height() <= 0.0) {
        KMessageBox::information(widget(), i18n("The page size is not valid."));
        return;
    }
    const QSizeF currentSize = m_document->pageSizeInPoints(pageNumber);
    if (!currentSize.isValid()) {
        KMessageBox::information(widget(), i18n("The size of the page could not be determined."));
        return;
    }
    // Taking a size keeps the lower-left corner, so only the right and the top
    // edge move; a border drag can move any edge.
    changePageBox(pageNumber, 0.0, 0.0, sizeInPoints.width() - currentSize.width(), sizeInPoints.height() - currentSize.height());
}

void Part::changePageBox(int pageNumber, double x1Delta, double y1Delta, double x2Delta, double y2Delta)
{
    if (x1Delta == 0.0 && y1Delta == 0.0 && x2Delta == 0.0 && y2Delta == 0.0) {
        return;
    }
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canChangePageSize()) {
        KMessageBox::information(widget(), i18n("A page size can only be changed in local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    QString errorText;
    if (!m_document->adjustPageBox(pageNumber, x1Delta, y1Delta, x2Delta, y2Delta, &errorText)) {
        if (errorText.isEmpty()) {
            KMessageBox::information(widget(), i18n("Could not change the page size."));
        } else {
            KMessageBox::information(widget(), i18n("Could not change the page size. %1", errorText));
        }
        return;
    }

    m_document->pushUndoCommand(new LivePageBoxCommand(this, pageNumber, x1Delta, y1Delta, x2Delta, y2Delta));
    refreshTemplateNotes();
    updateViewActions();
    updatePageEditActions();

    if (PageView *view = workspaceActivePageView()) {
        view->displayMessage(i18n("Changed the size of page %1.", pageNumber + 1));
    }
}

void Part::changePageSizeWithDialog(int pageNumber)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canChangePageSize()) {
        KMessageBox::information(widget(), i18n("A page size can only be changed in local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageNumber < 0 || pageNumber >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }

    const QSizeF currentSize = m_document->pageSizeInPoints(pageNumber);
    if (!currentSize.isValid()) {
        KMessageBox::information(widget(), i18n("The size of the page could not be determined."));
        return;
    }
    const Okular::Page *page = m_document->page(pageNumber);

    QDialog dialog(widget());
    dialog.setWindowTitle(i18n("Page Size"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);

    // Points in the page's unrotated axes, like the blank-page size in the page
    // insertion dialog, so these numbers do not change with the page's rotation.
    auto *widthSpin = new QDoubleSpinBox(&dialog);
    widthSpin->setRange(1.0, 20000.0);
    widthSpin->setDecimals(2);
    widthSpin->setSuffix(i18n(" pt"));
    widthSpin->setValue(currentSize.width());
    auto *heightSpin = new QDoubleSpinBox(&dialog);
    heightSpin->setRange(1.0, 20000.0);
    heightSpin->setDecimals(2);
    heightSpin->setSuffix(i18n(" pt"));
    heightSpin->setValue(currentSize.height());
    auto *sizeRow = new QHBoxLayout;
    sizeRow->addWidget(widthSpin);
    sizeRow->addWidget(heightSpin);
    form->addRow(i18n("Page size:"), sizeRow);

    auto *hint = new QLabel(&dialog);
    hint->setWordWrap(true);
    hint->setText(page && page->rotation() != Okular::Rotation0
                      ? i18n("This is the page's unrotated width and height. The page keeps its lower-left corner, so existing content stays where it is and the new room appears to the right and above it; a smaller size only hides what falls outside the page, and enlarging it again brings that back.")
                      : i18n("The page keeps its lower-left corner, so existing content stays where it is and the new room appears to the right and above it; a smaller size only hides what falls outside the page, and enlarging it again brings that back."));
    layout->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    changePageSize(pageNumber, QSizeF(widthSpin->value(), heightSpin->value()));
}

void Part::movePageFromThumbnail(int sourcePage, int targetPage, bool insertAfterTarget)
{
    if (m_editingMode != EditingMode::Pages) {
        return;
    }

    int destinationPage = targetPage + (insertAfterTarget ? 1 : 0);
    if (destinationPage > sourcePage) {
        --destinationPage;
    }

    movePageTo(sourcePage, destinationPage);
}

void Part::movePageTo(int sourcePage, int destinationPage)
{
    if (!m_document->isOpened() || !url().isLocalFile() || isDocumentArchive || !m_document->canMovePage()) {
        KMessageBox::information(widget(), i18n("Pages can only be reordered in local PDF files."));
        return;
    }

    const int pageCount = static_cast<int>(m_document->pages());
    if (pageCount <= 1) {
        return;
    }
    if (sourcePage < 0 || sourcePage >= pageCount || destinationPage < 0 || destinationPage >= pageCount) {
        KMessageBox::information(widget(), i18n("The target page could not be found."));
        return;
    }
    if (sourcePage == destinationPage) {
        return;
    }

    const bool hasTemplateNotes = documentHasTemplateNotes();
    if (hasTemplateNotes) {
        refreshTemplateNotes();
    }

    auto command = std::make_unique<LivePageMoveCommand>(this, sourcePage, destinationPage);
    m_document->pushUndoCommand(command.release());

    if (m_pageView) {
        m_pageView->displayMessage(i18n("Moved page %1 to position %2.", sourcePage + 1, destinationPage + 1));
    }
}

// If the user wants to save in the original file's format, some features might
// not be available. Find out what cannot be saved in this format
void Part::checkNativeSaveDataLoss(bool *out_wontSaveForms, bool *out_wontSaveAnnotations) const
{
    bool wontSaveForms = false;
    bool wontSaveAnnotations = false;

    if (!m_document->canSaveChanges(Document::SaveFormsCapability)) {
        /* Set wontSaveForms only if there are forms */
        const int pagecount = m_document->pages();

        for (int pageno = 0; pageno < pagecount; ++pageno) {
            const Okular::Page *page = m_document->page(pageno);
            if (!page->formFields().empty()) {
                wontSaveForms = true;
                break;
            }
        }
    }

    if (!m_document->canSaveChanges(Document::SaveAnnotationsCapability)) {
        /* Set wontSaveAnnotations only if there are local annotations */
        const int pagecount = m_document->pages();

        for (int pageno = 0; pageno < pagecount; ++pageno) {
            const QList<Okular::Annotation *> annotations = m_document->page(pageno)->annotations();
            for (const Okular::Annotation *ann : annotations) {
                if (!(ann->flags() & Okular::Annotation::External)) {
                    wontSaveAnnotations = true;
                    break;
                }
            }
            if (wontSaveAnnotations) {
                break;
            }
        }
    }

    *out_wontSaveForms = wontSaveForms;
    *out_wontSaveAnnotations = wontSaveAnnotations;
}

void Part::slotPreferences()
{
    (void)realSlotPreferences();
}

KConfigDialog *Part::realSlotPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);
    connect(dialog, &KConfigDialog::settingsChanged, this, &Part::updateOcrServiceAction);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->show();
    return dialog;
}

void Part::slotToggleChangeColors()
{
    slotSetChangeColors(!Okular::SettingsCore::changeColors());
}

void Part::slotSetChangeColors(bool active)
{
    Okular::SettingsCore::setChangeColors(active);
    Okular::Settings::self()->save();
}

void Part::slotAccessibilityPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);
    connect(dialog, &KConfigDialog::settingsChanged, this, &Part::updateOcrServiceAction);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->switchToAccessibilityPage();
    dialog->show();
}

void Part::slotAnnotationPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);
    connect(dialog, &KConfigDialog::settingsChanged, this, &Part::updateOcrServiceAction);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->switchToAnnotationsPage();
    dialog->show();
}

void Part::slotNewConfig()
{
    // Apply settings here. A good policy is to check whether the setting has
    // changed before applying changes.

    // Watch File
    setWatchFileModeEnabled(Okular::Settings::watchFile());

    // Every PageView keeps layout, zoom and interaction state of its own.
    // Reparse all of them so open auxiliary tabs respond to preference changes
    // just like the main view.
    if (m_documentWorkspace) {
        m_documentWorkspace->mainView()->reparseConfig();
        for (PageView *view : m_documentWorkspace->auxiliaryViews()) {
            view->reparseConfig();
        }
    } else {
        m_pageView->reparseConfig();
    }

    // update document settings
    m_document->reparseConfig();

    // update TOC settings
    if (m_tocEnabled) {
        m_toc->reparseConfig();
    }

    // update ThumbnailList contents
    if (Okular::Settings::showLeftPanel() && !m_thumbnailList->isHidden()) {
        m_thumbnailList->updateWidgets();
    }

    // update Reviews settings
    m_reviewsWidget->reparseConfig();

    setWindowTitleFromDocument();

    if (m_presentationDrawingActions) {
        m_presentationDrawingActions->reparseConfig();
        if (factory()) {
            factory()->refreshActionProperties();
        }
    }

    // Trigger the shell to sync recent files in File->Open Recent and the RecentItemsModel
    if (m_maxRecentItems != Okular::Settings::maxRecentItems()) {
        m_maxRecentItems = Okular::Settings::maxRecentItems();
        Q_EMIT maxRecentItemsChanged(m_maxRecentItems);
    }

    const QString stemtexProfileName = Okular::Settings::latexStemtexProfileName();
    const QString stemtexTexmfRoot = Okular::Settings::latexStemtexTexmfRoot();
    if (m_latexStemtexProfileName != stemtexProfileName || m_latexStemtexTexmfRoot != stemtexTexmfRoot) {
        m_latexStemtexProfileName = stemtexProfileName;
        m_latexStemtexTexmfRoot = stemtexTexmfRoot;
        GuiUtils::LatexRenderer::restart();
    }
}

void Part::slotPrintPreview()
{
#ifdef Q_OS_WIN
    // The Windows print workspace already includes a live preview. Keep both
    // standard actions pointed at the same settings-aware experience.
    slotPrint();
    return;
#else
    if (m_document->pages() == 0) {
        return;
    }

    QPrinter printer;
    QString tempFilePattern;

    if (m_document->printingSupport() == Okular::Document::PostscriptPrinting) {
        tempFilePattern = (QDir::tempPath() + QLatin1String("/mengshee_XXXXXX.ps"));
    } else if (m_document->printingSupport() == Okular::Document::NativePrinting) {
        tempFilePattern = (QDir::tempPath() + QLatin1String("/mengshee_XXXXXX.pdf"));
    } else {
        return;
    }

    // Generate a temp filename for Print to File, then release the file so generator can write to it
    QTemporaryFile tf(tempFilePattern);
    tf.setAutoRemove(true);
    if (!tf.open()) {
        return;
    }
    printer.setOutputFileName(tf.fileName());
    tf.close();
    setupPrint(printer);
    doPrint(printer);
    if (QFile::exists(printer.outputFileName())) {
        Okular::FilePrinterPreview previewdlg(printer.outputFileName(), widget());
        previewdlg.exec();
    }
#endif
}

void Part::slotShowTOCMenu(const Okular::DocumentViewport &vp, const QPoint point, const QString &title)
{
    showMenu(m_document->page(vp.pageNumber), point, title, vp, true, workspaceActivePageView());
}

void Part::slotShowMenu(const Okular::Page *page, const QPoint point)
{
    showMenu(page, point, QString(), DocumentViewport(), false, qobject_cast<PageView *>(sender()));
}

void Part::showMenu(const Okular::Page *page, const QPoint point, const QString &bookmarkTitle, const Okular::DocumentViewport &vp, bool showTOCActions, PageView *sourceView)
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    PageView *contextView = sourceView ? sourceView : workspaceActivePageView();
    const DocumentViewport contextViewport = contextView ? contextView->documentViewport() : m_document->viewport();
    bool reallyShow = false;
    const bool isCurrentPage = page && page->number() == contextViewport.pageNumber;

    if (!m_showMenuBarAction) {
        m_showMenuBarAction = findActionInKPartHierarchy<KToggleAction>(KStandardAction::name(KStandardAction::ShowMenubar));
    }
    if (!m_showFullScreenAction) {
        m_showFullScreenAction = findActionInKPartHierarchy<KToggleFullScreenAction>(KStandardAction::name(KStandardAction::FullScreen));
    }

    QMenu popup;
    if (showTOCActions) {
        if (m_editingMode == EditingMode::CrossReferences && canUsePageLevelEditing()) {
            popup.addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Current Page to Contents"), m_toc.data(), &TOC::addCurrentPageEntry);
            popup.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename Contents Entry"), m_toc.data(), &TOC::renameCurrentEntry);
            popup.addAction(QIcon::fromTheme(QStringLiteral("edit-link"), QIcon::fromTheme(QStringLiteral("document-edit"))), i18n("Edit Contents Destination..."), m_toc.data(), &TOC::editCurrentEntryDestination);
            popup.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete Contents Entry"), m_toc.data(), &TOC::deleteCurrentEntry);
            popup.addSeparator();
        }
        popup.addAction(i18n("Expand Whole Section"), m_toc.data(), &TOC::expandRecursively);
        popup.addAction(i18n("Collapse Whole Section"), m_toc.data(), &TOC::collapseRecursively);
        popup.addAction(i18n("Expand All"), m_toc.data(), &TOC::expandAll);
        popup.addAction(i18n("Collapse All"), m_toc.data(), &TOC::collapseAll);
        reallyShow = true;
    }

    const QAction *addBookmark = nullptr;
    const QAction *removeBookmark = nullptr;
    const QAction *fitPageWidth = nullptr;
    const QAction *addNamedDestinationAction = nullptr;
    const QAction *createLinkAction = nullptr;
    const QAction *addReadingViewAction = nullptr;
    QHash<const QAction *, QString> editReadingViewActions;
    QHash<const QAction *, QString> deleteReadingViewActions;
    const QAction *insertPageAction = nullptr;
    const QAction *insertPageFromTemplateAction = nullptr;
    const QAction *insertBlankPageAfterPageAction = nullptr;
    const QAction *duplicatePageAction = nullptr;
    const QAction *deletePageAction = nullptr;
    const QAction *rotatePageLeftAction = nullptr;
    const QAction *rotatePageRightAction = nullptr;
    const QAction *resetPageRotationAction = nullptr;
    const QAction *changePageSizeAction = nullptr;
    const QAction *pasteAnnotation = nullptr;
    int pageEditTargetPage = -1;
    bool hasPastePoint = false;
    Okular::NormalizedPoint pastePoint;
    bool hasNamedDestinationPoint = false;
    Okular::NormalizedPoint namedDestinationPoint;
    QHash<const QAction *, QString> renameNamedDestinationActions;
    QHash<const QAction *, QString> deleteNamedDestinationActions;
    QHash<const QAction *, QString> addNamedDestinationToContentsActions;
    const QStringList clickedNamedDestinations = contextView ? contextView->namedDestinationsAtGlobalPos(point) : QStringList();
    if (page) {
        pageEditTargetPage = page->number();
        const bool canEditPages = canUsePageLevelEditing();
        if (canEditPages && m_document->canEditReadingViews() && contextView && contextView->readingViewEditingEnabled()) {
            int hitPage = -1;
            const QStringList ids = contextView->readingViewsAtGlobalPos(point, &hitPage);
            if (hitPage == page->number() && !ids.isEmpty()) {
                const auto views = m_document->readingViews(hitPage);
                for (const auto &view : views) {
                    if (!ids.contains(view.id)) {
                        continue;
                    }
                    const QString label = ids.size() > 1 ? i18n("View %1 (%2)", view.number, view.id.left(8)) : i18n("View %1", view.number);
                    QMenu *menu = popup.addMenu(QIcon::fromTheme(QStringLiteral("select-rectangular")), label);
                    editReadingViewActions.insert(menu->addAction(i18n("Edit View Number...")), view.id);
                    deleteReadingViewActions.insert(menu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete View")), view.id);
                }
                popup.addSeparator();
            }
            addReadingViewAction = popup.addAction(QIcon::fromTheme(QStringLiteral("select-rectangular")), i18n("Draw View"));
            reallyShow = true;
        }
        if (m_editingMode == EditingMode::CrossReferences && canEditPages && m_document->canEditPdfLinks() && !clickedNamedDestinations.isEmpty()) {
            if (clickedNamedDestinations.size() == 1) {
                const QString &name = clickedNamedDestinations.constFirst();
                popup.addAction(new OKMenuTitle(&popup, i18n("Named Destination: %1", name)));
                addNamedDestinationToContentsActions.insert(popup.addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add to Contents")), name);
                renameNamedDestinationActions.insert(popup.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename...")), name);
                deleteNamedDestinationActions.insert(popup.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete")), name);
            } else {
                popup.addAction(new OKMenuTitle(&popup, i18n("Named Destinations")));
                for (const QString &name : clickedNamedDestinations) {
                    QMenu *destinationMenu = popup.addMenu(QIcon::fromTheme(QStringLiteral("insert-link")), name);
                    addNamedDestinationToContentsActions.insert(destinationMenu->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add to Contents")), name);
                    renameNamedDestinationActions.insert(destinationMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename...")), name);
                    deleteNamedDestinationActions.insert(destinationMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete")), name);
                }
            }
            popup.addSeparator();
            reallyShow = true;
        }
        popup.addAction(new OKMenuTitle(&popup, i18n("Page %1", page->number() + 1)));
        if (m_thumbnailList->isVisible() && !Okular::Settings::syncThumbnailsViewport()) {
            const QIcon &syncIcon = QIcon::fromTheme(QStringLiteral("emblem-synchronizing"), QIcon::fromTheme(QStringLiteral("view-refresh")));
            popup.addAction(syncIcon, i18n("Sync Thumbnail with Page"), m_thumbnailList.data(), &ThumbnailList::syncThumbnail);
        }
        if ((!isCurrentPage && m_document->bookmarkManager()->isBookmarked(page->number())) || (isCurrentPage && m_document->bookmarkManager()->isBookmarked(contextViewport))) {
            removeBookmark = popup.addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))), i18n("Remove Bookmark"));
        } else {
            addBookmark = popup.addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), i18n("Add Bookmark"));
        }
        if (contextView && contextView->canFitPageWidth()) {
            fitPageWidth = popup.addAction(QIcon::fromTheme(QStringLiteral("zoom-fit-best")), i18n("Fit Width"));
        }
        if (m_editingMode == EditingMode::CrossReferences && canEditPages && m_document->canEditPdfLinks() && contextView && contextView->namedDestinationsVisible()) {
            int targetPageNumber = -1;
            hasNamedDestinationPoint = contextView && contextView->mapGlobalPosToPagePoint(point, &targetPageNumber, &namedDestinationPoint) && targetPageNumber == page->number();
            if (hasNamedDestinationPoint && clickedNamedDestinations.isEmpty()) {
                addNamedDestinationAction = popup.addAction(QIcon::fromTheme(QStringLiteral("bookmark-new"), QIcon::fromTheme(QStringLiteral("list-add"))), i18n("Add Named Destination Here..."));
            }
            createLinkAction = popup.addAction(QIcon::fromTheme(QStringLiteral("insert-link")), i18n("Create Link..."));
        }
        bool addedPageEditAction = false;
        if (m_editingMode == EditingMode::Pages && canEditPages && (m_document->canInsertBlankPage() || m_document->canInsertPageFromPdf())) {
            insertPageAction = popup.addAction(QIcon::fromTheme(QStringLiteral("document-new")), i18n("Insert Page After This Page..."));
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canInsertPageFromPdf() && QFileInfo(pageTemplateFileName()).exists()) {
            insertPageFromTemplateAction = popup.addAction(QIcon::fromTheme(QStringLiteral("document-import")), i18n("Insert Page From Template After This Page..."));
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canInsertBlankPage()) {
            insertBlankPageAfterPageAction = popup.addAction(QIcon::fromTheme(QStringLiteral("document-new")), i18n("Insert Blank Page After This Page"));
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canInsertPageFromPdf()) {
            duplicatePageAction = popup.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Duplicate This Page"));
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canDeletePage() && m_document->pages() > 1) {
            deletePageAction = popup.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18n("Delete This Page"));
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canRotatePage()) {
            QMenu *rotatePageMenu = popup.addMenu(QIcon::fromTheme(QStringLiteral("object-rotate-right")), i18n("Rotate This Page"));
            rotatePageLeftAction = rotatePageMenu->addAction(QIcon::fromTheme(QStringLiteral("object-rotate-left")), i18n("Rotate Left"));
            rotatePageRightAction = rotatePageMenu->addAction(QIcon::fromTheme(QStringLiteral("object-rotate-right")), i18n("Rotate Right"));
            QAction *resetAction = rotatePageMenu->addAction(QIcon::fromTheme(QStringLiteral("document-revert")), i18n("Reset Orientation"));
            resetAction->setEnabled(page->orientation() != Okular::Rotation0);
            resetPageRotationAction = resetAction;
            addedPageEditAction = true;
        }
        if (m_editingMode == EditingMode::Pages && canEditPages && m_document->canChangePageSize()) {
            changePageSizeAction = popup.addAction(QIcon::fromTheme(QStringLiteral("transform-scale")), i18n("Page Size…"));
            addedPageEditAction = true;
        }
        if (addedPageEditAction) {
            popup.addSeparator();
        }
        if (m_document->isAllowed(Okular::AllowNotes) && AnnotationPopup::clipboardHasAnnotations()) {
            int targetPageNumber = -1;
            hasPastePoint = contextView && contextView->mapGlobalPosToPagePoint(point, &targetPageNumber, &pastePoint) && targetPageNumber == page->number();
            pasteAnnotation = popup.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), i18n("Paste Annotation"));
        }
        popup.addAction(m_prevBookmark);
        popup.addAction(m_nextBookmark);
        reallyShow = true;
    }

    const int amountOfActions = popup.actions().count();
    if (m_showMenuBarAction && !m_showMenuBarAction->isChecked()) {
        if (m_hamburgerMenuAction) {
            m_hamburgerMenuAction->addToMenu(&popup);
        } else {
            popup.addAction(m_showMenuBarAction);
        }
    }
    if (m_showFullScreenAction && m_showFullScreenAction->isChecked()) {
        popup.addAction(m_showFullScreenAction);
    }
    if (popup.actions().count() > amountOfActions && popup.actions().constLast()->isVisible()) {
        popup.insertAction(popup.actions().at(amountOfActions), new OKMenuTitle(&popup, i18n("Tools")));
        reallyShow = true;
    }

    if (reallyShow) {
        const QAction *res = popup.exec(point);
        if (res) {
            if (editReadingViewActions.contains(res)) {
                editReadingViewNumber(pageEditTargetPage, editReadingViewActions.value(res));
            } else if (deleteReadingViewActions.contains(res)) {
                deleteReadingView(pageEditTargetPage, deleteReadingViewActions.value(res));
            } else if (res == addReadingViewAction && contextView) {
                contextView->startReadingViewCreation();
            } else if (addNamedDestinationToContentsActions.contains(res)) {
                m_toc->addNamedDestinationEntry(addNamedDestinationToContentsActions.value(res));
            } else if (renameNamedDestinationActions.contains(res)) {
                renameNamedDestination(renameNamedDestinationActions.value(res));
            } else if (deleteNamedDestinationActions.contains(res)) {
                deleteNamedDestination(deleteNamedDestinationActions.value(res));
            } else if (res == addBookmark) {
                if (isCurrentPage && bookmarkTitle.isEmpty()) {
                    m_document->bookmarkManager()->addBookmark(contextViewport);
                } else if (!bookmarkTitle.isEmpty()) {
                    m_document->bookmarkManager()->addBookmark(m_document->currentDocument(), vp, bookmarkTitle);
                } else {
                    m_document->bookmarkManager()->addBookmark(page->number());
                }
            } else if (res == removeBookmark) {
                if (isCurrentPage) {
                    m_document->bookmarkManager()->removeBookmark(contextViewport);
                } else {
                    m_document->bookmarkManager()->removeBookmark(page->number());
                }
            } else if (res == fitPageWidth) {
                if (contextView) {
                    contextView->fitPageWidth(page->number());
                }
            } else if (res == addNamedDestinationAction && hasNamedDestinationPoint) {
                addNamedDestination(pageEditTargetPage, namedDestinationPoint);
            } else if (res == createLinkAction && contextView) {
                contextView->startLinkCreation();
            } else if (res == insertPageAction) {
                insertPageWithDialog(pageEditTargetPage);
            } else if (res == insertPageFromTemplateAction) {
                insertPageFromTemplateWithDialog(pageEditTargetPage);
            } else if (res == insertBlankPageAfterPageAction) {
                insertBlankPageAfterPage(pageEditTargetPage);
            } else if (res == duplicatePageAction) {
                duplicatePage(pageEditTargetPage);
            } else if (res == deletePageAction) {
                deletePage(pageEditTargetPage);
            } else if (res == rotatePageLeftAction) {
                setPageRotation(pageEditTargetPage, (static_cast<int>(page->orientation()) + 3) % 4 * 90);
            } else if (res == rotatePageRightAction) {
                setPageRotation(pageEditTargetPage, (static_cast<int>(page->orientation()) + 1) % 4 * 90);
            } else if (res == resetPageRotationAction) {
                setPageRotation(pageEditTargetPage, 0);
            } else if (res == changePageSizeAction) {
                changePageSizeWithDialog(pageEditTargetPage);
            } else if (res == pasteAnnotation) {
                AnnotationPopup annotPopup(m_document, AnnotationPopup::SingleAnnotationMode, widget());
                annotPopup.pasteAnnotationToPage(page->number(), hasPastePoint ? &pastePoint : nullptr);
            }
        }
    }
}

template<class Action> Action *Part::findActionInKPartHierarchy(const QString &actionName)
{
    static_assert(std::is_base_of<QAction, Action>::value, "Calling this method to find something other than an Action makes no sense.");
    if (factory()) {
        const QList<KXMLGUIClient *> clients(factory()->clients());
        for (auto client : clients) {
            if (QAction *act = client->actionCollection()->action(actionName)) {
                if (Action *castedAction = qobject_cast<Action *>(act)) {
                    return castedAction;
                }
            }
        }
    }
    return nullptr;
}

KMainWindow *Part::findMainWindow()
{
    auto *potentialMainWindow = parent();
    while (potentialMainWindow) {
        if (auto *mainWindow = qobject_cast<KMainWindow *>(potentialMainWindow)) {
            return mainWindow;
        }
        potentialMainWindow = potentialMainWindow->parent();
    }
    return nullptr;
}

void Part::slotShowProperties()
{
    PropertiesDialog *d = new PropertiesDialog(widget(), m_document);
    connect(d, &QDialog::finished, d, &QObject::deleteLater);
    d->open();
}

void Part::slotShowEmbeddedFiles()
{
    EmbeddedFilesDialog *d = new EmbeddedFilesDialog(widget(), m_document);
    connect(d, &QDialog::finished, d, &QObject::deleteLater);
    d->open();
}

void Part::slotShowPresentation()
{
    if (!m_presentationWidget) {
        m_presentationWidget = new PresentationWidget(widget(), m_document, m_presentationDrawingActions, actionCollection());
    } else {
        m_presentationWidget->activateWindow();
    }
}

void Part::slotHidePresentation()
{
    if (m_presentationWidget) {
        delete m_presentationWidget.data();
    }
}

void Part::slotUpdateHamburgerMenu()
{
    auto ac = actionCollection();

    auto menu = m_hamburgerMenuAction->menu();
    if (!menu) {
        menu = new QMenu(widget());
        m_hamburgerMenuAction->setMenu(menu);
        if (!m_showMenuBarAction) {
            m_showMenuBarAction = findActionInKPartHierarchy<KToggleAction>(KStandardAction::name(KStandardAction::ShowMenubar));
        }
        m_hamburgerMenuAction->setShowMenuBarAction(m_showMenuBarAction);
    } else {
        menu->clear();
    }

    QToolBar *visibleMainToolbar = nullptr;
    if (auto *mainWindow = findMainWindow()) {
        visibleMainToolbar = mainWindow->toolBar();
        if (!visibleMainToolbar->isVisible()) {
            visibleMainToolbar = nullptr;
        }
        const auto toolbars = mainWindow->toolBars();
        for (const auto &toolbar : toolbars) {
            m_hamburgerMenuAction->hideActionsOf(toolbar);
        }

        bool menuAvailable = false; // We already know the menu bar is hidden when this menu is opened.
        // If no menu is available, we want to add actions to the hamburger menu to show them again.
        // The hamburger menu serves as the fallback that is available through the right-click context menu.
        if (visibleMainToolbar && visibleMainToolbar->actions().contains(m_hamburgerMenuAction)) {
            menuAvailable = true;
        }
        if (!menuAvailable) {
            menu->addAction(m_showMenuBarAction);
            if (!visibleMainToolbar) {
                menu->addAction(findActionInKPartHierarchy(QStringLiteral("mainToolBar")));
            }
            menu->addSeparator();
        }
    }

    // When changing actions, keep "Simple by default, powerful when needed" in mind.
    // To retrieve an action, it is fastest to use a direct pointer if available (m_action), otherwise use
    // ac->action(actionName) and if the action isn't in the actionCollection() of this part,
    // use findActionInKPartHierarchy(actionName).
    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::Open)));
    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::OpenRecent)));
    menu->addAction(m_save);
    menu->addAction(m_saveAs);
    menu->addSeparator();
    menu->addAction(ac->action(QStringLiteral("mouse_drag")));
    if (!visibleMainToolbar || !visibleMainToolbar->actions().contains(ac->action(QStringLiteral("mouse_selecttools")))) {
        menu->addAction(ac->action(QStringLiteral("mouse_select")));
    }
    menu->addAction(m_copy);
    menu->addAction(m_copyWithoutLineBreaks);
    menu->addAction(m_find);
    menu->addAction(m_showLeftPanel);
    menu->addAction(ac->action(KStandardAction::name(KStandardAction::Undo)));
    menu->addAction(ac->action(KStandardAction::name(KStandardAction::Redo)));
    menu->addSeparator();

    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::Print)));
    menu->addAction(m_printPreview);
    menu->addSeparator();
    menu->addAction(ac->action(QStringLiteral("add_digital_signature")));
    menu->addAction(m_showProperties);
    menu->addAction(m_openContainingFolder);
#if HAVE_PURPOSE
    menu->addAction(m_share);
#endif
    menu->addSeparator();

    menu->addAction(ac->action(QStringLiteral("zoom_to")));
    const QMenuBar *menuBar = m_hamburgerMenuAction->menuBar();
    if (menuBar && menuBar->actions().count() < 3) { // 3 to make sure none of the code below can crash.
        menuBar = nullptr;
    }
    auto curatedViewMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("page-2sides")), menuBar ? menuBar->actions().at(1)->text() : QStringLiteral("View"));
    if (!m_showFullScreenAction) {
        m_showFullScreenAction = findActionInKPartHierarchy<KToggleFullScreenAction>(KStandardAction::name(KStandardAction::FullScreen));
    }
    curatedViewMenu->addAction(m_showFullScreenAction);
    curatedViewMenu->addAction(m_showPresentation);
    curatedViewMenu->addSeparator();
    curatedViewMenu->addAction(findActionInKPartHierarchy(QStringLiteral("view_render_mode")));
    if (auto *viewOrientationMenu = qobject_cast<QMenu *>(factory()->container(QStringLiteral("view_orientation"), this))) {
        curatedViewMenu->addAction(viewOrientationMenu->menuAction());
    }
    curatedViewMenu->addAction(findActionInKPartHierarchy(QStringLiteral("view_trim_mode")));
    curatedViewMenu->addSeparator();
    curatedViewMenu->addAction(ac->action(QStringLiteral("view_toggle_forms")));
    curatedViewMenu->addAction(m_editingModeSelector);
    curatedViewMenu->addAction(m_readByViews);
    m_hamburgerMenuAction->hideActionsOf(curatedViewMenu);

#if HAVE_SPEECH
    auto speakMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("text-speak")), i18nc("@action:inmenu menu that contains actions to control text to speach", "Speak"));
    speakMenu->addAction(ac->action(QStringLiteral("speak_document")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_from_current_page")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_current_page")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_stop_all")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_pause_resume")));
    m_hamburgerMenuAction->hideActionsOf(speakMenu);
#endif

    // Add the "Settings" menu from the menu bar.
    if (menuBar) {
        menu->addAction(menuBar->actions().at(menuBar->actions().count() - 3));
    }
}

void Part::slotTogglePresentation()
{
    if (m_document->isOpened()) {
        if (!m_presentationWidget) {
            m_presentationWidget = new PresentationWidget(widget(), m_document, m_presentationDrawingActions, actionCollection());
        } else {
            delete m_presentationWidget.data();
        }
    }
}

void Part::reload()
{
    if (m_document->isOpened()) {
        slotReload();
    }
}

void Part::enableStartWithPrint()
{
    m_cliPrint = true;
}

void Part::enableExitAfterPrint()
{
    m_cliPrintAndExit = true;
}

#define kKPlugin QStringLiteral("KPlugin")

void Part::slotAboutBackend()
{
    const KPluginMetaData data = m_document->generatorInfo();
    if (!data.isValid()) {
        return;
    }

    // Here we do a bit of magic because KPluginMetaData doesn't have setters
    // so we get the json info from it, modify it and use that for the KAboutPluginDialog
    // in case the internals of KPluginMetaData change it won't be too bad, at most we're
    // missing the icon or the generator extra description
    QJsonObject rawData = data.rawData();
    const QIcon icon = QIcon::fromTheme(data.iconName());

    // fall back to mime type icon
    if (icon.isNull()) {
        const Okular::DocumentInfo documentInfo = m_document->documentInfo(QSet<DocumentInfo::Key>() << DocumentInfo::MimeType);
        const QString mimeTypeName = documentInfo.get(DocumentInfo::MimeType);
        if (!mimeTypeName.isEmpty()) {
            QMimeDatabase db;
            QMimeType type = db.mimeTypeForName(mimeTypeName);
            if (type.isValid()) {
                QJsonObject kplugin = rawData[kKPlugin].toObject();
                kplugin[QStringLiteral("Icon")] = type.iconName();
                rawData[kKPlugin] = kplugin;
            }
        }
    }

    const QString extraDescription = m_document->metaData(QStringLiteral("GeneratorExtraDescription")).toString();

    if (!extraDescription.isEmpty()) {
        const QString descriptionAndLang = QStringLiteral("Description[%1]").arg(QLocale().name());
        QJsonObject kplugin = rawData[kKPlugin].toObject();
        kplugin[descriptionAndLang] = QStringLiteral("%1\n\n%2").arg(data.description(), extraDescription);
        rawData[kKPlugin] = kplugin;
    }

    KAboutPluginDialog dlg(KPluginMetaData(rawData, data.fileName()), widget());
    dlg.exec();
}

void Part::slotExportAs(QAction *act)
{
    if (act == m_exportAsImages) {
        ImageExportDialog::exportDocument(m_document, workspaceActivePageNumber(), QFileInfo(realUrl().fileName()).completeBaseName(), widget());
        return;
    }
    if (act == m_exportAsFlattenedPdf) {
        FlattenedPdfExportDialog::exportDocument(m_document, realUrl(), widget());
        return;
    }
    QList<QAction *> acts = m_exportAs->menu() ? m_exportAs->menu()->actions() : QList<QAction *>();
    acts.removeAll(m_exportAsImages);
    acts.removeAll(m_exportAsFlattenedPdf);
    int id = acts.indexOf(act);
    if ((id < 0) || (id >= acts.count())) {
        return;
    }

    QMimeDatabase mimeDatabase;
    QMimeType mimeType;
    switch (id) {
    case 0:
        mimeType = mimeDatabase.mimeTypeForName(QStringLiteral("text/plain"));
        break;
    default:
        mimeType = m_exportFormats.at(id - 1).mimeType();
        break;
    }
    QString filter = i18nc("File type name and pattern", "%1 (%2)", mimeType.comment(), mimeType.globPatterns().join(QLatin1Char(' ')));

    QString fileName = QFileDialog::getSaveFileName(widget(), QString(), QString(), filter);

    if (!fileName.isEmpty()) {
        bool saved = false;
        switch (id) {
        case 0:
            saved = m_document->exportToText(fileName);
            break;
        default:
            saved = m_document->exportTo(fileName, m_exportFormats.at(id - 1));
            break;
        }
        if (!saved) {
            KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", fileName));
        }
    }
}

void Part::slotReload()
{
    // stop the dirty handler timer, otherwise we may conflict with the
    // auto-refresh system
    m_dirtyHandler->stop();

    slotAttemptReload();
}

void Part::slotPrint()
{
    if (m_document->pages() == 0) {
        return;
    }

#ifndef Q_OS_WIN
    QPrinter printer;
    setupPrint(printer);
#endif
    QWidget *printConfigWidget = nullptr;


    // Create the Print Dialog with extra config widgets if required
    if (m_document->canConfigurePrinter()) {
        printConfigWidget = m_document->printConfigurationWidget();
    } else {
        printConfigWidget = new DefaultPrintOptionsWidget();
    }

    bool success = true;
#ifdef Q_OS_WIN
    const int currentPrintPage = qMax(1, workspaceActivePageNumber() + 1);
    MengsheePrintDialog printDialog(nullptr, m_document->pages(), currentPrintPage, m_document->orientation(), !m_document->bookmarkedPageRange().isEmpty(), printConfigWidget, widget());
    QString previewError;
    auto previewRenderer = m_document->createPrintPreviewRenderer(&previewError);
    printDialog.setPreviewRenderer(std::move(previewRenderer), m_document->bookmarkedPageRange(), previewError);
    connect(&printDialog, &MengsheePrintDialog::paintRequested, this, [this](QPrinter *previewPrinter) { doPrint(*previewPrinter); });

    if (printDialog.exec() == QDialog::Accepted) {
        Okular::PrintJobPrinter printer(QPrinter::HighResolution);
        setupPrint(printer);
        printDialog.configurePrinter(printer);
        success = doPrint(printer);
    }
#else
    QPrintDialog printDialog(&printer, widget());
    printDialog.setWindowTitle(i18nc("@title:window", "Print"));
    QList<QWidget *> options;
    if (printConfigWidget) {
        options << printConfigWidget;
    }
    printDialog.setOptionTabs(options);

    // Set the available Print Range
    printDialog.setMinMax(1, m_document->pages());
    printDialog.setFromTo(1, m_document->pages());

    // If the user has bookmarked pages for printing, then enable Selection
    if (!m_document->bookmarkedPageRange().isEmpty()) {
        printDialog.setOption(QAbstractPrintDialog::PrintSelection);
    }

    // If the Document type doesn't support print to both PS & PDF then disable the Print Dialog option
    if (printDialog.testOption(QAbstractPrintDialog::PrintToFile) && !m_document->supportsPrintToFile()) {
        printDialog.setOption(QAbstractPrintDialog::PrintToFile, false);
    }

    // Enable the Current Page option in the dialog.
    if (m_document->pages() > 1 && workspaceActivePageNumber() >= 0) {
        printDialog.setOption(QAbstractPrintDialog::PrintCurrentPage);
    }

    if (printDialog.exec()) {
        // set option for margins if widget is of corresponding type that holds this information
        PrintOptionsWidget *optionWidget = dynamic_cast<PrintOptionsWidget *>(printConfigWidget);
        if (optionWidget != nullptr) {
            printer.setFullPage(optionWidget->ignorePrintMargins());
        } else {
            // printConfigurationWidget() method should always return an object of type Okular::PrintOptionsWidget,
            // (signature does not (yet) require it for ABI stability reasons), so Q_EMIT a warning if the object is of another type
            qWarning() << "printConfigurationWidget() method did not return an Okular::PrintOptionsWidget. This is strongly discouraged!";
        }

        success = doPrint(printer);
    }
#endif

    if (m_cliPrintAndExit) {
        exit(success ? EXIT_SUCCESS : EXIT_FAILURE);
    }
}

void Part::setupPrint(QPrinter &printer)
{
    printer.setPageOrientation(m_document->orientation());

    // title
    QString title = m_document->metaData(QStringLiteral("DocumentTitle")).toString();
    if (title.isEmpty()) {
        title = m_document->currentDocument().fileName();
    }
    if (!title.isEmpty()) {
        printer.setDocName(title);
    }
}

bool Part::doPrint(QPrinter &printer)
{
    if (!m_document->isAllowed(Okular::AllowPrint)) {
        KMessageBox::error(widget(), i18n("Printing this document is not allowed."));
        return false;
    }

    if (printer.printRange() == QPrinter::CurrentPage) {
        printer.setPrintRange(QPrinter::PageRange);
        const int currentPrintPage = workspaceActivePageNumber() + 1;
        printer.setFromTo(currentPrintPage, currentPrintPage);
    }

    const Document::PrintError printError = m_document->print(printer);
    if (printError != Document::NoPrintError) {
        const QString error = Okular::Document::printErrorString(printError);
        if (error.isEmpty()) {
            KMessageBox::error(widget(), i18n("Could not print the document. Unknown error. Please report to bugs.kde.org"));
        } else {
            KMessageBox::error(widget(), i18n("Could not print the document. Detailed error is \"%1\". Please report to bugs.kde.org", error));
        }
        return false;
    }
    return true;
}

void Part::psTransformEnded(int exit, QProcess::ExitStatus status)
{
    Q_UNUSED(exit)
    if (status != QProcess::NormalExit) {
        return;
    }

    QProcess *senderobj = sender() ? qobject_cast<QProcess *>(sender()) : nullptr;
    if (senderobj) {
        senderobj->close();
        senderobj->deleteLater();
    }

    setLocalFilePath(m_temporaryLocalFile);
    openUrl(QUrl::fromLocalFile(m_temporaryLocalFile));
    m_temporaryLocalFile.clear();
}

void Part::displayInfoMessage(const QString &message, KMessageWidget::MessageType messageType, int duration)
{
    if (!Okular::Settings::showOSD()) {
        if (messageType == KMessageWidget::Error) {
            KMessageBox::error(widget(), message);
        }
        return;
    }

    // hide messageWindow if string is empty
    if (message.isEmpty()) {
        m_infoMessage->animatedHide();
    }

    // display message (duration is length dependent)
    if (duration < 0) {
        duration = 500 + 100 * message.length();
    }
    m_infoTimer->start(duration);
    m_infoMessage->setText(message);
    m_infoMessage->setMessageType(messageType);
    m_infoMessage->setVisible(true);
}

void Part::errorMessage(const QString &message, int duration)
{
    displayInfoMessage(message, KMessageWidget::Error, duration);
}

void Part::warningMessage(const QString &message, int duration)
{
    displayInfoMessage(message, KMessageWidget::Warning, duration);
}

void Part::noticeMessage(const QString &message, int duration)
{
    // less important message -> simpler display widget in the PageView
    m_pageView->displayMessage(message, QString(), PageViewMessage::Info, duration);
}

void Part::moveSplitter(int sideWidgetSize)
{
    m_sidebar->moveSplitter(sideWidgetSize);
}

#if HAVE_NEW_SIGNATURE_API
void Part::finishSigning()
{
    PageView *signingView = m_signingPageView ? m_signingPageView.data() : workspaceActivePageView();
    if (!signingView) {
        m_signingPageView = nullptr;
        m_signatureInProgressMessage->setVisible(false);
        return;
    }

    const PageView::FinishSigningResult result = signingView->finishSigning();
    if (result == PageView::FinishSigningResult::Cancelled) {
        signingView->cancelSigning();
        m_signingPageView = nullptr;
        m_signatureInProgressMessage->setVisible(false);
    } else if (result == PageView::FinishSigningResult::Success) {
        // finishSigning() consumed the temporary annotation.
        m_signingPageView = nullptr;
        m_signatureInProgressMessage->setVisible(false);
        m_saveAs->setEnabled(true);
        m_save->setEnabled(true);
        actionCollection()->action(QStringLiteral("add_digital_signature"))->setEnabled(true);
    }
}
#endif

void Part::unsetDummyMode()
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    m_sidebar->setSidebarVisibility(Okular::Settings::showLeftPanel());

    // add back and next in history
    m_historyBack = KStandardAction::documentBack(this, SLOT(slotHistoryBack()), actionCollection());
    m_historyBack->setWhatsThis(i18n("Go to the place you were before"));

    m_historyNext = KStandardAction::documentForward(this, SLOT(slotHistoryNext()), actionCollection());
    m_historyNext->setWhatsThis(i18n("Go to the place you were after"));

    m_pageView->setupActions(actionCollection());
    for (const auto &name : {QStringLiteral("edit_undo"), QStringLiteral("edit_redo"), QStringLiteral("annotation_renumber_callouts"), QStringLiteral("annotation_numbered_callout_format")}) {
        if (auto *action = actionCollection()->action(name)) connect(action, &QAction::triggered, this, &Part::stopClickNumbering);
    }

    // attach the actions of the children widgets too
    m_workspaceFormsAction = m_pageView->toggleFormsAction();
    m_formsMessage->addAction(m_workspaceFormsAction);

    m_signatureMessage->addAction(m_showSignaturePanel);

    // ensure history actions are in the correct state
    updateViewActions();
}

bool Part::handleCompressed(QString &destpath, const QString &path, KCompressionDevice::CompressionType compressionType)
{
    m_tempfile = nullptr;

    // we are working with a compressed file, decompressing
    // temporary file for decompressing
    QTemporaryFile *newtempfile = new QTemporaryFile();
    newtempfile->setAutoRemove(true);

    if (!newtempfile->open()) {
        KMessageBox::error(widget(),
                           i18n("<qt><strong>File Error!</strong> Could not create temporary file "
                                "<nobr><strong>%1</strong></nobr>.</qt>",
                                newtempfile->errorString()));
        delete newtempfile;
        return false;
    }

    // decompression filer
    KCompressionDevice dev(path, compressionType);

    if (!dev.open(QIODevice::ReadOnly)) {
        KMessageBox::detailedError(widget(),
                                   i18n("<qt><strong>File Error!</strong> Could not open the file "
                                        "<nobr><strong>%1</strong></nobr> for uncompression. "
                                        "The file will not be loaded.</qt>",
                                        path),
                                   i18n("<qt>This error typically occurs if you do "
                                        "not have enough permissions to read the file. "
                                        "You can check ownership and permissions if you "
                                        "right-click on the file in the Dolphin "
                                        "file manager, then choose the 'Properties' option, "
                                        "and select 'Permissions' tab in the opened window.</qt>"));

        delete newtempfile;
        return false;
    }

    char buf[65536];
    int read = 0;

    while ((read = dev.read(buf, sizeof(buf))) > 0) {
        int wrtn = newtempfile->write(buf, read);
        if (read != wrtn) {
            break;
        }
    }
    if ((read != 0) || (newtempfile->size() == 0)) {
        KMessageBox::detailedError(widget(),
                                   i18n("<qt><strong>File Error!</strong> Could not uncompress "
                                        "the file <nobr><strong>%1</strong></nobr>. "
                                        "The file will not be loaded.</qt>",
                                        path),
                                   i18n("<qt>This error typically occurs if the file is corrupt. "
                                        "If you want to be sure, try to decompress the file manually "
                                        "using command-line tools.</qt>"));
        delete newtempfile;
        return false;
    }
    m_tempfile = newtempfile;
    destpath = m_tempfile->fileName();
    return true;
}

void Part::rebuildBookmarkMenu(bool unplugActions)
{
    if (unplugActions) {
        unplugActionList(QStringLiteral("bookmarks_currentdocument"));
        qDeleteAll(m_bookmarkActions);
        m_bookmarkActions.clear();
    }
    QUrl u = m_document->currentDocument();
    if (u.isValid()) {
        m_bookmarkActions = m_document->bookmarkManager()->actionsForUrl(u);
    }
    bool havebookmarks = true;
    if (m_bookmarkActions.isEmpty()) {
        havebookmarks = false;
        QAction *a = new QAction(nullptr);
        a->setText(i18n("No Bookmarks"));
        a->setEnabled(false);
        m_bookmarkActions.append(a);
    }
    plugActionList(QStringLiteral("bookmarks_currentdocument"), m_bookmarkActions);

    if (factory()) {
        const QList<KXMLGUIClient *> clients(factory()->clients());
        bool containerFound = false;
        for (int i = 0; !containerFound && i < clients.size(); ++i) {
            QMenu *container = dynamic_cast<QMenu *>(factory()->container(QStringLiteral("bookmarks"), clients[i]));
            if (container && container->actions().contains(m_bookmarkActions.first())) {
                container->installEventFilter(this);
                containerFound = true;
            }
        }
    }

    m_prevBookmark->setEnabled(havebookmarks);
    m_nextBookmark->setEnabled(havebookmarks);
}

bool Part::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::ContextMenu: {
        QContextMenuEvent *e = static_cast<QContextMenuEvent *>(event);
        QMenu *menu = static_cast<QMenu *>(watched);

        QScopedPointer<QMenu> ctxMenu(new QMenu);

        QPoint pos;
        bool ret = false;
        if (e->reason() == QContextMenuEvent::Mouse) {
            pos = e->pos();
            ret = aboutToShowContextMenu(menu, menu->actionAt(e->pos()), ctxMenu.data());
        } else if (menu->activeAction()) {
            pos = menu->actionGeometry(menu->activeAction()).center();
            ret = aboutToShowContextMenu(menu, menu->activeAction(), ctxMenu.data());
        }
        ctxMenu->exec(menu->mapToGlobal(pos));

        if (ret) {
            event->accept();
        }
        return ret;
    }

    default:
        break;
    }

    return KParts::ReadWritePart::eventFilter(watched, event);
}

void Part::updateAboutBackendAction()
{
    const KPluginMetaData data = m_document->generatorInfo();
    m_aboutBackend->setEnabled(data.isValid());
}

void Part::resetStartArguments()
{
    m_cliPrint = false;
    m_cliPrintAndExit = false;
}

#if HAVE_PURPOSE
void Part::slotShareActionFinished(const QJsonObject &output, int error, const QString &message)
{
    if (error) {
        KMessageBox::error(widget(), i18n("There was a problem sharing the document: %1", message), i18n("Share"));
    } else {
        const QString url = output[QStringLiteral("url")].toString();
        if (url.isEmpty()) {
            m_pageView->displayMessage(i18n("Document shared successfully"));
        } else {
            KMessageBox::information(widget(), i18n("You can find the shared document at: <a href=\"%1\">%1</a>", url), i18n("Share"), QString(), KMessageBox::Notify | KMessageBox::AllowLink);
        }
    }
}
#endif

void Part::setReadWrite(bool readwrite)
{
    m_document->setAnnotationEditingEnabled(readwrite);
    ReadWritePart::setReadWrite(readwrite);
}

void Part::enableStartWithFind(const QString &text)
{
    m_textToFindOnOpen = QString(text);
}

void Part::setEditorCmd(const QString &editorCmd)
{
    m_document->setEditorCommandOverride(editorCmd);
}

void Part::slotOpenContainingFolder()
{
    KIO::highlightInFileManager({QUrl(localFilePath())});
}

void Part::slotCopyAnnotation()
{
    PageView *activeView = workspaceActivePageView();
    Okular::Annotation *annotation = activeView ? activeView->focusedAnnotation() : nullptr;
    if (!AnnotationPopup::annotationSupportsCopy(annotation)) {
        return;
    }

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode, widget());
    popup.addAnnotation(annotation, -1);
    popup.doCopyAnnotation({annotation, -1});
}

void Part::slotCopyTextSelectionOrAnnotation()
{
    PageView *activeView = workspaceActivePageView();
    if (!activeView) {
        return;
    }
    Okular::Annotation *annotation = activeView->focusedAnnotation();
    if (AnnotationPopup::annotationSupportsCopy(annotation)) {
        slotCopyAnnotation();
        return;
    }

    activeView->copyTextSelection(PageView::TextCopyMode::AsProvided);
}

void Part::slotPasteAnnotation()
{
    PageView *activeView = workspaceActivePageView();
    if (!m_document->isAllowed(Okular::AllowNotes) || !AnnotationPopup::clipboardHasAnnotations()) {
        return;
    }

    int pageNumber = -1;
    Okular::NormalizedPoint targetPoint;
    Okular::NormalizedPoint *targetPointPtr = nullptr;
    if (activeView && activeView->mapGlobalPosToPagePoint(QCursor::pos(), &pageNumber, &targetPoint)) {
        targetPointPtr = &targetPoint;
    } else {
        pageNumber = activeView ? activeView->documentViewport().pageNumber : m_document->viewport().pageNumber;
    }

    if (pageNumber < 0) {
        return;
    }

    AnnotationPopup annotPopup(m_document, AnnotationPopup::SingleAnnotationMode, widget());
    annotPopup.pasteAnnotationToPage(pageNumber, targetPointPtr);
}

QAbstractItemModel *Part::annotationsModel() const
{
    return m_reviewsWidget ? m_reviewsWidget->annotationsModel() : nullptr;
}

} // namespace Okular

#include "moc_part.cpp"
#include "part.moc"
