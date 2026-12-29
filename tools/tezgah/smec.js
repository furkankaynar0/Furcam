import { Part, mat as m, poly, rr, circ, warn, estop, gauge, plate, push, stopBtn } from './kit.js';
import { scrFanuc, softFanuc, mdiFanuc, opFanuc, dialFanuc } from './panels.js';
import { latheStock, jet, lerp } from './sim.js';
// SMEC SL2500BM. Zemin 3125 × 1610 (konveyörle 4230), punta yüksekliği 1021, ayna 10", 12 istasyon BMT65, X245 Z540
export function smec() {
  const R = new Part('SMEC SL2500BM'), N = m.sgrey, W = m.white, sy = 640, sz = 1021;
  const f = R.part('Şase');
  f.box(N, 40, 3085, 90, 1580, 130, 470, 10).box(m.black, 760, 3050, 20, 700, 60, 350, 8).box(m.dark, 780, 3030, 40, 680, 340, 356, 2);
  for (const x of [140, 1500, 2960]) for (const y of [180, 1480]) f.cyl(m.dsteel, 'z', [x, y, 0], 55, 18).cyl(m.dsteel, 'z', [x, y, 0], 24, 140);
  // Eğik yatak: 45° yerel eksen (Y yukarı-arka = X ekseni, Z yüzey dışı)
  const S = R.part('Eğik yatak', { at: [0, sy, sz], rot: [Math.PI / 4, 0, 0] });
  S.ext(m.cast, 'x', poly([[-330, -430], [620, -430], [620, -300], [-330, -300]]), 1080, 2960, 8);
  for (const y of [-250, 30, 330]) S.box(m.ground, 1090, 2950, y - 48, y + 48, -302, -268, 3); S.cyl(m.steel, 'x', [1090, 180, -262], 22, 1850);
  f.ext(m.cast, 'x', poly([[330, 460], [1500, 460], [1500, 1180], [1180, 1240], [880, 940], [620, 690], [330, 560]]), 1080, 2960, 10);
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
  cz.box(m.castL, 1480, 2010, -330, 440, -268, -205, 8).box(m.inox, 1300, 1482, -300, 400, -262, -225, 2).box(m.inox, 2008, 2300, -300, 400, -262, -225, 2); for (const y of [-190, 290]) cz.box(m.ground, 1520, 1980, y - 40, y + 40, -206, -178, 3); cz.box(m.castL, 1560, 1930, 440, 560, -240, -80, 8).cyl(m.dark, 'y', [1745, 720, -150], 62, 170);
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
  const ts = R.part('Punta', { at: [290, sy, sz], rot: [Math.PI / 4, 0, 0] });
  ts.box(m.castL, 2060, 2480, -270, 60, -268, -215, 8).ext(m.castL, 'x', poly([[-120, -225], [40, -225], [92, -40], [88, 60], [40, 98], [-50, 98], [-98, 55], [-105, -60]]), 2090, 2450, 12).cyl(m.steel, 'x', [1960, 0, 0], 55, 150, 56).rev(m.dsteel, 'x', [1850, 0, 0], [[0, 0], [2, 0], [24, 40], [24, 52], [42, 56], [42, 110], [0, 110]], 48).cyl(m.ground, 'x', [2076, 0, 0], 72, 18, 48);
  // İç saclar
  const ic = R.part('İç saclar', { cover: 1 });
  ic.ext(m.castL, 'x', rr(200, 1500, 470, 1760, 0), 912, 922, 1, [circ(sy, sz, 180)]).box(m.lgrey, 2820, 2832, 200, 1500, 470, 1760, 1).box(m.lgrey, 918, 2825, 1488, 1500, 1200, 1760, 1);
  ic.ext(m.inox, 'x', poly([[130, 470], [430, 640], [430, 650], [130, 480]]), 920, 2820, 0).tube(m.castL, [[925, 330, 1330], [980, 330, 1335], [1020, 350, 1240], [1010, 420, 1130], [990, 440, 1080]], 20).box(m.lamp, 1050, 1500, 260, 300, 1735, 1750, 3);
  // Dış kabin
  const c = R.part('Kabin', { cover: 1 });
  c.box(N, 0, 780, 105, 1500, 470, 1780, 12).box(N, 690, 1760, 105, 150, 470, 640, 6).box(N, 690, 1760, 105, 150, 1690, 1780, 6).box(N, 0, 3100, 100, 140, 380, 486, 8);
  c.box(W, 1730, 3100, 90, 1500, 640, 1800, 16).box(W, 1730, 3100, 92, 1500, 470, 660, 8);
  c.box(N, 690, 1740, 140, 1500, 1740, 1785, 8).box(N, 0, 3100, 1490, 1560, 470, 1790, 8);
  c.box(m.dark, 1732, 3095, 88, 92, 652, 656, .5).box(m.black, 340, 343, 103, 107, 480, 1770, .5);
  // Sol pano: manometreler, şalter, etiketler, ayak pedalı
  gauge(c, 60, 106, 1620, 24); gauge(c, 118, 106, 1620, 24); gauge(c, 176, 106, 1620, 24); c.box(m.black, 50, 170, 92, 108, 1380, 1520, 6).box(m.dsteel, 95, 125, 80, 96, 1420, 1480, 4).box(m.dark, 380, 620, 60, 110, 500, 625, 8); c.louvY(m.black, 40, 300, 104, 540, 740, 10);
  for (let i = 0; i < 6; i++) c.face((q, w, H) => { q.fillStyle = '#c4161c'; q.fillRect(0, 0, w, H); q.fillStyle = '#fff'; q.fillRect(6, 6, H - 12, H - 12); q.fillStyle = '#ffd9d9'; for (let j = 0; j < 3; j++) q.fillRect(H, 9 + j * 11, w - H - 8, 5); }, 560, 660, 104, 1470 - i * 58, 1520 - i * 58, { q: 3 });
  // Kapı (sola kayar)
  const d = R.part('Kapı', { cover: 1, slide: [-772, 0, 0] });
  d.ext(N, 'y', rr(782, 1700, 640, 1690, 12), 62, 100, 5, [rr(1010, 1530, 960, 1490, 48)]).box(m.red, 1696, 1740, 50, 104, 636, 1696, 8).ext(m.black, 'y', rr(975, 1565, 925, 1525, 60), 54, 66, 3, [rr(1012, 1528, 962, 1488, 46)]).box(m.smoke, 1000, 1540, 74, 78, 950, 1500, 0);
  d.face((q, w, H) => { q.fillStyle = '#0e0f11'; q.fillRect(0, 0, w, H); q.fillStyle = '#c4161c'; q.beginPath(); q.moveTo(w * .42, 0); q.lineTo(w * .92, 0); q.lineTo(w, H * .75); q.lineTo(w * .97, H); q.lineTo(w * .52, H); q.fill(); q.fillStyle = '#fff'; q.font = `900 ${H * .62}px Arial`; q.textBaseline = 'middle'; q.fillText('SMEC', w * .05, H * .54); q.font = `700 ${H * .52}px Arial`; q.fillText('SL 2500BM', w * .54, H * .54); }, 830, 1380, 61, 1570, 1645, { q: 3 });
  d.cyl(m.white, 'z', [1625, 22, 1010], 17, 330).box(m.black, 1604, 1646, 6, 66, 985, 1030, 8).box(m.black, 1604, 1646, 6, 66, 1320, 1365, 8); warn(d, 835, 61, 1390, 110, 70); warn(d, 835, 61, 1290, 110, 70);
  // Kumanda
  const p = R.part('Fanuc kumanda', { cover: 1 });
  p.box(m.black, 1900, 2680, 62, 100, 960, 1730, 14);
  p.box(m.dark, 1928, 2292, 58, 70, 1392, 1722, 4).box(m.yellow, 1945, 2275, 57, 60, 1700, 1716, 1).text('FANUC', 1950, 56.6, 1701, 11, { c: '#c4161c', w: 900 }).text('Series 0i-TF Plus', 2180, 56.6, 1701.5, 9, { c: '#111', w: 700, style: 'italic' }); p.live(scrFanuc, 1945, 2275, 57.4, 1446, 1697, { q: 3.6, glow: 1, screen: 1 }); p.live(softFanuc, 1945, 2275, 57.4, 1404, 1436, { q: 4 });

  p.box(m.dark, 2306, 2566, 58, 70, 1392, 1722, 4).live(mdiFanuc, 2312, 2560, 57.4, 1400, 1714, { q: 3.4 });
  p.box(m.dark, 2030, 2566, 58, 70, 1214, 1374, 4).live(opFanuc, 2034, 2562, 57.4, 1218, 1370, { q: 3.4 }); p.box(m.dark, 1928, 2020, 58, 70, 1214, 1374, 4);
  stopBtn(p, 1974, 58, 1300, 27); p.text('EMERGENCY STOP', 1936, 57.4, 1236, 8, { c: '#eee', w: 700 }); p.box(m.dark, 1928, 2430, 58, 70, 1020, 1200, 4).live(dialFanuc, 1934, 2424, 57.4, 1026, 1194, { q: 3.2 }); p.cyl(m.dsteel, 'y', [2505, 40, 1105], 52, 22).cyl(m.black, 'y', [2505, 34, 1105], 34, 8).cyl(m.black, 'y', [2532, 22, 1124], 9, 18); p.box(m.dark, 2588, 2662, 58, 70, 1030, 1722, 4); push(p, 'power:on', 2625, 54, 1680, 34, 26, m.green, 'ON'); push(p, 'power:off', 2625, 54, 1636, 34, 26, m.red, 'OFF'); push(p, 'light', 2625, 54, 1570, 30, 22, m.white, 'LIGHT', '#222'); push(p, 'door', 2625, 54, 1534, 30, 22, m.white, 'DOOR', '#222'); p.cyl(m.steel, 'y', [2625, 48, 1460], 15, 12).box(m.dsteel, 2622, 2628, 34, 50, 1444, 1476, 1).cyl(m.steel, 'y', [2625, 48, 1390], 15, 12).box(m.steel, 2622, 2628, 30, 50, 1378, 1402, 1); for (let i = 0; i < 2; i++) p.box(m.black, 2600, 2650, 50, 62, 1230 - i * 90, 1290 - i * 90, 5); for (const z of [1040, 1710]) for (const x of [1912, 2670]) p.bolts('y', [[x, 60, z]], 6, m.dsteel);
  p.box(m.castL, 1960, 2010, 82, 92, 760, 850, 6).tube(m.steel, [[1985, 80, 830], [1985, 50, 850], [2050, 45, 845], [2110, 50, 800]], 12, 20);
  plate(c, 2480, 97, 395, 330, 78, 'SMEC CO., LTD.'); plate(c, 60, 103, 1690, 120, 50, '');
  // Üst: elektrik dolabı, ışıklı kule, yağ
  const e = R.part('Elektrik dolabı', { cover: 1 });
  e.box(m.black, 2180, 2860, 700, 1440, 1790, 2290, 10).louvY(m.sgrey, 2230, 2500, 699, 1880, 2230, 16); e.louvY(m.sgrey, 2540, 2810, 699, 1880, 2230, 16); e.louvX(m.sgrey, 2861, 760, 1380, 1880, 2230, 16);
  e.cyl(m.steel, 'z', [1830, 500, 1790], 11, 130); const tw = [0x2fd45a, 0xffc21a, 0xff2a1a].map((c, i) => { const q = m.green.clone(); q.color.set(c); q.emissive.set(c); q.emissiveIntensity = 0; e.cyl(q, 'z', [1830, 500, 1920 + i * 62], 30, 60); return q; });
  // Talaş konveyörü
  const k = R.part('Talaş konveyörü');
  k.ext(m.char, 'y', poly([[2900, 90], [3420, 90], [3760, 700], [3830, 740], [3850, 560], [3900, 520], [4120, 520], [4230, 700], [4230, 1060], [3700, 1060], [3620, 1000], [3300, 330], [2900, 330]]), 250, 700, 8).box(m.char, 3830, 4205, 205, 252, 850, 960, 6).box(m.char, 3780, 4100, 700, 830, 760, 930, 8).cyl(m.dsteel, 'y', [3930, 700, 850], 60, 170).box(m.dsteel, 3700, 3840, 236, 246, 905, 925, 3);
  k.face((q, w, H) => { q.fillStyle = '#f4f4f0'; q.fillRect(0, 0, w, H); q.fillStyle = '#444'; for (let i = 0; i < 3; i++) q.fillRect(w * .06, H * (.2 + i * .25), w * (.85 - i * .1), H * .08); }, 3710, 3900, 247.4, 990, 1035, { q: 3 }); k.ext(m.char, 'y', poly([[3860, 500], [4115, 500], [4060, 400], [3920, 400]]), 270, 680, 4); for (const [x, z] of [[3860, 720], [4110, 720], [3860, 1030], [4200, 1030]]) k.bolts('y', [[x, 249, z]], 7, m.dsteel);
  k.box(m.black, 3680, 4080, 330, 470, 1090, 1310, 8).box(m.dark, 3820, 3940, 380, 420, 1056, 1094, 3); [m.white, m.green, m.white, m.white].forEach((q, i) => k.cyl(q, 'y', [3750 + i * 55, 322, 1255], 14, 12)); estop(k, 3995, 330, 1165, 20); warn(k, 3820, 328, 1130, 80, 60); k.box(m.black, 3560, 3610, 420, 470, 60, 420, 4).box(m.black, 3480, 3690, 320, 570, 40, 70, 4); for (const x of [3500, 3670]) k.cyl(m.red, 'y', [x, 430, 30], 28, 30);
  // Ayak pedalları
  for (let i = 0; i < 4; i++) k.ext(m.yellow, 'x', poly([[-190, 5], [-10, 5], [-10, 120], [-90, 120], [-190, 60]]), 90 + i * 135, 205 + i * 135, 6).box(m.black, 105 + i * 135, 190 + i * 135, -180, -40, 20, 40, 2);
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
