import { Part, mat as m, poly, rr, circ, warn, estop, gauge, plate, push, stopBtn, sign, caution } from './kit.js';
import { scrFanuc, softFanuc, mdiFanuc, opFanuc } from './panels.js';
import { latheStock, jet, lerp } from './sim.js';
// SMEC SL 2500M. Zemin 3125 × 1610 (konveyörle 4230), punta yüksekliği 1021, ayna 10", 12 istasyon BMT65, X245 Z540
export function smec() {
  const R = new Part('SMEC SL 2500M'), N = m.char, W = m.white, sy = 640, sz = 1021;
  const f = R.part('Şase');
  f.box(N, 40, 3085, 90, 1580, 130, 470, 10).box(m.black, 760, 3050, 20, 700, 60, 350, 8).box(m.dark, 780, 3030, 40, 680, 340, 356, 2);
  for (const x of [140, 1500, 2960]) for (const y of [180, 1480]) f.cyl(m.dsteel, 'z', [x, y, 0], 55, 18).cyl(m.dsteel, 'z', [x, y, 0], 24, 140);
  // Eğik yatak: 45° yerel eksen (Y yukarı-arka = X ekseni, Z yüzey dışı)
  const S = R.part('Eğik yatak', { at: [0, sy, sz], rot: [Math.PI / 4, 0, 0] });
  S.ext(m.sgrey, 'x', poly([[-330, -430], [620, -430], [620, -300], [-330, -300]]), 1080, 2960, 8);
  for (const y of [-250, 30, 330]) S.box(m.ground, 1090, 2950, y - 48, y + 48, -302, -268, 3); S.cyl(m.steel, 'x', [1090, 180, -262], 22, 1850);
  f.ext(m.sgrey, 'x', poly([[474, 430], [1500, 430], [1500, 1180], [1180, 1240], [880, 940], [660, 720], [600, 590], [474, 484]]), 1080, 2960, 10);
  // İş mili kutusu, ayna
  const hs = R.part('İş mili kutusu');
  hs.box(m.castL, 260, 900, 400, 900, 560, 1290, 14).cyl(m.dark, 'x', [900, sy, sz], 175, 60, 64, 8).cyl(m.dsteel, 'x', [150, sy, sz], 90, 130).cyl(m.dsteel, 'x', [60, sy, sz], 62, 100).cyl(m.cast, 'x', [280, 1120, 640], 130, 420).box(m.dark, 180, 262, 500, 1260, 520, 1160, 14);
  const ch = R.part('Ayna', { at: [960, sy, sz] });
  ch.rev(m.ground, 'x', [0, 0, 0], [[0, 0], [118, 0], [127, 8], [127, 96], [120, 104], [40, 104], [40, 60], [0, 60]], 72);
  for (let i = 0; i < 3; i++) { const j = ch.part('Çene', { rot: [i * 2.0944, 0, 0] }); j.box(m.black, 100, 106, -19, 19, 42, 126, 1).box(m.dsteel, 104, 128, -18, 18, 48, 122, 2).ext(m.steel, 'x', poly([[-22, 46], [22, 46], [22, 118], [-22, 118]]), 126, 158, 3).ext(m.steel, 'x', poly([[-22, 31], [0, 27], [22, 31], [22, 84], [-22, 84]]), 156, 186, 2).bolts('x', [[156, 0, 102], [184, 0, 62]], 8, m.oxide, 4); }
  for (let i = 0; i < 3; i++) { const a = i * 2.0944 + 1.047; ch.bolts('x', [[103, 90 * Math.cos(a - .25), 90 * Math.sin(a - .25)], [103, 90 * Math.cos(a + .25), 90 * Math.sin(a + .25)]], 9, m.oxide, 4); }
  // Parça
  const st = latheStock(ch, 358);
  // Taret arabası (Z), kızak (X)
  const cz = R.part('Z arabası', { at: [0, sy, sz], rot: [Math.PI / 4, 0, 0] });
  cz.box(m.castL, 1480, 2010, -330, 440, -268, -205, 8).box(m.inox, 1300, 1482, -300, 400, -262, -225, 2).box(m.inox, 2008, 2300, -300, 400, -262, -225, 2); for (const y of [-190, 290]) cz.box(m.ground, 1520, 1980, y - 40, y + 40, -206, -178, 3); cz.box(m.castL, 1560, 1930, 440, 560, -240, -80, 8);
  const cx = cz.part('X kızağı');
  cx.box(m.castL, 1560, 1950, 120, 620, -180, -120, 8);
  const D = 330, dx = 1330; // disk merkezi: punta ekseninden X yönünde
  cx.ext(m.dark, 'x', poly([[D - 190, -130], [D + 190, -130], [D + 215, -60], [D + 200, 130], [D + 130, 190], [D - 130, 190], [D - 200, 130], [D - 215, -60]]), 1540, 1960, 16).rev(m.ground, 'x', [1440, D, 0], [[120, 0], [120, 40], [150, 60], [150, 105], [0, 105]], 60).box(m.dark, 1960, 2130, D - 90, D + 90, -80, 110, 14).cyl(m.black, 'x', [2130, D, 15], 75, 120);
  cx.rev(m.dark, 'z', [1680, D - 70, 186], [[0, 0], [70, 0], [70, 10], [0, 14]], 48).rev(m.dark, 'z', [1830, D + 80, 186], [[0, 0], [70, 0], [70, 10], [0, 14]], 48); cx.bolts('z', [1570, 1930].flatMap(x => [D - 110, D + 110].map(y => [x, y, 188])), 9);
  const tr = cx.part('Taret', { at: [dx, D, 0] }), P = []; for (let i = 0; i < 12; i++) { const a = (i + .5) * Math.PI / 6; P.push([205 * Math.cos(a), 205 * Math.sin(a)]); }
  tr.ext(m.dsteel, 'x', poly(P), 0, 112, 5).rev(m.ground, 'x', [-14, 0, 0], [[0, 0], [100, 0], [112, 6], [112, 16], [0, 16]], 60).rev(m.dark, 'x', [-30, 0, 0], [[0, 0], [52, 0], [58, 6], [58, 18], [0, 18]], 48); for (let i = 0; i < 12; i++) tr.cyl(m.oxide, 'x', [-3, 160 * Math.cos(i * Math.PI / 6 + .26), 160 * Math.sin(i * Math.PI / 6 + .26)], 7, 5, 14);
  // İstasyonlar: 0 kesen (yerel -Y, punta eksenine bakar)
  const kinds = [], stn = []; const station = (i, kind) => { // kind: od | bore | drill
    if (kinds[i] === kind) return; kinds[i] = kind; if (stn[i]) tr.g.remove(stn[i].g); const s = stn[i] = new Part('İstasyon ' + (i + 1), tr, { rot: [i * Math.PI / 6, 0, 0] }), y = -198; tr.kids.pop();
    if (kind === 'od') { s.box(m.oxide, 8, 106, y - 62, y + 2, -46, 46, 5).box(m.dsteel, -58, 60, y - 68, y - 42, -25, 0, 2).box(m.gold, -60, -46, y - 71, y - 58, -21, 0, 1).bolts('y', [[25, y - 66, -34], [88, y - 66, -34], [88, y - 66, 24]], 9); s.box(m.oxide, 8, 106, y - 72, y - 40, 3, 30, 3).cyl(m.brass, 'x', [2, y - 30, 30], 6, 10, 12); }
    else if (kind === 'bore') s.box(m.oxide, 6, 110, y - 84, y + 2, -44, 44, 8).cyl(m.ground, 'x', [-10, y - 42, 0], 34, 20).cyl(m.steel, 'x', [-120, y - 42, 0], 12.5, 120).box(m.gold, -124, -114, y - 35, y - 25, -5, 0, .8).bolts('z', [[30, y - 42, 43], [58, y - 42, 43], [86, y - 42, 43]], 7);
    else s.box(m.dsteel, 4, 112, y - 96, y + 2, -48, 48, 8).cyl(m.ground, 'x', [-40, y - 48, 0], 31, 46, 40).cyl(m.oxide, 'x', [-62, y - 48, 0], 25, 24, 12).rev(m.gold, 'x', [-118, y - 48, 0], [[0, 0], [6, 3], [6, 58], [0, 58]], 20).bolts('z', [[24, y - 78, 47], [92, y - 78, 47], [24, y - 16, 47], [92, y - 16, 47]], 8);
    s.done();
  };
  // Punta
  const G = m.slate; const ts = R.part('Punta', { at: [290, sy, sz], rot: [Math.PI / 4, 0, 0] });
  ts.box(G, 2060, 2500, -290, 70, -268, -205, 8).ext(G, 'x', poly([[-190, -225], [60, -225], [104, -60], [104, 40], [62, 104], [-62, 104], [-104, 62], [-112, -50], [-190, -130]]), 2092, 2460, 14);
  // Siyah koruma diski, taşlanmış pinol, sekiz köşe kapak, conta
  const okt = r => poly(Array.from({ length: 8 }, (_, i) => [r * Math.cos((i + .5) * Math.PI / 4), r * Math.sin((i + .5) * Math.PI / 4)]));
  ts.ext(m.black, 'x', okt(108), 2074, 2096, 4).cyl(m.lime, 'x', [2069, 0, 0], 76, 6, 48).cyl(m.ground, 'x', [1960, 0, 0], 72, 112, 56).rev(m.oxide, 'x', [1926, 0, 0], [[0, 0], [106, 0], [110, 4], [110, 12], [106, 14], [106, 18], [110, 20], [110, 34], [0, 34]], 64).cyl(m.steel, 'x', [1914, 0, 0], 8, 14, 16);
  ts.bolts('x', [[2074, 72, 72], [2074, -72, 72], [2074, 72, -72], [2074, -72, -72]], 7).box(m.dark, 2150, 2330, -20, 40, 102, 110, 4).cyl(m.steel, 'z', [2185, -40, 102], 14, 5, 24).cyl(m.steel, 'z', [2185, 62, 100], 6, 5, 14);
  ts.cyl(m.dark, 'x', [2456, 0, 10], 92, 150, 48).cyl(m.black, 'x', [2600, 0, 30], 42, 50, 32).box(m.sgrey, 2180, 2400, -204, -188, -205, -120, 3).box(m.sgrey, 2060, 2300, -440, -286, -268, -170, 4); ts.bolts('y', [[2090, -442, -250], [2270, -442, -250], [2090, -442, -190], [2270, -442, -190], [2180, -442, -250], [2180, -442, -190]], 7, m.dsteel);
  // İç saclar
  const ic = R.part('İç saclar', { cover: 1 });
  ic.box(m.lgrey, 2820, 2832, 200, 1500, 470, 1760, 1).box(m.lgrey, 918, 2825, 1488, 1500, 1200, 1760, 1);
  // Ayna tarafındaki sac ve talaş bandı çalışma alanında da görünür
  const bl = R.part('Ayna bölmesi');
  bl.ext(m.white, 'x', rr(200, 1500, 470, 1760, 0), 912, 922, 1, [circ(sy, sz, 180)]);
  // Ayna muhafazası (siyah yarım halka), yıkama borusu, LED lamba, arka pervaz
  const halka = (r0, r1, a0, a1) => { const P = [], n = 28; for (let i = 0; i <= n; i++) { const a = a0 + (a1 - a0) * i / n; P.push([sy + r1 * Math.cos(a), sz + r1 * Math.sin(a)]); } for (let i = n; i >= 0; i--) { const a = a0 + (a1 - a0) * i / n; P.push([sy + r0 * Math.cos(a), sz + r0 * Math.sin(a)]); } return poly(P); };
  bl.ext(m.black, 'x', halka(148, 186, .1, 3.9), 920, 965, 2).ext(m.black, 'x', halka(138, 162, .2, 3.8), 960, 1040, 2);
  bl.cyl(m.black, 'x', [920, 480, 1270], 46, 16, 40).box(m.black, 930, 985, 455, 505, 1220, 1295, 6).tube(m.dsteel, [[962, 462, 1228], [968, 420, 1185], [972, 388, 1125], [972, 384, 1040], [968, 402, 965], [962, 440, 912]], 19, 60).rev(m.steel, 'z', [961, 456, 1214], [[21, 0], [25, 0], [25, 14], [21, 14]], 32);
  bl.box(m.black, 922, 1000, 420, 530, 820, 915, 10).cyl(m.black, 'y', [965, 372, 850], 44, 70, 40).cyl(m.lgrey, 'x', [920, 380, 830], 44, 5, 40).bolts('x', [[925, 360, 850], [925, 400, 850], [925, 380, 808]], 6, m.dsteel);
  bl.box(m.dark, 919, 924, 300, 520, 1395, 1640, 1).box(m.silver, 926, 972, 315, 505, 1500, 1625, 8).box(m.lgrey, 970, 976, 330, 490, 1512, 1613, 2); for (let i = 0; i < 4; i++) for (let j = 0; j < 3; j++) bl.cyl(m.lamp, 'x', [975, 354 + i * 37, 1530 + j * 32], 11, 4, 16);
  bl.ext(m.white, 'x', poly([[1130, 1740], [1130, 1430], [905, 1160], [955, 1118], [1195, 1405], [1195, 1740]]), 920, 960, 3).ext(m.lgrey, 'x', poly([[1195, 1740], [1195, 1400], [900, 1050], [935, 1020], [1255, 1395], [1255, 1740]]), 920, 1010, 3);
  bl.bolts('x', [[922, 250, 1660], [922, 250, 1300], [922, 250, 1000], [922, 250, 700], [922, 780, 1500], [922, 780, 1330], [922, 1040, 1600], [960, 1165, 1600], [960, 1080, 1300], [922, 700, 620]], 9, m.dsteel);
  bl.ext(m.sgrey, 'x', poly([[150, 640], [205, 474], [215, 474], [165, 640]]), 920, 2820, 0).box(m.dark, 920, 2820, 200, 470, 420, 432, 1).box(m.inox, 1180, 2020, 560, 625, 655, 668, 2).cyl(m.steel, 'x', [1000, 128, 505], 9, 650);
  // Menteşeli talaş bandı
  bl.box(m.inox, 925, 2815, 222, 452, 470, 478, 0); for (let i = 0; i < 30; i++) { const x = 950 + i * 63; for (let j = 0; j < 6; j++) bl.cyl(j % 2 ? m.steel : m.dsteel, 'y', [x, 224 + j * 38, 479], 6, 36, 10); if (i % 7 === 3) bl.box(m.steel, x + 24, x + 29, 235, 440, 478, 504, 0); }
  // Sağ duvardaki örgülü hortumlar
  for (let i = 0; i < 4; i++) ic.tube(m.dsteel, [[2700 + i * 14, 820 + i * 26, 1735], [2705 + i * 14, 810 + i * 26, 1600], [2740 + i * 8, 700 + i * 24, 1450], [2790, 560 + i * 22, 1330], [2780, 500 + i * 22, 1220], [2740, 520 + i * 20, 1130]], 11, 50);
  ic.box(m.lgrey, 2816, 2822, 420, 900, 980, 1600, 1).box(m.grey, 2812, 2818, 560, 660, 1500, 1570, 2);
  // Dış kabin
  const c = R.part('Kabin', { cover: 1 });
  // Üst ön kenarı pahlı uzun kutu
  const pah = (mt, x0, x1, y0, y1, z0, z1, k, b = 8) => c.ext(mt, 'x', poly([[y0, z0], [y1, z0], [y1, z1], [y0 + k, z1], [y0, z1 - k]]), x0, x1, b);
  const L = { rot: [0, 0, -Math.PI / 2] }, yan = (z) => ({ wrap: { at: [-1.4, 0, 0], rot: L.rot } });
  pah(N, 0, 330, 105, 1500, 470, 1800, 70); pah(W, 330, 776, 118, 1500, 486, 1760, 60).box(N, 330, 776, 112, 1500, 470, 486, 3).box(m.dark, 336, 772, 116.5, 119, 1240, 1243, .4).cyl(m.dsteel, 'y', [590, 112, 1175], 10, 8, 20).box(m.dark, 336, 772, 116.5, 119, 545, 547, .4);
  c.box(N, 0, 3100, 100, 140, 380, 486, 8).box(N, 776, 1760, 105, 150, 470, 640, 6); c.box(N, 768, 776, 180, 1490, 1755, 1802, 1);
  pah(W, 1736, 3100, 88, 1500, 650, 1806, 70, 10); c.box(N, 1736, 3100, 92, 1500, 470, 652, 8).box(N, 0, 3100, 1490, 1560, 470, 1800, 8).box(m.black, 772, 777, 103, 112, 470, 1740, 1);
  // Kumanda altında alet rafı
  c.box(m.dark, 1830, 2560, 84, 92, 800, 930, 8).box(W, 1830, 2560, 30, 92, 780, 802, 4).box(m.white, 1770, 1800, 82, 90, 830, 910, 3);
  // Sol ön dikme: SMEC plakası, üç manometre, vana gözü, uyarı etiketleri
  plate(c, 95, 103.4, 1600, 170, 72, 'SMEC', 0); for (const [x, t] of [[78, 'CHUCK'], [165, 'TAILSTOCK'], [252, 'BRAKE']]) { gauge(c, x, 105, 1470, 38); c.face((q, w, H) => { q.fillStyle = '#f6f4f2'; q.fillRect(0, 0, w, H); q.strokeStyle = '#c91d24'; q.lineWidth = 1; q.strokeRect(.5, .5, w - 1, H - 1); q.fillStyle = '#c91d24'; q.font = `700 ${H * .36}px Arial`; q.textAlign = 'center'; q.fillText(t, w / 2, H * .44); q.fillStyle = '#555'; q.fillRect(w * .1, H * .62, w * .8, H * .12); }, x - 38, x + 38, 103.6, 1398, 1424, { q: 4 }); }
  c.ext(m.black, 'y', rr(95, 285, 1130, 1290, 18), 98, 106, 1); for (const [x, z] of [[135, 1248], [190, 1250], [245, 1246], [150, 1196], [205, 1188], [255, 1192]]) c.cyl(m.oxide, 'y', [x, 76, z], 13, 26, 16).cyl(m.dsteel, 'y', [x, 62, z], 6, 16, 12);
  caution(c, 70, 103.4, 910, 120, 200, 'SAFETY PRECAUTIONS'); caution(c, 196, 103.4, 935, 112, 175, 'DANGER'); caution(c, 70, 103.4, 700, 120, 195, 'GÜVENLİK ÖNLEMLERİ'); caution(c, 196, 103.4, 735, 112, 185, 'DİKKAT!');
  // Sol yan: havalandırma, çubuk deliği kapağı, motor muhafazası, etiketler
  c.box(m.dark, -4, 2, 190, 1420, 640, 1715, 1).box(N, -8, 0, 194, 1416, 644, 1711, 3); c.louvX(m.black, -8, 1080, 1290, 860, 1570, 24); c.box(m.dark, -11, -6, 430, 850, 700, 1400, 1).box(N, -14, -8, 433, 847, 703, 1397, 2);
  c.cyl(m.black, 'x', [-17, sy, sz], 128, 8, 64).cyl(m.dsteel, 'x', [-22, sy, sz], 66, 10, 48).cyl(m.black, 'x', [-24, sy, sz], 33, 4, 40).cyl(m.dsteel, 'x', [-18, sy, 1330], 9, 6, 20);
  c.ext(N, 'y', poly([[2, 140], [-190, 140], [-190, 600], [-170, 640], [2, 660]]), 620, 1420, 8); for (let i = 0; i < 12; i++) for (let j = 0; j < 7; j++) c.box(m.black, -192, -188, 690 + j * 92 + (i % 2) * 24, 745 + j * 92 + (i % 2) * 24, 200 + i * 31, 211 + i * 31, 1);
  for (const [y, z, w, h, t, p] of [[600, 1560, 120, 66, 'UYARI!', 1], [600, 1482, 120, 72, 'UYARI!', 1], [420, 1470, 130, 66, 'TEHLİKE!', 1], [420, 1398, 130, 66, 'TEHLİKE!', 1], [418, 1326, 130, 66, 'DANGER', 1], [418, 1254, 130, 66, 'DANGER', 1], [418, 1090, 120, 155, 'GÜVENLİK ÖNLEMLERİ'], [418, 925, 120, 155, 'DİKKAT!']]) caution(c, -y, -8.2, z, w, h, t, { pic: p, wrap: { at: [0, 0, 0], rot: L.rot } });
  // Arkada elektrik panosu, üstünde kaldırma halkası; üst arkada beyaz soğutma kutusu
  c.box(N, 80, 1700, 1560, 1900, 300, 1770, 10).box(m.dark, 78, 82, 1880, 1884, 310, 1760, .5).box(m.steel, 74, 84, 1660, 1780, 380, 430, 6).box(m.yellow, 78, 81, 1700, 1760, 445, 456, .5); c.louvX(m.black, 79, 1600, 1680, 1400, 1600, 10); for (const x of [200, 1580]) c.cyl(m.steel, 'z', [x, 1720, 1768], 10, 24).tube(m.steel, Array.from({ length: 17 }, (_, i) => [x, 1720 + 26 * Math.sin(i * Math.PI / 8), 1816 - 26 * Math.cos(i * Math.PI / 8)]), 7, 40);
  // Sağ yan: bakım kapağı, yağlama ünitesi gözü
  const sag = { at: [3102, 0, 0], rot: [0, 0, Math.PI / 2] }; c.box(m.dark, 3099, 3102, 330, 800, 960, 1610, .5).box(W, 3100, 3104, 334, 796, 964, 1606, 1); for (const y of [450, 660]) c.cyl(m.dsteel, 'x', [3102, y, 1540], 11, 7, 20); c.box(m.dark, 3103, 3106, 535, 600, 1440, 1462, 1);
  c.box(m.lgrey, 3099, 3103, 1130, 1470, 740, 1660, 30).box(W, 3098, 3101.5, 1140, 1460, 760, 1650, 1).box(m.black, 3100, 3180, 1230, 1360, 780, 1010, 8).box(m.yellow, 3179, 3182, 1240, 1350, 820, 920, 1).box(m.yellow, 3179, 3182, 1240, 1350, 945, 975, 1).cyl(m.steel, 'x', [3150, 1400, 985], 18, 12, 24).tube(m.black, [[3140, 1235, 960], [3140, 1190, 965], [3110, 1170, 965]], 7, 14);
  c.face((q, w, H) => { q.fillStyle = '#f8f8f6'; q.fillRect(0, 0, w, H); q.strokeStyle = '#444'; q.lineWidth = .8; for (let i = 0; i < 6; i++) q.strokeRect(w * (.08 + (i % 2) * .46), H * (.05 + Math.floor(i / 2) * .32), w * .38, H * .24); }, 880, 1040, -1, 1330, 1620, { q: 3, wrap: sag });
  // Kapı (sola kayar)
  const d = R.part('Kapı', { cover: 1, slide: [-772, 0, 0] });
  d.ext(N, 'y', rr(782, 1722, 640, 1690, 8), 62, 100, 5, [rr(1130, 1640, 1010, 1545, 40)]).box(m.red, 1722, 1734, 58, 104, 500, 1740, 2).ext(m.black, 'y', rr(1106, 1664, 986, 1569, 52), 57, 66, 3, [rr(1132, 1638, 1012, 1543, 38)]).box(m.smoke, 1120, 1650, 74, 78, 1000, 1555, 0).box(m.dark, 1010, 1500, 59.5, 62, 690, 692, .3).box(m.dark, 1010, 1500, 59.5, 62, 900, 902, .3).box(m.dark, 1010, 1012, 59.5, 62, 690, 902, .3).box(m.dark, 1498, 1500, 59.5, 62, 690, 902, .3);
  // Ön üst pah ve tavan kapıyla birlikte kayar, açıkken beyaz ve siyah bölümün üstünde durur
  const tavan = k => poly([[62 - k, 1684], [62 - k, 1752], [132 - k, 1822 + k], [1490, 1822 + k], [1490, 1804], [140, 1804], [80, 1744], [80, 1684]]);
  d.ext(N, 'x', tavan(0), 782, 1722, 3).ext(m.red, 'x', tavan(3), 1722, 1734, 1);
  d.ext(m.dsteel, 'y', poly([[850, 1600], [1268, 1600], [1285, 1672], [850, 1672]]), 56, 62, 2); d.face((q, w, H) => { q.fillStyle = '#23262b'; q.fillRect(0, 0, w, H); q.fillStyle = '#d3222a'; q.beginPath(); q.moveTo(w * .46, 0); q.lineTo(w, 0); q.lineTo(w, H); q.lineTo(w * .53, H); q.fill(); q.fillStyle = '#e8eaec'; q.textBaseline = 'middle'; q.font = `700 ${H * .56}px Arial`; q.fillText('SMEC', w * .05, H * .54); q.font = `700 ${H * .42}px Arial`; q.fillText('SL 2500M', w * .57, H * .54); }, 856, 1262, 55.6, 1605, 1667, { q: 3 });
  d.tube(m.black, [[1690, 62, 1400], [1690, 20, 1400], [1690, 4, 1380], [1690, 0, 1340]], 15, 24).tube(m.black, [[1690, 62, 960], [1690, 20, 960], [1690, 4, 980], [1690, 0, 1020]], 15, 24).cyl(m.white, 'z', [1690, 0, 1020], 15, 320);
  for (let i = 0; i < 7; i++) caution(d, 930, 60.6, 1490 - i * 72, 120, 64, i > 4 ? 'WARNING' : i > 2 ? 'DANGER' : 'UYARI!', { pic: i < 5 }); for (let i = 0; i < 6; i++) caution(d, 820, 60.6, 1010 - i * 66, 100, 60, i > 3 ? 'WARNING' : 'UYARI!', { pic: i < 4 }); caution(d, 930, 60.6, 985, 120, 66, 'TEHLİKE!', { pic: 1 });
  // Kumanda
  const p = R.part('Fanuc kumanda', { cover: 1 });
  p.g.position.y = -70;
  // Sac kutu, LCD, MDI, alt pano, sağ plaka: fotoğraftaki yerleşim
  p.box(N, 1795, 2690, 62, 220, 985, 1730, 6).box(m.black, 1905, 2307, 56, 64, 1381, 1690, 3).box(m.dark, 2309, 2592, 56, 64, 1384, 1688, 3);
  p.box(m.yellow, 1967, 2268, 54.6, 57, 1672, 1685, .5).text('FANUC', 1978, 54.2, 1672.5, 10, { c: '#c4161c', w: 900 }).text('Series 0i-TF Plus', 2170, 54.2, 1673.5, 8, { c: '#111', w: 700, style: 'italic' }); p.live(scrFanuc, 1971, 2269, 54.4, 1422, 1646, { q: 3.8, glow: 1, screen: 1 }); p.live(softFanuc, 1969, 2271, 54.4, 1392, 1414, { q: 4 }); for (let i = 0; i < 8; i++) p.box(m.oxide, 2278, 2294, 53, 57, 1430 + i * 26, 1446 + i * 26, 2);
  p.box(m.dark, 1909, 1950, 53, 57, 1508, 1636, 2).box(m.black, 1911, 1962, 46, 57, 1450, 1500, 4).cyl(m.red, 'y', [1926, 38, 1476], 6, 12, 16); for (const [x, z] of [[1911, 1686], [2300, 1686], [1911, 1386], [2300, 1386], [2315, 1682], [2586, 1682], [2315, 1390], [2586, 1390]]) p.bolts('y', [[x, 56, z]], 4, m.oxide, 3);
  p.live(mdiFanuc, 2312, 2589, 55.4, 1387, 1685, { q: 4 });
  p.box(m.dark, 1905, 2443, 57, 64, 1033, 1380, 3).live(opFanuc, 1908, 2440, 56.4, 1036, 1377, { q: 4 }); stopBtn(p, 1974, 56, 1308, 29);
  // El çarkı
  p.cyl(m.dsteel, 'y', [1979, 50, 1149], 45, 6, 56).face((q, w, H) => { q.translate(w / 2, H / 2); q.fillStyle = '#1b1c1e'; q.beginPath(); q.arc(0, 0, w / 2, 0, 7); q.fill(); q.strokeStyle = '#dfe1e3'; for (let i = 0; i < 100; i++) { const a = i * Math.PI / 50, r = w * (i % 10 ? .455 : .43); q.lineWidth = .4; q.beginPath(); q.moveTo(Math.cos(a) * r, Math.sin(a) * r); q.lineTo(Math.cos(a) * w * .485, Math.sin(a) * w * .485); q.stroke(); } }, 1934, 2024, 49.4, 1104, 1194, { q: 6 }).cyl(m.black, 'y', [1979, 26, 1149], 34, 24, 48).text('SMEC', 1960, 25.4, 1143, 12, { c: '#f2f3f4', w: 700 }).cyl(m.black, 'y', [1983, 4, 1123], 6, 24, 20);
  // Anahtarlı şalterler
  for (const z of [1220, 1125]) p.cyl(m.steel, 'y', [2403, 50, z], 13, 7, 28).cyl(m.dsteel, 'y', [2403, 47, z], 8, 4, 20).box(m.black, 2402, 2404, 46.4, 48, z - 5, z + 5, .3); p.box(m.steel, 2401.5, 2404.5, 26, 48, 1208, 1232, 1).tube(m.steel, Array.from({ length: 13 }, (_, i) => [2403 + 9 * Math.sin(i * Math.PI / 6), 34, 1200 - 9 * Math.cos(i * Math.PI / 6)]), 1, 30);
  // Sağ plaka: SMEC yazısı (servis etiketi istenmedi)
  p.box(m.sgrey, 2446, 2584, 57, 64, 1072, 1380, 3).box(m.dark, 2456, 2574, 55.6, 58, 1084, 1370, 2); p.face((q, w, H) => { q.fillStyle = '#b9bec4'; q.fillRect(0, 0, w, H); q.fillStyle = '#1d4fa8'; q.textBaseline = 'middle'; q.font = `700 ${H * .56}px Arial`; q.fillText('SMEC', w * .03, H * .38); q.font = `400 ${H * .2}px Arial`; q.textAlign = 'right'; q.fillText('Smart One, Global One', w * .98, H * .84); }, 2469, 2561, 55, 1321, 1351, { q: 6 }).text('SMEC Machine Tools', 2478, 55, 1101, 6.5, { c: '#e6e8ea', w: 700 });
  p.tube(m.steel, [[2240, 100, 985], [2240, 100, 930]], 10, 4);
  // Üst: elektrik dolabı, ışıklı kule, yağ
  const e = R.part('Elektrik dolabı', { cover: 1 });
  e.box(W, 2280, 2960, 1080, 1480, 1800, 1937, 10);
  e.cyl(m.steel, 'z', [1830, 500, 1790], 11, 130); const tw = [0x2fd45a, 0xffc21a, 0xff2a1a].map((c, i) => { const q = m.green.clone(); q.color.set(c); q.emissive.set(c); q.emissiveIntensity = 0; e.cyl(q, 'z', [1830, 500, 1920 + i * 62], 19, 60); return q; });
  e.cyl(m.glass, 'z', [1830, 500, 1916], 24, 250, 32).cyl(m.steel, 'z', [1830, 500, 2164], 24, 8, 32);
  // Talaş konveyörü
  const k = R.part('Talaş konveyörü');
  k.ext(m.char, 'y', poly([[2900, 90], [3420, 90], [3760, 700], [3830, 740], [3850, 560], [3900, 520], [4120, 520], [4230, 700], [4230, 1060], [3700, 1060], [3620, 1000], [3300, 330], [2900, 330]]), 250, 700, 8).box(m.char, 3830, 4205, 205, 252, 850, 960, 6).box(m.char, 3780, 4100, 700, 830, 760, 930, 8).cyl(m.dsteel, 'y', [3930, 700, 850], 60, 170).box(m.dsteel, 3700, 3840, 236, 246, 905, 925, 3);
  k.face((q, w, H) => { q.fillStyle = '#f4f4f0'; q.fillRect(0, 0, w, H); q.fillStyle = '#444'; for (let i = 0; i < 3; i++) q.fillRect(w * .06, H * (.2 + i * .25), w * (.85 - i * .1), H * .08); }, 3710, 3900, 247.4, 990, 1035, { q: 3 }); k.ext(m.char, 'y', poly([[3860, 500], [4115, 500], [4060, 400], [3920, 400]]), 270, 680, 4); for (const [x, z] of [[3860, 720], [4110, 720], [3860, 1030], [4200, 1030]]) k.bolts('y', [[x, 249, z]], 7, m.dsteel);
  k.box(m.black, 3680, 4080, 330, 470, 1090, 1310, 8).box(m.dark, 3820, 3940, 380, 420, 1056, 1094, 3); [m.white, m.black, m.black, m.black].forEach((q, i) => k.cyl(m.steel, 'y', [3770 + i * 62, 322, 1250], 15, 8, 24).cyl(q, 'y', [3770 + i * 62, 308, 1250], 12, 16, 20)); k.cyl(m.orange, 'y', [3990, 322, 1160], 34, 8, 40); estop(k, 3990, 322, 1160, 17); sign(k, 'uyari', 3850, 328, 1124, 66, { bolt: 1 }); for (const z of [1130, 1262]) k.box(m.steel, 4064, 4084, 322, 332, z, z + 34, 2);
  k.ext(m.char, 'y', poly([[3740, 130], [4200, 130], [4330, 470], [4316, 470], [4190, 144], [3752, 144], [3694, 470], [3680, 470]]), 200, 740, 1).ext(m.char, 'y', poly([[3740, 130], [4200, 130], [4330, 470], [3680, 470]]), 196, 204, 1).ext(m.char, 'y', poly([[3740, 130], [4200, 130], [4330, 470], [3680, 470]]), 736, 744, 1).tube(m.dsteel, [[4318, 240, 440], [4480, 240, 520], [4480, 700, 520], [4318, 700, 440]], 12, 40); for (const x of [3790, 4150]) for (const y of [250, 690]) k.cyl(m.black, 'y', [x, y - 15, 65], 62, 30, 32); k.box(m.black, 3560, 3610, 420, 470, 60, 420, 4).box(m.black, 3480, 3690, 320, 570, 40, 70, 4); for (const x of [3500, 3670]) k.cyl(m.red, 'y', [x, 430, 30], 28, 30);
  // Ayak pedalları
  for (const x of [250, 450]) { // iki pedal: önü açık sarı muhafaza, içinde tırtıllı pedal
    const w = 82, U = (a, h) => [[x - a, 4], [x - a, h - 26], [x - a + 22, h], [x + a - 22, h], [x + a, h - 26], [x + a, 4]];
    k.ext(m.pedal, 'y', poly([...U(w, 142), ...U(w - 7, 135).reverse()]), -190, 20, 1).ext(m.pedal, 'y', poly(U(52, 118)), 16, 84, 4).box(m.dsteel, x - w - 22, x + w + 6, -60, 70, 2, 5, 0);
    k.ext(m.oxide, 'x', poly([[-168, 14], [-20, 14], [-20, 84], [-60, 82], [-168, 40]]), x - 55, x + 55, 3); for (let i = 0; i < 7; i++) k.box(m.black, x - 50, x + 50, -150 + i * 15, -143 + i * 15, 44 + i * 5.8, 52 + i * 5.8, 1);
  }
  for (const [x, t] of [[200, 'CLAMP'], [400, 'UNCLAMP']]) k.face((q, w, H) => { q.fillStyle = '#eceae2'; for (const y of [0, H * .52]) { q.beginPath(); q.roundRect(0, y, w, H * .48, 4); q.fill(); } q.strokeStyle = '#1c1c1c'; q.lineWidth = 1; q.textAlign = 'center'; q.textBaseline = 'middle'; q.font = `italic 700 ${H * .36}px Arial`; q.strokeText('CHUCK', w / 2, H * .25); q.strokeText(t, w / 2, H * .77, w * .94); }, x, x + 100, -143, -120, -50, { q: 5, wrap: { at: [0, 0, 0], rot: [-Math.PI / 2, 0, 0] } });
  R.done();
  const OFF = { od: [61, 48], bore: [107, 112], drill: [84, 106] }, kd = n => kinds[(n || 1) - 1] || 'od'; for (let i = 0; i < 12; i++) station(i, ['od', 'bore', 'od', 'drill'][i % 4]);
  let last = 0; const c4 = Math.SQRT1_2, su = jet(R, [() => { const y = cx.g.position.y + 105, x = 1335 + cz.g.position.x, z = 26; return [[x, sy + (y - z) * c4, sz + (y + z) * c4], [x - 62, sy + (y - 48) * c4, sz + (y - 44) * c4]]; }]);
  const sim = {
    prepare(cnc) { // takım türü: yalnız X0'da kesen matkap, açıklamasında iç / delik yazan delik kateri
      const by = {}; cnc.path.forEach(s => { if (!s.rapid && s.T) (by[s.T] ||= []).push(Math.abs(s.to.X)); }); for (let i = 0; i < 12; i++) { const x = by[i + 1], l = (cnc.text.toUpperCase().match(new RegExp('\\(T0*' + (i + 1) + '\\d\\d [^)]*')) || [''])[0]; station(i, x ? Math.max(...x) < .02 ? 'drill' : /\bIC\b|\bİÇ\b|BORE|DELIK K/.test(l) ? 'bore' : 'od' : ['od', 'bore', 'od', 'drill'][i % 4]); }
      cnc.cfg.tools = [...cnc.text.toUpperCase().matchAll(/\(T(\d\d)\d\d ([^)]*)\)/g)].filter((q, i, A) => A.findIndex(r => r[1] === q[1]) === i).map(q => [+q[1], `T${q[1]}  ${q[2]}`]); st.prepare(cnc); }, reset() { st.reset(); },
    cut(f, q, cnc) { const k = kd(cnc.T); if (cnc.T) st.cut(f, q, k, 6); },
    apply(cnc, dt) {
      const a = cnc.ax, k = cnc.toolT || 0, T = cnc.T || 1; let o = OFF[kd(T)], r = -(T - 1) * Math.PI / 6; if (k) { const n = cnc.nextT || 1, u = OFF[kd(last)], w = OFF[kd(n)], r0 = -((last || 1) - 1) * Math.PI / 6; let d = -(n - 1) * Math.PI / 6 - r0; d = Math.atan2(Math.sin(d), Math.cos(d)); const e = k * k * (3 - 2 * k); o = [lerp(u[0], w[0], e), lerp(u[1], w[1], e)]; r = r0 + d * e; } else last = T; cz.g.position.x = o[1] + a.Z; cx.g.position.y = a.X / 2 - o[0]; tr.g.rotation.x = r;
      if (cnc.spin && cnc.on) ch.g.rotation.x += cnc.spin * Math.min(1.7, cnc.S / 60 * 6.283 * dt); su(cnc.cool && cnc.on && !k); tw.forEach((q, i) => q.emissiveIntensity = cnc.on && (i === 0 ? cnc.run : i === 1 ? !cnc.run && !cnc.alarm : cnc.alarm) ? 1.6 : 0); st.flush();
    },
  };
  return {
    root: R, w: 4230, center: [2050, 700, 1060], dir: [-.42, -1, .42], close: { at: [1310, 680, 1070], d: 1350, dir: [.08, -1, .42] }, panel: { at: [2300, 60, 1370], d: 1650, dir: [-.12, -1, .06] }, lamp: [1350, 420, 1600], sim,
    cfg: { kind: 'lathe', home: { X: 260, Z: 160 }, rapid: 24000, smax: 3500, jog: 2500, limit: { X: [-12, 300], Z: [-370, 170] }, tool: 1, tools: [] },
  };
}
