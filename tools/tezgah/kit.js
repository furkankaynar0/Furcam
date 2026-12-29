// Ortak yapı taşları. Ölçüler mm: X sağa, Y arkaya, Z yukarı (tezgah koordinatı gibi).
import * as T from 'three';
import { RoundedBoxGeometry } from 'three/addons/geometries/RoundedBoxGeometry.js';
import { mergeGeometries, toCreasedNormals } from 'three/addons/utils/BufferGeometryUtils.js';

const std = (c, r, m = 0, o = {}) => new T.MeshStandardMaterial({ color: c, roughness: r, metalness: m, ...o });
export const mat = {
  white: std(0xd3d7d5, .42), cream: std(0xd3cfc0, .48), char: std(0x25272b, .42), sgrey: std(0x33363c, .45), taupe: std(0x5a544a, .42, .2), ivory: std(0xb9b5a4, .5), olive: std(0x6b6749, .5), grey: std(0x98a1a8, .42), lgrey: std(0xb9bec1, .48),
  dark: std(0x2b2f35, .5), navy: std(0x23272f, .42), black: std(0x121315, .55), silver: std(0x5d6469, .42, .15), bronze: std(0x5a482a, .4, .85), rust: std(0x46311f, .6, .4), brown: std(0x3d2b24, .55, .3), slate: std(0x43474a, .5), ochre: std(0x5f4820, .45, .25), rubber: std(0x0c0c0d, .85),
  cast: std(0x4b5258, .6), castL: std(0x7d858b, .55), blue: std(0x55658c, .42), red: std(0xc01f2a, .4),
  steel: std(0xc3c7ca, .3, .95), ground: std(0xa9adb0, .42, .9), inox: std(0xb5b8b9, .36, .85), dsteel: std(0x5b6064, .4, .9),
  oxide: std(0x23252a, .42, .6), brass: std(0xc9a14a, .3, .95), copper: std(0x8a6248, .5, .75), gold: std(0xb8892b, .35, .6),
  pedal: std(0xc98a12, .5),   plastic: std(0xeeeeea, .4), yellow: std(0xf0c419, .5), green: std(0x35a04a, .45), lime: std(0x8fd14f, .5), orange: std(0xe8641b, .5),
  bluehose: std(0x1f4fae, .5), cable: std(0x17181a, .7), key: std(0xd9d7c8, .6), work: std(0x9fb2c4, .32, .85), lamp: std(0xffffff, .4, 0, { emissive: 0xfff6e0, emissiveIntensity: 1.6 }),
  glass: new T.MeshPhysicalMaterial({ color: 0x9fb0ba, roughness: .05, metalness: 0, transparent: true, opacity: .22, depthWrite: false, side: T.DoubleSide }),
  smoke: new T.MeshPhysicalMaterial({ color: 0x2a2f36, roughness: .06, metalness: 0, transparent: true, opacity: .5, depthWrite: false, side: T.DoubleSide }),
};

// 2B yollar
export const poly = p => { const s = new T.Shape(); p.forEach(([a, b], i) => i ? s.lineTo(a, b) : s.moveTo(a, b)); s.closePath(); return s; };
export const rr = (x0, x1, y0, y1, r = 0, C = T.Shape) => {
  const s = new C(); r = Math.min(r, (x1 - x0) / 2 - .01, (y1 - y0) / 2 - .01);
  if (r <= 0) { s.moveTo(x0, y0); s.lineTo(x1, y0); s.lineTo(x1, y1); s.lineTo(x0, y1); s.closePath(); return s; }
  s.moveTo(x0 + r, y0); s.lineTo(x1 - r, y0); s.absarc(x1 - r, y0 + r, r, -Math.PI / 2, 0); s.lineTo(x1, y1 - r); s.absarc(x1 - r, y1 - r, r, 0, Math.PI / 2);
  s.lineTo(x0 + r, y1); s.absarc(x0 + r, y1 - r, r, Math.PI / 2, Math.PI); s.lineTo(x0, y0 + r); s.absarc(x0 + r, y0 + r, r, Math.PI, Math.PI * 1.5); return s;
};
export const circ = (x, y, r) => { const s = new T.Shape(); s.absarc(x, y, r, 0, Math.PI * 2); return s; };
const AX = {
  x: new T.Matrix4().makeBasis(new T.Vector3(0, 1, 0), new T.Vector3(0, 0, 1), new T.Vector3(1, 0, 0)),
  y: new T.Matrix4().makeBasis(new T.Vector3(1, 0, 0), new T.Vector3(0, 0, 1), new T.Vector3(0, -1, 0)),
  z: new T.Matrix4(),
};

export class Part {
  constructor(name, parent, o = {}) {
    this.g = new T.Group(); this.g.name = name; this.g.userData = o; this.bins = new Map(); this.kids = [];
    if (parent) { parent.g.add(this.g); parent.kids.push(this); }
    if (o.at) this.g.position.set(...o.at);
    if (o.rot) this.g.rotation.set(...o.rot);
  }
  part(name, o) { return new Part(name, this, o); }
  add(m, geo) {
    if (geo.index) geo = geo.toNonIndexed();
    for (const k of Object.keys(geo.attributes)) if (!['position', 'normal', 'uv'].includes(k)) geo.deleteAttribute(k);
    if (!this.bins.has(m)) this.bins.set(m, []); this.bins.get(m).push(geo); return this;
  }
  // Köşeleri yuvarlatılmış kutu: aralıklarla
  box(m, x0, x1, y0, y1, z0, z1, r = 6) {
    const s = [x1 - x0, y1 - y0, z1 - z0], k = Math.min(r, Math.min(...s) * .49);
    const g = k > .3 ? new RoundedBoxGeometry(...s, k > 12 ? 4 : 2, k) : new T.BoxGeometry(...s);
    return this.add(m, g.translate((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2));
  }
  // Kesiti eksen boyunca uzatır. ax x: (y,z), y: (x,z), z: (x,y)
  ext(m, ax, shape, a, b, bev = 3, holes = []) {
    holes.forEach(h => shape.holes.push(h)); const L = b - a; bev = Math.min(bev, L * .45);
    let g = new T.ExtrudeGeometry(shape, { depth: L - 2 * bev, bevelEnabled: bev > 0, bevelSize: bev, bevelOffset: -bev, bevelThickness: bev, bevelSegments: 1, curveSegments: 14 });
    g.translate(0, 0, bev); g = toCreasedNormals(g, .62); g.applyMatrix4(AX[ax]);
    return this.add(m, ax === 'x' ? g.translate(a, 0, 0) : ax === 'y' ? g.translate(0, b, 0) : g.translate(0, 0, a));
  }
  // Dönel parça: profil [r, boy], eksen ax, başlangıç c
  rev(m, ax, c, prof, seg = 40) {
    let g = new T.LatheGeometry(prof.map(([r, h]) => new T.Vector2(Math.max(r, .001), h)), seg); g = toCreasedNormals(g.toNonIndexed(), .5);
    if (ax === 'z') g.rotateX(Math.PI / 2); else if (ax === 'x') g.rotateZ(-Math.PI / 2);
    return this.add(m, g.translate(...c));
  }
  cyl(m, ax, c, r, len, seg = 36, ch = Math.min(2, r * .15, len * .2)) { return this.rev(m, ax, c, [[0, 0], [r - ch, 0], [r, ch], [r, len - ch], [r - ch, len], [0, len]], seg); }
  tube(m, pts, r, seg = 60) { return this.add(m, new T.TubeGeometry(new T.CatmullRomCurve3(pts.map(p => new T.Vector3(...p)), false, 'centripetal'), seg, r, 10)); }
  // Kabuk: aynı sayıda noktalı halkaların arası dolar
  loft(m, R) {
    const P = []; for (let j = 0; j + 1 < R.length; j++) for (let k = 0; k + 1 < R[j].length; k++) { const a = R[j][k], b = R[j][k + 1], c = R[j + 1][k + 1], d = R[j + 1][k]; P.push(...a, ...b, ...c, ...a, ...c, ...d); }
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(P, 3)); g.setAttribute('uv', new T.Float32BufferAttribute(new Float32Array(P.length / 3 * 2), 2)); g.computeVertexNormals(); return this.add(m, toCreasedNormals(g, .5));
  }
  coil(m, a, b, R, r, n) {
    const A = new T.Vector3(...a), B = new T.Vector3(...b), d = B.clone().sub(A), L = d.length(); d.normalize();
    const u = new T.Vector3(0, 1, 0).cross(d).normalize(), v = d.clone().cross(u), P = [];
    for (let i = 0; i <= n * 12; i++) { const t = i / 12 * 2 * Math.PI; P.push(A.clone().addScaledVector(d, L * i / (n * 12)).addScaledVector(u, R * Math.cos(t)).addScaledVector(v, R * Math.sin(t))); }
    return this.add(m, new T.TubeGeometry(new T.CatmullRomCurve3(P), n * 24, r, 6));
  }
  bolts(ax, list, r = 7, m = mat.oxide, h = 6) { list.forEach(c => this.rev(m, ax, c, [[0, h * .3], [r * .5, h * .3], [r * .5, h], [r * .9, h], [r, h * .8], [r, 0]], 14)); return this; }
  // Izgara yarıkları: yüzeyde koyu ince kutular
  louvY(m, x0, x1, y, z0, z1, n) { const p = (z1 - z0) / n; for (let i = 0; i < n; i++) this.box(m, x0, x1, y - 2, y + 3, z0 + p * (i + .25), z0 + p * (i + .7), 1); return this; }
  louvX(m, x, y0, y1, z0, z1, n) { const p = (z1 - z0) / n; for (let i = 0; i < n; i++) this.box(m, x - 3, x + 3, y0, y1, z0 + p * (i + .25), z0 + p * (i + .7), 1); return this; }
  // Körük: (x aralığı) düşey dalgalı
  bellowsZ(m, x0, x1, y0, y1, z0, z1, n) { const p = (z1 - z0) / n; for (let i = 0; i < n; i++) this.box(m, x0 + (i % 2 ? 6 : 0), x1 - (i % 2 ? 6 : 0), y0 + (i % 2 ? 6 : 0), y1, z0 + p * i, z0 + p * (i + 1) + 1, 2); return this; }
  // Öne (-Y) bakan resimli yüz; yan: 'l' sola, 'u' yukarı
  face(draw, x0, x1, y, z0, z1, o = {}) {
    const W = Math.round((x1 - x0) * (o.q || 1.6)), H = Math.round((z1 - z0) * (o.q || 1.6)), c = document.createElement('canvas'); c.width = W; c.height = H;
    const k = c.getContext('2d'); k.scale(o.q || 1.6, o.q || 1.6); draw(k, x1 - x0, z1 - z0);
    const t = new T.CanvasTexture(c); t.colorSpace = T.SRGBColorSpace; t.anisotropy = 8;
    const mt = o.glow ? new T.MeshStandardMaterial({ map: t, color: 0x1c1c1c, emissiveMap: t, emissive: 0xffffff, emissiveIntensity: .72, roughness: .18 }) : new T.MeshStandardMaterial({ map: t, transparent: true, color: o.live ? 0xc4c4c4 : 0xffffff, roughness: .5, polygonOffset: true, polygonOffsetFactor: -2 });
    const ms = new T.Mesh(new T.PlaneGeometry(x1 - x0, z1 - z0), mt); ms.rotation.x = Math.PI / 2; ms.position.set((x0 + x1) / 2, y, (z0 + z1) / 2); ms.receiveShadow = true;
    if (o.wrap) { const w = new T.Group(); w.add(ms); w.position.set(...o.wrap.at); w.rotation.set(...o.wrap.rot); this.g.add(w); } else this.g.add(ms);
    return this;
  }
  // Canlı yüz: draw(ctx, W, H, st, reg) her değişimde yeniden çizilir; reg(x, y, w, h, komut) basılabilir bölge açar
  live(draw, x0, x1, y, z0, z1, o = {}) {
    this.face(() => { }, x0, x1, y, z0, z1, { q: 3, live: 1, ...o }); const w = this.g.children.at(-1), ms = w.isMesh ? w : w.children[0], map = ms.material.map, c = map.image, q = o.q || 3;
    ms.userData.liveName = draw.name; ms.userData.live = { regions: [], redraw(st) { const k = c.getContext('2d'), R = this.regions = []; k.setTransform(q, 0, 0, q, 0, 0); k.clearRect(0, 0, c.width, c.height); draw(k, x1 - x0, z1 - z0, st, (x, y, w, h, a) => R.push([x, y, w, h, a])); map.needsUpdate = true; }, hit(uv) { const x = uv.x * (x1 - x0), y = (1 - uv.y) * (z1 - z0); for (let i = this.regions.length - 1; i >= 0; i--) { const r = this.regions[i]; if (x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3]) return r[4]; } return ''; } };
    return this;
  }
  // Tek başına düğme: act komutu; basınca içeri girer
  btn(act, at, fn) { const p = this.part('Düğme', { act, at }); fn(p); return this; }
  text(s, x, y, z, h, o = {}) {
    const f = `${o.style || ''} ${o.w || 800} ${h}px ${o.font || 'Arial, "Liberation Sans", sans-serif'}`, k = document.createElement('canvas').getContext('2d'); k.font = f; const w = k.measureText(s).width * 1.06;
    return this.face((c, W, H) => { if (o.bg) { c.fillStyle = o.bg; c.fillRect(0, 0, W, H); } c.font = f; c.fillStyle = o.c || '#22262b'; c.textBaseline = 'middle'; c.textAlign = 'center'; c.fillText(s, W / 2, H * .54); }, x, x + w, y, z, z + h * 1.25, { q: 3, ...o });
  }
  done() {
    for (const [m, L] of this.bins) { const ms = new T.Mesh(mergeGeometries(L), m); ms.userData.base = 1; ms.castShadow = !m.transparent && !this.g.userData.noShadow; ms.receiveShadow = true; if (m.transparent) ms.renderOrder = 2; this.g.add(ms); }
    this.bins.clear(); this.kids.forEach(k => k.done()); return this;
  }
}

// ---- Hazır parçalar ----
export const warn = (p, x, y, z, w = 70, h = 45) => p.face((c, W, H) => { c.fillStyle = '#f2cf1d'; c.fillRect(0, 0, W, H); c.fillStyle = '#1a1a1a'; c.beginPath(); c.moveTo(H * .5, H * .15); c.lineTo(H * .85, H * .8); c.lineTo(H * .15, H * .8); c.fill(); for (let i = 0; i < 4; i++) c.fillRect(H, H * (.2 + .17 * i), W - H * 1.2, H * .06); }, x, x + w, y, z, z + h, { q: 3 });
export const estop = (p, x, y, z, r = 20) => p.cyl(mat.yellow, 'y', [x, y - 6, z], r * 1.35, 6).rev(mat.red, 'y', [x, y - 6 - r * 1.3, z], [[0, 0], [r * .8, 0], [r, r * .3], [r, r * .6], [r * .55, r * .8], [r * .55, r * 1.3]], 28);
export const gauge = (p, x, y, z, r) => { p.cyl(mat.black, 'y', [x, y - 14, z], r, 14); p.face((c, W, H) => { c.fillStyle = '#f7f7f4'; c.beginPath(); c.arc(W / 2, H / 2, W * .48, 0, 7); c.fill(); c.strokeStyle = '#222'; c.lineWidth = W * .025; for (let i = 0; i < 11; i++) { const a = 2.36 + i * .471; c.beginPath(); c.moveTo(W / 2 + Math.cos(a) * W * .4, H / 2 + Math.sin(a) * W * .4); c.lineTo(W / 2 + Math.cos(a) * W * .31, H / 2 + Math.sin(a) * W * .31); c.stroke(); } c.strokeStyle = '#c22'; c.beginPath(); c.moveTo(W / 2, H / 2); c.lineTo(W * .7, H * .27); c.stroke(); }, x - r * .85, x + r * .85, y - 14.6, z - r * .85, z + r * .85, { q: 4 }); };
export const flow = (p, x, y, z, h, knob = mat.red) => { p.box(mat.plastic, x - 22, x + 22, y - 22, y, z, z + h, 5).box(mat.glass, x - 13, x + 13, y - 34, y - 22, z + 20, z + h - 20, 4).cyl(mat.red, 'z', [x, y - 27, z + h * .5], 6, 10, 14).cyl(knob, 'y', [x, y - 52, z + 4], 15, 30, 20); };
export const roller = (p, m, x, y, z, r, w = 26, hub = mat.steel) => { p.rev(m, 'y', [x, y - w, z], [[r * .3, 0], [r, 0], [r, w * .25], [r * .86, w * .5], [r, w * .75], [r, w], [r * .3, w]], 44); p.cyl(hub, 'y', [x, y - w - 8, z], r * .3, w + 16, 20); };
export const spool = (p, x, y, z, r, w, rim = mat.plastic) => { p.cyl(rim, 'y', [x, y - w, z], r, 6, 56).cyl(rim, 'y', [x, y - 6, z], r, 6, 56).cyl(mat.brass, 'y', [x, y - w + 6, z], r * .78, w - 12, 56).cyl(mat.green, 'y', [x, y - w - 3, z], r * .42, 4, 40).cyl(mat.steel, 'y', [x, y - w - 26, z], r * .14, w + 26, 20); };
// Kumanda ekranları (temsili)
export const keys = (c, x, y, nx, ny, w, h, f, cols) => { for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) { c.fillStyle = (cols && cols[(i * 7 + j * 3) % cols.length]) || '#d8d5c6'; c.fillRect(x + i * w + w * .1, y + j * h + h * .12, w * .8, h * .72); c.fillStyle = f || '#444'; c.fillRect(x + i * w + w * .3, y + j * h + h * .42, w * .4, h * .1); } };

// Açık renk düğme başlığı: x,y,z ön yüz
export const push = (p, act, x, y, z, w, h, m, label, c = '#fff') => p.btn(act, [x, y, z], b => { b.box(m, -w / 2, w / 2, -8, 4, -h / 2, h / 2, 3); if (label) b.face((k, W, H) => { k.fillStyle = c; k.font = `700 ${H * .5}px Arial`; k.textAlign = 'center'; k.textBaseline = 'middle'; k.fillText(label, W / 2, H * .54, W * .92); }, -w / 2, w / 2, -8.6, -h / 2, h / 2, { q: 5 }); });
export const stopBtn = (p, x, y, z, r) => { p.cyl(mat.yellow, 'y', [x, y - 6, z], r * 1.35, 6); p.btn('estop', [x, y, z], b => b.rev(mat.red, 'y', [0, -6 - r * 1.3, 0], [[0, 0], [r * .8, 0], [r, r * .3], [r, r * .6], [r * .55, r * .8], [r * .55, r * 1.3]], 28)); };

// Şeffaf plastik tel makarası: kaburgalı yanaklar, içinde sarılı tel
export const clearSpool = (p, x, y, z, r, w) => { const c = [[r * .3, 0], [r, 0], [r, 2.5], [r * .3, 2.5]]; p.rev(mat.glass, 'y', [x, y - w, z], c, 56); p.rev(mat.plastic, 'y', [x, y - 4, z], c, 56); p.rev(mat.plastic, 'y', [x, y - w - 1, z], [[r * .95, 0], [r, 0], [r, 4], [r * .95, 4]], 56); p.cyl(mat.brass, 'y', [x, y - w + 5, z], r * .74, w - 10, 56).cyl(mat.plastic, 'y', [x, y - w - 3, z], r * .34, 6, 40).cyl(mat.steel, 'y', [x, y - w - 9, z], r * .2, 8, 24); for (let i = 0; i < 24; i++) { const a = i / 24 * 6.2832; p.tube(mat.plastic, [[x + Math.cos(a) * r * .36, y - w - 1, z + Math.sin(a) * r * .36], [x + Math.cos(a) * r * .97, y - w - 1, z + Math.sin(a) * r * .97]], 1, 1); } for (let i = 0; i < 6; i++) p.cyl(mat.dsteel, 'y', [x + Math.cos(i * 1.047) * r * .13, y - w - 11, z + Math.sin(i * 1.047) * r * .13], r * .02, 3, 8); };
export const knob = (p, x, y, z, r) => { p.rev(mat.gold, 'y', [x, y - 26, z], [[0, 0], [r * .7, 0], [r, 5], [r, 14], [r * .4, 18], [r * .4, 26], [0, 26]], 14); for (let i = 0; i < 12; i++) { const a = i * .5236; p.cyl(mat.gold, 'y', [x + Math.cos(a) * r, y - 21, z + Math.sin(a) * r], r * .12, 9, 8); } p.cyl(mat.dsteel, 'y', [x, y - 29, z], r * .22, 4, 6); };

export const eye = (p, x, y, z, m = mat.yellow) => { p.cyl(m, 'z', [x, y, z], 20, 12, 24); p.add(m, new T.TorusGeometry(22, 7, 10, 28).rotateX(Math.PI / 2).translate(x, y, z + 36)); };
// Mitsubishi üç elmas işareti
export const diamonds = (p, x, y, z, h, c = '#d8202a') => p.face((k, W, H) => { k.fillStyle = c; const s = H * .5, d = (a, b, g) => { k.save(); k.translate(a, b); k.rotate(g); k.beginPath(); k.moveTo(0, 0); k.lineTo(s * .29, -s * .5); k.lineTo(0, -s); k.lineTo(-s * .29, -s * .5); k.fill(); k.restore(); }; for (const g of [0, 2.0944, -2.0944]) d(W / 2, H * .62, g); }, x, x + h * 1.15, y, z, z + h, { q: 4 });
export const plate = (p, x, y, z, w, h, s, bg = '#2456a8') => p.face((k, W, H) => { k.fillStyle = '#e4e7ea'; k.fillRect(0, 0, W, H); k.fillStyle = bg; k.beginPath(); k.ellipse(W * .27, H / 2, W * .23, H * .38, 0, 0, 7); k.fill(); k.fillStyle = '#fff'; k.font = `900 ${H * .34}px Arial`; k.textAlign = 'center'; k.textBaseline = 'middle'; k.fillText('SMEC', W * .27, H * .53); k.fillStyle = '#1f3f80'; k.font = `700 ${H * .26}px Arial`; k.fillText(s, W * .75, H * .53, W * .44); }, x, x + w, y, z, z + h, { q: 3 });

// Fotoğraflardaki küçük etiketler: 'kitap' mavi kılavuz işareti, 'uyari' sarı üçgen, 'yasak' kırmızı halka, 'kalp' kalp pili yasağı
export const sign = (p, kind, x, y, z, d, o = {}) => p.face((k, W, H) => {
  const c = W / 2; k.lineJoin = 'round'; if (kind === 'uyari') { k.fillStyle = '#17181a'; k.beginPath(); k.moveTo(c, H * .04); k.lineTo(W * .99, H * .92); k.lineTo(W * .01, H * .92); k.closePath(); k.fill(); k.fillStyle = '#f6c81c'; k.beginPath(); k.moveTo(c, H * .15); k.lineTo(W * .89, H * .86); k.lineTo(W * .11, H * .86); k.closePath(); k.fill(); k.fillStyle = '#17181a'; if (o.bolt) { k.beginPath(); k.moveTo(W * .55, H * .34); k.lineTo(W * .4, H * .6); k.lineTo(W * .5, H * .6); k.lineTo(W * .44, H * .82); k.lineTo(W * .62, H * .54); k.lineTo(W * .51, H * .54); k.fill(); } else { k.fillRect(W * .465, H * .4, W * .07, H * .24); k.beginPath(); k.arc(c, H * .74, W * .045, 0, 7); k.fill(); } return; }
  k.fillStyle = '#fff'; k.beginPath(); k.arc(c, c, c * .98, 0, 7); k.fill(); if (kind === 'kitap') { k.fillStyle = '#1b4f9c'; k.beginPath(); k.arc(c, c, c * .9, 0, 7); k.fill(); k.fillStyle = '#fff'; k.beginPath(); k.moveTo(W * .22, H * .34); k.lineTo(c, H * .42); k.lineTo(W * .78, H * .34); k.lineTo(W * .78, H * .68); k.lineTo(c, H * .76); k.lineTo(W * .22, H * .68); k.fill(); k.fillStyle = '#1b4f9c'; k.fillRect(W * .485, H * .42, W * .03, H * .33); k.fillRect(W * .62, H * .5, W * .05, H * .16); return; }
  k.fillStyle = '#17181a'; if (kind === 'kalp') { k.beginPath(); k.moveTo(W * .56, H * .74); k.bezierCurveTo(W * .3, H * .52, W * .36, H * .3, W * .56, H * .42); k.bezierCurveTo(W * .78, H * .3, W * .82, H * .52, W * .56, H * .74); k.fill(); k.fillRect(W * .3, H * .36, W * .04, H * .3); } else { k.fillRect(W * .4, H * .3, W * .26, H * .08); k.fillRect(W * .56, H * .3, W * .08, H * .2); k.fillRect(W * .4, H * .56, W * .18, H * .18); }
  k.strokeStyle = '#c4161c'; k.lineWidth = W * .1; k.beginPath(); k.arc(c, c, c * .84, 0, 7); k.moveTo(W * .22, H * .22); k.lineTo(W * .78, H * .78); k.stroke();
}, x, x + d, y, z, z + d, { q: 3, ...o });
// Kırmızı başlıklı siyah uyarı etiketi (SMEC): yazılar küçük satırlarla gösterilir
export const caution = (p, x, y, z, w, h, t, o = {}) => p.face((k, W, H) => { const r = Math.min(H * .22, 16), pic = o.pic ? Math.min(H, W * .42) : 0; k.fillStyle = '#131416'; k.fillRect(0, 0, W, H); k.fillStyle = '#c91d24'; k.fillRect(pic, 0, W - pic, r); k.fillStyle = '#fff'; k.font = `700 ${r * .72}px Arial`; k.textBaseline = 'middle'; k.textAlign = 'center'; k.fillText(t, (W + pic) / 2, r * .55); if (pic) { k.fillStyle = '#f4f4f2'; k.beginPath(); k.arc(pic / 2, H / 2, pic * .4, 0, 7); k.fill(); k.strokeStyle = '#131416'; k.lineWidth = pic * .07; k.beginPath(); k.moveTo(pic * .3, H / 2 + pic * .2); k.lineTo(pic * .5, H / 2 - pic * .2); k.lineTo(pic * .7, H / 2 + pic * .2); k.stroke(); } k.fillStyle = '#b9bcbe'; const n = Math.max(2, Math.floor((H - r) / 7)); for (let i = 0; i < n; i++) k.fillRect(pic + W * .04, r + (H - r) * (i + .4) / n, (W - pic) * (.9 - (i * 37 % 5) * .07), 1.6); }, x, x + w, y, z, z + h, { q: 3, ...o });
