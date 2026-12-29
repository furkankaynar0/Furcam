// Programın kumandaları: durum FurCam simülasyonundan gelir, elle hareket ve MDI burada yürür.
// Paketleme (sonuç resources/tezgah/kumanda.js):
//   npx esbuild kumanda.js --bundle --format=iife --target=es2016 --charset=utf8 --outfile=../../resources/tezgah/kumanda.js
import { Cnc, compile } from './cnc.js';
import { scrM80, scrFanuc, softFanuc, mdiFanuc, opFanuc, keyM80, opM80, scrLn2w, keyLn2w, padSodick, remSodick, scrFx, fnFx, keyFx, handFx } from './panels.js';
const Panel = { scrM80, scrFanuc, softFanuc, mdiFanuc, opFanuc, keyM80, opM80, scrLn2w, keyLn2w, padSodick, remSodick, scrFx, fnFx, keyFx, handFx };

// Program motorunda (QJSEngine) olmayanlar
if (!Array.prototype.at) Array.prototype.at = function (i) { return this[i < 0 ? this.length + i : i]; };
if (!String.prototype.matchAll) String.prototype.matchAll = function (re) { const o = []; let m; const r = new RegExp(re.source, 'g'); while ((m = r.exec(this))) o.push(m); return o; };

class Host extends Cnc {
  constructor(cfg, emit) { super(cfg); this.emit = emit; this.prog = { seg: [] }; this.lines = ['']; this.text = ''; this.name = '0001'; this.path = []; this.bounds = [-10, -10, 10, 10]; this.manual = false; this.at = 0; }
  // seg: [hızlı mı, yatay0, dikey0, yatay1, dikey1] sayılarının düz listesi
  program(text, name, seg) {
    this.text = text; this.lines = text.replace(/\r/g, '').split('\n'); this.name = name; const [p, q] = this.kind === 'lathe' ? ['Z', 'X'] : ['X', 'Y'], L = []; for (let i = 0; i + 4 < seg.length; i += 5) L.push({ t: 'move', rapid: !!seg[i], len: 1, from: { [p]: seg[i + 1], [q]: seg[i + 2] }, to: { [p]: seg[i + 3], [q]: seg[i + 4] } });
    this.path = L; this.prog = { seg: L }; this.bounds = this.box(); this.save = null; this.cur = 0; this.at = 0; this.manual = false; this.mdi = null; this.ver++;
  }
  // Simülasyonun o anki yeri; elle hareket varsa biter
  sync(o) { if (this.manual) { this.manual = false; this.jogging = ''; if (this.save) { this.prog = this.save.prog; this.save = null; } } for (const k in o) this[k] = o[k]; this.i = this.at; this.d = o.part || 0; this.ver++; }
  play(run) { if (this.save) return; if (run) { this.manual = false; this.mode = 'AUTO'; if (this.page === 'alarm') this.page = 'prog'; this.msg = ''; this.hold = false; } else if (this.run) this.hold = true; if (this.run !== run) { this.run = run; this.ver++; } }
  press(a) {
    const [k, v] = a.split(':');
    if (k === 'door') { if (this.on) this.emit('door'); return; }
    if (k === 'estop' || (k === 'power' && this.on && v !== 'on')) { this.emit('hold'); this.stopTemp(); return super.press(a); }
    if (!this.on) return super.press(a);
    if (k === 'reset') { if (this.est) return; this.ver++; this.stopTemp(); this.alarm = this.buf = this.msg = ''; this.mdi = null; this.hold = this.run = false; this.spin = 0; this.cool = false; if (this.page === 'alarm') this.page = 'pos'; this.emit('reset'); return; }
    if (k === 'hold' && !this.save) { if (this.run) this.emit('hold'); return; }
    if (this.alarm) return super.press(a);
    if (k === 'jog') { this.ver++; if (this.run) { this.msg = 'Program çalışırken elle hareket olmaz'; return; } this.mode = 'JOG'; this.hold = false; this.manual = true; this.jogging = v; this.msg = 'Elle hareket: malzeme kesilmez, START program yerine döner'; return; }
    if (k === 'home') { if (!this.run) { this.hold = false; this.manual = true; } return super.press(a); }
    if ((k === 'insert' || k === 'alter' || k === 'delete') && this.mode === 'EDIT') { this.ver++; this.buf = ''; this.msg = 'Program FurCam işlemlerinden değiştirilir'; return; }
    if (k === 'cur' && this.hold) { this.ver++; this.cur = Math.max(0, Math.min(this.lines.length - 1, this.cur + +v)); return; }
    super.press(a);
  }
  stopTemp() { if (this.save) { this.prog = this.save.prog; this.save = null; this.run = false; } this.jogging = ''; }
  start() {
    if (this.est || this.run) return; if (this.mode !== 'MDI' || this.hold) { this.hold = false; this.emit('start'); return; } if (!this.mdi) { this.msg = 'Komutu yaz, INPUT’a bas'; return; }
    const p = compile(this.mdi, this.kind, { ...this.opts(), start: { ...this.ax } }), cur = this.cur; if (p.seg.some(s => s.t === 'tool')) { this.mdi = null; this.msg = 'Takım burada değişmez, işlemden gelir'; return; }
    p.seg.forEach(s => { s.line = cur; if (s.t === 'end') s.quiet = 1; }); this.manual = true; this.temp(p);
  }
  tick(dt) { if (!this.on || !(this.jogging || this.save)) return false; const m = super.tick(dt, 1); if (this.alarm) this.stopTemp(); return m; }
  draw(fn, c, W, H) { if (this.page === 'graph' && !this.save) this.trail = this.path.slice(0, this.at); const r = []; Panel[fn](c, W, H, this, (x, y, w, h, a) => { if (a) r.push(x, y, w, h, a); }); return r; }
  sig() { return [this.flash, this.mode, this.page, this.run, this.hold, this.single, this.opt, this.light, this.cool, this.spin, this.wire, this.jogging, this.alarm, this.on, this.ovr, this.T, this.fill, this.mfr, this.cutting].join(); }
}

// Tuval: çizim çağrılarını programın QPainter'ına geçirir
class Pen {
  constructor(q) { this.q = q; this.fillStyle = '#000'; this.strokeStyle = '#000'; this.lineWidth = 1; this.font = '400 10px Arial'; this.textAlign = 'left'; this.textBaseline = 'alphabetic'; }
  save() { this.q.save(); } restore() { this.q.restore(); }
  beginPath() { this.q.beginPath(); } closePath() { this.q.closePath(); } moveTo(x, y) { this.q.moveTo(x, y); } lineTo(x, y) { this.q.lineTo(x, y); } rect(x, y, w, h) { this.q.rect(x, y, w, h); }
  roundRect(x, y, w, h, r) { this.q.roundRect(x, y, w, h, r); } arc(x, y, r, a, b, ccw) { this.q.arc(x, y, r, a, b, !!ccw); } clip() { this.q.clip(); }
  createRadialGradient(x0, y0, r0, x1, y1, r1) { return { x0, y0, x1, y1, r1, s: [], addColorStop(t, c) { this.s.push(t, c); } }; }
  fill() { const f = this.fillStyle; typeof f === 'string' ? this.q.fill(f) : this.q.fillRadial(f.x0, f.y0, f.x1, f.y1, f.r1, f.s); }
  stroke() { this.q.stroke(this.strokeStyle, this.lineWidth); } fillRect(x, y, w, h) { this.q.fillRect(x, y, w, h, this.fillStyle); } strokeRect(x, y, w, h) { this.q.strokeRect(x, y, w, h, this.strokeStyle, this.lineWidth); }
  fillText(s, x, y, m) { this.q.text(String(s), x, y, m || 0, this.font, this.textAlign, this.fillStyle); }
}
Object.assign(Tezgah, { create: (cfg, out) => new Host(cfg, c => out.send(c)), pen: q => new Pen(q) }); // Tezgah: programın verdiği boş nesne
