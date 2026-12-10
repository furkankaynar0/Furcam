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
        if (g != gMotion) words << QStringLiteral("G%1").arg(g, 2, 10, QLatin1Char('0'));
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
        if (g != gMotion) words << QStringLiteral("G%1").arg(g, 2, 10, QLatin1Char('0'));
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

    w.line(QStringLiteral("%"));
    w.line(QStringLiteral("O%1 (%2)").arg(opt.programNumber, 4, 10, QLatin1Char('0')).arg(asciiComment(opt.programName)));
    w.line(QStringLiteral("(FURCAM - MITSUBISHI M80 - WELLON VMC 1160)"));
    w.line(QStringLiteral("(TARIH %1)").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    w.line(QStringLiteral("(UYARI: PROGRAMI MAKINEDE CALISTIRMADAN ONCE SIMULASYONDA VE HAVADA DENEYIN)"));
    // Kullanılan takım listesi
    for (const Operation *op : ops) {
        for (const Tool &t : tools.tools)
            if (t.number == op->p.toolNumber) {
                w.line(QStringLiteral("(T%1 D%2 R%3 - %4)").arg(t.number).arg(w.num(t.diameter), w.num(t.cornerRadius), asciiComment(t.name)));
                break;
            }
    }
    w.line(QStringLiteral("G21 G17 G40 G49 G80 G90"));

    int currentTool = -1;
    for (size_t idx = 0; idx < ops.size(); ++idx) {
        const Operation &op = *ops[idx];
        if (op.path.empty()) {
            if (warnings) *warnings << QStringLiteral("%1 hesaplanmamış, programa eklenmedi.").arg(op.name);
            continue;
        }
        const Tool *tool = nullptr;
        for (const Tool &t : tools.tools)
            if (t.number == op.p.toolNumber) tool = &t;
        if (!tool) {
            if (warnings) *warnings << QStringLiteral("%1: T%2 bulunamadı.").arg(op.name).arg(op.p.toolNumber);
            continue;
        }
        int rpm = op.p.rpm;
        if (rpm > opt.maxRpm) {
            if (warnings) *warnings << QStringLiteral("%1: devir %2 makine sınırına (%3) düşürüldü.").arg(op.name).arg(rpm).arg(opt.maxRpm);
            rpm = opt.maxRpm;
        }

        w.line(QString());
        w.line(QStringLiteral("(%1 - %2)").arg(asciiComment(op.name), asciiComment(op.typeName())));
        if (tool->number != currentTool) {
            w.line(QStringLiteral("G91 G28 Z0."));
            w.line(QStringLiteral("G90"));
            w.line(QStringLiteral("T%1 M06").arg(tool->number));
            currentTool = tool->number;
        }
        w.resetModal();
        // İlk konuma git: önce XY, sonra boy telafisiyle Z
        const Move *first = nullptr;
        for (const Move &m : op.path.moves) {
            first = &m;
            break;
        }
        const QVector3D start = first ? toWork(first->p) : QVector3D();
        w.line(QStringLiteral("G54 G90 G00 X%1 Y%2").arg(w.num(start.x()), w.num(start.y())));
        w.gMotion = 0;
        w.pos = QVector3D(start.x(), start.y(), 0);
        w.line(QStringLiteral("S%1 M03").arg(rpm));
        w.line(QStringLiteral("G43 H%1 Z%2").arg(tool->number).arg(w.num(start.z())));
        w.pos = start;
        w.hasPos = true;
        if (op.p.coolant) w.line(QStringLiteral("M08"));

        if (!op.path.cycles.empty()) {
            // Delik çevrimleri
            for (const DrillCycle &c : op.path.cycles) {
                const double zBottom = c.depthZ - o.z();
                const double rPlane = c.topZ + c.rPlane - o.z();
                bool firstHole = true;
                for (const QPointF &h : c.holes) {
                    const double x = h.x() - o.x(), y = h.y() - o.y();
                    if (firstHole) {
                        QString s;
                        switch (c.kind) {
                        case DrillCycle::Spot:
                            s = QStringLiteral("G98 G81 X%1 Y%2 Z%3 R%4").arg(w.num(x), w.num(y), w.num(zBottom), w.num(rPlane));
                            if (c.dwell > 0) s = QStringLiteral("G98 G82 X%1 Y%2 Z%3 R%4 P%5").arg(w.num(x), w.num(y), w.num(zBottom), w.num(rPlane)).arg(static_cast<int>(c.dwell * 1000));
                            s += QStringLiteral(" F%1").arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::Peck:
                            s = QStringLiteral("G98 G83 X%1 Y%2 Z%3 R%4 Q%5 F%6")
                                    .arg(w.num(x), w.num(y), w.num(zBottom), w.num(rPlane), w.num(c.peck))
                                    .arg(static_cast<int>(std::lround(op.p.feed)));
                            break;
                        case DrillCycle::Tap: {
                            // Kılavuz: F = adım (mm/dev değil, M80'de G94 modunda F = S x adım mm/dk)
                            const double f = rpm * tool->pitch;
                            s = QStringLiteral("G98 G84 X%1 Y%2 Z%3 R%4 F%5")
                                    .arg(w.num(x), w.num(y), w.num(zBottom), w.num(rPlane), w.num(f));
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
                if (f != runFeed) {
                    flush();
                    runFeed = f;
                }
                run.push_back(p);
                last = p;
            }
            flush();
        }
        if (op.p.coolant) w.line(QStringLiteral("M09"));
        w.line(QStringLiteral("M05"));
    }

    w.line(QString());
    w.line(QStringLiteral("G91 G28 Z0."));
    w.line(QStringLiteral("G91 G28 Y0."));
    w.line(QStringLiteral("G90"));
    w.line(QStringLiteral("M30"));
    w.line(QStringLiteral("%"));
    return w.text;
}
