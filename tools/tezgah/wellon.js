import { Part, mat as m, poly, rr, circ, warn, estop, roller, push, stopBtn } from './kit.js';
import { scrM80, keyM80, opM80 } from './panels.js';
import { millStock, millTools, buildTool, jet, lerp } from './sim.js';
// Wellon VMC 1160. Gövde 3300 × 2400 × 2800, tabla 1200 × 600, X1100 Y600 Z600, 24 takım kollu magazin, BT40
export function wellon() {
  const R = new Part('Wellon VMC 1160'), W = m.white;
  // Şase + talaş teknesi
  const f = R.part('Şase');
  f.ext(m.char, 'z', poly([[-1620, -1130], [1620, -1130], [1650, -1100], [1650, 900], [1620, 930], [-1620, 930], [-1650, 900], [-1650, -1100]]), 90, 430, 8, [rr(-1500, 1500, -1000, 800, 10)]);
  f.box(m.inox, -1500, 1500, -1000, 800, 120, 150, 2); for (const x of [-1480, -500, 500, 1480]) for (const y of [-1000, 820]) f.cyl(m.dsteel, 'z', [x, y, 0], 60, 22).cyl(m.dsteel, 'z', [x, y, 0], 26, 100);
  f.box(m.black, -520, 520, -1134, -1126, 150, 250, 3);
  f.ext(m.cast, 'x', poly([[-880, 90], [1080, 90], [1080, 520], [420, 520], [420, 470], [-820, 470], [-880, 380]]), -480, 480, 14);
  for (const x of [-330, 330]) f.box(m.cast, x - 70, x + 70, -800, 420, 460, 540, 5).box(m.steel, x - 28, x + 28, -790, 410, 540, 572, 3);
  f.cyl(m.steel, 'y', [0, -780, 545], 25, 1180);
  // Kolon
  const c = R.part('Kolon');
  c.ext(m.castL, 'z', poly([[-430, 420], [430, 420], [430, 620], [330, 1080], [-330, 1080], [-430, 620]]), 500, 2480, 16);
  for (const x of [-230, 230]) c.box(m.castL, x - 62, x + 62, 360, 430, 1000, 2480, 6).box(m.steel, x - 28, x + 28, 328, 362, 1010, 2470, 3).bolts('y', Array.from({ length: 16 }, (_, i) => [x, 326, 1060 + i * 90]), 8, m.oxide, 4);
  c.cyl(m.steel, 'z', [0, 375, 1050], 24, 1400); c.box(m.castL, -120, 120, 320, 560, 2470, 2520, 8).box(m.dark, -85, 85, 300, 470, 2520, 2760, 10).cyl(m.dark, 'z', [0, 385, 2470], 60, 60);
  c.box(m.inox, -330, 330, 300, 316, 640, 1040, 3).box(m.inox, -345, 345, 284, 300, 540, 860, 3); c.bolts('y', [-300, 300].flatMap(x => [560, 840].map(z => [x, 284, z])), 7, m.dsteel);
  // Kızak (Y) ve teleskopik saclar
  const s = R.part('Kızak');
  s.box(m.cast, -520, 520, -300, 300, 575, 730, 12); for (const y of [-190, 190]) s.box(m.steel, -560, 560, y - 26, y + 26, 730, 762, 3); s.cyl(m.steel, 'x', [-600, 0, 752], 22, 1200);
  s.box(m.inox, -470, 470, -560, -300, 600, 616, 2).box(m.inox, -500, 500, -780, -540, 580, 598, 2);
  // Tabla (X)
  const t = R.part('Tabla');
  const ts = []; for (let i = 0; i < 5; i++) { const y = -220 + i * 110; ts.push([y - 9, 900], [y - 9, 879], [y - 16, 879], [y - 16, 866], [y + 16, 866], [y + 16, 879], [y + 9, 879], [y + 9, 900]); }
  t.ext(m.ground, 'x', poly([[-300, 900], ...ts, [300, 900], [300, 820], [270, 780], [-270, 780], [-300, 820]]), -600, 600, 1.5);
  t.box(m.cast, -600, 600, -262, 262, 766, 800, 4); for (const q of [-1, 1]) { t.box(m.ground, q * 600 - (q < 0 ? 26 : 0), q * 600 + (q > 0 ? 26 : 0), -300, 300, 810, 880, 3); for (let i = 0; i < 4; i++) { const a = 626 + i * 95, b = 626 + (i + 1) * 95 + 12; t.box(m.inox, Math.min(q * a, q * b), Math.max(q * a, q * b), -290 - i * 5, 290 + i * 5, 640 - i * 6, 858 - i * 12, 2); } }
  for (let i = 0; i < 7; i++) t.bolts('y', [[-540 + i * 180, -300, 850]], 8);
  // Mengene ve parça
  const v = t.part('Mengene'); v.box(m.castL, -88, 88, -215, 215, 900, 962, 6).box(m.cast, -130, 130, -60, 60, 900, 925, 4).box(m.ground, -72, 72, -190, 190, 960, 975, 2).box(m.ground, -74, 74, -48, 48, 975, 988, 1);
  v.box(m.castL, -92, 92, 62, 150, 962, 1030, 6).box(m.ground, -90, 90, 50, 64, 975, 1032, 2).box(m.castL, -92, 92, -160, -64, 962, 1030, 8).box(m.ground, -90, 90, -64, -50, 975, 1032, 2).cyl(m.steel, 'y', [0, -260, 938], 16, 70).cyl(m.dsteel, 'y', [0, -275, 938], 24, 26, 6);
  // Kafa (Z)
  const h = R.part('Kafa');
  h.box(m.castL, -290, 290, 250, 350, 1270, 1900, 12).ext(m.castL, 'x', poly([[-190, 1310], [300, 1310], [300, 1860], [-190, 1760]]), -165, 165, 12);
  h.cyl(m.cast, 'z', [0, 0, 1230], 112, 100).rev(m.ground, 'z', [0, 0, 1160], [[0, 0], [46, 0], [64, 8], [68, 26], [92, 34], [96, 70], [0, 70]]); h.bolts('z', Array.from({ length: 8 }, (_, i) => [82 * Math.cos(i * .785), 82 * Math.sin(i * .785), 1191]), 6, m.oxide, 4);
  h.box(m.castL, -120, 120, -120, 120, 1750, 1890, 10).cyl(m.dark, 'z', [0, 0, 1885], 105, 330, 48, 8); for (let i = 0; i < 18; i++) { const a = i / 18 * 6.283; h.box(m.dark, 108 * Math.cos(a) - 6, 108 * Math.cos(a) + 6, 108 * Math.sin(a) - 6, 108 * Math.sin(a) + 6, 1910, 2160, 2); } h.cyl(m.black, 'z', [0, 0, 2210], 96, 60).box(m.dark, 90, 175, -50, 50, 2010, 2110, 8);
  // Eklemli soğutma hortumları
  for (const q of [-1, 1]) { const P = [[q * 104, -70, 1235], [q * 150, -90, 1195], [q * 165, -80, 1140], [q * 135, -60, 1090], [q * 88, -36, 1062]]; for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) { const k = j / 4, a = P[i], b = P[i + 1]; h.rev(m.bluehose, 'z', a.map((v, n) => v + (b[n] - v) * k - (n === 2 ? 8 : 0)), [[0, 0], [7, 0], [12, 5], [12, 11], [7, 16], [0, 16]], 14); } h.tube(m.orange, [P[4], [q * 62, -26, 1050]], 5, 4); h.cyl(m.brass, 'z', [q * 104, -70, 1225], 13, 16, 6); }
  const hc = h.part('Kafa kapağı', { cover: 1 });
  hc.box(W, -205, 205, -225, 250, 1300, 2240, 12); hc.box(m.dark, -207, 207, -205, 225, 1286, 1304, 4); warn(hc, -45, -226.5, 1430, 90, 80); warn(hc, 90, -226.5, 1360, 70, 45); hc.box(m.dark, -60, 60, -230, -222, 1900, 2120, 6); hc.louvY(m.black, -50, 50, -231, 1910, 2110, 12); hc.bolts('y', [-190, 190].flatMap(x => [1330, 1800, 2215].map(z => [x, -226, z])), 6, m.dsteel);
  // İş mili + tutucu + takım
  const sp = h.part('İş mili');
  sp.rev(m.dsteel, 'z', [0, 0, 1072], [[0, 0], [20, 0], [25, 5], [25, 30], [22, 34], [22, 58], [31.5, 60], [31.5, 67], [27, 70], [27, 75], [31.5, 78], [31.5, 86], [22, 88], [0, 88]]); sp.box(m.oxide, -33, 33, -8, 8, 1140, 1162, 2);

  // Takım magazini: 24 cep, ekseni X
  const g = R.part('Takım magazini');
  g.box(m.cast, -640, -420, 420, 620, 1500, 2050, 10).box(m.cast, -520, -330, 250, 480, 1560, 1700, 10);
  const mg = g.part('Disk', { at: [-600, 230, 1860] });
  mg.rev(m.dark, 'x', [-150, 0, 0], [[0, 0], [300, 0], [310, 10], [310, 60], [120, 70], [0, 70]], 64); mg.rev(W, 'x', [-162, 0, 0], [[0, 0], [215, 0], [225, 12], [0, 14]], 64); mg.cyl(m.red, 'x', [-168, 0, 0], 60, 8);
  for (let i = 0; i < 24; i++) { const a = i / 24 * 6.283, y = 335 * Math.cos(a), z = 335 * Math.sin(a); mg.rev(m.black, 'x', [-170, y, z], [[22, 14], [22, 0], [36, 0], [39, 6], [39, 95], [0, 95]], 24); if (i % 3) mg.rev(i % 2 ? m.dsteel : m.steel, 'x', [-250, y, z], [[0, 0], [8 + i % 5 * 2, 0], [8 + i % 5 * 2, 45], [24, 47], [30, 60], [30, 82], [0, 82]], 20); }
  const mc = g.part('Magazin kapağı', { cover: 1 }), ar = []; for (let i = 0; i <= 40; i++) { const a = -.95 + i / 40 * (Math.PI + 1.9); ar.push([230 + 400 * Math.cos(a), 1860 + 400 * Math.sin(a)]); }
  mc.ext(W, 'x', poly(ar), -790, -420, 8); mc.ext(m.dark, 'x', rr(120, 300, 1900, 2060, 12), -794, -788, 2);
  g.ext(m.dsteel, 'z', poly([[-310, 60], [-250, 35], [-185, 60], [-120, 60], [-60, 35], [0, 60], [0, 95], [-60, 120], [-120, 105], [-190, 105], [-250, 120], [-310, 95]].map(([x, y]) => [x - 60, y + 60])), 1190, 1212, 3).cyl(m.steel, 'z', [-215, 142, 1200], 34, 340);
  // Kabin: Wellon'un kendi VMC 1160 fotoğrafına göre
  const k = R.part('Kabin', { cover: 1 }), sh = (y, z, r, dy, w) => { const P = [[y, w]], o = 10; for (let i = 0; i <= o; i++) { const t = i / o * Math.PI / 2; P.push([y + r - r * Math.cos(t), z - r + r * Math.sin(t)]); } P.push([y + dy, z], [y + dy, z - 34]); for (let i = o; i >= 0; i--) { const t = i / o * Math.PI / 2, q = r - 34; P.push([y + r - q * Math.cos(t), z - r + q * Math.sin(t)]); } P.push([y + 34, w]); return poly(P); };
  for (const [x0, x1] of [[-1600, -640], [640, 1600]]) k.ext(W, 'x', sh(-1100, 2330, 110, 420, 905), x0, x1, 4);
  k.box(W, -1600, -1562, -1075, 900, 430, 2225, 8).box(W, 1562, 1600, -1075, 900, 430, 2225, 8).box(W, -1600, -440, 862, 900, 430, 2320, 6).box(W, 440, 1600, 862, 900, 430, 2320, 6);
  for (const q of [-1, 1]) k.box(W, Math.min(q * 1562, q * 1600), Math.max(q * 1562, q * 1600), -700, 900, 2200, 2330, 6).box(W, Math.min(q * 1562, q * 1600), Math.max(q * 1562, q * 1600), -1000, -690, 2200, 2310, 6);
  k.ext(W, 'x', poly([[-1062, 872], [-1100, 872], [-1185, 560], [-1185, 432], [-1062, 432]]), -1600, 1600, 5).box(m.black, -1602, 1602, -1108, -1062, 868, 908, 3);
  k.box(m.lgrey, -640, 640, -1112, -1066, 850, 884, 3);
  for (const q of [-1, 1]) { // yan kapak ve pencereler
    const a = q * 1602; k.ext(W, 'x', rr(-520, 360, 960, 2080, 14), a - 7, a + 7, 3); k.box(m.black, a - 3, a + 3, -528, 368, 952, 2088, 2);
    for (const y of [-430, 10]) k.ext(m.dark, 'x', rr(y, y + 250, 1180, 1960, 20), a - 9, a + 9, 2, [rr(y + 16, y + 234, 1196, 1944, 14)]).box(m.smoke, a - 2, a + 2, y + 10, y + 240, 1190, 1950, 0);
    k.box(m.black, Math.min(a, a + q * 26), Math.max(a, a + q * 26), 318, 342, 1480, 1600, 4); k.louvX(m.dsteel, a, 480, 760, 1250, 1950, 22);
  }
  k.text('VMC1160', 0, 0, 0, 190, { style: 'italic', w: 900, c: '#c8171e', wrap: { at: [-1180, -1101.8, 2080], rot: [0, Math.PI / 2, 0] } }).text('VERTICAL MACHINING CENTER', 0, 0, 0, 52, { style: 'italic', w: 700, c: '#c8171e', wrap: { at: [-1270, -1101.8, 1940], rot: [0, Math.PI / 2, 0] } });
  k.text('WELLON', 1040, -1101.8, 2060, 100, { style: 'italic', w: 900, c: '#c8171e' }).box(m.red, 1040, 1500, -1103, -1099, 2186, 2194, .5).box(m.red, 1040, 1500, -1103, -1099, 2048, 2056, .5);
  k.face((c, w, H) => { const g = c.createLinearGradient(0, 0, 0, H); g.addColorStop(0, '#12236e'); g.addColorStop(.5, '#27b8ec'); g.addColorStop(1, '#12236e'); c.fillStyle = g; c.beginPath(); c.moveTo(0, H * .06); c.lineTo(w, 0); c.lineTo(w, H); c.lineTo(0, H * .94); c.fill(); c.fillStyle = 'rgba(8,14,50,.55)'; for (let i = 0; i < 90; i++) for (let j = 0; j < 7; j++) { c.beginPath(); c.arc((j + (i % 2) / 2) * w / 7, i * H / 90, w / 24, 0, 7); c.fill(); } }, -1575, -1500, -1101.8, 1130, 2120, { q: 2 });
  for (const x of [-1100, 1100]) k.box(m.lamp, x - 220, x + 220, 820, 850, 2230, 2260, 4);
  const rf = R.part('Tavan', { cover: 1, noShadow: 1 });
  rf.box(W, -1598, 1598, -690, 898, 2298, 2328, 6).ext(W, 'x', poly([[-250, 2326], [-120, 2440], [760, 2440], [860, 2326]]), -1180, -300, 8).box(W, -300, 300, -270, 1000, 2320, 2800, 14).box(W, -480, -290, 420, 980, 2320, 2640, 12);
  // Kapılar: tavana kıvrılan siyah kanatlar
  for (const q of [-1, 1]) {
    const d = R.part('Kapı', { cover: 1, slide: [q * 640, 0, 0] }), a = q < 0 ? -700 : 3, b = q < 0 ? -3 : 700, o = q < 0 ? -700 : 700, i = q * 95, z0 = 760;
    const S = poly(q < 0 ? [[a, z0 + 70], [a + 70, z0], [b, z0], [b, 2245], [a, 2245]] : [[a, z0], [b - 70, z0], [b, z0 + 70], [b, 2245], [a, 2245]]), win = [[i, 1075], [o - q * 95, 1160], [o - q * 95, 2060], [i, 2060]];
    d.ext(m.char, 'y', S, -1170, -1136, 4, [poly(q < 0 ? win.slice().reverse() : win)]).ext(m.char, 'x', sh(-1170, 2385, 140, 470, 2243), a, b, 3);
    d.ext(m.smoke, 'y', poly(win), -1152, -1148, 0).box(m.black, o - q * 6 - 6, o - q * 6 + 6, -1138, -1102, 840, 2240, 2);
    d.tube(m.steel, [[q * 50, -1172, 1050], [q * 44, -1212, 1120], [q * 34, -1232, 1500], [q * 44, -1212, 1900], [q * 50, -1172, 1970]], 15, 50); for (const z of [1290, 1730]) d.cyl(m.steel, 'y', [q * 38, -1226, z], 8, 60);
  }
  // Tavan arkası, elektrik panosu, talaş arabası, soğutma tankı
  const b = R.part('Elektrik panosu', { cover: 1 }); b.box(W, -620, 620, 1090, 1270, 640, 2300, 10); for (const x of [-310, 310]) { b.box(W, x - 295, x + 295, 1262, 1276, 670, 2270, 4); b.louvY(m.dark, x - 180, x + 180, 1277, 800, 1000, 10); b.louvY(m.dark, x - 180, x + 180, 1277, 1950, 2150, 10); } b.box(m.black, -40, -15, 1270, 1288, 1400, 1560, 4);
  const w = R.part('Soğutma'); w.box(m.char, 1000, 1640, 900, 1270, 60, 430, 8).cyl(m.castL, 'z', [1200, 1080, 430], 70, 260).cyl(m.castL, 'z', [1430, 1080, 430], 70, 260).tube(m.cable, [[1200, 1080, 690], [1150, 1100, 1000], [900, 1100, 1300], [620, 1080, 1500]], 22);
  // M80 kumanda: alttan döner kollu
  const ka = R.part('Kumanda kolu', { cover: 1 });
  ka.box(m.lgrey, 1290, 1400, -1200, -1150, 640, 860, 8).tube(m.lgrey, [[1345, -1190, 760], [1345, -1300, 700], [1400, -1420, 660], [1520, -1500, 650]], 38, 40).cyl(m.dsteel, 'z', [1520, -1500, 580], 62, 150).tube(m.lgrey, [[1540, -1500, 650], [1660, -1500, 650], [1720, -1490, 690], [1735, -1480, 800], [1735, -1470, 1120]], 40, 50);
  const p = R.part('M80 kumanda', { cover: 1, at: [1735, -1470, 1540], rot: [0, 0, -.12] });
  p.ext(m.lgrey, 'x', poly([[-70, 420], [70, 420], [70, -400], [-60, -430], [-250, -390], [-262, -330], [-90, -160], [-70, -122]]), -270, 270, 12).box(m.dsteel, -245, 245, -78, -66, -100, 395, 5);
  p.box(m.black, -232, 232, -82, -70, 46, 400, 5); p.live(scrM80, -214, 214, -82.6, 62, 383, { q: 3.2, glow: 1, screen: 1 }); p.text('M80', 180, -82.8, 386, 9, { c: '#ddd', w: 700 }).text('MITSUBISHI ELECTRIC', -212, -82.8, 386, 8, { c: '#ddd', w: 700 }); for (let i = 0; i < 11; i++) p.box(m.dsteel, -200 + i * 37, -176 + i * 37, -84, -80, 50, 57, 1);
  p.live(keyM80, -225, 225, -79.6, -108, 42, { q: 3.4 }); for (const x of [-240, 240]) for (const z of [-90, 150, 385]) p.bolts('y', [[x, -72, z]], 6, m.dsteel);
  const pk = p.part('Tuş takımı', { at: [0, -178, -241], rot: [-.762, 0, 0] });
  pk.box(m.char, -240, 240, -6, 6, -100, 100, 4).live(opM80, -234, 234, -6.8, -95, 95, { q: 3.6 }); stopBtn(pk, -196, -7, 50, 19); pk.btn('start', [-201, -7, -58], b => b.cyl(m.steel, 'y', [0, -4, 0], 17, 4).cyl(m.green, 'y', [0, -12, 0], 13, 10)); pk.btn('hold', [-140, -7, -58], b => b.cyl(m.steel, 'y', [0, -4, 0], 17, 4).cyl(m.red, 'y', [0, -12, 0], 13, 10)); push(p, 'power:on', 222, -72, 408, 22, 14, m.green, 'I'); push(p, 'power:off', 192, -72, 408, 22, 14, m.red, 'O');
  p.cyl(m.steel, 'x', [-240, -285, -352], 9, 480);
  const l = R.part('Işıklı kule', { cover: 1 }); l.cyl(m.steel, 'z', [1380, -200, 2328], 10, 162); const tw = [0x2fd45a, 0xffc21a, 0xff2a1a].map((c, i) => { const q = m.green.clone(); q.color.set(c); q.emissive.set(c); q.emissiveIntensity = 0; l.cyl(q, 'z', [1380, -200, 2490 + i * 58], 28, 56); return q; });
  // Talaş konveyörü (solda)
  const cv = R.part('Talaş konveyörü');
  cv.ext(m.char, 'y', poly([[-1500, 110], [-1640, 110], [-1960, 760], [-2010, 790], [-2060, 760], [-2400, 760], [-2400, 1010], [-1960, 1010], [-1860, 960], [-1590, 420], [-1500, 420]].reverse()), -880, -430, 8).box(m.dark, -2230, -2080, -520, -410, 1010, 1130, 8).cyl(m.dsteel, 'y', [-2150, -410, 900], 60, 150);
  for (const y of [-840, -470]) cv.box(m.char, -2080, -2040, y - 20, y + 20, 90, 790, 3).cyl(m.black, 'y', [-2060, y - 16, 48], 46, 32);
  const st = millStock(t, 1052); st.vise.push(v);
  cv.ext(m.char, 'y', poly([[-2560, 60], [-2140, 60], [-2080, 520], [-2110, 520], [-2165, 90], [-2535, 90], [-2620, 820], [-2650, 820]].reverse()), -900, -410, 5).box(m.char, -2600, -2095, -905, -890, 90, 500, 4).box(m.char, -2600, -2095, -420, -405, 90, 500, 4); for (const x of [-2480, -2200]) for (const y of [-860, -450]) cv.cyl(m.black, 'y', [x, y - 14, 34], 32, 28); cv.tube(m.dsteel, [[-2640, -880, 800], [-2700, -880, 850], [-2700, -430, 850], [-2640, -430, 800]], 13, 30);
  R.done();
  const DEF = { 45: { d: 50, kind: 'face', name: 'D50 ALIN FREZESI' }, 2: { d: 10, kind: 'flat', name: 'D10 DUZ PARMAK' }, 6: { d: 8.5, kind: 'drill', name: 'D8.5 MATKAP' } }, HOME = 380; let tl = DEF, cur = -1, tp; const tool = n => tl[n] || { d: 10, kind: 'flat' };
  let hz = 0; const su = jet(R, [() => [[-66, -30, 1062 + hz], [0, 0, 1040 + hz]], () => [[66, -30, 1062 + hz], [0, 0, 1040 + hz]]]);
  const sim = {
    prepare(cnc) { tl = millTools(cnc.text, DEF); cnc.cfg.tools = Object.entries(tl).map(([n, q]) => [+n, `T${n}  H${n}  ${q.name || 'D' + q.d}`]); cur = -1; st.prepare(cnc); }, reset() { st.reset(); },
    cut(f, q, cnc) { const T = tool(cnc.T); if (cnc.T) st.cut(f, q, T.d / 2, T.kind === 'ball', T.kind === 'drill'); },
    apply(cnc, dt) {
      const a = cnc.ax, k = cnc.toolT || 0; s.g.position.y = -a.Y; t.g.position.set(-a.X, -a.Y, 0); hz = 22 + lerp(a.Z, HOME, k ? Math.min(1, Math.sin(k * Math.PI) * 1.6) : 0); h.g.position.z = hz; if (cnc.spin && cnc.on && !k) sp.g.rotation.z -= cnc.spin * Math.min(1.1, cnc.S / 60 * 6.283 * dt); if (k) mg.g.rotation.x += dt * 1.2; if (cnc.T !== cur) { if (tp) sp.g.remove(tp.g); cur = cnc.T; tp = cur ? buildTool(sp, tool(cur), 1030) : null; }
      su(cnc.cool && cnc.on); tw.forEach((q, i) => q.emissiveIntensity = cnc.on && (i === 0 ? cnc.run : i === 1 ? !cnc.run && !cnc.alarm : cnc.alarm) ? 1.6 : 0); st.flush();
    },
  };
  return {
    root: R, w: 3300, center: [-330, -150, 1330], dir: [-.55, -1, .32], close: { at: [0, 0, 1090], d: 1150, dir: [.3, -1, .62] }, panel: { at: [1745, -1560, 1530], d: 1650, dir: [-.12, -.99, .32] }, lamp: [0, -350, 1750], sim,
    cfg: { kind: 'mill', home: { X: 0, Y: 0, Z: HOME, A: 0 }, rapid: 24000, smax: 10000, jog: 3000, limit: { X: [-550, 550], Y: [-300, 300], Z: [-220, HOME] }, mz: { Z: HOME }, tool: 0, tools: [] },
  };
}
