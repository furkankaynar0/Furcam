#include "WireResumeDialog.h"
#include "DialogUndo.h"

#include "Theme.h"
#include "WireDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace {
double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
}  // namespace

// Biten kısım gri, devam programının keseceği kısım turuncu
class WireResumeDialog::View : public QWidget {
public:
    explicit View(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(380, 360); setCursor(Qt::CrossCursor); }
    std::function<void(int cut, double at)> picked;
    void set(const std::vector<wire::Cut> *cuts, int cut, double at, const wire::Resume *plan) {
        m_cuts = cuts; m_cut = cut; m_at = at; m_plan = plan;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const Theme &th = currentTheme();
        QLinearGradient bg(0, 0, 0, height());
        bg.setColorAt(0, th.view1);
        bg.setColorAt(1, th.view2);
        g.fillRect(rect(), bg);
        if (!m_cuts || m_cuts->empty()) return;
        QPointF a(1e18, 1e18), b(-1e18, -1e18);
        std::vector<std::vector<QPointF>> pts;
        for (const wire::Cut &c : *m_cuts) {
            pts.push_back(wire::tessellate(c, 0.02));
            pts.back().push_back(c.start);
            for (const QPointF &p : pts.back()) {
                a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())};
                b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
            }
            pts.back().pop_back();
        }
        m_k = std::min((width() - 60) / std::max(1e-3, b.x() - a.x()), (height() - 60) / std::max(1e-3, b.y() - a.y()));
        m_o = {width() / 2.0 - (a.x() + b.x()) / 2 * m_k, height() / 2.0 + (a.y() + b.y()) / 2 * m_k};
        const auto T = [&](QPointF p) { return QPointF(m_o.x() + p.x() * m_k, m_o.y() - p.y() * m_k); };
        const auto draw = [&](const std::vector<QPointF> &v, const QPen &pen) {
            if (v.size() < 2) return;
            QPainterPath pp(T(v[0]));
            for (size_t i = 1; i < v.size(); ++i) pp.lineTo(T(v[i]));
            g.setPen(pen);
            g.setBrush(Qt::NoBrush);
            g.drawPath(pp);
        };
        const QColor done(0x9A, 0xA6, 0xB2), todo = th.ribbon.accentBright;
        for (int i = 0; i < int(pts.size()); ++i) {
            if ((*m_cuts)[size_t(i)].relief && i != m_cut) continue;  // ağızla üst üste
            draw(pts[size_t(i)], QPen(i < m_cut ? done : todo, i == m_cut ? 3 : 2));
            if (i != m_cut || m_at <= 0) continue;
            std::vector<QPointF> v{pts[size_t(i)].front()};  // kesilmiş kısım
            double L = 0;
            for (size_t k = 1; k < pts[size_t(i)].size() && L < m_at; ++k) {
                const QPointF p = pts[size_t(i)][k - 1], q = pts[size_t(i)][k];
                const double l = dist(p, q);
                v.push_back(L + l > m_at ? p + (q - p) * ((m_at - L) / l) : q);
                L += l;
            }
            draw(v, QPen(done, 4));
        }
        if (!m_plan || m_plan->program.runs.empty()) return;
        const auto dot = [&](QPointF p, const QColor &c, const QString &t, bool below) {
            const QPointF q = T(p);
            g.setPen(QPen(Qt::white, 2));
            g.setBrush(c);
            g.drawEllipse(q, 6, 6);
            const QRectF r = QRectF(g.fontMetrics().boundingRect(t)).adjusted(-6, -3, 6, 3);
            QPointF at(q.x() + 12, below ? q.y() + 12 + r.height() : q.y() - 12);
            if (at.x() + r.width() > width() - 4) at.setX(q.x() - 12 - r.width());
            at.setY(std::clamp(at.y(), r.height() + 2, height() - 4.0));
            const QRectF box(at - QPointF(0, r.height()), r.size());
            g.setPen(QPen(currentTheme().ribbon.border, 1));
            g.setBrush(currentTheme().ribbon.field);
            g.drawRoundedRect(box, 5, 5);
            g.setPen(currentTheme().ribbon.text);
            g.drawText(box, Qt::AlignCenter, t);
        };
        dot(m_plan->start, QColor(0x1F, 0x9D, 0x55), QStringLiteral("Tel buradan takılır"), false);
        if (m_plan->backwards) dot(m_plan->brk, QColor(0xD9, 0x2D, 0x20), QStringLiteral("Kalınan yer"), true);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (!m_cuts || !picked) return;
        double best = 14 / std::max(1e-9, m_k);
        int cut = -1;
        double at = 0;
        const QPointF w((e->position().x() - m_o.x()) / m_k, (m_o.y() - e->position().y()) / m_k);
        for (int i = 0; i < int(m_cuts->size()); ++i) {
            if ((*m_cuts)[size_t(i)].relief && i != m_cut) continue;
            const std::vector<QPointF> v = wire::tessellate((*m_cuts)[size_t(i)], 0.02);
            double L = 0;
            for (size_t k = 1; k < v.size(); ++k) {
                const QPointF t = v[k] - v[k - 1];
                const double l = std::hypot(t.x(), t.y());
                const double u = l > 1e-12 ? std::clamp(QPointF::dotProduct(w - v[k - 1], t) / (l * l), 0.0, 1.0) : 0;
                if (const double d = dist(w, v[k - 1] + t * u); d < best) best = d, cut = i, at = L + u * l;
                L += l;
            }
        }
        if (cut >= 0) picked(cut, at);
    }

private:
    const std::vector<wire::Cut> *m_cuts = nullptr;
    const wire::Resume *m_plan = nullptr;
    int m_cut = 0;
    double m_at = 0, m_k = 1;
    QPointF m_o;
};

WireResumeDialog::WireResumeDialog(WireDialog *w)
    : QDialog(w->window()), m_wire(w), m_s(w->currentSettings()), m_cuts(w->cuts()), m_prog(wire::schedule(m_cuts, m_s)) {
    setWindowTitle(QStringLiteral("Kaldığı Yerden Devam"));
    auto *v = new QVBoxLayout(this);
    auto *h = new QHBoxLayout;
    v->addLayout(h, 1);
    auto *left = new QVBoxLayout;
    h->addLayout(left, 0);
    auto *g1 = new QGroupBox(QStringLiteral("Tezgah nerede durdu?"));
    g1->setMinimumWidth(340);
    auto *f = new QFormLayout(g1);
    m_line = new QSpinBox;
    m_line->setRange(0, 9999999);
    m_line->setPrefix(QStringLiteral("N"));
    m_line->setSpecialValueText(QStringLiteral("yazılmadı"));
    m_line->setKeyboardTracking(false);
    m_line->setToolTip(QStringLiteral("Tezgah ekranında kalan N satırı. Program FurCam'de değişmediyse yer kendiliğinden bulunur."));
    m_cut = new QComboBox;
    m_pass = new QComboBox;
    m_len = new QDoubleSpinBox;
    m_len->setDecimals(2);
    m_len->setSuffix(QStringLiteral(" mm"));
    m_len->setKeyboardTracking(false);
    m_len->setToolTip(QStringLiteral("Bu pasoda girişten itibaren kesilmiş boy. Çizimde kontura tıklayarak da verilir."));
    f->addRow(QStringLiteral("N satırı"), m_line);
    f->addRow(QStringLiteral("Kontur"), m_cut);
    f->addRow(QStringLiteral("Paso"), m_pass);
    f->addRow(QStringLiteral("Kesilmiş boy"), m_len);
    left->addWidget(g1);
    auto *hint = new QLabel(QStringLiteral("N satırını yaz ya da çizimde kalan yere tıkla."));
    hint->setWordWrap(true);
    left->addWidget(hint);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextFormat(Qt::RichText);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_info->setMinimumHeight(190);
    left->addWidget(m_info, 1);
    m_view = new View;
    h->addWidget(m_view, 3);
    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::Monospace);
    m_text->setFont(mono);
    m_text->setMinimumWidth(270);
    h->addWidget(m_text, 2);
    auto *bb = new QDialogButtonBox;
    auto *save = bb->addButton(QStringLiteral("Devam programını kaydet…"), QDialogButtonBox::ActionRole);
    auto *close = bb->addButton(QStringLiteral("Kapat"), QDialogButtonBox::RejectRole);
    for (QPushButton *b : {save, close}) b->setAutoDefault(false);
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, [this] {
        const QString n = m_wire->programName();
        m_wire->saveCode(this, m_code, (n.isEmpty() ? QStringLiteral("FURCAM") : n) + QStringLiteral("-DEVAM"), {QStringLiteral("tel-devam")});
    });

    for (int i = 0; i < int(m_cuts.size()); ++i) {
        const wire::Cut &c = m_cuts[size_t(i)];
        m_cut->addItem(QStringLiteral("%1. kontur%2").arg(wire::contourNo(m_cuts, i)).arg(c.relief ? QStringLiteral(", konik boşluk") : c.cont ? QStringLiteral(", ağız") : QString()));
    }
    connect(m_line, qOverload<int>(&QSpinBox::valueChanged), this, [this](int n) { if (!m_busy && n > 0) setLine(n); });
    connect(m_cut, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) {
        if (m_busy || i < 0) return;
        setPlace(runsOf(i).empty() ? 0 : runsOf(i).front(), 0);
    });
    connect(m_pass, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { if (!m_busy) setPlace(m_pass->currentData().toInt(), 0); });
    connect(m_len, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double x) { if (!m_busy) setPlace(m_where.run, x); });
    m_view->picked = [this](int cut, double at) {
        // Aynı konturda seçili paso korunur; ileri geri pasolarda boy pasonun başından ölçülür
        int run = m_where.run;
        if (m_prog.runs[size_t(run)].cut != cut) run = runsOf(cut).empty() ? 0 : runsOf(cut).front();
        const wire::Run &r = m_prog.runs[size_t(run)];
        setPlace(run, std::min(at, wire::pathLength(r.on, r.segs)));
    };
    setPlace(0, 0);
    resize(1120, 600);
    for (QWidget *w : std::initializer_list<QWidget *>{m_line, m_cut, m_pass, m_len}) w->setProperty("fcKept", true);  // dördü de aynı yeri gösterir
    dialogundo::keep(this, &m_where, [this] { return QByteArray::number(m_where.run) + ' ' + QByteArray::number(m_where.at, 'g', 9); },
                     [this] { setPlace(m_where.run, m_where.at); });
}

std::vector<int> WireResumeDialog::runsOf(int cut) const {
    std::vector<int> out;
    for (int i = 0; i < int(m_prog.runs.size()); ++i)
        if (m_prog.runs[size_t(i)].cut == cut) out.push_back(i);
    return out;
}

void WireResumeDialog::setLine(int n) {
    const wire::ResumeAt w = wire::resumeFromLine(m_wire->marks(), m_prog, n);
    setPlace(w.run, w.at);
    m_busy = true;
    m_line->setValue(n);
    m_busy = false;
}

void WireResumeDialog::setPlace(int run, double at) {
    if (m_prog.runs.empty()) return;
    m_where.run = std::clamp(run, 0, int(m_prog.runs.size()) - 1);
    const wire::Run &r = m_prog.runs[size_t(m_where.run)];
    const double L = wire::pathLength(r.on, r.segs);
    m_where.at = std::clamp(at, 0.0, L);
    m_busy = true;
    m_line->setValue(0);
    m_cut->setCurrentIndex(r.cut);
    m_pass->clear();
    for (int i : runsOf(r.cut)) {
        const wire::Run &q = m_prog.runs[size_t(i)];
        m_pass->addItem((q.pass == 1 ? QStringLiteral("Kaba paso") : QStringLiteral("%1. ince paso").arg(q.pass - 1)) + (q.tab ? QStringLiteral(" (bağ)") : QString()), i);
        if (i == m_where.run) m_pass->setCurrentIndex(m_pass->count() - 1);
    }
    m_len->setRange(0, L);
    m_len->setSingleStep(std::max(0.5, std::round(L / 40)));
    m_len->setValue(m_where.at);
    m_busy = false;
    refresh();
}

void WireResumeDialog::refresh() {
    m_plan = wire::resume(m_cuts, m_s, m_where);
    const wire::Run &r = m_prog.runs[size_t(m_where.run)];
    const QString pass = r.pass == 1 ? QStringLiteral("KABA") : QStringLiteral("INCE%1").arg(r.pass - 1);
    m_code = wire::post(m_plan.cuts, m_s, nullptr, &m_plan.program, QStringLiteral("DEVAM KONTUR %1 %2 %3MM").arg(wire::contourNo(m_cuts, r.cut)).arg(pass, wire::num(std::round(m_where.at * 100) / 100)));
    QString shown = m_code;
    shown.remove(QLatin1Char('\r'));
    m_text->setPlainText(shown);
    const auto num = [](double x) { return QString::number(x, 'f', 2); };
    QStringList l;
    l << QStringLiteral("<b>Tel X%1 Y%2 noktasından takılır.</b>").arg(num(m_plan.start.x()), num(m_plan.start.y()));
    if (m_plan.backwards)
        l << QStringLiteral("Kalan %1 mm girişten <b>ters yönde</b> kesilir. Tel eski yarıktan geçmez. Kalınan yerde 0,5 mm bindirme olur.").arg(num(m_plan.left));
    else if (m_plan.notes.isEmpty()) l << QStringLiteral("Bu paso baştan kesilir, önceki pasolar atlanır.");
    for (const QString &n : m_plan.notes) l << n;
    if (m_s.machine == wire::Machine::MitsubishiFx) l << QStringLiteral("Program G92 ile başlar: başlatmadan önce tel tam bu noktada olmalı.");
    else l << QStringLiteral("G54 sıfırı kesimin başındakiyle aynı olmalı.");
    m_info->setText(QStringLiteral("<p>") + l.join(QStringLiteral("</p><p>")) + QStringLiteral("</p>"));
    // Bağlı pasolarda yol konturun tamamı değildir: boyama yalnız tam turda
    m_view->set(&m_cuts, r.cut, m_plan.backwards ? m_where.at : 0, &m_plan);
}
