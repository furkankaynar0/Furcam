import { Part, mat as m, poly, rr, circ, warn, estop, roller, push, stopBtn } from './kit.js';
import { scrM80, keyM80, opM80 } from './panels.js';
import { millStock, millTools, buildTool, jet, lerp } from './sim.js';
// Wellon VMC 1160. Gövde 3300 × 2400 × 2800, tabla 1200 × 600, X1100 Y600 Z600, 24 takım kollu magazin, BT40
export function wellon() {
  const R = new Part('Wellon VMC 1160'), W = m.white;
  // Wellon yazısı: üstünde ve altında çizgi
  const logo = (q, x0, x1, y, z0, z1, o = {}) => q.face((c, w, H) => { if (o.bg) { c.fillStyle = o.bg; c.fillRect(0, 0, w, H); } c.fillStyle = '#c8171e'; c.font = `italic 900 ${H * .62}px Arial, "Liberation Sans", sans-serif`; c.textAlign = 'center'; c.textBaseline = 'middle'; c.fillText('WELLON', w / 2, H * .53, w * .86); c.fillRect(w * .1, H * .08, w * .84, H * .07); c.fillRect(w * .06, H * .87, w * .84, H * .07); }, x0, x1, y, z0, z1, { q: 4, ...o });
  const lines = (c, x, y, w, h, n, col = '#555') => { c.fillStyle = col; for (let i = 0; i < n; i++) c.fillRect(x, y + h * i / n, w * (i % 4 === 3 ? .6 : .96), h / n * .42); };
  const LS = [0, 0, -Math.PI / 2], RS = [0, 0, Math.PI / 2];  // yüzü sola / sağa çevirir
  // Şase + talaş teknesi
  const f = R.part('Şase');
  f.ext(m.black, 'z', poly([[-1470, -1075], [1470, -1075], [1560, -980], [1560, 1150], [-1560, 1150], [-1560, -980]]), 90, 432, 6, [rr(-1500, 1500, -960, 800, 10)]);
  f.box(m.inox, -1500, 1500, -960, 800, 120, 150, 2); for (const x of [-1480, -500, 500, 1480]) for (const y of [-940, 1080]) f.cyl(m.dsteel, 'z', [x, y, 0], 60, 22).cyl(m.dsteel, 'z', [x, y, 0], 26, 100);
  f.ext(m.cast, 'x', poly([[-880, 90], [1140, 90], [1140, 520], [680, 520], [680, 470], [-820, 470], [-880, 380]]), -480, 480, 14);
  for (const x of [-330, 330]) f.box(m.cast, x - 70, x + 70, -800, 660, 460, 540, 5).box(m.steel, x - 28, x + 28, -790, 650, 540, 572, 3);
  f.cyl(m.steel, 'y', [0, -780, 545], 25, 1330);
  // Eğik paslanmaz talaş sacları
  for (const q of [-1, 1]) f.ext(m.inox, 'y', poly(q < 0 ? [[-1555, 560], [-1555, 552], [-500, 300], [-500, 308]] : [[500, 308], [500, 300], [1555, 552], [1555, 560]]), -960, 640, 1);
  // Kolon: tabla arkaya tam gelince de önünde kalır
  const c = R.part('Kolon');
  c.ext(m.castL, 'z', poly([[-430, 740], [430, 740], [430, 900], [330, 1140], [-330, 1140], [-430, 900]]), 500, 2480, 16);
  for (const x of [-230, 230]) c.box(m.castL, x - 62, x + 62, 690, 750, 1000, 2480, 6).box(m.steel, x - 28, x + 28, 658, 692, 1010, 2470, 3).bolts('y', Array.from({ length: 16 }, (_, i) => [x, 656, 1060 + i * 90]), 8, m.oxide, 4);
  c.cyl(m.steel, 'z', [0, 705, 1050], 24, 1400); c.box(m.castL, -120, 120, 660, 880, 2470, 2520, 8).box(m.dark, -85, 85, 680, 820, 2520, 2700, 10).cyl(m.dark, 'z', [0, 715, 2470], 60, 60);
  for (let i = 0; i < 4; i++) c.box(m.inox, -262 + i * 6, 262 - i * 6, 632 + i * 5, 636 + i * 5, 600 + i * 130, 742 + i * 130, 1);
  // Denge silindiri ve hortumu
  c.cyl(m.steel, 'z', [-330, 860, 2330], 34, 620).cyl(m.dsteel, 'z', [-330, 860, 2660], 37, 14).cyl(m.dsteel, 'z', [-560, 900, 2330], 24, 150).cyl(m.steel, 'x', [-600, 900, 2420], 14, 60).tube(m.cable, [[-560, 900, 2480], [-560, 900, 2640], [-470, 880, 2790], [-385, 864, 2760], [-352, 860, 2690]], 11);
  // Kızak (Y) ve teleskopik saclar
  const s = R.part('Kızak');
  s.box(m.cast, -520, 520, -300, 300, 575, 730, 12); for (const y of [-190, 190]) s.box(m.steel, -560, 560, y - 26, y + 26, 730, 762, 3); s.cyl(m.steel, 'x', [-600, 0, 740], 18, 1200);
  s.ext(m.inox, 'x', poly([[-300, 700], [-300, 692], [-690, 612], [-690, 620]]), -500, 500, 1).box(m.inox, -520, 520, 296, 312, 580, 700, 2);
  for (const q of [-1, 1]) { const X = (a, b) => [Math.min(q * a, q * b), Math.max(q * a, q * b)]; s.box(m.inox, ...X(566, 1050), -288, 288, 690, 756, 2).box(m.inox, ...X(1040, 1535), -280, 280, 684, 744, 2); }
  // Tabla (X)
  const t = R.part('Tabla');
  const ts = []; for (let i = 0; i < 5; i++) { const y = -220 + i * 110; ts.push([y - 9, 900], [y - 9, 879], [y - 16, 879], [y - 16, 866], [y + 16, 866], [y + 16, 879], [y + 9, 879], [y + 9, 900]); }
  t.ext(m.ground, 'x', poly([[-298, 900], ...ts, [298, 900], [298, 820], [270, 780], [-270, 780], [-298, 820]]), -600, 600, 1.5);
  t.box(m.cast, -600, 600, -262, 262, 766, 800, 4).box(m.inox, -600, 600, -302, -297, 770, 888, 1);
  for (const q of [-1, 1]) { const X = (a, b) => [Math.min(q * a, q * b), Math.max(q * a, q * b)]; t.box(m.inox, ...X(598, 606), -298, 298, 770, 890, 1).box(m.inox, ...X(604, 800), -294, 294, 772, 846, 2).box(m.inox, ...X(790, 975), -288, 288, 768, 836, 2).box(m.dsteel, ...X(604, 616), -290, 290, 844, 862, 1); }
  t.bolts('y', [-560, -290, 0, 290, 560].map(x => [x, -302, 872]), 7, m.steel, 4).bolts('x', [[606, -270, 868], [606, -270, 800], [606, 270, 868]], 7, m.steel, 4); t.box(m.inox, -30, 30, -308, -302, 800, 830, 2);
  // Mengene ve parça
  const v = t.part('Mengene'); v.box(m.castL, -88, 88, -215, 215, 900, 962, 6).box(m.cast, -130, 130, -60, 60, 900, 925, 4).box(m.ground, -72, 72, -190, 190, 960, 975, 2).box(m.ground, -74, 74, -48, 48, 975, 988, 1);
  v.box(m.castL, -92, 92, 62, 150, 962, 1030, 6).box(m.ground, -90, 90, 50, 64, 975, 1032, 2).box(m.castL, -92, 92, -160, -64, 962, 1030, 8).box(m.ground, -90, 90, -64, -50, 975, 1032, 2).cyl(m.steel, 'y', [0, -260, 938], 16, 70).cyl(m.dsteel, 'y', [0, -275, 938], 24, 26, 6);
  // 4. eksen divizörü: tablanın sağında, aynası sola bakar
  const dv = R.part('Divizör'), dy = 60, dz = 1070;
  dv.rev(m.ground, 'x', [352, dy, dz], [[26, 14], [26, 0], [118, 0], [122, 4], [122, 74], [104, 78], [104, 92], [26, 92]], 56); dv.cyl(m.black, 'x', [364, dy, dz], 26, 6);
  for (let i = 0; i < 3; i++) { const a = Math.PI / 2 + i * 2.0944, C = Math.cos(a), S = Math.sin(a); for (let n = 0; n < 4; n++) { const r = 40 + n * 20, e = 15; dv.box(n % 2 ? m.dsteel : m.oxide, 338 + n * 4, 354, dy + C * r - e, dy + C * r + e, dz + S * r - e, dz + S * r + e, 2); } const b = a + 1.047; dv.cyl(m.black, 'x', [351, dy + Math.cos(b) * 88, dz + Math.sin(b) * 88], 9, 3); }
  dv.box(m.castL, 442, 520, dy - 150, dy + 150, 901, 1215, 10).box(m.castL, 430, 536, dy - 185, dy + 185, 901, 925, 4).box(W, 520, 650, dy - 215, dy + 120, 912, 1190, 8).box(W, 520, 634, dy - 222, dy - 214, 925, 1175, 2).bolts('y', [530, 624].flatMap(x => [940, 1160].map(z => [x, dy - 222, z])), 6, m.dsteel, 4);
  for (const y of [dy - 90, dy + 90]) dv.cyl(m.steel, 'z', [482, y, 1213], 8, 14).tube(m.steel, [[482, y - 13, 1230], [482, y - 9, 1246], [482, y, 1252], [482, y + 9, 1246], [482, y + 13, 1230]], 4, 20);
  for (const y of [dy - 170, dy + 170]) dv.box(m.dsteel, 425, 470, y - 18, y + 18, 925, 943, 3).cyl(m.dsteel, 'z', [448, y, 943], 12, 12, 6);
  // Kafa (Z)
  const h = R.part('Kafa');
  h.box(m.castL, -290, 290, 575, 632, 1270, 1900, 12).ext(m.castL, 'x', poly([[-190, 1310], [580, 1310], [580, 1860], [-190, 1760]]), -165, 165, 12); for (const x of [-230, 230]) for (const z of [1330, 1740]) h.box(m.cast, x - 48, x + 48, 628, 652, z, z + 130, 4);
  for (let i = 0; i < 4; i++) h.box(m.inox, -250 + i * 6, 250 - i * 6, 606 + i * 4, 609 + i * 4, 1130 - i * 145, 1290 - i * 145, 1);
  h.cyl(m.ground, 'z', [0, 0, 1200], 108, 110).rev(m.ground, 'z', [0, 0, 1160], [[0, 0], [46, 0], [64, 8], [68, 26], [92, 34], [96, 42], [0, 42]]).rev(m.dsteel, 'z', [0, 0, 1236], [[0, 0], [110, 0], [110, 8], [0, 8]]); h.bolts('z', Array.from({ length: 8 }, (_, i) => [82 * Math.cos(i * .785), 82 * Math.sin(i * .785), 1191]), 6, m.oxide, 4);
  h.box(m.castL, -120, 120, -120, 120, 1750, 1890, 10).cyl(m.dark, 'z', [0, 0, 1885], 105, 330, 48, 8).cyl(m.black, 'z', [0, 0, 2210], 96, 60);
  // Eklemli soğutma hortumları: ikisi de sağdaki bloktan çıkar
  h.box(m.dsteel, 118, 172, -84, -36, 1262, 1290, 3);
  for (const P of [[[130, -60, 1262], [168, -84, 1210], [172, -78, 1150], [138, -58, 1092], [88, -36, 1062]], [[158, -60, 1262], [178, -140, 1222], [110, -186, 1170], [0, -160, 1120], [-88, -44, 1064]]]) { for (let i = 0; i < 4; i++) { const a = P[i], b = P[i + 1], n = Math.max(4, Math.round(Math.hypot(...a.map((v, k) => v - b[k])) / 17)); for (let j = 0; j < n; j++) h.rev(m.bluehose, 'z', a.map((v, k) => v + (b[k] - v) * j / n - (k === 2 ? 8 : 0)), [[0, 0], [7, 0], [12, 5], [12, 11], [7, 16], [0, 16]], 12); } const e = P[4], g = Math.sign(e[0]); h.tube(m.orange, [e, [g * 62, -26, 1050]], 6, 4).rev(m.orange, 'z', [P[0][0], P[0][1], 1246], [[0, 0], [11, 0], [13, 6], [13, 16], [0, 16]], 14); }
  const hc = h.part('Kafa kapağı', { cover: 1 });
  hc.box(W, -205, 205, -225, 420, 1300, 2400, 10).box(m.dark, -200, 200, -215, 410, 1288, 1304, 3).box(W, -190, 190, 415, 570, 1900, 2330, 8);
  logo(hc, -165, 165, -226.4, 2150, 2290); hc.face((c, w, H) => { c.fillStyle = '#e9b81c'; c.fillRect(0, 0, w, H); c.strokeStyle = '#181818'; c.lineWidth = w * .05; c.strokeRect(w * .03, H * .03, w * .94, H * .94); c.fillStyle = '#181818'; for (const [x, a] of [[.35, 1], [.65, -1]]) { const y = H * .5; c.fillRect(w * x - w * .04, H * .28, w * .08, H * .44); c.beginPath(); c.moveTo(w * x - w * .12, y - a * H * .18); c.lineTo(w * x + w * .12, y - a * H * .18); c.lineTo(w * x, y - a * H * .38); c.fill(); } }, -70, 70, -226.4, 1690, 1830);
  hc.box(m.inox, 95, 175, -229, -224, 1455, 1535, 2).cyl(m.steel, 'y', [135, -234, 1495], 17, 8).cyl(m.lgrey, 'y', [135, -238, 1495], 11, 6).bolts('y', [103, 167].flatMap(x => [1463, 1527].map(z => [x, -229, z])), 4, m.dsteel, 3);
  hc.face((c, w, H) => { c.fillStyle = '#f2f2ef'; c.fillRect(0, 0, w, H); c.strokeStyle = '#333'; c.lineWidth = 1.2; c.strokeRect(2, 2, w - 4, H - 4); c.strokeRect(w * .2, H * .2, w * .34, H * .18); c.strokeRect(w * .27, H * .38, w * .2, H * .2); c.strokeRect(w * .2, H * .68, w * .34, H * .12); c.fillStyle = '#222'; c.fillRect(w * .73, H * .35, w * .07, H * .4); c.beginPath(); c.moveTo(w * .65, H * .38); c.lineTo(w * .88, H * .38); c.lineTo(w * .765, H * .16); c.fill(); }, 98, 172, -226.4, 1372, 1446, { q: 4 });
  hc.face((c, w, H) => { c.fillStyle = '#f2f2ef'; c.fillRect(0, 0, w, H); c.fillStyle = '#2f86c4'; c.fillRect(0, 0, w, H * .2); lines(c, w * .04, H * .28, w * .92, H * .66, 8); }, -185, -65, -226.4, 1315, 1395, { q: 4 });
  hc.bolts('x', [-160, 60, 300].flatMap(y => [1340, 1800, 2360].map(z => [205, y, z])), 6, m.dsteel, 4);
  // İş mili + tutucu + takım
  const sp = h.part('İş mili');
  sp.rev(m.dsteel, 'z', [0, 0, 1072], [[0, 0], [20, 0], [25, 5], [25, 30], [22, 34], [22, 58], [31.5, 60], [31.5, 67], [27, 70], [27, 75], [31.5, 78], [31.5, 86], [22, 88], [0, 88]]); sp.box(m.oxide, -33, 33, -8, 8, 1140, 1162, 2);

  // Takım magazini: 24 cep, ekseni X; pahlı beyaz kapağın içinde
  const g = R.part('Takım magazini');
  g.box(m.cast, -640, -440, 600, 780, 1560, 2050, 10);
  const mg = g.part('Disk', { at: [-600, 240, 1890] });
  mg.rev(m.dark, 'x', [-150, 0, 0], [[0, 0], [300, 0], [310, 10], [310, 60], [120, 70], [0, 70]], 64); mg.rev(W, 'x', [-162, 0, 0], [[0, 0], [215, 0], [225, 12], [0, 14]], 64); mg.cyl(m.red, 'x', [-168, 0, 0], 60, 8);
  for (let i = 0; i < 24; i++) { const a = i / 24 * 6.283, y = 335 * Math.cos(a), z = 335 * Math.sin(a); mg.rev(m.black, 'x', [-170, y, z], [[22, 14], [22, 0], [36, 0], [39, 6], [39, 95], [0, 95]], 24); if (i % 3) mg.rev(i % 2 ? m.dsteel : m.steel, 'x', [-250, y, z], [[0, 0], [8 + i % 5 * 2, 0], [8 + i % 5 * 2, 45], [24, 47], [30, 60], [30, 82], [0, 82]], 20); }
  const mc = g.part('Magazin kapağı', { cover: 1 });
  // Pahlı ön yüz: sol üst, sol ve alt kenar kırık
  const F = (x0, x1, y0, y1, z0, z1, e, a) => { const L = [[x0 + e, y0, z0 + a], [x1, y0, z0 + a], [x1, y0, z1], [x0 + e * 2, y0, z1], [x0 + e, y0, z1 - e]], O = [[x0, y0 + e, z0], [x1, y0 + e, z0], [x1, y0 + e, z1], [x0 + e, y0 + e, z1], [x0, y0 + e, z1 - e]], B = O.map(([x, , z]) => [x, y1, z]), cl = q => [...q, q[0]], M = L.reduce((s, q) => s.map((v, i) => v + q[i] / 5), [0, 0, 0]); mc.loft(W, [cl(B), cl(O), cl(L), cl(L.map(() => M))]); };
  F(-1240, -470, -170, 640, 1470, 2286, 85, 85); F(-474, -238, -185, 540, 1470, 2286, 0, 75);
  mc.box(m.lgrey, -446, -290, -192, -184, 1640, 1960, 3).box(m.black, -424, -312, -195, -188, 1664, 1936, 2).bolts('y', [-436, -300].flatMap(x => [1652, 1948].map(z => [x, -192, z])), 8, m.brass, 4).bolts('y', [-460, -254].flatMap(x => [1590, 1800, 2020, 2230].map(z => [x, -185, z])), 6, m.dsteel, 4).bolts('y', [-1100, -900, -700, -500].map(x => [x, -132, 1508]), 6, m.dsteel, 4);
  mc.box(m.black, -1000, -560, 0, 300, 1452, 1472, 2).box(W, -1080, -640, -90, 0, 1450, 1472, 4);
  g.ext(m.dsteel, 'z', poly([[-190, 0], [-130, -25], [-65, 0], [65, 0], [130, -25], [190, 0], [190, 35], [130, 60], [65, 45], [-65, 45], [-130, 60], [-190, 35]].map(([x, y]) => [x - 440, y + 40])), 1424, 1446, 3).cyl(m.steel, 'z', [-440, 62, 1440], 30, 60).cyl(m.black, 'z', [-440, 62, 1398], 22, 28);

  // Kabin: gerçek tezgahın fotoğraflarına göre. Ön köşeler pahlı, ön üst kenar yuvarlak
  const k = R.part('Kabin', { cover: 1 }), sh = (y, z, r, dy, w) => { const P = [[y, w]], o = 10; for (let i = 0; i <= o; i++) { const t = i / o * Math.PI / 2; P.push([y + r - r * Math.cos(t), z - r + r * Math.sin(t)]); } P.push([y + dy, z], [y + dy, z - 34]); for (let i = o; i >= 0; i--) { const t = i / o * Math.PI / 2, q = r - 34; P.push([y + r - q * Math.cos(t), z - r + q * Math.sin(t)]); } P.push([y + 34, w]); return poly(P); };
  const prof = [[0, 905], [0, 1500]]; for (let i = 0; i <= 10; i++) { const a = i / 10 * Math.PI / 2; prof.push([120 - 120 * Math.cos(a), 2210 + 120 * Math.sin(a)]); } prof.push([300, 2330], [300, 2298]); for (let i = 10; i >= 0; i--) { const a = i / 10 * Math.PI / 2; prof.push([120 - 86 * Math.cos(a), 2210 + 86 * Math.sin(a)]); } prof.push([34, 905], [0, 905]);
  const wall = (d, z) => [[642, -1100 + d, z], [1460 - d * .4142, -1100 + d, z], [1600 - d, -960 + d * .4142, z], [1600 - d, -700, z]];
  k.loft(W, prof.map(([d, z]) => wall(d, z))).loft(W, prof.map(([d, z]) => wall(d, z).map(([x, y, z]) => [-x, y, z]).reverse()));
  k.ext(W, 'z', poly([[-1600, 1180], [-1600, -985], [-1480, -1120], [1480, -1120], [1600, -985], [1600, 1180], [1562, 1180], [1562, -970], [1465, -1084], [-1465, -1084], [-1562, -970], [-1562, 1180]]), 432, 903, 4);
  k.box(m.inox, 700, 1452, -1107, -1098, 907, 985, 2).box(m.inox, -640, 640, -1126, -1070, 896, 906, 1).box(m.black, -640, 640, -1105, -1070, 860, 896, 2);
  k.box(W, -640, 640, -704, -640, 2230, 2328, 8);
  // Arka duvar: içeride tablanın arkasında, dışarıda en arkada
  k.box(W, -1562, -445, 650, 668, 560, 2300, 3).box(W, 445, 1562, 650, 668, 560, 2300, 3).box(W, -1600, 1600, 1150, 1180, 432, 2235, 4).box(W, -1512, 1512, 1150, 1179, 2225, 2326, 2); k.bolts('y', [-1500, -1100, -700, -470, 470, 800, 1200, 1500].flatMap(x => [640, 1000, 1360].map(z => [x, 650, z])), 7, m.dsteel, 4);
  for (const q of [-1, 1]) {
    const a = q * 1600, X = (u, w) => [Math.min(a + q * u, a + q * w), Math.max(a + q * u, a + q * w)], win = [[-470, -205], [85, 350]], holes = win.map(([y0, y1]) => rr(y0, y1, 1130, 1930, 22));
    k.ext(W, 'x', rr(-702, 1180, 900, 2204), ...X(-38, 0), 2, holes); k.ext(W, 'y', poly([[1562, 2200], [1600, 2200], [1600, 2235], [1515, 2328], [1488, 2328], [1488, 2298], [1562, 2218]].map(([x, z]) => [q * x, z])), -700, 1180, 1);
    k.box(m.dark, ...X(-1, 1.5), -701, -698, 440, 2230, 0).box(m.dark, ...X(-1, 1.5), 638, 641, 440, 2230, 0).box(m.dark, ...X(-1, 1.5), -700, 1180, 902, 905, 0);
    // çift kanatlı yan kapak
    k.box(m.black, ...X(-1, 2), -580, 460, 1010, 2050, 1).ext(W, 'x', rr(-576, -62, 1014, 2046, 4), ...X(1, 9), 1, [rr(-470, -205, 1130, 1930, 22)]).ext(W, 'x', rr(-58, 456, 1014, 2046, 4), ...X(1, 9), 1, [rr(85, 350, 1130, 1930, 22)]);
    win.forEach(([y0, y1]) => { k.box(m.smoke, ...X(-8, -4), y0 - 6, y1 + 6, 1124, 1936, 0); k.ext(m.lgrey, 'x', rr(y0 - 34, y1 + 34, 1096, 1964, 8), ...X(-50, -38), 2, [rr(y0, y1, 1130, 1930, 10)]); });
    for (const z of [1120, 1860]) k.box(m.lgrey, ...X(8, 13), -100, -72, z, z + 110, 2).box(m.dsteel, ...X(12, 19), -94, -78, z + 14, z + 96, 2);
    k.box(m.black, ...X(-1, 2), -110, -20, 1130, 1132, 0);
  }
  // Sol arka: hava ve yağlama ünitesinin camlı kapağı, altıgen delikli ızgara
  k.box(m.dark, -1602, -1599, 728, 1112, 948, 1992, 1).ext(W, 'x', rr(732, 1108, 952, 1988, 4), -1609, -1601, 1, [rr(845, 1010, 1090, 1880, 20)]).box(m.plastic, -1601.5, -1600.4, 840, 1015, 1085, 1885, 0).box(m.lgrey, -1614, -1608, 1040, 1072, 1400, 1530, 2).box(m.dsteel, -1620, -1613, 1046, 1066, 1416, 1514, 2);
  k.box(m.plastic, -1606, -1601, 895, 965, 1690, 1760, 2).cyl(m.brass, 'z', [-1604, 930, 1640], 4, 50).box(m.dsteel, -1607, -1601, 880, 985, 1590, 1612, 2).cyl(m.black, 'x', [-1608, 900, 1540], 26, 7).cyl(m.plastic, 'x', [-1609, 900, 1540], 21, 3).box(m.red, -1607, -1601, 935, 975, 1560, 1580, 2).box(m.lgrey, -1607, -1601, 850, 1005, 1440, 1450, 1).box(m.blue, -1607, -1601, 930, 995, 1270, 1370, 3).cyl(m.black, 'x', [-1608, 915, 1300], 25, 7).cyl(m.plastic, 'x', [-1609, 915, 1300], 20, 3).box(m.dark, -1607, -1601, 890, 1005, 1100, 1235, 3).box(m.glass, -1609, -1607.5, 843, 1012, 1088, 1882, 0);
  k.face((c, w, H) => { c.fillStyle = '#f2f2ef'; c.fillRect(0, 0, w, H); c.fillStyle = '#2f86c4'; c.fillRect(0, 0, w, H * .3); c.fillStyle = '#fff'; c.font = `700 ${H * .2}px Arial`; c.textAlign = 'center'; c.fillText('Kızak yağı', w / 2, H * .23); lines(c, w * .04, H * .42, w * .92, H * .5, 4); }, 0, 170, 0, 0, 56, { q: 4, wrap: { at: [-1609.6, 1012, 1015], rot: LS } });
  const hex = (c, w, H) => { const r = 17, a = r * 1.95, b = a * .866; c.fillStyle = '#101113'; for (let j = 0; b * (j + 1.1) < H; j++) for (let i = 0; a * (i + 1.6) < w; i++) { const x = a * (i + .7 + (j % 2) / 2), y = b * (j + .7); c.beginPath(); for (let n = 0; n < 6; n++) { const t = n * Math.PI / 3 + Math.PI / 6; n ? c.lineTo(x + r * .86 * Math.cos(t), y + r * .86 * Math.sin(t)) : c.moveTo(x + r * .86 * Math.cos(t), y + r * .86 * Math.sin(t)); } c.fill(); } };
  k.face(hex, 0, 420, 0, 0, 290, { wrap: { at: [-1601.4, 1120, 520], rot: LS } });
  // Ön yazılar, köşelerdeki mavi noktalı şerit, sağdaki uyarı levhaları
  k.text('WELLON 1160', 0, 0, 0, 142, { style: 'italic', w: 900, c: '#c8171e', wrap: { at: [-1130, -1101.8, 2130], rot: [0, Math.PI / 2, 0] } }).text('VERTICAL MACHINING CENTER', 0, 0, 0, 50, { style: 'italic', w: 700, c: '#c8171e', wrap: { at: [-1225, -1101.8, 1960], rot: [0, Math.PI / 2, 0] } });
  for (const q of [-1, 1]) k.face((c, w, H) => { if (q > 0) { c.translate(w, 0); c.scale(-1, 1); } c.fillStyle = '#0b0c10'; c.beginPath(); c.moveTo(0, H * .09); c.lineTo(w, 0); c.lineTo(w, H); c.lineTo(0, H * .92); c.fill(); for (let i = 0; i < 64; i++) for (let j = 0; j < 7; j++) { const v = Math.abs(i / 32 - 1), y = (i + .5) * H / 64, x = (j + .3 + (i % 2) / 2) * w / 7.6; if (y < H * .1 * (1 - x / w) || y > H * (.92 + .08 * x / w)) continue; c.fillStyle = `rgb(${40 - v * 20 | 0},${110 - v * 70 | 0},${215 - v * 130 | 0})`; c.beginPath(); c.arc(x, y, w / 21 * (1.05 - v * .6), 0, 7); c.fill(); } }, -58, 58, 0, 1080, 2090, { q: 2, wrap: { at: [q * 1531.4, -1031.4, 0], rot: [0, 0, q * Math.PI / 4] } });
  k.box(m.dark, 1240, 1340, -1103, -1099, 1930, 2110, 1).face((c, w, H) => lines(c, w * .1, H * .06, w * .8, H * .9, 14, '#8c9094'), 1240, 1340, -1103.6, 1930, 2110);
  k.face((c, w, H) => { const B = (y, h, t) => { c.fillStyle = '#2f6fb8'; c.fillRect(0, H * y, w, H * h); c.fillStyle = '#fff'; c.font = `700 ${H * h * .7}px Arial`; c.textAlign = 'center'; c.fillText(t, w / 2, H * (y + h * .78)); }; c.fillStyle = '#eef0f0'; c.fillRect(0, 0, w, H); B(0, .035, '▲ DİKKAT'); for (let i = 0; i < 6; i++) { const x = w * (.05 + i % 2 * .5), y = H * (.045 + Math.floor(i / 2) * .055); c.strokeStyle = i ? '#333' : '#c22'; c.lineWidth = 2; c.beginPath(); c.arc(x + 13, y + H * .024, 11, 0, 7); c.stroke(); lines(c, x + 32, y + 3, w * .28, H * .04, 4); } B(.215, .035, '▲ TEHLİKE'); lines(c, w * .3, H * .262, w * .64, H * .06, 5); c.fillStyle = '#222'; c.textAlign = 'center'; c.font = `700 ${H * .022}px Arial`; c.fillText('Uyarı Talimatı', w / 2, H * .36); lines(c, w * .05, H * .375, w * .9, H * .1, 9); c.fillStyle = '#222'; c.fillText('Güvenlik Talimatı', w / 2, H * .51); lines(c, w * .05, H * .525, w * .9, H * .15, 13); c.strokeStyle = '#555'; c.lineWidth = 1; for (let i = 0; i < 15; i++) c.strokeRect(w * .05, H * (.7 + i * .019), w * .9, H * .019); for (const x of [.3, .55, .75]) c.strokeRect(w * .05, H * .7, w * x, H * .285); }, 1190, 1390, -1101.8, 1120, 1900, { q: 3 });
  for (const x of [-1000, 1000]) k.box(m.lamp, x - 230, x + 230, -770, -740, 2270, 2296, 4);
  const rf = R.part('Tavan', { cover: 1, noShadow: 1 });
  rf.ext(W, 'z', rr(-1490, 1490, -690, 1178), 2298, 2328, 2, [rr(-320, 330, -245, 1160)]); for (const q of [-1, 1]) rf.box(W, Math.min(q * 640, q * 1300), Math.max(q * 640, q * 1300), -806, -688, 2298, 2329, 1);
  rf.box(W, -450, 340, 690, 1165, 2322, 2560, 8).box(W, -150, 150, 664, 850, 2322, 2750, 8).box(m.lgrey, 60, 330, 800, 1100, 2560, 2620, 6);
  // Tavandan divizöre inen kablolar
  rf.cyl(m.black, 'z', [900, 330, 2280], 36, 20);
  // Kapılar: tavana kıvrılan siyah kanatlar
  for (const q of [-1, 1]) {
    const d = R.part('Kapı', { cover: 1, slide: [q * 640, 0, 0] }), a = q < 0 ? -700 : 3, b = q < 0 ? -3 : 700, o = q * 700, z0 = 760, wx = [q * 95, q * 600].sort((x, y) => x - y);
    const S = poly(q < 0 ? [[a, z0 + 70], [a + 70, z0], [b, z0], [b, 2245], [a, 2245]] : [[a, z0], [b - 70, z0], [b, z0 + 70], [b, 2245], [a, 2245]]);
    d.ext(m.black, 'y', S, -1170, -1136, 4, [rr(...wx, 1080, 2060, 26)]).ext(m.black, 'x', sh(-1170, 2385, 140, 470, 2243), a, b, 3);
    d.box(m.smoke, wx[0] - 4, wx[1] + 4, -1156, -1152, 1076, 2064, 0).box(m.black, o - q * 6 - 6, o - q * 6 + 6, -1138, -1128, 840, 2240, 2).box(m.dark, a + 6, b - 6, -1171, -1169, 1010, 1013, 0);
    d.face((c, w, H) => { c.fillStyle = 'rgba(200,206,210,.55)'; for (let y = 5; y < H - 3; y += 11) for (let x = 5; x < w - 3; x += 11) { const e = Math.min(x, y, w - x, H - y); if (e > 48) continue; c.beginPath(); c.arc(x + (Math.round(y / 11) % 2) * 5, y, 3.4 * (1 - e / 62), 0, 7); c.fill(); } }, wx[0] + 4, wx[1] - 4, -1157, 1084, 2056, { q: 1.4 });
    // üst beyaz bant: dışta eğik çizgiler, içte Wellon
    d.face((c, w, H) => { const P = (x0, x1, e0, e1) => { const X = v => q < 0 ? v * w : (1 - v) * w; c.beginPath(); c.moveTo(X(x0), 0); c.lineTo(X(x1), 0); c.lineTo(X(x1 + e1), H); c.lineTo(X(x0 + e0), H); c.fill(); }; c.fillStyle = '#eef0f0'; for (let i = 0; i < 5; i++) P(.02 + i * .058, .042 + i * .058, .05, .05); P(.33, .39, .05, .05); P(.44, .985, .05, 0); c.fillStyle = '#c8171e'; const x = w * (q < 0 ? .735 : .265); c.font = `italic 900 ${H * .58}px Arial, "Liberation Sans", sans-serif`; c.textAlign = 'center'; c.textBaseline = 'middle'; c.fillText('WELLON', x, H * .53, w * .36); c.fillRect(x - w * .17, H * .14, w * .35, H * .06); c.fillRect(x - w * .18, H * .84, w * .35, H * .06); }, a + 12, b - 12, -1171.4, 2115, 2205, { q: 3 });
    d.tube(m.steel, [[q * 50, -1190, 1050], [q * 44, -1222, 1120], [q * 34, -1240, 1500], [q * 44, -1222, 1900], [q * 50, -1190, 1970]], 16, 50); for (const z of [1290, 1730]) d.cyl(m.steel, 'y', [q * 38, -1234, z], 9, 66);
  }
  // Arka: elektrik panosu, yarıklı kapak; sağ arkada pano kliması
  const b = R.part('Elektrik panosu', { cover: 1 }); b.box(W, -700, 700, 1175, 1290, 640, 2250, 8); for (const x of [-350, 350]) b.box(W, x - 335, x + 335, 1284, 1296, 670, 2220, 4).box(m.lgrey, x - 300, x - 270, 1295, 1301, 1400, 1520, 2).box(m.dsteel, x - 295, x - 275, 1300, 1307, 1415, 1505, 2);
  b.box(m.red, 560, 600, 1296, 1318, 1560, 1600, 3).box(m.black, 535, 625, 1294, 1300, 1530, 1630, 2).box(W, -1470, -800, 1175, 1330, 960, 2060, 6).box(m.lgrey, -835, -808, 1328, 1335, 1430, 1560, 2).box(m.dsteel, -831, -812, 1334, 1342, 1445, 1545, 2).box(m.black, -1330, -960, 1180, 1340, 800, 850, 3);
  const BK = [0, 0, Math.PI], slot = (c, w, H) => { c.fillStyle = '#17181a'; for (let i = 0; i < 15; i++) for (let j = 0; j < 17; j++) { c.beginPath(); c.roundRect((i + .3) * w / 15, (j + (i % 2) / 2 + .1) * H / 17.6, w / 45, H / 17.6 * .72, 2); c.fill(); } };
  b.face(slot, -170, 170, 0, 0, 800, { q: 2, wrap: { at: [-1150, 1331, 1110], rot: BK } }).face(hex, -300, 300, 0, 0, 250, { wrap: { at: [-1150, 1181.4, 500], rot: BK } }).face(hex, -300, 300, 0, 0, 250, { wrap: { at: [1100, 1181.4, 500], rot: BK } });
  b.box(W, 1600, 1780, 800, 1090, 1520, 2060, 8).box(m.lgrey, 1605, 1775, 820, 1070, 1460, 1522, 5); b.face((c, w, H) => { c.fillStyle = '#e8eaea'; c.fillRect(0, 0, w, H); c.fillStyle = '#1b1c1e'; c.beginPath(); c.arc(w * .62, H * .24, w * .27, 0, 7); c.fill(); c.strokeStyle = '#777'; c.lineWidth = 2; for (let r = .06; r < .27; r += .05) { c.beginPath(); c.arc(w * .62, H * .24, w * r, 0, 7); c.stroke(); } c.fillStyle = '#17181a'; c.fillRect(w * .5, H * .56, w * .3, H * .07); lines(c, w * .08, H * .1, w * .2, H * .12, 5); }, 10, 280, 0, 10, 530, { q: 2, wrap: { at: [1781, 800, 1520], rot: RS } }); b.tube(m.cable, [[1700, 1060, 1460], [1700, 1080, 1100], [1660, 1110, 700], [1610, 1120, 560]], 14);
  // Soğutma tankı: solda arkada, konveyörün arkasında
  const w = R.part('Soğutma'); w.box(m.char, -2330, -1610, -330, 640, 60, 330, 8).box(m.char, -2300, -1640, -300, 610, 328, 336, 2).cyl(m.black, 'x', [-1960, 380, 430], 95, 240).box(m.black, -1930, -1760, 330, 430, 336, 400, 4).cyl(m.castL, 'z', [-2180, 120, 336], 65, 230).cyl(m.black, 'z', [-2180, 120, 560], 70, 40).tube(m.cable, [[-2180, 180, 420], [-2050, 420, 560], [-1800, 620, 560], [-1610, 700, 600]], 20);
  // M80 kumanda: sağ ön köşede körüklü mafsal, L biçimli beyaz kol
  const ka = R.part('Kumanda kolu', { cover: 1 }), KX = 1400;
  ka.box(W, KX - 125, KX + 125, -1136, -1118, 470, 780, 5); for (let i = 0; i < 9; i++) { const e = i % 2 ? 12 : 0; ka.box(m.black, KX - 100 + e, KX + 100 - e, -1160 - i * 25, -1134 - i * 25, 520 + e, 740 - e, 3); }
  const arm = r => { const P = [[-1355, 550], [-1355, 710], [-1440, 710]]; for (let i = 0; i <= 6; i++) { const a = i / 6 * Math.PI / 2; P.push([-1440 - 60 * Math.sin(a), 770 - 60 * Math.cos(a)]); } P.push([-1500, 1160], [-1660, 1160]); for (let i = 0; i <= 8; i++) { const a = i / 8 * Math.PI / 2; P.push([-1440 - 220 * Math.cos(a), 770 - 220 * Math.sin(a)]); } return poly(P); };
  ka.ext(W, 'x', arm(), KX - 62, KX + 62, 6).bolts('x', [[KX + 62, -1580, 1080], [KX + 62, -1580, 900], [KX + 62, -1560, 720], [KX + 62, -1420, 630]], 8, m.dsteel, 4); ka.box(m.dsteel, KX - 50, KX + 50, -1650, -1510, 1156, 1176, 3).box(W, KX - 75, KX + 75, -1665, -1495, 1174, 1250, 10);
  ka.coil(m.cable, [KX - 160, -1230, 1050], [KX - 190, -1240, 560], 42, 6, 9).coil(m.cable, [KX + 110, -1200, 480], [KX + 130, -1330, 300], 46, 6, 8).tube(m.steel, [[KX - 160, -1118, 1130], [KX - 160, -1165, 1125], [KX - 160, -1225, 1060]], 9, 20).box(m.orange, KX - 172, KX - 148, -1180, -1150, 1110, 1150, 4);
  const PY = -1650, PZ = 1590, p = R.part('M80 kumanda', { cover: 1, at: [KX, PY, PZ], rot: [0, 0, -.1] });
  p.ext(W, 'x', poly([[-70, 425], [-50, 440], [105, 440], [120, 420], [120, -330], [70, -352], [-330, -440], [-368, -425], [-368, -372], [-70, 14]]), -300, 300, 12).box(W, -260, 260, 118, 126, -250, 400, 4).bolts('y', [-240, 0, 240].flatMap(x => [-230, 380].map(z => [x, 130, z])), 6, m.dsteel, 4).box(W, -75, 75, -60, 110, -372, -330, 8);
  p.box(m.taupe, -270, 270, -78, -66, 22, 420, 4).box(m.lgrey, -245, 235, -79.5, -77, 400, 405, .5).box(m.black, -222, 238, -83, -70, 34, 378, 5); logo(p, 150, 240, -80.4, 380, 402, { bg: '#eceeee', q: 6 });
  p.live(scrM80, -205, 195, -83.6, 66, 366, { q: 3.4, glow: 1, screen: 1 }); p.text('M80', 170, -83.8, 366.5, 7, { c: '#ddd', w: 700 }).text('MITSUBISHI ELECTRIC', -200, -83.8, 366.5, 7, { c: '#ddd', w: 700 }); for (let i = 0; i < 11; i++) p.box(m.dsteel, -196 + i * 36, -174 + i * 36, -85, -81, 46, 54, 1); for (const z of [90, 190, 290]) p.box(m.dark, 206, 232, -84.5, -82, z, z + 70, 1);
  // eğik yüz: tuş takımı üstte, işletme panosu altta
  const pk = p.part('Tuş takımı', { at: [0, -219, -179], rot: [-.658, 0, 0] }), OX = u => -262 + (u - 110) / 1370 * 524, OZ = v => 66 - (v - 185) / 780 * 296;
  pk.box(m.taupe, -274, 274, -7, 6, -238, 238, 3).live(keyM80, -252, 252, -7.8, 78, 232, { q: 3.4 }).live(opM80, -262, 262, -7.8, -230, 66, { q: 3.6 });
  stopBtn(pk, OX(290), -8, OZ(320), 22); pk.btn('start', [OX(222), -8, OZ(820)], b => b.cyl(m.steel, 'y', [0, -4, 0], 17, 4).cyl(m.green, 'y', [0, -9, 0], 12, 8)); pk.btn('hold', [OX(365), -8, OZ(820)], b => b.cyl(m.steel, 'y', [0, -4, 0], 17, 4).cyl(m.red, 'y', [0, -9, 0], 12, 8));
  pk.btn('power:off', [OX(1238), -8, OZ(298)], b => b.cyl(m.steel, 'y', [0, -5, 0], 20, 5).cyl(m.red, 'y', [0, -10, 0], 13, 8)); pk.btn('power:on', [OX(1373), -8, OZ(298)], b => b.cyl(m.steel, 'y', [0, -4, 0], 17, 4).cyl(m.green, 'y', [0, -9, 0], 12, 8));
  // kırmızı tutamak, el çarkı, üstte şeffaf ışık direği
  p.tube(m.red, [[-235, -335, -425], [-235, -352, -470], [-222, -360, -488], [-190, -362, -492], [0, -362, -492], [190, -362, -492], [222, -360, -488], [235, -352, -470], [235, -335, -425]], 15, 80);
  const eh = p.part('El kumandası', { at: [352, -150, -60], rot: [-.5, 0, .12] }); eh.box(m.dsteel, -52, -40, 0, 60, -20, 40, 2).box(m.black, -48, 48, -34, 6, -120, 92, 14).box(m.lgrey, -36, 36, -37, -33, 22, 80, 3); estop(eh, 0, -37, 56, 13); eh.cyl(m.black, 'y', [-26, -48, 16], 9, 14).cyl(m.black, 'y', [26, -48, 16], 9, 14).cyl(m.steel, 'y', [0, -42, -48], 42, 10).cyl(m.lgrey, 'y', [0, -52, -48], 33, 12).cyl(m.dsteel, 'y', [16, -72, -34], 9, 22);
  eh.face((c, w, H) => { c.strokeStyle = '#222'; c.lineWidth = .7; for (let i = 0; i < 50; i++) { const a = i * Math.PI / 25, r = w * .5; c.beginPath(); c.moveTo(w / 2 + Math.cos(a) * r * (i % 5 ? .92 : .84), H / 2 + Math.sin(a) * r * (i % 5 ? .92 : .84)); c.lineTo(w / 2 + Math.cos(a) * r * .98, H / 2 + Math.sin(a) * r * .98); c.stroke(); } }, -41, 41, -42.6, -89, -7, { q: 6 });
  p.coil(m.cable, [365, -110, -190], [350, -60, -900], 15, 5, 40);
  const l = p.part('Işıklı kule', { cover: 1 }); l.box(m.steel, 60, 150, 0, 70, 438, 448, 3).box(m.steel, 78, 132, 8, 62, 446, 520, 8); const tw = [0x2fd45a, 0xffc21a, 0xff2a1a].map((c, i) => { const q = m.green.clone(); q.color.set(0xc9d2d0); q.emissive.set(c); q.emissiveIntensity = 0; l.cyl(q, 'z', [105, 35, 520 + i * 58], 20, 56); return q; }); l.cyl(m.glass, 'z', [105, 35, 520], 26, 190).cyl(m.plastic, 'z', [105, 35, 708], 26, 5);
  // Talaş konveyörü: solda, eğik beyaz mahfaza
  const cv = R.part('Talaş konveyörü');
  cv.ext(W, 'y', poly([[-1590, 440], [-1590, 1000], [-2130, 1000], [-2390, 820], [-2390, 60], [-1700, 60], [-1700, 440]]), -930, -390, 8).box(m.dark, -2120, -1604, -940, -380, 990, 1012, 4).ext(m.dark, 'y', poly([[-2118, 1012], [-2118, 1000], [-2215, 930], [-2222, 942]]), -936, -384, 2);
  cv.face((c, w, H) => { c.fillStyle = '#141517'; const a = 24; for (let j = 0; j < 8; j++) for (let i = 0; i < 17; i++) if ((i + j) % 2) c.fillRect((i + (8 - j) * .9) * a, j * a + 6, a * .9, a * .9); }, -2260, -1660, -931.4, 740, 950, { q: 1.5 }); logo(cv, -2230, -1800, -931.4, 360, 560);
  cv.face((c, w, H) => { c.fillStyle = '#e6cf5a'; c.fillRect(0, 0, w, H); c.fillStyle = '#6a5716'; c.font = `700 ${H * .11}px Arial`; c.textAlign = 'center'; c.fillText('UYARI', w / 2, H * .16); lines(c, w * .08, H * .24, w * .84, H * .42, 6, '#6a5716'); for (let i = 0; i < 6; i++) { c.strokeStyle = '#c22'; c.lineWidth = 2; c.beginPath(); c.arc(w * (.12 + i * .152), H * .82, H * .08, 0, 7); c.stroke(); } }, 0, 190, 0, 0, 130, { q: 3, wrap: { at: [-2391.6, -560, 640], rot: LS } });
  cv.box(m.lgrey, -2080, -2000, -720, -620, 1012, 1062, 5).box(m.black, -2084, -1996, -724, -616, 1010, 1030, 4).cyl(m.yellow, 'z', [-2040, -670, 1062], 26, 6).cyl(m.red, 'z', [-2040, -670, 1068], 20, 26).tube(m.cable, [[-2084, -670, 1030], [-2180, -680, 1010], [-2290, -690, 850], [-2330, -690, 880], [-2200, -680, 975]], 9);
  const st = millStock(t, 1052); st.vise.push(v);
  R.done();
  const DEF = { 45: { d: 50, kind: 'face', name: 'D50 ALIN FREZESI' }, 2: { d: 10, kind: 'flat', name: 'D10 DUZ PARMAK' }, 6: { d: 8.5, kind: 'drill', name: 'D8.5 MATKAP' } }, HOME = 380; let tl = DEF, cur = -1, tp; const tool = n => tl[n] || { d: 10, kind: 'flat' };
  let hz = 0; const su = jet(R, [() => [[-66, -30, 1062 + hz], [0, 0, 1040 + hz]], () => [[66, -30, 1062 + hz], [0, 0, 1040 + hz]]]);
  const sim = {
    prepare(cnc) { tl = millTools(cnc.text, DEF); cnc.cfg.tools = Object.entries(tl).map(([n, q]) => [+n, `T${n}  H${n}  ${q.name || 'D' + q.d}`]); cur = -1; st.prepare(cnc); }, reset() { st.reset(); },
    cut(f, q, cnc) { const T = tool(cnc.T); if (cnc.T) st.cut(f, q, T.d / 2, T.kind === 'ball', T.kind === 'drill'); },
    apply(cnc, dt) {
      const a = cnc.ax, k = cnc.toolT || 0; s.g.position.y = -a.Y; t.g.position.set(-a.X, -a.Y, 0); dv.g.position.set(-a.X, -a.Y, 0); hz = 22 + lerp(a.Z, HOME, k ? Math.min(1, Math.sin(k * Math.PI) * 1.6) : 0); h.g.position.z = hz; if (cnc.spin && cnc.on && !k) sp.g.rotation.z -= cnc.spin * Math.min(1.1, cnc.S / 60 * 6.283 * dt); if (k) mg.g.rotation.x += dt * 1.2; if (cnc.T !== cur) { if (tp) sp.g.remove(tp.g); cur = cnc.T; tp = cur ? buildTool(sp, tool(cur), 1030) : null; }
      su(cnc.cool && cnc.on); tw.forEach((q, i) => q.emissiveIntensity = cnc.on && (i === 0 ? cnc.run : i === 1 ? !cnc.run && !cnc.alarm : cnc.alarm) ? 1.6 : 0); st.flush();
    },
  };
  return {
    root: R, w: 3300, center: [-330, -150, 1330], dir: [-.55, -1, .32], close: { at: [0, 0, 1090], d: 1150, dir: [.3, -1, .62] }, panel: { at: [KX - 20, PY - 190, PZ - 30], d: 1750, dir: [-.1, -.9, .5] }, lamp: [0, -350, 1750], sim,
    cfg: { kind: 'mill', home: { X: 0, Y: 0, Z: HOME, A: 0 }, rapid: 24000, smax: 10000, jog: 3000, limit: { X: [-550, 550], Y: [-300, 300], Z: [-220, HOME] }, mz: { Z: HOME }, tool: 0, tools: [] },
  };
}
