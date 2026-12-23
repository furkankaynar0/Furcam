#include "EcSub.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace ecsub {

QDoubleSpinBox *spin(double v, double lo, double hi, int dec, const QString &suffix) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    s->setMinimumWidth(120);
    return s;
}

SubDialog::SubDialog(QWidget *parent, const QString &title, const QString &info) : d(parent) {
    d.setWindowTitle(title);
    auto *v = new QVBoxLayout(&d);
    if (!info.isEmpty()) {
        auto *l = new QLabel(info);
        l->setWordWrap(true);
        l->setMinimumWidth(420);
        v->addWidget(l);
    }
    form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    v->addLayout(form);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("TAMAM"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    v->addWidget(bb);
}

bool editFixtures(QWidget *parent, const Bounds &st, OpParams &p) {
    SubDialog s(parent, QStringLiteral("Fikstür Kontrolü"), QStringLiteral("Mengene, pabuç gibi bağlama elemanları kutu olarak girilir. Takım bunlardan Pay kadar uzak durur, "
                                                                          "bağlantılar üstlerinden geçer."));
    auto *on = new QCheckBox(QStringLiteral("Fikstür kontrolü"));
    on->setChecked(p.fixtureCheck);
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({QStringLiteral("X1"), QStringLiteral("Y1"), QStringLiteral("X2"), QStringLiteral("Y2"), QStringLiteral("Üst Z")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(460, 180);
    auto addRow = [table](const OpParams::Fixture &f) {
        const int r = table->rowCount();
        table->insertRow(r);
        const double v[5] = {f.x0, f.y0, f.x1, f.y1, f.top};
        for (int k = 0; k < 5; ++k) table->setItem(r, k, new QTableWidgetItem(QString::number(v[k], 'f', 3)));
    };
    for (const auto &f : p.fixtures) addRow(f);
    auto *btns = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("Ekle"));
    auto *del = new QPushButton(QStringLiteral("Sil"));
    btns->addWidget(add);
    btns->addWidget(del);
    btns->addStretch();
    QObject::connect(add, &QPushButton::clicked, table, [addRow, st] {
        OpParams::Fixture f;
        if (st.valid) {
            f.x0 = st.min.x() - 30;
            f.x1 = st.min.x() - 5;
            f.y0 = st.min.y();
            f.y1 = st.max.y();
            f.top = st.max.z() - 5;
        }
        addRow(f);
    });
    QObject::connect(del, &QPushButton::clicked, table, [table] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });
    auto *clear = spin(p.fixtureClear, 0, 100, 2, QStringLiteral(" mm"));
    s.form->addRow(on);
    s.form->addRow(table);
    s.form->addRow(btns);
    s.form->addRow(QStringLiteral("Pay"), clear);
    if (!s.run()) return false;
    p.fixtureCheck = on->isChecked();
    p.fixtureClear = clear->value();
    p.fixtures.clear();
    for (int r = 0; r < table->rowCount(); ++r) {
        OpParams::Fixture f;
        double v[5] = {0, 0, 0, 0, 0};
        for (int k = 0; k < 5; ++k)
            if (table->item(r, k)) v[k] = table->item(r, k)->text().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        f.x0 = v[0];
        f.y0 = v[1];
        f.x1 = v[2];
        f.y1 = v[3];
        f.top = v[4];
        p.fixtures.push_back(f);
    }
    return true;
}

}  // namespace ecsub
