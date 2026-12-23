/*
    SPDX-FileCopyrightText: 2019 Simone Gaiarin <simgunz@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "annotationactionhandler.h"
#include "core/document.h"

// qt includes
#include <QActionGroup>
#include <QApplication>
#include <QBitmap>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDomDocument>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QHash>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointer>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QTemporaryDir>
#include <QUuid>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

// kde includes
#include <KActionCollection>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSelectAction>
#include <kwidgetsaddons_version.h>
#include <KToolBar>

// local includes
#include "actionbar.h"
#include "annotationwidgets.h"
#include "core/annotations.h"
#include "core/utils.h"
#include "gui/guiutils.h"
#include "latex/mathjaxbackend.h"
#include "latexnoteutils.h"
#include "pageview.h"
#include "pageviewannotator.h"
#include "settings.h"
#include "templatenoteutils.h"
#include "toggleactionmenu.h"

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

class AnnotationActionHandlerPrivate
{
public:
    enum class AnnotationColor { Color, InnerColor, TextColor };
    struct BuiltinToolSpec {
        QString type;
        QString name;
    };
    static const QList<QPair<KLocalizedString, QColor>> defaultColors;
    static const QList<double> widthStandardValues;
    static const QList<double> opacityStandardValues;

    explicit AnnotationActionHandlerPrivate(AnnotationActionHandler *qq)
        : q(qq)
        , annotator(nullptr)
        , agTools(nullptr)
        , agLastAction(nullptr)
        , aQuickTools(nullptr)
        , aQuickToolsBar(nullptr)
        , aGeomShapes(nullptr)
        , aStamp(nullptr)
        , aSelectCustomStamp(nullptr)
        , aAddLatexNote(nullptr)
        , aAddLatexInlineNote(nullptr)
        , aAddLatexCallout(nullptr)
        , aAddOrderedCallout(nullptr)
        , aNumberedCalloutFormat(nullptr)
        , aRenumberCallouts(nullptr)
        , aExportNumberedCallouts(nullptr)
        , aAddTemplateNote(nullptr)
        , aAddToQuickTools(nullptr)
        , aConstrainRatioAndAngle(nullptr)
        , aWidth(nullptr)
        , aColor(nullptr)
        , aInnerColor(nullptr)
        , aTextColor(nullptr)
        , aOpacity(nullptr)
        , aFont(nullptr)
        , aAdvancedSettings(nullptr)
        , aCustomStamp(nullptr)
        , aCustomWidth(nullptr)
        , aCustomOpacity(nullptr)
        , currentColor(QColor())
        , currentInnerColor(QColor())
        , currentTextColor(QColor())
        , currentFont(QFont())
        , currentFontName(QStringLiteral("Helvetica"))
        , currentFontPointSize(10.0)
        , currentUsesCustomFont(false)
        , currentWidth(-1)
        , selectedBuiltinTool(-1)
        , textToolsEnabled(false)
    {
    }

    QAction *selectActionItem(KSelectAction *aList, QAction *aCustomCurrent, double value, const QList<double> &defaultValues, const QIcon &icon, const QString &label);

    /**
     * @short Adds a custom stamp annotation action to the stamp list when the stamp is not a default stamp
     *
     * When @p stampIconName cannot be found among the default stamps, this method creates a new action
     * for the custom stamp annotation and adds it to the stamp action combo box.
     * If a custom action is already present in the list, it is removed before adding the new custom action.
     * If @p stampIconName matches a default stamp, any existing custom stamp annotation action is removed.
     */
    void maybeUpdateCustomStampAction(const QString &stampIconName);
    void parseTool(int toolId);

    void updateConfigActions(const QString &annotType = QLatin1String(""));
    void populateQuickAnnotations();
    KSelectAction *colorPickerAction(AnnotationColor colorType);
    bool applyTextMarkupToTextSelection(QAction *action);

    QIcon toolIcon(const QString &type, const QString &name = QString()) const;
    QIcon strokeColorIcon(const QColor &color, bool textColorIcon = false) const;
    QIcon fillColorIcon(const QColor &color) const;
    QIcon mengsheeIcon(const QString &fileName) const;
    const QIcon widthIcon(double width);
    const QIcon stampIcon(const QString &stampIconName);

    void addBuiltinToolAction(QAction *action, const QString &type, const QString &name = QString());
    void selectTool(int toolId);
    void selectTool(const BuiltinToolSpec &toolSpec);
    void slotStampToolSelected(const QString &stamp);
    void slotSelectCustomStamp();
    void slotAddLatexNote(bool boxed = false, bool callout = false, bool ordered = false);
    void slotNumberedCalloutFormat();
    void slotAddTemplateNote();
    void slotQuickToolSelected(int favToolId);
    void slotSetColor(AnnotationColor colorType, const QColor &color = QColor());
    void slotSelectAnnotationFont();
    bool isQuickToolAction(QAction *aTool);
    bool isQuickToolStamp(int toolId);
    AnnotationActionHandler *q;

    PageViewAnnotator *annotator;

    QList<QAction *> quickTools;
    QList<QAction *> textTools;
    QList<QAction *> textQuickTools;
    QActionGroup *agTools;
    QHash<QAction *, BuiltinToolSpec> builtinToolForAction;
    QHash<QAction *, int> quickToolForAction;
    QAction *agLastAction;

    ToggleActionMenu *aQuickTools;
    ActionBar *aQuickToolsBar;
    ToggleActionMenu *aGeomShapes;
    ToggleActionMenu *aStamp;
    QAction *aSelectCustomStamp;
    QAction *aAddLatexNote;
    QAction *aAddLatexInlineNote;
    QAction *aAddLatexCallout;
    QAction *aAddOrderedCallout;
    QAction *aNumberedCalloutFormat;
    QAction *aRenumberCallouts;
    QAction *aExportNumberedCallouts;
    QAction *aAddTemplateNote;
    QAction *aAddToQuickTools;
    KToggleAction *aConstrainRatioAndAngle;
    KSelectAction *aWidth;
    KSelectAction *aColor;
    KSelectAction *aInnerColor;
    KSelectAction *aTextColor;
    KSelectAction *aOpacity;
    QAction *aFont;
    QAction *aAdvancedSettings;
    QAction *aCustomStamp;
    QAction *aCustomWidth;
    QAction *aCustomOpacity;

    QColor currentColor;
    QColor currentInnerColor;
    QColor currentTextColor;
    QFont currentFont;
    QString currentFontName;
    double currentFontPointSize;
    bool currentUsesCustomFont;
    double currentWidth;

    int selectedBuiltinTool;
    bool textToolsEnabled;
};

const QList<QPair<KLocalizedString, QColor>> AnnotationActionHandlerPrivate::defaultColors = {{ki18nc("@item:inlistbox Color name", "Red"), Qt::red},
                                                                                              {ki18nc("@item:inlistbox Color name", "Orange"), QColor(255, 85, 0)},
                                                                                              {ki18nc("@item:inlistbox Color name", "Yellow"), Qt::yellow},
                                                                                              {ki18nc("@item:inlistbox Color name", "Green"), Qt::green},
                                                                                              {ki18nc("@item:inlistbox Color name", "Cyan"), Qt::cyan},
                                                                                              {ki18nc("@item:inlistbox Color name", "Blue"), Qt::blue},
                                                                                              {ki18nc("@item:inlistbox Color name", "Magenta"), Qt::magenta},
                                                                                              {ki18nc("@item:inlistbox Color name", "White"), Qt::white},
                                                                                              {ki18nc("@item:inlistbox Color name", "Gray"), Qt::gray},
                                                                                              {ki18nc("@item:inlistbox Color name", "Black"), Qt::black}

};

const QList<double> AnnotationActionHandlerPrivate::widthStandardValues = {1, 1.5, 2, 2.5, 3, 3.5, 4, 4.5, 5};

const QList<double> AnnotationActionHandlerPrivate::opacityStandardValues = {0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0};

static bool isTextMarkupToolType(const QString &type)
{
    return type == QLatin1String("highlight") || type == QLatin1String("underline") || type == QLatin1String("squiggly") || type == QLatin1String("strikeout");
}

QIcon AnnotationActionHandlerPrivate::toolIcon(const QString &type, const QString &name) const
{
    for (int toolId = 1;; ++toolId) {
        const QDomElement toolElement = annotator->builtinTool(toolId);
        if (toolElement.isNull()) {
            break;
        }
        if (toolElement.attribute(QStringLiteral("type")) == type && (name.isEmpty() || toolElement.attribute(QStringLiteral("name")) == name)) {
            return QIcon(PageViewAnnotator::makeToolPixmap(toolElement));
        }
    }
    return QIcon::fromTheme(QStringLiteral("draw-freehand"));
}

QIcon AnnotationActionHandlerPrivate::strokeColorIcon(const QColor &color, bool textColorIcon) const
{
    QPixmap pixmap(32 * qApp->devicePixelRatio(), 32 * qApp->devicePixelRatio());
    pixmap.setDevicePixelRatio(qApp->devicePixelRatio());
    pixmap.fill(Qt::transparent);

    const QColor previewColor = color.isValid() ? color : QColor(110, 110, 110);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    if (textColorIcon) {
        QFont font = qApp->font();
        font.setBold(true);
        font.setPointSize(18);
        p.setFont(font);
        p.setPen(previewColor);
        p.drawText(QRectF(0, 2, 32, 22), Qt::AlignCenter, QStringLiteral("T"));
        p.setPen(QPen(previewColor, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(9, 27), QPointF(23, 27));
    } else {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(previewColor, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRoundedRect(QRectF(7, 8, 18, 16), 2, 2);
        p.drawLine(QPointF(7, 27), QPointF(25, 27));
    }
    return QIcon(pixmap);
}

QIcon AnnotationActionHandlerPrivate::fillColorIcon(const QColor &color) const
{
    QPixmap pixmap(32 * qApp->devicePixelRatio(), 32 * qApp->devicePixelRatio());
    pixmap.setDevicePixelRatio(qApp->devicePixelRatio());
    pixmap.fill(Qt::transparent);

    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF swatch(7, 7, 18, 18);
    if (!color.isValid() || color.alpha() == 0) {
        const QColor light(230, 230, 230);
        const QColor dark(170, 170, 170);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 3; ++x) {
                p.fillRect(QRectF(swatch.left() + x * 6, swatch.top() + y * 6, 6, 6), ((x + y) % 2 == 0) ? light : dark);
            }
        }
    } else {
        p.fillRect(swatch, color);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(80, 80, 80), 1.4));
    p.drawRoundedRect(swatch, 2, 2);
    return QIcon(pixmap);
}

QIcon AnnotationActionHandlerPrivate::mengsheeIcon(const QString &fileName) const
{
    const QString iconPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("mengshee/pics/") + fileName);
    return iconPath.isEmpty() ? QIcon() : QIcon(iconPath);
}

QAction *AnnotationActionHandlerPrivate::selectActionItem(KSelectAction *aList, QAction *aCustomCurrent, double value, const QList<double> &defaultValues, const QIcon &icon, const QString &label)
{
    if (aCustomCurrent) {
        aList->removeAction(aCustomCurrent);
        delete aCustomCurrent;
    }
    QAction *aCustom = nullptr;
    const int defaultValueIdx = defaultValues.indexOf(value);
    if (defaultValueIdx >= 0) {
        aList->setCurrentItem(defaultValueIdx);
    } else {
        aCustom = new KToggleAction(icon, label, q);
        const int aBeforeIdx = std::lower_bound(defaultValues.begin(), defaultValues.end(), value) - defaultValues.begin();
        QAction *aBefore = aBeforeIdx < defaultValues.size() ? aList->actions().at(aBeforeIdx) : nullptr;
        aList->insertAction(aBefore, aCustom);
        aList->setCurrentAction(aCustom);
    }
    return aCustom;
}

void AnnotationActionHandlerPrivate::maybeUpdateCustomStampAction(const QString &stampIconName)
{
    const auto defaultStamps = StampAnnotationWidget::defaultStamps();
    auto it = std::find_if(defaultStamps.begin(), defaultStamps.end(), [&stampIconName](const QPair<QString, QString> &element) { return element.second == stampIconName; });
    bool defaultStamp = it != defaultStamps.end();

    if (aCustomStamp && aCustomStamp->data().toString() == stampIconName) {
        agLastAction = aCustomStamp;
        aStamp->setDefaultAction(aCustomStamp);
        aCustomStamp->setChecked(true);
        return;
    }

    if (aCustomStamp) {
        aStamp->removeAction(aCustomStamp);
        agTools->removeAction(aCustomStamp);
        delete aCustomStamp;
        aCustomStamp = nullptr;
    }
    if (!defaultStamp) {
        QFileInfo info(stampIconName);
        QString stampActionName = info.fileName();
        aCustomStamp = new KToggleAction(stampIcon(stampIconName), stampActionName, q);
        aCustomStamp->setData(stampIconName);
        if (aSelectCustomStamp) {
            aStamp->insertAction(aSelectCustomStamp, aCustomStamp);
        } else {
            aStamp->addAction(aCustomStamp);
        }
        aStamp->setDefaultAction(aCustomStamp);
        agTools->addAction(aCustomStamp);
        agLastAction = aCustomStamp;
        aCustomStamp->setChecked(true);
        QObject::connect(aCustomStamp, &QAction::toggled, q, [this, stampIconName](bool checked) {
            if (checked) {
                slotStampToolSelected(stampIconName);
            }
        });
    }
}

void AnnotationActionHandlerPrivate::parseTool(int toolId)
{
    if (toolId == -1) {
        updateConfigActions();
        return;
    }

    QDomElement toolElement = annotator->activeTool();
    if (toolElement.isNull())
        toolElement = annotator->builtinTool(toolId);
    QString annotType = toolElement.attribute(QStringLiteral("type"));
    QDomElement engineElement = toolElement.firstChildElement(QStringLiteral("engine"));
    QDomElement annElement = engineElement.firstChildElement(QStringLiteral("annotation"));
    const bool latexStamp = annotType == QLatin1String("stamp") && annElement.attribute(QStringLiteral("okularLatex")).toInt() != 0;
    if (latexStamp) {
        const QString latexVariant = annElement.attribute(QStringLiteral("latexVariant"));
        if (latexVariant == QLatin1String("callout")) {
            annotType = QStringLiteral("note-callout");
        } else if (latexVariant == QLatin1String("inline")) {
            annotType = QStringLiteral("note-inline");
        } else if (latexVariant == QLatin1String("note")) {
            annotType = QStringLiteral("typewriter");
        } else {
            annotType = annElement.attribute(QStringLiteral("latexCallout")).toInt() != 0 ? QStringLiteral("note-callout")
                                                                                         : (annElement.attribute(QStringLiteral("latexBoxed")).toInt() != 0 ? QStringLiteral("note-inline") : QStringLiteral("typewriter"));
        }
    }

    QColor color, innerColor, textColor, borderColor, engineColor;
    if (engineElement.hasAttribute(QStringLiteral("color"))) {
        engineColor = QColor(engineElement.attribute(QStringLiteral("color")));
    }
    if (annElement.hasAttribute(QStringLiteral("color"))) {
        color = QColor(annElement.attribute(QStringLiteral("color")));
    }
    if (annElement.hasAttribute(QStringLiteral("innerColor"))) {
        innerColor = QColor(annElement.attribute(QStringLiteral("innerColor")));
    }
    if (annElement.hasAttribute(QStringLiteral("textColor"))) {
        textColor = QColor(annElement.attribute(QStringLiteral("textColor")));
    }
    if (annElement.hasAttribute(QStringLiteral("borderColor"))) {
        borderColor = QColor(annElement.attribute(QStringLiteral("borderColor")));
    }
    if (annotType == QStringLiteral("note-inline") || annotType == QStringLiteral("note-callout")) {
        currentColor = borderColor.isValid() ? borderColor : (textColor.isValid() ? textColor : engineColor);
        currentInnerColor = color;
        currentTextColor = textColor.isValid() ? textColor : Qt::black;
    } else if (annotType == QStringLiteral("typewriter")) {
        currentColor = textColor;
        currentInnerColor = QColor();
        currentTextColor = textColor;
    } else {
        currentColor = color;
        currentInnerColor = innerColor;
        currentTextColor = QColor();
    }

    currentFontName = normalizedPdfBase14FontName(annElement.attribute(QStringLiteral("fontName"), QStringLiteral("Helvetica")));
    currentFontPointSize = annElement.attribute(latexStamp ? QStringLiteral("latexFontSize") : QStringLiteral("fontSize"), QStringLiteral("10")).toDouble();
    if (currentFontPointSize <= 0) {
        currentFontPointSize = 10.0;
    }
    currentUsesCustomFont = false;
    currentFont = QFont(QStringLiteral("Helvetica"));
    if (annElement.hasAttribute(QStringLiteral("font"))) {
        currentFont.fromString(annElement.attribute(QStringLiteral("font")));
        if (currentFont.pointSizeF() > 0) {
            currentFontPointSize = currentFont.pointSizeF();
        }
        currentFontName = QStringLiteral("Helvetica");
    }

    // if the width value is not a default one, insert a new action in the width list
    if (annElement.hasAttribute(QStringLiteral("width"))) {
        double width = annElement.attribute(QStringLiteral("width")).toDouble();
        currentWidth = width;
        aCustomWidth = selectActionItem(aWidth, aCustomWidth, width, widthStandardValues, widthIcon(width), i18nc("@item:inlistbox", "Width %1", width));
    } else {
        currentWidth = -1;
    }

    // if the opacity value is not a default one, insert a new action in the opacity list
    if (annElement.hasAttribute(QStringLiteral("opacity"))) {
        double opacity = annElement.attribute(QStringLiteral("opacity")).toDouble();
        aCustomOpacity = selectActionItem(aOpacity, aCustomOpacity, opacity, opacityStandardValues, GuiUtils::createOpacityIcon(opacity), i18nc("@item:inlistbox", "%1%", opacity * 100));
    } else {
        aOpacity->setCurrentItem(opacityStandardValues.size() - 1); // 100 %
    }

    // if the tool is a custom stamp, insert a new action in the stamp list
    if (annotType == QStringLiteral("stamp") && toolElement.attribute(QStringLiteral("defaultsKey")) != QLatin1String("image-note")) {
        const QString stampImagePath = annElement.attribute(QStringLiteral("imagePath"));
        maybeUpdateCustomStampAction(stampImagePath.isEmpty() ? annElement.attribute(QStringLiteral("icon")) : stampImagePath);
    }

    updateConfigActions(annotType);
}

void AnnotationActionHandlerPrivate::updateConfigActions(const QString &annotType)
{
    const bool isAnnotationSelected = !annotType.isEmpty();
    const bool isTypewriter = annotType == QStringLiteral("typewriter");
    const bool isInlineNote = annotType == QStringLiteral("note-inline");
    const bool isCallout = annotType == QStringLiteral("note-callout");
    const bool isBoxedText = isInlineNote || isCallout;
    const bool isText = isBoxedText || isTypewriter;
    const bool isPolygon = annotType == QStringLiteral("polygon");
    const bool isShape = annotType == QStringLiteral("rectangle") || annotType == QStringLiteral("ellipse") || isPolygon;
    const bool isStraightLine = annotType == QStringLiteral("straight-line");
    const bool isLine = annotType == QStringLiteral("ink") || isStraightLine;
    const bool isStamp = annotType == QStringLiteral("stamp");

    aWidth->setIcon(widthIcon(currentWidth > 0 ? currentWidth : 2.0));
    aColor->setIcon(strokeColorIcon(currentColor, isTypewriter));
    aInnerColor->setIcon(fillColorIcon(currentInnerColor));
    aTextColor->setIcon(strokeColorIcon(currentTextColor, true));

    aAddToQuickTools->setEnabled(isAnnotationSelected);
    aWidth->setEnabled(isLine || isShape || isBoxedText);
    aColor->setEnabled(isAnnotationSelected && !isStamp);
    aInnerColor->setEnabled(isShape || isBoxedText);
    aTextColor->setEnabled(isText);
    aOpacity->setEnabled(isAnnotationSelected);
    aFont->setEnabled(isText);
    aConstrainRatioAndAngle->setEnabled(isStraightLine || isShape);
    aAdvancedSettings->setEnabled(isAnnotationSelected);

    // set tooltips
    if (!isAnnotationSelected) {
        aWidth->setToolTip(i18nc("@info:tooltip", "Annotation line width (No annotation selected)"));
        aColor->setToolTip(i18nc("@info:tooltip", "Annotation color (No annotation selected)"));
        aInnerColor->setToolTip(i18nc("@info:tooltip", "Annotation fill color (No annotation selected)"));
        aTextColor->setToolTip(i18nc("@info:tooltip", "Annotation text color (No annotation selected)"));
        aOpacity->setToolTip(i18nc("@info:tooltip", "Annotation opacity (No annotation selected)"));
        aFont->setToolTip(i18nc("@info:tooltip", "Annotation font (No annotation selected)"));
        aAddToQuickTools->setToolTip(i18nc("@info:tooltip", "Add the current annotation to the quick annotations menu (No annotation selected)"));
        aConstrainRatioAndAngle->setToolTip(i18nc("@info:tooltip", "Constrain shape ratio to 1:1 or line angle to 15° steps (No annotation selected)"));
        aAdvancedSettings->setToolTip(i18nc("@info:tooltip", "Advanced settings for the current annotation tool (No annotation selected)"));
        return;
    }

    if (isLine || isShape || isBoxedText) {
        aWidth->setToolTip(i18nc("@info:tooltip", "Annotation line width"));
    } else {
        aWidth->setToolTip(i18nc("@info:tooltip", "Annotation line width (Current annotation has no line width)"));
    }

    if (isTypewriter) {
        aColor->setToolTip(i18nc("@info:tooltip", "Annotation text color"));
    } else if (isShape || isBoxedText) {
        aColor->setToolTip(i18nc("@info:tooltip", "Annotation border color"));
    } else {
        aColor->setToolTip(i18nc("@info:tooltip", "Annotation color"));
    }

    if (isShape || isBoxedText) {
        aInnerColor->setToolTip(i18nc("@info:tooltip", "Annotation fill color"));
    } else {
        aInnerColor->setToolTip(i18nc("@info:tooltip", "Annotation fill color (Current annotation has no fill color)"));
    }

    if (isText) {
        aTextColor->setToolTip(i18nc("@info:tooltip", "Annotation text color"));
    } else {
        aTextColor->setToolTip(i18nc("@info:tooltip", "Annotation text color (Current annotation has no text color)"));
    }

    if (isText) {
        aFont->setToolTip(i18nc("@info:tooltip", "Annotation font"));
    } else {
        aFont->setToolTip(i18nc("@info:tooltip", "Annotation font (Current annotation has no font)"));
    }

    if (isStraightLine || isPolygon) {
        aConstrainRatioAndAngle->setToolTip(i18nc("@info:tooltip", "Constrain line angle to 15° steps"));
    } else if (isShape) {
        aConstrainRatioAndAngle->setToolTip(i18nc("@info:tooltip", "Constrain shape ratio to 1:1"));
    } else {
        aConstrainRatioAndAngle->setToolTip(i18nc("@info:tooltip", "Constrain shape ratio to 1:1 or line angle to 15° steps (Not supported by current annotation)"));
    }

    aOpacity->setToolTip(i18nc("@info:tooltip", "Annotation opacity"));
    aAddToQuickTools->setToolTip(i18nc("@info:tooltip", "Add the current annotation to the quick annotations menu"));
    aAdvancedSettings->setToolTip(i18nc("@info:tooltip", "Advanced settings for the current annotation tool"));
}

void AnnotationActionHandlerPrivate::populateQuickAnnotations()
{
    if (!aQuickTools->isEnabled()) {
        return;
    }

    const QList<int> numberKeys = {Qt::Key_1, Qt::Key_2, Qt::Key_3, Qt::Key_4, Qt::Key_5, Qt::Key_6, Qt::Key_7, Qt::Key_8, Qt::Key_9, Qt::Key_0};
    const bool isFirstTimePopulated = aQuickTools->menu()->actions().isEmpty();

    // to be safe and avoid undefined states of the currently selected quick annotation
    if (isQuickToolAction(agTools->checkedAction())) {
        q->deselectAllAnnotationActions();
    }

    for (QAction *action : std::as_const(quickTools)) {
        aQuickTools->removeAction(action);
        aQuickToolsBar->removeAction(action);
        delete action;
    }
    quickTools.clear();
    quickToolForAction.clear();
    textQuickTools.clear();

    int favToolId = 1;
    QList<int>::const_iterator shortcutNumber = numberKeys.begin();
    QDomElement favToolElement = annotator->quickTool(favToolId);
    int actionBarInsertPosition = 0;
    QAction *aSeparator = aQuickTools->menu()->actions().constFirst();
    while (!favToolElement.isNull()) {
        QString itemText = favToolElement.attribute(QStringLiteral("name"));
        if (favToolElement.attribute(QStringLiteral("default"), QStringLiteral("false")) == QLatin1String("true")) {
            itemText = i18n(itemText.toLatin1().constData());
        }
        if (itemText.isEmpty()) {
            itemText = PageViewAnnotator::defaultToolName(favToolElement);
        }
        QIcon toolIcon = QIcon(PageViewAnnotator::makeToolPixmap(favToolElement));
        QAction *annFav = new KToggleAction(toolIcon, itemText, q);
        aQuickTools->insertAction(aSeparator, annFav);
        aQuickToolsBar->insertAction(actionBarInsertPosition++, annFav);
        agTools->addAction(annFav);
        quickTools.append(annFav);
        if (shortcutNumber != numberKeys.end()) {
            annFav->setShortcut(QKeySequence(*(shortcutNumber++)));
            annFav->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        }
        QObject::connect(annFav, &KToggleAction::toggled, q, [this, annFav, favToolId](bool checked) {
            if (checked) {
                if (applyTextMarkupToTextSelection(annFav)) {
                    agLastAction = nullptr;
                    annFav->setChecked(false);
                    selectTool(-1);
                    return;
                }
                slotQuickToolSelected(favToolId);
            }
        });
        quickToolForAction.insert(annFav, favToolId);
        QDomElement engineElement = favToolElement.firstChildElement(QStringLiteral("engine"));
        if (engineElement.attribute(QStringLiteral("type")) == QStringLiteral("TextSelector")) {
            textQuickTools.append(annFav);
            annFav->setEnabled(textToolsEnabled);
        }
        favToolElement = annotator->quickTool(++favToolId);
    }
    aQuickToolsBar->recreateWidgets();

    // The full annotation toolbar is owned by the current mode, so the quick
    // annotation button never acts as a toolbar visibility switch.
    if (quickTools.isEmpty()) {
        aQuickTools->setDefaultAction(aQuickTools);
        Okular::Settings::setQuickAnnotationDefaultAction(0);
        Okular::Settings::self()->save();
    } else {
        aQuickTools->setDefaultAction(aQuickTools);
        int defaultAction = Okular::Settings::quickAnnotationDefaultAction();
        if (isFirstTimePopulated && defaultAction < quickTools.count()) {
            // we can reach here also if no quick tools were defined before, in that case defaultAction is correctly equal to zero
            aQuickTools->setDefaultAction(quickTools.at(defaultAction));
        } else {
            // if the quick tools have been modified we cannot restore the previous default action
            aQuickTools->setDefaultAction(quickTools.at(0));
            Okular::Settings::setQuickAnnotationDefaultAction(0);
            Okular::Settings::self()->save();
        }
    }
}

KSelectAction *AnnotationActionHandlerPrivate::colorPickerAction(AnnotationColor colorType)
{
    auto colorList = defaultColors;
    QString aText(i18nc("@action:intoolbar Current annotation config option", "Color"));
    if (colorType == AnnotationColor::InnerColor) {
        aText = i18nc("@action:intoolbar Current annotation config option", "Fill Color");
        colorList.append(QPair<KLocalizedString, Qt::GlobalColor>(ki18nc("@item:inlistbox Color name", "Transparent"), Qt::transparent));
    } else if (colorType == AnnotationColor::TextColor) {
        aText = i18nc("@action:intoolbar Current annotation config option", "Text Color");
    }
    KSelectAction *aColorPicker = new KSelectAction(QIcon(), aText, q);
    aColorPicker->setToolBarMode(KSelectAction::MenuMode);
    for (const auto &colorNameValue : colorList) {
        QColor color(colorNameValue.second);
        QAction *colorAction = new QAction(GuiUtils::createColorIcon({color}, QIcon(), GuiUtils::VisualizeTransparent), colorNameValue.first.toString(), q);
        aColorPicker->addAction(colorAction);
        QObject::connect(colorAction, &QAction::triggered, q, [this, colorType, color]() { slotSetColor(colorType, color); });
    }
    QAction *aCustomColor = new QAction(QIcon::fromTheme(QStringLiteral("color-picker")), i18nc("@item:inlistbox", "Custom Color…"), q);
    aColorPicker->addAction(aCustomColor);
    QObject::connect(aCustomColor, &QAction::triggered, q, [this, colorType]() { slotSetColor(colorType); });
    return aColorPicker;
}

const QIcon AnnotationActionHandlerPrivate::widthIcon(double width)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Qt::black, 2 * width, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(0, pm.height() / 2, pm.width(), pm.height() / 2);
    p.end();
    return QIcon(pm);
}

const QIcon AnnotationActionHandlerPrivate::stampIcon(const QString &stampIconName)
{
    QPixmap stampPix = GuiUtils::stampPixmap(stampIconName, QSize(32, 32));
    if (stampPix.width() == stampPix.height()) {
        return QIcon(stampPix);
    } else {
        return QIcon::fromTheme(QStringLiteral("tag"));
    }
}

void AnnotationActionHandlerPrivate::addBuiltinToolAction(QAction *action, const QString &type, const QString &name)
{
    agTools->addAction(action);
    builtinToolForAction.insert(action, {type, name});
    QObject::connect(action, &QAction::toggled, q, [this, action](bool checked) {
        if (checked) {
            if (applyTextMarkupToTextSelection(action)) {
                agLastAction = nullptr;
                action->setChecked(false);
                selectTool(-1);
                return;
            }
            selectTool(builtinToolForAction.value(action));
        }
    });
}

bool AnnotationActionHandlerPrivate::applyTextMarkupToTextSelection(QAction *action)
{
    if (builtinToolForAction.contains(action)) {
        const BuiltinToolSpec toolSpec = builtinToolForAction.value(action);
        if (!isTextMarkupToolType(toolSpec.type)) {
            return false;
        }
        return annotator->applyTextMarkupAnnotationForSelection(toolSpec.type, toolSpec.name);
    }

    const int quickToolId = quickToolForAction.value(action, -1);
    if (quickToolId > 0) {
        return annotator->applyQuickTextMarkupAnnotationForSelection(quickToolId);
    }
    return false;
}

void AnnotationActionHandlerPrivate::selectTool(int toolId)
{
    selectedBuiltinTool = toolId;
    annotator->selectBuiltinTool(toolId, PageViewAnnotator::ShowTip::Yes);
    parseTool(toolId);
}

void AnnotationActionHandlerPrivate::selectTool(const BuiltinToolSpec &toolSpec)
{
    selectedBuiltinTool = annotator->selectBuiltinToolByType(toolSpec.type, toolSpec.name, PageViewAnnotator::ShowTip::Yes);
    parseTool(selectedBuiltinTool);
}

void AnnotationActionHandlerPrivate::slotStampToolSelected(const QString &stamp)
{
    selectedBuiltinTool = annotator->selectStampTool(stamp);
    if (selectedBuiltinTool == -1) {
        return;
    }
    maybeUpdateCustomStampAction(stamp);
    updateConfigActions(QStringLiteral("stamp"));
}

void AnnotationActionHandlerPrivate::slotSelectCustomStamp()
{
    // Snapshot the clipboard before opening the menu: a later clipboard change
    // must not silently replace the image the user chose to insert.
    QImage clipboardImage = QApplication::clipboard()->image();
    if (clipboardImage.isNull()) {
        const auto *mime = QApplication::clipboard()->mimeData();
        const auto urls = mime ? mime->urls() : QList<QUrl>();
        if (urls.size() == 1 && urls.first().isLocalFile()) {
            QImageReader reader(urls.first().toLocalFile());
            reader.setAutoTransform(true);
            clipboardImage = reader.read();
        }
    }
    QMenu sourceMenu;
    auto *fromFile = sourceMenu.addAction(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Insert Image from File…"));
    auto *fromClipboard = sourceMenu.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), i18n("Insert Image from Clipboard"));
    fromFile->setObjectName(QStringLiteral("image_note_from_file"));
    fromClipboard->setObjectName(QStringLiteral("image_note_from_clipboard"));
    fromClipboard->setEnabled(!clipboardImage.isNull());
    const auto *choice = sourceMenu.exec(QCursor::pos());
    if (!choice)
        return;

    QString customStampFile;
    if (choice == fromClipboard) {
        // Keep source files for the application session, including undo/redo and
        // edits after the originating view has closed. PNG preserves alpha.
        static QTemporaryDir clipboardImages(QDir::tempPath() + QStringLiteral("/mengshee-clipboard-images-XXXXXX"));
        customStampFile = clipboardImages.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png"));
        if (!clipboardImages.isValid() || !clipboardImage.save(customStampFile, "PNG")) {
            KMessageBox::error(nullptr, i18n("Could not prepare the clipboard image."));
            return;
        }
    } else if (choice == fromFile) {
        customStampFile = QFileDialog::getOpenFileName(nullptr,
                                                                 i18nc("@title:window file chooser", "Select Image Note"),
                                                                 QString(),
                                                                 i18n("*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff *.ico *.xpm *.svg *.svgz | Image Files"));
    }
    if (customStampFile.isEmpty()) {
        return;
    }

    const QPixmap pixmap = Okular::AnnotationUtils::loadStamp(customStampFile, QSize(64, 64));
    if (pixmap.isNull()) {
        KMessageBox::error(nullptr, xi18nc("@info", "Could not load the file <filename>%1</filename>", customStampFile), i18nc("@title:window", "Invalid file"));
        return;
    }

    // An image is content for this insertion, not a reusable stamp preset.
    selectedBuiltinTool = annotator->selectStampTool(customStampFile);
    if (selectedBuiltinTool != -1) {
        parseTool(selectedBuiltinTool);
    }
}

void AnnotationActionHandlerPrivate::slotAddLatexNote(bool boxed, bool callout, bool ordered)
{
    const QColor textColor = Qt::black;
    const QColor fillColor = (boxed || callout) ? (callout ? Qt::white : Qt::yellow) : Qt::transparent;
    const QColor borderColor = (boxed || callout) ? Qt::black : Qt::transparent;

    selectedBuiltinTool = annotator->selectLatexStampTool(QString(), QString(), boxed, textColor, fillColor, borderColor, callout, ordered);
    if (selectedBuiltinTool != -1) {
        parseTool(selectedBuiltinTool);
    }
}

void AnnotationActionHandlerPrivate::slotNumberedCalloutFormat()
{
    const QPointer<Okular::Document> document = qobject_cast<Okular::Document *>(annotator->parent());
    if (!document || !document->canEditNumberedCalloutNumbering()) {
        return;
    }
    QDialog dialog(QApplication::activeWindow());
    dialog.setObjectName(QStringLiteral("numberedCalloutFormatDialog"));
    dialog.setWindowTitle(i18n("Numbered Callout Format"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    auto *preset = new QComboBox(&dialog);
    preset->setObjectName(QStringLiteral("numberedCalloutFormatPreset"));
    preset->addItems({i18n("Whole document: 1, 2, 3..."), i18n("Each page: 1, 2, 3..."), i18n("Page-local: 1-1, 1-2..."), i18n("Custom template")});
    auto *pattern = new QLineEdit(document->numberedCalloutNumberingPattern(), &dialog);
    pattern->setObjectName(QStringLiteral("numberedCalloutFormatPattern"));
    pattern->setMaxLength(256);
    pattern->setToolTip(i18n("Use {n} for the number and {page} for the physical page. The template must contain {n}."));
    auto *restart = new QCheckBox(i18n("Restart numbering on each page"), &dialog);
    restart->setObjectName(QStringLiteral("numberedCalloutFormatRestartPerPage"));
    restart->setChecked(document->numberedCalloutNumberingRestartsPerPage());
    form->addRow(i18n("Format:"), preset);
    form->addRow(i18n("Template:"), pattern);
    form->addRow(restart);
    auto *preview = new QLabel(&dialog);
    preview->setObjectName(QStringLiteral("numberedCalloutFormatPreview"));
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    layout->addWidget(preview);
    auto *errorLabel = new QLabel(&dialog);
    errorLabel->setObjectName(QStringLiteral("numberedCalloutFormatError"));
    errorLabel->setTextFormat(Qt::PlainText);
    errorLabel->setWordWrap(true);
    errorLabel->hide();
    layout->addWidget(errorLabel);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    int initialPreset = 3;
    if (pattern->text() == QLatin1String("{n}")) {
        initialPreset = restart->isChecked() ? 1 : 0;
    } else if (pattern->text() == QLatin1String("{page}-{n}") && restart->isChecked()) {
        initialPreset = 2;
    }
    preset->setCurrentIndex(initialPreset);
    const auto updatePreview = [=] {
        const auto example = [=](int page, int number) {
            QString text = pattern->text();
            text.replace(QStringLiteral("{page}"), QString::number(page));
            text.replace(QStringLiteral("{n}"), QString::number(number));
            return text;
        };
        preview->setText(i18n("Examples (page 1, page 1, page 2): %1, %2, %3", example(1, 1), example(1, 2), example(2, restart->isChecked() ? 1 : 3)));
        errorLabel->hide();
    };
    const auto updatePreset = [=](int index) {
        const bool custom = index == 3;
        pattern->setReadOnly(!custom);
        restart->setEnabled(custom);
        if (!custom) {
            pattern->setText(index == 2 ? QStringLiteral("{page}-{n}") : QStringLiteral("{n}"));
            restart->setChecked(index != 0);
        }
        updatePreview();
    };
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dialog, updatePreset);
    QObject::connect(pattern, &QLineEdit::textChanged, &dialog, updatePreview);
    QObject::connect(restart, &QCheckBox::toggled, &dialog, updatePreview);
    updatePreset(initialPreset);
    const auto apply = [&] {
        if (!document) {
            dialog.reject();
            return false;
        }
        QString error;
        if (!document->setNumberedCalloutNumbering(pattern->text(), restart->isChecked(), &error)) {
            errorLabel->setText(error);
            errorLabel->show();
            return false;
        }
        errorLabel->hide();
        return true;
    };
    QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, apply);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (apply()) dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

void AnnotationActionHandlerPrivate::slotAddTemplateNote()
{
    selectedBuiltinTool = annotator->selectTemplateTextTool(TemplateNoteUtils::defaultPageNumberTemplateData(), QStringLiteral("1 / 1"));
    parseTool(selectedBuiltinTool);
    if (selectedBuiltinTool != -1) {
        updateConfigActions(QStringLiteral("note-inline"));
    }
}

void AnnotationActionHandlerPrivate::slotQuickToolSelected(int favToolId)
{
    annotator->selectQuickTool(favToolId);
    selectedBuiltinTool = -1;
    updateConfigActions();
    Okular::Settings::setQuickAnnotationDefaultAction(favToolId - 1);
    Okular::Settings::self()->save();
}

void AnnotationActionHandlerPrivate::slotSetColor(AnnotationColor colorType, const QColor &color)
{
    QColor selectedColor(color);
    if (!selectedColor.isValid()) {
        const QColor initialColor = colorType == AnnotationColor::InnerColor ? currentInnerColor : (colorType == AnnotationColor::TextColor ? currentTextColor : currentColor);
        selectedColor = QColorDialog::getColor(initialColor, nullptr, i18nc("@title:window", "Select color"));
        if (!selectedColor.isValid()) {
            return;
        }
    }
    if (colorType == AnnotationColor::Color) {
        currentColor = selectedColor;
        annotator->setAnnotationColor(selectedColor);
    } else if (colorType == AnnotationColor::InnerColor) {
        currentInnerColor = selectedColor;
        annotator->setAnnotationInnerColor(selectedColor);
    } else if (colorType == AnnotationColor::TextColor) {
        currentTextColor = selectedColor;
        annotator->setAnnotationTextColor(selectedColor);
    }
}

void AnnotationActionHandlerPrivate::slotSelectAnnotationFont()
{
    // Vulgar uses the tool's font fallback list, not PDF Base 14 font names.
    const auto annotation = annotator->activeTool().firstChildElement(QStringLiteral("engine")).firstChildElement(QStringLiteral("annotation"));
    if (annotation.attribute(QStringLiteral("okularLatex")).toInt() && GuiUtils::mathJaxSelected()) {
        annotator->slotAdvancedSettings();
        return;
    }

    QDialog dialog(qobject_cast<QWidget *>(annotator->parent()));
    dialog.setWindowTitle(i18nc("@title:window", "Select annotation font"));

    QVBoxLayout *mainLayout = new QVBoxLayout(&dialog);
    QFormLayout *formLayout = new QFormLayout;
    mainLayout->addLayout(formLayout);

    QComboBox *pdfFontName = new QComboBox(&dialog);
    for (const QString &fontName : pdfBase14FontNames()) {
        pdfFontName->addItem(fontName, fontName);
    }
    const int pdfFontIndex = pdfFontName->findData(normalizedPdfBase14FontName(currentFontName));
    pdfFontName->setCurrentIndex(pdfFontIndex >= 0 ? pdfFontIndex : pdfFontName->findData(QStringLiteral("Helvetica")));
    formLayout->addRow(i18n("PDF font:"), pdfFontName);

    QDoubleSpinBox *pdfFontSize = new QDoubleSpinBox(&dialog);
    pdfFontSize->setRange(1.0, 200.0);
    pdfFontSize->setDecimals(1);
    pdfFontSize->setSingleStep(1.0);
    pdfFontSize->setValue(currentFontPointSize);
    formLayout->addRow(i18n("PDF font size:"), pdfFontSize);

    QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    mainLayout->addWidget(buttonBox);

    QObject::connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    currentFontName = pdfFontName->currentData().toString();
    currentFontPointSize = pdfFontSize->value();
    currentUsesCustomFont = false;
    annotator->setAnnotationFontName(currentFontName, currentFontPointSize);
}

bool AnnotationActionHandlerPrivate::isQuickToolAction(QAction *aTool)
{
    return quickTools.contains(aTool);
}

bool AnnotationActionHandlerPrivate::isQuickToolStamp(int toolId)
{
    QDomElement toolElement = annotator->quickTool(toolId);
    const QString annotType = toolElement.attribute(QStringLiteral("type"));
    QDomElement engineElement = toolElement.firstChildElement(QStringLiteral("engine"));
    QDomElement annElement = engineElement.firstChildElement(QStringLiteral("annotation"));
    return annotType == QStringLiteral("stamp");
}

// TODO: icon names should match getAnnotationInfo in gui/guiutils.cpp
AnnotationActionHandler::AnnotationActionHandler(PageViewAnnotator *parent, KActionCollection *ac)
    : QObject(parent)
    , d(new AnnotationActionHandlerPrivate(this))
{
    d->annotator = parent;
    qApp->installEventFilter(this);

    // Text markup actions
    KToggleAction *aHighlighter = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-highlight.svg")), i18nc("@action:intoolbar Annotation tool", "Highlighter"), this);
    KToggleAction *aUnderline = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-underline.svg")), i18nc("@action:intoolbar Annotation tool", "Underline"), this);
    KToggleAction *aSquiggle = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-squiggle.svg")), i18nc("@action:intoolbar Annotation tool", "Squiggle"), this);
    KToggleAction *aStrikeout = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-strikeout.svg")), i18nc("@action:intoolbar Annotation tool", "Strike Out"), this);
    // Notes actions
    KToggleAction *aTypewriter = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-typewriter.svg")), i18nc("@action:intoolbar Annotation tool", "Typewriter"), this);
    KToggleAction *aInlineNote = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-inline-note.svg")), i18nc("@action:intoolbar Annotation tool", "Inline Note"), this);
    KToggleAction *aPopupNote = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-popup-note.svg")), i18nc("@action:intoolbar Annotation tool", "Popup Note"), this);
    KToggleAction *aCallout = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-callout.svg")), i18nc("@action:intoolbar Annotation tool", "Callout"), this);
    KToggleAction *aFreehandLine = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-freehand.svg")), i18nc("@action:intoolbar Annotation tool", "Freehand Line"), this);
    // Geometrical shapes actions
    KToggleAction *aStraightLine = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-straight-line.svg")), i18nc("@action:intoolbar Annotation tool", "Straight line"), this);
    KToggleAction *aArrow = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-arrow.svg")), i18nc("@action:intoolbar Annotation tool", "Arrow"), this);
    KToggleAction *aRectangle = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-rectangle.svg")), i18nc("@action:intoolbar Annotation tool", "Rectangle"), this);
    KToggleAction *aEllipse = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-ellipse.svg")), i18nc("@action:intoolbar Annotation tool", "Ellipse"), this);
    KToggleAction *aPolygon = new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-polygon.svg")), i18nc("@action:intoolbar Annotation tool", "Polygon"), this);
    d->aGeomShapes = new ToggleActionMenu(d->mengsheeIcon(QStringLiteral("annotation-arrow.svg")), i18nc("@action", "Geometrical shapes"), this);
    d->aGeomShapes->setEnabled(true); // Need to explicitly set this once, or refreshActions() in part.cpp will disable this action
    d->aGeomShapes->setPopupMode(QToolButton::MenuButtonPopup);
    d->aGeomShapes->addAction(aArrow);
    d->aGeomShapes->addAction(aStraightLine);
    d->aGeomShapes->addAction(aRectangle);
    d->aGeomShapes->addAction(aEllipse);
    d->aGeomShapes->addAction(aPolygon);
    d->aGeomShapes->setDefaultAction(aArrow);
    connect(d->aGeomShapes->menu(), &QMenu::triggered, d->aGeomShapes, &ToggleActionMenu::setDefaultAction);

    d->agTools = new QActionGroup(this);
    d->addBuiltinToolAction(aHighlighter, QStringLiteral("highlight"));
    d->addBuiltinToolAction(aUnderline, QStringLiteral("underline"));
    d->addBuiltinToolAction(aSquiggle, QStringLiteral("squiggly"));
    d->addBuiltinToolAction(aStrikeout, QStringLiteral("strikeout"));
    d->addBuiltinToolAction(aTypewriter, QStringLiteral("typewriter"));
    d->addBuiltinToolAction(aInlineNote, QStringLiteral("note-inline"));
    d->addBuiltinToolAction(aPopupNote, QStringLiteral("note-linked"));
    d->addBuiltinToolAction(aFreehandLine, QStringLiteral("ink"));
    d->addBuiltinToolAction(aArrow, QStringLiteral("straight-line"), QStringLiteral("Arrow"));
    d->addBuiltinToolAction(aStraightLine, QStringLiteral("straight-line"));
    d->addBuiltinToolAction(aRectangle, QStringLiteral("rectangle"));
    d->addBuiltinToolAction(aEllipse, QStringLiteral("ellipse"));
    d->addBuiltinToolAction(aPolygon, QStringLiteral("polygon"));
    d->addBuiltinToolAction(aCallout, QStringLiteral("note-callout"));

    d->textTools.append(aHighlighter);
    d->textTools.append(aUnderline);
    d->textTools.append(aSquiggle);
    d->textTools.append(aStrikeout);

    // Stamp action
    d->aStamp = new ToggleActionMenu(d->mengsheeIcon(QStringLiteral("annotation-stamp.svg")), i18nc("@action", "Stamp"), this);
    d->aStamp->setPopupMode(QToolButton::MenuButtonPopup);
    for (const auto &stamp : StampAnnotationWidget::defaultStamps()) {
        KToggleAction *ann = new KToggleAction(d->stampIcon(stamp.second), stamp.first, this);
        d->aStamp->addAction(ann);
        d->agTools->addAction(ann);
        // action group workaround: connecting to toggled instead of triggered
        // (because deselectAllAnnotationActions has to call triggered)
        connect(ann, &QAction::toggled, this, [this, stamp](bool checked) {
            if (checked) {
                d->slotStampToolSelected(stamp.second);
            }
        });
    }
    if (!d->aStamp->menu()->actions().isEmpty()) {
        d->aStamp->setDefaultAction(d->aStamp->menu()->actions().constFirst());
    }
    QAction *aStampSeparator = new QAction(this);
    aStampSeparator->setSeparator(true);
    d->aStamp->addAction(aStampSeparator);
    d->aSelectCustomStamp = new QAction(QIcon::fromTheme(QStringLiteral("image-x-generic")), i18nc("@action:intoolbar Annotation tool", "Add Image Note…"), this);
    d->aSelectCustomStamp->setIcon(d->mengsheeIcon(QStringLiteral("annotation-image-note.svg")));
    d->aSelectCustomStamp->setToolTip(i18nc("@info:tooltip", "Add an image as a movable annotation"));
    d->aStamp->addAction(d->aSelectCustomStamp);
    connect(d->aSelectCustomStamp, &QAction::triggered, this, [this]() { d->slotSelectCustomStamp(); });
    d->aAddLatexNote = new QAction(QIcon::fromTheme(QStringLiteral("text-x-tex")), i18nc("@action:intoolbar Annotation tool", "Add LaTeX Note"), this);
    d->aAddLatexNote->setIcon(d->mengsheeIcon(QStringLiteral("annotation-latex-note.svg")));
    d->aAddLatexNote->setToolTip(i18nc("@info:tooltip", "Add a movable LaTeX annotation"));
    connect(d->aAddLatexNote, &QAction::triggered, this, [this]() { d->slotAddLatexNote(); });
    d->aAddLatexInlineNote = new QAction(QIcon::fromTheme(QStringLiteral("note")), i18nc("@action:intoolbar Annotation tool", "Add LaTeX Inline Note"), this);
    d->aAddLatexInlineNote->setIcon(d->mengsheeIcon(QStringLiteral("annotation-latex-inline-note.svg")));
    d->aAddLatexInlineNote->setToolTip(i18nc("@info:tooltip", "Add a LaTeX annotation with an inline-note background and border"));
    connect(d->aAddLatexInlineNote, &QAction::triggered, this, [this]() { d->slotAddLatexNote(true); });
    d->aAddLatexCallout = new QAction(QIcon::fromTheme(QStringLiteral("text-x-tex")), i18nc("@action:intoolbar Annotation tool", "Add LaTeX Callout"), this);
    d->aAddLatexCallout->setIcon(d->mengsheeIcon(QStringLiteral("annotation-latex-callout.svg")));
    d->aAddLatexCallout->setToolTip(i18nc("@info:tooltip", "Add a stamp-based LaTeX callout note"));
    connect(d->aAddLatexCallout, &QAction::triggered, this, [this]() { d->slotAddLatexNote(true, true); });
    d->aAddOrderedCallout = new QAction(d->mengsheeIcon(QStringLiteral("annotation-ordered-callout.svg")), i18nc("@action:intoolbar Annotation tool", "Numbered Callout"), this);
    d->aAddOrderedCallout->setToolTip(i18nc("@info:tooltip", "Add a Numbered Callout with an automatic Internal ID and displayed number"));
    connect(d->aAddOrderedCallout, &QAction::triggered, this, [this]() { d->slotAddLatexNote(true, true, true); });
    d->aNumberedCalloutFormat = new QAction(QIcon::fromTheme(QStringLiteral("format-list-ordered")), i18nc("@action", "Numbered Callout Format..."), this);
    connect(d->aNumberedCalloutFormat, &QAction::triggered, this, [this] { d->slotNumberedCalloutFormat(); });
    d->aRenumberCallouts = new QAction(QIcon::fromTheme(QStringLiteral("view-sort-ascending")), i18nc("@action", "Renumber Numbered Callouts"), this);
    d->aRenumberCallouts->setToolTip(i18nc("@info:tooltip", "Renumber all Numbered Callouts by page, then Internal ID. Changing an ID does not renumber automatically."));
    connect(d->aRenumberCallouts, &QAction::triggered, this, [this] {
        // The shared annotator is owned by the document, not an individual frame.
        auto *document = qobject_cast<Okular::Document *>(d->annotator->parent());
        if (!document) {
            return;
        }
        QString error;
        if (!document->renumberNumberedCallouts(&error)) {
            KMessageBox::error(QApplication::activeWindow(), i18n("Could not renumber Numbered Callouts. %1", error));
        }
    });
    d->aExportNumberedCallouts = new QAction(QIcon::fromTheme(QStringLiteral("document-export")), i18nc("@action", "Export Numbered Callouts to CSV"), this);
    connect(d->aExportNumberedCallouts, &QAction::triggered, this, [this] {
        const QPointer<Okular::Document> document = qobject_cast<Okular::Document *>(d->annotator->parent());
        if (!document || !document->isOpened()) {
            return;
        }
        const QUrl url = document->currentDocument();
        QString baseName = QFileInfo(url.fileName()).completeBaseName();
        if (baseName.isEmpty()) {
            baseName = QStringLiteral("document");
        }
        const QString directory = url.isLocalFile() ? QFileInfo(url.toLocalFile()).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString suggestedFile = QDir(directory).filePath(baseName + QStringLiteral("-numbered-callouts.csv"));
        const QString fileName = QFileDialog::getSaveFileName(QApplication::activeWindow(), i18nc("@title:window", "Export Numbered Callouts to CSV"), suggestedFile, i18n("CSV files (*.csv)"));
        if (fileName.isEmpty() || !document || !document->isOpened()) {
            return;
        }
        QString error;
        if (!document->exportNumberedCalloutsCsv(fileName, &error)) {
            KMessageBox::error(QApplication::activeWindow(), i18n("Could not export Numbered Callouts to CSV. %1", error));
        }
    });
    d->aAddTemplateNote = new QAction(QIcon::fromTheme(QStringLiteral("insert-text")), i18nc("@action:intoolbar Annotation tool", "Add Template Note"), this);
    d->aAddTemplateNote->setToolTip(i18nc("@info:tooltip", "Add a template annotation such as an auto-updating page number"));
    connect(d->aAddTemplateNote, &QAction::triggered, this, [this]() { d->slotAddTemplateNote(); });
    connect(d->aStamp->menu(), &QMenu::triggered, this, [this](QAction *action) {
        if (action->isCheckable()) {
            d->aStamp->setDefaultAction(action);
        }
    });

    // Quick annotations action
    d->aQuickTools = new ToggleActionMenu(i18nc("@action:intoolbar Show list of quick annotation tools", "Quick Annotations"), this);
    d->aQuickTools->setPopupMode(QToolButton::MenuButtonPopup);
    d->aQuickTools->setIcon(d->mengsheeIcon(QStringLiteral("annotation-quick-tools.svg")));
    d->aQuickTools->setToolTip(i18nc("@info:tooltip", "Choose an annotation tool from the quick annotations"));
    d->aQuickTools->setEnabled(true); // required to ensure that populateQuickAnnotations is executed the first time
    // set the triggered quick annotation as default action (but avoid setting 'Configure...' as default action)
    connect(d->aQuickTools->menu(), &QMenu::triggered, this, [this](QAction *action) {
        if (action->isCheckable()) {
            d->aQuickTools->setDefaultAction(action);
        }
    });

    d->aQuickToolsBar = new ActionBar(this);
    d->aQuickToolsBar->setText(i18n("Quick Annotation Bar"));

    QAction *aQuickToolsSeparator = new QAction(this);
    aQuickToolsSeparator->setSeparator(true);
    d->aQuickTools->addAction(aQuickToolsSeparator);
    QAction *aConfigAnnotation = ac->action(QStringLiteral("options_configure_annotations"));
    if (aConfigAnnotation) {
        d->aQuickTools->addAction(aConfigAnnotation);
        d->aQuickToolsBar->addAction(aConfigAnnotation);
    }
    d->populateQuickAnnotations();

    // Add to quick annotation action
    d->aAddToQuickTools = new QAction(d->mengsheeIcon(QStringLiteral("annotation-favorite.svg")), i18nc("@action:intoolbar Add current annotation tool to the quick annotations list", "Add to Quick Annotations"), this);

    // Pin action

    // Constrain angle action
    d->aConstrainRatioAndAngle =
        new KToggleAction(d->mengsheeIcon(QStringLiteral("annotation-constrain.svg")), i18nc("@action When checked, line annotations are constrained to 15° steps, shape annotations to 1:1 ratio", "Constrain Ratio and Angle of Annotation Tools"), this);
    d->aConstrainRatioAndAngle->setChecked(d->annotator->constrainRatioAndAngleActive());

    // Annotation settings actions
    d->aColor = d->colorPickerAction(AnnotationActionHandlerPrivate::AnnotationColor::Color);
    d->aInnerColor = d->colorPickerAction(AnnotationActionHandlerPrivate::AnnotationColor::InnerColor);
    d->aTextColor = d->colorPickerAction(AnnotationActionHandlerPrivate::AnnotationColor::TextColor);
    d->aFont = new QAction(d->mengsheeIcon(QStringLiteral("annotation-font.svg")), i18nc("@action:intoolbar Current annotation config option", "Font"), this);
    d->aAdvancedSettings = new QAction(d->mengsheeIcon(QStringLiteral("annotation-advanced-settings.svg")), i18nc("@action:intoolbar Current annotation advanced settings", "Annotation Settings"), this);

    // Width list
    d->aWidth = new KSelectAction(d->mengsheeIcon(QStringLiteral("annotation-line-width.svg")), i18nc("@action:intoolbar Current annotation config option", "Line width"), this);
    d->aWidth->setToolBarMode(KSelectAction::MenuMode);
    for (auto width : d->widthStandardValues) {
        KToggleAction *ann = new KToggleAction(d->widthIcon(width), i18nc("@item:inlistbox", "Width %1", width), this);
        d->aWidth->addAction(ann);
        connect(ann, &QAction::triggered, this, [this, width]() { d->annotator->setAnnotationWidth(width); });
    }

    // Opacity list
    d->aOpacity = new KSelectAction(d->mengsheeIcon(QStringLiteral("annotation-opacity.svg")), i18nc("@action:intoolbar Current annotation config option", "Opacity"), this);
    d->aOpacity->setToolBarMode(KSelectAction::MenuMode);
    for (double opacity : d->opacityStandardValues) {
        KToggleAction *ann = new KToggleAction(GuiUtils::createOpacityIcon(opacity), i18nc("@item:inlistbox Annotation opacity percentage level, make sure to include %1 in your translation", "%1%", opacity * 100), this);
        d->aOpacity->addAction(ann);
        connect(ann, &QAction::triggered, this, [this, opacity]() { d->annotator->setAnnotationOpacity(opacity); });
    }

    connect(d->aAddToQuickTools, &QAction::triggered, d->annotator, &PageViewAnnotator::addToQuickAnnotations);
    connect(d->aConstrainRatioAndAngle, &QAction::toggled, d->annotator, &PageViewAnnotator::setConstrainRatioAndAngle);
    connect(d->aAdvancedSettings, &QAction::triggered, d->annotator, &PageViewAnnotator::slotAdvancedSettings);
    connect(d->aFont, &QAction::triggered, std::bind(&AnnotationActionHandlerPrivate::slotSelectAnnotationFont, d));

    // action group workaround: allows unchecking the currently selected annotation action.
    // Other parts of code dependent to this workaround are marked with "action group workaround".
    connect(d->agTools, &QActionGroup::triggered, this, [this](QAction *action) {
        if (!action->isChecked() && action != d->agLastAction) {
            return;
        }
        if (d->applyTextMarkupToTextSelection(action)) {
            d->agLastAction = nullptr;
            action->setChecked(false);
            d->selectTool(-1);
            return;
        }
        if (action == d->agLastAction) {
            d->agLastAction = nullptr;
            if (QAction *checkedAction = d->agTools->checkedAction()) {
                checkedAction->setChecked(false);
            }
            d->selectTool(-1);
        } else {
            d->agLastAction = action;
        }
    });

    ac->addAction(QStringLiteral("quick_annotation_action_bar"), d->aQuickToolsBar);
    ac->addAction(QStringLiteral("annotation_highlighter"), aHighlighter);
    ac->addAction(QStringLiteral("annotation_underline"), aUnderline);
    ac->addAction(QStringLiteral("annotation_squiggle"), aSquiggle);
    ac->addAction(QStringLiteral("annotation_strike_out"), aStrikeout);
    ac->addAction(QStringLiteral("annotation_typewriter"), aTypewriter);
    ac->addAction(QStringLiteral("annotation_inline_note"), aInlineNote);
    ac->addAction(QStringLiteral("annotation_popup_note"), aPopupNote);
    ac->addAction(QStringLiteral("annotation_callout"), aCallout);
    ac->addAction(QStringLiteral("annotation_freehand_line"), aFreehandLine);
    ac->addAction(QStringLiteral("annotation_arrow"), aArrow);
    ac->addAction(QStringLiteral("annotation_straight_line"), aStraightLine);
    ac->addAction(QStringLiteral("annotation_rectangle"), aRectangle);
    ac->addAction(QStringLiteral("annotation_ellipse"), aEllipse);
    ac->addAction(QStringLiteral("annotation_polygon"), aPolygon);
    ac->addAction(QStringLiteral("annotation_geometrical_shape"), d->aGeomShapes);
    ac->addAction(QStringLiteral("annotation_stamp"), d->aStamp);
    ac->addAction(QStringLiteral("annotation_add_image_note"), d->aSelectCustomStamp);
    ac->addAction(QStringLiteral("annotation_add_latex_note"), d->aAddLatexNote);
    ac->addAction(QStringLiteral("annotation_add_latex_inline_note"), d->aAddLatexInlineNote);
    ac->addAction(QStringLiteral("annotation_add_latex_callout"), d->aAddLatexCallout);
    ac->addAction(QStringLiteral("annotation_add_ordered_callout"), d->aAddOrderedCallout);
    ac->addAction(QStringLiteral("annotation_numbered_callout_format"), d->aNumberedCalloutFormat);
    ac->addAction(QStringLiteral("annotation_renumber_callouts"), d->aRenumberCallouts);
    ac->addAction(QStringLiteral("annotation_export_numbered_callouts"), d->aExportNumberedCallouts);
    ac->addAction(QStringLiteral("annotation_add_template_note"), d->aAddTemplateNote);
    ac->addAction(QStringLiteral("annotation_favorites"), d->aQuickTools);
    ac->addAction(QStringLiteral("annotation_bookmark"), d->aAddToQuickTools);
    ac->addAction(QStringLiteral("annotation_constrain_ratio_angle"), d->aConstrainRatioAndAngle);
    ac->addAction(QStringLiteral("annotation_settings_width"), d->aWidth);
    ac->addAction(QStringLiteral("annotation_settings_color"), d->aColor);
    ac->addAction(QStringLiteral("annotation_settings_inner_color"), d->aInnerColor);
    ac->addAction(QStringLiteral("annotation_settings_text_color"), d->aTextColor);
    ac->addAction(QStringLiteral("annotation_settings_opacity"), d->aOpacity);
    ac->addAction(QStringLiteral("annotation_settings_font"), d->aFont);
    ac->addAction(QStringLiteral("annotation_settings_advanced"), d->aAdvancedSettings);

    ac->setDefaultShortcut(aHighlighter, Qt::ALT | Qt::Key_1);
    ac->setDefaultShortcut(aUnderline, Qt::ALT | Qt::Key_2);
    ac->setDefaultShortcut(aSquiggle, Qt::ALT | Qt::Key_3);
    ac->setDefaultShortcut(aStrikeout, Qt::ALT | Qt::Key_4);
    ac->setDefaultShortcut(aTypewriter, Qt::ALT | Qt::Key_5);
    ac->setDefaultShortcut(aInlineNote, Qt::ALT | Qt::Key_6);
    ac->setDefaultShortcut(aPopupNote, Qt::ALT | Qt::Key_7);
    ac->setDefaultShortcut(aFreehandLine, Qt::ALT | Qt::Key_8);
    ac->setDefaultShortcut(aArrow, Qt::ALT | Qt::Key_9);
    ac->setDefaultShortcut(aRectangle, Qt::ALT | Qt::Key_0);
    ac->setDefaultShortcut(d->aAddToQuickTools, QKeySequence((Qt::CTRL | Qt::SHIFT) | Qt::Key_B));
    d->updateConfigActions();

}

AnnotationActionHandler::~AnnotationActionHandler()
{
    // delete the private data storage structure
    delete d;
}

void AnnotationActionHandler::reparseBuiltinToolsConfig()
{
    d->parseTool(d->selectedBuiltinTool);
}

void AnnotationActionHandler::reparseQuickToolsConfig()
{
    d->populateQuickAnnotations();
}

bool AnnotationActionHandler::eventFilter(QObject *watched, QEvent *event)
{
    const bool mousePress = event->type() == QEvent::MouseButtonPress;
    const bool mouseRelease = event->type() == QEvent::MouseButtonRelease;
    const bool contextMenu = event->type() == QEvent::ContextMenu;
    if (!mousePress && !mouseRelease && !contextMenu)
        return QObject::eventFilter(watched, event);
    if ((mousePress || mouseRelease) && static_cast<QMouseEvent *>(event)->button() != Qt::RightButton)
        return false;
    QAction *action = nullptr;
    if (auto *button = qobject_cast<QToolButton *>(watched))
        action = button->defaultAction();
    else if (auto *menu = qobject_cast<QMenu *>(watched))
        action = menu->actionAt(contextMenu ? static_cast<QContextMenuEvent *>(event)->pos() : static_cast<QMouseEvent *>(event)->position().toPoint());
    if (!action || !action->isEnabled())
        return false;
    if (auto *menu = qobject_cast<ToggleActionMenu *>(action))
        action = menu->defaultAction();
    const bool builtin = d->builtinToolForAction.contains(action);
    const bool quick = d->quickToolForAction.contains(action);
    const bool latex = action == d->aAddLatexNote || action == d->aAddLatexInlineNote || action == d->aAddLatexCallout || action == d->aAddOrderedCallout;
    const bool stamp = action == d->aSelectCustomStamp || d->aStamp->menu()->actions().contains(action);
    if (!builtin && !quick && !latex && !stamp && action != d->aAddTemplateNote)
        return false;
    // The application toolbars suppress native context menus. Handle the actual
    // right click before that policy, and consume its synthetic menu event so
    // one click opens exactly one dialog. Keyboard context menus still work.
    if (mousePress || (contextMenu && static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Mouse)) {
        event->accept();
        return true;
    }
    // Do not trigger the action: markup actions can modify a text selection and
    // the image action opens a file picker. Right click only edits defaults.
    const QPointer<QAction> target(action);
    if (auto *menu = qobject_cast<QMenu *>(watched))
        menu->close();
    QTimer::singleShot(0, this, [this, target, builtin, quick, latex, stamp]() {
        if (!target)
            return;
        const int previousId = d->selectedBuiltinTool;
        d->annotator->editToolDefaults([&]() {
            if (builtin)
                d->selectTool(d->builtinToolForAction.value(target));
            else if (quick)
                d->annotator->selectQuickTool(d->quickToolForAction.value(target));
            else if (latex)
                d->slotAddLatexNote(target != d->aAddLatexNote, target == d->aAddLatexCallout || target == d->aAddOrderedCallout, target == d->aAddOrderedCallout);
            else if (target == d->aSelectCustomStamp || target == d->aCustomStamp)
                d->annotator->selectStampTool(QString(), true);
            else if (stamp)
                d->annotator->selectBuiltinToolByType(QStringLiteral("stamp"), QString(), PageViewAnnotator::ShowTip::No);
            else
                d->slotAddTemplateNote();
        });
        d->selectedBuiltinTool = previousId;
        d->parseTool(previousId);
    });
    event->accept();
    return true;
}

void AnnotationActionHandler::setToolsEnabled(bool on)
{
    const QList<QAction *> tools = d->agTools->actions();
    for (QAction *ann : tools) {
        ann->setEnabled(on);
    }
    d->aQuickTools->setEnabled(on);
    d->aGeomShapes->setEnabled(on);
    d->aStamp->setEnabled(on);
    d->aSelectCustomStamp->setEnabled(on);
    d->aAddLatexNote->setEnabled(on);
    d->aAddLatexInlineNote->setEnabled(on);
    d->aAddLatexCallout->setEnabled(on);
    d->aAddOrderedCallout->setEnabled(on);
    d->aRenumberCallouts->setEnabled(on);
    const auto *document = qobject_cast<Okular::Document *>(d->annotator->parent());
    d->aExportNumberedCallouts->setEnabled(document && document->isOpened());
    d->aNumberedCalloutFormat->setEnabled(document && document->canEditNumberedCalloutNumbering());
    d->aAddTemplateNote->setEnabled(on);
}

void AnnotationActionHandler::setTextToolsEnabled(bool on)
{
    d->textToolsEnabled = on;
    for (QAction *ann : std::as_const(d->textTools)) {
        ann->setEnabled(on);
    }
    for (QAction *ann : std::as_const(d->textQuickTools)) {
        ann->setEnabled(on);
    }
}

void AnnotationActionHandler::deselectAllAnnotationActions()
{
    QAction *checkedAction = d->agTools->checkedAction();
    if (checkedAction) {
        d->agLastAction = checkedAction;
        checkedAction->trigger(); // action group workaround: using trigger instead of setChecked
    }
}

#include "moc_annotationactionhandler.cpp"
