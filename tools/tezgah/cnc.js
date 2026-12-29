// G kodu okuyucu ve kumanda durumu. Ekranla ilgisi yok: satırları harekete çevirir, zamanla yürütür.
const R2 = v => Math.round(v * 1e4) / 1e4;
const BIG = '\u0000';
const IGN = new Set([4, 9, 10, 17, 18, 19, 20, 21, 22, 23, 25, 40, 43, 44, 49, 50, 54, 55, 56, 57, 58, 59, 61, 64, 69, 80, 94, 95, 98, 99, 29, 149, 249, 27, 11, 13.1, 5.1, 61.1, 187]);

export function words(raw) {
  let s = raw.toUpperCase().replace(/\([^)]*\)?/g, ' ').replace(/;.*/, ' ').trim(); if (!s || s === '%' || s === 'L/') return [];
  if (s[0] === '/') s = s.slice(1);
  if (/^[HC]\d+ *=/.test(s)) return [];                          // Sodick ofset / koşul tablosu, Mitsubishi H1=
  if (/#|WHILE|IF *\[|GOTO|END *\d/.test(s)) return [[BIG, 'MAKRO']];
  const o = [], re = /(TP|TN|QAIC|[A-Z])\s*([+-]?\d*\.?\d+\.?|[+-]?\d+\.)?/g; let m;
  while ((m = re.exec(s))) o.push([m[1], m[2] === undefined ? NaN : parseFloat(m[2])]); return o;
}

// kind: mill | lathe | wire
export function compile(text, kind, opt = {}) {
  const L = text.replace(/\r/g, '').split('\n'), seg = [], lathe = kind === 'lathe', wire = kind === 'wire', AX = lathe ? ['X', 'Z'] : wire ? ['X', 'Y', 'U', 'V'] : ['X', 'Y', 'Z', 'A'];
  const st = { ...(opt.start || {}) }; AX.forEach(a => st[a] ??= 0); const off = {}; AX.forEach(a => off[a] = 0); // makine = program + off
  let g = 0, abs = true, F = wire ? (opt.feed || 3) : 200, S = 0, T = 0, css = false, smax = opt.smax || 4000, fpr = lathe, cyc = null, warnU = new Set(), depth = 0; const warns = [];
  const err = (i, s) => { seg.push({ t: 'alarm', line: i, msg: s }); throw 0; };
  const rpm = () => css ? Math.min(smax, S * 1000 / (Math.PI * Math.max(1, Math.abs(st.X)))) : S;
  const mv = (i, to, o = {}) => {
    const from = { ...st }, len = Math.hypot(...AX.map(a => a === 'A' ? 0 : ((to[a] ?? st[a]) - st[a]) * (lathe && a === 'X' ? .5 : 1))); AX.forEach(a => { if (to[a] !== undefined) st[a] = R2(to[a]); });
    const s = { t: 'move', line: i, from, to: { ...st }, rapid: !!o.rapid, len, feed: o.rapid ? 0 : fpr ? F * Math.max(1, rpm()) : F, F, S, rpm: rpm(), T, ...o };
    if (!len && !o.arc) { if (AX.includes('A') && from.A !== st.A) s.len = Math.abs(from.A - st.A) / 6; else return; } seg.push(s);
  };
  const arc = (i, w, to, cw) => {
    const [p, q] = lathe ? ['Z', 'X'] : ['X', 'Y'], k = lathe ? .5 : 1, a0 = st[p], b0 = st[q] * k, a1 = to[p] ?? st[p], b1 = (to[q] ?? st[q]) * k; let ca, cb;
    if (!isNaN(w.R ?? NaN)) { const d = Math.hypot(a1 - a0, b1 - b0), r = Math.abs(w.R); if (d < 1e-6 || d > 2 * r + .02) err(i, 'YAY YARIÇAPI HATALI'); const h = Math.sqrt(Math.max(0, r * r - d * d / 4)), sg = (cw ? -1 : 1) * (w.R < 0 ? -1 : 1); ca = (a0 + a1) / 2 - sg * h * (b1 - b0) / d; cb = (b0 + b1) / 2 + sg * h * (a1 - a0) / d; }
    else { const ip = lathe ? w.K : w.I, iq = lathe ? w.I : w.J; ca = a0 + (ip || 0); cb = b0 + (iq || 0); }
    const r = Math.hypot(a0 - ca, b0 - cb), r1 = Math.hypot(a1 - ca, b1 - cb); if (r < 1e-6 || Math.abs(r - r1) > .05) err(i, 'YAY BİTİŞ NOKTASI HATALI');
    let s0 = Math.atan2(b0 - cb, a0 - ca), sw = Math.atan2(b1 - cb, a1 - ca) - s0; if (cw) { while (sw >= -1e-7) sw -= 2 * Math.PI; } else while (sw <= 1e-7) sw += 2 * Math.PI;
    if (Math.abs(a1 - a0) + Math.abs(b1 - b0) > 1e-5 && Math.abs(Math.abs(sw) - 2 * Math.PI) < 1e-6) sw = 0;
    mv(i, to, { arc: { p, q, k, ca, cb, r, s0, sw } }); const s = seg.at(-1), o = [...AX].filter(a => a !== p && a !== q)[0]; s.len = Math.hypot(r * sw, !lathe && o === 'Z' ? s.to.Z - s.from.Z : 0);
  };
  const lineNo = (letter, n, from = 0) => { for (let i = from; i < L.length; i++) { const w = words(L[i])[0]; if (w && w[0] === letter && w[1] === n) return i; } return -1; };
  const prof = (P, Q) => { const a = lineNo('N', P), b = lineNo('N', Q, a), pts = []; if (a < 0 || b < 0) return null; return [a, b, pts]; };
  const run = (i0, i1, sub) => {
    for (let i = i0; i <= i1 && i < L.length; i++) {
      const W = words(L[i]); if (!W.length) continue; if (W[0][0] === BIG) { if (opt.skipMacro) { warn('Makro satırları (WHILE, #) atlandı, bir tur gösteriliyor'); continue; } err(i, 'MAKRO DESTEKLENMİYOR'); }
      if (seg.length > 200000) err(i, 'PROGRAM ÇOK UZUN');
      const w = {}, G = [], M = []; for (const [k, v] of W) k === 'G' ? G.push(v) : k === 'M' ? M.push(v) : (w[k] = v);
      let motion = null, home = false, g92 = false; const n0 = seg.length; seg.push({ t: 'line', line: i });
      for (const v of G) {
        if (v <= 3) { g = v; motion = v; cyc = null; } else if (v === 90) abs = true; else if (v === 91) abs = false; else if (v === 28 || v === 30) home = true; else if (v === 92) { if (!lathe) g92 = true; else if (w.S) smax = w.S; }
        else if (v === 96) css = true; else if (v === 97) css = false; else if (v === 98 && lathe) fpr = false; else if (v === 99 && lathe) fpr = true; else if (v === 50 && lathe) { if (w.S) smax = w.S; delete w.S; delete w.X; delete w.Z; }
        else if (v === 80) cyc = null; else if (v === 41 || v === 42) warn(wire ? 'Tel ofseti (G41 / G42) çizimde uygulanmaz, tel program çizgisinden yürür' : 'Yarıçap telafisi (G41 / G42) çizimde uygulanmaz');
        else if ((v === 51 || v === 52) && wire) warn('Konik (G51 / G52) çizimde uygulanmaz'); else if ([73, 81, 82, 83, 84, 85].includes(v) && kind === 'mill') cyc = { g: v, R: st.Z, Z: 0, Q: 0, z0: st.Z };
        else if ((v === 71 || v === 70) && lathe) home = v; else if (v === 5.1 || IGN.has(v)) { if (v === 4) { seg.push({ t: 'dwell', line: i, s: w.P ? w.P / 1000 : (w.X || w.U || 0) }); delete w.X; delete w.U; delete w.P; } } else err(i, 'G' + v + ' BURADA YOK');
      }
      if (w.F > 0) F = w.F; if (!isNaN(w.S ?? NaN)) { S = w.S; seg.push({ t: 'S', line: i, S }); }
      if (!isNaN(w.T ?? NaN)) { if (lathe) { T = Math.floor(w.T / 100) || w.T; seg.push({ t: 'tool', line: i, T }); } else if (wire) { const q = w.T; seg.push({ t: 'aux', line: i, code: 'T' + q, wire: q === 91 ? 1 : q === 90 ? 0 : undefined, water: q === 84 ? 1 : q === 85 ? 0 : undefined }); } else { T = w.T; if (!M.includes(6)) seg.push({ t: 'aux', line: i, code: 'T' + T }); } }
      for (const v of M) {
        if (v === 6) seg.push({ t: 'tool', line: i, T }); else if (v === 98) { const p = lineNo('O', w.P) >= 0 ? lineNo('O', w.P) : lineNo('N', w.P); if (p < 0) err(i, 'ALT PROGRAM P' + w.P + ' YOK'); if (++depth > 8) err(i, 'ALT PROGRAM ÇOK DERİN'); for (let r = 0; r < Math.min(200, w.L || w.K || 1); r++) run(p, L.length - 1, true); depth--; }
        else if (v === 99) { if (sub) return true; } else if (v === 0 || v === 1) seg.push({ t: v ? 'opt' : 'stop', line: i }); else if (v === 2 || v === 30) { seg.push({ t: 'end', line: i }); throw 1; }
        else seg.push({ t: 'aux', line: i, code: 'M' + String(v).padStart(2, '0'), spin: kind === 'wire' ? undefined : v === 3 ? 1 : v === 4 ? -1 : v === 5 ? 0 : undefined, water: v === 8 || (wire && v === 80) ? 1 : v === 9 || (wire && v === 81) ? 0 : undefined, wire: wire ? (v === 20 ? 1 : v === 21 ? 0 : undefined) : undefined });
      }
      if (M.includes(98)) continue;
      if (lathe && (home === 71 || home === 70)) { i = rough(i, w, home, i1) ?? i; continue; }
      const inc = lathe ? { X: w.U, Z: w.W } : null, tg = {};
      for (const a of AX) { if (!isNaN(w[a] ?? NaN)) tg[a] = (abs ? off[a] + w[a] : st[a] + w[a]); if (inc && !isNaN(inc[a] ?? NaN)) tg[a] = st[a] + inc[a]; }
      if (g92) { for (const a of AX) if (!isNaN(w[a] ?? NaN)) off[a] = R2(st[a] - w[a]); seg.push({ t: 'off', line: i, off: { ...off } }); continue; }
      if (home) { const h = opt.home || {}, to = {}; for (const a of AX) if (tg[a] !== undefined || !Object.keys(tg).length) to[a] = h[a] ?? st[a]; mv(i, to, { rapid: true, home: 1 }); continue; }
      if (cyc) {
        if (!isNaN(w.R ?? NaN)) cyc.R = off.Z + w.R; if (tg.Z !== undefined) cyc.Z = tg.Z; if (w.Q) cyc.Q = w.Q; const { X, Y } = tg; if (X === undefined && Y === undefined && !G.some(v => v > 72 && v < 86)) continue;
        mv(i, { X, Y }, { rapid: true }); mv(i, { Z: cyc.R }, { rapid: true }); const F0 = F; if (cyc.g === 84) F = F * Math.max(1, S);
        if ((cyc.g === 83 || cyc.g === 73) && cyc.Q > 0) { let z = cyc.R; while (z > cyc.Z + 1e-6) { const n = Math.max(cyc.Z, z - cyc.Q); if (z < cyc.R) mv(i, { Z: z + .5 }, { rapid: true }); mv(i, { Z: n }); mv(i, { Z: cyc.g === 83 ? cyc.R : n + .5 }, { rapid: true }); z = n; } } else mv(i, { Z: cyc.Z }, {});
        if (cyc.g === 84 || cyc.g === 85) mv(i, { Z: cyc.R }); F = F0; mv(i, { Z: G.includes(99) ? cyc.R : Math.max(cyc.z0, cyc.R) }, { rapid: true }); continue;
      }
      if (Object.keys(tg).length || ((g === 2 || g === 3) && motion !== null && (w.I || w.J || w.K))) { if (g === 0) mv(i, tg, { rapid: true }); else if (g === 1) mv(i, tg); else arc(i, w, tg, g === 2); }
      if (seg.length === n0 + 1 && !G.length && !M.length && w.N === undefined && w.O === undefined && !Object.keys(w).length) seg.pop();
    }
  };
  // Torna G71 / G70: profil satırlarını okuyup pasolara çevirir
  function rough(i, w, code, end) {
    if (isNaN(w.P ?? NaN)) { rough.d = w.U || rough.d || 2; rough.r = w.R || 1; return; }
    const pr = prof(w.P, w.Q); if (!pr) err(i, 'G' + code + ' PROFİLİ YOK'); const [a, b] = pr, keep = seg.length, s0 = { ...st }, F0 = F, g0 = g;
    run(a, b, true); const moves = seg.splice(keep).filter(s => s.t === 'move'), end0 = { ...st }; Object.assign(st, s0); F = F0; g = g0;
    if (code === 70) { for (const m of moves) seg.push({ ...m, line: m.line }); Object.assign(st, end0); mv(i, { Z: s0.Z, X: s0.X }, { rapid: true }); return; }
    const pts = []; for (const m of moves) for (let k = 0; k <= 12; k++) { const q = at(m, k / 12); pts.push([q.X + (w.U || 0), q.Z + (w.W || 0)]); } const zmin = Math.min(...pts.map(p => p[1])), xmin = Math.min(...pts.map(p => p[0]));
    for (let x = s0.X - 2 * rough.d; x > xmin - 2 * rough.d + 1e-6; x -= 2 * rough.d) { const X = Math.max(x, xmin); let z = zmin; for (let k = 1; k < pts.length; k++) if (pts[k][0] >= X && pts[k - 1][0] < X + 1e-9 && pts[k][1] <= pts[k - 1][1] + 1e-6) { const [x0, z0] = pts[k - 1], [x1, z1] = pts[k]; z = x1 - x0 > 1e-6 ? z0 + (z1 - z0) * (X - x0) / (x1 - x0) : z1; break; } mv(i, { X }, { rapid: true }); if (z < s0.Z) mv(i, { Z: z }); mv(i, { X: X + 2 * rough.r }); mv(i, { Z: s0.Z }, { rapid: true }); if (X === xmin) break; }
    mv(i, { X: pts[0][0] }, { rapid: true }); let l = null; for (const [X, Z] of pts) { if (l && Math.hypot(l[0] - X, l[1] - Z) < .05) continue; mv(i, { X, Z }); l = [X, Z]; } mv(i, { X: s0.X }, { rapid: true }); mv(i, { Z: s0.Z }, { rapid: true });
    return b;
  }
  function warn(s) { if (!warnU.has(s)) { warnU.add(s); warns.push(s); } }
  try { run(opt.from || 0, L.length - 1); seg.push({ t: 'end', line: L.length - 1 }); } catch (e) { if (e !== 0 && e !== 1) throw e; }
  return { seg, lines: L, warns };
}
// Parçanın t (0..1) noktasındaki eksenler
export function at(s, t) {
  const o = {}; for (const a in s.to) o[a] = s.from[a] + (s.to[a] - s.from[a]) * t;
  if (s.arc) { const { p, q, k, ca, cb, r, s0, sw } = s.arc, a = s0 + sw * t; o[p] = ca + r * Math.cos(a); o[q] = (cb + r * Math.sin(a)) / k; } return o;
}

export class Cnc {
  constructor(cfg) {
    Object.assign(this, { kind: cfg.kind, cfg, ax: { ...cfg.home }, off: {}, on: true, est: false, mode: 'AUTO', page: 'prog', run: false, hold: false, single: false, opt: false, ovr: 100, spin: 0, S: 0, F: 0, T: cfg.tool || 0, cool: false, light: true, wire: true, alarm: '', msg: '', buf: '', cur: 0, i: 0, d: 0, wait: 0, cyc: 0, count: 0, jogging: '', step: 0, trail: [], ver: 0, prog: null, blockEnd: false });
    this.axes = Object.keys(cfg.home); this.axes.forEach(a => this.off[a] = 0);
  }
  load(text) { this.text = text; this.mdi = null; this.prog = compile(text, this.kind, this.opts()); this.lines = this.prog.lines; this.name = (text.match(/^\s*[OL]?(\d{1,5})\s*$/m) || text.match(/O(\d{1,5})/) || [, '0001'])[1]; this.rewind(); this.cur = 0; this.msg = this.prog.warns[0] || ''; this.path = this.prog.seg.filter(s => s.t === 'move' && !s.home); this.bounds = this.box(); this.ver++; }
  opts(from) { return { start: this.kind === 'wire' && !(this.mode === 'MDI') ? { ...this.cfg.home } : { ...this.ax }, home: this.cfg.home, feed: this.cfg.feed, smax: this.cfg.smax, skipMacro: true, from }; }
  box() { const [p, q] = this.kind === 'lathe' ? ['Z', 'X'] : ['X', 'Y'], b = [1e9, 1e9, -1e9, -1e9]; for (const s of this.path) if (!s.rapid) for (const t of [0, .5, 1]) { const o = at(s, t); b[0] = Math.min(b[0], o[p]); b[1] = Math.min(b[1], o[q]); b[2] = Math.max(b[2], o[p]); b[3] = Math.max(b[3], o[q]); } return b[0] > b[2] ? [-10, -10, 10, 10] : b; }
  rewind() { this.i = 0; this.d = 0; this.wait = 0; this.run = this.hold = false; this.cur = 0; this.trail = []; this.axes.forEach(a => this.off[a] = 0); this.ver++; }
  err(s) { this.alarm = s; this.run = this.hold = false; this.jogging = ''; this.spin = 0; this.page = 'alarm'; this.ver++; }
  // Tuşlar
  press(a) {
    const [k, v] = a.split(':'); this.ver++;
    if (k === 'power') { this.on = v ? v === 'on' : !this.on; if (!this.on) { this.run = false; this.spin = 0; this.cool = false; this.jogging = ''; } else this.page = 'pos'; return; }
    if (k === 'estop') { this.est = !this.est; if (this.est) { this.err('ACİL STOP'); this.cool = false; } else this.msg = 'RESET\u2019e bas'; return; }
    if (!this.on) return;
    if (k === 'reset') { if (this.est) return; this.alarm = ''; this.buf = ''; if (this.mdi !== null && this.mdi !== undefined) this.load(this.text); else this.rewind(); this.msg = ''; this.spin = 0; this.cool = false; if (this.page === 'alarm') this.page = 'pos'; return; }
    if (k === 'page') { this.page = v; if (!this.run && (this.mode === 'EDIT' || (this.mode === 'MDI' && !this.mdi)) && v !== 'prog') { this.mode = 'AUTO'; this.buf = ''; } return; }
    if (k === 'none') { this.msg = v.trim() ? v + ': burada görevi yok' : ''; return; } if (k === 'fill') { this.fill = v === '1'; return; } if (k === 'mfr') { this.mfr = +v; return; }
    if (k === 'ack') { if (!this.est) { this.alarm = this.msg = ''; if (this.page === 'alarm') this.page = 'pos'; } return; }
    if (this.alarm) { this.msg = 'Önce RESET'; return; }
    if (k === 'start') return this.start(); if (k === 'hold') { if (this.run) { this.hold = true; this.run = false; } return; }
    if (k === 'mode') { if (this.run) { this.msg = 'Program çalışıyor'; return; } this.mode = v; this.buf = ''; this.msg = ''; if (v === 'EDIT' || v === 'MDI') this.page = 'prog'; if (v === 'JOG' || v === 'REF') this.page = 'pos'; return; }
    if (k === 'single' || k === 'opt' || k === 'light') { this[k] = !this[k]; return; } if (k === 'cool') { this.cool = v ? v === '1' : !this.cool; return; } if (k === 'thread') { this.wire = v === '1'; return; }
    if (k === 'ovr') { this.ovr = v === '100' ? 100 : Math.max(0, Math.min(200, this.ovr + +v)); return; }
    if (k === 'spin') { if (this.run) return; if (!this.S) this.S = 500; this.spin = +v; return; }
    if (k === 'home') { this.goHome(); return; }
    if (k === 'jog') { if (this.run || this.hold) { this.msg = 'Program çalışırken elle hareket olmaz'; return; } if (this.mode !== 'JOG') this.mode = 'JOG'; this.jogging = v; return; }
    if (k === 'cur') { const n = this.lines.length; if (this.mode === 'EDIT' || (!this.run && !this.hold)) this.cur = Math.max(0, Math.min(n - 1, this.cur + +v)); return; }
    if (k === 'key') { if (this.mode !== 'EDIT' && this.mode !== 'MDI') { this.msg = 'Yazmak için EDIT ya da MDI seç'; return; } if (this.buf.length < 60) this.buf += v === 'SP' ? ' ' : v; return; }
    if (k === 'can') { this.buf = this.buf.slice(0, -1); return; }
    if (k === 'insert' || k === 'alter' || k === 'delete') {
      if (this.mode === 'MDI' && k === 'insert') { if (this.buf) { this.mdi = this.buf; this.buf = ''; this.msg = 'MDI hazır, START\u2019a bas'; } return; }
      if (this.mode !== 'EDIT') { this.msg = 'Önce EDIT'; return; } const L = this.text.split('\n'), c = this.cur; if (k !== 'delete' && !this.buf) return;
      if (k === 'insert') L.splice(c + 1, 0, this.buf); else if (k === 'alter') L[c] = this.buf; else L.splice(c, 1); this.load(L.join('\n')); this.cur = Math.max(0, Math.min(L.length - 1, k === 'insert' ? c + 1 : c)); this.buf = ''; this.edited?.(this.text); return;
    }
  }
  goHome() { if (this.run) return; this.mode = 'REF'; this.temp({ seg: [{ t: 'move', line: this.cur, from: { ...this.ax }, to: { ...this.cfg.home }, rapid: true, len: Math.hypot(...this.axes.map(a => this.cfg.home[a] - this.ax[a])) || .01, home: 1 }, { t: 'end', line: this.cur, quiet: 1 }] }); }
  temp(p) { this.save = { prog: this.prog, i: this.i, d: this.d }; this.prog = { ...p, lines: this.lines }; this.i = 0; this.d = 0; this.run = true; this.hold = false; }
  start() {
    if (this.est) return; if (this.hold) { this.hold = false; this.run = true; return; } if (this.run) return;
    if (this.mode === 'MDI') { if (!this.mdi) { this.msg = 'Komutu yaz, INPUT\u2019a bas'; return; } const p = compile(this.mdi, this.kind, this.opts()), cur = this.cur; p.seg.forEach(s => { s.line = cur; if (s.t === 'end') s.quiet = 1; }); this.temp(p); return; }
    this.mode = 'AUTO'; if (this.i === 0 && this.d === 0) { this.prog = compile(this.text, this.kind, this.opts()); if (this.kind === 'wire') { const h = this.cfg.home, n = Math.hypot(...this.axes.map(a => h[a] - this.ax[a])); if (n > 1e-6) this.prog.seg.unshift({ t: 'move', line: 0, from: { ...this.ax }, to: { ...h }, rapid: true, len: n, home: 1 }); } this.trail = []; this.cyc = 0; this.reset?.(); } this.run = true; if (this.page === 'alarm') this.page = 'prog';
  }
  lim(o) { const l = this.cfg.limit; for (const a in l) if (o[a] < l[a][0] - 1e-6 || o[a] > l[a][1] + 1e-6) return a + (o[a] < l[a][0] ? '-' : '+'); return ''; }
  tick(dt, scale) { // dt s
    this.t = (this.t || 0) + dt; if (!this.on) return false; let act = this.spin !== 0;
    if (this.jogging && !this.alarm) { const [a, s] = this.jogging, v = (this.cfg.jog || 1500) / 60 * (a === 'A' ? .5 : a === 'U' || a === 'V' ? .1 : 1) * Math.max(.05, this.ovr / 100) * [1, .3, .1, .02][this.mfr || 0], o = { ...this.ax }; o[a] += (s === '+' ? 1 : -1) * v * dt; const e = this.lim(o); if (e) { this.jogging = ''; this.msg = e + ' strok sonu'; } else { this.cut?.(this.ax, o, this); this.ax = o; } this.ver++; return true; }
    if (!this.run) { this.cutting = false; return act; } this.cyc += this.wait ? dt : dt * scale; let left = dt * scale, guard = 0;
    while (left > 0 && this.run && guard++ < 4000) {
      const s = this.prog.seg[this.i]; if (!s) { this.run = false; break; } if (s.t !== 'end' || !s.quiet) this.cur = s.line;
      if (s.t === 'move') {
        if (!s.rapid && this.kind !== 'wire' && !this.spin && !s.home) { this.err('İŞ MİLİ DURUYOR'); break; }
        const e = this.lim(s.to); if (e) { this.err(e + ' EKSENİ STROK DIŞI'); break; }
        const v = (s.rapid ? this.cfg.rapid * Math.min(1, Math.max(.05, this.ovr / 100)) : s.feed * this.ovr / 100) / 60; this.F = s.rapid ? this.cfg.rapid : Math.round(s.feed); if (s.rpm) this.S = Math.round(s.rpm); if (v <= 0) break;
        const go = Math.min(s.len - this.d, v * left, this.cfg.substep || 1.5), o = at(s, s.len ? Math.min(1, (this.d + go) / s.len) : 1); this.cut?.(this.ax, o, this, s); this.ax = o; this.d += go; left -= go / v; act = true; this.cutting = !s.rapid;
        if (this.d >= s.len - 1e-7) { this.ax = { ...s.to }; this.trail.length > 6000 || this.trail.push(s); this.next(); }
      } else if (s.t === 'tool') { if (!this.wait) { this.wait = 2.2; this.nextT = s.T; } const k = Math.min(this.wait, dt); this.wait -= k; left = 0; act = true; this.toolT = 1 - this.wait / 2.2; if (this.toolT > .5) this.T = s.T; if (this.wait <= 1e-6) { this.wait = 0; this.toolT = 0; this.T = s.T; this.next(); } }
      else if (s.t === 'dwell') { this.d += left; left = 0; if (this.d >= s.s) this.next(); act = true; }
      else if (s.t === 'alarm') { this.err(s.msg + '  (satır ' + (s.line + 1) + ')'); }
      else if (s.t === 'stop' || (s.t === 'opt' && this.opt)) { this.next(); this.run = false; this.hold = true; this.msg = s.t === 'stop' ? 'M00: program durdu, START ile devam' : 'M01: isteğe bağlı durma'; }
      else if (s.t === 'end') { this.run = false; this.spin = 0; if (this.save) { Object.assign(this, this.save); this.save = null; if (this.mdi) this.mdi = null; } else { this.cool = false; this.fill = false; this.count++; this.i = 0; this.d = 0; this.msg = 'Program bitti'; } }
      else { if (s.t === 'S') this.S = s.S; if (s.t === 'off') this.off = { ...s.off }; if (s.spin !== undefined) { this.spin = s.spin; } if (s.water !== undefined) this.cool = !!s.water; if (s.wire !== undefined) this.wire = !!s.wire; if (s.code === 'M78') this.fill = true; if (s.t === 'line') this.msg = ''; this.next(); }
    }
    this.ver++; return act || this.run;
  }
  next() { const a = this.prog.seg[this.i]; this.i++; this.d = 0; const b = this.prog.seg[this.i]; if (this.single && !this.save && b && b.t === 'line' && a.line !== b.line) { this.run = false; this.hold = true; this.msg = 'Tek satır: START ile sonraki satır'; } }
  prg(a) { return this.ax[a] - (this.off[a] || 0); }
  led(a) { const [k, v] = a.split(':'); return k === 'mode' ? this.mode === v : k === 'page' ? this.page === v : k === 'start' ? this.run : k === 'hold' ? this.hold : k === 'single' || k === 'opt' || k === 'light' ? this[k] : k === 'cool' ? (v ? this.cool === (v === '1') && v === '1' : this.cool) : k === 'spin' ? this.spin === +v && this.spin !== 0 : k === 'power' ? v === 'on' && this.on : k === 'estop' ? this.est : k === 'fill' ? (v === '1' ? !!this.fill : !this.fill) : k === 'thread' ? v === '1' && this.wire : k === 'jog' ? this.jogging === v : k === 'mfr' ? (this.mfr || 0) === +v : false; }
}
