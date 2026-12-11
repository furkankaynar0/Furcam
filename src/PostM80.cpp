#include "PostM80.h"
#include "PathFit.h"

#include <QDateTime>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace {

// Türkçe karakterleri G-code yorumlarında güvenli ASCII karşılıklarına çevir
QString asciiComment(QString s) {
    static const std::pair<QChar, QChar> map[] = {{u'ç', u'c'}, {u'Ç', u'C'}, {u'ğ', u'g'}, {u'Ğ', u'G'}, {u'ı', u'i'}, {u'İ', u'I'},
                                                  {u'ö', u'o'}, {u'Ö', u'O'}, {u'ş', u's'}, {u'Ş', u'S'}, {u'ü', u'u'}, {u'Ü', u'U'},
                                                  {u'×', u'x'}, {u'Ø', u'D'}, {u'°', u' '}};
    for (const auto &[a, b] : map) s.replace(a, b);
    s.replace('(', '[').replace(')', ']');
    QString out;
    for (QChar c : s)
        if (c.unicode() >= 32 && c.unicode() < 127) out += c.toUpper();
    return out.trimmed();
}

class Writer {
public:
    Writer(const PostOptions &o) : opt(o) {}
    QString text;
    const PostOptions &opt;

    void line(const QString &s) { text += s + QLatin1Char('\n'); }
    QString num(double v) const {
        if (std::abs(v) < 0.5 * std::pow(10.0, -opt.decimals)) v = 0;
        QString s = QString::number(v, 'f', opt.decimals);
        // Gereksiz sıfırları at ama ondalık noktayı koru (Mitsubishi'de "10." = 10 mm)
        while (s.contains('.') && s.endsWith('0')) s.chop(1);
        return s;
    }

    // Modal durum
    int gMotion = -1;
    double lastF = -1;
    bool hasPos = false;
    QVector3D pos;

    void move(int g, const QVector3D &p, double f) {
        QStringList words;
        if (g != gMotion) words << QStringLiteral("G%1").arg(g);
        bool any = false;
        auto axis = [&](char a, double v, double prev) {
            if (!hasPos || std::abs(v - prev) > 0.5 * std::pow(10.0, -opt.decimals)) {
                words << QLatin1Char(a) + num(v);
                any = true;
            }
        };
        axis('X', p.x(), pos.x());
        axis('Y', p.y(), pos.y());
        axis('Z', p.z(), pos.z());
        if (!any) return;
        if (g != 0 && std::abs(f - lastF) > 1e-6) {
            words << QStringLiteral("F%1").arg(static_cast<int>(std::lround(f)));
            lastF = f;
        }
        gMotion = g;
        pos = p;
        hasPos = true;
        line(words.join(QLatin1Char(' ')));
    }
    // G2/G3 yay (XY düzlemi, G17). I/J merkezin başlangıca göre artımsal konumu.
    void arc(bool ccw, const QVector3D &p, const QVector3D &center, double f) {
        const int g = ccw ? 3 : 2;
        QStringList words;
        if (g != gMotion) words << QStringLiteral("G%1").arg(g);
        const double eps = 0.5 * std::pow(10.0, -opt.decimals);
        if (std::abs(p.x() - pos.x()) > eps) words << QLatin1Char('X') + num(p.x());
        if (std::abs(p.y() - pos.y()) > eps) words << QLatin1Char('Y') + num(p.y());
        if (std::abs(p.z() - pos.z()) > eps) words << QLatin1Char('Z') + num(p.z());
        words << QLatin1Char('I') + num(center.x() - pos.x()) << QLatin1Char('J') + num(center.y() - pos.y());
        if (std::abs(f - lastF) > 1e-6) {
            words << QStringLiteral("F%1").arg(static_cast<int>(std::lround(f)));
            lastF = f;
        }
        gMotion = g;
        pos = p;
        line(words.join(QLatin1Char(' ')));
    }
    void resetModal() {
        gMotion = -1;
        lastF = -1;
        hasPos = false;
    }
};

}  // namespace

QString postMitsubishiM80(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const PostOptions &opt, QStringList *warnings) {
    Writer w(opt);
    const QVector3D o = opt.workOrigin;
    auto toWork = [&](const QVector3D &p) { return p - o; };

    // Program başı: EdgeCAM "Mitsubishi 3 Eksen" postuyla aynı düzen
    w.line(QStringLiteral("%"));
    w.line(QStringLiteral("O%1").arg(opt.programNumber, 4, 10, QLatin1Char('0')));
    w.line(QStringLiteral("(%1)").arg(asciiComment(opt.programName)));
    if (!opt.shopName.trimmed().isEmpty()) w.line(QStringLiteral("( %1 )").arg(asciiComment(opt.shopName)));
    const QDateTime now = QDateTime::currentDateTime();
    w.line(QStringLiteral("( TARIH: %1 - SAAT: %2 )").arg(now.toString(QStringLiteral("dd.MM.yyyy")), now.toString(QStringLiteral("HH:mm"))));
    if (opt.cycleMinutes >= 0) w.line(QStringLiteral("(CEVRIM SURESI:%1 DAKIKA)").arg(static_cast<int>(std::ceil(opt.cycleMinutes))));
    // Kullanılan takım listesi (her takım bir kez)
    {
        std::vector<int> listed;
        for (const Operation *op : ops) {
            if (std::find(listed.begin(), listed.end(), op->p.toolNumber) != listed.end()) continue;
            for (const Tool &t : tools.tools)
                if (t.number == op->p.toolNumber) {
                    w.line(QStringLiteral("(T%1 D%2 R%3 - %4)").arg(t.number).arg(w.num(t.diameter), w.num(t.cornerRadius), asciiComment(t.name)));
                    listed.push_back(t.number);
                    break;
                }
        }
    }
    w.line(QStringLiteral("G21 G49 G80 G90 G40"));

    // Yazılabilir (hesaplanmış, takımı bulunan) işlemler; bir sonraki takımı önceden hazırlamak için gerekli
    std::vector<std::pair<const Operation *, const Tool *>> jobs;
    for (const Operation *opp : ops) {
        if (opp->path.empty()) {
            if (warnings) *warnings << QStringLiteral("%1 hesaplanmamış, programa eklenmedi.").arg(opp->name);
            continue;
        }
        const Tool *tool = nullptr;
        for (const Tool &t : tools.tools)
            if (t.number == opp->p.toolNumber) tool = &t;
        if (!tool) {
            if (warnings) *warnings << QStringLiteral("%1: T%2 bulunamadı.").arg(opp->name).arg(opp->p.toolNumber);
            continue;
        }
        jobs.emplace_back(opp, tool);
    }

    int currentTool = -1;
    bool coolantOn = false, highSpeedOn = false;
    for (size_t idx = 0; idx < jobs.size(); ++idx) {
        const Operation &op = *jobs[idx].first;
        const Tool *tool = jobs[idx].second;
        int rpm = op.p.rpm;
        if (rpm > opt.maxRpm) {
            if (warnings) *warnings << QStringLiteral("%1: devir %2 makine sınırına (%3) düşürüldü.").arg(op.name).arg(rpm).arg(opt.maxRpm);
            rpm = opt.maxRpm;
        }

        w.line(QString());
        w.line(QStringLiteral("(%1 - %2)").arg(asciiComment(op.name), asciiComment(op.typeName())));
        // Açıklama (işlem penceresi > Genel > Açıklama): her satır ayrı yorum
        for (const QString &cl : op.p.comment.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            if (!asciiComment(cl).isEmpty()) w.line(QStringLiteral("(%1)").arg(asciiComment(cl)));
        const bool toolChange = tool->number != currentTool;
        if (toolChange) {
            if (currentTool < 0) {
                // İlk takım değişimi
                w.line(QStringLiteral("G28 G91 Z0 H0"));
                w.line(QStringLiteral("G28 X0 Y0"));
            } else {
                // Takım değişimine dönüş
                if (highSpeedOn) {
                    w.line(QStringLiteral("G5 P0"));
                    highSpeedOn = false;
                }
                w.line(QStringLiteral("M9"));
                w.line(QStringLiteral("G28 G91 Z0"));
                w.line(QStringLiteral("M5"));
                coolantOn = false;
            }
            w.line(QStringLiteral("G90 G94"));
            w.line(QStringLiteral("T%1 M06 (%2)").arg(tool->number).arg(asciiComment(tool->name)));
            w.line(QStringLiteral("G54"));
            if (opt.toolPrestage) {
                // Sıradaki farklı takımı magazinde hazırla
                for (size_t k = idx + 1; k < jobs.size(); ++k)
                    if (jobs[k].second->number != tool->number) {
                        w.line(QStringLiteral("T%1").arg(jobs[k].second->number));
                        break;
                    }
            }
            if (opt.highSpeed) {
                w.line(QStringLiteral("G5 P10000"));
                highSpeedOn = true;
            }
            w.line(QStringLiteral("G49"));
            currentTool = tool->number;
        }
        const bool hadPos = w.hasPos;
        const QVector3D prevPos = w.pos;
        w.resetModal();
        // İlk konuma git: önce XY, sonra boy telafisiyle Z
        const Move *first = nullptr;
        for (const Move &m : op.path.moves) {
            first = &m;
            break;
        }
        QVector3D start;
        if (first) start = toWork(first->p);
        else if (!op.path.cycles.empty() && !op.path.cycles.front().holes.empty()) {
            const DrillCycle &c = op.path.cycles.front();
            start = QVector3D(c.holes.front().x() - o.x(), c.holes.front().y() - o.y(), c.topZ + std::max(c.rPlane, 5.0) - o.z());
        }
        w.line(QStringLiteral("S%1 %2").arg(rpm).arg(tool->spindleCCW && tool->type != ToolType::Tap ? QStringLiteral("M4") : QStringLiteral("M3")));
        w.line(QStringLiteral("G17"));
        // Önceki işlem "Yerinde kal" ile bitmişse önce Z'de yüksel (XY hızlı hareketi alçakta yapılmaz)
        if (!toolChange && hadPos && prevPos.z() < start.z() - 1e-4) w.line(QStringLiteral("G0 Z%1").arg(w.num(start.z())));
        w.line(QStringLiteral("G0 X%1 Y%2").arg(w.num(start.x()), w.num(start.y())));
        if (toolChange) {
            w.line(QStringLiteral("G43 Z%1 H%2%3").arg(w.num(start.z())).arg(tool->hOffset()).arg(op.p.coolant ? QStringLiteral(" M8") : QString()));
            coolantOn = op.p.coolant;
        } else {
            w.line(QStringLiteral("Z%1").arg(w.num(start.z())));
            if (op.p.coolant && !coolantOn) w.line(QStringLiteral("M8"));
            if (!op.p.coolant && coolantOn) w.line(QStringLiteral("M9"));
            coolantOn = op.p.coolant;
        }
        w.gMotion = 0;
        w.pos = start;
        w.hasPos = true;

        if (!op.path.cycles.empty()) {
            // Delik çevrimleri
            for (const DrillCycle &c : op.path.cycles) {
                const double zBottom = c.depthZ - o.z();
                const double rPlane = c.topZ + c.rPlane - o.z();
                // İşlem sonunda: emniyet (G98, başlangıç seviyesine) / yerinde kal (G99, R düzlemine)
                const QString g9x = c.retractToR ? QStringLiteral("G99") : QStringLiteral("G98");
                bool firstHole = true;
                for (const QPointF &h : c.holes) {
                    const double x = h.x() - o.x(), y = h.y() - o.y();
                    if (firstHole) {
                        QString s;
                        switch (c.kind) {
                        case DrillCycle::Spot:
                            s = QStringLiteral("%1 G81 X%2 Y%3 Z%4 R%5").arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane));
                            if (c.dwell > 0) s = QStringLiteral("%1 G82 X%2 Y%3 Z%4 P%5 R%6").arg(g9x, w.num(x), w.num(y), w.num(zBottom)).arg(static_cast<int>(c.dwell * 1000)).arg(w.num(rPlane));
                            s += QStringLiteral(" F%1").arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::Peck:
                            s = QStringLiteral("%1 G83 X%2 Y%3 Z%4 Q%5 R%6 F%7")
                                    .arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(c.peck), w.num(rPlane))
                                    .arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::Tap: {
                            // Kılavuz: F = adım (mm/dev değil, M80'de G94 modunda F = S x adım mm/dk)
                            const double f = rpm * tool->pitch;
                            s = QStringLiteral("%1 G84 X%2 Y%3 Z%4 R%5 F%6")
                                    .arg(g9x, w.num(x), w.num(y), w.num(zBottom), w.num(rPlane), w.num(f));
                            if (opt.synchronousTap) s += QStringLiteral(" ,R1");
                            if (c.dwell > 0) s += QStringLiteral(" P%1").arg(static_cast<int>(c.dwell * 1000));
                            break;
                        }
                        }
                        w.line(s);
                        firstHole = false;
                    } else {
                        w.line(QStringLiteral("X%1 Y%2").arg(w.num(x), w.num(y)));
                    }
                }
                w.line(QStringLiteral("G80"));
                if (!c.holes.empty()) {
                    const QPointF lh = c.holes.back();
                    w.pos = QVector3D(float(lh.x() - o.x()), float(lh.y() - o.y()), c.retractToR ? float(rPlane) : std::max(w.pos.z(), float(rPlane)));
                }
            }
        } else {
            // Ardışık G1 noktaları aynı ilerlemeyle gruplanır ve sadeleştirilir:
            // doğrusal noktalar tek G1, yaya oturanlar G2/G3 olur.
            FitOptions fo;
            fo.tolerance = opt.tolerance;
            fo.arcs = opt.arcs;
            std::vector<QVector3D> run;
            double runFeed = -1;
            QVector3D last = w.pos;  // ham (sadeleştirilmemiş) son nokta
            auto flush = [&]() {
                if (run.empty()) return;
                if (opt.tolerance <= 0) {
                    for (const QVector3D &q : run) w.move(1, q, runFeed);
                } else {
                    for (const FitSegment &s : fitPath(w.pos, run, fo)) {
                        if (s.kind == FitSegment::Line) w.move(1, s.end, runFeed);
                        else w.arc(s.kind == FitSegment::ArcCCW, s.end, s.center, runFeed);
                    }
                }
                run.clear();
            };
            for (const Move &m : op.path.moves) {
                const QVector3D p = toWork(m.p);
                if (m.type == Move::Rapid) {
                    flush();
                    w.move(0, p, 0);
                    last = p;
                    continue;
                }
                double f = op.p.feed;
                if (m.type == Move::Plunge) {
                    f = op.p.plungeFeed;
                } else {
                    // Aşağı yönlü dik hareketler dalma ilerlemesiyle
                    const bool down = (p.z() < last.z() - 1e-4) && std::hypot(p.x() - last.x(), p.y() - last.y()) < 1e-4;
                    if (down) f = op.p.plungeFeed;
                }
                // Hareket başına ilerleme yüzdesi (giriş / çıkış / bağlantı)
                if (std::abs(m.feedPct - 100.f) > 1e-3f) f = std::max(1.0, std::round(f * m.feedPct / 100.0));
                if (f != runFeed) {
                    flush();
                    runFeed = f;
                }
                run.push_back(p);
                last = p;
            }
            flush();
        }
    }

    w.line(QString());
    if (highSpeedOn) w.line(QStringLiteral("G5 P0"));
    w.line(QStringLiteral("M9"));
    w.line(QStringLiteral("M5"));
    w.line(QStringLiteral("G28 G91 Z0"));
    w.line(QStringLiteral("G28 G91 Y0"));
    w.line(QStringLiteral("M30"));
    w.line(QStringLiteral("%"));
    return w.text;
}
