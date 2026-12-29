import { Part, mat as m, poly, rr, circ, warn, estop, gauge, flow, roller, spool, clearSpool, knob, push, stopBtn, sign } from './kit.js';
import { scrLn2w, keyLn2w, padSodick, remSodick } from './panels.js';
import { wireSim } from './sim.js';
// Sodick VZ300L, katalogdaki ölçülü görünüşlerden: gövde 1725 (sola 175 strokla 1895) × 2180 × 1960, iç tank 810 × 650, tabla üstü 900.
// X 350, Y 250, Z 220, U V 80. X0 gövdenin sol yanı, Y0 ön yüzü; tel strok ortasında X565 Y560
export function sodick() {
  const R = new Part('Sodick VZ300L'), wx = 613, wy = 400, kay = [-48, 160, 0];  // kafa ve kollar kendi ölçüsünde çizilir, yerine kaydırılır
  const f = R.part('Gövde');
  // Alt şase: önde kırık köşeli iki çıkıntı
  f.ext(m.silver, 'z', poly([[0, 0], [157, 0], [275, 70], [855, 70], [975, 0], [988, 0], [988, 1930], [0, 1930]]), 80, 500, 6).box(m.black, 40, 960, 90, 1900, 45, 84, 2);
  for (const [x, y] of [[255, 245], [875, 245], [255, 1045], [875, 1045], [565, 1560]]) f.cyl(m.dsteel, 'z', [x, y, 0], 58, 18).cyl(m.dsteel, 'z', [x, y, 0], 18, 60);
  // Gövde, arkasında güç ünitesi (kontrol dolabı) ve tel kovası
  f.box(m.silver, 50, 996, 1020, 1562, 1185, 1951, 8).box(m.silver, 50, 996, 1010, 1562, 498, 1190, 6);  // altı: tank tablayla birlikte Y'de arkaya gelir
  f.box(m.silver, 50, 995, 1558, 1930, 498, 1951, 8).box(m.dark, 50.5, 52, 1556, 1564, 505, 1940, .3);
  f.louvX(m.dark, 49, 1620, 1870, 600, 900, 10); f.louvX(m.dark, 49, 1620, 1870, 1550, 1800, 9); f.bolts('x', [[49, 1050, 1220], [49, 1520, 1220], [49, 1050, 1910], [49, 1520, 1910]], 7, m.steel, 4);
  for (let b = 0; b < 4; b++) for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) f.box(m.black, 345 + b * 150 + i * 30, 365 + b * 150 + i * 30, 1390 + j * 30, 1410 + j * 30, 1950, 1952, 0);
  f.box(m.lgrey, 284, 844, 1930, 2150, 60, 890, 4); for (let i = 0; i < 13; i++) for (let j = 0; j < 5; j++) f.box(m.black, 315 + i * 39, 335 + i * 39, 1955 + j * 38, 1975 + j * 38, 889, 891, 0);
  for (const x of [112, 520, 930]) f.box(m.steel, x - 32, x + 32, 606, 654, 1951, 1960, 2);
  // Tank: tablayla birlikte X Y'de yürür
  const t = R.part('Tank');
  const yan = poly([[153, 508], [862, 508], [862, 1168], [186, 1168], [153, 1136]]); t.ext(m.silver, 'x', yan, 4, 99, 6).ext(m.silver, 'x', yan, 1032, 1126, 6);
  t.box(m.silver, 6, 1124, 153, 172, 508, 685, 4).box(m.char, 99, 1032, 160, 172, 685, 877, 2).box(m.black, 8, 1122, 172, 862, 510, 526, 2).box(m.char, 99, 1032, 847, 862, 520, 1168, 2);
  t.text('VZ300L', 97, 151.6, 606, 74, { style: 'italic', c: '#23262a', w: 900, font: '"Arial Black", Arial, sans-serif' }).box(m.green, 478, 1108, 151.4, 153.5, 568, 584, .4);
  t.box(m.inox, 99, 161, 192, 862, 1152, 1166, 2).box(m.inox, 969, 1032, 192, 862, 1152, 1166, 2).box(m.dark, 1040, 1124, 230, 850, 1168, 1180, 4);
  t.box(m.inox, 150, 160, 195, 838, 640, 1154, 2).box(m.inox, 970, 980, 195, 838, 640, 1154, 2).box(m.inox, 150, 980, 835, 847, 600, 1154, 2).box(m.inox, 150, 980, 195, 838, 636, 652, 2);
  for (let i = 0; i < 9; i++) t.box(m.black, 967, 971, 540 + i * 30, 552 + i * 30, 800, 1080, 2);
  t.bolts('x', [[160, 230, 1110], [160, 800, 1110], [160, 230, 720], [160, 800, 720]], 8, m.steel, 5);
  t.box(m.steel, 325, 805, 827, 836, 690, 850, 3);  // alt kolun kayar sızdırmazlık sacı
  t.box(m.char, 1124, 1311, 430, 860, 755, 1186, 8).box(m.dark, 1310, 1326, 520, 600, 1040, 1140, 5).box(m.black, 1150, 1290, 426, 432, 1010, 1140, 3);  // yandaki su kutusu
  for (const x of [101, 1018]) t.ext(m.inox, 'x', poly([[162, 960], [162, 912], [118, 872], [104, 884], [112, 902], [152, 960]]), x, x + 12, 1); t.cyl(m.inox, 'x', [101, 114, 884], 13, 929).cyl(m.inox, 'x', [135, 150, 802], 8, 860);
  // Tabla: dört yanı çerçeve, delikli
  const tb = R.part('Tabla');
  const hs = []; for (let i = 0; i < 9; i++) for (const y of [334, 367, 753, 786]) hs.push([294 + i * 68, y]); for (let i = 0; i < 4; i++) for (const x of [292, 328, 804, 840]) hs.push([x, 440 + i * 80]);
  tb.ext(m.ground, 'z', rr(273, 859, 315, 805, 6), 870, 900, 3, [rr(349, 781, 389, 731, 8)]);
  hs.forEach(([x, y]) => tb.cyl(m.black, 'z', [x, y, 899.2], 5, 1.2, 12, 0));
  for (const q of [-1, 1]) for (const y of [350, 770]) tb.ext(m.dsteel, 'y', poly([[566 + q * 286, 652], [566 + q * 286, 870], [566 + q * 232, 870], [566 + q * 232, 846], [566 + q * 252, 815], [566 + q * 252, 700], [566 + q * 236, 676], [566 + q * 236, 652]]), y - 28, y + 28, 2);
  for (let i = 0; i < 8; i++) tb.cyl(m.black, 'y', [304 + i * 75, 313.5, 885], 6, 4, 14, 0);
  // Ön kapı: üst yaprak alt yaprağın arkasına iner
  const d = R.part('Tank kapısı', { slide: [0, 0, -268] });
  d.box(m.char, 101, 1030, 176, 190, 850, 1166, 3).box(m.dsteel, 101, 1030, 174, 192, 1160, 1170, 2);
  sign(d, 'kitap', 190, 174.6, 1110, 54); sign(d, 'uyari', 257, 174.6, 1112, 50); sign(d, 'yasak', 327, 174.6, 1106, 56);
  // Alt kol ve alt memeler
  const lo0 = R.part('Alt kol'), lo = lo0.part('Alt kol gövdesi', { at: kay });
  lo.cyl(m.inox, 'y', [wx, wy + 25, 800], 48, 600).box(m.dsteel, wx - 55, wx + 55, wy + 330, wy + 392, 735, 865, 8);
  lo.box(m.oxide, wx - 42, wx + 42, wy - 58, wy + 345, 742, 800, 4).box(m.brown, wx - 46, wx + 30, wy + 34, wy + 330, 800, 822, 3).box(m.dsteel, wx - 58, wx - 40, wy - 20, wy + 6, 790, 822, 3).cyl(m.black, 'z', [wx, wy, 800], 45, 40, 56);
  // Alt kafa: köşeleri kırık plaka, dört cıvata, kubbe ve küçük nozul (fotoğraftan)
  const kk = (r, q) => poly([[wx - r + q, wy - r], [wx + r - q, wy - r], [wx + r, wy - r + q], [wx + r, wy + r - q], [wx + r - q, wy + r], [wx - r + q, wy + r], [wx - r, wy + r - q], [wx - r, wy - r + q]]); lo.ext(m.black, 'z', kk(41, 13), 838, 856, 2).ext(m.bronze, 'z', kk(37, 9), 856, 866, 1.5);
  for (const a of [-1, 1]) for (const b of [-1, 1]) lo.cyl(m.oxide, 'z', [wx + a * 26, wy + b * 26, 866], 6, 2.5, 20).cyl(m.black, 'z', [wx + a * 26, wy + b * 26, 868.5], 2.8, .4, 6, 0);
  lo.rev(m.bronze, 'z', [wx, wy, 866], [[0, 0], [27, 0], [23, 6], [15, 11], [13, 12], [0, 12]], 56).rev(m.black, 'z', [wx, wy, 877], [[0, 0], [13, 0], [13, 5], [8, 7], [8, 13], [6, 16], [0, 16]], 40);
  // Kafa: orta boşluk, sol makara kutusu, sağ debi kutusu
  const h = R.part('Kafa gövdesi', { at: kay });
  h.box(m.silver, 112, 330, 385, 865, 1235, 1830, 10).box(m.silver, 880, 1030, 385, 865, 1215, 1830, 10).box(m.black, 325, 885, 720, 868, 1170, 1840, 2);
  h.box(m.navy, 116, 318, 376, 388, 1385, 1815, 3).box(m.navy, 890, 1022, 376, 388, 1250, 1500, 3);
  for (const [a, b] of [[336, 440], [796, 874]]) h.bellowsZ(m.rubber, a, b, 690, 722, 1190, 1830, 26);
  h.box(m.lgrey, 440, 454, 655, 722, 1180, 1830, 2).box(m.lgrey, 782, 796, 655, 722, 1180, 1830, 2);
  h.box(m.dark, 118, 316, 366, 380, 1392, 1812, 3).bolts('y', [[126, 366, 1402], [304, 366, 1402], [126, 366, 1802], [304, 366, 1802]], 5, m.steel, 3); h.box(m.white, 130, 204, 362, 368, 1600, 1690, 1); sign(h, 'kitap', 124, 364, 1412, 44); h.box(m.steel, 262, 300, 340, 368, 1494, 1504, 2); h.box(m.white, 126, 194, 362, 368, 1700, 1766, 1); roller(h, m.plastic, 236, 366, 1772, 40, 78); h.box(m.dsteel, 276, 306, 290, 366, 1756, 1776, 2);
  h.rev(m.black, 'y', [206, 366 - 96, 1582], [[30, 0], [88, 0], [88, 7], [30, 7]], 64).rev(m.black, 'y', [206, 366 - 12, 1582], [[30, 0], [88, 0], [88, 7], [30, 7]], 64).cyl(m.brass, 'y', [206, 366 - 90, 1582], 68, 80, 56).cyl(m.plastic, 'y', [206, 366 - 99, 1582], 48, 4, 48).cyl(m.steel, 'y', [206, 366 - 104, 1582], 15, 104, 28).box(m.steel, 192, 220, 366 - 103, 366 - 96, 1577, 1587, 1); roller(h, m.plastic, 272, 366, 1452, 34, 40);
  h.live(padSodick, 200, 300, 384, 1258, 1366, { q: 5 });
  h.box(m.dark, 887, 1022, 366, 380, 1244, 1512, 3); knob(h, 928, 366, 1455, 21); knob(h, 990, 366, 1474, 21); h.rev(m.black, 'y', [968, 348, 1764], [[42, 0], [54, 6], [54, 38], [0, 38], [0, 30], [42, 30]], 48).rev(m.steel, 'y', [968, 338, 1764], [[36, 0], [45, 0], [45, 14], [36, 14]], 48).cyl(m.glass, 'y', [968, 340, 1764], 36, 30, 40); h.box(m.lgrey, 925, 1015, 380, 387, 1545, 1690, 4).bolts('y', [[934, 380, 1617], [1006, 380, 1617]], 4, m.steel, 3); h.cyl(m.dsteel, 'y', [128, 378, 1296], 10, 8).cyl(m.dsteel, 'y', [164, 378, 1296], 10, 8);
  flow(h, 926, 366, 1270, 130); flow(h, 984, 366, 1270, 130);
  // Z + UV başlığı
  const z0 = R.part('Z / UV başlığı'), z = z0.part('Başlık', { at: kay });
  z.ext(m.black, 'y', rr(474, 763, 1548, 1762, 6), 470, 600, 4).box(m.silver, 500, 738, 500, 640, 1300, 1552, 6); z.bolts('y', [[486, 470, 1560], [752, 470, 1560], [486, 470, 1752], [752, 470, 1752]], 5, m.steel, 3);
  z.cyl(m.gold, 'y', [613, 440, 1645], 50, 30, 60).cyl(m.black, 'y', [613, 424, 1645], 46, 20, 60); z.bolts('y', [[628, 422, 1662], [598, 422, 1628]], 5, m.steel, 4);
  roller(z, m.ground, 500, 470, 1712, 37); roller(z, m.plastic, 702, 470, 1708, 36); roller(z, m.steel, 578, 470, 1734, 16, 20); roller(z, m.steel, 616, 470, 1706, 22, 30); roller(z, m.gold, 547, 470, 1618, 20); roller(z, m.plastic, 674, 470, 1590, 30); roller(z, m.ground, 722, 470, 1621, 16, 20); z.cyl(m.steel, 'y', [562, 456, 1712], 9, 14, 20);
  z.box(m.white, 604, 626, 440, 470, 1736, 1756, 3).box(m.copper, 700, 712, 440, 470, 1738, 1754, 2).box(m.copper, 540, 551, 440, 468, 1642, 1662, 2).box(m.copper, 690, 701, 440, 468, 1622, 1642, 2).cyl(m.copper, 'x', [452, 450, 1700], 6, 30);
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
  // Kapak: sabit arka bölüm, öndeki camlı bölüm arkadaki menteşeden yukarı açılır. İçi boş: kafa Z'de içine çıkar
  const c = R.part('Üst kapak', { cover: 1 });
  c.box(m.silver, 50, 996, 630, 1025, 1945, 1951, 1); for (const x of [50, 990]) c.box(m.silver, x, x + 6, 632, 1025, 1235, 1951, 1);
  const cd = R.part('Ön cam kapak', { cover: 1, hinge: 1, at: [0, 630, 1948] }); cd.g.userData.open = [-1.4, 0, 0];
  cd.ext(m.silver, 'y', rr(50, 996, -713, -43, 3), -218, -212, 1, [rr(147, 899, -612, -167, 30)]).ext(m.silver, 'x', poly([[-218, -44], [-102, 3], [0, 3], [0, -3], [-101, -3], [-214, -49]]), 50, 996, .5);
  for (const x of [50, 990]) cd.ext(m.silver, 'x', poly([[-218, -713], [-218, -44], [-102, 3], [0, 3], [0, -713]]), x, x + 6, 1);
  cd.box(m.smoke, 143, 903, -211, -206, -616, -163, 1).box(m.dark, 60, 986, -230, -200, -716, -690, 8);
  cd.text('Sodick', 155, -219.2, -122, 74, { font: '"Arial Black", Arial, sans-serif', w: 900, c: '#3a3e42' });
  // Gaz yayları: kapak açılınca mil dışarı çıkar
  const yay = R.part('Gaz yayı mili', { cover: 1, slide: [0, -9, 109] }); for (const x of [64, 982]) { yay.tube(m.steel, [[x, 645, 1580], [x, 570, 1888]], 4, 2); c.tube(m.dark, [[x, 650, 1560], [x, 582, 1840]], 8, 2); }
  // Dielektrik ünitesi: önde göstergeli kutu, yanda delikli sac, arkada soğutucu
  const e = R.part('Dielektrik ünitesi');
  e.box(m.silver, 992, 1725, 70, 2070, 45, 500, 8).box(m.silver, 992, 1725, 0, 90, 80, 500, 8).box(m.black, 1010, 1700, 90, 2050, 20, 50, 2); for (const y of [130, 1720, 1960]) for (const x of [1060, 1660]) e.cyl(m.black, 'x', [x - 12, y, 27], 27, 24, 24);
  e.box(m.silver, 1407, 1725, 0, 80, 498, 628, 6).box(m.silver, 1407, 1725, 70, 277, 498, 1050, 8).box(m.lgrey, 1405, 1727, 68, 279, 1048, 1064, 3); gauge(e, 1626, 68, 987, 38); gauge(e, 1626, 68, 885, 38); e.box(m.dark, 1408, 1724, 68.5, 72, 622, 626, .5);
  e.ext(m.silver, 'x', poly([[279, 498], [279, 1060], [329, 1335], [1187, 1335], [1187, 498]]), 1579, 1725, 4); e.box(m.dark, 1724.4, 1725.6, 801, 804, 505, 1330, 0);
  for (const y of [352, 611, 872]) for (const v of [1196, 1026, 856, 686]) for (let i = 0; i < 5; i++) for (let j = 0; j < 5; j++) e.box(m.black, 1724, 1726, y + i * 30, y + 21 + i * 30, v - j * 30, v + 21 - j * 30, 0);
  e.box(m.dark, 1330, 1575, 300, 1180, 498, 690, 6).box(m.navy, 1030, 1570, 1000, 1180, 498, 1000, 8); warn(e, 1440, 998, 900, 90, 50);
  e.tube(m.plastic, [[1350, 330, 640], [1352, 200, 560], [1380, 130, 545], [1420, 160, 560]], 18); e.tube(m.cable, [[1370, 310, 600], [1390, 230, 530], [1420, 210, 540]], 12);
  e.box(m.silver, 1030, 1725, 1187, 2070, 1010, 1050, 4); for (const x of [1036, 1690]) for (const y of [1192, 2036]) e.box(m.silver, x, x + 30, y, y + 30, 498, 1012, 2);
  e.box(m.silver, 1070, 1700, 1250, 1980, 498, 745, 6).box(m.silver, 1175, 1650, 1262, 1375, 1048, 1350, 5).box(m.key, 1500, 1580, 1260, 1263, 1070, 1110, 1);
  e.box(m.silver, 1170, 1722, 1470, 2070, 1050, 1751, 8).box(m.lgrey, 1166, 1726, 1466, 2074, 1722, 1751, 3).box(m.lgrey, 1720, 1726, 1510, 1910, 1090, 1700, 2); for (let i = 0; i < 28; i++) e.box(m.black, 1212 + i * 13, 1221 + i * 13, 1520, 1950, 1750, 1752.4, 0);
  e.tube(m.plastic, [[1500, 2070, 1150], [1500, 2130, 1150], [1500, 2140, 1060]], 14).tube(m.plastic, [[1200, 1380, 1100], [1120, 1320, 1080], [1100, 1210, 960], [1110, 1190, 700]], 16);
  // Kumanda kolu ve LN2W kumanda
  const k = R.part('Kumanda');
  k.box(m.silver, 994, 1146, 1558, 1800, 1700, 1944, 8);
  const arm = k.part('Kol', { at: [1076, 1500, 1798], rot: [0, 0, -1.353] }); arm.ext(m.silver, 'z', rr(-70, 1310, -73, 73, 26), 0, 92, 6);
  const pn = k.part('LN2W', { at: [1345, 300, 1561] }); pn.g.scale.setScalar(.833);  // katalog: 450 × 534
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
  k.box(m.dark, 1332, 1567, 330, 430, 1216, 1232, 4).tube(m.plastic, [[1510, 400, 1218], [1525, 320, 1140], [1545, 200, 1062]], 8);
  const sim = wireSim(R, { w: [565, 560], c: [640, 562], top: 900, th: 40, x0: 440, x1: 800, ym: 115, zl: 893, zu: 948, r: .55, hole: 2, uv: 40, low: lo0, up: z0, strokes: { X: 350, Y: 250 }, tank: null });
  R.done();
  return {
    root: R, w: 1725, center: [860, 960, 900], close: { at: [612, 560, 1010], d: 1050, dir: [.3, -1, .72] }, panel: { at: [1370, 235, 1500], d: 1000, dir: [-.06, -.98, .22] }, lamp: [565, 490, 1220], sim, wire: 1,
    cfg: { kind: 'wire', home: { X: 0, Y: 0, U: 0, V: 0 }, rapid: 900, feed: 3, jog: 600, limit: {}, tools: [[-1, 'C001  014 014 2215 000 282 +040.0 8.0'], [-1, 'H000  +0.0100'], [-1, 'H001  +0.1450'], [-1, 'Tel   0.25 pirinc']] },
  };
}
