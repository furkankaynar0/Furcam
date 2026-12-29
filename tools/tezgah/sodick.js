import { Part, mat as m, poly, rr, circ, warn, estop, gauge, flow, roller, spool, clearSpool, knob, push, stopBtn } from './kit.js';
import { scrLn2w, keyLn2w, padSodick, remSodick } from './panels.js';
import { wireSim } from './sim.js';
// Sodick VZ300L. Gövde 1895 × 2180 × 1960, iç tank 810 × 650, tabla üstü yerden 900
export function sodick() {
  const R = new Part('Sodick VZ300L'), wx = 613, wy = 400;
  const f = R.part('Gövde');
  // Alt şase: önde kırık köşeli iki çıkıntı
  f.ext(m.grey, 'z', poly([[25, 90], [55, 30], [330, 30], [390, 75], [690, 75], [750, 30], [1025, 30], [1058, 60], [1058, 1500], [25, 1500]]), 110, 440, 6);
  f.ext(m.grey, 'y', poly([[45, 60], [230, 60], [330, 112], [750, 112], [850, 60], [1040, 60], [1040, 116], [45, 116]]), 45, 1490, 4);
  f.box(m.black, 60, 1040, 60, 1480, 434, 474, 2);
  for (const x of [110, 980]) for (const y of [130, 1400]) f.cyl(m.dsteel, 'z', [x, y, 0], 45, 14).cyl(m.dsteel, 'z', [x, y, 0], 18, 70);
  f.box(m.yellow, 95, 125, 27, 33, 395, 415, 1);
  // Arka gövde (kolon + güç ünitesi)
  f.box(m.grey, 70, 1060, 860, 1760, 440, 1960, 14);
  f.louvX(m.dark, 69, 1300, 1650, 600, 900, 10);
  f.louvX(m.dark, 69, 1300, 1650, 1550, 1750, 7);
  // Tank ünitesi
  const t = R.part('Tank');
  t.ext(m.grey, 'x', poly([[0, 470], [820, 470], [820, 1165], [30, 1165], [0, 1135]]), 0, 92, 8);
  t.ext(m.grey, 'x', poly([[0, 470], [820, 470], [820, 1165], [30, 1165], [0, 1135]]), 1135, 1227, 8);
  t.box(m.grey, 60, 1165, 0, 48, 470, 622, 6).box(m.black, 88, 100, 26, 50, 640, 1140, 1).box(m.black, 1127, 1139, 26, 50, 640, 1140, 1);
  t.box(m.dark, 1105, 1232, 95, 830, 1160, 1180, 5);
  t.box(m.inox, 88, 1139, 790, 812, 600, 1150, 2).box(m.inox, 88, 1139, 50, 800, 636, 652, 2);
  t.box(m.inox, 88, 100, 55, 800, 640, 1152, 2).box(m.inox, 1127, 1139, 55, 800, 640, 1152, 2);
  t.box(m.inox, 92, 1135, 48, 62, 640, 668, 2);
  for (let i = 0; i < 9; i++) t.box(m.black, 1124, 1128, 480 + i * 30, 492 + i * 30, 800, 1080, 2);
  t.bolts('x', [[100, 120, 1110], [100, 700, 1110], [100, 120, 720], [100, 700, 720]], 8, m.steel, 5);
  // Arka duvarda alt kol için kayar sızdırmazlık sacı
  t.box(m.steel, 200, 1030, 776, 792, 690, 850, 3);
  t.text('VZ', 40, -1.2, 508, 78, { style: 'italic', w: 900 }).text('300L', 152, -1.2, 514, 60, { style: 'italic', w: 900 });
  t.box(m.lime, 318, 1190, -2.5, 1, 536, 550, .5);
  // Tabla çerçevesi
  const tb = R.part('Tabla');
  const hs = []; for (let i = 0; i < 12; i++) hs.push([265 + i * 64, 165], [265 + i * 64, 215], [265 + i * 64, 640], [265 + i * 64, 690]); for (let i = 0; i < 5; i++) hs.push([265, 270 + i * 72], [345, 270 + i * 72], [885, 270 + i * 72], [965, 270 + i * 72]);
  tb.ext(m.ground, 'z', rr(228, 1002, 128, 726, 6), 858, 900, 3, [rr(395, 835, 262, 592, 14)]);
  hs.forEach(([x, y]) => tb.cyl(m.black, 'z', [x, y, 899.2], 5, 1.2, 12, 0));
  for (const x of [270, 960]) for (const y of [175, 680]) tb.box(m.dsteel, x - 40, x + 40, y - 40, y + 40, 650, 860, 5);
  for (let i = 0; i < 9; i++) tb.cyl(m.black, 'y', [300 + i * 78, 126.5, 880], 7, 4, 14, 0);
  // Örnek parça ve pabuçlar

  const pb = tb.part('Pabuç'); for (const y of [335, 475]) { pb.box(m.oxide, 860, 975, y - 20, y + 20, 942, 962, 4).box(m.oxide, 945, 975, y - 18, y + 18, 900, 942, 2).cyl(m.steel, 'z', [925, y, 962], 8, 22).cyl(m.oxide, 'z', [925, y, 962], 14, 12, 6); }
  // Ön kapı (aşağı iner)
  const d = R.part('Tank kapısı', { slide: [0, 0, -395] });
  d.box(m.navy, 92, 1135, 6, 30, 640, 1150, 5).box(m.dark, 92, 1135, 2, 12, 885, 893, 1);
  d.box(m.steel, 96, 120, -34, 10, 912, 934, 5).box(m.steel, 1107, 1131, -34, 10, 912, 934, 5).cyl(m.steel, 'x', [80, -32, 923], 12, 1067);
  warn(d, 150, 4.6, 1075, 135, 60);
  // Alt kol ve alt memeler
  const lo = R.part('Alt kol');
  lo.cyl(m.inox, 'y', [wx, wy + 25, 800], 48, 470).box(m.dsteel, wx - 55, wx + 55, wy + 330, wy + 392, 735, 865, 8);
  lo.box(m.plastic, wx - 42, wx + 42, wy - 42, wy + 60, 758, 845, 8).rev(m.oxide, 'z', [wx, wy, 845], [[0, 0], [34, 0], [30, 18], [12, 46], [7, 48], [0, 48]]).cyl(m.plastic, 'z', [wx, wy, 845], 38, 10);
  // Kafa: orta boşluk, sol makara kutusu, sağ debi kutusu
  const h = R.part('Kafa gövdesi');
  h.box(m.grey, 74, 330, 385, 865, 1235, 1830, 10).box(m.grey, 880, 1056, 385, 865, 1215, 1830, 10).box(m.black, 325, 885, 720, 868, 1170, 1840, 2);
  h.box(m.navy, 92, 316, 376, 388, 1385, 1815, 3).box(m.navy, 905, 1035, 376, 388, 1250, 1500, 3);
  for (const [a, b] of [[336, 452], [776, 874]]) h.bellowsZ(m.rubber, a, b, 640, 722, 1190, 1830, 26);
  h.box(m.lgrey, 452, 466, 610, 722, 1180, 1830, 2).box(m.lgrey, 762, 776, 610, 722, 1180, 1830, 2);
  h.box(m.dark, 96, 312, 366, 380, 1392, 1812, 3).bolts('y', [[104, 366, 1402], [304, 366, 1402], [104, 366, 1802], [304, 366, 1802]], 5, m.steel, 3); h.text('SODICK WIRE', 112, 364, 1420, 14, { c: '#dfe3e6', w: 600 }); h.box(m.white, 128, 200, 362, 368, 1444, 1560 - 20, 1); roller(h, m.plastic, 262, 366, 1782, 26, 60);
  clearSpool(h, 205, 366, 1660, 104, 78); roller(h, m.plastic, 268, 378, 1455, 34); roller(h, m.plastic, 120, 378, 1478, 16, 20);
  h.live(padSodick, 200, 300, 384, 1258, 1366, { q: 5 });
  h.cyl(m.black, 'x', [40, 400, 1310], 14, 36).tube(m.cable, [[44, 400, 1310], [20, 380, 1290], [10, 330, 1250]], 14, 12); h.box(m.dark, 898, 1042, 366, 380, 1244, 1512, 3); knob(h, 938, 366, 1455, 21); knob(h, 1004, 366, 1470, 21); h.cyl(m.black, 'y', [968, 376, 1770], 34, 12, 40).cyl(m.dsteel, 'y', [108, 378, 1296], 10, 8).cyl(m.dsteel, 'y', [148, 378, 1296], 10, 8);
  flow(h, 938, 366, 1270, 130); flow(h, 1004, 366, 1270, 130);
  // Z + UV başlığı
  const z = R.part('Z / UV başlığı');
  z.ext(m.navy, 'y', rr(472, 756, 1480, 1800, 10), 470, 600, 5).box(m.lgrey, 490, 740, 480, 640, 1300, 1482, 6);
  z.cyl(m.gold, 'y', [613, 446, 1645], 62, 24, 60).cyl(m.black, 'y', [613, 424, 1645], 56, 26, 60); z.bolts('y', [[613, 420, 1645]], 9, m.steel, 5);
  roller(z, m.ground, 520, 470, 1740, 40); roller(z, m.plastic, 708, 470, 1742, 42); roller(z, m.gold, 536, 470, 1590, 25); roller(z, m.plastic, 692, 470, 1580, 30); roller(z, m.ground, 610, 470, 1755, 18);
  z.box(m.black, 498, 598, 395, 470, 1500, 1560, 10); warn(z, 520, 394, 1512, 56, 34); warn(z, 655, 479, 1330, 60, 60);
  z.box(m.inox, 590, 660, 425, 480, 1090, 1500, 5).box(m.dsteel, 582, 594, 418, 470, 1100, 1480, 3).box(m.oxide, 655, 672, 430, 475, 1180, 1420, 3);
  for (let i = 0; i < 5; i++) z.box(m.steel, 594, 632, 398, 428, 1440 - i * 70, 1462 - i * 70, 4).cyl(m.plastic, 'y', [613, 385, 1420 - i * 70], 9, 40, 18);
  z.box(m.oxide, 550, 680, 355, 480, 1035, 1100, 10).box(m.inox, 565, 660, 350, 450, 1010, 1040, 6).rev(m.plastic, 'z', [wx, wy, 946], [[0, 0], [7, 0], [12, 4], [30, 40], [36, 64], [0, 64]]);
  z.tube(m.cable, [[675, 460, 1080], [735, 500, 1230], [800, 560, 1500], [790, 640, 1720]], 9).tube(m.cable, [[672, 440, 1060], [750, 470, 1200], [830, 540, 1460], [820, 640, 1700]], 7).tube(m.plastic, [[555, 420, 1080], [505, 440, 1200], [520, 500, 1320]], 6);

  // Makaralar arası tel
  const w = (a, b) => z.tube(m.brass, [a, b], 1.1, 2); w([557, 432, 1645], [613, 400, 1583]);
  // Kapak: yukarı açılır
  const c = R.part('Üst kapak', { cover: 1 });
  c.ext(m.grey, 'x', poly([[285, 1800], [870, 1800], [870, 1962], [340, 1985], [262, 1985], [250, 1960], [250, 1800]]), 70, 1060, 10);
  c.ext(m.grey, 'x', poly([[262, 1400], [386, 1400], [386, 1810], [262, 1810]]), 70, 84, 2).ext(m.grey, 'x', poly([[262, 1400], [386, 1400], [386, 1810], [262, 1810]]), 1046, 1060, 2);
  const cd = R.part('Ön cam kapak', { cover: 1, hinge: 1, at: [0, 262, 1962] }); cd.g.userData.open = [-1.75, 0, 0]; for (const x of [78, 1052]) c.tube(m.steel, [[x, 268, 1500], [x, 266, 1790]], 5, 2).cyl(m.dark, 'z', [x, 268, 1480], 9, 170);
  cd.ext(m.grey, 'y', rr(70, 1060, -575, 10, 16), -34, -8, 7, [rr(150, 985, -505, -185, 34)]);
  cd.box(m.smoke, 146, 989, -20, -14, -509, -181, 1).box(m.black, 145, 165, -14, -8, -505, -185, 1);
  cd.text('Sodick', 160, -35.2, -135, 74, { font: '"Arial Black", Arial, sans-serif', w: 900, c: '#3a3e42' });
  // Dielektrik ünitesi
  const e = R.part('Dielektrik ünitesi');
  e.box(m.grey, 1072, 1895, 40, 2090, 60, 400, 8).box(m.black, 1090, 1880, 60, 2070, 30, 64, 2).box(m.dark, 1240, 1430, 60, 210, 398, 404, 2);
  e.box(m.grey, 1470, 1895, 40, 330, 395, 520, 8).box(m.grey, 1555, 1895, 48, 320, 500, 1010, 10); gauge(e, 1805, 50, 930, 34); gauge(e, 1805, 50, 835, 34);
  const per = []; for (let i = 0; i < 24; i++) for (let j = 0; j < 5; j++) if (Math.floor(i / 4) % 2 === 0) per.push(rr(420 + i * 62, 455 + i * 62, 560 + j * 72, 600 + j * 72, 3));
  e.ext(m.grey, 'x', rr(326, 1360, 398, 960, 4), 1872, 1892, 2, per.filter(p => p.getPoints()[0].x < 1300));
  e.box(m.navy, 1100, 1470, 560, 1080, 400, 1060, 10); e.louvY(m.black, 1130, 1440, 559, 480, 700, 8); warn(e, 1300, 558, 930, 90, 50); e.box(m.black, 1150, 1270, 535, 562, 850, 890, 8);
  e.cyl(m.dark, 'z', [1610, 520, 400], 85, 60).cyl(m.black, 'z', [1610, 520, 460], 72, 230); for (let i = 0; i < 14; i++) { const a = i / 14 * 6.283; e.box(m.black, 1610 + Math.cos(a) * 76 - 4, 1610 + Math.cos(a) * 76 + 4, 520 + Math.sin(a) * 76 - 4, 520 + Math.sin(a) * 76 + 4, 475, 670, 1); } e.rev(m.orange, 'z', [1610, 520, 690], [[78, 0], [78, 22], [40, 34], [0, 34]]);
  for (const y of [820, 1130]) { e.cyl(m.plastic, 'z', [1680, y, 400], 128, 470, 48, 10).cyl(m.dsteel, 'z', [1680, y, 860], 132, 26).cyl(m.dsteel, 'z', [1680, y, 886], 20, 40); }
  e.tube(m.plastic, [[1610, 520, 500], [1500, 600, 470], [1480, 1000, 460], [1560, 1130, 450]], 22).tube(m.plastic, [[1230, 300, 700], [1330, 420, 560], [1500, 430, 480], [1610, 440, 450]], 24);
  e.box(m.grey, 1100, 1895, 1380, 2180, 400, 1960, 12); e.louvY(m.dark, 1180, 1420, 1379, 1500, 1800, 12); e.louvX(m.dark, 1896, 1500, 1760, 700, 940, 9); e.louvX(m.dark, 1896, 1500, 1760, 1500, 1800, 10); e.box(m.dark, 1890, 1900, 2050, 2075, 1100, 1240, 3);
  for (const [a, b] of [[1110, 1500], [1504, 1885]]) e.box(m.grey, a, b, 2176, 2186, 430, 1930, 4); e.bolts('x', [[1893, 1400, 440], [1893, 2160, 440], [1893, 1400, 1920], [1893, 2160, 1920]], 9, m.dsteel);
  f.box(m.grey, 90, 1040, 1756, 1766, 470, 1930, 4); f.louvY(m.dark, 200, 480, 1768, 600, 900, 10); f.box(m.black, 565, 568, 1764, 1768, 470, 1930, .5);
  // Kumanda kolu ve LN2W kumanda
  const k = R.part('Kumanda');
  k.box(m.grey, 1050, 1250, 880, 1060, 1840, 1950, 10);
  const arm = k.part('Kol', { at: [1160, 960, 1850], rot: [0, 0, -1.06] }); arm.ext(m.grey, 'z', rr(-70, 760, -65, 65, 60), 0, 80, 10);
  const pn = k.part('LN2W', { at: [1490, 345, 1560], rot: [0, 0, -.2] });
  pn.cyl(m.black, 'z', [0, 0, 262], 62, 32).ext(m.lgrey, 'x', poly([[-75, 262], [70, 262], [70, 40], [20, -160], [-60, -190], [-75, -118]]), -270, 270, 12);
  pn.ext(m.lgrey, 'x', poly([[-70, -118], [-20, -240], [-190, -330], [-215, -302], [-215, -276]]), -270, 270, 8); for (let i = 0; i < 4; i++) for (const q of [-1, 1]) pn.box(m.dsteel, q < 0 ? -205 : 70, q < 0 ? -70 : 205, -77, -74, -104 + i * 5, -101.5 + i * 5, .4);
  pn.box(m.grey, -205, 205, -83, -70, -84, 211, 6).box(m.dark, -188, 188, -84, -76, -72, 201, 3);
  pn.live(scrLn2w, -183, 183, -84.4, -68, 197, { q: 3.4, glow: 1, screen: 1 });
  stopBtn(pn, -236, -76, 234, 15); pn.box(m.gold, -193, -99, -77.5, -74, 219, 249, 1).text('LN2W', -190, -78, 221, 20, { style: 'italic', c: '#e8c98a', bg: '#26241f', w: 700 });
  pn.box(m.key, 72, 242, -77, -74, 216, 252, 1).text('SOURCE', 92, -77.4, 243, 6, { c: '#333', w: 700 }).text('POWER', 180, -77.4, 243, 6, { c: '#333', w: 700 });
  push(pn, 'power:off', 96, -80, 231, 32, 20, m.red, 'OFF'); push(pn, 'power:on', 134, -80, 231, 32, 20, m.oxide, 'ON'); push(pn, 'hold', 182, -80, 231, 32, 20, m.red, 'OFF'); push(pn, 'start', 220, -80, 231, 32, 20, m.green, 'ON');
  pn.text('Sodick', -52, -77.4, -119, 26, { w: 900, c: '#a8863e', font: '"Arial Black", Arial, sans-serif', wrap: undefined });
  const kb = pn.part('Klavye', { at: [0, -145, -194], rot: [-.742, 0, 0] });
  kb.box(m.dark, -255, 255, -9, 4, -82, 82, 4); kb.live(keyLn2w, -248, 248, -9.6, -76, 76, { q: 3.4 });
  // El kumandası: ekranın sağında askıda
  const rm = pn.part('El kumandası', { at: [312, -70, 20], rot: [.12, 0, -.15] }); rm.box(m.black, -38, 38, -34, 0, -150, 70, 10).box(m.dark, -46, 46, -6, 10, -60, 30, 6); stopBtn(rm, 0, -34, 46, 13); rm.live(remSodick, -28, 28, -34.6, -138, 18, { q: 6 }); pn.tube(m.cable, [[312, -76, -132], [314, -90, -220], [290, -40, -330], [240, 20, -400]], 6, 30);
  k.box(m.dark, 1330, 1650, 380, 470, 1200, 1216, 5).tube(m.plastic, [[1500, 400, 1300], [1440, 300, 1050], [1330, 120, 760], [1310, 130, 600], [1420, 260, 480]], 9);
  const sim = wireSim(R, { w: [wx, wy], c: [690, 405], top: 900, th: 40, x0: 480, x1: 905, ym: 115, zl: 893, zu: 948, r: .55, hole: 2, uv: 40, low: lo, up: z, strokes: { X: 350, Y: 250 }, tank: null });
  R.done();
  return {
    root: R, w: 1895, center: [950, 1000, 900], close: { at: [660, 400, 1010], d: 1050, dir: [.3, -1, .72] }, panel: { at: [1490, 270, 1510], d: 1150, dir: [-.2, -.98, .3] }, lamp: [613, 330, 1220], sim, wire: 1,
    cfg: { kind: 'wire', home: { X: 0, Y: 0, U: 0, V: 0 }, rapid: 900, feed: 3, jog: 600, limit: {}, tools: [[-1, 'C001  014 014 2215 000 282 +040.0 8.0'], [-1, 'H000  +0.0100'], [-1, 'H001  +0.1450'], [-1, 'Tel   0.25 pirinc']] },
  };
}
