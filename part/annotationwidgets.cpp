/*
    SPDX-FileCopyrightText: 2006 Pino Toscano <pino@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "annotationwidgets.h"

// qt/kde includes
#include <KColorButton>
#include <KComboBox>
#include <KFontRequester>
#include <KFormat>
#include <KLocalization>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <QCheckBox>
#include <QCompleter>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QList>
#include <QMimeDatabase>
#include <QPair>
#include <QRegularExpressionValidator>
#include <QSize>
#include <QSpinBox>
#include <QStringList>
#include <QVariant>

#include "core/annotations.h"
#include "core/annotations_p.h"
#include "core/document.h"
#include "core/document_p.h"
#include "core/page_p.h"
#include "gui/guiutils.h"
#include "gui/pagepainter.h"
#include "latex/mathjaxbackend.h"
#include "latexnoteutils.h"

#define FILEATTACH_ICONSIZE 48

static const QStringList &pdfBase14FontNames()
{
    static const QStringList names {
        QStringLiteral("Times-Roman"),
        QStringLiteral("Times-Bold"),
        QStringLiteral("Times-Italic"),
        QStringLiteral("Times-BoldItalic"),
        QStringLiteral("Helvetica"),
        QStringLiteral("Helvetica-Bold"),
        QStringLiteral("Helvetica-Oblique"),
        QStringLiteral("Helvetica-BoldOblique"),
        QStringLiteral("Courier"),
        QStringLiteral("Courier-Bold"),
        QStringLiteral("Courier-Oblique"),
        QStringLiteral("Courier-BoldOblique"),
        QStringLiteral("Symbol"),
        QStringLiteral("ZapfDingbats"),
    };
    return names;
}

static QString normalizedPdfBase14FontName(const QString &fontName)
{
    const QString name = fontName.startsWith(QLatin1Char('/')) ? fontName.mid(1) : fontName;
    if (pdfBase14FontNames().contains(name)) {
        return name;
    }

    static const QHash<QString, QString> aliases {
        {QStringLiteral("Helv"), QStringLiteral("Helvetica")},
        {QStringLiteral("HeBo"), QStringLiteral("Helvetica-Bold")},
        {QStringLiteral("HeOb"), QStringLiteral("Helvetica-Oblique")},
        {QStringLiteral("HeBO"), QStringLiteral("Helvetica-BoldOblique")},
        {QStringLiteral("Cour"), QStringLiteral("Courier")},
        {QStringLiteral("CoBo"), QStringLiteral("Courier-Bold")},
        {QStringLiteral("CoOb"), QStringLiteral("Courier-Oblique")},
        {QStringLiteral("CoBO"), QStringLiteral("Courier-BoldOblique")},
        {QStringLiteral("TiRo"), QStringLiteral("Times-Roman")},
        {QStringLiteral("TiBo"), QStringLiteral("Times-Bold")},
        {QStringLiteral("TiIt"), QStringLiteral("Times-Italic")},
        {QStringLiteral("TiBI"), QStringLiteral("Times-BoldItalic")},
        {QStringLiteral("Symb"), QStringLiteral("Symbol")},
        {QStringLiteral("ZaDb"), QStringLiteral("ZapfDingbats")},
    };
    return aliases.value(name, QStringLiteral("Helvetica"));
}

PixmapPreviewSelector::PixmapPreviewSelector(QWidget *parent, PreviewPosition position)
    : QWidget(parent)
    , m_previewPosition(position)
{
    QVBoxLayout *mainlay = new QVBoxLayout(this);
    mainlay->setContentsMargins(0, 0, 0, 0);
    QHBoxLayout *toplay = new QHBoxLayout;
    toplay->setContentsMargins(0, 0, 0, 0);
    mainlay->addLayout(toplay);
    m_comboItems = new KComboBox(this);
    toplay->addWidget(m_comboItems);
    m_stampPushButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), QString(), this);
    m_stampPushButton->setVisible(false);
    m_stampPushButton->setToolTip(i18nc("@info:tooltip", "Select a custom stamp symbol from file"));
    toplay->addWidget(m_stampPushButton);
    m_iconLabel = new QLabel(this);
    switch (m_previewPosition) {
    case Side:
        toplay->addWidget(m_iconLabel);
        break;
    case Below:
        mainlay->addWidget(m_iconLabel);
        mainlay->setAlignment(m_iconLabel, Qt::AlignHCenter);
        break;
    }
    m_iconLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_iconLabel->setAlignment(Qt::AlignCenter);
    m_iconLabel->setFrameStyle(QFrame::StyledPanel);
    setPreviewSize(32);

    setFocusPolicy(Qt::TabFocus);
    setFocusProxy(m_comboItems);

    connect(m_comboItems, &QComboBox::currentIndexChanged, this, [this](int index) { iconComboChanged(m_comboItems->itemText(index)); });
    connect(m_comboItems, &QComboBox::editTextChanged, this, &PixmapPreviewSelector::iconComboChanged);
    connect(m_stampPushButton, &QPushButton::clicked, this, &PixmapPreviewSelector::selectCustomStamp);
}

PixmapPreviewSelector::~PixmapPreviewSelector()
{
}

void PixmapPreviewSelector::setIcon(const QString &icon)
{
    int id = m_comboItems->findData(QVariant(icon), Qt::UserRole, Qt::MatchFixedString);
    if (id == -1) {
        id = m_comboItems->findText(icon, Qt::MatchFixedString);
    }
    if (id > -1) {
        m_comboItems->setCurrentIndex(id);
    } else if (m_comboItems->isEditable()) {
        m_comboItems->addItem(icon, QVariant(icon));
        m_comboItems->setCurrentIndex(m_comboItems->findText(icon, Qt::MatchFixedString));
    }
}

QString PixmapPreviewSelector::icon() const
{
    return m_icon;
}

void PixmapPreviewSelector::addItem(const QString &item, const QString &id)
{
    m_comboItems->addItem(item, QVariant(id));
    setIcon(m_icon);
}

void PixmapPreviewSelector::setPreviewSize(int size)
{
    m_previewSize = size;
    switch (m_previewPosition) {
    case Side:
        m_iconLabel->setFixedSize(m_previewSize + 8, m_previewSize + 8);
        break;
    case Below:
        m_iconLabel->setFixedSize(3 * m_previewSize + 8, m_previewSize + 8);
        break;
    }
    iconComboChanged(m_icon);
}

int PixmapPreviewSelector::previewSize() const
{
    return m_previewSize;
}

void PixmapPreviewSelector::setEditable(bool editable)
{
    m_comboItems->setEditable(editable);
    m_stampPushButton->setVisible(editable);
}

void PixmapPreviewSelector::iconComboChanged(const QString &icon)
{
    int id = m_comboItems->findText(icon, Qt::MatchFixedString);
    if (id >= 0) {
        m_icon = m_comboItems->itemData(id).toString();
    } else {
        m_icon = icon;
    }

    const QRect cr = m_iconLabel->contentsRect();
    QPixmap pixmap = GuiUtils::stampPixmap(m_icon, cr.size());
    m_iconLabel->setPixmap(pixmap);

    Q_EMIT iconChanged(m_icon);
}

void PixmapPreviewSelector::selectCustomStamp()
{
    const QString customStampFile = QFileDialog::getOpenFileName(this, i18nc("@title:window file chooser", "Select custom stamp symbol"), QString(), i18n("*.ico *.png *.xpm *.svg *.svgz | Icon Files (*.ico *.png *.xpm *.svg *.svgz)"));
    if (!customStampFile.isEmpty()) {
        QPixmap pixmap = GuiUtils::stampPixmap(customStampFile, QSize(m_previewSize, m_previewSize));
        if (pixmap.isNull()) {
            KMessageBox::error(this, xi18nc("@info", "Could not load the file <filename>%1</filename>", customStampFile), i18nc("@title:window", "Invalid file"));
        } else {
            m_comboItems->setEditText(customStampFile);
        }
    }
}

AnnotationWidget *AnnotationWidgetFactory::widgetFor(Okular::Annotation *ann)
{
    switch (ann->subType()) {
    case Okular::Annotation::AStamp:
        return new StampAnnotationWidget(ann);
        break;
    case Okular::Annotation::AText:
        return new TextAnnotationWidget(ann);
        break;
    case Okular::Annotation::ALine:
        return new LineAnnotationWidget(ann);
        break;
    case Okular::Annotation::AHighlight:
        return new HighlightAnnotationWidget(ann);
        break;
    case Okular::Annotation::AInk:
        return new InkAnnotationWidget(ann);
        break;
    case Okular::Annotation::AGeom:
        return new GeomAnnotationWidget(ann);
        break;
    case Okular::Annotation::AFileAttachment:
        return new FileAttachmentAnnotationWidget(ann);
        break;
    case Okular::Annotation::ACaret:
        return new CaretAnnotationWidget(ann);
        break;
    // shut up gcc
    default:;
    }
    // cases not covered yet: return a generic widget
    return new AnnotationWidget(ann);
}

AnnotationWidget::AnnotationWidget(Okular::Annotation *ann)
    : m_typeEditable(true)
    , m_ann(ann)
{
}

AnnotationWidget::~AnnotationWidget()
{
}

Okular::Annotation::SubType AnnotationWidget::annotationType() const
{
    return m_ann->subType();
}

QWidget *AnnotationWidget::appearanceWidget()
{
    if (m_appearanceWidget) {
        return m_appearanceWidget;
    }

    m_appearanceWidget = createAppearanceWidget();
    return m_appearanceWidget;
}

QWidget *AnnotationWidget::extraWidget()
{
    if (m_extraWidget) {
        return m_extraWidget;
    }

    m_extraWidget = createExtraWidget();
    return m_extraWidget;
}

void AnnotationWidget::applyChanges()
{
    if (m_colorBn) {
        m_ann->style().setColor(m_colorBn->color());
    }
    if (m_opacity) {
        m_ann->style().setOpacity((double)m_opacity->value() / 100.0);
    }
}

QWidget *AnnotationWidget::createAppearanceWidget()
{
    QWidget *widget = new QWidget();
    QFormLayout *formlayout = new QFormLayout(widget);
    formlayout->setLabelAlignment(Qt::AlignRight);
    formlayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    createStyleWidget(formlayout);

    return widget;
}

void AnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    Q_UNUSED(formlayout);
}

void AnnotationWidget::addColorButton(QWidget *widget, QFormLayout *formlayout)
{
    m_colorBn = new KColorButton(widget);
    m_colorBn->setColor(m_ann->style().color());
    formlayout->addRow(i18n("&Color:"), m_colorBn);
    connect(m_colorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);
}

void AnnotationWidget::addOpacitySpinBox(QWidget *widget, QFormLayout *formlayout)
{
    m_opacity = new QSpinBox(widget);
    m_opacity->setRange(0, 100);
    m_opacity->setValue((int)(m_ann->style().opacity() * 100));
    KLocalization::setupSpinBoxFormatString(m_opacity, ki18nc("@label:spinbox Suffix for the opacity level, e.g. '80%'", "%v%"));
    formlayout->addRow(i18n("&Opacity:"), m_opacity);
    connect(m_opacity, &QSpinBox::valueChanged, this, &AnnotationWidget::dataChanged);
}

void AnnotationWidget::addVerticalSpacer(QFormLayout *formlayout)
{
    formlayout->addItem(new QSpacerItem(0, 5, QSizePolicy::Fixed, QSizePolicy::Fixed));
}

QWidget *AnnotationWidget::createExtraWidget()
{
    return nullptr;
}

TextAnnotationWidget::TextAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_textAnn = static_cast<Okular::TextAnnotation *>(ann);
}

void TextAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    if (m_textAnn->textType() == Okular::TextAnnotation::Linked) {
        createPopupNoteStyleUi(widget, formlayout);
    } else if (m_textAnn->textType() == Okular::TextAnnotation::InPlace) {
        if (isTypewriter()) {
            createTypewriterStyleUi(widget, formlayout);
        } else {
            createInlineNoteStyleUi(widget, formlayout);
        }
    }
}

void TextAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    if (m_textAnn->textType() == Okular::TextAnnotation::Linked) {
        Q_ASSERT(m_pixmapSelector);
        m_textAnn->setTextIcon(m_pixmapSelector->icon());
    } else if (m_textAnn->textType() == Okular::TextAnnotation::InPlace) {
        Q_ASSERT(m_pdfFontName);
        Q_ASSERT(m_pdfFontSize);
        m_textAnn->setTextFontName(m_pdfFontName->currentData().toString());
        m_textAnn->setTextFontPointSize(m_pdfFontSize->value());
        if (!isTypewriter()) {
            Q_ASSERT(m_textAlign && m_spinWidth && m_textColorBn && m_borderColorBn);
            m_textAnn->setInplaceAlignment(m_textAlign->currentIndex());
            m_textAnn->style().setWidth(m_spinWidth->value());
            m_textAnn->setTextColor(m_textColorBn->color());
            m_textAnn->setInplaceBorderColor(m_borderColorBn->color());
        } else {
            Q_ASSERT(m_textColorBn);
            m_textAnn->setTextColor(m_textColorBn->color());
        }
    }
}

void AnnotationWidget::setAnnotTypeEditable(bool editable)
{
    m_typeEditable = editable;
}

void TextAnnotationWidget::createPopupNoteStyleUi(QWidget *widget, QFormLayout *formlayout)
{
    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);
    addVerticalSpacer(formlayout);
    addPixmapSelector(widget, formlayout);
}

void TextAnnotationWidget::createInlineNoteStyleUi(QWidget *widget, QFormLayout *formlayout)
{
    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);
    addVerticalSpacer(formlayout);
    addFontRequester(widget, formlayout);
    addTextColorButton(widget, formlayout);
    addBorderColorButton(widget, formlayout);
    addTextAlignComboBox(widget, formlayout);
    addVerticalSpacer(formlayout);
    addWidthSpinBox(widget, formlayout);
}

void TextAnnotationWidget::createTypewriterStyleUi(QWidget *widget, QFormLayout *formlayout)
{
    addFontRequester(widget, formlayout);
    addTextColorButton(widget, formlayout);
}

void TextAnnotationWidget::addPixmapSelector(QWidget *widget, QFormLayout *formlayout)
{
    m_pixmapSelector = new PixmapPreviewSelector(widget);
    formlayout->addRow(i18n("Icon:"), m_pixmapSelector);
    m_pixmapSelector->addItem(i18n("Comment"), QStringLiteral("Comment"));
    m_pixmapSelector->addItem(i18n("Help"), QStringLiteral("Help"));
    m_pixmapSelector->addItem(i18n("Insert"), QStringLiteral("Insert"));
    m_pixmapSelector->addItem(i18n("Key"), QStringLiteral("Key"));
    m_pixmapSelector->addItem(i18n("New paragraph"), QStringLiteral("NewParagraph"));
    m_pixmapSelector->addItem(i18n("Note"), QStringLiteral("Note"));
    m_pixmapSelector->addItem(i18n("Paragraph"), QStringLiteral("Paragraph"));
    m_pixmapSelector->setIcon(m_textAnn->textIcon());
    connect(m_pixmapSelector, &PixmapPreviewSelector::iconChanged, this, &AnnotationWidget::dataChanged);
}

void TextAnnotationWidget::addFontRequester(QWidget *widget, QFormLayout *formlayout)
{
    m_pdfFontName = new QComboBox(widget);
    for (const QString &fontName : pdfBase14FontNames()) {
        m_pdfFontName->addItem(fontName, fontName);
    }
    const QString pdfFontName = normalizedPdfBase14FontName(m_textAnn->textFontName());
    const int pdfFontIndex = m_pdfFontName->findData(pdfFontName);
    m_pdfFontName->setCurrentIndex(pdfFontIndex >= 0 ? pdfFontIndex : m_pdfFontName->findData(QStringLiteral("Helvetica")));
    formlayout->addRow(i18n("PDF font:"), m_pdfFontName);

    m_pdfFontSize = new QDoubleSpinBox(widget);
    m_pdfFontSize->setRange(1.0, 200.0);
    m_pdfFontSize->setDecimals(1);
    m_pdfFontSize->setSingleStep(1.0);
    m_pdfFontSize->setValue(m_textAnn->textFontPointSize());
    formlayout->addRow(i18n("PDF font size:"), m_pdfFontSize);

    connect(m_pdfFontName, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AnnotationWidget::dataChanged);
    connect(m_pdfFontSize, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &AnnotationWidget::dataChanged);
}

void TextAnnotationWidget::addTextColorButton(QWidget *widget, QFormLayout *formlayout)
{
    m_textColorBn = new KColorButton(widget);
    m_textColorBn->setColor(m_textAnn->textColor());
    formlayout->addRow(i18n("Text &color:"), m_textColorBn);
    connect(m_textColorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);
}

void TextAnnotationWidget::addBorderColorButton(QWidget *widget, QFormLayout *formlayout)
{
    m_borderColorBn = new KColorButton(widget);
    QColor borderColor = m_textAnn->inplaceBorderColor();
    if (!borderColor.isValid()) {
        borderColor = m_textAnn->textColor().isValid() ? m_textAnn->textColor() : Qt::black;
    }
    m_borderColorBn->setColor(borderColor);
    formlayout->addRow(i18n("Border &color:"), m_borderColorBn);
    connect(m_borderColorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);
}

void TextAnnotationWidget::addTextAlignComboBox(QWidget *widget, QFormLayout *formlayout)
{
    m_textAlign = new KComboBox(widget);
    formlayout->addRow(i18n("&Align:"), m_textAlign);
    m_textAlign->addItem(i18n("Left"));
    m_textAlign->addItem(i18n("Center"));
    m_textAlign->addItem(i18n("Right"));
    m_textAlign->setCurrentIndex(m_textAnn->inplaceAlignment());
    connect(m_textAlign, &KComboBox::currentIndexChanged, this, &AnnotationWidget::dataChanged);
}

void TextAnnotationWidget::addWidthSpinBox(QWidget *widget, QFormLayout *formlayout)
{
    m_spinWidth = new QDoubleSpinBox(widget);
    formlayout->addRow(i18n("Border &width:"), m_spinWidth);
    m_spinWidth->setRange(0, 100);
    m_spinWidth->setValue(m_textAnn->style().width());
    m_spinWidth->setSingleStep(0.1);
    connect(m_spinWidth, &QDoubleSpinBox::valueChanged, this, &AnnotationWidget::dataChanged);
}

const QList<QPair<QString, QString>> &StampAnnotationWidget::defaultStamps()
{
    static const QList<QPair<QString, QString>> defaultStampsList = {{i18n("Approved"), QStringLiteral("Approved")},
                                                                     {i18n("As Is"), QStringLiteral("AsIs")},
                                                                     {i18n("Confidential"), QStringLiteral("Confidential")},
                                                                     {i18n("Departmental"), QStringLiteral("Departmental")},
                                                                     {i18n("Draft"), QStringLiteral("Draft")},
                                                                     {i18n("Experimental"), QStringLiteral("Experimental")},
                                                                     {i18n("Expired"), QStringLiteral("Expired")},
                                                                     {i18n("Final"), QStringLiteral("Final")},
                                                                     {i18n("For Comment"), QStringLiteral("ForComment")},
                                                                     {i18n("For Public Release"), QStringLiteral("ForPublicRelease")},
                                                                     {i18n("Not Approved"), QStringLiteral("NotApproved")},
                                                                     {i18n("Not For Public Release"), QStringLiteral("NotForPublicRelease")},
                                                                     {i18n("Sold"), QStringLiteral("Sold")},
                                                                     {i18n("Top Secret"), QStringLiteral("TopSecret")},
                                                                     {i18n("Bookmark"), QStringLiteral("bookmark-new")},
                                                                     {i18n("Information"), QStringLiteral("help-about")},
                                                                     {i18n("KDE"), QStringLiteral("kde")},
                                                                     {i18n("Okular"), QStringLiteral("okular")}};

    return defaultStampsList;
}

namespace
{
// Vulgar expects unquoted, comma-separated families and quotes them when
// generating CSS. Accept a pasted font-family value as well as plain names.
QString normalizedBodyFonts(QString text)
{
    QStringList families;
    for (QString name : text.replace(QChar(0xff0c), QLatin1Char(',')).split(QLatin1Char(','))) {
        name = name.trimmed();
        if (name.size() >= 2 && name.front() == name.back() && (name.front() == QLatin1Char('"') || name.front() == QLatin1Char('\''))) {
            name = name.mid(1, name.size() - 2).trimmed();
        }
        name.remove(QLatin1Char('"'));
        if (!name.isEmpty()) {
            families.append(name);
        }
    }
    const QString spaced = families.join(QStringLiteral(", "));
    return spaced.size() <= 200 ? spaced : families.join(QLatin1Char(','));
}

class BodyFontCompleter final : public QCompleter
{
public:
    explicit BodyFontCompleter(QLineEdit *edit)
        : QCompleter(QFontDatabase::families() + QStringList{QStringLiteral("serif"), QStringLiteral("sans-serif"), QStringLiteral("monospace"), QStringLiteral("system-ui")}, edit)
    {
        setCaseSensitivity(Qt::CaseInsensitive);
    }

    QStringList splitPath(const QString &path) const override
    {
        return {path.mid(lastSeparator(path) + 1).trimmed()};
    }

    QString pathFromIndex(const QModelIndex &index) const override
    {
        const QString prefix = completionPrefix();
        const auto separator = lastSeparator(prefix);
        const QString previous = separator < 0 ? QString() : prefix.left(separator + 1) + QLatin1Char(' ');
        return previous + QCompleter::pathFromIndex(index);
    }

private:
    static qsizetype lastSeparator(const QString &path)
    {
        return qMax(path.lastIndexOf(QLatin1Char(',')), path.lastIndexOf(QChar(0xff0c)));
    }
};
}

StampAnnotationWidget::StampAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_stampAnn = static_cast<Okular::StampAnnotation *>(ann);
}

void StampAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    addOpacitySpinBox(widget, formlayout);
    addVerticalSpacer(formlayout);

    if (m_stampAnn->isOkularLatex()) {
        const bool vulgar = GuiUtils::mathJaxSelected() || !m_stampAnn->latexEditorData().isEmpty();
        auto *tool = vulgar ? dynamic_cast<StampToolAnnotation *>(m_stampAnn) : nullptr;
        if (tool) {
            m_latexBodyFont = new QLineEdit(tool->latexBodyFont, widget);
            m_latexBodyFont->setObjectName(QStringLiteral("latexBodyFont"));
            m_latexBodyFont->setPlaceholderText(i18nc("@info:placeholder LaTeX tool", "System default"));
            m_latexBodyFont->setClearButtonEnabled(true);
            m_latexBodyFont->setMaxLength(200);
            m_latexBodyFont->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral(R"([^\x00-\x1f\x7f-\x9f\\]*)")), m_latexBodyFont));
            m_latexBodyFont->setCompleter(new BodyFontCompleter(m_latexBodyFont));
            formlayout->addRow(i18nc("@label:textbox LaTeX tool", "Body font:"), m_latexBodyFont);
            auto *hint = new QLabel(i18nc("@info LaTeX tool", "List fonts in order of preference, e.g. Times New Roman, SimSun, serif."), widget);
            hint->setWordWrap(true);
            formlayout->addRow(QString(), hint);
            connect(m_latexBodyFont, &QLineEdit::textChanged, this, &AnnotationWidget::dataChanged);
        }
        m_latexFontSize = new QDoubleSpinBox(widget);
        m_latexFontSize->setObjectName(QStringLiteral("latexFontSize"));
        m_latexFontSize->setRange(tool ? 1.0 : 0.0, 200.0);
        m_latexFontSize->setDecimals(1);
        m_latexFontSize->setSingleStep(1.0);
        m_latexFontSize->setSuffix(i18nc("@item:intext unit points", " pt"));
        if (!tool) {
            m_latexFontSize->setSpecialValueText(i18nc("@item:intext LaTeX font size", "From LaTeX source"));
        }
        m_latexFontSize->setValue(tool && m_stampAnn->latexFontSize() <= 0 ? 10.0 : m_stampAnn->latexFontSize());
        formlayout->addRow(i18n("&Font size:"), m_latexFontSize);
        connect(m_latexFontSize, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &AnnotationWidget::dataChanged);

        if (vulgar) {
            m_latexMathFont = new QComboBox(widget);
            m_latexMathFont->setObjectName(QStringLiteral("latexMathFont"));
            for (const auto &[id, name] : LatexNoteUtils::mathFonts()) {
                m_latexMathFont->addItem(name, id);
            }
            const QString font = tool ? tool->latexMathFont : LatexNoteUtils::mathFontForLatexAnnotation(m_stampAnn);
            m_initialMathFontIndex = qMax(0, m_latexMathFont->findData(font));
            m_latexMathFont->setCurrentIndex(m_initialMathFontIndex);
            formlayout->addRow(i18nc("@label:listbox LaTeX note", "Math font:"), m_latexMathFont);
            connect(m_latexMathFont, &QComboBox::currentIndexChanged, this, &AnnotationWidget::dataChanged);
        }

        if (tool) {
            m_latexLineSpacing = new QDoubleSpinBox(widget);
            m_latexLineSpacing->setObjectName(QStringLiteral("latexLineSpacing"));
            m_latexLineSpacing->setRange(0.5, 4.0);
            m_latexLineSpacing->setSingleStep(0.05);
            m_latexLineSpacing->setValue(tool->latexLineSpacing);
            m_latexLineSpacing->setSuffix(i18nc("@item:spinbox LaTeX tool, line spacing multiplier", " ×"));
            formlayout->addRow(i18nc("@label:spinbox LaTeX tool", "Line spacing:"), m_latexLineSpacing);
            connect(m_latexLineSpacing, &QDoubleSpinBox::valueChanged, this, &AnnotationWidget::dataChanged);
        }

        m_latexPadding = new QDoubleSpinBox(widget);
        m_latexPadding->setRange(0.0, 100.0);
        m_latexPadding->setDecimals(1);
        m_latexPadding->setSingleStep(0.5);
        m_latexPadding->setSuffix(i18nc("@item:intext unit points", " pt"));
        m_latexPadding->setValue(m_stampAnn->latexPadding());
        formlayout->addRow(i18n("&Padding:"), m_latexPadding);
        connect(m_latexPadding, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &AnnotationWidget::dataChanged);

        m_latexTextColorBn = new KColorButton(widget);
        QColor textColor = m_stampAnn->latexTextColor();
        if (!textColor.isValid() || textColor.alpha() == 0) {
            textColor = Qt::black;
        }
        m_latexTextColorBn->setColor(textColor);
        formlayout->addRow(i18n("Text &color:"), m_latexTextColorBn);
        connect(m_latexTextColorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);

        if (m_stampAnn->latexNoteType() != Okular::Annotation::LatexNotePlain) {
            m_latexFillColorBn = new KColorButton(widget);
            QColor fillColor = m_stampAnn->latexFillColor();
            if (!fillColor.isValid()) {
                fillColor = Qt::yellow;
            }
            m_latexFillColorBn->setAlphaChannelEnabled(true);
            m_latexFillColorBn->setColor(fillColor);
            formlayout->addRow(i18n("&Color:"), m_latexFillColorBn);
            connect(m_latexFillColorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);

            m_latexBorderColorBn = new KColorButton(widget);
            QColor borderColor = m_stampAnn->latexBorderColor();
            if (!borderColor.isValid()) {
                borderColor = textColor;
            }
            m_latexBorderColorBn->setAlphaChannelEnabled(true);
            m_latexBorderColorBn->setColor(borderColor);
            formlayout->addRow(i18n("Border &color:"), m_latexBorderColorBn);
            connect(m_latexBorderColorBn, &KColorButton::changed, this, &AnnotationWidget::dataChanged);

            m_latexBorderWidth = new QDoubleSpinBox(widget);
            m_latexBorderWidth->setObjectName(QStringLiteral("annotationBorderWidth"));
            m_latexBorderWidth->setRange(0.0, 100.0);
            m_latexBorderWidth->setDecimals(1);
            m_latexBorderWidth->setSingleStep(0.5);
            m_latexBorderWidth->setSuffix(i18nc("@item:intext unit points", " pt"));
            m_latexBorderWidth->setValue(m_stampAnn->style().width());
            formlayout->addRow(i18n("Border &width:"), m_latexBorderWidth);
            connect(m_latexBorderWidth, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &AnnotationWidget::dataChanged);
        }
        return;
    }

    m_pixmapSelector = new PixmapPreviewSelector(widget, PixmapPreviewSelector::Below);
    formlayout->addRow(i18n("Stamp symbol:"), m_pixmapSelector);
    m_pixmapSelector->setEditable(true);

    for (const QPair<QString, QString> &pair : defaultStamps()) {
        m_pixmapSelector->addItem(pair.first, pair.second);
    }

    m_pixmapSelector->setIcon(m_stampAnn->stampImagePath().isEmpty() ? m_stampAnn->stampIconName() : m_stampAnn->stampImagePath());
    m_pixmapSelector->setPreviewSize(64);

    connect(m_pixmapSelector, &PixmapPreviewSelector::iconChanged, this, &AnnotationWidget::dataChanged);
}

void StampAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();

    if (m_stampAnn->isOkularLatex()) {
        if (m_latexBodyFont) {
            auto *tool = static_cast<StampToolAnnotation *>(m_stampAnn);
            tool->latexBodyFont = normalizedBodyFonts(m_latexBodyFont->text());
            tool->latexMathFont = m_latexMathFont->currentData().toString();
            tool->latexLineSpacing = m_latexLineSpacing->value();
        } else if (m_latexMathFont && m_initialMathFontIndex != m_latexMathFont->currentIndex()) {
            if (LatexNoteUtils::setMathFontForLatexAnnotation(m_stampAnn, m_latexMathFont->currentData().toString())) {
                m_initialMathFontIndex = m_latexMathFont->currentIndex();
            } else {
                m_latexMathFont->setCurrentIndex(m_initialMathFontIndex);
                KMessageBox::error(m_latexMathFont, i18n("Could not save the math font. The note kept its original font."));
            }
        }
        if (m_latexFontSize) {
            m_stampAnn->setLatexFontSize(m_latexFontSize->value());
        }
        if (m_latexPadding) {
            m_stampAnn->setLatexPadding(m_latexPadding->value());
        }
        if (m_latexTextColorBn) {
            m_stampAnn->setLatexTextColor(m_latexTextColorBn->color());
            m_stampAnn->style().setColor(m_latexTextColorBn->color());
        }
        if (m_latexFillColorBn) {
            m_stampAnn->setLatexFillColor(m_latexFillColorBn->color());
        } else {
            m_stampAnn->setLatexFillColor(Qt::transparent);
        }
        if (m_latexBorderColorBn) {
            m_stampAnn->setLatexBorderColor(m_latexBorderColorBn->color());
        } else {
            m_stampAnn->setLatexBorderColor(Qt::transparent);
        }
        if (m_latexBorderWidth) {
            m_stampAnn->style().setWidth(m_latexBorderWidth->value());
        }
        return;
    }

    const QString selectedIcon = m_pixmapSelector->icon();
    const QFileInfo selectedFile(selectedIcon);
    if (selectedFile.exists() && selectedFile.isFile()) {
        m_stampAnn->setStampIconName(QStringLiteral("Image"));
        m_stampAnn->setStampImagePath(selectedIcon);
    } else {
        m_stampAnn->setStampIconName(selectedIcon);
        m_stampAnn->setStampImagePath(QString());
    }
}

LineAnnotationWidget::LineAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_lineAnn = static_cast<Okular::LineAnnotation *>(ann);
    if (m_lineAnn->linePoints().count() == 2) {
        m_lineType = 0; // line
    } else if (m_lineAnn->lineClosed()) {
        m_lineType = 1; // polygon
    } else {
        m_lineType = 2; // polyline
    }
}

void LineAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);

    m_spinSize = new QDoubleSpinBox(widget);
    m_spinSize->setRange(1, 100);
    m_spinSize->setValue(m_lineAnn->style().width());

    connect(m_spinSize, &QDoubleSpinBox::valueChanged, this, &LineAnnotationWidget::dataChanged);

    // Straight line
    if (m_lineType == 0) {
        addVerticalSpacer(formlayout);
        formlayout->addRow(i18n("&Width:"), m_spinSize);

        // Line Term Styles
        addVerticalSpacer(formlayout);
        m_startStyleCombo = new QComboBox(widget);
        formlayout->addRow(i18n("Line start:"), m_startStyleCombo);
        m_endStyleCombo = new QComboBox(widget);
        formlayout->addRow(i18n("Line end:"), m_endStyleCombo);
        // FIXME: Where does the tooltip goes??

        const QList<QPair<Okular::LineAnnotation::TermStyle, QString>> termStyles {{Okular::LineAnnotation::Square, i18n("Square")},
                                                                                   {Okular::LineAnnotation::Circle, i18n("Circle")},
                                                                                   {Okular::LineAnnotation::Diamond, i18n("Diamond")},
                                                                                   {Okular::LineAnnotation::OpenArrow, i18n("Open Arrow")},
                                                                                   {Okular::LineAnnotation::ClosedArrow, i18n("Closed Arrow")},
                                                                                   {Okular::LineAnnotation::None, i18n("None")},
                                                                                   {Okular::LineAnnotation::Butt, i18n("Butt")},
                                                                                   {Okular::LineAnnotation::ROpenArrow, i18n("Right Open Arrow")},
                                                                                   {Okular::LineAnnotation::RClosedArrow, i18n("Right Closed Arrow")},
                                                                                   {Okular::LineAnnotation::Slash, i18n("Slash")}};
        for (const auto &item : termStyles) {
            const QIcon icon = endStyleIcon(item.first, QGuiApplication::palette().color(QPalette::WindowText));
            m_startStyleCombo->addItem(icon, item.second);
            m_endStyleCombo->addItem(icon, item.second);
        }

        m_startStyleCombo->setCurrentIndex(m_lineAnn->lineStartStyle());
        m_endStyleCombo->setCurrentIndex(m_lineAnn->lineEndStyle());

        // Leaders lengths
        addVerticalSpacer(formlayout);
        m_spinLL = new QDoubleSpinBox(widget);
        formlayout->addRow(i18n("Leader line length:"), m_spinLL);
        m_spinLLE = new QDoubleSpinBox(widget);
        formlayout->addRow(i18n("Leader line extensions length:"), m_spinLLE);

        m_spinLL->setRange(-500, 500);
        m_spinLL->setValue(m_lineAnn->lineLeadingForwardPoint());
        m_spinLLE->setRange(0, 500);
        m_spinLLE->setValue(m_lineAnn->lineLeadingBackwardPoint());

        connect(m_startStyleCombo, &QComboBox::currentIndexChanged, this, &LineAnnotationWidget::dataChanged);
        connect(m_endStyleCombo, &QComboBox::currentIndexChanged, this, &LineAnnotationWidget::dataChanged);
        connect(m_spinLL, &QDoubleSpinBox::valueChanged, this, &LineAnnotationWidget::dataChanged);
        connect(m_spinLLE, &QDoubleSpinBox::valueChanged, this, &LineAnnotationWidget::dataChanged);
    } else if (m_lineType == 1) // Polygon
    {
        QHBoxLayout *colorlay = new QHBoxLayout();
        m_useColor = new QCheckBox(i18n("Enabled"), widget);
        colorlay->addWidget(m_useColor);
        m_innerColor = new KColorButton(widget);
        colorlay->addWidget(m_innerColor);
        formlayout->addRow(i18n("Shape fill:"), colorlay);

        m_innerColor->setColor(m_lineAnn->lineInnerColor());
        if (m_lineAnn->lineInnerColor().isValid()) {
            m_useColor->setChecked(true);
        } else {
            m_innerColor->setEnabled(false);
        }

        addVerticalSpacer(formlayout);
        formlayout->addRow(i18n("&Width:"), m_spinSize);

        connect(m_innerColor, &KColorButton::changed, this, &AnnotationWidget::dataChanged);
        connect(m_useColor, &QAbstractButton::toggled, this, &AnnotationWidget::dataChanged);
        connect(m_useColor, &QCheckBox::toggled, m_innerColor, &KColorButton::setEnabled);
    }
}

void LineAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    if (m_lineType == 0) {
        Q_ASSERT(m_spinLL && m_spinLLE && m_startStyleCombo && m_endStyleCombo);
        m_lineAnn->setLineLeadingForwardPoint(m_spinLL->value());
        m_lineAnn->setLineLeadingBackwardPoint(m_spinLLE->value());
        m_lineAnn->setLineStartStyle((Okular::LineAnnotation::TermStyle)m_startStyleCombo->currentIndex());
        m_lineAnn->setLineEndStyle((Okular::LineAnnotation::TermStyle)m_endStyleCombo->currentIndex());
    } else if (m_lineType == 1) {
        Q_ASSERT(m_useColor && m_innerColor);
        if (!m_useColor->isChecked()) {
            m_lineAnn->setLineInnerColor(QColor());
        } else {
            m_lineAnn->setLineInnerColor(m_innerColor->color());
        }
    }
    Q_ASSERT(m_spinSize);
    m_lineAnn->style().setWidth(m_spinSize->value());
}

QIcon LineAnnotationWidget::endStyleIcon(Okular::LineAnnotation::TermStyle endStyle, const QColor &lineColor)
{
    const int iconSize {48};
    QImage image {iconSize, iconSize, QImage::Format_ARGB32};
    image.fill(qRgba(0, 0, 0, 0));
    Okular::LineAnnotation prototype;
    prototype.setLinePoints({{0, 0.5}, {0.65, 0.5}});
    prototype.setLineStartStyle(Okular::LineAnnotation::TermStyle::None);
    prototype.setLineEndStyle(endStyle);
    prototype.style().setWidth(4);
    prototype.style().setColor(lineColor);
    prototype.style().setLineStyle(Okular::Annotation::LineStyle::Solid);
    prototype.setBoundingRectangle({0, 0, 1, 1});
    LineAnnotPainter linepainter {&prototype, QSize {iconSize, iconSize}, 1, QTransform()};
    linepainter.draw(image);
    return QIcon(QPixmap::fromImage(image));
}

InkAnnotationWidget::InkAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_inkAnn = static_cast<Okular::InkAnnotation *>(ann);
}

void InkAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);

    addVerticalSpacer(formlayout);

    m_spinSize = new QDoubleSpinBox(widget);
    formlayout->addRow(i18n("&Width:"), m_spinSize);

    m_spinSize->setRange(1, 100);
    m_spinSize->setValue(m_inkAnn->style().width());

    connect(m_spinSize, &QDoubleSpinBox::valueChanged, this, &AnnotationWidget::dataChanged);
}

void InkAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    m_inkAnn->style().setWidth(m_spinSize->value());
}

HighlightAnnotationWidget::HighlightAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_hlAnn = static_cast<Okular::HighlightAnnotation *>(ann);
}

void HighlightAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    m_typeCombo = new KComboBox(widget);
    m_typeCombo->setVisible(m_typeEditable);
    if (m_typeEditable) {
        formlayout->addRow(i18n("Type:"), m_typeCombo);
    }
    m_typeCombo->addItem(i18n("Highlight"));
    m_typeCombo->addItem(i18n("Squiggle"));
    m_typeCombo->addItem(i18n("Underline"));
    m_typeCombo->addItem(i18n("Strike out"));
    m_typeCombo->setCurrentIndex(m_hlAnn->highlightType());

    addVerticalSpacer(formlayout);
    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);

    connect(m_typeCombo, &KComboBox::currentIndexChanged, this, &AnnotationWidget::dataChanged);
}

void HighlightAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    m_hlAnn->setHighlightType((Okular::HighlightAnnotation::HighlightType)m_typeCombo->currentIndex());
}

GeomAnnotationWidget::GeomAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
{
    m_geomAnn = static_cast<Okular::GeomAnnotation *>(ann);
}

void GeomAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    m_typeCombo = new KComboBox(widget);
    m_typeCombo->setVisible(m_typeEditable);
    if (m_typeEditable) {
        formlayout->addRow(i18n("Type:"), m_typeCombo);
    }
    addVerticalSpacer(formlayout);
    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);
    QHBoxLayout *colorlay = new QHBoxLayout();
    m_useColor = new QCheckBox(i18n("Enabled"), widget);
    colorlay->addWidget(m_useColor);
    m_innerColor = new KColorButton(widget);
    colorlay->addWidget(m_innerColor);
    formlayout->addRow(i18n("Shape fill:"), colorlay);
    addVerticalSpacer(formlayout);
    m_spinSize = new QDoubleSpinBox(widget);
    formlayout->addRow(i18n("&Width:"), m_spinSize);

    m_typeCombo->addItem(i18n("Rectangle"));
    m_typeCombo->addItem(i18n("Ellipse"));
    m_typeCombo->setCurrentIndex(m_geomAnn->geometricalType());
    m_innerColor->setColor(m_geomAnn->geometricalInnerColor());
    if (m_geomAnn->geometricalInnerColor().isValid()) {
        m_useColor->setChecked(true);
    } else {
        m_innerColor->setEnabled(false);
    }
    m_spinSize->setRange(0, 100);
    m_spinSize->setValue(m_geomAnn->style().width());

    connect(m_typeCombo, &KComboBox::currentIndexChanged, this, &AnnotationWidget::dataChanged);
    connect(m_innerColor, &KColorButton::changed, this, &AnnotationWidget::dataChanged);
    connect(m_useColor, &QAbstractButton::toggled, this, &AnnotationWidget::dataChanged);
    connect(m_useColor, &QCheckBox::toggled, m_innerColor, &KColorButton::setEnabled);
    connect(m_spinSize, &QDoubleSpinBox::valueChanged, this, &AnnotationWidget::dataChanged);
}

void GeomAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    m_geomAnn->setGeometricalType((Okular::GeomAnnotation::GeomType)m_typeCombo->currentIndex());
    if (!m_useColor->isChecked()) {
        m_geomAnn->setGeometricalInnerColor(QColor());
    } else {
        m_geomAnn->setGeometricalInnerColor(m_innerColor->color());
    }
    m_geomAnn->style().setWidth(m_spinSize->value());
}

FileAttachmentAnnotationWidget::FileAttachmentAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
    , m_pixmapSelector(nullptr)
{
    m_attachAnn = static_cast<Okular::FileAttachmentAnnotation *>(ann);
}

void FileAttachmentAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    addOpacitySpinBox(widget, formlayout);

    m_pixmapSelector = new PixmapPreviewSelector(widget);
    formlayout->addRow(i18n("File attachment symbol:"), m_pixmapSelector);
    m_pixmapSelector->setEditable(true);

    m_pixmapSelector->addItem(i18nc("Symbol for file attachment annotations", "Graph"), QStringLiteral("graph"));
    m_pixmapSelector->addItem(i18nc("Symbol for file attachment annotations", "Push Pin"), QStringLiteral("pushpin"));
    m_pixmapSelector->addItem(i18nc("Symbol for file attachment annotations", "Paperclip"), QStringLiteral("paperclip"));
    m_pixmapSelector->addItem(i18nc("Symbol for file attachment annotations", "Tag"), QStringLiteral("tag"));
    m_pixmapSelector->setIcon(m_attachAnn->fileIconName());

    connect(m_pixmapSelector, &PixmapPreviewSelector::iconChanged, this, &AnnotationWidget::dataChanged);
}

QWidget *FileAttachmentAnnotationWidget::createExtraWidget()
{
    QWidget *widget = new QWidget();
    widget->setWindowTitle(i18nc("'File' as normal file, that can be opened, saved, etc..", "File"));

    Okular::EmbeddedFile *ef = m_attachAnn->embeddedFile();
    const int size = ef->size();
    const QString sizeString = size <= 0 ? i18nc("Not available size", "N/A") : KFormat().formatByteSize(size);
    const QString descString = ef->description().isEmpty() ? i18n("No description available.") : ef->description();

    QHBoxLayout *mainLay = new QHBoxLayout(widget);
    QFormLayout *lay = new QFormLayout();
    mainLay->addLayout(lay);

    QLabel *tmplabel = new QLabel(ef->name(), widget);
    tmplabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addRow(i18n("Name:"), tmplabel);

    tmplabel = new QLabel(sizeString, widget);
    tmplabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addRow(i18n("&Width:"), tmplabel);

    tmplabel = new QLabel(widget);
    tmplabel->setTextFormat(Qt::PlainText);
    tmplabel->setWordWrap(true);
    tmplabel->setText(descString);
    tmplabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addRow(i18n("Description:"), tmplabel);

    QMimeDatabase db;
    QMimeType mime = db.mimeTypeForFile(ef->name(), QMimeDatabase::MatchExtension);
    if (mime.isValid()) {
        tmplabel = new QLabel(widget);
        tmplabel->setPixmap(QIcon::fromTheme(mime.iconName()).pixmap(FILEATTACH_ICONSIZE, FILEATTACH_ICONSIZE));
        tmplabel->setFixedSize(FILEATTACH_ICONSIZE, FILEATTACH_ICONSIZE);
        QVBoxLayout *tmpLayout = new QVBoxLayout(widget);
        tmpLayout->setAlignment(Qt::AlignTop);
        mainLay->addLayout(tmpLayout);
        tmpLayout->addWidget(tmplabel);
    }

    return widget;
}

void FileAttachmentAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    m_attachAnn->setFileIconName(m_pixmapSelector->icon());
}

static QString caretSymbolToIcon(Okular::CaretAnnotation::CaretSymbol symbol)
{
    switch (symbol) {
    case Okular::CaretAnnotation::None:
        return QStringLiteral("caret-none");
    case Okular::CaretAnnotation::P:
        return QStringLiteral("caret-p");
    }
    return QString();
}

static Okular::CaretAnnotation::CaretSymbol caretSymbolFromIcon(const QString &icon)
{
    if (icon == QLatin1String("caret-none")) {
        return Okular::CaretAnnotation::None;
    } else if (icon == QLatin1String("caret-p")) {
        return Okular::CaretAnnotation::P;
    }
    return Okular::CaretAnnotation::None;
}

CaretAnnotationWidget::CaretAnnotationWidget(Okular::Annotation *ann)
    : AnnotationWidget(ann)
    , m_pixmapSelector(nullptr)
{
    m_caretAnn = static_cast<Okular::CaretAnnotation *>(ann);
}

void CaretAnnotationWidget::createStyleWidget(QFormLayout *formlayout)
{
    QWidget *widget = qobject_cast<QWidget *>(formlayout->parent());

    addColorButton(widget, formlayout);
    addOpacitySpinBox(widget, formlayout);

    m_pixmapSelector = new PixmapPreviewSelector(widget);
    formlayout->addRow(i18n("Caret symbol:"), m_pixmapSelector);

    m_pixmapSelector->addItem(i18nc("Symbol for caret annotations", "None"), QStringLiteral("caret-none"));
    m_pixmapSelector->addItem(i18nc("Symbol for caret annotations", "P"), QStringLiteral("caret-p"));
    m_pixmapSelector->setIcon(caretSymbolToIcon(m_caretAnn->caretSymbol()));

    connect(m_pixmapSelector, &PixmapPreviewSelector::iconChanged, this, &AnnotationWidget::dataChanged);
}

void CaretAnnotationWidget::applyChanges()
{
    AnnotationWidget::applyChanges();
    m_caretAnn->setCaretSymbol(caretSymbolFromIcon(m_pixmapSelector->icon()));
}

#include "moc_annotationwidgets.cpp"
