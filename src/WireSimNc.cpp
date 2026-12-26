#include "WireSimNc.h"

#include <QRegularExpression>
#include <algorithm>

namespace wire {
namespace {
// Bir pasonun simülasyondaki adımları; olmayan adım nullptr
struct RunSteps {
    const SimStep *move = nullptr, *thread = nullptr, *rough = nullptr, *lead = nullptr, *cut = nullptr, *exit = nullptr;
    double from = 0;
};
std::vector<RunSteps> stepsOf(const Sim &sim) {
    std::vector<RunSteps> out(sim.program().runs.size());
    std::vector<bool> seen(out.size(), false);
    for (const SimStep &st : sim.steps()) {
        RunSteps &r = out[size_t(st.run)];
        if (!seen[size_t(st.run)]) seen[size_t(st.run)] = true, r.from = st.t0;
        switch (st.kind) {
        case SimStep::Move: r.move = &st; break;
        case SimStep::Thread: r.thread = &st; break;
        case SimStep::Lead: r.lead = &st; break;
        case SimStep::Cut: (r.lead ? r.cut : r.rough) = &st; break;  // girişten önceki kesim: pulsuz boşaltma
        case SimStep::Exit: r.exit = &st; break;
        default: break;
        }
    }
    return out;
}
// k. hareketin süresi; adımda yazılandan çok hareket varsa fazlası başta, süresiz
NcLine spanOf(const SimStep &st, int k, int count) {
    const int n = int(st.knots.size());
    k -= std::max(0, count - n);
    if (k < 0) return {st.t0, st.t0, true};
    if (n == 0 || k >= n) return {st.t1, st.t1, true};
    return {k ? st.timeOf(st.knots[size_t(k) - 1]) : st.t0, st.timeOf(st.knots[size_t(k)]), true};
}
}  // namespace

int NcSync::lineAt(double t) const {
    const auto it = std::upper_bound(lines.begin(), lines.end(), t + 1e-6, [](double v, const NcLine &l) { return v < l.from; });
    return std::max(0, int(it - lines.begin()) - 1);
}

int NcSync::step(int line, int dir) const {
    for (int i = line + dir; i >= 0 && i < int(lines.size()); i += dir)
        if (lines[size_t(i)].motion || std::any_of(stops.begin(), stops.end(), [&](const NcStop &s) { return s.line == i; })) return i;
    return -1;
}

NcSync syncNc(const Sim &sim, const std::vector<wire::Cut> &cuts, const Settings &s) {
    static const QRegularExpression block(QStringLiteral("^N\\d+\\s")), motion(QStringLiteral("\\bG0?[0-3]\\b(?!\\d)")), stop(QStringLiteral("\\bM0?0\\b"));
    NcSync out;
    if (cuts.empty()) return out;
    std::vector<NcMark> marks;
    out.text = post(cuts, s, &marks).split(QStringLiteral("\r\n"));
    while (!out.text.isEmpty() && out.text.back().isEmpty()) out.text.removeLast();
    out.lines.resize(size_t(out.text.size()));

    // N satırları yazıldıkları sırayla marks'taki sıradadır
    struct Row {
        int line;
        NcMark m;
        bool note, moves, rapid;
    };
    std::vector<Row> rows;
    for (int i = 0; i < out.text.size() && rows.size() < marks.size(); ++i) {
        const QString &t = out.text[i];
        if (!block.match(t).hasMatch()) continue;
        const bool note = t.contains(QLatin1Char('('));
        rows.push_back({i, marks[rows.size()], note, !note && motion.match(t).hasMatch(), !note && t.contains(QStringLiteral("G00"))});
    }
    const std::vector<RunSteps> steps = stepsOf(sim);
    std::vector<bool> known(out.lines.size(), false);
    const auto put = [&](int line, NcLine l) {
        out.lines[size_t(line)] = l;
        known[size_t(line)] = true;
    };
    for (size_t a = 0; a < rows.size();) {
        size_t b = a;
        while (b < rows.size() && rows[b].m.run == rows[a].m.run) ++b;
        const int run = rows[a].m.run;
        if (run < 0 || run >= int(steps.size())) {
            a = b;
            continue;
        }
        const RunSteps &st = steps[size_t(run)];
        const Run &r = sim.program().runs[size_t(run)];
        const int count = st.cut ? int(st.cut->knots.size()) : 0;
        // Konturdan önceki hareketler: önce pulsuz boşaltma, kalanı giriş
        int roughLeft = 0, lead = 0, leads = 0, out0 = 0, outs = 0;
        const int roughs = st.rough ? int(st.rough->knots.size()) : 0;
        for (size_t i = a; i < b; ++i) leads += rows[i].m.pt < 0 && rows[i].moves && !rows[i].rapid, outs += rows[i].m.pt >= count && rows[i].moves;
        leads -= roughs;
        double now = st.from;
        int rapid = -1;
        for (size_t i = a; i < b; ++i)
            if (rows[i].rapid && rows[i].m.pt < 0) rapid = int(i);
        for (size_t i = a; i < b; ++i) {
            const Row &w = rows[i];
            const QString &t = out.text[w.line];
            NcLine l{now, now, false};
            if (w.m.pt < 0) {
                if (w.rapid) {  // başlıktaki G00 X0 Y0 değil, deliğe giden
                    if (st.move && int(i) == rapid) l = {st.move->t0, st.move->t1, true};
                } else if (t.contains(QStringLiteral("T91")) || t.contains(QStringLiteral("M20"))) {
                    if (st.thread) l = {st.thread->t0, st.thread->t1, false};
                } else if (w.moves && roughLeft < roughs) {
                    l = spanOf(*st.rough, roughLeft++, roughs);
                } else if (w.moves && st.lead) {
                    l = spanOf(*st.lead, lead++, leads);
                }
            } else if (w.m.pt < count) {
                l = spanOf(*st.cut, w.m.pt, count);
            } else if (st.exit) {
                now = std::max(now, st.exit->t0);  // düşme bitti
                l = {now, now, false};
                if (w.moves) {
                    // FX30 önce exitBack kadar geri çıkar, teli kesip deliğe sonra döner
                    const double L = double((st.exit->low.back() - st.exit->low.front()).length());
                    const bool twice = s.machine == Machine::MitsubishiFx && outs > 1 && L > s.exitBack && !cuts[size_t(r.cut)].open;
                    const double mid = twice ? st.exit->t0 + (st.exit->t1 - st.exit->t0) * s.exitBack / L : st.exit->t1;
                    l = out0++ ? NcLine{mid, st.exit->t1, true} : NcLine{st.exit->t0, mid, true};
                }
            }
            l.from = std::max(l.from, now);
            l.to = std::max(l.to, l.from);
            now = l.to;
            put(w.line, l);
            if (!w.note && stop.match(t).hasMatch()) out.stops.push_back({l.from, w.line, w.m.pt < 0 && r.tab});
        }
        a = b;
    }
    // Numarasız satırlar (başlık, QAIC) bir öncekinin bittiği andadır
    double now = 0;
    for (size_t i = 0; i < out.lines.size(); ++i) {
        if (!known[i]) out.lines[i] = {now, now, false};
        out.lines[i].from = std::max(out.lines[i].from, now);
        out.lines[i].to = std::max(out.lines[i].to, out.lines[i].from);
        now = out.lines[i].to;
    }
    return out;
}

}  // namespace wire
