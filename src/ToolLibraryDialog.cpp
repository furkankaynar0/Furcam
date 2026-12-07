#include "ToolLibraryDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

ToolLibraryDialog::ToolLibraryDialog(const ToolLibrary &lib, QWidget *parent) : QDialog(parent), m_lib(lib) {
    setWindowTitle(QStringLiteral("Takım kütüphanesi"));
    resize(900, 420);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(9);
    m_table->setHorizontalHeaderLabels({QStringLiteral("T"), QStringLiteral("Ad"), QStringLiteral("Tip"),
                                        QStringLiteral("Çap (mm)"), QStringLiteral("Köşe R (mm)"),
                                        QStringLiteral("Sap (mm)"), QStringLiteral("Kesme boyu (mm)"),
                                        QStringLiteral("Taşma (mm)"), QStringLiteral("Tutucu")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &ToolLibraryDialog::editTool);

    auto *btnAdd = new QPushButton(QStringLiteral("Ekle"));
    auto *btnEdit = new QPushButton(QStringLiteral("Düzenle"));
    auto *btnDel = new QPushButton(QStringLiteral("Sil"));
    auto *btnLoad = new QPushButton(QStringLiteral("Dosyadan yükle…"));
    auto *btnSave = new QPushButton(QStringLiteral("Dosyaya kaydet…"));
    connect(btnAdd, &QPushButton::clicked, this, &ToolLibraryDialog::addTool);
    connect(btnEdit, &QPushButton::clicked, this, &ToolLibraryDialog::editTool);
    connect(btnDel, &QPushButton::clicked, this, &ToolLibraryDialog::removeTool);
    connect(btnLoad, &QPushButton::clicked, this, &ToolLibraryDialog::loadFile);
    connect(btnSave, &QPushButton::clicked, this, &ToolLibraryDialog::saveFile);

    auto *side = new QVBoxLayout;
    for (auto *b : {btnAdd, btnEdit, btnDel}) side->addWidget(b);
    side->addSpacing(16);
    side->addWidget(btnLoad);
    side->addWidget(btnSave);
    side->addStretch();

    auto *row = new QHBoxLayout;
    row->addWidget(m_table, 1);
    row->addLayout(side);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(row);
    lay->addWidget(bb);
    refresh();
}

void ToolLibraryDialog::refresh() {
    std::sort(m_lib.tools.begin(), m_lib.tools.end(), [](const Tool &a, const Tool &b) { return a.number < b.number; });
    const QStringList types = toolTypeNames();
    m_table->setRowCount(static_cast<int>(m_lib.tools.size()));
    for (int r = 0; r < static_cast<int>(m_lib.tools.size()); ++r) {
        const Tool &t = m_lib.tools[static_cast<size_t>(r)];
        const QStringList cells = {QString::number(t.number),
                                   t.name,
                                   types.value(static_cast<int>(t.type)),
                                   QString::number(t.diameter, 'g', 6),
                                   QString::number(t.cornerRadius, 'g', 6),
                                   QString::number(t.shankDiameter, 'g', 6),
                                   QString::number(t.fluteLength, 'g', 6),
                                   QString::number(t.stickout, 'g', 6),
                                   t.holder.name};
        for (int c = 0; c < cells.size(); ++c) m_table->setItem(r, c, new QTableWidgetItem(cells[c]));
    }
    m_table->resizeColumnsToContents();
}

bool ToolLibraryDialog::editDialog(Tool &t, const QString &title) {
    QDialog d(this);
    d.setWindowTitle(title);
    auto *form = new QFormLayout;

    auto spin = [](double v, double lo, double hi, int dec = 3) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setValue(v);
        s->setSuffix(QStringLiteral(" mm"));
        return s;
    };
    auto *num = new QSpinBox;
    num->setRange(1, 999);
    num->setValue(t.number);
    auto *name = new QLineEdit(t.name);
    auto *type = new QComboBox;
    type->addItems(toolTypeNames());
    type->setCurrentIndex(static_cast<int>(t.type));
    auto *dia = spin(t.diameter, 0.01, 200);
    auto *rad = spin(t.cornerRadius, 0, 100);
    auto *shank = spin(t.shankDiameter, 0.5, 50);
    auto *flute = spin(t.fluteLength, 0.1, 300);
    auto *stick = spin(t.stickout, 1, 400);
    auto *angle = new QDoubleSpinBox;
    angle->setRange(0, 180);
    angle->setValue(t.pointAngle);
    angle->setSuffix(QStringLiteral("°"));
    auto *pitch = spin(t.pitch, 0, 10);
    auto *flutes = new QSpinBox;
    flutes->setRange(1, 20);
    flutes->setValue(t.flutes);

    // Küre uçlu seçilince köşe radyusunu otomatik çapın yarısı yap
    auto syncBall = [=] {
        if (type->currentIndex() == static_cast<int>(ToolType::BallEndMill)) rad->setValue(dia->value() / 2.0);
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, &d, syncBall);
    QObject::connect(dia, &QDoubleSpinBox::valueChanged, &d, syncBall);

    form->addRow(QStringLiteral("T numarası"), num);
    form->addRow(QStringLiteral("Ad"), name);
    form->addRow(QStringLiteral("Tip"), type);
    form->addRow(QStringLiteral("Kesici çap"), dia);
    form->addRow(QStringLiteral("Köşe radyusu"), rad);
    form->addRow(QStringLiteral("Sap çapı"), shank);
    form->addRow(QStringLiteral("Kesme boyu"), flute);
    form->addRow(QStringLiteral("Pensten taşma"), stick);
    form->addRow(QStringLiteral("Uç / pah açısı"), angle);
    form->addRow(QStringLiteral("Kılavuz adımı"), pitch);
    form->addRow(QStringLiteral("Ağız sayısı"), flutes);
    form->addRow(QStringLiteral("Tutucu"), new QLabel(t.holder.name + QStringLiteral(" (sap en fazla %1 mm)").arg(t.holder.maxShankDiameter)));

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(form);
    lay->addWidget(bb);

    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, [&] {
        Tool c = t;
        c.number = num->value();
        c.name = name->text().trimmed();
        c.type = static_cast<ToolType>(type->currentIndex());
        c.diameter = dia->value();
        c.cornerRadius = rad->value();
        c.shankDiameter = shank->value();
        c.fluteLength = flute->value();
        c.stickout = stick->value();
        c.pointAngle = angle->value();
        c.pitch = pitch->value();
        c.flutes = flutes->value();
        QStringList errs = c.validate();
        for (const auto &o : m_lib.tools)
            if (&o != &t && o.number == c.number) errs << QStringLiteral("T%1 numarası başka bir takımda kullanılıyor.").arg(c.number);
        if (!errs.isEmpty()) {
            QMessageBox::warning(&d, QStringLiteral("Geçersiz takım"), errs.join('\n'));
            return;
        }
        t = c;
        d.accept();
    });
    return d.exec() == QDialog::Accepted;
}

void ToolLibraryDialog::addTool() {
    Tool t;
    t.number = m_lib.nextFreeNumber();
    t.name = QStringLiteral("Yeni takım");
    m_lib.tools.push_back(t);
    if (!editDialog(m_lib.tools.back(), QStringLiteral("Takım ekle"))) m_lib.tools.pop_back();
    refresh();
}

void ToolLibraryDialog::editTool() {
    const int r = m_table->currentRow();
    if (r < 0 || r >= static_cast<int>(m_lib.tools.size())) return;
    editDialog(m_lib.tools[static_cast<size_t>(r)], QStringLiteral("Takımı düzenle"));
    refresh();
}

void ToolLibraryDialog::removeTool() {
    const int r = m_table->currentRow();
    if (r < 0 || r >= static_cast<int>(m_lib.tools.size())) return;
    if (QMessageBox::question(this, QStringLiteral("Takımı sil"),
                              QStringLiteral("T%1 silinsin mi?").arg(m_lib.tools[static_cast<size_t>(r)].number)) != QMessageBox::Yes)
        return;
    m_lib.tools.erase(m_lib.tools.begin() + r);
    refresh();
}

void ToolLibraryDialog::loadFile() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Takım kütüphanesi aç"), {},
                                                      QStringLiteral("Takım kütüphanesi (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    ToolLibrary lib;
    if (!lib.load(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Hata"), err);
        return;
    }
    m_lib = lib;
    refresh();
}

void ToolLibraryDialog::saveFile() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Takım kütüphanesini kaydet"),
                                                      QStringLiteral("takimlar.json"), QStringLiteral("Takım kütüphanesi (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_lib.save(path, &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
}
