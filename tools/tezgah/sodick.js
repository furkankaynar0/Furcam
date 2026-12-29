import { Part, mat as m, poly, rr, circ, warn, estop, gauge, flow, roller, spool, clearSpool, knob, push, stopBtn, sign } from './kit.js';
import { scrLn2w, keyLn2w, padSodick, remSodick } from './panels.js';
import { wireSim } from './sim.js';
// Sodick VZ300L. Gövde 1895 × 2180 × 1960, iç tank 810 × 650, tabla üstü yerden 900
export function sodick() {
  const R = new Part('Sodick VZ300L'), wx = 613, wy = 400;
  const f = R.part('Gövde');
  // Alt şase: önde kırık köşeli iki çıkıntı. Tank ve inen kapı Y'de geriye gelince değmesin diye 130 mm içeride
  f.ext(m.silver, 'z', poly([[25, 220], [55, 162], [330, 162], [390, 205], [690, 205], [750, 162], [1025, 162], [1058, 190], [1058, 1500], [25, 1500]]), 110, 440, 6);
  f.ext(m.silver, 'y', poly([[45, 60], [230, 60], [330, 112], [750, 112], [850, 60], [1040, 60], [1040, 116], [45, 116]]), 175, 1490, 4);
  f.box(m.black, 60, 1040, 190, 1480, 434, 467, 2);
  for (const x of [110, 980]) for (const y of [250, 1400]) f.cyl(m.dsteel, 'z', [x, y, 0], 45, 14).cyl(m.dsteel, 'z', [x, y, 0], 18, 70);
  f.box(m.yellow, 95, 125, 159, 165, 395, 415, 1);
  // Arka gövde (kolon + güç ünitesi)
  f.box(m.silver, 70, 1060, 860, 1760, 1185, 1960, 14).box(m.silver, 70, 1060, 960, 1760, 440, 1190, 6);  // altı geride: tank tablayla birlikte Y'de arkaya gelir
  f.louvX(m.dark, 69, 1300, 1650, 600, 900, 10);
  f.louvX(m.dark, 69, 1300, 1650, 1550, 1750, 7);
  // Tank ünitesi
  const t = R.part('Tank');
  t.ext(m.silver, 'x', poly([[0, 470], [820, 470], [820, 1165], [30, 1165], [0, 1135]]), 0, 92, 8);
  t.ext(m.silver, 'x', poly([[0, 470], [820, 470], [820, 1165], [30, 1165], [0, 1135]]), 1135, 1227, 8);
  t.box(m.char, 92, 1135, 4, 48, 470, 632, 4).box(m.black, 88, 100, 26, 50, 640, 1140, 1).box(m.black, 1127, 1139, 26, 50, 640, 1140, 1);
  t.box(m.dark, 1105, 1232, 95, 830, 1160, 1180, 5);
  t.box(m.inox, 88, 1139, 790, 812, 600, 1150, 2).box(m.inox, 88, 1139, 50, 800, 636, 652, 2);
  t.box(m.inox, 88, 100, 55, 800, 640, 1152, 2).box(m.inox, 1127, 1139, 55, 800, 640, 1152, 2);
  t.box(m.inox, 92, 1135, 48, 62, 640, 668, 2);
  for (let i = 0; i < 9; i++) t.box(m.black, 1124, 1128, 480 + i * 30, 492 + i * 30, 800, 1080, 2);
  t.bolts('x', [[100, 120, 1110], [100, 700, 1110], [100, 120, 720], [100, 700, 720]], 8, m.steel, 5);
  // Arka duvarda alt kol için kayar sızdırmazlık sacı
  t.box(m.steel, 200, 1030, 776, 792, 690, 850, 3);
  // Tabla çerçevesi
  const tb = R.part('Tabla');
  const hs = []; for (let i = 0; i < 12; i++) hs.push([265 + i * 64, 165], [265 + i * 64, 215], [265 + i * 64, 640], [265 + i * 64, 690]); for (let i = 0; i < 5; i++) hs.push([265, 270 + i * 72], [345, 270 + i * 72], [885, 270 + i * 72], [965, 270 + i * 72]);
  tb.ext(m.ground, 'z', rr(228, 1002, 128, 726, 6), 858, 900, 3, [rr(395, 835, 230, 572, 8)]);
  hs.forEach(([x, y]) => tb.cyl(m.black, 'z', [x, y, 899.2], 5, 1.2, 12, 0));
  for (const x of [270, 960]) for (const y of [175, 680]) tb.box(m.dsteel, x - 40, x + 40, y - 40, y + 40, 650, 860, 5);
  for (let i = 0; i < 9; i++) tb.cyl(m.black, 'y', [300 + i * 78, 126.5, 880], 7, 4, 14, 0);
  // Örnek parça ve pabuçlar

  const pb = tb.part('Pabuç'); for (const y of [335, 475]) { pb.box(m.oxide, 860, 975, y - 20, y + 20, 942, 962, 4).box(m.oxide, 945, 975, y - 18, y + 18, 900, 942, 2).cyl(m.steel, 'z', [925, y, 962], 8, 22).cyl(m.oxide, 'z', [925, y, 962], 14, 12, 6); }
  // Ön kapı (aşağı iner)
  const d = R.part('Tank kapısı', { slide: [0, 0, -395] });
  d.box(m.char, 92, 1135, 6, 30, 640, 1150, 5).box(m.dsteel, 92, 1135, 4, 32, 1146, 1154, 2);
  for (const x of [84, 1131]) d.ext(m.inox, 'x', poly([[10, 910], [10, 860], [-34, 822], [-48, 834], [-40, 852], [2, 910]]), x, x + 12, 1); d.cyl(m.inox, 'x', [70, -38, 838], 13, 1087);
  sign(d, 'kitap', 165, 4.6, 1062, 54); sign(d, 'uyari', 232, 4.6, 1064, 50); sign(d, 'yasak', 302, 4.6, 1058, 56);
  // Alt kol ve alt memeler
  const lo = R.part('Alt kol');
  lo.cyl(m.inox, 'y', [wx, wy + 25, 800], 48, 600).box(m.dsteel, wx - 55, wx + 55, wy + 330, wy + 392, 735, 865, 8);
  lo.box(m.oxide, wx - 42, wx + 42, wy - 58, wy + 345, 742, 800, 4).box(m.brown, wx - 46, wx + 30, wy + 34, wy + 330, 800, 822, 3).box(m.dsteel, wx - 58, wx - 40, wy - 20, wy + 6, 790, 822, 3).cyl(m.black, 'z', [wx, wy, 800], 45, 40, 56);
  // Alt kafa: köşeleri kırık plaka, dört cıvata, kubbe ve küçük nozul (fotoğraftan)
  const kk = (r, q) => poly([[wx - r + q, wy - r], [wx + r - q, wy - r], [wx + r, wy - r + q], [wx + r, wy + r - q], [wx + r - q, wy + r], [wx - r + q, wy + r], [wx - r, wy + r - q], [wx - r, wy - r + q]]); lo.ext(m.black, 'z', kk(41, 13), 838, 856, 2).ext(m.bronze, 'z', kk(37, 9), 856, 866, 1.5);
  for (const a of [-1, 1]) for (const b of [-1, 1]) lo.cyl(m.oxide, 'z', [wx + a * 26, wy + b * 26, 866], 6, 2.5, 20).cyl(m.black, 'z', [wx + a * 26, wy + b * 26, 868.5], 2.8, .4, 6, 0);
  lo.rev(m.bronze, 'z', [wx, wy, 866], [[0, 0], [27, 0], [23, 6], [15, 11], [13, 12], [0, 12]], 56).rev(m.black, 'z', [wx, wy, 877], [[0, 0], [13, 0], [13, 5], [8, 7], [8, 13], [6, 16], [0, 16]], 40);
  // Kafa: orta boşluk, sol makara kutusu, sağ debi kutusu
  const h = R.part('Kafa gövdesi');
  h.box(m.silver, 74, 330, 385, 865, 1235, 1830, 10).box(m.silver, 880, 1056, 385, 865, 1215, 1830, 10).box(m.black, 325, 885, 720, 868, 1170, 1840, 2);
  h.box(m.navy, 92, 316, 376, 388, 1385, 1815, 3).box(m.navy, 905, 1035, 376, 388, 1250, 1500, 3);
  for (const [a, b] of [[336, 440], [796, 874]]) h.bellowsZ(m.rubber, a, b, 690, 722, 1190, 1830, 26);
  h.box(m.lgrey, 440, 454, 655, 722, 1180, 1830, 2).box(m.lgrey, 782, 796, 655, 722, 1180, 1830, 2);
  h.box(m.dark, 96, 312, 366, 380, 1392, 1812, 3).bolts('y', [[104, 366, 1402], [304, 366, 1402], [104, 366, 1802], [304, 366, 1802]], 5, m.steel, 3); h.box(m.white, 122, 196, 362, 368, 1600, 1690, 1); sign(h, 'kitap', 112, 364, 1412, 44); h.box(m.steel, 262, 300, 340, 368, 1494, 1504, 2); h.box(m.white, 128, 200, 362, 368, 1700, 1766, 1); roller(h, m.plastic, 236, 366, 1772, 40, 78); h.box(m.dsteel, 276, 306, 290, 366, 1756, 1776, 2);
  h.rev(m.black, 'y', [178, 366 - 96, 1582], [[30, 0], [88, 0], [88, 7], [30, 7]], 64).rev(m.black, 'y', [178, 366 - 12, 1582], [[30, 0], [88, 0], [88, 7], [30, 7]], 64).cyl(m.brass, 'y', [178, 366 - 90, 1582], 68, 80, 56).cyl(m.plastic, 'y', [178, 366 - 99, 1582], 48, 4, 48).cyl(m.steel, 'y', [178, 366 - 124, 1582], 15, 124, 28).box(m.steel, 164, 192, 366 - 122, 366 - 112, 1577, 1587, 1); roller(h, m.plastic, 272, 366, 1452, 34, 40);
  h.live(padSodick, 200, 300, 384, 1258, 1366, { q: 5 });
  h.cyl(m.black, 'x', [40, 400, 1310], 14, 36).tube(m.cable, [[44, 400, 1310], [20, 380, 1290], [10, 330, 1250]], 14, 12); h.box(m.dark, 898, 1042, 366, 380, 1244, 1512, 3); knob(h, 938, 366, 1455, 21); knob(h, 1004, 366, 1474, 21); h.rev(m.black, 'y', [968, 348, 1764], [[42, 0], [54, 6], [54, 38], [0, 38], [0, 30], [42, 30]], 48).rev(m.steel, 'y', [968, 338, 1764], [[36, 0], [45, 0], [45, 14], [36, 14]], 48).cyl(m.glass, 'y', [968, 340, 1764], 36, 30, 40); h.box(m.lgrey, 925, 1015, 380, 387, 1545, 1690, 4).bolts('y', [[934, 380, 1617], [1006, 380, 1617]], 4, m.steel, 3); h.cyl(m.dsteel, 'y', [108, 378, 1296], 10, 8).cyl(m.dsteel, 'y', [148, 378, 1296], 10, 8);
  flow(h, 938, 366, 1270, 130); flow(h, 1004, 366, 1270, 130);
  // Z + UV başlığı
  const z = R.part('Z / UV başlığı');
  z.ext(m.black, 'y', rr(474, 763, 1548, 1784, 6), 470, 600, 4).box(m.silver, 500, 738, 500, 640, 1300, 1552, 6); z.bolts('y', [[486, 470, 1560], [752, 470, 1560], [486, 470, 1772], [752, 470, 1772]], 5, m.steel, 3);
  z.cyl(m.gold, 'y', [613, 440, 1645], 50, 30, 60).cyl(m.black, 'y', [613, 424, 1645], 46, 20, 60); z.bolts('y', [[628, 422, 1662], [598, 422, 1628]], 5, m.steel, 4);
  roller(z, m.ground, 500, 470, 1722, 37); roller(z, m.plastic, 702, 470, 1713, 36); roller(z, m.steel, 578, 470, 1742, 16, 20); roller(z, m.steel, 616, 470, 1706, 22, 30); roller(z, m.gold, 547, 470, 1618, 20); roller(z, m.plastic, 674, 470, 1590, 30); roller(z, m.ground, 722, 470, 1621, 16, 20); z.cyl(m.steel, 'y', [562, 456, 1712], 9, 14, 20);
  z.box(m.white, 604, 626, 440, 470, 1744, 1764, 3).box(m.copper, 700, 712, 440, 470, 1750, 1766, 2).box(m.copper, 540, 551, 440, 468, 1642, 1662, 2).box(m.copper, 690, 701, 440, 468, 1622, 1642, 2).cyl(m.copper, 'x', [452, 450, 1700], 6, 30);
  z.box(m.black, 505, 616, 388, 470, 1524, 1584, 12); sign(z, 'uyari', 520, 386.6, 1534, 38); z.box(m.dsteel, 612, 640, 410, 470, 1530, 1582, 2).bolts('y', [[620, 410, 1545], [632, 410, 1545], [620, 410, 1568], [632, 410, 1568]], 4, m.steel, 3);
  for (const x of [592, 630]) roller(z, m.steel, x, 440, 1490, 17, 22); z.box(m.inox, 574, 588, 408, 440, 1466, 1500, 3).cyl(m.steel, 'z', [613, 400, 1452], 7, 56, 20).box(m.dsteel, 560, 672, 440, 480, 1440, 1516, 4);
  z.box(m.brown, 560, 666, 425, 480, 1098, 1452, 4).box(m.black, 548, 562, 418, 480, 1098, 1452, 3).box(m.steel, 556, 566, 396, 420, 1120, 1390, 2); sign(z, 'uyari', 592, 423.6, 1196, 48, { bolt: 1 }); sign(z, 'kitap', 688, 498.6, 1312, 44);
  z.box(m.inox, 594, 632, 398, 428, 1400, 1436, 4).cyl(m.steel, 'z', [613, 400, 1100], 3.2, 300, 16).cyl(m.steel, 'z', [613, 400, 1388], 10, 48, 20).cyl(m.steel, 'z', [561, 404, 1150], 7, 190, 16); for (const q of [1180, 1290]) z.box(m.inox, 545, 574, 392, 420, q, q + 22, 3); z.cyl(m.plastic, 'x', [540, 404, 1412], 7, 40, 16).cyl(m.gold, 'z', [676, 440, 1130], 9, 60, 16).box(m.steel, 664, 690, 426, 456, 1100, 1134, 3);
  // Üst kafa: pahlı bronz blok, üstte yuvarlak flanş, altta plaka ve kademeli nozul (fotoğraftan)
  z.ext(m.bronze, 'z', poly([[577, 362], [642, 362], [651, 371], [651, 438], [577, 438]]), 984, 1052, 2).ext(m.bronze, 'z', poly([[576, 361], [643, 361], [652, 370], [652, 439], [576, 439]]), 975, 983, 1.5).cyl(m.ground, 'z', [wx, wy, 1052], 38, 13, 56).cyl(m.black, 'y', [606, 360.5, 1018], 5, 3, 20).box(m.black, 650.6, 652, 396, 401, 998, 1030, .5);
  z.rev(m.black, 'z', [wx, wy, 946], [[0, 0], [3, 0], [9, 7], [15, 10], [17, 17], [31, 20], [34, 29], [0, 29]], 48).rev(m.steel, 'z', [wx, wy, 952], [[10, 0], [13, 3], [11, 3]], 32);
  z.box(m.black, 560, 577, 380, 426, 1000, 1036, 2).box(m.oxide, 480, 574, 405, 500, 1052, 1112, 5).box(m.oxide, 574, 652, 440, 500, 990, 1112, 4).box(m.oxide, 652, 676, 400, 480, 1006, 1100, 3).box(m.bronze, 676, 690, 392, 412, 992, 1108, 2).bolts('y', [[500, 405, 1092], [664, 400, 1090]], 5, m.steel, 3).cyl(m.dsteel, 'x', [690, 408, 1008], 6, 18, 16).box(m.black, 706, 720, 401, 415, 1000, 1018, 3).cyl(m.dsteel, 'z', [713, 408, 1018], 9, 12, 6);
  z.tube(m.cable, [[713, 408, 1028], [716, 412, 1120], [740, 470, 1300], [800, 560, 1500], [740, 590, 1600]], 7);
  z.tube(m.cable, [[690, 440, 1090], [735, 490, 1230], [775, 550, 1480], [725, 590, 1640]], 9).tube(m.plastic, [[555, 420, 1080], [505, 440, 1200], [520, 500, 1320]], 6);

  // Makaralar arası tel
  const w = (a, b) => z.tube(m.brass, [a, b], 1.1, 2); w([557, 432, 1645], [613, 400, 1583]);
  // Kapak: yukarı açılır
  const c = R.part('Üst kapak', { cover: 1 });
  // İçi boş: kafa Z'de yukarı çıkınca kapağın içine girer
  const yan = poly([[285, 1800], [870, 1800], [870, 1962], [340, 1985], [262, 1985], [250, 1960], [250, 1800]]); c.ext(m.silver, 'x', yan, 70, 82, 3).ext(m.silver, 'x', yan, 1048, 1060, 3);
  c.ext(m.silver, 'x', poly([[250, 1800], [262, 1800], [262, 1958], [268, 1980], [340, 1980], [870, 1957], [870, 1962], [340, 1985], [262, 1985], [250, 1960]]), 80, 1050, 1);
  c.ext(m.silver, 'x', poly([[262, 1400], [386, 1400], [386, 1810], [262, 1810]]), 70, 84, 2).ext(m.silver, 'x', poly([[262, 1400], [386, 1400], [386, 1810], [262, 1810]]), 1046, 1060, 2);
  const cd = R.part('Ön cam kapak', { cover: 1, hinge: 1, at: [0, 262, 1962] }); cd.g.userData.open = [-1.75, 0, 0]; for (const x of [78, 1052]) c.tube(m.steel, [[x, 268, 1500], [x, 266, 1790]], 5, 2).cyl(m.dark, 'z', [x, 268, 1480], 9, 170);
  cd.ext(m.silver, 'y', rr(70, 1060, -575, 10, 16), -34, -8, 7, [rr(150, 985, -505, -185, 34)]);
  cd.box(m.smoke, 146, 989, -20, -14, -509, -181, 1).box(m.black, 145, 165, -14, -8, -505, -185, 1);
  cd.text('Sodick', 160, -35.2, -135, 74, { font: '"Arial Black", Arial, sans-serif', w: 900, c: '#3a3e42' });
  // Dielektrik ünitesi
  const e = R.part('Dielektrik ünitesi');
  e.box(m.silver, 1072, 1895, 172, 2090, 60, 400, 8).box(m.silver, 1470, 1895, 40, 190, 60, 400, 8).box(m.black, 1090, 1880, 190, 2070, 30, 64, 2).box(m.dark, 1240, 1430, 190, 340, 398, 404, 2);
  e.box(m.silver, 1470, 1895, 40, 330, 395, 520, 8).box(m.silver, 1555, 1895, 48, 320, 500, 1010, 10); gauge(e, 1805, 50, 930, 34); gauge(e, 1805, 50, 835, 34);
  const per = []; for (let i = 0; i < 24; i++) for (let j = 0; j < 5; j++) if (Math.floor(i / 4) % 2 === 0) per.push(rr(420 + i * 62, 455 + i * 62, 560 + j * 72, 600 + j * 72, 3));
  e.ext(m.silver, 'x', rr(326, 1360, 398, 960, 4), 1872, 1892, 2, per.filter(p => p.getPoints()[0].x < 1300));
  e.box(m.navy, 1100, 1470, 965, 1378, 400, 1060, 10); e.louvY(m.black, 1130, 1440, 964, 480, 700, 8); warn(e, 1300, 963, 930, 90, 50); e.box(m.black, 1150, 1270, 948, 967, 850, 890, 6);
  e.cyl(m.dark, 'z', [1610, 520, 400], 85, 60).cyl(m.black, 'z', [1610, 520, 460], 72, 230); for (let i = 0; i < 14; i++) { const a = i / 14 * 6.283; e.box(m.black, 1610 + Math.cos(a) * 76 - 4, 1610 + Math.cos(a) * 76 + 4, 520 + Math.sin(a) * 76 - 4, 520 + Math.sin(a) * 76 + 4, 475, 670, 1); } e.rev(m.orange, 'z', [1610, 520, 690], [[78, 0], [78, 22], [40, 34], [0, 34]]);
  for (const y of [820, 1130]) { e.cyl(m.plastic, 'z', [1680, y, 400], 128, 470, 48, 10).cyl(m.dsteel, 'z', [1680, y, 860], 132, 26).cyl(m.dsteel, 'z', [1680, y, 886], 20, 40); }
  e.tube(m.plastic, [[1610, 520, 500], [1500, 600, 470], [1480, 1000, 460], [1560, 1130, 450]], 22).tube(m.plastic, [[1425, 260, 428], [1460, 360, 436], [1530, 420, 470], [1610, 440, 450]], 24);
  e.box(m.silver, 1100, 1895, 1380, 2180, 400, 1960, 12); e.louvY(m.dark, 1180, 1420, 1379, 1500, 1800, 12); e.louvX(m.dark, 1896, 1500, 1760, 700, 940, 9); e.louvX(m.dark, 1896, 1500, 1760, 1500, 1800, 10); e.box(m.dark, 1890, 1900, 2050, 2075, 1100, 1240, 3);
  for (const [a, b] of [[1110, 1500], [1504, 1885]]) e.box(m.silver, a, b, 2176, 2186, 430, 1930, 4); e.bolts('x', [[1893, 1400, 440], [1893, 2160, 440], [1893, 1400, 1920], [1893, 2160, 1920]], 9, m.dsteel);
  f.box(m.silver, 90, 1040, 1756, 1766, 470, 1930, 4); f.louvY(m.dark, 200, 480, 1768, 600, 900, 10); f.box(m.black, 565, 568, 1764, 1768, 470, 1930, .5);
  // Kumanda kolu ve LN2W kumanda
  const k = R.part('Kumanda');
  k.box(m.silver, 1050, 1250, 880, 1060, 1840, 1950, 10);
  const arm = k.part('Kol', { at: [1160, 960, 1850], rot: [0, 0, -1.06] }); arm.ext(m.silver, 'z', rr(-70, 760, -65, 65, 60), 0, 80, 10);
  const pn = k.part('LN2W', { at: [1490, 345, 1560], rot: [0, 0, -.2] });
  pn.cyl(m.black, 'z', [0, 0, 262], 62, 32).ext(m.silver, 'x', poly([[-75, 262], [70, 262], [70, 40], [20, -160], [-60, -190], [-75, -118]]), -270, 270, 12);
  pn.ext(m.silver, 'x', poly([[-70, -118], [-20, -240], [-190, -330], [-215, -302], [-215, -276]]), -270, 270, 8); for (const q of [-1, 1]) pn.ext(m.lgrey, 'x', poly([[-200, -262], [-236, -276], [-262, -330], [-240, -352], [-196, -340]]), q * 236 - 34, q * 236 + 34, 6); pn.cyl(m.inox, 'x', [-215, -246, -328], 9, 430); for (let i = 0; i < 4; i++) for (const q of [-1, 1]) pn.box(m.dsteel, q < 0 ? -205 : 70, q < 0 ? -70 : 205, -84.4, -80, -84 + i * 2.6, -82.6 + i * 2.6, .2);
  pn.box(m.slate, -222, 222, -83, -70, -86, 211, 8).box(m.dark, -188, 188, -84, -76, -72, 201, 3);
  pn.live(scrLn2w, -183, 183, -84.4, -68, 197, { q: 3.4, glow: 1, screen: 1 });
  stopBtn(pn, -236, -76, 234, 15); pn.box(m.gold, -193, -99, -77.5, -74, 219, 249, 1).text('LN2W', -190, -78, 221, 20, { style: 'italic', c: '#e8c98a', bg: '#26241f', w: 700 });
  pn.box(m.key, 72, 242, -77, -74, 216, 252, 1).text('SOURCE', 92, -77.4, 243, 6, { c: '#333', w: 700 }).text('POWER', 180, -77.4, 243, 6, { c: '#333', w: 700 });
  push(pn, 'power:off', 96, -80, 231, 32, 20, m.red, 'OFF'); push(pn, 'power:on', 134, -80, 231, 32, 20, m.slate, 'ON'); push(pn, 'hold', 182, -80, 231, 32, 20, m.red, 'OFF'); push(pn, 'start', 220, -80, 231, 32, 20, m.green, 'ON');
  pn.text('Sodick', -46, -77.6, -115, 21, { w: 900, c: '#a8863e', font: '"Arial Black", Arial, sans-serif', wrap: undefined });
  const kb = pn.part('Klavye', { at: [0, -145, -194], rot: [-.742, 0, 0] });
  kb.box(m.key, -255, 255, -9, 4, -90, 90, 4); kb.live(keyLn2w, -252, 252, -9.6, -86, 86, { q: 3.6 });
  // El kumandası: ekranın sağında askıda
  const rm = pn.part('El kumandası', { at: [312, -70, 20], rot: [.12, 0, -.15] }); rm.box(m.sgrey, -62, 62, -34, 0, -168, 76, 14).box(m.black, -72, 40, -8, 14, -60, 60, 6).box(m.black, -20, 60, -35, -30, -136, 22, 3); for (let i = 0; i < 4; i++) rm.box(m.black, -53 + i * 7, -50.5 + i * 7, -35, -32, -130, 0 + i * 3, .6); stopBtn(rm, 18, -34, 50, 13); rm.live(remSodick, -18, 58, -35.8, -134, 20, { q: 6 }); rm.text('Sodick', -4, -34.8, -156, 10, { c: '#3ddc3d', w: 900 }).rev(m.black, 'z', [18, -17, -240], [[0, 0], [8, 0], [9, 60], [14, 62], [14, 74], [0, 74]], 20); pn.tube(m.cable, [[330, -84, -150], [330, -96, -235], [290, -40, -330], [240, 20, -400]], 6, 30);
  k.box(m.dark, 1330, 1650, 380, 470, 1200, 1216, 5).tube(m.plastic, [[1500, 400, 1300], [1480, 300, 1050], [1442, 200, 760], [1438, 200, 600], [1440, 270, 470]], 9);
  const sim = wireSim(R, { w: [wx, wy], c: [690, 405], top: 900, th: 40, x0: 480, x1: 905, ym: 115, zl: 893, zu: 948, r: .55, hole: 2, uv: 40, low: lo, up: z, strokes: { X: 350, Y: 250 }, tank: null });
  R.done();
  return {
    root: R, w: 1895, center: [950, 1000, 900], close: { at: [660, 400, 1010], d: 1050, dir: [.3, -1, .72] }, panel: { at: [1510, 270, 1500], d: 1180, dir: [-.2, -.98, .3] }, lamp: [613, 330, 1220], sim, wire: 1,
    cfg: { kind: 'wire', home: { X: 0, Y: 0, U: 0, V: 0 }, rapid: 900, feed: 3, jog: 600, limit: {}, tools: [[-1, 'C001  014 014 2215 000 282 +040.0 8.0'], [-1, 'H000  +0.0100'], [-1, 'H001  +0.1450'], [-1, 'Tel   0.25 pirinc']] },
  };
}
