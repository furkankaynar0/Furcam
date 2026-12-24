// Torna: 2D malzeme simülasyonu, çevrim süresi ve Fanuc 0i-TF Plus postu (SMEC SL2500BM)
#include "Lathe.h"
#include "LatheSpecial.h"

#include "clipper2/clipper.h"

#include <QDateTime>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

using namespace Clipper2Lib;

namespace lathe {

namespace {
constexpr double kPi = 3.14159265358979323846;

PathsD toPaths(const Region &r) {
    PathsD out;
    for (const Poly &p : r) {
        PathD q;
        for (const QPointF &pt : p) q.emplace_back(pt.x(), pt.y());
        out.push_back(std::move(q));
    }
    return out;
}
Region fromPaths(const PathsD &ps) {
    Region out;
    for (const PathD &p : ps) {
        Poly q;
        for (const PointD &pt : p) q.emplace_back(pt.x, pt.y);
        out.push_back(std::move(q));
    }
    return out;
}

Poly hull(std::vector<QPointF> s) {
    std::sort(s.begin(), s.end(), [](const QPointF &p, const QPointF &q) { return p.x() < q.x() || (p.x() == q.x() && p.y() < q.y()); });
    s.erase(std::unique(s.begin(), s.end()), s.end());
    if (s.size() < 3) return s;
    Poly h;
    auto cr = [](const QPointF &o, const QPointF &a, const QPointF &b) { return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x()); };
    for (int pass = 0; pass < 2; ++pass) {
        const size_t st = h.size();
        for (size_t i = 0; i < s.size(); ++i) {
            const QPointF &p = pass == 0 ? s[i] : s[s.size() - 1 - i];
            while (h.size() >= st + 2 && cr(h[h.size() - 2], h.back(), p) <= 0) h.pop_back();
            h.push_back(p);
        }
        h.pop_back();
    }
    return h;
}

bool isCAxis(OpKind k) { return isCDrill(k) || isCMill(k) || k == OpKind::KeySlot; }
// C ekseni hareketinin dünya noktası (freze: alında kutupsal, yanda silindir üstünde)
QVector3D cPoint(const Move &m) {
    const double c = m.c * kPi / 180;
    return QVector3D(float(m.z), float(m.r * std::sin(c)), float(m.r * std::cos(c)));
}

QString num(double v, int dec = 3) {
    if (dec <= 0) return QString::number(std::llround(v));
    if (std::abs(v) < 0.5 * std::pow(10.0, -dec)) v = 0;
    QString s = QString::number(v, 'f', dec);
    while (s.endsWith('0')) s.chop(1);
    if (s == QLatin1String("-0.")) s = QStringLiteral("0.");
    return s;
}

// Yarıçap ve devir: CSS'te r'ye göre, sınırla
double rpmAt(const OpParams &p, double r, int machineMax) {
    const int cap = std::min(machineMax, p.maxRpm > 0 ? p.maxRpm : machineMax);
    if (!p.css) return std::min<double>(cap, std::max(1, p.rpm));
    const double d = std::max(1.0, 2 * std::abs(r));
    return std::min<double>(cap, p.vc * 1000.0 / (kPi * d));
}

int threadRpm(const OpParams &p, int machineMax) {
    const double d = std::max(1.0, p.threadDia);
    return int(std::min<double>(std::min(machineMax, p.maxRpm > 0 ? p.maxRpm : machineMax), p.vc * 1000.0 / (kPi * d)));
}

int drillRpm(const OpParams &p, const Tool *t, int machineMax) {
    const double d = t ? std::max(1.0, t->dia) : 10.0;
    return int(std::min<double>(std::min(machineMax, p.maxRpm > 0 ? p.maxRpm : machineMax), p.vc * 1000.0 / (kPi * d)));
}

}  // namespace

Region stockRegion(const Stock &s) {
    const double z1 = s.faceAllow, z0 = s.faceAllow - s.length;
    const double r0 = std::max(0.0, s.boreDia / 2), r1 = s.diameter / 2;
    return {{{z0, r0}, {z1, r0}, {z1, r1}, {z0, r1}}};
}

Region partRegion(const Profile &p) {
    if (!p.valid()) return {};
    const PathsD u = Union(toPaths({p.section()}), FillRule::NonZero, 4);
    return fromPaths(u);
}

Poly sweep(const Poly &shape, const Move &a, const Move &b) {
    std::vector<QPointF> pts;
    pts.reserve(shape.size() * 2);
    for (const QPointF &q : shape) {
        pts.emplace_back(q.x() + a.z, q.y() + a.r);
        pts.emplace_back(q.x() + b.z, q.y() + b.r);
    }
    return hull(std::move(pts));
}

// Oynatmada ileri sarma için ara kayıt: belirli bir hareketten sonraki tüm durum
struct SimCache {
    struct State {
        int op = 0, move = 1;       // bu işlemin bu hareketinden devam edilir
        PathsD stock, gouge;        // kalan malzeme; bu işlemdeki dalma alanı
        QStringList warnings;
        double gougeArea = 0;
        int rapidHits = 0;
        Move prev;
    };
    std::vector<State> states;      // (op, move) sırasıyla
    const Job *job = nullptr;
};

std::shared_ptr<SimCache> makeSimCache() { return std::make_shared<SimCache>(); }

SimResult simulate(const Job &job, int upToOp, int upToMove) { return simulate(job, upToOp, upToMove, nullptr); }

SimResult simulate(const Job &job, int upToOp, int upToMove, SimCache *cache) {
    SimResult res;
    PathsD part = toPaths(partRegion(job.profile));
    // parçayı 0.01 küçült: ucu değen bitirme pasoları dalma sayılmasın
    PathsD partIn = part.empty() ? part : InflatePaths(part, -0.01, JoinType::Miter, EndType::Polygon, 2.0, 4);
    const int nOps = upToOp < 0 ? int(job.ops.size()) : std::min(int(job.ops.size()), upToOp + 1);
    const int lastMove = upToMove;  // son işlemde
    PathsD stock;
    int rapidHits = 0;
    int startOp = 0, startMove = 1;
    PathsD gouge;
    Move resumePrev;
    bool resumed = false;
    if (cache && cache->job != &job) { cache->states.clear(); cache->job = &job; }
    if (cache) {
        // hedefe en yakın önceki ara kayıt
        const SimCache::State *best = nullptr;
        for (const auto &st : cache->states) {
            const bool before = st.op < nOps - 1 || (st.op == nOps - 1 && (upToMove < 0 || st.move <= upToMove + 1));
            if (before) best = &st;
            else break;
        }
        if (best) {
            stock = best->stock;
            gouge = best->gouge;
            res.warnings = best->warnings;
            res.gougeArea = best->gougeArea;
            rapidHits = best->rapidHits;
            startOp = best->op;
            startMove = best->move;
            resumePrev = best->prev;
            resumed = true;
        }
    }
    if (!resumed) stock = toPaths(stockRegion(job.stock));
    constexpr int kEvery = 60;  // ara kayıt aralığı (hareket)
    for (int oi = startOp; oi < nOps; ++oi) {
        const Operation &op = job.ops[oi];
        const bool resumeHere = resumed && oi == startOp;
        if (!resumeHere) gouge.clear();
        if (isCAxis(op.kind) || op.kind == OpKind::Polygon) continue;  // dönel değil: LatheMilled keser
        const bool threadOp = op.kind == OpKind::ThreadOD || op.kind == OpKind::ThreadID || op.kind == OpKind::ThreadProfile || op.kind == OpKind::Knurl;  // diş ve tırtıl modelde yok
        const Tool *t = job.tool(op.p.station);
        if (!t || op.moves.empty()) continue;
        const Poly shape = t->shape2D();
        // takımın kesmeyen gövdesi (bitirme ucu dışındaki kısım) da sayılır: basit model
        const int nm = (oi == nOps - 1 && lastMove >= 0) ? std::min<int>(int(op.moves.size()), lastMove + 1) : int(op.moves.size());
        PathsD batch;
        Move prev = op.moves.front();
        prev.type = Move::Rapid;
        if (resumeHere) prev = resumePrev;
        auto flush = [&]() {
            if (batch.empty()) return;
            const PathsD cut = Union(batch, FillRule::NonZero, 4);
            if (!partIn.empty() && !threadOp) {
                const PathsD g = Intersect(cut, partIn, FillRule::NonZero, 4);
                const double a = std::abs(Area(g));
                if (a > 0.01) {
                    res.gougeArea += a;
                    for (const PathD &q : g) gouge.push_back(q);
                }
            }
            stock = Difference(stock, cut, FillRule::NonZero, 4);
            batch.clear();
        };
        for (int i = resumeHere ? startMove : 1; i < nm; ++i) {
            if (cache && i % kEvery == 0) {
                flush();
                const bool have = !cache->states.empty() &&
                                  (cache->states.back().op > oi || (cache->states.back().op == oi && cache->states.back().move >= i));
                if (!have) {
                    SimCache::State st;
                    st.op = oi; st.move = i; st.stock = stock; st.gouge = gouge; st.warnings = res.warnings;
                    st.gougeArea = res.gougeArea; st.rapidHits = rapidHits; st.prev = prev;
                    cache->states.push_back(std::move(st));
                }
            }
            const Move &m = op.moves[i];
            const Poly sw = sweep(shape, prev, m);
            PathD q, qm;
            bool neg = false;
            for (const QPointF &pt : sw) {
                q.emplace_back(pt.x(), pt.y());
                qm.emplace_back(pt.x(), -pt.y());  // eksenin öbür yarısı (dönel parça: aynı malzeme)
                neg = neg || pt.y() < 0;
            }
            if (neg) {
                std::reverse(qm.begin(), qm.end());
                PathsD both = Union(PathsD{q, qm}, FillRule::NonZero, 4);
                q.clear();
                if (m.type != Move::Rapid) {
                    for (PathD &b : both) batch.push_back(std::move(b));
                    if (batch.size() > 150) flush();
                    prev = m;
                    continue;
                }
                flush();
                const PathsD hit = Intersect(both, stock, FillRule::NonZero, 4);
                if (std::abs(Area(hit)) > 0.05 && rapidHits < 5) {
                    ++rapidHits;
                    res.warnings << QStringLiteral("%1: hızlı hareket malzemeye çarpıyor (Z%2 X%3)")
                                        .arg(op.title()).arg(m.z, 0, 'f', 2).arg(2 * m.r, 0, 'f', 2);
                }
                prev = m;
                continue;
            }
            if (m.type == Move::Rapid) {
                flush();
                const PathsD hit = Intersect(PathsD{q}, stock, FillRule::NonZero, 4);
                if (std::abs(Area(hit)) > 0.05 && rapidHits < 5) {
                    ++rapidHits;
                    res.warnings << QStringLiteral("%1: hızlı hareket malzemeye çarpıyor (Z%2 X%3)")
                                        .arg(op.title()).arg(m.z, 0, 'f', 2).arg(2 * m.r, 0, 'f', 2);
                }
            } else {
                batch.push_back(std::move(q));
                if (batch.size() > 150) flush();
            }
            prev = m;
        }
        flush();
        if (!gouge.empty())
            res.warnings << QStringLiteral("%1: parçaya dalma (%2 mm²)").arg(op.title()).arg(std::abs(Area(gouge)), 0, 'f', 2);
        // işlem sonu ara kaydı (sonraki işlem baştan başlar); yalnız işlem tamamen işlendiyse
        if (cache && nm == int(op.moves.size()) && oi + 1 < int(job.ops.size())) {
            const bool have = !cache->states.empty() && cache->states.back().op >= oi + 1;
            if (!have) {
                SimCache::State st;
                st.op = oi + 1; st.move = 1; st.stock = stock; st.warnings = res.warnings;
                st.gougeArea = res.gougeArea; st.rapidHits = rapidHits;
                const Operation &nx = job.ops[size_t(oi + 1)];
                if (!nx.moves.empty()) { st.prev = nx.moves.front(); st.prev.type = Move::Rapid; }
                cache->states.push_back(std::move(st));
            }
        }
    }
    res.remaining = fromPaths(stock);
    return res;
}

CycleRates &cycleRates() {
    static CycleRates r;
    return r;
}

double cycleMinutes(const Job &job, double rapidMmMin) {
    const CycleRates k = rapidMmMin > 0 ? CycleRates{rapidMmMin, 0.05, 1} : cycleRates();
    rapidMmMin = k.rapid;
    double min = 0, changes = 0;
    for (const Operation &op : job.ops) {
        for (size_t i = 1; i < op.moves.size(); ++i) {
            const Move &a = op.moves[i - 1], &b = op.moves[i];
            const double L = std::hypot(b.z - a.z, b.r - a.r);
            if (b.type == Move::Rapid) { min += L / rapidMmMin; continue; }
            if (isCMill(op.kind)) {
                double Lm;
                if (op.kind == OpKind::CMillSide && std::abs(a.r - b.r) < 1e-9) Lm = std::hypot(b.z - a.z, (b.c - a.c) * kPi / 180 * b.r);
                else Lm = double((cPoint(b) - cPoint(a)).length());
                min += Lm / std::max(1.0, b.type == Move::Rapid ? 3000.0 : op.p.liveFeed * b.feedPct / 100.0);
                continue;
            }
            if (isCAxis(op.kind)) { min += L / std::max(1.0, op.p.liveFeed); continue; }
            double rpm;
            double f = op.p.feed * b.feedPct / 100.0;
            if (b.type == Move::Thread) f = op.p.pitch;
            if (op.p.rpmDirect && !op.p.css) rpm = std::clamp(op.p.rpm, 1, 4000);
            else if (b.type == Move::Thread) rpm = threadRpm(op.p, 4000);
            else if (op.kind == OpKind::Drill || op.kind == OpKind::CenterDrill) rpm = drillRpm(op.p, job.tool(op.p.station), 4000);
            else rpm = op.p.css ? rpmFromVc(op.p.vc, rpmRefDia(op, job), std::min(op.p.maxRpm, 4000)) : rpmAt(op.p, 0.5 * (a.r + b.r), 4000);
            min += L / std::max(1.0, f * rpm);
        }
        changes += k.toolChangeMin;
    }
    return min * k.factor + changes;
}

QJsonObject PostSettings::toJson() const {
    QJsonObject o;
    o["programNumber"] = programNumber; o["programName"] = programName; o["shopName"] = shopName;
    o["maxRpm"] = maxRpm; o["spindleCCW"] = spindleCCW; o["g28Home"] = g28Home; o["g28OneLine"] = g28OneLine; o["toolChangeX"] = toolChangeX;
    o["toolChangeZ"] = toolChangeZ; o["optionalStop"] = optionalStop; o["chipConveyor"] = chipConveyor;
    o["arcs"] = arcs; o["tolerance"] = tolerance; o["cAxisOn"] = cAxisOn; o["cAxisOff"] = cAxisOff; o["liveDir"] = liveDir; o["tapM"] = tapM; o["liveTapM"] = liveTapM; o["workOffset"] = workOffset; o["polarRapidFeed"] = polarRapidFeed;
    o["barFeed"] = barFeed; o["barStopStation"] = barStopStation; o["barStopZ"] = barStopZ; o["barDwell"] = barDwell;
    o["barOpenM"] = barOpenM; o["barCloseM"] = barCloseM; o["barPushM"] = barPushM; o["partCountM"] = partCountM; o["barLoop"] = barLoop;
    o["catcherInM"] = catcherInM; o["catcherOutM"] = catcherOutM;
    o["polyOnM"] = polyOnM; o["polyOffM"] = polyOffM; o["waveOnM"] = waveOnM; o["waveOffM"] = waveOffM;
    return o;
}
void PostSettings::fromJson(const QJsonObject &o) {
    programNumber = o.value("programNumber").toInt(programNumber);
    programName = o.value("programName").toString(programName);
    shopName = o.value("shopName").toString(shopName);
    maxRpm = o.value("maxRpm").toInt(maxRpm);
    spindleCCW = o.value("spindleCCW").toBool(spindleCCW);
    g28Home = o.value("g28Home").toBool(g28Home);
    g28OneLine = o.value("g28OneLine").toBool(g28OneLine);
    toolChangeX = o.value("toolChangeX").toDouble(toolChangeX);
    toolChangeZ = o.value("toolChangeZ").toDouble(toolChangeZ);
    optionalStop = o.value("optionalStop").toBool(optionalStop);
    chipConveyor = o.value("chipConveyor").toBool(chipConveyor);
    arcs = o.value("arcs").toBool(arcs);
    tolerance = o.value("tolerance").toDouble(tolerance);
    cAxisOn = o.value("cAxisOn").toString(cAxisOn);
    cAxisOff = o.value("cAxisOff").toString(cAxisOff);
    liveDir = o.value("liveDir").toInt(liveDir);
    tapM = o.value("tapM").toString(tapM);
    liveTapM = o.value("liveTapM").toString(liveTapM);
    polarRapidFeed = std::clamp(o.value("polarRapidFeed").toDouble(polarRapidFeed), 100.0, 20000.0);
    workOffset = std::clamp(o.value("workOffset").toInt(workOffset), 54, 59);
    barFeed = o.value("barFeed").toBool(barFeed);
    barStopStation = o.value("barStopStation").toInt(barStopStation);
    barStopZ = o.value("barStopZ").toDouble(barStopZ);
    barDwell = o.value("barDwell").toDouble(barDwell);
    // eski kayıtlarda boştu: boşsa tezgahın kodu (M11 / M10) kalır
    if (const QString m = o.value("barOpenM").toString(); !m.isEmpty()) barOpenM = m;
    if (const QString m = o.value("barCloseM").toString(); !m.isEmpty()) barCloseM = m;
    barPushM = o.value("barPushM").toString(barPushM);
    partCountM = o.value("partCountM").toString(partCountM);
    barLoop = o.value("barLoop").toBool(barLoop);
    catcherInM = o.value("catcherInM").toString(catcherInM);
    catcherOutM = o.value("catcherOutM").toString(catcherOutM);
    polyOnM = o.value("polyOnM").toString(polyOnM);
    polyOffM = o.value("polyOffM").toString(polyOffM);
    waveOnM = o.value("waveOnM").toString(waveOnM);
    waveOffM = o.value("waveOffM").toString(waveOffM);
}

namespace {

struct Emitter {
    QStringList lines;
    QString lastG;  // modal hareket
    double lastZ = 1e30, lastX = 1e30;
    QString lastF;
    void add(const QString &s) { lines << s; }
    void move(const QString &g, double z, double r, const QString &f = QString()) {
        const double x = 2 * r;
        const bool cx = std::abs(x - lastX) > 5e-4, cz = std::abs(z - lastZ) > 5e-4;
        if (!cx && !cz) return;
        QStringList w;
        if (g != lastG) w << g;
        if (cx) w << QStringLiteral("X") + num(x);
        if (cz) w << QStringLiteral("Z") + num(z);
        if (!f.isEmpty() && f != lastF && g != QLatin1String("G00")) { w << QStringLiteral("F") + f; lastF = f; }
        lastG = g;
        lastX = x;
        lastZ = z;
        lines << w.join(' ');
    }
    void arc(bool cw, double z, double r, double R, const QString &f) {
        QString s = cw ? QStringLiteral("G02") : QStringLiteral("G03");
        s += QStringLiteral(" X") + num(2 * r) + QStringLiteral(" Z") + num(z) + QStringLiteral(" R") + num(R);
        if (!f.isEmpty() && f != lastF) { s += QStringLiteral(" F") + f; lastF = f; }
        lastG = cw ? "G02" : "G03";
        lastX = 2 * r;
        lastZ = z;
        lines << s;
    }
    void reset() { lastG.clear(); lastZ = lastX = 1e30; lastF.clear(); }
};

// Ardışık ilerleme noktalarında doğru ve yay (G02/G03) bul
struct Piece { bool arc = false; bool cw = false; double R = 0; QPointF p; };
std::vector<Piece> fitChain(const std::vector<QPointF> &pts, double tol, bool arcs) {
    std::vector<Piece> out;
    size_t i = 0;
    const size_t n = pts.size();
    auto onLine = [&](size_t a, size_t b) {
        const QPointF A = pts[a], B = pts[b];
        const double dx = B.x() - A.x(), dy = B.y() - A.y(), L = std::hypot(dx, dy);
        for (size_t k = a + 1; k < b; ++k) {
            const double d = L < 1e-12 ? std::hypot(pts[k].x() - A.x(), pts[k].y() - A.y()) : std::abs((pts[k].x() - A.x()) * dy - (pts[k].y() - A.y()) * dx) / L;
            if (d > tol) return false;
            // geri dönüş yok
            if (L > 1e-12 && ((pts[k].x() - A.x()) * dx + (pts[k].y() - A.y()) * dy) < -tol) return false;
        }
        return true;
    };
    auto circle = [&](size_t a, size_t b, QPointF &c, double &R) {
        const size_t m = (a + b) / 2;
        const QPointF A = pts[a], B = pts[m], C = pts[b];
        const double d = 2 * (A.x() * (B.y() - C.y()) + B.x() * (C.y() - A.y()) + C.x() * (A.y() - B.y()));
        if (std::abs(d) < 1e-12) return false;
        const double a2 = A.x() * A.x() + A.y() * A.y(), b2 = B.x() * B.x() + B.y() * B.y(), c2 = C.x() * C.x() + C.y() * C.y();
        c = QPointF((a2 * (B.y() - C.y()) + b2 * (C.y() - A.y()) + c2 * (A.y() - B.y())) / d,
                    (a2 * (C.x() - B.x()) + b2 * (A.x() - C.x()) + c2 * (B.x() - A.x())) / d);
        R = std::hypot(A.x() - c.x(), A.y() - c.y());
        if (R > 500 || R < 0.05) return false;
        for (size_t k = a; k <= b; ++k) {
            if (std::abs(std::hypot(pts[k].x() - c.x(), pts[k].y() - c.y()) - R) > tol) return false;
            if (k < b) {  // kirişin ortası da yayda olmalı (seyrek noktalar arasında köprü kurulmasın)
                const QPointF m = 0.5 * (pts[k] + pts[k + 1]);
                if (std::abs(std::hypot(m.x() - c.x(), m.y() - c.y()) - R) > tol) return false;
            }
        }
        // tek yönlü ve 180°'den küçük
        double sum = 0;
        for (size_t k = a; k < b; ++k) {
            const double t0 = std::atan2(pts[k].y() - c.y(), pts[k].x() - c.x()), t1 = std::atan2(pts[k + 1].y() - c.y(), pts[k + 1].x() - c.x());
            double dt = t1 - t0;
            while (dt > kPi) dt -= 2 * kPi;
            while (dt < -kPi) dt += 2 * kPi;
            if (k > a && dt * sum < 0) return false;
            sum += dt;
        }
        return std::abs(sum) < kPi * 0.95;
    };
    while (i + 1 < n) {
        size_t j = i + 1;
        while (j + 1 < n && onLine(i, j + 1)) ++j;
        if (arcs && j < i + 3) {
            size_t k = i + 3, best = 0;
            QPointF c;
            double R = 0, bestR = 0;
            QPointF bc;
            while (k < n && circle(i, k, c, R)) { best = k; bestR = R; bc = c; ++k; }
            if (best) {
                const QPointF A = pts[i], B = pts[i + 1];
                const double cross = (A.x() - bc.x()) * (B.y() - bc.y()) - (A.y() - bc.y()) * (B.x() - bc.x());
                Piece pc;
                pc.arc = true;
                pc.cw = cross < 0;  // z sağa, X yukarı: saat yönü = G02 (arka taret)
                pc.R = bestR;
                pc.p = pts[best];
                out.push_back(pc);
                i = best;
                continue;
            }
        }
        Piece pc;
        pc.p = pts[j];
        out.push_back(pc);
        i = j;
    }
    return out;
}

void toolChange(Emitter &e, const PostSettings &s) {
    if (s.g28Home && s.g28OneLine) {
        e.add(QStringLiteral("G28 U0. W0."));
    } else if (s.g28Home) {
        e.add(QStringLiteral("G28 U0."));
        e.add(QStringLiteral("G28 W0."));
    } else {
        e.add(QStringLiteral("G00 X%1 Z%2").arg(num(s.toolChangeX), num(s.toolChangeZ)));
    }
    e.reset();
}

QString up(const QString &s) {
    QString t = s.toUpper();
    const QString a = QStringLiteral("ÇĞİIÖŞÜ"), b = QStringLiteral("CGIIOSU");
    for (int i = 0; i < a.size(); ++i) t.replace(a[i], b[i]);
    t.replace('(', '[').replace(')', ']');
    t.replace(QChar(0xD8), QLatin1Char('D'));
    return t;
}

// Kesme kateriyle çubuk çekme: işin son işlemi olan Kesme'de etkin. pullR: çekmeden önce girilecek yarıçap
struct BarPull {
    int op = -1;
    double pullR = 0, zLeft = 0;  // zLeft: katerin sol (ayna tarafı) köşesi, parça alnına göre
};
BarPull findBarPull(const Job &job, const PostSettings &s, QStringList *warnings) {
    BarPull bp;
    int last = -1, idx = -1;
    for (size_t i = 0; i < job.ops.size(); ++i) {
        const Operation &op = job.ops[i];
        if (!job.tool(op.p.station) || op.moves.empty()) continue;
        last = int(i);
        if (op.kind == OpKind::Part && op.p.barPull) idx = int(i);
    }
    if (idx < 0) return bp;
    auto fail = [&](const QString &w) {
        if (warnings) *warnings << QStringLiteral("Çubuk çekme yazılmadı: ") + w;
        return BarPull();
    };
    if (idx != last) return fail(QStringLiteral("Kesme programın son işlemi olmalı"));
    if (s.barOpenM.isEmpty() || s.barCloseM.isEmpty()) return fail(QStringLiteral("ayna aç / kapa kodları tezgah ayarlarında boş"));
    const Operation &op = job.ops[size_t(idx)];
    const Tool &t = *job.tool(op.p.station);
    double rPart = job.profile.outerAt(job.profile.zMin + 0.01);
    if (rPart <= 0) rPart = job.stock.diameter / 2;
    double rTop = -1e30, rEnd = 1e30;
    for (const Move &m : op.moves) { rTop = std::max(rTop, m.r); rEnd = std::min(rEnd, m.r); }
    bp.op = idx;
    bp.pullR = rPart - std::max(0.1, op.p.pullDepth);
    bp.zLeft = op.moves.back().z - (t.refLeft ? 0.0 : std::max(0.1, t.width));
    if (bp.pullR <= rEnd + 0.5 || bp.pullR >= rTop)
        return fail(QStringLiteral("giriş derinliği (%1 mm) parçayı koparır ya da parçaya değmez").arg(op.p.pullDepth));
    if (warnings) {
        if (op.p.pullZ > job.stock.faceAllow + 1e-6)
            *warnings << QStringLiteral("Çubuk çekme: çekilen alın Z%1, alın payından (%2) fazla. Takım çubuğa hızlı girebilir, alın payını büyütün")
                             .arg(num(op.p.pullZ), num(job.stock.faceAllow));
        if (op.p.pullZ < 0) *warnings << QStringLiteral("Çubuk çekme: çekme Z'si eksi, sonraki parça kısa çıkar");
        if (op.p.pullCounter && !s.partCountM.isEmpty())
            *warnings << QStringLiteral("Çubuk çekme: ekran sayacı #3901 ile sayılıyor, tezgah ayarındaki sayaç kodu (%1) çift saymasın diye yazılmadı").arg(s.partCountM);
        if (s.barFeed) *warnings << QStringLiteral("Çubuk çekme açık: tezgah ayarındaki çubuk sürücü (dayama, M99) yazılmadı");
    }
    return bp;
}

}  // namespace

BarPullInfo barPullInfo(const Job &job, const PostSettings &s) {
    BarPullInfo r;
    const BarPull b = findBarPull(job, s, nullptr);
    if (b.op < 0) return r;
    const Operation &op = job.ops[size_t(b.op)];
    for (size_t i = 1; i < op.moves.size(); ++i)
        if (op.moves[i].type != Move::Rapid && op.moves[i].r <= b.pullR + 1e-9) {
            r.op = b.op;
            r.move = int(i);
            r.r = b.pullR;
            r.dz = op.p.pullZ - b.zLeft;
            break;
        }
    return r;
}

QString postFanuc(const Job &job, const PostSettings &s, QStringList *warnings) {
    Emitter e;
    const QString M3 = s.spindleCCW ? QStringLiteral("M04") : QStringLiteral("M03");
    e.add(QStringLiteral("%"));
    e.add(QStringLiteral("O%1 (%2)").arg(s.programNumber, 4, 10, QChar('0')).arg(up(s.programName)));
    e.add(QStringLiteral("(SMEC SL2500BM - FANUC 0I-TF PLUS)"));
    if (!s.shopName.isEmpty()) e.add(QStringLiteral("(%1)").arg(up(s.shopName)));
    e.add(QStringLiteral("(FURCAM %1)").arg(QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
    e.add(QStringLiteral("(KUTUK D%1 L%2 ALIN PAYI %3)").arg(num(job.stock.diameter), num(job.stock.length), num(job.stock.faceAllow)));
    e.add(QStringLiteral("(SURE YAKLASIK %1 DK%2)").arg(cycleMinutes(job), 0, 'f', 1).arg(std::any_of(job.ops.begin(), job.ops.end(), [](const Operation &o) { return o.kind == OpKind::Part && o.p.barPull; }) ? QStringLiteral(" / PARCA") : QString()));
    if (job.material > 0) e.add(QStringLiteral("(MALZEME %1)").arg(up(latheMaterials().value(job.material))));
    const double dz = datumZ(job);
    if (job.setup.datumRef != 0 || job.setup.datumEnd != 0)
        e.add(QStringLiteral("(SIFIR NOKTASI Z0: %1 %2)").arg(job.setup.datumRef == 1 ? QStringLiteral("KUTUK") : QStringLiteral("PARCA"),
                                                               job.setup.datumEnd == 1 ? QStringLiteral("ARKA") : QStringLiteral("ON")));
    bool anyCtl = false, anyCam = false;
    for (const Operation &op : job.ops) {
        if ((op.kind == OpKind::FinishOD || op.kind == OpKind::FinishID) && op.p.compMode == 1) anyCtl = true;
        else anyCam = true;
    }
    if (anyCam) e.add(QStringLiteral("(UC TELAFISI CAM: OFSET R=0 T=0)"));
    if (anyCtl) e.add(QStringLiteral("(G41/G42 KONTROL TELAFISI: OFSET R=UC RADYUSU, T=3 DIS / T=2 IC)"));
    // takım listesi
    std::vector<int> listed;
    for (const Operation &op : job.ops) {
        if (std::find(listed.begin(), listed.end(), op.p.station) != listed.end()) continue;
        listed.push_back(op.p.station);
        if (const Tool *t = job.tool(op.p.station))
            e.add(QStringLiteral("(%1 %2 %3%4)").arg(t->tCode(), up(t->name), up(t->insert),
                                                    t->isTurning() ? QStringLiteral(" R") + num(t->noseR) : QString()));
    }
    e.add(QStringLiteral("G%1 G21 G40 G97 G99 G18").arg(std::clamp(s.workOffset, 54, 59)));
    toolChange(e, s);
    if (s.chipConveyor) e.add(QStringLiteral("M33"));
    const BarPull pull = findBarPull(job, s, warnings);
    if (pull.op >= 0) {
        const OpParams &pp = job.ops[size_t(pull.op)].p;
        const Tool &pt = *job.tool(pp.station);
        const int count = std::max(1, pp.pullCount);
        const bool left = pp.partCorner == 0 ? pt.refLeft : pp.partCorner == 1;
        const double per = pp.pullZ - pull.zLeft;  // parça başına giden çubuk
        const double bar = count * per + (pp.pullLast ? per : 0.0) + std::max(0.0, pull.zLeft - job.stock.chuckZ()) + job.stock.grip;
        e.add(QStringLiteral("(CUBUK CEKME: PARCA BASI %1 MM, CUBUK EN AZ %2 MM)").arg(num(per), QString::number(std::ceil(bar))));
        e.add(QStringLiteral("(ILK PARCADA CUBUK ALNI Z%1, KATER Z OLCUSU %2 KOSEDEN)").arg(num(pp.pullZ - dz), left ? QStringLiteral("SOL") : QStringLiteral("SAG")));
        e.add(QStringLiteral("#100=%1 (TOPLAM ADET)").arg(count));
        e.add(QStringLiteral("#101=1 (PARCA SAYACI)"));
        e.add(QStringLiteral("#102=%1 (CEKMEDE KATERIN GIDECEGI Z)").arg(num(pp.pullZ + (left ? 0.0 : std::max(0.1, pt.width)) - dz)));
        if (pp.pullCounter) {
            e.add(QStringLiteral("#3901=0 (EKRAN SAYACI SIFIRLA)"));
            e.add(QStringLiteral("#3902=#100 (EKRANDA ISTENEN ADET)"));
        }
        e.add(QString());
        e.add(QStringLiteral("WHILE[#101LE#100]DO1"));
    }
    int nBlock = 0;
    int seqNo = 100;  // G71 P/Q blok numaraları
    // Aynı takımla ardışık işlemler tek takım bloğunda: arada takım değişimi / G28 (limite dönüş) ve M01 yok
    auto nextOp = [&](size_t oi) -> int {
        for (size_t j = oi + 1; j < job.ops.size(); ++j)
            if (job.tool(job.ops[j].p.station) && !job.ops[j].moves.empty()) return int(j);
        return -1;
    };
    bool contTool = false;     // önceki işlem aynı takımla bitti, takım tezgahta
    bool coolantOn = false;
    int lastRpm = -1;
    for (size_t oi = 0; oi < job.ops.size(); ++oi) {
        const Tool *t = job.tool(job.ops[oi].p.station);
        // Kesmede ölçü köşesi takımdakinden farklı seçildiyse NC'deki Z'ler uç genişliği kadar kayar (yol / simülasyon aynı)
        Operation cornerOp;
        const OpParams &p0 = job.ops[oi].p;
        const bool otherCorner = t && job.ops[oi].kind == OpKind::Part && p0.partCorner != 0 && (p0.partCorner == 1) != t->refLeft;
        if (otherCorner) {
            cornerOp = job.ops[oi];
            const double w = std::max(0.1, t->width);
            for (Move &m : cornerOp.moves) m.z += t->refLeft ? w : -w;
        }
        const Operation &op = otherCorner ? cornerOp : job.ops[oi];
        if (!t || op.moves.empty()) {
            if (warnings) *warnings << QStringLiteral("%1: takım yolu yok, atlandı").arg(op.title());
            continue;
        }
        const OpParams &p = op.p;
        const int nj = nextOp(oi);
        const bool keepTool = nj >= 0 && job.ops[size_t(nj)].p.station == p.station && !isCAxis(op.kind) && !isCAxis(job.ops[size_t(nj)].kind) &&
                              op.kind != OpKind::Polygon && job.ops[size_t(nj)].kind != OpKind::Polygon;
        e.add(QString());
        if (contTool) {
            e.add(QStringLiteral("(%1 - AYNI TAKIM %2)").arg(up(op.title()), t->tCode()));
        } else {
            e.add(QStringLiteral("N%1 (%2)").arg(++nBlock).arg(up(op.title())));
        }
        if (p.zRange && opHasZRange(op.kind)) e.add(QStringLiteral("(YALNIZ Z%1 / Z%2 ARASI)").arg(num(p.zrFrom - dz), num(p.zrTo - dz)));
        if (!p.comment.isEmpty()) e.add(QStringLiteral("(%1)").arg(up(p.comment)));
        if (!contTool) {
            e.add(QStringLiteral("(%1 %2)").arg(t->tCode(), up(t->name)));
            e.reset();
        }
        const bool catcher = op.kind == OpKind::Part && !s.catcherInM.isEmpty();
        const bool pulling = pull.op == int(oi);
        if (catcher && !pulling) e.add(QStringLiteral("%1 (PARCA TUTUCU ILERI)").arg(up(s.catcherInM)));  // kesme bitmeden önce hazır
        const QString F = num(p.feed, 3);
        const Move &first = op.moves.front();
        const bool cAxis = isCAxis(op.kind);
        if (isCMill(op.kind)) {
            // ---- C ekseni freze: fren çözük (M67), G12.1 kutupsal / G07.1 silindirik enterpolasyon, G98 mm/dk ----
            const bool faceM = op.kind == OpKind::CMillFace;
            e.add(t->tCode());
            e.add(QStringLiteral("M05"));
            if (!s.cAxisOn.isEmpty()) e.add(s.cAxisOn);
            e.add(QStringLiteral("G28 H0."));
            e.add(QStringLiteral("M67 (C FREN COZ)"));
            e.add(QStringLiteral("G98"));
            e.add(QStringLiteral("G97 S%1 M%2").arg(std::max(1, p.liveRpm)).arg(s.liveDir));
            const QString LF = num(p.liveFeed, 1);
            const QString RF = num(s.polarRapidFeed, 0);
            auto feedOf = [&](const Move &m) { return m.type == Move::Rapid ? RF : num(p.liveFeed * m.feedPct / 100.0, 1); };
            (void)LF;
            if (faceM) {
                // başlangıç: güvenli Z, C0, X kutupsal düzlemde ilk noktanın dışında
                const Move &m0 = op.moves.front();
                double rMax = 0;
                for (const Move &m : op.moves) rMax = std::max(rMax, m.r);
                e.lines << QStringLiteral("G00 Z%1").arg(num(m0.z));
                e.lines << QStringLiteral("X%1 C0.%2").arg(num(2 * (rMax + 2)), p.coolant ? QStringLiteral(" M08") : QString());
                e.lines << QStringLiteral("G12.1 (KUTUPSAL ENTERPOLASYON)");
                QString lastF;
                double lu = 1e30, lv = 1e30, lz = m0.z;
                for (size_t i = 0; i < op.moves.size(); ++i) {
                    const Move &m = op.moves[i];
                    const double c = m.c * kPi / 180;
                    const double u = m.r * std::cos(c), v = m.r * std::sin(c);
                    QString w = QStringLiteral("G01");
                    bool any = false;
                    if (std::abs(u - lu) > 5e-4) { w += QStringLiteral(" X") + num(2 * u); any = true; }
                    if (std::abs(v - lv) > 5e-4) { w += QStringLiteral(" C") + num(v); any = true; }
                    if (std::abs(m.z - lz) > 5e-4) { w += QStringLiteral(" Z") + num(m.z); any = true; }
                    if (!any) continue;
                    const QString f = feedOf(m);
                    if (f != lastF) { w += QStringLiteral(" F") + f; lastF = f; }
                    e.lines << w;
                    lu = u; lv = v; lz = m.z;
                }
                e.lines << QStringLiteral("G13.1");
                e.lines << QStringLiteral("G00 Z%1").arg(num(lz + 5));
            } else {
                // yan: her döngü kendi G07.1 bloğunda (silindir yarıçapı = paso yarıçapı)
                const Move &m0 = op.moves.front();
                e.lines << QStringLiteral("G00 X%1 Z%2%3").arg(num(2 * m0.r), num(m0.z), p.coolant ? QStringLiteral(" M08") : QString());
                e.lines << QStringLiteral("C%1").arg(num(m0.c));
                size_t i = 1;
                double lx = m0.r, lz = m0.z, lc = m0.c;
                while (i < op.moves.size()) {
                    const Move &m = op.moves[i];
                    if (m.type == Move::Rapid) {
                        // güvenli yarıçapta konumlanma (G07.1 dışında)
                        QString w = QStringLiteral("G00");
                        if (std::abs(m.r - lx) > 5e-4) w += QStringLiteral(" X") + num(2 * m.r);
                        if (std::abs(m.z - lz) > 5e-4) w += QStringLiteral(" Z") + num(m.z);
                        if (std::abs(m.c - lc) > 5e-4) w += QStringLiteral(" C") + num(m.c);
                        if (w != QStringLiteral("G00")) e.lines << w;
                        lx = m.r; lz = m.z; lc = m.c;
                        ++i;
                        continue;
                    }
                    if (m.y > 0.5) {
                        // C bölüntülü düz taban pasosu: fren takılı, G07.1 yok
                        e.lines << QStringLiteral("M68 (C FREN)");
                        QString lastF;
                        while (i < op.moves.size() && op.moves[i].type != Move::Rapid) {
                            const Move &q = op.moves[i];
                            QString w = QStringLiteral("G01");
                            if (std::abs(q.r - lx) > 5e-4) w += QStringLiteral(" X") + num(2 * q.r);
                            if (std::abs(q.z - lz) > 5e-4) w += QStringLiteral(" Z") + num(q.z);
                            if (w != QStringLiteral("G01")) {
                                const QString f = feedOf(q);
                                if (f != lastF) { w += QStringLiteral(" F") + f; lastF = f; }
                                e.lines << w;
                            }
                            lx = q.r; lz = q.z;
                            ++i;
                        }
                        if (i < op.moves.size()) {
                            e.lines << QStringLiteral("G00 X%1").arg(num(2 * op.moves[i].r));
                            lx = op.moves[i].r;
                            ++i;
                        }
                        e.lines << QStringLiteral("M67 (C FREN COZ)");
                        continue;
                    }
                    // dalış + döngü: G07.1 C(yarıçap)
                    const double L = m.r;
                    e.lines << QStringLiteral("G07.1 C%1 (SILINDIRIK ENTERPOLASYON R%1)").arg(num(L));
                    QString lastF;
                    while (i < op.moves.size() && op.moves[i].type != Move::Rapid) {
                        const Move &q = op.moves[i];
                        QString w = QStringLiteral("G01");
                        if (std::abs(q.r - lx) > 5e-4) w += QStringLiteral(" X") + num(2 * q.r);
                        if (std::abs(q.z - lz) > 5e-4) w += QStringLiteral(" Z") + num(q.z);
                        if (std::abs(q.c - lc) > 5e-4) w += QStringLiteral(" C") + num(q.c);
                        if (w != QStringLiteral("G01")) {
                            const QString f = feedOf(q);
                            if (f != lastF) { w += QStringLiteral(" F") + f; lastF = f; }
                            e.lines << w;
                        }
                        lx = q.r; lz = q.z; lc = q.c;
                        ++i;
                    }
                    // döngüden çık: X geri (G07.1 içinde G00 yok)
                    if (i < op.moves.size()) {
                        e.lines << QStringLiteral("G01 X%1 F%2").arg(num(2 * op.moves[i].r), RF);
                        lx = op.moves[i].r;
                        ++i;
                    }
                    e.lines << QStringLiteral("G07.1 C0");
                }
            }
            e.reset();
            e.add(QStringLiteral("M15"));
            if (p.coolant) e.add(QStringLiteral("M09"));
            e.add(QStringLiteral("M68 (C FREN)"));
            if (!s.cAxisOff.isEmpty()) e.add(s.cAxisOff);
            e.add(QStringLiteral("G99"));
            toolChange(e, s);
            if (s.optionalStop) e.add(QStringLiteral("M01"));
            coolantOn = false;
            lastRpm = -1;
            continue;
        }
        if (cAxis) {
            // ---- C ekseni: tahrikli takım ----
            e.add(t->tCode());
            e.add(QStringLiteral("M05"));
            if (!s.cAxisOn.isEmpty()) e.add(s.cAxisOn);
            e.add(QStringLiteral("G28 H0."));
            e.add(QStringLiteral("G98"));
            const bool keySlot = op.kind == OpKind::KeySlot;  // iş mili ve tahrikli takım durur, yalnız vuruş
            if (keySlot) e.add(QStringLiteral("(KAMA KANALI: DELIK %1 GENISLIK %2 DERINLIK %3)").arg(num(p.keyBore), num(p.keyWidth), num(p.keyDepth)));
            else e.add(QStringLiteral("G97 S%1 M%2").arg(std::max(1, p.liveRpm)).arg(s.liveDir));
            const QString LF = num(p.liveFeed, 1);
            double lastC = 1e30;
            for (size_t i = 0; i < op.moves.size(); ++i) {
                const Move &m = op.moves[i];
                if (std::abs(m.c - lastC) > 1e-6) {
                    if (lastC < 1e29) e.add(QStringLiteral("M67"));
                    e.add(QStringLiteral("G00 C%1").arg(num(m.c)));
                    e.add(QStringLiteral("M68"));
                    if (lastC > 1e29 && p.coolant) e.add(QStringLiteral("M08"));
                    lastC = m.c;
                }
                if (isTap(op.kind) && m.type != Move::Rapid) {
                    // iniş ve ters dönüşle çıkış tek çevrim: alından G84, yandan G88. İlerleme mm/dk = adım x devir
                    if (!s.liveTapM.isEmpty()) e.add(QStringLiteral("%1 S%2").arg(s.liveTapM).arg(std::max(1, p.liveRpm)));
                    const QString tf = num(p.pitch * std::max(1, p.liveRpm), 3);
                    e.add(op.kind == OpKind::CTapAxial ? QStringLiteral("G84 Z%1 F%2").arg(num(m.z), tf) : QStringLiteral("G88 X%1 F%2").arg(num(2 * m.r), tf));
                    e.add(QStringLiteral("G80"));
                    e.lastG.clear();
                    e.lastF.clear();
                    if (i + 1 < op.moves.size() && op.moves[i + 1].type != Move::Rapid) ++i;
                    continue;
                }
                e.move(m.type == Move::Rapid ? QStringLiteral("G00") : QStringLiteral("G01"), m.z, m.r, m.type == Move::Rapid ? QString() : LF);
            }
            e.add(QStringLiteral("M67"));
            if (!keySlot) e.add(QStringLiteral("M15"));
            if (p.coolant) e.add(QStringLiteral("M09"));
            if (!s.cAxisOff.isEmpty()) e.add(s.cAxisOff);
            e.add(QStringLiteral("G99"));
            toolChange(e, s);
            if (s.optionalStop) e.add(QStringLiteral("M01"));
            continue;
        }
        if (!contTool) e.add(t->tCode());
        const bool threadOp = op.kind == OpKind::ThreadOD || op.kind == OpKind::ThreadID || op.kind == OpKind::ThreadProfile;
        const bool drillOp = op.kind == OpKind::Drill || op.kind == OpKind::CenterDrill;
        {
            // tüm işlemler G97 sabit devir (G50 / G96 yazılmaz). Eski projelerdeki "sabit kesme hızı" G97'ye çevrilir
            // devir tek yerden: işlemdeki Devir (G97). Sınır: tezgah ayarındaki iş mili en yüksek devri
            const int rpm = (threadOp || drillOp) && !p.rpmDirect ? (threadOp ? threadRpm(p, s.maxRpm) : drillRpm(p, t, s.maxRpm))
                            : p.css ? rpmFromVc(p.vc, rpmRefDia(op, job), s.maxRpm) : std::min(p.rpm, s.maxRpm);
            if (op.kind == OpKind::Tap && !s.tapM.isEmpty()) {  // rijit kılavuz: iş mili durur, dönüşü M29 + G84 verir
                e.add(QStringLiteral("M05"));
            } else if (!contTool || std::max(1, rpm) != lastRpm) e.add(QStringLiteral("G97 S%1 %2").arg(std::max(1, rpm)).arg(M3));
            lastRpm = std::max(1, rpm);
        }
        // Devir dalgalandırma: sabit devirli tornalama, kanal, kesme ve delikte. Diş, poligon ve çubuk çekmede olmaz
        const bool wave = p.speedWave && !s.waveOnM.isEmpty() && opHasSpeedWave(op.kind) && !pulling;
        if (p.speedWave && pulling && warnings) *warnings << QStringLiteral("%1: çubuk çekmeli kesmede devir dalgalandırma yazılmadı").arg(op.title());
        if (wave) e.add(QStringLiteral("%1 (DEVIR DALGALANMA ACIK)").arg(up(s.waveOnM)));
        // yaklaşma: dış işlemde parça boyu içindeyse önce kütük çapının dışında Z'ye, sonra X'e
        // aynı takımla devam: takım önceki işlemin güvenli noktasında (dış: kütük çapı dışı, iç: delik ortası alın önü)
        const QString m08 = p.coolant && !coolantOn ? QStringLiteral(" M08") : QString();
        const bool insideLen = (first.z < job.stock.faceAllow + 0.5 || contTool) && first.r > 0 && !t->isInternal();
        if (insideLen) {
            const double xs = std::max(job.stock.diameter + 2 * p.clearance, 2 * first.r);
            e.lines << QStringLiteral("G00 X%1 Z%2%3").arg(num(xs), num(first.z), m08);
            if (std::abs(xs - 2 * first.r) > 1e-3) e.lines << QStringLiteral("X%1").arg(num(2 * first.r));
        } else if (contTool && t->isInternal()) {
            e.lines << QStringLiteral("G00 X%1%2").arg(num(2 * first.r), m08);
            e.lines << QStringLiteral("Z%1").arg(num(first.z));
        } else
            e.lines << QStringLiteral("G00 X%1 Z%2%3").arg(num(2 * first.r), num(first.z), m08);
        coolantOn = p.coolant;
        e.lastG = QStringLiteral("G00");
        e.lastX = 2 * first.r;
        e.lastZ = first.z;
        if (op.kind == OpKind::ThreadProfile) {
            // G32 pasoları (konik / çok ağızlı)
            const QString lead = num(p.pitch * std::clamp(p.threadStarts, 1, 8), 4);
            for (size_t i = 1; i < op.moves.size(); ++i) {
                const Move &m = op.moves[i];
                if (m.type == Move::Thread) {
                    e.lines << QStringLiteral("G32 X%1 Z%2 F%3").arg(num(2 * m.r), num(m.z), lead);
                    e.lastG = QStringLiteral("G32");
                    e.lastX = 2 * m.r;
                    e.lastZ = m.z;
                    e.lastF.clear();
                } else
                    e.move(QStringLiteral("G00"), m.z, m.r);
            }
        } else if (threadOp) {
            // G76 iki bloklu
            const bool outside = op.kind == OpKind::ThreadOD;
            const double P = p.pitch;
            const int mm = std::clamp(1 + p.springPasses, 1, 99);
            const int rr = std::clamp(int(std::lround(p.chamferOut * 10)), 0, 99);
            const double zs = p.threadStartZ();
            // konik diş: X dişin sonundaki dip çapı, R başlangıç ile son arasındaki yarıçap farkı (dışta aynaya doğru büyür: eksi)
            const double gS = threadGrow(p, outside, zs), gE = threadGrow(p, outside, p.threadEndZ());
            const double xStart = outside ? 2 * (op.threadMajorR + 1 + std::max(gS, gE)) : 2 * (op.threadMajorR - op.threadHeight - 1 + std::min(gS, gE));
            if (std::abs(xStart - 2 * first.r) > 1e-3 || std::abs(zs - first.z) > 1e-3) e.lines << QStringLiteral("G00 X%1 Z%2").arg(num(xStart), num(zs));
            e.add(QStringLiteral("G76 P%1%2%3 Q%4 R%5").arg(mm, 2, 10, QChar('0')).arg(rr, 2, 10, QChar('0')).arg(p.infeedAngle, 2, 10, QChar('0'))
                      .arg(int(std::lround(p.minCut * 1000))).arg(num(p.finishAllow)));
            e.add(QStringLiteral("G76 X%1 Z%2%3 P%4 Q%5 F%6").arg(num(2 * (op.threadRootR + gE)), num(p.threadEndZ()), std::abs(gS - gE) > 5e-4 ? QStringLiteral(" R") + num(gS - gE) : QString())
                      .arg(int(std::lround(op.threadHeight * 1000))).arg(int(std::lround(p.firstCut * 1000))).arg(num(P, 4)));
            e.lines << QStringLiteral("G00 X%1").arg(num(xStart));
            e.lines << QStringLiteral("Z%1").arg(num(zs + 5));
            e.lastG = QStringLiteral("G00");
            e.lastX = xStart;
            e.lastZ = zs + 5;
        } else if (op.kind == OpKind::Knurl) {
            // Tırtıl: dal, dipte dişler otursun diye dön, boyuna yürü, yine dön
            const QString wait = p.dwell > 0 ? QStringLiteral("G04 U%1").arg(num(p.dwell, 2)) : QString();
            for (size_t i = 1; i < op.moves.size(); ++i) {
                const Move &m = op.moves[i];
                e.move(m.type == Move::Rapid ? QStringLiteral("G00") : QStringLiteral("G01"), m.z, m.r, m.type == Move::Rapid ? QString() : num(p.feed * m.feedPct / 100.0, 3));
                if (m.type == Move::Feed && !wait.isEmpty()) e.add(wait);
            }
        } else if (op.kind == OpKind::Polygon) {
            // Poligon: takım ekseni milin 2 katı döner (P1 Q2), G50.2 ile ayrılır
            if (!s.polyOnM.isEmpty()) e.add(QStringLiteral("%1 (POLIGON ACIK)").arg(up(s.polyOnM)));
            e.add(QStringLiteral("G51.2 P1 Q%1 (%2 KOSE, ANAHTAR AGZI %3)").arg(p.polyReverse ? -2 : 2).arg(p.polySides).arg(num(p.polyAF)));
            e.add(QStringLiteral("G04 U1."));
            for (size_t i = 1; i < op.moves.size(); ++i) {
                const Move &m = op.moves[i];
                e.move(m.type == Move::Rapid ? QStringLiteral("G00") : QStringLiteral("G01"), m.z, m.r, m.type == Move::Rapid ? QString() : num(p.feed * m.feedPct / 100.0, 3));
            }
            e.add(QStringLiteral("G50.2"));
            if (!s.polyOffM.isEmpty()) e.add(QStringLiteral("%1 (POLIGON KAPALI)").arg(up(s.polyOffM)));
        } else if (op.kind == OpKind::Tap) {
            // Kılavuz: G84 (G99'da F = adım). Çevrim başladığı Z'de biter, iş mili durur
            const double zInit = op.moves.size() > 1 ? op.moves[1].z : job.stock.faceAllow + p.clearance;
            double zEnd = zInit;
            for (const Move &m : op.moves) zEnd = std::min(zEnd, m.z);
            e.add(QStringLiteral("Z%1").arg(num(zInit)));
            if (!s.tapM.isEmpty()) e.add(QStringLiteral("%1 S%2").arg(s.tapM).arg(lastRpm));
            e.add(QStringLiteral("G84 X0. Z%1 F%2").arg(num(zEnd), num(p.pitch, 4)));
            e.add(QStringLiteral("G80"));
            e.add(QStringLiteral("G00 Z%1").arg(num(op.moves.back().z)));
            e.lastG = QStringLiteral("G00");
            e.lastX = 0;
            e.lastZ = op.moves.back().z;
            e.lastF.clear();
            lastRpm = -1;
        } else if (op.kind == OpKind::Drill && ((p.drillCycle == 0 && p.peck > 0) || (p.drillCycle >= 1 && p.drillCycle <= 3))) {
            // Delme çevrimleri: G74 (gagalama, talaş kırma), G83 (gagalama / tek dalış), G81 (tek dalış)
            double zEnd = 1e30;
            for (const Move &m : op.moves) zEnd = std::min(zEnd, m.z);
            const double zInit = op.moves.size() > 1 ? op.moves[1].z : job.stock.faceAllow + p.clearance;  // başlangıç noktası
            e.add(QStringLiteral("Z%1").arg(num(zInit)));
            if (p.drillCycle == 0) {
                e.add(QStringLiteral("G74 R0.5"));
                e.add(QStringLiteral("G74 Z%1 Q%2 F%3").arg(num(zEnd)).arg(int(std::lround(p.peck * 1000))).arg(F));
            } else {
                // R: başlangıç noktasından R noktasına (alının 1 mm önü) artımsal mesafe
                const double rInc = std::min(1.0, p.clearance) - p.clearance;
                QString w = (p.drillCycle == 3 ? QStringLiteral("G81") : QStringLiteral("G83")) + QStringLiteral(" X0. Z") + num(zEnd);
                if (std::abs(rInc) > 1e-4) w += QStringLiteral(" R") + num(rInc);
                if (p.drillCycle == 1 && p.peck > 0) w += QStringLiteral(" Q%1").arg(int(std::lround(p.peck * 1000)));
                if (p.drillCycle != 3 && p.dwell > 0) w += QStringLiteral(" P%1").arg(int(std::lround(p.dwell * 1000)));
                w += QStringLiteral(" F") + F;
                e.add(w);
                e.add(QStringLiteral("G80"));
            }
            e.add(QStringLiteral("G00 Z%1").arg(num(op.moves.back().z)));
            e.lastG = QStringLiteral("G00");
            e.lastX = 0;
            e.lastZ = op.moves.back().z;
            e.lastF.clear();
        } else if ((op.kind == OpKind::RoughOD || op.kind == OpKind::RoughID || op.kind == OpKind::RoughProfile) && p.useCycle &&
                   op.cycleContour.size() >= 2) {
            const bool outside = op.kind == OpKind::RoughOD || (op.kind == OpKind::RoughProfile && !t->isInternal());
            const bool g73 = op.kind == OpKind::RoughProfile;
            const bool g72 = !g73 && op.facingCycle;
            const double sgn = outside ? 1.0 : -1.0;
            const double U = p.useConstOffset ? 2 * p.constOffset : p.allowX;
            const double W = p.useConstOffset ? p.constOffset : p.allowZ;
            double sx = outside ? job.stock.diameter + 2 * p.clearance : std::max(0.0, 2 * (op.moves.front().r));
            double sz = job.stock.faceAllow + p.clearance;
            if (p.zRange && p.zrFrom < 0) sz = std::min(sz, p.zrFrom + p.clearance);  // Z aralığı: çevrim aralığın önünden başlar
            if (g73) {
                double rx = outside ? -1e30 : 1e30, zx = -1e30;
                for (const QPointF &q : op.cycleContour) { rx = outside ? std::max(rx, q.y()) : std::min(rx, q.y()); zx = std::max(zx, q.x()); }
                sx = std::max(0.0, 2 * (rx + sgn * (op.cycleShiftX + U / 2 + p.clearance)));
                sz = std::max(sz, zx + op.cycleShiftZ + W + p.clearance);
            }
            const int ns = seqNo, nf = seqNo + 1;
            seqNo += 2;
            const QString code = g73 ? QStringLiteral("G73") : g72 ? QStringLiteral("G72") : QStringLiteral("G71");
            e.add(QStringLiteral("G00 X%1 Z%2").arg(num(sx), num(sz)));
            if (g73)
                e.add(QStringLiteral("G73 U%1 W%2 R%3").arg(num(sgn * op.cycleShiftX), num(op.cycleShiftZ)).arg(std::max(1, op.cyclePasses)));
            else if (g72)
                e.add(QStringLiteral("G72 W%1 R%2").arg(num(p.doc), num(std::max(0.1, p.retract))));
            else
                e.add(QStringLiteral("G71 U%1 R%2").arg(num(p.doc), num(std::max(0.1, p.retract))));
            const QString FF = num(p.feed * std::clamp(p.feedPct, 1.0, 1000.0) / 100.0, 3);
            e.add(QStringLiteral("%1 P%2 Q%3 U%4 W%5 F%6").arg(code).arg(ns).arg(nf).arg(num(sgn * U)).arg(num(W)).arg(FF));
            std::vector<QPointF> pts = op.cycleContour;
            if (g72) std::reverse(pts.begin(), pts.end());  // G72: arkadan alına
            const std::vector<Piece> pcs = fitChain(pts, s.tolerance, s.arcs);
            bool mono = true;
            for (size_t i = 1; i < pts.size(); ++i) {
                const double d = pts[i].y() - pts[i - 1].y();
                if (outside ? d < -1e-4 : d > 1e-4) mono = false;
            }
            if (g72) e.add(QStringLiteral("N%1 G00 Z%2").arg(ns).arg(num(pts.front().x())));
            else if (mono && !g73) e.add(QStringLiteral("N%1 G00 X%2").arg(ns).arg(num(2 * pts.front().y())));
            else e.add(QStringLiteral("N%1 G00 X%2 Z%3").arg(ns).arg(num(2 * pts.front().y()), num(pts.front().x())));
            e.reset();
            if (g72) e.lastZ = pts.front().x();
            else e.lastX = 2 * pts.front().y();
            if (!g72 && !(mono && !g73)) e.lastZ = pts.front().x();
            e.move(QStringLiteral("G01"), pts.front().x(), pts.front().y(), F);
            for (const Piece &pc : pcs) {
                if (pc.arc) e.arc(pc.cw, pc.p.x(), pc.p.y(), pc.R, F);
                else e.move(QStringLiteral("G01"), pc.p.x(), pc.p.y(), F);
            }
            e.lines.last() = QStringLiteral("N%1 ").arg(nf) + e.lines.last();
            e.add(QStringLiteral("G00 X%1").arg(num(sx)));
            e.add(QStringLiteral("Z%1").arg(num(sz)));
            e.lastG = QStringLiteral("G00");
            e.lastX = sx;
            e.lastZ = sz;
        } else if ((op.kind == OpKind::FinishOD || op.kind == OpKind::FinishID) && p.compMode != 0 && op.compContour.size() >= 2) {
            // Radyus telafisi kontrolde (G41 / G42) veya kapalı: parça profili yazılır
            const bool outside = op.kind == OpKind::FinishOD;
            const double sgn = outside ? 1.0 : -1.0;
            const QPointF c0 = op.compContour.front();
            const QString on = p.compMode == 1 ? (outside ? QStringLiteral("G42 ") : QStringLiteral("G41 ")) : QString();
            const double zA = std::min(job.stock.faceAllow + p.clearance, c0.x() + p.clearance);
            e.move(QStringLiteral("G00"), std::max(zA, c0.x()), c0.y() + sgn * p.clearance);
            e.lines << QStringLiteral("%1G01 X%2 Z%3 F%4").arg(on, num(2 * c0.y()), num(c0.x()), F);
            e.lastG = QStringLiteral("G01");
            e.lastX = 2 * c0.y();
            e.lastZ = c0.x();
            e.lastF = F;
            const std::vector<Piece> pcs = fitChain(op.compContour, s.tolerance, s.arcs);
            for (const Piece &pc : pcs) {
                if (pc.arc) e.arc(pc.cw, pc.p.x(), pc.p.y(), pc.R, F);
                else e.move(QStringLiteral("G01"), pc.p.x(), pc.p.y(), F);
            }
            const QPointF ce = op.compContour.back();
            const double tz = p.retract / std::tan(std::clamp(p.retractAngle, 5.0, 90.0) * kPi / 180.0);
            e.lines << QStringLiteral("%1G01 X%2 Z%3").arg(p.compMode == 1 ? QStringLiteral("G40 ") : QString(),
                                                          num(2 * (ce.y() + sgn * p.retract)), num(ce.x() + tz));
            e.lastX = 2 * (ce.y() + sgn * p.retract);
            e.lastZ = ce.x() + tz;
            const double safe = outside ? std::max(job.stock.diameter / 2, ce.y()) + p.clearance : std::max(0.0, std::min(ce.y(), op.moves.back().r));
            e.move(QStringLiteral("G00"), e.lastZ, safe);
        } else if (pulling) {
            // Kesme + çubuk çekme. Çekmeden sonra Z yazılmaz: kater çekilen (son parçada ilk) Z'de yalnız X'te keser
            bool done = false;
            QString label;
            auto dwell = [&](double sec) { if (sec > 1e-6) e.add(QStringLiteral("G04 X%1").arg(num(sec, 2))); };
            auto line = [&](const Move &m, double r) {
                if (!done) {
                    e.move(m.type == Move::Rapid ? QStringLiteral("G00") : QStringLiteral("G01"), m.z, r, num(p.feed * m.feedPct / 100.0, 3));
                    return;
                }
                const int before = e.lines.size();
                e.move(m.type == Move::Rapid ? QStringLiteral("G00") : QStringLiteral("G01"), e.lastZ, r, num(p.feed * m.feedPct / 100.0, 3));
                if (e.lines.size() > before && !label.isEmpty()) { e.lines.last().prepend(label); label.clear(); }
            };
            for (size_t i = 1; i < op.moves.size(); ++i) {
                const Move &m = op.moves[i];
                if (!done && m.type != Move::Rapid && m.r <= pull.pullR + 1e-9) {
                    line(m, pull.pullR);
                    done = true;
                    if (!p.pullLast) {
                        e.add(QStringLiteral("IF[#101GE#100]GOTO90 (SON PARCADA CEKME YOK)"));
                        label = QStringLiteral("N90 ");
                    }
                    e.add(QStringLiteral("M05 (AYNA DURDUR)"));
                    dwell(p.pullDwellStop);
                    e.add(QStringLiteral("%1 (AYNA AC)").arg(up(s.barOpenM)));
                    dwell(p.pullDwellOpen);
                    e.add(QStringLiteral("G00 Z#102 (CUBUGU CEK)"));
                    e.add(QStringLiteral("%1 (AYNA KAPAT)").arg(up(s.barCloseM)));
                    dwell(p.pullDwellClose);
                    e.add(QStringLiteral("G97 S%1 %2 (DEVIR VER)").arg(std::max(1, lastRpm)).arg(M3));
                    dwell(p.pullDwellStart);
                    if (catcher) {
                        e.add(label + QStringLiteral("%1 (PARCA TUTUCU ILERI)").arg(up(s.catcherInM)));
                        label.clear();
                    }
                    e.lastG.clear();
                    e.lastF.clear();
                }
                line(m, m.r);
            }
        } else {
            // açık yol
            std::vector<QPointF> chain;
            auto flushChain = [&]() {
                if (chain.size() < 2) { chain.clear(); return; }
                const std::vector<Piece> pcs = fitChain(chain, s.tolerance, s.arcs);
                for (const Piece &pc : pcs) {
                    if (pc.arc) e.arc(pc.cw, pc.p.x(), pc.p.y(), pc.R, F);
                    else e.move(QStringLiteral("G01"), pc.p.x(), pc.p.y(), F);
                }
                chain.clear();
            };
            size_t ci = 0;
            for (size_t i = 1; i < op.moves.size(); ++i) {
                while (ci < op.cycles.size() && op.cycles[ci].to <= int(i)) ++ci;
                if (ci < op.cycles.size() && op.cycles[ci].from <= int(i)) {
                    flushChain();
                    const Operation::NcCycle &cy = op.cycles[ci];
                    e.move(QStringLiteral("G00"), cy.zA, cy.rA);
                    const QString FF = num(p.feed * std::clamp(p.feedPct, 1.0, 1000.0) / 100.0, 3);
                    auto um = [](double v) { return QString::number(std::max<long>(1, std::lround(std::abs(v) * 1000))); };
                    if (cy.type == 0) {        // G75 kanal
                        const double depth = std::abs(cy.rA - cy.rB);
                        e.add(QStringLiteral("G75 R0.5"));
                        e.add(QStringLiteral("G75 X%1 Z%2 P%3 Q%4 F%5").arg(num(2 * cy.rB), num(cy.zB), um(cy.peck > 0 ? cy.peck : depth), um(cy.step), FF));
                    } else if (cy.type == 1) { // G74 alın kanalı
                        const double depth = std::abs(cy.zA - cy.zB);
                        e.add(QStringLiteral("G74 R0.5"));
                        e.add(QStringLiteral("G74 X%1 Z%2 P%3 Q%4 F%5").arg(num(2 * cy.rB), num(cy.zB), um(cy.step), um(cy.peck > 0 ? cy.peck : depth), FF));
                    } else if (cy.type == 2) { // G90
                        for (size_t k = 0; k < cy.pts.size(); ++k) {
                            const QPointF q = cy.pts[k];
                            if (k == 0) e.add(QStringLiteral("G90 X%1 Z%2 F%3").arg(num(2 * q.y()), num(q.x()), FF));
                            else if (std::abs(q.x() - cy.pts[k - 1].x()) > 1e-4) e.add(QStringLiteral("X%1 Z%2").arg(num(2 * q.y()), num(q.x())));
                            else e.add(QStringLiteral("X%1").arg(num(2 * q.y())));
                        }
                    } else {                   // G94
                        for (size_t k = 0; k < cy.pts.size(); ++k) {
                            const QPointF q = cy.pts[k];
                            if (k == 0) e.add(QStringLiteral("G94 X%1 Z%2 F%3").arg(num(2 * q.y()), num(q.x()), FF));
                            else if (std::abs(q.y() - cy.pts[k - 1].y()) > 1e-4) e.add(QStringLiteral("X%1 Z%2").arg(num(2 * q.y()), num(q.x())));
                            else e.add(QStringLiteral("Z%1").arg(num(q.x())));
                        }
                    }
                    // çevrim başlangıç noktasında biter; modal G kodu yeniden yazılsın
                    e.lastG = QStringLiteral("G80");
                    e.lastF.clear();
                    e.lastX = 2 * cy.rA;
                    e.lastZ = cy.zA;
                    i = size_t(std::max(cy.to, cy.from + 1)) - 1;
                    ++ci;
                    continue;
                }
                const Move &m = op.moves[i];
                if (m.type == Move::Rapid) {
                    flushChain();
                    e.move(QStringLiteral("G00"), m.z, m.r);
                    continue;
                }
                if (std::abs(m.feedPct - 100) > 0.5) {
                    flushChain();
                    e.move(QStringLiteral("G01"), m.z, m.r, num(p.feed * m.feedPct / 100.0, 3));
                    continue;
                }
                if (chain.empty()) chain.emplace_back(op.moves[i - 1].z, op.moves[i - 1].r);
                chain.emplace_back(m.z, m.r);
                if (op.kind == OpKind::CenterDrill && i + 1 < op.moves.size() && op.moves[i + 1].type == Move::Rapid && p.dwell > 0) {
                    flushChain();
                    e.add(QStringLiteral("G04 U%1").arg(num(p.dwell, 2)));
                }
            }
            flushChain();
        }
        if (wave && !s.waveOffM.isEmpty()) e.add(QStringLiteral("%1 (DEVIR DALGALANMA KAPALI)").arg(up(s.waveOffM)));
        if (catcher && !s.catcherOutM.isEmpty()) e.add(QStringLiteral("%1 (PARCA TUTUCU GERI)").arg(up(s.catcherOutM)));
        if (t->isInternal()) {
            // bara delik içindeyse önce X'te delik ortasına (yolun çıkış çapına), sonra Z ile dışarı; G28 U0. ondan sonra
            const double zOut = std::max(0.0, job.stock.faceAllow) + std::max(0.5, p.clearance);
            if (e.lastZ < zOut - 1e-3) {
                double rr = op.moves.back().r;
                for (const Move &m : op.moves)
                    if (m.z < zOut - 1e-3) rr = std::min(rr, m.r);
                rr = std::min(rr, e.lastX / 2);
                e.move(QStringLiteral("G00"), e.lastZ, rr);
                e.move(QStringLiteral("G00"), zOut, rr);
            }
        }
        if (keepTool) {
            // sonraki işlem aynı takımla: limite (G28) gitmeden güvenli noktada kal
            const bool drillT = t->kind == ToolKind::Drill || t->kind == ToolKind::CenterDrill;
            if (!t->isInternal() && !drillT) {
                const double xs = job.stock.diameter + 2 * p.clearance;
                if (e.lastX > 1e29 || e.lastX < xs - 1e-3) {
                    e.lines << (e.lastG == QLatin1String("G00") ? QString() : QStringLiteral("G00 ")) + QStringLiteral("X") + num(xs);
                    e.lastG = QStringLiteral("G00");
                    e.lastX = xs;
                }
            }
            const bool nextCool = job.ops[size_t(nj)].p.coolant;
            if (coolantOn && !nextCool) { e.add(QStringLiteral("M09")); coolantOn = false; }
            contTool = true;
            continue;
        }
        if (p.coolant) e.add(QStringLiteral("M09"));
        coolantOn = false;
        contTool = false;
        lastRpm = -1;
        toolChange(e, s);
        if (s.optionalStop && nj >= 0) e.add(QStringLiteral("M01"));
    }
    e.add(QString());
    if (pull.op >= 0) {
        const OpParams &pp = job.ops[size_t(pull.op)].p;
        if (pp.pullCounter)
            e.add(pp.pullM30Counts ? QStringLiteral("IF[#101LT#100]THEN #3901=#101 (EKRAN SAYACI, SONUNCUYU M30 SAYAR)")
                                   : QStringLiteral("#3901=#101 (EKRAN SAYACI)"));
        else if (!s.partCountM.isEmpty()) e.add(QStringLiteral("%1 (PARCA SAYACI)").arg(up(s.partCountM)));
        e.add(QStringLiteral("#101=#101+1"));
        e.add(QStringLiteral("END1"));
        e.add(QString());
    }
    e.add(QStringLiteral("M05"));
    // Çubuk sürme: dayama takımı ön yüze gelir, ayna açılır, çubuk dayamaya sürülür, ayna kapanır
    const bool barFeed = s.barFeed && pull.op < 0;
    const Tool *stopT = barFeed ? job.tool(s.barStopStation) : nullptr;
    if (barFeed && !stopT && warnings) *warnings << QStringLiteral("Çubuk sürme: dayama takımı (istasyon %1) takım listesinde yok; sürme yazılmadı").arg(s.barStopStation);
    if (barFeed && (s.barOpenM.isEmpty() || s.barCloseM.isEmpty()) && warnings)
        *warnings << QStringLiteral("Çubuk sürme: ayna aç / kapa kodları post ayarlarında boş; sürme yazılmadı");
    if (stopT && !s.barOpenM.isEmpty() && !s.barCloseM.isEmpty()) {
        e.add(QString());
        e.add(QStringLiteral("N%1 (CUBUK SURME)").arg(++nBlock));
        e.add(QStringLiteral("(%1 %2 DAYAMA)").arg(stopT->tCode(), up(stopT->name)));
        e.add(stopT->tCode());
        e.reset();
        e.add(QStringLiteral("G00 X0. Z%1").arg(num(s.barStopZ + 5.0)));
        e.add(QStringLiteral("G01 Z%1 F0.5").arg(num(s.barStopZ)));
        e.add(QStringLiteral("%1 (AYNA AC)").arg(up(s.barOpenM)));
        e.add(QStringLiteral("G04 X%1").arg(num(s.barDwell, 1)));
        if (!s.barPushM.isEmpty()) {
            e.add(QStringLiteral("%1 (CUBUK SUR)").arg(up(s.barPushM)));
            e.add(QStringLiteral("G04 X%1").arg(num(s.barDwell, 1)));
        }
        e.add(QStringLiteral("%1 (AYNA KAPA)").arg(up(s.barCloseM)));
        e.add(QStringLiteral("G04 X%1").arg(num(s.barDwell, 1)));
        e.add(QStringLiteral("G00 Z%1").arg(num(s.barStopZ + 5.0)));
        toolChange(e, s);
    }
    if (pull.op < 0 && !s.partCountM.isEmpty()) e.add(QStringLiteral("%1 (PARCA SAYACI)").arg(up(s.partCountM)));
    if (s.chipConveyor) e.add(QStringLiteral("M34"));
    e.add(stopT && s.barLoop && !s.barOpenM.isEmpty() && !s.barCloseM.isEmpty() ? QStringLiteral("M99") : QStringLiteral("M30"));
    e.add(QStringLiteral("%"));
    if (std::abs(dz) > 1e-9) {
        // Sıfırlama: tüm mutlak Z değerleri Z0 noktasına göre (açıklamalar hariç)
        for (QString &l : e.lines) {
            QString out;
            int depth = 0;
            for (int i = 0; i < l.size(); ++i) {
                const QChar c = l[i];
                if (c == '(') ++depth;
                if (c == ')') depth = std::max(0, depth - 1);
                if (depth == 0 && c == 'Z' && i + 1 < l.size() && (l[i + 1].isDigit() || l[i + 1] == '-' || l[i + 1] == '.')) {
                    int j = i + 1;
                    while (j < l.size() && (l[j].isDigit() || l[j] == '-' || l[j] == '.')) ++j;
                    const double v = l.mid(i + 1, j - i - 1).toDouble();
                    out += QStringLiteral("Z") + num(v - dz);
                    i = j - 1;
                    continue;
                }
                out += c;
            }
            l = out;
        }
    }
    return e.lines.join('\n') + '\n';
}

}  // namespace lathe
