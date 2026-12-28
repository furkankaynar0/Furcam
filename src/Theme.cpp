#include <cstdio>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QComboBox>
#include <QScrollBar>
#include <QWheelEvent>
#include <QLabel>
#include <QFormLayout>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>
#include <QEvent>
#include <QLibrary>
#include <QWidget>
#include <QSettings>
#include "Theme.h"
#include "Art.h"
#include "DialogCheck.h"
#include "OpForm.h"

#include <QApplication>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>

namespace {
AppModule g_module = AppModule::Mill;
int g_current = 0;

struct Accent {
    QColor strong, bright, soft, darkStrong, darkSoft;
};
Accent moduleAccent(AppModule m) {
    switch (m) {
    case AppModule::Lathe: return {QColor(0x08776C), QColor(0x0C9A8C), QColor(0xDDF1EE), QColor(0x4CC9BA), QColor(0x17413E)};
    case AppModule::Wire: return {QColor(0x1560BD), QColor(0x1F7AE0), QColor(0xE0ECFA), QColor(0x7DB5F5), QColor(0x1D3A5C)};
    case AppModule::Mill: break;
    }
    return {QColor(0xC4500C), QColor(0xF0641E), QColor(0xFBE9DF), QColor(0xFF9358), QColor(0x4A2A18)};
}

QPalette makePalette(const RibbonColors &c, QColor window, bool dark) {
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, c.text);
    p.setColor(QPalette::Base, c.field);
    p.setColor(QPalette::AlternateBase, dark ? c.field.lighter(112) : QColor::fromRgbF(0.5f * c.field.redF() + 0.5f * c.bg.redF(), 0.5f * c.field.greenF() + 0.5f * c.bg.greenF(), 0.5f * c.field.blueF() + 0.5f * c.bg.blueF()));
    p.setColor(QPalette::Text, c.text);
    p.setColor(QPalette::Button, c.page);
    p.setColor(QPalette::ButtonText, c.text);
    p.setColor(QPalette::Highlight, c.accentSoft);
    p.setColor(QPalette::HighlightedText, c.text);
    p.setColor(QPalette::ToolTipBase, dark ? QColor(0x2E3F4C) : QColor(0x15242F));
    p.setColor(QPalette::ToolTipText, Qt::white);
    p.setColor(QPalette::PlaceholderText, c.disabled);
    p.setColor(QPalette::Link, c.accent);
    p.setColor(QPalette::Light, c.page.lighter(110));
    p.setColor(QPalette::Midlight, c.border.lighter(108));
    p.setColor(QPalette::Mid, c.border);
    p.setColor(QPalette::Dark, c.dim);
    p.setColor(QPalette::Shadow, QColor(0, 0, 0));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, role, c.disabled);
    return p;
}

RibbonColors lightColors(const Accent &a) {
    RibbonColors c;  // başlıktaki varsayılanlar açık temadır
    c.accent = a.strong;
    c.accentBright = a.bright;
    c.accentSoft = a.soft;
    return c;
}

std::vector<Theme> buildThemes() {
    std::vector<Theme> v;
    const Accent a = moduleAccent(g_module);
    {
        Theme t;
        t.name = QStringLiteral("Açık (varsayılan)");
        t.description = QStringLiteral("Aydınlık yüzeyler, programın kendi vurgu rengi");
        t.ribbon = lightColors(a);
        t.view1 = QColor(0xEEF2F5);
        t.view2 = QColor(0xC6D2DB);
        v.push_back(t);
    }
    {
        Theme t;
        t.name = QStringLiteral("Koyu");
        t.description = QStringLiteral("Göz yormayan koyu lacivert, gece çalışması için");
        t.dark = true;
        RibbonColors &c = t.ribbon;
        c.bar = c.page = QColor(0x1C2832);
        c.bg = QColor(0x141D25);
        c.field = QColor(0x24323D);
        c.border = QColor(0x33434F);
        c.text = QColor(0xE9EFF3);
        c.dim = QColor(0xA3B3BF);
        c.accent = a.darkStrong;
        c.accentBright = a.bright;
        c.accentSoft = a.darkSoft;
        c.accentOn = QColor(0x15242F);
        c.disabled = QColor(0x63737F);
        c.sel = QColor(0xE9EFF3);
        c.selText = QColor(0x15242F);
        c.head = QColor(0x0C141B);
        c.headBack = QColor(0x3A4B58);
        c.card1 = QColor(0x3A4B58);
        c.card2 = QColor(0x273641);
        c.ok = QColor(0x5CCB8F);
        c.warn = QColor(0xF2B45C);
        t.view1 = QColor(0x33434F);
        t.view2 = QColor(0x1A252E);
        v.push_back(t);
    }
    {
        Theme t;
        t.name = QStringLiteral("Mavi");
        t.description = QStringLiteral("Mavi tonlu yüzeyler");
        RibbonColors &c = t.ribbon;
        c = lightColors(moduleAccent(AppModule::Wire));
        c.bar = c.page = QColor(0xF2F7FD);
        c.bg = QColor(0xDCE8F5);
        c.border = QColor(0xB9CDE3);
        c.text = QColor(0x142A46);
        c.dim = QColor(0x4B6687);
        c.sel = c.head = QColor(0x173B66);
        c.headBack = QColor(0x54759B);
        c.card1 = QColor(0xEDF4FC);
        c.card2 = QColor(0xD0E0F1);
        t.view1 = QColor(0xE6EFF9);
        t.view2 = QColor(0xB7CCE3);
        v.push_back(t);
    }
    {
        Theme t;
        t.name = QStringLiteral("Grafit");
        t.description = QStringLiteral("Orta gri, turuncu vurgulu atölye teması");
        RibbonColors &c = t.ribbon;
        c = lightColors(moduleAccent(AppModule::Mill));
        c.bar = c.page = QColor(0xDFE2E6);
        c.bg = QColor(0xC7CCD2);
        c.field = QColor(0xF1F3F5);
        c.border = QColor(0xAAB1B9);
        c.text = QColor(0x1B2126);
        c.dim = QColor(0x4A545D);
        c.accent = QColor(0xAF4408);
        c.accentSoft = QColor(0xF3D7C6);
        c.sel = c.head = QColor(0x2A3138);
        c.headBack = QColor(0x646E78);
        c.card1 = QColor(0xEFF1F3);
        c.card2 = QColor(0xCDD3D9);
        t.view1 = QColor(0xC9CFD6);
        t.view2 = QColor(0x9AA4AE);
        v.push_back(t);
    }
    {
        Theme t;
        t.name = QStringLiteral("Çelik Yeşil");
        t.description = QStringLiteral("Yumuşak yeşil tonlar, yeşil vurgu");
        RibbonColors &c = t.ribbon;
        c = lightColors(moduleAccent(AppModule::Lathe));
        c.bar = c.page = QColor(0xF3F9F6);
        c.bg = QColor(0xDDEAE3);
        c.border = QColor(0xB7CDC1);
        c.text = QColor(0x15302A);
        c.dim = QColor(0x4B6A5F);
        c.sel = c.head = QColor(0x17403A);
        c.headBack = QColor(0x567C73);
        c.card1 = QColor(0xEFF7F3);
        c.card2 = QColor(0xD2E3DA);
        t.view1 = QColor(0xE8F1EC);
        t.view2 = QColor(0xBDD0C6);
        v.push_back(t);
    }
    for (Theme &t : v) t.palette = makePalette(t.ribbon, t.dark ? QColor(0x1C2832) : t.ribbon.page, t.dark);
    return v;
}

// Bütün pencerelerin ortak stili
QString appStyle(const RibbonColors &colors) {
    return ribbonFill(QStringLiteral(R"(
QToolTip { background: @tip; color: white; border: none; padding: 5px 8px; }
QStatusBar { background: @page; border-top: 1px solid @border; color: @dim; }
QStatusBar::item { border: none; }
QMainWindow::separator { background: @border; width: 1px; height: 1px; }
QDockWidget { font-family: '@cond'; font-weight: bold; }
QDockWidget::title { background: @page; padding: 7px 10px; text-align: left; }
QDockWidget > QWidget { background: @page; }
QToolBar { background: @page; border: none; }
QMainWindow::separator:hover { background: @accentBright; }

QToolButton[sectionHead="true"], QToolButton[sectionHead="true"]:checked { background: @bg; border: none; border-radius: 8px; padding: 4px 10px; font-family: '@cond'; font-weight: bold; font-size: 16px; text-align: left; }
QToolButton[sectionHead="true"]:hover { background: @accentSoft; }

QPushButton { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @field, stop:1 @fieldLow); color: @text; border: 1px solid @control; border-radius: 7px; padding: 4px 14px; min-height: 20px; }
QPushButton:hover { border-color: @accentBright; }
QPushButton:pressed, QPushButton:checked { background: @accentSoft; border-color: @accentBright; }
QPushButton#ok, QDialogButtonBox QPushButton#ok, QDialogButtonBox QPushButton:default { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @accentHi, stop:1 @accent); border-color: @accent; color: @onAccent; font-weight: bold; }
QPushButton#ok:disabled, QDialogButtonBox QPushButton#ok:disabled, QDialogButtonBox QPushButton:default:disabled { background: @bg; color: @disabled; border-color: @border; }
QPushButton#ok:hover, QDialogButtonBox QPushButton:default:hover { background: @accentBright; border-color: @accentBright; }
QDialogButtonBox { button-layout: 3; }
QToolButton#simPlay { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @accentHi, stop:1 @accent); border: 1px solid @accent; border-radius: 8px; }
QToolButton#simPlay:hover { background: @accentBright; border-color: @accentBright; }
QPushButton:disabled { background: @bg; color: @disabled; border-color: @border; }
QToolButton { border: 1px solid transparent; border-radius: 6px; padding: 3px; color: @text; }
QToolButton:hover { background: @bg; }
QToolButton:pressed, QToolButton:checked { background: @accentSoft; border-color: @accentBright; }
QToolButton:disabled { color: @disabled; }
QToolButton[popupMode="1"] { padding-right: 15px; }
QToolButton[noArrow="true"]::menu-indicator { image: none; width: 0; }
QToolButton::menu-button { border: none; width: 14px; }
QToolButton::menu-indicator { image: url(:/ikon/ok-asagi.png); subcontrol-origin: padding; subcontrol-position: bottom right; width: 9px; height: 9px; }

QLineEdit, QAbstractSpinBox, QComboBox { background: @field; color: @text; border: 1px solid @control; border-radius: 6px; padding: 2px 7px; min-height: 21px;
    selection-background-color: @accent; selection-color: @onAccent; }
QLineEdit:hover, QAbstractSpinBox:hover, QComboBox:hover { border-color: @dim; }
QLineEdit:focus, QAbstractSpinBox:focus, QComboBox:focus { border-color: @accentBright; }
QLineEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled { background: @bg; color: @disabled; border-color: @border; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit { border: none; background: transparent; padding: 0; min-height: 0; }
QAbstractSpinBox { padding-right: 18px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin: border; width: 17px; border: none; background: transparent; }
QAbstractSpinBox::up-button { subcontrol-position: top right; margin-top: 2px; }
QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin-bottom: 2px; }
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: @bg; border-radius: 4px; }
QAbstractSpinBox::up-arrow { image: url(:/ikon/ok-yukari.png); width: 9px; height: 9px; }
QAbstractSpinBox::down-arrow { image: url(:/ikon/ok-asagi.png); width: 9px; height: 9px; }
QAbstractSpinBox[buttonSymbols="2"] { padding-right: 7px; }
QComboBox { padding-right: 20px; }
QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: center right; width: 20px; border: none; }
QComboBox::down-arrow { image: url(:/ikon/ok-asagi.png); width: 11px; height: 11px; }
QComboBox QAbstractItemView { background: @field; color: @text; border: 1px solid @border; selection-background-color: @accentSoft; selection-color: @text; outline: none; }
QPlainTextEdit, QTextEdit, QTextBrowser { background: @field; color: @text; border: 1px solid @border; border-radius: 6px;
    selection-background-color: @accent; selection-color: @onAccent; }

QDialogButtonBox { button-layout: 3; }
QCheckBox, QRadioButton { spacing: 8px; }
QCheckBox::indicator, QGroupBox::indicator { width: 15px; height: 15px; border: 1px solid @tick; border-radius: 4px; background: @field; }
QRadioButton::indicator { width: 15px; height: 15px; border: 1px solid @tick; border-radius: 8px; background: @field; }
QCheckBox::indicator:hover, QRadioButton::indicator:hover { border-color: @accentBright; }
QCheckBox::indicator:checked, QGroupBox::indicator:checked { background: @accent; border-color: @accent; image: url(:/ikon/onay.png); }
QRadioButton::indicator:checked { border: 5px solid @accent; width: 7px; height: 7px; }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { background: @bg; border-color: @border; }
QCheckBox[fcSwitch="true"] { min-height: 24px; }
QCheckBox[fcSwitch="true"]::indicator { width: 38px; height: 22px; border: none; border-radius: 11px; background: @tick; image: url(:/ikon/anahtar-kapali.png); }
QCheckBox[fcSwitch="true"]::indicator:checked { background: @accent; image: url(:/ikon/anahtar-acik.png); }
QCheckBox[fcSwitch="true"]::indicator:disabled { background: @border; }

QGroupBox { border: 1px solid @border; border-radius: 9px; margin-top: 12px; padding: 12px 8px 8px 8px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 10px; padding: 0 5px; color: @text; font-family: '@cond'; font-weight: bold; }

QTabWidget::pane { border: 1px solid @border; border-radius: 9px; top: -1px; background: @page; }
QTabBar { qproperty-drawBase: 0; }
QTabBar::tab { background: transparent; color: @dim; padding: 6px 14px; margin: 2px 2px 4px 2px; border-radius: 7px; font-family: '@cond'; font-weight: bold; }
QTabBar::tab:hover { background: @bg; }
QTabBar::tab:selected { background: @sel; color: @selText; }
QTabBar::tab:disabled { color: @disabled; }

QMenu { background: @page; color: @text; border: 1px solid @border; padding: 5px; }
QMenu::item { padding: 6px 26px 6px 10px; border-radius: 6px; }
QMenu::icon { padding-left: 8px; }
QMenu::item:selected { background: @accentSoft; }
QMenu::item:disabled { color: @disabled; }
QMenu::separator { height: 1px; background: @border; margin: 5px 8px; }
QMenu::right-arrow { image: url(:/ikon/ok-sag.png); width: 10px; height: 10px; margin-right: 6px; }

QAbstractItemView { background: @field; color: @text; border: 1px solid @border; border-radius: 6px; outline: none;
    selection-background-color: @accentSoft; selection-color: @text; gridline-color: @border; }
QTreeView::item, QListView::item { min-height: 23px; }
QTreeView::item:hover, QListView::item:hover, QTableView::item:hover { background: @bg; }
QTreeView::item:selected, QListView::item:selected, QTableView::item:selected { background: @accentSoft; color: @text; }
QHeaderView { background: @page; border: none; }
QHeaderView::section { background: @page; color: @dim; border: none; border-bottom: 1px solid @border; padding: 5px 7px; font-family: '@cond'; font-weight: bold; }

QScrollBar:vertical { background: transparent; width: 11px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 11px; margin: 0; }
QScrollBar::handle { background: @scroll; border-radius: 4px; margin: 2px; }
QScrollBar::handle:vertical { min-height: 30px; }
QScrollBar::handle:horizontal { min-width: 30px; }
QScrollBar::handle:hover { background: @dim; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QSlider::groove:horizontal { height: 6px; background: @border; border-radius: 3px; }
QSlider::sub-page:horizontal { background: @accentBright; border-radius: 3px; }
QSlider::handle:horizontal { background: @field; border: 3px solid @accent; width: 11px; height: 11px; margin: -6px 0; border-radius: 8px; }
QProgressBar { background: @bg; border: none; border-radius: 6px; text-align: center; min-height: 14px; color: @text; }
QProgressBar::chunk { background: @accentBright; border-radius: 6px; }
)"), colors);
}

// Ana ekranların sade görünümü: ortak stilin üstüne gelir (küçük köşe, düz yüzey, altı çizili sekme, onay kutusu)
QString flatStyle(const RibbonColors &colors) {
    return appStyle(colors) + ribbonFill(QStringLiteral(R"(
QToolButton[sectionHead="true"], QToolButton[sectionHead="true"]:checked { border-radius: 3px; font-size: 14px; }
QPushButton { background: @field; border-radius: 3px; }
QPushButton#ok, QDialogButtonBox QPushButton#ok, QDialogButtonBox QPushButton:default { background: @accent; }
QToolButton, QLineEdit, QAbstractSpinBox, QComboBox, QPlainTextEdit, QTextEdit, QTextBrowser, QAbstractItemView { border-radius: 3px; }
QToolButton:pressed, QToolButton:checked { border-color: transparent; }
QCheckBox::indicator, QGroupBox::indicator { border-radius: 2px; }
QCheckBox[fcSwitch="true"] { min-height: 22px; }
QCheckBox[fcSwitch="true"]::indicator { width: 15px; height: 15px; border: 1px solid @tick; border-radius: 2px; background: @field; image: none; }
QCheckBox[fcSwitch="true"]::indicator:checked { background: @accent; border-color: @accent; image: url(:/ikon/onay.png); }
QCheckBox[fcSwitch="true"]::indicator:disabled { background: @bg; border-color: @border; }
QGroupBox, QTabWidget::pane { border-radius: 3px; }
QTabBar::tab { padding: 6px 12px 5px 12px; margin: 0 2px 0 0; border: none; border-bottom: 2px solid transparent; border-radius: 0; font-family: '@ui'; font-weight: normal; }
QTabBar::tab:selected { background: transparent; color: @text; border-bottom: 2px solid @accent; }
QProgressBar, QProgressBar::chunk { border-radius: 3px; }
)").replace(QStringLiteral("@ui"), art::uiFont().family()), colors);
}

constexpr char kFlat[] = "fcFlat", kFlatExtra[] = "fcFlatExtra";
void dressFlat(QWidget *w) {
    const RibbonColors c = flatColors();
    w->setPalette(makePalette(c, c.page, currentTheme().dark));
    w->setStyleSheet(flatStyle(c) + w->property(kFlatExtra).toString());
}

// Fare tekerleği hiçbir değeri değiştirmez: olay kutuya değil arkasındaki panele gider, panel kayar
class WheelGuard : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *o, QEvent *e) override {
        if (e->type() != QEvent::Wheel) return false;
        const bool value = qobject_cast<QAbstractSpinBox *>(o) || qobject_cast<QComboBox *>(o) || (qobject_cast<QAbstractSlider *>(o) && !qobject_cast<QScrollBar *>(o));
        if (value) e->ignore();
        return value;
    }
};
}  // namespace

RibbonColors flatColors() {
    RibbonColors c = currentTheme().ribbon;
    if (g_current != 0) return c;  // öteki temaların kendi renkleri kalır
    c.bar = c.page = QColor(0xF5F6F7);
    c.bg = QColor(0xE9EBED);
    c.border = QColor(0xCBD0D4);
    c.text = QColor(0x1D2327);
    c.dim = QColor(0x59636B);
    if (g_module == AppModule::Mill) c.accentSoft = QColor(0xF7E6DC);
    return c;
}

std::pair<QColor, QColor> flatView() {
    if (g_current != 0) return {currentTheme().view1, currentTheme().view2};
    return {QColor(0xE4E7E9), QColor(0xD3D8DC)};
}

QFont flatFont() {
    QFont f = art::uiFont();
    f.setPointSizeF(9.75);
    return f;
}

void makeFlat(QWidget *w, const QString &extra) {
    w->setProperty(kFlat, true);
    w->setProperty(kFlatExtra, extra);
    w->setFont(flatFont());
    dressFlat(w);
}

void refreshFlat(QWidget *window) {
    for (QWidget *w : window->findChildren<QWidget *>())
        if (w->property(kFlat).toBool()) dressFlat(w);
}

#ifdef Q_OS_WIN
namespace {
// Pencere başlığı Windows 11'de temanın renginde: açılır pencerede öndeki koyu, arkada kalan soluk (eski Windows'ta etkisiz)
class CaptionPainter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *o, QEvent *e) override {
        const QEvent::Type t = e->type();
        if (o->isWidgetType() && (t == QEvent::Show || t == QEvent::WindowActivate || t == QEvent::WindowDeactivate || t == QEvent::StyleChange)) {
            auto *w = static_cast<QWidget *>(o);
            if (w->isWindow() && w->testAttribute(Qt::WA_WState_Created) && (w->windowType() == Qt::Dialog || w->windowType() == Qt::Window))
                paint(w, t != QEvent::WindowDeactivate && (t == QEvent::Show || w->isActiveWindow() || t == QEvent::WindowActivate));
        }
        return QObject::eventFilter(o, e);
    }

private:
    static void paint(QWidget *w, bool front) {
        using Fn = long(__stdcall *)(void *, unsigned long, const void *, unsigned long);
        static const Fn set = reinterpret_cast<Fn>(QLibrary::resolve(QStringLiteral("dwmapi"), "DwmSetWindowAttribute"));
        if (!set) return;
        const RibbonColors &c = currentTheme().ribbon;
        const bool dialog = w->windowType() == Qt::Dialog;
        const QColor bg = dialog ? (front ? c.head : c.headBack) : c.page, fg = dialog ? QColor(Qt::white) : c.text;
        const unsigned long caption = bg.red() | bg.green() << 8 | bg.blue() << 16, text = fg.red() | fg.green() << 8 | fg.blue() << 16;
        void *h = reinterpret_cast<void *>(w->winId());
        set(h, 35, &caption, sizeof caption);  // DWMWA_CAPTION_COLOR
        set(h, 36, &text, sizeof text);        // DWMWA_TEXT_COLOR
    }
};
}  // namespace
#endif

namespace {
// Bütün küçük pencereler aynı görünür: Türkçe düğmeler, anahtar biçimli açma kapama, aynı kenar boşluğu
class DialogDresser : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *o, QEvent *e) override {
        if (e->type() == QEvent::Show && o->isWidgetType())
            if (auto *d = qobject_cast<QDialog *>(o); d && !d->property("fcDressed").toBool() && !qobject_cast<QFileDialog *>(o)) {
                d->setProperty("fcDressed", true);
                dress(d);
                // Belge görüntüsü: FURCAM_POPSHOT=dosya.png açılan ilk pencereyi kaydeder ve kapatır
                static bool taken = false;
                if (const QString shot = qEnvironmentVariable("FURCAM_POPSHOT"); !shot.isEmpty() && !taken && !d->inherits("QProgressDialog")) {
                    taken = true;
                    QTimer::singleShot(500, d, [d, shot] {
                        d->grab().save(shot);
                        for (const QString &c : dialogcheck::clipped(d)) fprintf(stderr, "kesik: %s\n", qPrintable(c));
                        d->reject();
                    });
                }
            }
        return QObject::eventFilter(o, e);
    }

private:
    static void dress(QDialog *d) {
        static const std::pair<QDialogButtonBox::StandardButton, const char *> names[] = {
            {QDialogButtonBox::Ok, "Tamam"}, {QDialogButtonBox::Cancel, "Vazgeç"}, {QDialogButtonBox::Close, "Kapat"},
            {QDialogButtonBox::Yes, "Evet"}, {QDialogButtonBox::No, "Hayır"}, {QDialogButtonBox::Save, "Kaydet"},
            {QDialogButtonBox::Discard, "Kaydetme"}, {QDialogButtonBox::Apply, "Uygula"}, {QDialogButtonBox::Reset, "Sıfırla"},
            {QDialogButtonBox::YesToAll, "Hepsine evet"}, {QDialogButtonBox::NoToAll, "Hepsine hayır"}, {QDialogButtonBox::Retry, "Yeniden dene"}};
        // Kendi yazısı verilmiş düğmelere (ör. Oluştur) dokunulmaz
        static const QStringList plain = {QStringLiteral("OK"), QStringLiteral("CANCEL"), QStringLiteral("CLOSE"), QStringLiteral("YES"), QStringLiteral("NO"), QStringLiteral("SAVE"),
                                          QStringLiteral("DISCARD"), QStringLiteral("DON'T SAVE"), QStringLiteral("CLOSE WITHOUT SAVING"), QStringLiteral("APPLY"), QStringLiteral("RESET"),
                                          QStringLiteral("YES TO ALL"), QStringLiteral("NO TO ALL"), QStringLiteral("RETRY"), QStringLiteral("TAMAM"), QStringLiteral("İPTAL"), QStringLiteral("IPTAL")};
        for (QDialogButtonBox *bb : d->findChildren<QDialogButtonBox *>())
            for (const auto &[id, name] : names)
                if (QPushButton *b = bb->button(id)) {
                    b->setIcon(QIcon());
                    const QString t = b->text().remove(QLatin1Char('&'));
                    if (plain.contains(t.toUpper()) || t == QStringLiteral("İptal")) b->setText(QString::fromUtf8(name));
                }
        // Enter her zaman Tamam'dır: solda durduğu için Vazgeç varsayılan olmasın
        if (!qobject_cast<QMessageBox *>(d))
            for (QDialogButtonBox *bb : d->findChildren<QDialogButtonBox *>())
                if (QPushButton *ok = bb->button(QDialogButtonBox::Ok)) {
                    for (QAbstractButton *b : bb->buttons())
                        if (auto *p = qobject_cast<QPushButton *>(b); p && p != ok) {
                            p->setAutoDefault(false);
                            p->setDefault(false);
                        }
                    ok->setAutoDefault(true);
                    ok->setDefault(true);
                }
        for (QPushButton *b : d->findChildren<QPushButton *>()) {
            if (b->text() == QStringLiteral("TAMAM")) b->setText(QStringLiteral("Tamam"));
            else if (b->text() == QStringLiteral("İptal") && !d->inherits("QProgressDialog")) b->setText(QStringLiteral("Vazgeç"));
        }
        for (QCheckBox *c : d->findChildren<QCheckBox *>())
            if (!c->isTristate() && !c->property("fcSwitch").isValid()) {
                makeSwitch(c);
            }
        // Etiketler solda hizalı, kutular aynı genişlikte
        for (QFormLayout *f : d->findChildren<QFormLayout *>()) {
            f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            for (int r = 0; r < f->rowCount(); ++r)
                if (QLayoutItem *it = f->itemAt(r, QFormLayout::LabelRole))
                    if (auto *t = qobject_cast<QLabel *>(it->widget()); t && !t->wordWrap() && t->text().size() < 60 && !t->text().contains(QLatin1Char('<'))) t->setText(sentenceCase(t->text()));
        }
        // Mesaj kutusunun simgesi programın çizgi simgeleriyle aynı aileden
        if (auto *mb = qobject_cast<QMessageBox *>(d); mb && mb->icon() != QMessageBox::NoIcon) {
            const RibbonColors &c = currentTheme().ribbon;
            const bool bad = mb->icon() == QMessageBox::Critical, warn = mb->icon() == QMessageBox::Warning;
            const QString name = bad || warn ? QStringLiteral("triangle-alert") : mb->icon() == QMessageBox::Question ? QStringLiteral("circle-help") : QStringLiteral("info");
            const QColor col = bad ? (currentTheme().dark ? QColor(0xFF8A80) : QColor(0xC62828)) : warn ? c.warn : c.accent;
            mb->setIconPixmap(art::line(name, col).pixmap(QSize(36, 36), mb->devicePixelRatioF()));
        }
        QLayout *l = d->layout();
        if (l && !qobject_cast<QMessageBox *>(d) && !d->findChild<QWidget *>(QStringLiteral("fcBottom"))) {
            const QMargins m = l->contentsMargins();
            if (m.left() > 0 && m.left() < 16) l->setContentsMargins(16, std::max(12, m.top()), 16, 14);
            if (l->spacing() >= 0 && l->spacing() < 8) l->setSpacing(8);
            l->invalidate();
            QSize need = l->totalMinimumSize();
            // Boyu koddan verilmemiş pencere içeriğinin tam ölçüsünde açılır (düğmeler ve boşluklar az önce büyüdü)
            if (!d->testAttribute(Qt::WA_Resized)) need = need.expandedTo(l->totalSizeHint());
            if (l->hasHeightForWidth()) need.setHeight(std::max(need.height(), l->totalHeightForWidth(std::max(d->width(), need.width()))));
            if (d->screen()) need = need.boundedTo(d->screen()->availableSize() - QSize(20, 60));
            if (!d->isMaximized() && (d->width() < need.width() || d->height() < need.height())) d->resize(d->size().expandedTo(need));
        }
    }
};
}  // namespace

void makeSwitch(QCheckBox *c) {
    c->setProperty("fcSwitch", true);
    c->style()->unpolish(c);
    c->style()->polish(c);
    QEvent e(QEvent::StyleChange);  // Qt ölçüyü saklar; yalnız bu olayda yeniden hesaplar
    QCoreApplication::sendEvent(c, &e);
    c->updateGeometry();
}

int wheelSelfTest(QWidget *window) {
    int bad = 0, count = 0;
    const auto turn = [](QWidget *w, int delta) {
        const QPointF at = w->rect().center();
        QWheelEvent e(at, w->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(w, &e);
        return e.isAccepted();  // kabul edilmeyen olay Qt'de üstteki panele geçer, panel kayar
    };
    const auto check = [&](QWidget *w, auto value) {
        const auto was = value();
        w->setFocus();  // yazarken de değişmemeli
        const bool eaten = turn(w, 120) | turn(w, -240);
        ++count;
        if (value() == was && !eaten) return;
        ++bad;
        fprintf(stderr, "tekerlek kutuda kaldı: %s %s\n", w->metaObject()->className(), qPrintable(w->toolTip().left(60)));
    };
    for (auto *s : window->findChildren<QAbstractSpinBox *>()) check(s, [s] { return s->text(); });
    for (auto *c : window->findChildren<QComboBox *>()) check(c, [c] { return c->currentIndex(); });
    for (auto *s : window->findChildren<QAbstractSlider *>())
        if (!qobject_cast<QScrollBar *>(s)) check(s, [s] { return s->value(); });
    fprintf(stderr, "tekerlek: %d kutu, %d hata\n", count, bad);
    return bad;
}

void openForShot(QWidget *w) {
    const QString name = qEnvironmentVariable("FURCAM_POP");
    if (name.isEmpty()) return;
    for (QAction *a : w->findChildren<QAction *>())
        if (a->text().remove(QLatin1Char('&')).simplified() == name) return a->trigger();
}

void setAppModule(AppModule m) {
    g_module = m;
    // Pencere parçaları doğru yazı tipiyle kurulsun
    art::loadFonts();
    QApplication::setFont(art::uiFont());
}
AppModule appModule() { return g_module; }

const std::vector<Theme> &themes() {
    static AppModule built = g_module;
    static std::vector<Theme> list = buildThemes();
    if (built != g_module) {
        built = g_module;
        list = buildThemes();
    }
    return list;
}

const Theme &currentTheme() { return themes()[size_t(g_current)]; }

QString dialogStripStyle() {
    const RibbonColors &c = currentTheme().ribbon;
    return QStringLiteral("#fcStrip{background:%1;border-bottom:1px solid %2;}"
                          "#fcStrip QToolButton{background:transparent;border:none;border-radius:8px;margin:5px 0 5px 4px;}"
                          "#fcStrip QToolButton:hover{background:%3;}"
                          "#fcStrip QToolButton:checked{background:%4;border:1px solid %5;}")
        .arg(c.page.name(), c.border.name(), c.bg.name(), c.accentSoft.name(), c.accentBright.name());
}

QString dialogFootStyle() {
    const RibbonColors &c = currentTheme().ribbon;
    return QStringLiteral("#fcBottom{background:%1;border-top:1px solid %2;}"
                          "#fcBottom QPushButton{min-width:104px;min-height:24px;}"
                          "#fcBottom QPushButton#ok{background:%3;border:1px solid %3;color:%4;font-weight:bold;}"
                          "#fcBottom QPushButton#ok:hover{background:%5;}"
                          "#fcBottom #help{min-width:28px;max-width:28px;min-height:28px;max-height:28px;padding:0;border-radius:14px;"
                          "background:%6;border:none;color:%7;font-weight:bold;font-size:15px;}")
        .arg(c.page.name(), c.border.name(), c.accent.name(), c.accentOn.name(), c.accentBright.name(), c.bg.name(), c.text.name());
}

const Theme &savedTheme() {
    const int i = QSettings().value(QStringLiteral("ui/theme"), 0).toInt();
    return themes()[i >= 0 && i < int(themes().size()) ? size_t(i) : 0];
}

QIcon themeSwatch(const Theme &t) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(t.ribbon.dim, 1));
    p.setBrush(t.ribbon.page);
    p.drawRoundedRect(QRectF(2.5, 2.5, 27, 27), 7, 7);
    p.setPen(Qt::NoPen);
    p.setBrush(t.ribbon.sel);
    p.drawRoundedRect(QRectF(7, 7, 18, 6), 3, 3);
    p.setBrush(t.view2);
    p.drawRoundedRect(QRectF(7, 16, 8, 9), 2, 2);
    p.setBrush(t.ribbon.accentBright);
    p.drawEllipse(QPointF(21, 20.5), 4, 4);
    return QIcon(pm);
}

void applyAppTheme(const Theme &t) {
    // Aynı tema zaten kuruluysa (açılışta iki kez istenir) bütün pencerelerin stilini yeniden hesaplatma
    static QString applied;
    if (applied == t.name && !qApp->styleSheet().isEmpty()) return;
    applied = t.name;
    for (size_t i = 0; i < themes().size(); ++i)
        if (themes()[i].name == t.name) g_current = int(i);
    art::loadFonts();
#ifdef Q_OS_WIN
    static auto *caption = new CaptionPainter(qApp);
    qApp->installEventFilter(caption);
#endif
    static auto *dresser = new DialogDresser(qApp);
    qApp->installEventFilter(dresser);
    static auto *wheel = new WheelGuard(qApp);
    qApp->installEventFilter(wheel);
    qApp->setStyleSheet(QString());
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setFont(art::uiFont());
    QApplication::setPalette(t.palette);
    qApp->setStyleSheet(appStyle(t.ribbon));
}
