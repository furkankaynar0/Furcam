// Torna: işlem şablonları, saklanan kesme değerleri, tezgah başı kağıdı
#include "CycleTime.h"
#include "LatheWorkspace.h"
#include "NcCompareDialog.h"
#include "ToolLifeDialog.h"
#include "Art.h"
#include "LatheAutoDialog.h"
#include "DialogCheck.h"
#include "LatheDialogs.h"
#include "LatheSketchDialog.h"
#include "LatheSpecial.h"
#include "OpMemoryDialogs.h"
#include "OpMemoryLathe.h"
#include "SetupSheet.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QPushButton>
#include <QRegularExpression>
#include <QSlider>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <set>

using namespace lathe;

namespace {
QString mm(double v, int digits = 1) { return QString::number(std::round(v * std::pow(10, digits)) / std::pow(10, digits)); }

QString duration(double sec) {
    const int s = int(std::lround(sec));
    return s >= 60 ? QStringLiteral("%1 dk %2 sn").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0')) : QStringLiteral("%1 sn").arg(s);
}

// Aynadaki parça: kütük, parça kesiti, sıfır noktası ve bağlama ölçüleri
QImage chuckPicture(const Job &job, int w, int h) {
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const Stock &st = job.stock;
    const double u = w / 100.0;  // resim birimi
    const double zb = st.faceAllow - st.length, zf = st.faceAllow, R = st.diameter / 2, zc = st.chuckZ();
    const double jaw = std::max(12.0, R * 0.45), body = std::max(10.0, st.length * 0.12);
    const double span = zf - zb + body + 2, high = 2 * (R + jaw);
    const double k = std::min((w - 14 * u) / span, (h - 34 * u) / high);
    const double ox = (w - span * k) / 2 + (body + 2 - zb) * k, oy = 9 * u + (R + jaw) * k;
    auto S = [&](double z, double r) { return QPointF(ox + z * k, oy - r * k); };
    const QColor steel(0x8C, 0x96, 0xA1), dark(0x55, 0x5F, 0x6A), ink(0x1B, 0x22, 0x2B);
    p.setPen(QPen(dark, 0.3 * u));
    p.setBrush(QColor(0x6D, 0x77, 0x83));
    p.drawRect(QRectF(S(zb - body - 2, R + jaw), S(zb - 2, -R - jaw)));
    p.setBrush(steel);
    for (int m : {1, -1}) p.drawRect(QRectF(S(zb - 2, m * (R + jaw * 0.8)), S(zc, m * R)).normalized());
    // kütük
    p.setPen(QPen(QColor(0xC0, 0x7A, 0x1E), 0.45 * u, Qt::DashLine));
    p.setBrush(QColor(0xF6, 0xE3, 0xC4));
    p.drawRect(QRectF(S(zb, R), S(zf, -R)));
    // parça kesiti
    if (job.profile.valid()) {
        const Poly sec = job.profile.section();
        for (int m : {1, -1}) {
            QPolygonF q;
            for (const QPointF &a : sec) q << S(a.x(), m * a.y());
            p.setPen(QPen(QColor(0x2C, 0x4A, 0x6E), 0.5 * u));
            p.setBrush(QColor(0x9F, 0xBE, 0xDF));
            p.drawPolygon(q);
        }
    }
    p.setPen(QPen(QColor(0xC8, 0x3C, 0x3C), 0.35 * u, Qt::DashDotLine));
    p.drawLine(S(zb - body - 4, 0), S(zf + 6 / std::max(k / u, 0.1), 0));
    QFont f = p.font();
    f.setPixelSize(int(3.6 * u));
    f.setBold(true);
    p.setFont(f);
    // sıfır
    const QPointF o = S(datumZ(job), 0);
    auto arrow = [&](const QPointF &d, const QColor &c, const QString &n) {
        const QPointF b = o + d * 12 * u, s(-d.y(), d.x());
        p.setPen(QPen(c, 0.9 * u, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(o, b);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(QPolygonF({b + d * 2.6 * u, b + s * 1.3 * u, b - s * 1.3 * u}));
        p.setPen(c.darker(120));
        const QPointF m = b + s * (d.x() > 0.5 ? -3.6 : 3.6) * u;
        p.drawText(QRectF(m - QPointF(3 * u, 3 * u), QSizeF(6 * u, 6 * u)), Qt::AlignCenter, n);
    };
    arrow({0, -1}, QColor(0xD0, 0x2B, 0x2B), QStringLiteral("X"));
    arrow({1, 0}, QColor(0x1F, 0x5F, 0xC8), QStringLiteral("Z"));
    p.setPen(QPen(ink, 0.4 * u));
    p.setBrush(Qt::white);
    p.drawEllipse(o, 1.5 * u, 1.5 * u);
    // ölçüler
    f.setPixelSize(int(3.3 * u));
    f.setBold(false);
    p.setFont(f);
    auto dim = [&](double z0, double z1, double row, const QString &t) {
        const double y = oy + (R + jaw) * k + row * u;
        const double a = S(z0, 0).x(), b = S(z1, 0).x();
        p.setPen(QPen(ink, 0.22 * u));
        p.drawLine(QPointF(a, y - 3 * u), QPointF(a, y + 1.2 * u));
        p.drawLine(QPointF(b, y - 3 * u), QPointF(b, y + 1.2 * u));
        p.drawLine(QPointF(a, y), QPointF(b, y));
        for (const double x : {a, b}) {
            const double d = x == a ? 1 : -1;
            p.setBrush(ink);
            p.drawPolygon(QPolygonF({QPointF(x, y), QPointF(x + d * 1.8 * u, y - 0.6 * u), QPointF(x + d * 1.8 * u, y + 0.6 * u)}));
        }
        const QRectF r((a + b) / 2 - 30 * u, y + 0.6 * u, 60 * u, 4.6 * u);
        p.drawText(r, Qt::AlignCenter, t);
    };
    dim(zb, zc, 5, QStringLiteral("aynada %1").arg(mm(st.grip)));
    dim(zc, zf, 5, QStringLiteral("dışarıda %1").arg(mm(st.length - st.grip)));
    dim(zb, zf, 13, QStringLiteral("kütük boyu %1").arg(mm(st.length)));
    return img;
}
}  // namespace

// ============================================================================================
void LatheWorkspace::rememberCut(int index) {
    if (index < 0 || index >= int(m_job.ops.size())) return;
    const Operation &op = m_job.ops[size_t(index)];
    const Tool *t = m_job.tool(op.p.station);
    if (!t) return;
    const opmem::CutRecord r = opmem::latheCut(op, *t, m_job);
    opmem::rememberCut(r);
    emit message(opmem::usesLiveTool(op.kind)
                     ? QStringLiteral("Saklandı: %1, %2, S%3 F%4 mm/dk").arg(t->name, opKindName(op.kind)).arg(r.rpm).arg(r.feed)
                     : QStringLiteral("Saklandı: %1, %2, %3 m/dk, %4 mm/tur. Devir yeni parçanın çapına göre hesaplanır.").arg(t->name, opKindName(op.kind)).arg(r.vc, 0, 'f', 0).arg(r.feed));
}

void LatheWorkspace::cutListDialog() {
    CutListDialog d(QStringLiteral("torna"), latheMaterials(), [](int k) { return opKindName(OpKind(k)); }, [](int k) { return opmem::usesLiveTool(OpKind(k)); }, this);
    d.exec();
}

QMenu *LatheWorkspace::makeTemplateMenu(QWidget *parent) {
    auto *menu = new QMenu(parent);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        menu->addAction(art::line(QStringLiteral("plus")), QStringLiteral("Bu işlemleri şablon olarak sakla…"), this, [this] { saveTemplateDialog(); })->setEnabled(!m_job.ops.empty());
        const std::vector<QJsonObject> list = opmem::templates(QStringLiteral("torna"));
        if (!list.empty()) menu->addSeparator();
        for (const QJsonObject &t : list) {
            const QString n = t["name"].toString();
            QString shown = n;
            menu->addAction(art::line(QStringLiteral("layers")), shown.replace(QLatin1Char('&'), QStringLiteral("&&")) + QStringLiteral("…"), this, [this, n] { applyTemplateDialog(n); });
        }
    });
    return menu;
}

void LatheWorkspace::saveTemplateDialog() {
    if (m_job.ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Şablon"), QStringLiteral("Önce saklanacak işlemleri ekleyin."));
        return;
    }
    std::vector<TemplateSaveDialog::Row> rows;
    for (const Operation &o : m_job.ops) {
        const Tool *t = m_job.tool(o.p.station);
        const bool live = opmem::usesLiveTool(o.kind);
        rows.push_back({o.title(), t ? t->tCode() + QLatin1Char(' ') + t->name : QStringLiteral("T%1").arg(o.p.station),
                        QStringLiteral("S%1 F%2").arg(live ? o.p.liveRpm : o.p.rpm).arg(live ? o.p.liveFeed : o.p.feed)});
    }
    QStringList names;
    for (const QJsonObject &t : opmem::templates(QStringLiteral("torna"))) names << t["name"].toString();
    TemplateSaveDialog d(rows, names, QString(), this);
    if (d.exec() != QDialog::Accepted) return;
    std::vector<const Operation *> ops;
    for (int i : d.selected()) ops.push_back(&m_job.ops[size_t(i)]);
    if (opmem::saveTemplate(opmem::latheTemplate(d.name(), ops, m_job))) emit message(QStringLiteral("\"%1\" şablonu saklandı: %2 işlem").arg(d.name()).arg(ops.size()));
    else QMessageBox::warning(this, QStringLiteral("Şablon"), QStringLiteral("Şablon dosyası yazılamadı:\n%1").arg(opmem::dataFile(QStringLiteral("islem-sablonlari.json"))));
}

// Şablonun takımları işin kopyasına kendi numaralarıyla konur: işlem ölçüleri yeni parçadan, takım şablondan
std::vector<opmem::LatheRow> LatheWorkspace::templatePlan(const QJsonObject &tpl) const {
    Job job = m_job;
    job.tools = opmem::latheTools(tpl);
    job.ops.clear();
    const std::vector<LatheFeature> feats = findLatheFeatures(m_job, m_job.source == 0 && !m_partWorld.empty() ? &m_partWorld : nullptr, m_featOpt);
    return opmem::planLathe(tpl, job, feats);
}

TemplateApplyDialog::Preview LatheWorkspace::templatePreview(const QJsonObject &tpl) const {
    TemplateApplyDialog::Preview pv;
    for (const opmem::LatheRow &r : templatePlan(tpl)) pv.rows.push_back({r.op.title(), r.target, r.note, r.op.p.station, r.ok});
    pv.material = tpl["material"].toInt(-1);
    std::set<int> taken;
    for (const auto &u : usedTools()) taken.insert(u.first);
    const std::vector<Tool> tools = opmem::latheTools(tpl);
    pv.tools.resize(tools.size());
    for (size_t i = 0; i < tools.size(); ++i) {
        pv.tools[i].number = pv.tools[i].given = tools[i].station;
        pv.tools[i].name = tools[i].name;
        for (const Tool &t : m_job.tools)
            if (opmem::sameTool(tools[i], t)) {
                pv.tools[i].given = t.station;
                pv.tools[i].inProgram = true;
                taken.insert(t.station);
                break;
            }
    }
    for (TemplateApplyDialog::ToolRow &r : pv.tools) {
        if (r.inProgram) continue;
        int n = r.number;
        if (n <= 0 || taken.count(n))
            for (n = 1; taken.count(n);) ++n;
        taken.insert(n);
        r.given = n;
    }
    return pv;
}

void LatheWorkspace::applyTemplateDialog(const QString &name) {
    if (!m_job.profile.valid()) {
        QMessageBox::information(this, QStringLiteral("Şablon"), QStringLiteral("Önce şablonun uygulanacağı parçayı açın."));
        return;
    }
    TemplateApplyDialog d(QStringLiteral("torna"), latheMaterials(), m_job.material, usedTools(), [this](const QJsonObject &t) { return templatePreview(t); }, name, this);
    if (d.exec() != QDialog::Accepted) return;
    applyTemplate(d.current(), d.selected(), d.numbers(), d.recalcCutting());
}

int LatheWorkspace::applyTemplate(const QJsonObject &tpl, const std::vector<int> &rows, const std::map<int, int> &numbers, bool recalc) {
    std::vector<opmem::LatheRow> plan = templatePlan(tpl);
    auto mapped = [&](int n) {
        const auto it = numbers.find(n);
        return it != numbers.end() ? it->second : n;
    };
    std::set<int> needed;
    for (int i : rows) needed.insert(plan[size_t(i)].op.p.station);
    const std::vector<Tool> before = m_job.tools;
    for (Tool t : opmem::latheTools(tpl)) {
        if (!needed.count(t.station)) continue;
        const int to = mapped(t.station);
        const Tool *cur = m_job.tool(to);
        if (cur && opmem::sameTool(t, *cur)) continue;
        if (t.offset == t.station) t.offset = 0;
        t.station = to;
        putTool(t);
    }
    const double factor = materialVcFactor(m_job.material) / std::max(0.01, materialVcFactor(tpl["material"].toInt()));
    int added = 0;
    for (int i : rows) {
        Operation op = std::move(plan[size_t(i)].op);
        op.p.station = mapped(op.p.station);
        if (recalc && !opmem::applyCut(op, m_job)) {  // malzeme çarpanı; saklı değer varsa o
            if (opmem::usesLiveTool(op.kind)) {
                op.p.liveRpm = int(std::lround(op.p.liveRpm * factor));
                op.p.liveFeed = std::round(op.p.liveFeed * factor);
            } else {
                op.p.vc = std::round(op.p.vc * factor);
                op.p.rpm = rpmFromVc(op.p.vc, rpmRefDia(op, m_job), 4000);
            }
        }
        m_job.ops.push_back(std::move(op));
        compute(m_job.ops.back(), m_job, int(m_job.ops.size()) - 1);
        ++added;
    }
    if (added) m_sel = int(m_job.ops.size()) - 1;
    toolsUpdated(before);
    showTab(PanelOps);
    opsChanged();
    int warned = 0;
    for (int k = int(m_job.ops.size()) - added; k < int(m_job.ops.size()); ++k) warned += m_job.ops[size_t(k)].warnings.isEmpty() ? 0 : 1;
    emit message(QStringLiteral("\"%1\": %2 işlem eklendi%3").arg(tpl["name"].toString()).arg(added).arg(warned ? QStringLiteral(", %1 işlemde uyarı var").arg(warned) : QString()));
    return added;
}

// ============================================================================================
// Unsur İşle
// ============================================================================================
AutoRules LatheWorkspace::autoRules() {
    AutoRules r;
    r.fromJson(QJsonDocument::fromJson(QSettings().value(QStringLiteral("lathe/autoRules")).toByteArray()).object());
    return r;
}

AutoPlan LatheWorkspace::autoPlan(const AutoRules &rules) const { return planLatheAuto(m_job, m_features, loadLatheLibrary(), rules); }

void LatheWorkspace::autoProgram(bool showDialog) {
    if (!m_job.profile.valid()) {
        if (showDialog) QMessageBox::information(this, QStringLiteral("Unsur İşle"), QStringLiteral("Önce programlanacak parçayı açın."));
        return;
    }
    if (m_features.empty()) findFeatures(false);
    AutoRules rules = autoRules();
    if (!showDialog) {
        const AutoPlan plan = autoPlan(rules);
        std::vector<int> rows;
        for (int i = 0; i < int(plan.rows.size()); ++i)
            if (plan.rows[size_t(i)].ok) rows.push_back(i);
        applyAutoPlan(plan, rows, {}, false);
        return;
    }
    LatheAutoDialog d(rules, [this](const AutoRules &r) { return autoPlan(r); }, usedTools(), int(m_job.ops.size()), this);
    if (d.exec() != QDialog::Accepted) return;
    QSettings().setValue(QStringLiteral("lathe/autoRules"), QJsonDocument(d.rules().toJson()).toJson(QJsonDocument::Compact));
    applyAutoPlan(d.plan(), d.selected(), d.numbers(), d.replaceExisting());
}

int LatheWorkspace::applyAutoPlan(const AutoPlan &plan, const std::vector<int> &rows, const std::map<int, int> &numbers, bool replace) {
    auto mapped = [&](int n) {
        const auto it = numbers.find(n);
        return it != numbers.end() ? it->second : n;
    };
    if (rows.empty()) return 0;
    const std::vector<Tool> before = m_job.tools;
    std::set<int> needed;
    for (int i : rows) needed.insert(plan.rows[size_t(i)].op.p.station);
    for (Tool t : plan.tools) {
        if (!needed.count(t.station) || std::find(plan.fromDepot.begin(), plan.fromDepot.end(), t.station) == plan.fromDepot.end()) continue;
        t.station = mapped(t.station);
        putTool(t);
    }
    if (replace) m_job.ops.clear();
    const size_t start = m_job.ops.size();
    for (int i : rows) {
        Operation op = plan.rows[size_t(i)].op;
        op.p.station = mapped(op.p.station);
        opmem::applyCut(op, m_job);
        m_job.ops.push_back(std::move(op));
        compute(m_job.ops.back(), m_job, int(m_job.ops.size()) - 1);  // işaretlenmeyen satırlar sonrakileri etkiler
    }
    int warned = 0;
    for (size_t k = start; k < m_job.ops.size(); ++k) warned += m_job.ops[k].warnings.isEmpty() ? 0 : 1;
    m_sel = int(m_job.ops.size()) - 1;
    m_activeTool = 0;
    toolsUpdated(before);
    showTab(PanelOps);
    opsChanged();
    emit message(QStringLiteral("Unsur İşle: %1 işlem eklendi%2").arg(rows.size()).arg(warned ? QStringLiteral(", %1 işlemde uyarı var").arg(warned) : QString()));
    return int(rows.size());
}

// ============================================================================================
sheet::Sheet LatheWorkspace::buildSheet() const {
    sheet::Sheet s;
    s.module = QStringLiteral("Torna");
    s.accent = QColor(0x1E, 0x9E, 0x5A);
    s.part = QFileInfo(partName()).completeBaseName();
    s.program = QStringLiteral("O%1").arg(m_post.programNumber, 4, 10, QLatin1Char('0'));
    s.machine = QStringLiteral("SMEC SL2500BM · Fanuc 0i-TF Plus");
    s.date = QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));
    s.stickTitle = QStringLiteral("Tutucu");
    sheet::Page pg;
    const int wcs = std::clamp(m_post.workOffset, 54, 59);
    pg.title = QStringLiteral("Torna · G%1").arg(wcs);
    const Stock &st = m_job.stock;
    if (m_job.profile.valid()) {
        pg.picture = chuckPicture(m_job, 1200, 1000);
        pg.caption = QStringLiteral("Kesik çizgi: kütük");
        pg.info.push_back({QStringLiteral("Parça"), QStringLiteral("Ø%1 × %2 mm").arg(mm(2 * m_job.profile.maxR, 2), mm(-m_job.profile.zMin, 2))});
    }
    pg.info.push_back({QStringLiteral("Kütük"), QStringLiteral("Ø%1%2 × %3 mm").arg(mm(st.diameter), st.boreDia > 0 ? QStringLiteral(" / Ø%1").arg(mm(st.boreDia)) : QString(), mm(st.length))});
    pg.info.push_back({QStringLiteral("Malzeme"), m_job.material > 0 ? latheMaterials().value(m_job.material) : QStringLiteral("seçilmedi")});
    pg.info.push_back({QStringLiteral("Aynada"), mm(st.grip) + QStringLiteral(" mm")});
    pg.info.push_back({QStringLiteral("Aynadan dışarı"), mm(st.length - st.grip) + QStringLiteral(" mm")});
    pg.info.push_back({QStringLiteral("Alın payı"), mm(st.faceAllow, 2) + QStringLiteral(" mm")});
    pg.info.push_back({QStringLiteral("Sıfır G%1").arg(wcs), QStringLiteral("Z0 %1 %2").arg(m_job.setup.datumRef == 1 ? QStringLiteral("kütük") : QStringLiteral("parça"),
                                                                                         m_job.setup.datumEnd == 1 ? QStringLiteral("arkası") : QStringLiteral("önü"))});
    pg.info.push_back({QStringLiteral("Devir sınırı"), QStringLiteral("%1 dev/dk").arg(m_post.maxRpm)});
    for (const Operation &op : m_job.ops)
        if (op.kind == OpKind::Part && op.p.barPull) pg.info.push_back({QStringLiteral("Çubuk çekme"), QStringLiteral("%1 adet").arg(op.p.pullCount)});
    Job one = m_job;
    std::set<int> seen;
    bool all = true;
    for (const Operation &op : m_job.ops) {
        one.ops.assign(1, op);
        const bool live = opmem::usesLiveTool(op.kind);
        all = all && !op.dirty;
        const Tool *t = m_job.tool(op.p.station);
        const QString code = t ? t->tCode() : QStringLiteral("T%1").arg(op.p.station);
        pg.ops.push_back({op.title(), code, QStringLiteral("S%1").arg(live ? op.p.liveRpm : op.p.rpm),
                          live ? QStringLiteral("F%1 mm/dk").arg(op.p.liveFeed) : QStringLiteral("F%1 mm/tur").arg(op.p.feed),
                          op.dirty ? QStringLiteral("hesaplanmadı") : duration(cycleMinutes(one) * 60)});
        for (const QString &w : op.warnings) pg.warnings << QStringLiteral("%1: %2").arg(op.title(), w);
        if (!seen.insert(op.p.station).second) continue;
        sheet::ToolLine tl;
        tl.t = code;
        tl.name = t ? t->name : QStringLiteral("programda yok");
        if (t) {
            const bool round = t->kind == ToolKind::Drill || t->kind == ToolKind::CenterDrill || t->isLive();
            tl.detail = round ? QStringLiteral("Ø%1").arg(mm(t->dia, 2)) : t->insert.isEmpty() ? QStringLiteral("%1 mm").arg(mm(t->width, 2)) : t->insert;
            tl.stick = t->holder.isEmpty() ? t->shankText() : t->holder;
        }
        pg.tools.push_back(tl);
    }
    if (!m_job.ops.empty()) pg.total = QStringLiteral("Parça süresi: yaklaşık %1%2").arg(duration(cycleMinutes(m_job) * 60), all ? QString() : QStringLiteral(" +"));
    s.pages.push_back(std::move(pg));
    return s;
}

void LatheWorkspace::setupSheetDialog(const QString &projectPath) {
    if (!m_job.profile.valid() && m_job.ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Tezgah başı kağıdı"), QStringLiteral("Önce bir parça açın."));
        return;
    }
    const sheet::Sheet s = buildSheet();
    const QString dir = projectPath.isEmpty() ? QString() : QFileInfo(projectPath).absolutePath() + QLatin1Char('/');
    sheet::Dialog d(s, dir + (s.part.isEmpty() ? QStringLiteral("parca") : s.part) + QStringLiteral(" - tezgah kagidi.pdf"), this);
    d.exec();
}

// ============================================================================================
// Takım ömrü, maliyet, NC karşılaştırma
// ============================================================================================
std::vector<toollife::Use> LatheWorkspace::toolUses(QString *note) const {
    std::vector<toollife::Use> out;
    Job one = m_job;
    int dirty = 0;
    for (const Operation &op : m_job.ops) {
        const Tool *t = m_job.tool(op.p.station);
        if (!t) continue;
        dirty += op.dirty;
        one.ops.assign(1, op);
        // Hızlı hareketler ve takım değişimi (0,05 dk) sayılmaz
        out.push_back({QStringLiteral("torna|") + opmem::toolKey(*t), t->tCode(), t->name, op.dirty ? 0 : std::max(0.0, cycleMinutes(one, 1e12) - 0.05)});
    }
    if (note && dirty) *note = QStringLiteral("%1 işlem hesaplanmadı, süresi sayılmıyor.").arg(dirty);
    return out;
}

void LatheWorkspace::toolLifeDialog() {
    QString note;
    std::vector<toollife::Use> uses = toolUses(&note);
    ToolLifeDialog d(std::move(uses), note, this);
    d.exec();
}

void LatheWorkspace::applyCycleSettings() {
    const cycle::Settings s = cycle::load(QStringLiteral("torna"));
    lathe::cycleRates() = {s.rapidXY, s.toolChange / 60, s.factor()};
}

void LatheWorkspace::cycleDialog() {
    auto estimate = [this](const cycle::Settings &s) {
        cycle::Estimate e;
        lathe::Job job = m_job;
        job.ops.erase(std::remove_if(job.ops.begin(), job.ops.end(), [](const Operation &o) { return o.dirty; }), job.ops.end());
        const double raw = cycleMinutes(job, s.rapidXY) * 60;  // işlem başına 3 sn ile gelir
        e.change = double(job.ops.size()) * s.toolChange;
        e.cut = std::max(0.0, raw - 3.0 * double(job.ops.size()));
        return e;
    };
    cycle::Dialog d(QStringLiteral("torna"), m_job.ops.empty() ? QString() : QFileInfo(partName()).completeBaseName(), estimate, this);
    if (d.exec() != QDialog::Accepted) return;
    applyCycleSettings();
    refreshOps();
    refreshInfo();
}

cost::Job LatheWorkspace::costJob(const QString &projectPath) const {
    cost::Job j;
    j.module = QStringLiteral("torna");
    j.accent = QColor(0x1E, 0x9E, 0x5A);
    j.part = QFileInfo(partName()).completeBaseName();
    int dirty = 0;
    for (const Operation &op : m_job.ops) dirty += op.dirty;
    j.cycleMin = m_job.ops.empty() ? 0 : cycleMinutes(m_job);
    j.cycleNote = dirty ? QStringLiteral("⚠ %1 işlem hesaplanmadı, süre eksik.").arg(dirty) : j.cycleMin > 0 ? (std::abs(cycleRates().factor - 1) > 0.004 ? QStringLiteral("Tahmin, tezgahta ölçülen sürelere göre düzeltildi.") : QStringLiteral("Tahmin. Tezgahta ölçtüyseniz onu yazın.")) : QStringLiteral("Hesaplı işlem yok, süreyi yazın.");
    j.materials = latheMaterials();
    for (int i = 0; i < j.materials.size(); ++i) j.densities.push_back(cost::latheDensity(i));
    j.material = m_job.material;
    const Stock &st = m_job.stock;
    j.volumeCm3 = 3.14159265358979 / 4 * (st.diameter * st.diameter - st.boreDia * st.boreDia) * st.length / 1000;
    j.stockText = QStringLiteral("Ø%1%2 × %3 mm").arg(mm(st.diameter), st.boreDia > 0 ? QStringLiteral(" / Ø%1").arg(mm(st.boreDia)) : QString(), mm(st.length));
    if (m_job.profile.valid()) j.picture = chuckPicture(m_job, 1200, 1000);
    j.toolPerPart = std::round(toollife::costPerPart(toolUses()) * 100) / 100;
    if (!projectPath.isEmpty()) j.path = QFileInfo(projectPath).absolutePath() + QLatin1Char('/');
    return j;
}

void LatheWorkspace::costDialog(const QString &projectPath) {
    cost::Dialog d(costJob(projectPath), this);
    d.exec();
}

void LatheWorkspace::compareDialog() {
    bool ready = !m_job.ops.empty();
    for (const Operation &op : m_job.ops) ready = ready && !op.dirty;
    auto *d = new NcCompareDialog(ready ? postFanuc(m_job, m_post, nullptr) : QString(), QStringLiteral("O%1 (projedeki kod)").arg(m_post.programNumber, 4, 10, QLatin1Char('0')), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

// ---------------- v0.95 işlemleri: tanıtım ve pencere sınaması ----------------
bool LatheWorkspace::specialDemo(int kind, double frac) {
    lathe::LatheSketch s;
    s.outer = {{40, 0, 0, 5, 1, 1}, {40, -30, 0, 5, 1, 1}, {60, -30, 0, 5, 1, 1}, {60, -80}};
    if (kind == 3) s.inner = {{20, 0, 0, 5, 1, 1}, {20, -80}};
    if (!useSketch(s.toJson())) return false;
    m_job.stock.diameter = 60; m_job.stock.length = 110; m_job.stock.faceAllow = 0; m_job.stock.grip = 28;
    if (kind == 3) m_job.stock.boreDia = 20;
    m_job.tools.clear();
    bool turn = false;
    int st = 1;
    for (Tool t : standardCatalog()) {
        const bool want = t.kind == ToolKind::ODTurn ? !turn : (t.kind == ToolKind::Knurl && t.pitch == 1.0) || (t.kind == ToolKind::Polygon && t.teeth == 3) || (t.kind == ToolKind::Broach && t.width == 6) ||
                          (t.kind == ToolKind::ODThread && t.insert == QStringLiteral("16ER AG60")) || (t.kind == ToolKind::IDThread && t.dia == 18);
        if (!want) continue;
        turn = turn || t.kind == ToolKind::ODTurn;
        t.station = st++;
        m_job.tools.push_back(t);
    }
    m_job.ops.clear();
    Operation rough = makeOperation(OpKind::RoughOD, m_job);
    rough.p.allowX = rough.p.allowZ = 0;
    m_job.ops.push_back(rough);
    Operation op = makeOperation(kind == 1 ? OpKind::Knurl : kind == 2 ? OpKind::Polygon : OpKind::KeySlot, m_job);
    if (kind == 1) { op.p.knurlDia = 40; op.p.knurlZ0 = 0; op.p.knurlZ1 = -24; op.p.knurlCross = true; }
    if (kind == 2) { op.p.polyAF = 34; op.p.polyZ1 = -22; }
    if (kind == 3) op.p.holeCount = 2;
    m_job.ops.push_back(op);
    syncStockToUi();
    refreshTools();
    computeAll();
    m_sel = 1;
    refreshOps();
    generateNc();
    showTab(PanelOps);
    if (frac >= 0) {
        startSimulation();
        simTo(frac);
    }
    return true;
}

QStringList LatheWorkspace::specialSelfTest() {
    QStringList bad;
    auto check = [&](bool ok, const char *what) { if (!ok) bad << QString::fromUtf8(what); };
    auto press = [](QDialog &d) {
        for (QPushButton *b : d.findChildren<QPushButton *>())
            if (b->text().startsWith(QStringLiteral("Tamam"))) { b->click(); return; }
    };
    for (int kind = 1; kind <= 3; ++kind) {
        check(specialDemo(kind, 1.0), "tanıtım işi");
        const Operation &op = m_job.ops.back();
        if (!op.warnings.isEmpty()) bad << op.title() + QStringLiteral(": ") + op.warnings.join(QStringLiteral("; "));
        check(simulate(m_job).warnings.isEmpty(), "tanıtım işinde simülasyon uyarısı");
        check(kind == 1 || !m_milled.empty(), "3B talaş");
        closeSim();
        LatheOpDialog d(m_job.ops.back(), m_job, this);
        d.show();
        QCoreApplication::processEvents();
        dialogcheck::shoot(&d, QStringLiteral("torna-%1").arg(kind == 1 ? QStringLiteral("tirtil") : kind == 2 ? QStringLiteral("poligon") : QStringLiteral("kama")));
        bad << dialogcheck::clipped(&d);
        const QJsonObject before = op.p.toJson();
        press(d);
        const QJsonObject after = m_job.ops.back().p.toJson();
        for (const QString &key : after.keys())
            if (key != QLatin1String("vc") && after[key] != before[key]) bad << QStringLiteral("pencere değer değiştiriyor: %1 %2").arg(op.title(), key);
    }
    for (OpKind k : {OpKind::ThreadOD, OpKind::ThreadID}) {  // standart seçince alanlar dolar
        m_job.ops = {makeOperation(k, m_job)};
        LatheOpDialog d(m_job.ops[0], m_job, this);
        d.show();
        for (QComboBox *c : d.findChildren<QComboBox *>())
            if (c->findText(threadStdNames()[int(ThreadStd::NPT)]) >= 0) c->setCurrentIndex(int(ThreadStd::NPT));
        for (QComboBox *c : d.findChildren<QComboBox *>())
            if (const int i = c->findText(QStringLiteral("NPT 1/2")); i >= 0) c->setCurrentIndex(i);
        QCoreApplication::processEvents();
        dialogcheck::shoot(&d, k == OpKind::ThreadOD ? QStringLiteral("torna-dis") : QStringLiteral("torna-icdis"));
        bad << dialogcheck::clipped(&d);
        press(d);
        const OpParams &p = m_job.ops[0].p;
        check(p.threadSize == QStringLiteral("NPT 1/2") && p.threadStd == int(ThreadStd::NPT) && std::abs(p.pitch - 1.8143) < 1e-3 && std::abs(p.threadTaper - 0.0625) < 1e-9 && p.infeedAngle == 60, "NPT 1/2 seçimi");
        check(std::abs(p.threadZ0 - p.threadZ1 - 13.556) < 0.01, "NPT diş boyu");
        compute(m_job.ops[0], m_job, 0);
        check(postFanuc(m_job, m_post).contains(QRegularExpression(QStringLiteral("G76 X.* R"))), "konik G76");
    }
    // Profil Çiz: nokta ekle, geri al, hata, parça olarak kullan
    SketchDialog d(sketchExample(0), 60, this);
    d.show();
    QCoreApplication::processEvents();
    dialogcheck::shoot(&d, QStringLiteral("profil-ciz"));
    bad << dialogcheck::clipped(&d);
    const LatheSketch first = d.sketch();
    for (QPushButton *b : d.findChildren<QPushButton *>())
        if (b->text() == QStringLiteral("Nokta ekle")) b->click();
    check(d.sketch().outer.size() == first.outer.size() + 1 && !d.drawing().empty(), "nokta ekleme");
    d.undo();
    check(d.sketch() == first, "profilde geri al");
    d.redo();
    check(d.sketch().outer.size() == first.outer.size() + 1, "profilde yinele");
    d.setSketch(sketchExample(1));
    QCoreApplication::processEvents();
    dialogcheck::shoot(&d, QStringLiteral("profil-ciz-burc"));
    LatheSketch wrong = sketchExample(0);
    wrong.outer[2].z = 5;
    d.setSketch(wrong);
    check(d.drawing().empty(), "hatalı profil");
    d.undo();
    check(useSketch(d.sketch().toJson()) && std::abs(m_job.profile.maxR - 25) < 0.01 && std::abs(m_job.profile.zMin + 45) < 1e-6 && !m_job.profile.inner.empty(), "profil parçaya aktarma");
    const QJsonObject saved = projectState();
    newProject();
    restoreProject(saved, nullptr, nullptr);
    check(m_job.profile.valid() && m_sketch == d.sketch().toJson(), "çizilen profil projede");
    newProject();
    return bad;
}
