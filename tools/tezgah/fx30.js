import { Part, mat as m, poly, rr, circ, warn, estop, flow, roller, spool, diamonds, push, stopBtn, sign } from './kit.js';
import { scrFx, fnFx, keyFx, handFx } from './panels.js';
import { wireSim } from './sim.js';
// Mitsubishi FX30 (K). İlan ölçüsü 3000 × 2300 × 2200, tabla 1100 × 875, X750 Y500 Z350. Dış biçim aynı serinin FX20 fotoğraflarından.
export function fx30() {
  const R = new Part('Mitsubishi FX30'), wx = 850, wy = 575, C = m.cream;
  const f = R.part('Gövde');
  f.box(m.dark, 60, 1880, 70, 1800, 40, 130, 4); for (const x of [140, 1000, 1780]) for (const y of [150, 1700]) f.cyl(m.dsteel, 'z', [x, y, 0], 48, 14).cyl(m.dsteel, 'z', [x, y, 0], 20, 60);
  // Tank kabini
  f.box(C, 0, 1880, 0, 60, 110, 668, 8).box(C, 0, 132, 0, 1180, 110, 1180, 12).box(C, 1560, 1880, 0, 1180, 110, 1180, 12);
  f.box(C, 60, 1700, 1090, 1180, 110, 1300, 8).box(m.dark, 135, 1558, 60, 1090, 560, 640, 3);
  f.box(m.lgrey, 130, 137, 60, 1090, 640, 1176, 2).box(m.lgrey, 1555, 1562, 60, 1090, 640, 1176, 2).box(m.lgrey, 135, 1558, 1082, 1092, 640, 1290, 2);
  for (const x of [470, 830, 1190]) f.box(C, x - 2, x + 2, 1079, 1084, 900, 1280, .5);
  f.box(m.inox, 180, 1520, 1070, 1084, 720, 850, 3); f.bolts('y', [200, 420, 640, 1060, 1280, 1500].map(x => [x, 1074, 1265]), 8, m.steel, 6);
  // Yan duvar üstü lastik kenarlar
  f.box(m.rubber, 1575, 1865, 20, 560, 1178, 1188, 3);
  f.text('MITSUBISHI', 330, -1.6, 508, 78, { w: 700, c: '#17181a' });
  for (const x of [134, 1562]) f.box(m.black, x - 1, x + 1, -1, 3, 112, 664, .5); f.box(m.black, 12, 1868, -1, 3, 408, 411, .5);
  for (const [z, h] of [[1010, 100], [900, 95], [770, 115]]) f.face((c, W, H) => { c.fillStyle = '#f7f7f2'; c.fillRect(0, 0, W, H); c.strokeStyle = '#999'; c.lineWidth = .8; c.strokeRect(.5, .5, W - 1, H - 1); c.fillStyle = '#c8202a'; c.font = `700 ${W * .13}px Arial`; c.textBaseline = 'top'; c.fillText(z > 800 ? 'CAUTION' : '', W * .24, 6); c.fillStyle = '#444'; for (let i = 0; i < 7; i++) c.fillRect(W * .07, H * (.3 + i * .09), W * (.84 - (i * 5 % 3) * .1), H * .035); c.fillStyle = '#f2cf1d'; c.beginPath(); c.moveTo(W * .13, 5); c.lineTo(W * .21, W * .13); c.lineTo(W * .05, W * .13); c.fill(); }, 1625, 1770, -1.4, z, z + h, { q: 3 }); f.face((c, W, H) => { c.fillStyle = '#fbfbf8'; c.fillRect(0, 0, W, H); c.fillStyle = '#444'; for (let i = 0; i < 6; i++) c.fillRect(W * .1, H * (.12 + i * .14), W * (.8 - (i % 3) * .12), H * .05); }, 22, 112, -1.4, 960, 1080, { q: 3 }); warn(f, 28, -1.4, 890, 78, 40); warn(f, 28, -1.4, 840, 78, 40);
  diamonds(f, 200, -1.6, 512, 92); f.face((c, W, H) => { c.fillStyle = '#fff'; c.fillRect(0, 0, W, H); c.strokeStyle = '#c8202a'; c.lineWidth = W * .1; c.beginPath(); c.arc(W / 2, H / 2, W * .38, 0, 7); c.moveTo(W * .24, H * .24); c.lineTo(W * .76, H * .76); c.stroke(); }, 24, 104, -1.4, 745, 825, { q: 3 });
  // Tabla
  const tb = R.part('Tabla'), tx0 = 300, tx1 = 1400, ty0 = 137, ty1 = 1012;
  tb.ext(m.ground, 'z', rr(tx0, tx1, ty0, ty1, 5), 890, 930, 3, [rr(440, 1260, 288, 862, 10)]);
  for (let i = 0; i < 14; i++) for (const y of [180, 250, 905, 970]) tb.cyl(m.black, 'z', [340 + i * 78, y, 929.2], 6, 1.2, 12, 0);
  for (let i = 0; i < 6; i++) for (const x of [340, 415, 1285, 1360]) tb.cyl(m.black, 'z', [x, 330 + i * 95, 929.2], 6, 1.2, 12, 0);
  tb.box(m.dsteel, 1330, 1398, 145, 1004, 930, 950, 3);
  for (const x of [350, 1350]) for (const y of [190, 960]) tb.box(m.dsteel, x - 45, x + 45, y - 45, y + 45, 638, 892, 5);

  const pb = tb.part('Pabuç'); for (const y of [500, 660]) pb.box(m.oxide, 1225, 1385, y - 24, y + 24, 991, 1014, 4).box(m.oxide, 1350, 1385, y - 20, y + 20, 950, 991, 2).cyl(m.steel, 'z', [1310, y, 1014], 9, 26).cyl(m.oxide, 'z', [1310, y, 1014], 17, 14, 6);
  // Ön kapı
  const d = R.part('Tank kapısı', { slide: [0, 0, -505] });
  d.box(m.slate, 134, 1560, 12, 36, 672, 1168, 4).box(m.inox, 130, 1564, 2, 48, 1142, 1184, 8);
  // El kumandası
  const rc = R.part('El kumandası', { at: [1370, -45, 590], rot: [.5, 0, 0] });
  rc.box(m.dsteel, -170, 170, -45, 45, -20, 10, 6).box(m.cast, -150, 150, -40, 40, 8, 40, 8);
  rc.live(handFx, -146, 146, 0, -37, 37, { q: 5, wrap: { at: [0, 0, 40.6], rot: [-Math.PI / 2, 0, 0] } });
  f.tube(m.cable, [[1530, -50, 600], [1610, -55, 570], [1650, -45, 430], [1640, -40, 160], [1500, -120, 14], [1150, -110, 14], [1080, 0, 30]], 9);
  // Alt kol
  const lo = R.part('Alt kol');
  lo.box(m.cast, wx - 42, wx + 42, wy + 30, wy + 780, 760, 850, 6).box(m.rust, wx - 32, wx + 32, wy - 40, wy + 40, 740, 806, 4).box(m.dsteel, wx - 47, wx + 47, wy - 48, wy + 46, 806, 846, 3).box(m.castL, wx - 44, wx + 44, wy - 45, wy + 43, 846, 876, 3).bolts('z', [[wx - 36, wy - 37, 876], [wx + 36, wy - 37, 876], [wx - 36, wy + 35, 876], [wx + 36, wy + 35, 876]], 6, m.steel, 4).box(m.dsteel, wx - 58, wx - 44, wy - 10, wy + 14, 812, 836, 2);
  lo.rev(m.ground, 'z', [wx, wy, 876], [[0, 0], [38, 0], [35, 8], [15, 33], [13, 40], [10, 47], [0, 47]], 48);
  // Tank tabanına inen kablo halkaları
  for (let i = 0; i < 2; i++) { const o = i * 20; lo.tube(m.cable, [[wx - 56, wy + 2, 826 - o / 2], [wx - 100, wy - 10, 800], [wx - 138 + o, wy - 40, 730], [wx - 124 + o, wy - 66, 672], [wx, wy - 76 + o, 664], [wx + 116 - o, wy - 50 + o, 664], [wx + 122 - o, wy + 30, 664], [wx, wy + 60 - o, 684], [wx - 90 + o, wy + 20, 678], [wx - 60 + o, wy - 30, 676]], 9, 90); }
  // Üst başlık
  const z = R.part('Z / UV başlığı');
  z.box(m.castL, wx - 85, wx + 85, wy + 40, wy + 230, 1365, 1800, 8).box(m.lgrey, wx + 86, wx + 130, wy + 20, wy + 60, 1190, 1800, 3).box(m.castL, wx - 130, wx - 86, wy + 20, wy + 60, 1240, 1800, 3);
  // Pirinç / paslı ön levha, nozul taşıyıcı bloklar (tank içi fotoğraftan)
  z.box(m.rust, wx - 66, wx + 70, wy - 30, wy + 42, 1235, 1560, 4).box(m.dsteel, wx + 62, wx + 78, wy - 36, wy + 42, 1235, 1560, 2).box(m.bronze, wx + 4, wx + 44, wy - 38, wy - 28, 1440, 1520, 2).box(m.bronze, wx + 6, wx + 32, wy - 44, wy - 28, 1290, 1326, 3).box(m.dsteel, wx - 80, wx + 98, wy - 36, wy + 60, 1120, 1260, 4);
  for (const [x, q] of [[22, 1222], [22, 1140], [-46, 1226]]) z.box(m.bronze, wx + x, wx + x + 38, wy - 40, wy - 35, q, q + 9, 1); z.box(m.bronze, wx - 8, wx - 2, wy - 40, wy - 35, 1150, 1230, 1).box(m.bronze, wx + 82, wx + 102, wy - 44, wy - 30, 1130, 1190, 2);
  z.box(m.castL, wx - 108, wx + 2, wy - 66, wy - 20, 1102, 1190, 5).box(m.dsteel, wx - 62, wx + 2, wy - 92, wy - 64, 1104, 1168, 4).cyl(m.black, 'y', [wx - 30, wy - 93, 1132], 17, 4, 32).cyl(m.bronze, 'y', [wx - 30, wy - 94, 1158], 5, 4, 16);
  z.box(m.rust, wx - 66, wx + 74, wy - 58, wy + 62, 1040, 1104, 5).box(m.steel, wx - 68, wx + 76, wy - 50, wy + 60, 1100, 1108, 2).cyl(m.dsteel, 'z', [wx, wy, 1022], 58, 20, 56).rev(m.ground, 'z', [wx, wy, 1000], [[0, 0], [7, 0], [11, 5], [34, 18], [44, 23], [0, 23]], 48);
  z.bolts('y', [[wx + 40, wy - 34, 1330], [wx - 40, wy - 34, 1430], [wx + 52, wy - 50, 1112]], 8, m.steel);
  // Yaylara asılı kablo demetleri
  for (const q of [-1, 1]) {
    for (let i = 0; i < 5; i++) {
      const o = i * 12, r = 8.5, P = (x, y, h) => [wx + q * x, wy + y, h];
      z.tube(m.cable, [P(76, 10 + o, 1095 + i * 4), P(106, 45 + o, 1062 + i * 3), P(136 + i * 2, 90 + o, 1180), P(154, 108 + o, 1284), P(184 - i * 2, 112 + o, 1180), P(222 - i * 5, 122 + o, 1078 + i * 7), P(200 - i * 5, 160 + o / 3, 1110 + i * 6), P(165 - i * 4, 166 + o / 3, 1230), P(125 - i * 3, 170 + o / 3, 1380), P(98, 172 + o / 3, 1520)], r, 80);
      z.tube(m.cable, [P(80, 80 + o, 1100 + i * 9), P(108 + i * 4, 90 + o, 1230), P(112 + i * 4, 110 + o, 1400), P(92, 130 + o, 1560)], r, 30);
    }
    z.coil(m.dsteel, [wx + q * 154, wy + 132, 1294], [wx + q * 154, wy + 132, 1410], 11, 1.8, 12).box(m.dsteel, wx + (q < 0 ? -166 : 84), wx + (q < 0 ? -84 : 166), wy + 122, wy + 142, 1410, 1418, 1);
  }

  // Kafa: mekanizma levhası + sac kapak
  const h = R.part('Kafa');
  h.box(m.castL, 640, 1080, 960, 1470, 1590, 2120, 10).box(C, 590, 610, 640, 1496, 1560, 2150, 4).box(m.cast, 620, 1100, 1460, 1760, 1320, 2050, 14);
  // Sabit kolon: üstünde kafa X Y'de kızakta yürür
  f.box(m.cast, 240, 1470, 1190, 1800, 130, 1290, 14).box(m.dsteel, 240, 1470, 1420, 1450, 1290, 1312, 2).box(m.dsteel, 240, 1470, 1740, 1770, 1290, 1312, 2);
  const L = h.part('Tel yolu', { at: [589, 1100, 1850], rot: [0, 0, -Math.PI / 2] });
  roller(L, m.plastic, -330, 0, 180, 42); roller(L, m.plastic, 0, 0, 200, 42); roller(L, m.steel, 300, 0, 60, 52); roller(L, m.plastic, 440, 0, 190, 40); roller(L, m.plastic, 160, 0, 190, 40); roller(L, m.plastic, 420, 0, -70, 42);
  spool(L, -180, 0, -90, 125, 100, m.black);
  const c = R.part('Kafa kapağı', { cover: 1 });
  // İçi boş sac: Z / UV başlığı alttan içine girer
  const yan = poly([[330, 1490], [330, 1930], [600, 2200], [1500, 2200], [1500, 1490]]); c.ext(C, 'x', yan, 470, 482, 3).ext(C, 'x', yan, 1188, 1200, 3);
  c.ext(C, 'x', poly([[330, 1490], [330, 1930], [600, 2200], [1500, 2200], [1500, 1490], [1488, 1490], [1488, 2188], [605, 2188], [342, 1925], [342, 1490]]), 480, 1190, 2);
  c.ext(m.blue, 'z', poly([[478, 330], [560, 316], [740, 308], [920, 316], [1010, 330]]), 1498, 1915, 2);
  c.box(m.cast, 486, 1184, 950, 1480, 1482, 1494, 2).box(C, 440, 480, 420, 1450, 1560, 2050, 6).box(m.dark, 1003, 1007, 327, 332, 1495, 1925, .5);
  // Debi kutusu + çalışma lambası
  c.text('FX30', 800, 306.5, 1690, 62, { w: 700, c: '#a3abc6', wrap: { at: [0, 0, 0], rot: [0, 0, 0] } });
  const q = R.part('Debi kutusu');
  q.box(C, 1590, 1850, 640, 960, 1175, 1760, 10); flow(q, 1670, 640, 1540, 160); flow(q, 1770, 640, 1540, 160);
  for (const x of [1670, 1770]) q.rev(m.green, 'y', [x, 590, 1455], [[0, 0], [30, 0], [34, 8], [34, 34], [20, 50], [0, 50]], 24).cyl(m.steel, 'y', [x, 612, 1330], 14, 30, 20); q.box(m.orange, 1795, 1825, 630, 642, 1255, 1280, 3);
  q.tube(m.black, [[1700, 800, 1755], [1695, 790, 1880], [1660, 700, 1960]], 12, 20).rev(m.black, 'y', [1655, 600, 1970], [[52, 0], [46, 60], [28, 110], [0, 110]]).cyl(m.lamp, 'y', [1655, 604, 1970], 45, 4);
  // Kumanda dolabı
  const k = R.part('Kumanda dolabı');
  k.box(C, 1960, 2820, 160, 1150, 60, 1960, 12).box(m.dark, 1980, 2800, 180, 1130, 20, 64, 2).box(C, 2020, 2760, 400, 1100, 1955, 2130, 10); 
  k.box(C, 1972, 2808, 148, 164, 90, 1945, 6).cyl(m.steel, 'x', [2350, 700, 2170], 10, 60);
  k.box(m.slate, 2030, 2646, 136, 152, 1288, 1872, 12); k.ext(m.ochre, 'y', rr(2092, 2458, 1458, 1834, 5), 118, 138, 4, [rr(2116, 2434, 1580, 1818, 4), rr(2104, 2446, 1468, 1554, 3)]); k.box(m.black, 2100, 2450, 128, 137, 1462, 1828, 1).box(m.ochre, 2094, 2456, 117, 120, 1564, 1570, .6);
  k.live(scrFx, 2117, 2433, 126.4, 1581, 1817, { q: 3.6, glow: 1, screen: 1 }); k.live(fnFx, 2105, 2445, 125.4, 1469, 1553, { q: 4.4 });
  k.box(m.key, 2480, 2614, 130, 138, 1474, 1834, 4).live(keyFx, 2482, 2612, 129.2, 1476, 1832, { q: 5 });
  k.box(m.lgrey, 2100, 2622, 134.6, 137, 1426, 1430, .4).text('EMERGENCY STOP', 2130, 135.4, 1408, 7, { c: '#dfe2e4', w: 600 }).text('CRT   OFF   ON', 2276, 135.4, 1394, 7, { c: '#dfe2e4', w: 600 }).text('READY', 2486, 135.4, 1394, 7, { c: '#dfe2e4', w: 600 }).text('POWER OFF', 2524, 135.4, 1394, 7, { c: '#dfe2e4', w: 600 }).text('POWER ON', 2584, 135.4, 1394, 7, { c: '#dfe2e4', w: 600 });
  stopBtn(k, 2166, 134, 1358, 24); k.box(m.black, 2292, 2324, 126, 138, 1362, 1382, 2); for (const x of [2500, 2549, 2598]) k.box(m.black, x - 13, x + 13, 130, 138, 1356, 1384, 2); push(k, 'none:READY', 2500, 128, 1370, 18, 18, m.white, ''); push(k, 'power:off', 2549, 128, 1370, 18, 18, m.red, ''); push(k, 'power:on', 2598, 128, 1370, 18, 18, m.green, ''); k.text('O', 2545, 135.4, 1342, 9, { c: '#dfe2e4' }).text('I', 2596, 135.4, 1342, 9, { c: '#dfe2e4' });
  k.box(m.ochre, 2672, 2794, 136, 150, 1650, 1740, 4).box(m.black, 2698, 2752, 132, 142, 1684, 1706, 1).box(m.slate, 2715, 2733, 112, 134, 1676, 1700, 3).box(m.yellow, 2714, 2734, 114, 132, 1668, 1677, 2).tube(m.plastic, [[2724, 118, 1700], [2730, 90, 1760], [2780, 100, 1800], [2824, 160, 1790], [2830, 300, 1750]], 3.5, 30); sign(k, 'kalp', 2686, 146.6, 1540, 82); k.cyl(m.steel, 'y', [2068, 140, 1918], 9, 10, 20); k.box(m.black, 2700, 2770, 140, 150, 560, 680, 4).box(m.dark, 2718, 2752, 126, 142, 590, 650, 4); k.cyl(m.steel, 'y', [2214, 132, 1150], 11, 16, 24); sign(k, 'uyari', 2440, 146.6, 860, 40, { bolt: 1 });
  k.louvX(m.dark, 2821, 400, 900, 300, 600, 12); k.louvX(m.dark, 2821, 400, 900, 1300, 1700, 14); k.box(m.black, 1958, 1964, 160, 170, 60, 1950, 1);
  // Dielektrik ünitesi (arkada)
  const e = R.part('Dielektrik ünitesi');
  e.box(C, 1500, 3000, 1330, 2300, 60, 720, 10).box(m.dark, 1520, 2980, 1350, 2280, 20, 64, 2);
  for (const x of [1720, 2080]) e.cyl(m.plastic, 'z', [x, 1960, 720], 165, 480, 48, 10).cyl(m.dsteel, 'z', [x, 1960, 1200], 170, 28).cyl(m.dsteel, 'z', [x, 1960, 1228], 24, 45);
  e.box(C, 2380, 2960, 1650, 2250, 720, 1500, 10); e.louvY(m.dark, 2440, 2900, 1649, 900, 1300, 12); e.louvX(m.dark, 2961, 1720, 2180, 850, 1350, 14); warn(e, 2440, 1648, 1390, 80, 56);
  e.cyl(m.blue, 'z', [2250, 1520, 720], 80, 300).cyl(m.dsteel, 'z', [2250, 1520, 1020], 86, 40).tube(m.plastic, [[2250, 1600, 800], [2150, 1720, 780], [2080, 1800, 780]], 30).tube(m.plastic, [[1720, 1800, 800], [1600, 1600, 820], [1450, 1350, 760], [1400, 1170, 700]], 32);
  // Debi kutusundan tanka inen hortumlar
  for (let i = 0; i < 4; i++) q.tube(m.cable, [[1640 + i * 50, 955, 1560], [1640 + i * 50, 1030, 1540], [1640 + i * 50, 1070, 1400], [1640 + i * 50, 1075, 1184]], 15);
  const sim = wireSim(R, { w: [wx, wy], c: [960, 580], top: 930, th: 60, x0: 690, x1: 1290, ym: 150, zl: 923, zu: 1002, r: .8, hole: 3, uv: 50, low: lo, up: z, strokes: { X: 750, Y: 500 }, tank: [140, 1554, 40, 1080, 642, 1060] });
  R.done();
  return {
    root: R, w: 3000, center: [1480, 1050, 960], dir: [-.5, -1, .42], close: { at: [930, 560, 1060], d: 1750, dir: [.2, -1, .8] }, panel: { at: [2350, 120, 1590], d: 1180, dir: [-.12, -1, .08] }, lamp: [1300, 420, 1500], sim, wire: 1,
    cfg: { kind: 'wire', home: { X: 0, Y: 0, U: 0, V: 0 }, rapid: 1300, feed: 2.5, jog: 900, limit: {}, tools: [[-1, 'E1231  F2.5'], [-1, 'H1 = 0.165'], [-1, 'WIRE 0.25  BRASS'], [-1, 'V 16  IP 10  OFF 1  SA 6  SB 8']] },
  };
}
