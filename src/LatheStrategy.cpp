#include "LatheStrategy.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <functional>

namespace lathe {
namespace {

QString mm(double v) { return QString::number(std::round(v * 100) / 100).replace('.', ','); }

// Takım seçici: önce programdakiler, sonra depo. score en büyük olan seçilir, negatif: uymaz
class Picker {
public:
    Picker(const Job &job, const std::vector<Tool> &depot, bool programFirst, AutoPlan &plan) : m_plan(plan) {
        for (const Tool &t : job.tools) m_all.push_back({t, true});
        for (const Tool &t : depot) m_all.push_back({t, false});
        m_bonus = programFirst ? 1000 : 0;
        for (const Tool &t : job.tools) m_taken.push_back(t.station);
    }
    const Tool *pick(OpKind k, const std::function<double(const Tool &)> &score) {
        Entry *best = nullptr;
        double bs = -1;
        for (Entry &e : m_all) {
            if (!toolFits(k, e.tool)) continue;
            double s = score(e.tool);
            if (s < 0) continue;
            if (e.program) s += m_bonus;
            if (e.used) s += 0.5;  // eşitlikte takım değişimini azalt
            if (s > bs) { bs = s; best = &e; }
        }
        if (!best) return nullptr;
        if (!best->used) {
            best->used = true;
            if (!best->program) {
                int n = 1;
                while (std::find(m_taken.begin(), m_taken.end(), n) != m_taken.end()) ++n;
                m_taken.push_back(n);
                best->tool.station = n;
                best->tool.offset = 0;
                m_plan.fromDepot.push_back(n);
            }
            m_plan.tools.push_back(best->tool);
        }
        return &best->tool;
    }

private:
    struct Entry { Tool tool; bool program = false, used = false; };
    std::vector<Entry> m_all;
    std::vector<int> m_taken;
    double m_bonus = 0;
    AutoPlan &m_plan;
};

bool indexable(const Tool &t) { return t.name.contains(QStringLiteral("U-drill"), Qt::CaseInsensitive); }  // takma uçlu: punta istemez

// Takım adındaki "2xD", "3xD": delebileceği en büyük derinlik (yazmıyorsa sınırsız)
double drillReach(const Tool &t) {
    static const QRegularExpression re(QStringLiteral("(\\d+(?:[.,]\\d+)?)\\s*xD\\b"), QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(t.name);
    return m.hasMatch() ? m.captured(1).replace(',', '.').toDouble() * t.dia * 1.1 : 1e9;  // ağız payı
}

// Profilin takımla inilmesi gereken en dik yeri (derece, kanallar hariç): bitirme takımı seçimi
double steepestDescent(const Profile &pr) {
    double a = 0;
    const auto rec = profileRecesses(pr, true);
    for (size_t i = 0; i + 1 < pr.outer.size(); ++i) {
        const QPointF p = pr.outer[i], q = pr.outer[i + 1];
        const double dr = p.y() - q.y(), dz = p.x() - q.x();
        if (dr < 0.02) continue;
        const double zm = 0.5 * (p.x() + q.x());
        if (std::any_of(rec.begin(), rec.end(), [&](const auto &g) { return zm >= g.first - 0.01 && zm <= g.second + 0.01; })) continue;
        a = std::max(a, std::atan2(dr, std::max(1e-9, dz)) * 180 / 3.14159265358979);
    }
    return a;
}

}  // namespace

QJsonObject AutoRules::toJson() const {
    QJsonObject o;
#define J(x) o[QStringLiteral(#x)] = x;
    J(face) J(rough) J(finish) J(groove) J(thread) J(drill) J(spot) J(cHoles) J(tapHoles) J(cMill) J(part)
    J(roughAllowX) J(roughAllowZ) J(peckLD) J(drillTol) J(preDrillGap) J(programFirst)
#undef J
    return o;
}

void AutoRules::fromJson(const QJsonObject &o) {
#define B(x) x = o.value(QStringLiteral(#x)).toBool(x);
#define D(x) x = o.value(QStringLiteral(#x)).toDouble(x);
    B(face) B(rough) B(finish) B(groove) B(thread) B(drill) B(spot) B(cHoles) B(tapHoles) B(cMill) B(part)
    D(roughAllowX) D(roughAllowZ) D(peckLD) D(drillTol) D(preDrillGap) B(programFirst)
#undef B
#undef D
}

double metricTapForDrill(double d, double *pitch) {
    static const double t[][3] = {{3, 0.5, 2.5}, {4, 0.7, 3.3}, {5, 0.8, 4.2}, {6, 1, 5}, {8, 1.25, 6.8}, {10, 1.5, 8.5},
                                  {12, 1.75, 10.2}, {14, 2, 12}, {16, 2, 14}, {18, 2.5, 15.5}, {20, 2.5, 17.5}, {24, 3, 21}};
    for (const auto &r : t)
        if (std::abs(d - r[2]) < 0.06) {
            if (pitch) *pitch = r[1];
            return r[0];
        }
    return 0;
}

AutoPlan planLatheAuto(const Job &src, const std::vector<LatheFeature> &features, const std::vector<Tool> &depot, const AutoRules &ru) {
    AutoPlan plan;
    const Profile &pr = src.profile;
    if (!pr.valid()) {
        plan.notes << QStringLiteral("Parça profili yok");
        return plan;
    }
    Picker tools(src, depot, ru.programFirst, plan);
    // Hesap için iş: yalnız planın takımları ve o ana kadarki işlemler
    Job job = src;
    job.ops.clear();

    auto need = [&](const QString &what) { if (!plan.missing.contains(what)) plan.missing << what; };
    auto make = [&](OpKind k, const Tool &t) {  // işlem, seçilen takımın değerleriyle
        Job one = job;
        one.tools = {t};
        Operation op = makeOperation(k, one);
        op.p.station = t.station;
        return op;
    };
    auto add = [&](Operation op, const QString &target, const QString &note = QString(), bool ok = true) {
        job.tools = plan.tools;
        op.dirty = true;
        AutoRow r;
        r.target = target;
        r.ok = ok;
        QStringList n;
        if (!note.isEmpty()) n << note;
        if (!compute(op, job, int(job.ops.size())) || op.moves.empty()) {
            r.ok = false;
            n << QStringLiteral("yol hesaplanamadı");
        }
        n << op.warnings;
        n.removeDuplicates();
        r.note = n.join(QStringLiteral("; "));
        r.op = op;
        if (r.ok) job.ops.push_back(op);  // sonrakiler buna göre hesaplanır
        plan.rows.push_back(std::move(r));
    };
    auto peckFor = [&](double depth, double dia) { return depth > ru.peckLD * dia ? std::max(1.0, std::round(dia * 0.5 * 2) / 2) : 0.0; };

    auto first = [&](LatheFeature::Type t) -> const LatheFeature * {
        for (const LatheFeature &f : features)
            if (f.type == t && !f.back) return &f;
        return nullptr;
    };
    const auto roughScore = [](const Tool &t) {
        double s = t.shape == 'C' || t.shape == 'W' ? 20 : t.shape == 'S' || t.shape == 'T' ? 10 : 0;
        if (t.kappa < 90) s -= 8;  // omuza dik yanaşamaz
        s -= std::abs(t.noseR - 0.8) * 5 + std::abs(t.doc - 2.5);
        return std::max(0.0, 20 + s);
    };

    // ---- 1 Alın
    const LatheFeature *ff = first(LatheFeature::FrontFace);
    if (ru.face && ff && src.stock.faceAllow > 0.01) {
        if (const Tool *t = tools.pick(OpKind::Face, roughScore)) {
            Operation op = make(OpKind::Face, *t);
            applyFeature(op, *ff, job);
            // boru kütükte alın deliğin içine kadar, dolu kütükte merkeze kadar: delik sonradan delinir
            op.p.faceToDia = src.stock.boreDia > 0.5 ? src.stock.boreDia : -1;
            add(op, ff->typeName());
        } else need(QStringLiteral("Dış torna kateri"));
    }

    // ---- 2 Eksen deliği: punta, matkap
    double bore = src.stock.boreDia, minR = 1e30, maxRi = 0, deepest = 0;
    for (const QPointF &q : pr.inner)
        if (q.y() > 0.01) { minR = std::min(minR, q.y()); maxRi = std::max(maxRi, q.y()); deepest = std::min(deepest, q.x()); }
    const bool hasBore = minR < 1e29, through = deepest <= pr.zMin + 0.05;
    const LatheFeature *ch = first(LatheFeature::CenterHole);
    const LatheFeature *ip = first(LatheFeature::InnerProfile);
    bool boreExact = false;
    if (hasBore && (ch || ip) && bore < 2 * minR - 1e-3 && ru.drill) {
        const double d = 2 * minR;
        const double len = -deepest + src.stock.faceAllow;
        auto exact = [&](const Tool &t) { return std::abs(t.dia - d) <= ru.drillTol && drillReach(t) >= len ? 50 - std::abs(t.dia - d) * 100 : -1.0; };
        const Tool *t = ch ? tools.pick(OpKind::Drill, exact) : nullptr;
        boreExact = t != nullptr;
        if (!t) t = tools.pick(OpKind::Drill, [&](const Tool &q) { return q.dia <= d - ru.preDrillGap + 1e-6 && q.dia >= std::max(3.0, bore + 0.5) && drillReach(q) >= len ? q.dia : -1.0; });
        if (!t && bore < 1) {
            need(QStringLiteral("Matkap Ø%1, boy en az %2 mm").arg(mm(ch ? d : d - ru.preDrillGap), mm(len)));
            plan.notes << QStringLiteral("Eksen deliğine uygun matkap olmadığı için iç işlemler eklenmedi");
        }
        if (t) {
            const double dd = t->dia;
            const Tool drill = *t;
            if (ru.spot && bore < 1 && !indexable(drill)) {
                if (const Tool *s = tools.pick(OpKind::CenterDrill, [](const Tool &q) { return std::max(0.0, 20 - std::abs(q.dia - 6)); })) add(make(OpKind::CenterDrill, *s), QStringLiteral("Eksen"));
                else need(QStringLiteral("Punta matkabı"));
            }
            Operation op = make(OpKind::Drill, drill);
            QString note;
            if (boreExact) {
                applyFeature(op, *ch, job);
                if (through) { op.p.depth = -pr.zMin + 1; op.p.fullDiaDepth = true; }
            } else {
                op.p.fullDiaDepth = through;
                op.p.depth = through ? -pr.zMin + 1 : -deepest - 0.2;  // kör delikte uç konisi dibi geçmez
                note = QStringLiteral("ön delik, Ø%1 içi tornalanır").arg(mm(d));
            }
            op.p.peck = peckFor(op.p.depth, dd);
            op.p.drillCycle = op.p.peck > 0 ? 0 : 3;  // G74 gagalama ya da G81
            op.name = QStringLiteral("Delik Ø%1").arg(mm(dd));
            add(op, ch ? ch->typeName() : QStringLiteral("Eksen"), note);
            if (plan.rows.back().ok) bore = std::max(bore, dd);
            else boreExact = false;
        }
    }

    // ---- 3 Dış ve iç kaba, 4 bitirme
    const bool outer = first(LatheFeature::OuterProfile) != nullptr;
    const QString outName = QStringLiteral("Dış profil"), inName = QStringLiteral("İç profil");
    if (outer && ru.rough) {
        if (const Tool *t = tools.pick(OpKind::RoughOD, roughScore)) {
            Operation op = make(OpKind::RoughOD, *t);
            op.p.allowX = ru.finish ? ru.roughAllowX : 0;
            op.p.allowZ = ru.finish ? ru.roughAllowZ : 0;
            add(op, outName);
        } else need(QStringLiteral("Dış kaba kateri"));
    }
    // içeride tornalanacak yer: matkap tam ölçüye delmediyse ya da delik kademeli / pahlıysa
    const bool turnInside = hasBore && bore > 0.5 && (ip || ch) && (!boreExact || maxRi > minR + 0.05);
    auto barScore = [&](bool rough) {
        return [=](const Tool &t) {
            if (t.dia > bore + 1e-6) return -1.0;
            return std::max(0.0, 40 + t.dia * 0.5 - std::abs(t.noseR - (rough ? 0.8 : 0.4)) * 20 + (rough ? 0 : t.shape == 'D' || t.shape == 'V' ? 3 : 0));
        };
    };
    bool insideRough = false;
    if (turnInside && ru.rough && maxRi - bore / 2 > ru.roughAllowX) {
        if (const Tool *t = tools.pick(OpKind::RoughID, barScore(true))) {
            Operation op = make(OpKind::RoughID, *t);
            op.p.allowX = ru.finish ? ru.roughAllowX : 0;
            op.p.allowZ = ru.finish ? ru.roughAllowZ : 0;
            add(op, inName);
            insideRough = plan.rows.back().ok;
        } else need(QStringLiteral("İç kaba barası (en çok Ø%1 delik)").arg(mm(bore)));
    }
    if (outer && ru.finish) {
        const double steep = steepestDescent(pr);
        const Tool *t = tools.pick(OpKind::FinishOD, [&](const Tool &q) {
            double s = 40 - std::abs(q.noseR - 0.4) * 20 + (q.shape == 'D' ? 6 : q.shape == 'V' ? 4 : 0);
            if (q.kappa < 90) s -= 8;
            if (steep > 1 && steep < 60 && q.maxDescentDeg() < steep) s -= 15;
            return std::max(0.0, s);
        });
        if (t) {
            Operation op = make(OpKind::FinishOD, *t);
            QString note;
            if (steep > 1) {
                if (steep <= t->maxDescentDeg()) op.p.ignoreUndercuts = false;  // takımın girebildiği ters eğim işlenir
                else note = QStringLiteral("geriye inen %1° yüzeye bu takım giremez, orada malzeme kalır").arg(std::round(steep));
            }
            add(op, outName, note);
        } else need(QStringLiteral("Dış bitirme kateri"));
    }
    if (turnInside && ru.finish) {
        if (const Tool *t = tools.pick(OpKind::FinishID, barScore(false))) {
            Operation op = make(OpKind::FinishID, *t);
            add(op, inName, !insideRough && maxRi - bore / 2 > 1.0 ? QStringLiteral("kaba yapılmadan bitirme: paso kalın olabilir") : QString());
        } else need(QStringLiteral("İç bitirme barası (en çok Ø%1 delik)").arg(mm(bore)));
    }

    // ---- 5 Kanallar
    if (ru.groove)
        for (const LatheFeature &f : features) {
            if (f.back || (f.type != LatheFeature::Groove && f.type != LatheFeature::InnerGroove)) continue;
            const bool in = f.type == LatheFeature::InnerGroove;
            const double w = f.zFront - f.zBack;
            const OpKind k = in ? OpKind::GrooveID : OpKind::GrooveOD;
            const Tool *t = tools.pick(k, [&](const Tool &q) {
                if (q.orient == 1 || q.width > w + 0.01 || q.depthMax < f.depth - 0.01 || (in && q.dia > f.dia + 1e-6)) return -1.0;
                return 10 + q.width;
            });
            if (!t) {
                need(QStringLiteral("%1 kanal ucu, en çok %2 mm, derinlik %3 mm").arg(in ? QStringLiteral("İç") : QStringLiteral("Dış"), mm(w), mm(f.depth)));
                continue;
            }
            Operation op = make(k, *t);
            applyFeature(op, f, job);
            add(op, f.describe());
        }

    // ---- 6 Diş ve eksende kılavuz: modelde diş geometrisi yok, işaretleme kullanıcının
    const QString guess = QStringLiteral("tahmin: ölçü diş çapına uyuyor. Gerçekten dişse işaretleyin");
    if (ru.thread)
        for (const LatheFeature &f : features) {
            if (f.back || (f.type != LatheFeature::Thread && f.type != LatheFeature::InnerThread)) continue;
            const bool in = f.type == LatheFeature::InnerThread;
            if (in && ru.tapHoles && boreExact && metricTapForDrill(bore) > 0) continue;  // aynı deliğe kılavuz önerilir
            const OpKind k = in ? OpKind::ThreadID : OpKind::ThreadOD;
            const Tool *t = tools.pick(k, [&](const Tool &q) { return in && q.dia > f.dia ? -1.0 : 10.0; });
            if (!t) { need(in ? QStringLiteral("İç diş kateri") : QStringLiteral("Dış diş kateri")); continue; }
            Operation op = make(k, *t);
            applyFeature(op, f, job);
            op.p.rpm = rpmFromVc(op.p.vc, rpmRefDia(op, job), 4000);
            add(op, QStringLiteral("M%1x%2").arg(f.dia).arg(f.pitch), f.estimated ? guess : QString(), !f.estimated);
        }
    auto tapFor = [&](const LatheFeature &f, OpKind k) {
        double pitch = 0;
        const double M = metricTapForDrill(f.dia, &pitch);
        if (!ru.tapHoles || M <= 0) return;
        const Tool *t = tools.pick(k, [&](const Tool &q) { return std::abs(q.dia - M) < 0.01 && std::abs(q.pitch - pitch) < 0.01 ? 10.0 : -1.0; });
        if (!t) return;  // kılavuz deposunda yoksa sessiz geçilir: delik zaten dişsiz olabilir
        Operation op = make(k, *t);
        applyFeature(op, f, job);
        op.name = QStringLiteral("Kılavuz M%1x%2").arg(M).arg(pitch);
        add(op, f.typeName(), guess, false);
    };
    if (ch && boreExact) tapFor(*ch, OpKind::Tap);

    // ---- 7 C ekseni: delik, kılavuz, freze
    for (const LatheFeature &f : features) {
        if (f.back) continue;
        const bool ax = f.type == LatheFeature::AxialHoles, rad = f.type == LatheFeature::RadialHoles;
        if (!ru.cHoles || (!ax && !rad)) continue;
        const OpKind k = ax ? OpKind::CDrillAxial : OpKind::CDrillRadial;
        const Tool *t = tools.pick(k, [&](const Tool &q) { return !q.endMill && std::abs(q.dia - f.dia) <= ru.drillTol ? 10.0 : -1.0; });
        if (!t) { need(QStringLiteral("Tahrikli %1 matkap Ø%2").arg(ax ? QStringLiteral("eksenel") : QStringLiteral("radyal"), mm(f.dia))); continue; }
        Operation op = make(k, *t);
        applyFeature(op, f, job);
        op.p.liveRpm = rpmFromVc(t->vc * materialVcFactor(src.material), t->dia, 6000);
        op.p.liveFeed = std::max(10.0, std::round(op.p.liveRpm * (t->feed > 0 ? t->feed : 0.1)));
        op.p.peck = peckFor(op.p.depth, t->dia);
        add(op, f.describe());
        if (plan.rows.back().ok) tapFor(f, ax ? OpKind::CTapAxial : OpKind::CTapRadial);
    }
    if (ru.cMill)
        for (const LatheFeature &f : features) {
            if (f.back || !f.isMill()) continue;
            const OpKind k = f.type == LatheFeature::FaceMill ? OpKind::CMillFace : OpKind::CMillSide;
            const double w = f.mill.open ? 1e9 : std::min(f.width, f.length);  // dışa açık alanda takım çapı dar kenara bağlı değil
            const Tool *t = tools.pick(k, [&](const Tool &q) { return q.endMill && q.dia <= std::max(1.0, w * 0.95) ? (f.mill.open ? 30 - std::abs(q.dia - 10) : q.dia) : -1.0; });
            if (!t) { need(QStringLiteral("Tahrikli parmak freze, en çok Ø%1").arg(mm(w * 0.95))); continue; }
            Operation op = make(k, *t);
            applyFeature(op, f, job);
            add(op, f.describe());
        }

    // ---- 8 Kesme
    if (ru.part) {
        const double rest = src.stock.length - src.stock.faceAllow + pr.zMin;  // parçanın arkasında kalan çubuk
        if (rest > 3) {
            const double R = pr.outerAt(pr.zMin + 0.01), wall = std::max(R, 1.0) - (through && hasBore ? std::max(0.0, pr.innerAt(pr.zMin + 0.01)) : 0.0);
            const Tool *t = tools.pick(OpKind::Part, [&](const Tool &q) { return q.width < rest && q.depthMax >= wall - 0.01 ? 20 - q.width : -1.0; });
            if (!t) need(QStringLiteral("Kesme kalemi, derinlik en az %1 mm").arg(mm(wall)));
            else {
                const bool room = pr.zMin - t->width - 1 > src.stock.chuckZ();
                add(make(OpKind::Part, *t), QStringLiteral("Parça arkası"), room ? QString() : QStringLiteral("kesme yeri aynaya çok yakın: çubuğu daha uzun çıkarın"), room);
            }
        }
    }

    int back = 0, angled = 0;
    for (const LatheFeature &f : features) {
        if (f.type == LatheFeature::AngledHole) ++angled;
        else if (f.back) ++back;
    }
    if (back) plan.notes << QStringLiteral("%1 arka taraf unsuru eklenmedi: parçayı ters çevirip yeniden çalıştırın").arg(back);
    if (angled) plan.notes << QStringLiteral("%1 açılı delik bu tezgahta (B ekseni yok) işlenemez").arg(angled);
    // Seçilip de hiçbir satırda kullanılmayan takım listede kalmaz
    auto used = [&](int st) { return std::any_of(plan.rows.begin(), plan.rows.end(), [&](const AutoRow &r) { return r.op.p.station == st; }); };
    plan.tools.erase(std::remove_if(plan.tools.begin(), plan.tools.end(), [&](const Tool &t) { return !used(t.station); }), plan.tools.end());
    plan.fromDepot.erase(std::remove_if(plan.fromDepot.begin(), plan.fromDepot.end(), [&](int s) { return !used(s); }), plan.fromDepot.end());
    return plan;
}

}  // namespace lathe
