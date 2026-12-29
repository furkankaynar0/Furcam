import { Part, mat as m, poly, rr, circ, warn, estop, flow, roller, spool, eye, diamonds, push, stopBtn } from './kit.js';
import { scrFx, fnFx, keyFx, handFx } from './panels.js';
import { wireSim } from './sim.js';
// Mitsubishi FX30 (K). İlan ölçüsü 3000 × 2300 × 2200, tabla 1100 × 875, X750 Y500 Z350. Dış biçim aynı serinin FX20 fotoğraflarından.
export function fx30() {
  const R = new Part('Mitsubishi FX30'), wx = 850, wy = 575, C = m.cream;
  const f = R.part('Gövde');
  f.box(m.dark, 60, 1880, 70, 1800, 40, 130, 4); for (const x of [140, 1000, 1780]) for (const y of [150, 1700]) f.cyl(m.dsteel, 'z', [x, y, 0], 48, 14).cyl(m.dsteel, 'z', [x, y, 0], 20, 60);
  // Tank kabini
  f.box(C, 0, 1880, 0, 60, 110, 760, 10).box(C, 0, 132, 0, 1180, 110, 1180, 12).box(C, 1560, 1880, 0, 1180, 110, 1180, 12);
  f.box(C, 60, 1700, 1090, 1180, 110, 1300, 8).box(m.dark, 135, 1558, 60, 1090, 560, 640, 3);
  f.box(m.lgrey, 130, 137, 60, 1090, 640, 1176, 2).box(m.lgrey, 1555, 1562, 60, 1090, 640, 1176, 2).box(m.lgrey, 135, 1558, 1082, 1092, 640, 1290, 2);
  for (const x of [470, 830, 1190]) f.box(C, x - 2, x + 2, 1079, 1084, 900, 1280, .5);
  f.box(m.inox, 180, 1520, 1070, 1084, 720, 850, 3); f.bolts('y', [200, 420, 640, 1060, 1280, 1500].map(x => [x, 1074, 1265]), 8, m.steel, 6);
  f.box(m.inox, 128, 1564, 48, 74, 742, 772, 3).box(m.steel, 128, 1564, -8, 48, 752, 768, 3);
  // Yan duvar üstü lastik kenarlar
  f.box(m.rubber, 1575, 1865, 20, 560, 1178, 1188, 3);
  f.ext(m.blue, 'z', poly([[134, 0], [400, -14], [846, -20], [1300, -14], [1560, 0]]), 632, 746, 3).text('MITSUBISHI', 790, -21.5, 664, 42, { w: 700, c: '#e3e7f2' });
  for (const x of [134, 1562]) f.box(m.black, x - 1, x + 1, -1, 3, 112, 632, .5); f.box(m.black, 12, 1868, -1, 3, 408, 411, .5);
  warn(f, 1640, -1.4, 1010, 100, 60); warn(f, 1640, -1.4, 900, 100, 60); f.face((c, W, H) => { c.fillStyle = '#fbfbf8'; c.fillRect(0, 0, W, H); c.fillStyle = '#444'; for (let i = 0; i < 6; i++) c.fillRect(W * .1, H * (.12 + i * .14), W * (.8 - (i % 3) * .12), H * .05); }, 22, 112, -1.4, 960, 1080, { q: 3 }); warn(f, 28, -1.4, 890, 78, 40); warn(f, 28, -1.4, 840, 78, 40);
  diamonds(f, 716, -21.8, 658, 54); f.face((c, W, H) => { c.fillStyle = '#fff'; c.fillRect(0, 0, W, H); c.strokeStyle = '#c8202a'; c.lineWidth = W * .1; c.beginPath(); c.arc(W / 2, H / 2, W * .38, 0, 7); c.moveTo(W * .24, H * .24); c.lineTo(W * .76, H * .76); c.stroke(); }, 24, 104, -1.4, 745, 825, { q: 3 });
  // Tabla
  const tb = R.part('Tabla'), tx0 = 300, tx1 = 1400, ty0 = 137, ty1 = 1012;
  tb.ext(m.ground, 'z', rr(tx0, tx1, ty0, ty1, 5), 890, 930, 3, [rr(470, 1230, 300, 850, 10)]);
  for (let i = 0; i < 14; i++) for (const y of [180, 250, 905, 970]) tb.cyl(m.black, 'z', [340 + i * 78, y, 929.2], 6, 1.2, 12, 0);
  for (let i = 0; i < 6; i++) for (const x of [340, 415, 1285, 1360]) tb.cyl(m.black, 'z', [x, 330 + i * 95, 929.2], 6, 1.2, 12, 0);
  tb.box(m.dsteel, 1330, 1398, 145, 1004, 930, 950, 3);
  for (const x of [350, 1350]) for (const y of [190, 960]) tb.box(m.dsteel, x - 45, x + 45, y - 45, y + 45, 638, 892, 5);

  const pb = tb.part('Pabuç'); for (const y of [500, 660]) pb.box(m.oxide, 1225, 1385, y - 24, y + 24, 991, 1014, 4).box(m.oxide, 1350, 1385, y - 20, y + 20, 950, 991, 2).cyl(m.steel, 'z', [1310, y, 1014], 9, 26).cyl(m.oxide, 'z', [1310, y, 1014], 17, 14, 6);
  // Ön kapı
  const d = R.part('Tank kapısı', { slide: [0, 0, -446] });
  d.box(m.navy, 134, 1560, 12, 36, 775, 1168, 4).box(m.dsteel, 150, 1544, 8, 14, 790, 1120, 3).box(m.steel, 134, 1560, 6, 42, 1140, 1184, 6); warn(d, 190, 7, 1040, 130, 60);
  // El kumandası
  const rc = R.part('El kumandası', { at: [1370, -45, 590], rot: [.5, 0, 0] });
  rc.box(m.dsteel, -170, 170, -45, 45, -20, 10, 6).box(m.cast, -150, 150, -40, 40, 8, 40, 8);
  rc.live(handFx, -146, 146, 0, -37, 37, { q: 5, wrap: { at: [0, 0, 40.6], rot: [-Math.PI / 2, 0, 0] } });
  f.tube(m.cable, [[1530, -50, 600], [1610, -55, 570], [1650, -45, 430], [1640, -40, 160], [1500, -120, 14], [1150, -110, 14], [1080, 0, 30]], 9);
  // Alt kol
  const lo = R.part('Alt kol');
  lo.cyl(m.inox, 'y', [wx, wy + 40, 815], 62, 470).box(m.dsteel, wx - 75, wx + 75, 1040, 1072, 735, 895, 8).box(m.copper, wx - 48, wx + 48, wy - 45, wy + 70, 770, 868, 8);
  lo.cyl(m.plastic, 'z', [wx, wy, 868], 42, 16).rev(m.plastic, 'z', [wx, wy, 884], [[0, 0], [36, 0], [28, 16], [12, 36], [7, 39], [0, 39]]);
  lo.tube(m.cable, [[wx + 60, wy + 60, 800], [wx + 150, wy + 200, 770], [wx + 180, 900, 700], [wx + 170, 1070, 690]], 12);
  // Üst başlık
  const z = R.part('Z / UV başlığı');
  z.box(m.castL, wx - 85, wx + 85, wy + 40, wy + 230, 1180, 1800, 8).box(m.black, wx - 70, wx + 105, wy - 60, wy + 50, 1260, 1540, 14).box(m.castL, wx - 170, wx + 60, wy - 30, wy + 220, 1470, 1580, 8);
  z.box(m.copper, wx - 62, wx + 62, wy - 58, wy + 70, 1130, 1262, 8).box(m.oxide, wx - 80, wx - 40, wy - 40, wy + 40, 1140, 1230, 5).rev(m.copper, 'z', [wx, wy, 1000], [[0, 0], [10, 0], [16, 6], [46, 80], [56, 110], [56, 132], [0, 132]]).rev(m.inox, 'z', [wx, wy, 1118], [[56, 0], [150, 0], [150, 5], [56, 5]]);
  z.bolts('y', [[wx - 45, wy - 60, 1150], [wx + 45, wy - 60, 1150], [wx - 45, wy - 60, 1240], [wx + 45, wy - 60, 1240]], 8, m.steel); warn(z, wx - 40, wy - 61, 1300, 90, 60);
  for (const [k, y, r] of [[0, 0, 13], [24, 20, 11], [46, 36, 11]]) z.tube(m.cable, [[wx - 72, wy + 10 + y, 1200], [wx - 150 - k, wy + y, 1090 + k / 2], [wx - 225 - k, wy + 40 + y, 1190], [wx - 215 - k, wy + 130 + y, 1390], [wx - 130, wy + 170 + y, 1540]], r);
  for (const [k, y] of [[0, 0], [26, 26]]) z.tube(m.cable, [[wx + 70, wy + 10 + y, 1190], [wx + 150 + k, wy + 20 + y, 1100], [wx + 200 + k, wy + 110 + y, 1230], [wx + 130, wy + 170, 1500]], 11);

  // Kafa: mekanizma levhası + sac kapak
  const h = R.part('Kafa');
  h.box(m.castL, 640, 1080, 700, 1180, 1590, 2120, 10).box(C, 625, 645, 640, 1496, 1560, 2150, 4).box(m.cast, 620, 1100, 1160, 1760, 700, 2050, 14);
  const L = h.part('Tel yolu', { at: [624, 1100, 1850], rot: [0, 0, -Math.PI / 2] });
  roller(L, m.plastic, -330, 0, 180, 42); roller(L, m.plastic, 0, 0, 200, 42); roller(L, m.steel, 300, 0, 60, 52); roller(L, m.plastic, 440, 0, 190, 40); roller(L, m.plastic, 160, 0, 190, 40); roller(L, m.plastic, 420, 0, -70, 42);
  spool(L, -180, 0, -90, 125, 100, m.black);
  const c = R.part('Kafa kapağı', { cover: 1 });
  c.ext(C, 'x', poly([[330, 1490], [330, 1930], [600, 2200], [1500, 2200], [1500, 1490]]), 470, 1200, 8);
  c.ext(m.blue, 'z', poly([[478, 330], [560, 316], [740, 308], [920, 316], [1000, 330]]), 1498, 1915, 2); for (const x of [716, 740, 764]) c.box(m.cast, x - 4, x + 4, 305, 312, 1530, 1700, 1);
  c.box(m.cast, 500, 1170, 345, 1480, 1482, 1494, 2).box(C, 440, 480, 420, 1450, 1560, 2050, 6).box(m.dark, 1003, 1007, 327, 332, 1495, 1925, .5);
  for (let i = 0; i < 4; i++) warn(c, 1040, 328.6, 1540 + i * 42, 110, 32);
  // Debi kutusu + çalışma lambası
  c.text('FX30K', 520, 315, 1840, 46, { w: 700, c: '#8f9cc4', wrap: { at: [30, 0, 0], rot: [0, 0, -.07] } });
  const q = R.part('Debi kutusu');
  q.box(C, 1590, 1850, 640, 960, 1175, 1760, 10); flow(q, 1670, 640, 1540, 160); flow(q, 1770, 640, 1540, 160);
  for (const x of [1670, 1770]) q.rev(m.green, 'y', [x, 590, 1455], [[0, 0], [30, 0], [34, 8], [34, 34], [20, 50], [0, 50]], 24).cyl(m.steel, 'y', [x, 612, 1330], 14, 30, 20); q.box(m.orange, 1795, 1825, 630, 642, 1255, 1280, 3);
  q.tube(m.black, [[1620, 800, 1755], [1615, 790, 1880], [1580, 700, 1960]], 12, 20).rev(m.black, 'y', [1575, 600, 1970], [[52, 0], [46, 60], [28, 110], [0, 110]]).cyl(m.lamp, 'y', [1575, 604, 1970], 45, 4);
  // Kumanda dolabı
  const k = R.part('Kumanda dolabı');
  k.box(C, 1960, 2820, 160, 1150, 60, 1960, 12).box(m.dark, 1980, 2800, 180, 1130, 20, 64, 2).box(C, 2020, 2760, 400, 1100, 1955, 2130, 10); k.louvY(m.dark, 2080, 2700, 399, 1985, 2105, 5);
  k.box(C, 1972, 2808, 148, 164, 90, 1945, 6).cyl(m.steel, 'x', [2350, 700, 2170], 10, 60);
  k.box(m.castL, 2032, 2628, 138, 152, 1170, 1872, 14).box(m.lgrey, 2040, 2620, 126, 150, 1180, 1860, 10); const olive = m.olive; k.ext(olive, 'y', rr(2060, 2402, 1424, 1838, 10), 116, 130, 4, [rr(2078, 2384, 1582, 1816, 6), rr(2070, 2392, 1440, 1552, 3)]); k.box(m.black, 2070, 2392, 124, 132, 1436, 1822, 1);
  k.live(scrFx, 2079, 2383, 122.6, 1583, 1815, { q: 3.6, glow: 1, screen: 1 });
  k.live(fnFx, 2071, 2391, 121.6, 1441, 1551, { q: 3.6 });
  k.box(m.key, 2422, 2604, 122, 130, 1392, 1848, 5).live(keyFx, 2425, 2601, 121.4, 1396, 1844, { q: 3.6 });
  k.box(m.castL, 2045, 2615, 122, 128, 1376, 1382, 1); stopBtn(k, 2110, 124, 1270, 26); k.box(m.black, 2230, 2275, 118, 128, 1262, 1290, 2); push(k, 'light', 2433, 118, 1274, 26, 24, m.white, ''); push(k, 'power:off', 2488, 118, 1274, 26, 24, m.red, 'O'); push(k, 'power:on', 2543, 118, 1274, 26, 24, m.green, 'I'); k.text('LAMP', 2418, 125, 1292, 9, { w: 700 }).text('POWER OFF    ON', 2468, 125, 1292, 9, { w: 700 });
  for (const x of [2010, 2770]) for (const y of [220, 1090]) eye(k, x, y, 1958);
  k.box(m.key, 2670, 2790, 138, 150, 1620, 1720, 4).box(m.black, 2690, 2770, 134, 142, 1650, 1690, 3); k.box(m.black, 2700, 2770, 140, 150, 560, 680, 4).box(m.dark, 2718, 2752, 126, 142, 590, 650, 4); k.cyl(m.steel, 'y', [2200, 136, 900], 9, 14); warn(k, 2330, 147, 560, 70, 50);
  k.louvX(m.dark, 2821, 400, 900, 300, 600, 12); k.louvX(m.dark, 2821, 400, 900, 1300, 1700, 14); k.box(m.black, 1958, 1964, 160, 170, 60, 1950, 1);
  // Dielektrik ünitesi (arkada)
  const e = R.part('Dielektrik ünitesi');
  e.box(C, 1500, 3000, 1330, 2300, 60, 720, 10).box(m.dark, 1520, 2980, 1350, 2280, 20, 64, 2);
  for (const x of [1720, 2080]) e.cyl(m.plastic, 'z', [x, 1960, 720], 165, 480, 48, 10).cyl(m.dsteel, 'z', [x, 1960, 1200], 170, 28).cyl(m.dsteel, 'z', [x, 1960, 1228], 24, 45);
  e.box(C, 2380, 2960, 1650, 2250, 720, 1500, 10); e.louvY(m.dark, 2440, 2900, 1649, 900, 1300, 12); e.louvX(m.dark, 2961, 1720, 2180, 850, 1350, 14); warn(e, 2440, 1648, 1390, 80, 56);
  e.cyl(m.blue, 'z', [2250, 1520, 720], 80, 300).cyl(m.dsteel, 'z', [2250, 1520, 1020], 86, 40).tube(m.plastic, [[2250, 1600, 800], [2150, 1720, 780], [2080, 1800, 780]], 30).tube(m.plastic, [[1720, 1800, 800], [1600, 1600, 820], [1450, 1350, 760], [1400, 1170, 700]], 32);
  // Kafadan debi kutusuna giden hortumlar
  for (let i = 0; i < 4; i++) q.tube(m.cable, [[1100, 700 + i * 34, 1500], [1230, 680 + i * 34, 1350 - i * 14], [1400, 700 + i * 30, 1370], [1530, 740 + i * 26, 1560 - i * 10], [1600, 780 + i * 20, 1640]], 15);
  const sim = wireSim(R, { w: [wx, wy], c: [960, 580], top: 930, th: 60, x0: 690, x1: 1290, ym: 150, zl: 923, zu: 1002, r: .8, hole: 3, uv: 100, low: lo, up: z, strokes: { X: 750, Y: 500 }, tank: [140, 1554, 40, 1080, 642, 1060] });
  R.done();
  return {
    root: R, w: 3000, center: [1480, 1050, 960], dir: [-.5, -1, .42], close: { at: [930, 560, 1060], d: 1750, dir: [.2, -1, .8] }, panel: { at: [2330, 120, 1540], d: 1350, dir: [-.12, -1, .08] }, lamp: [1300, 420, 1500], sim, wire: 1,
    cfg: { kind: 'wire', home: { X: 0, Y: 0, U: 0, V: 0 }, rapid: 1300, feed: 2.5, jog: 900, limit: {}, tools: [[-1, 'E1231  F2.5'], [-1, 'H1 = 0.165'], [-1, 'WIRE 0.25  BRASS'], [-1, 'V 16  IP 10  OFF 1  SA 6  SB 8']] },
  };
}
