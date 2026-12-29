// Parça ve takım tarafı: tezgahın G koda göre yürümesi, talaş kaldırma, tel izi
import * as T from 'three';
import { Part, mat as m } from './kit.js';
const water = new T.MeshPhysicalMaterial({ color: 0xbfe2f2, roughness: .08, transparent: true, opacity: .42, depthWrite: false }), tank = new T.MeshPhysicalMaterial({ color: 0x4d6f73, roughness: .06, metalness: 0, transparent: true, opacity: .3, depthWrite: false }), dark = new T.MeshStandardMaterial({ color: 0x0b0c0e, roughness: .8 }), cutM = new T.MeshStandardMaterial({ color: 0xc2cdd6, roughness: .24, metalness: .92, side: T.DoubleSide });
const Zv = new T.Vector3(0, 1, 0), A = new T.Vector3(), B = new T.Vector3(), D = new T.Vector3(), Q = new T.Quaternion(), S = new T.Vector3(), M = new T.Matrix4();
const rod = (o, a, b, r) => { A.set(...a); B.set(...b); D.subVectors(B, A); const L = D.length(); o.position.copy(A).addScaledVector(D, .5); o.quaternion.setFromUnitVectors(Zv, D.normalize()); o.scale.set(r, L, r); };
const cylM = (mt, seg = 10) => { const c = new T.Mesh(new T.CylinderGeometry(1, 1, 1, seg), mt); c.castShadow = !mt.transparent; return c; };
export const lerp = (a, b, t) => a + (b - a) * t;

// ---- Tel erozyon ----
// o: {w:[x,y] tel ekseni, c:[x,y] parça ortası, top, th, x0, x1, ym, zl, zu, low, up, strokes:{X,Y}, r}
export function wireSim(R, o) {
  const plate = new T.Mesh(new T.BoxGeometry(1, 1, 1), m.work), wire = cylM(m.brass, 8), jets = [cylM(water), cylM(water)], N = 9000, kerf = new T.InstancedMesh(new T.CylinderGeometry(1, 1, 1, 7), dark, N); plate.castShadow = plate.receiveShadow = true; kerf.frustumCulled = false; kerf.count = 0;
  const hole = cylM(dark, 20), glow = new T.Mesh(new T.SphereGeometry(5, 12, 8), new T.MeshBasicMaterial({ color: 0x9fd4ff, transparent: true, opacity: .8 })); R.g.add(plate, wire, kerf, hole, glow, ...jets); let tk; if (o.tank) { tk = new T.Mesh(new T.BoxGeometry(1, 1, 1), tank); tk.renderOrder = 3; R.g.add(tk); } let off = [0, 0], step = .5, acc = 0, lvl = 0;
  const pos = a => [a.X + off[0], a.Y + off[1]], zm = o.top + o.th;
  return {
    prepare(cnc) { const [a, b, c, d] = cnc.bounds; off = [o.c[0] - (a + c) / 2, o.c[1] - (b + d) / 2]; const hx = (c - a) / 2 + 40, hy = Math.max(o.ym, (d - b) / 2 + 35), x0 = Math.min(o.x0, o.c[0] - hx); plate.position.set((x0 + o.x1) / 2, o.c[1], o.top + o.th / 2); plate.scale.set(o.x1 - x0, hy * 2, o.th); let L = 0; cnc.path.forEach(s => s.rapid || (L += s.len)); step = Math.max(.5, L / (N - 50)); const lim = (p, q, w) => { const lo = Math.min(p, 0), hi = Math.max(q, 0), k = (lo + hi) / 2; return [k - w / 2, k + w / 2]; }; cnc.cfg.limit = { X: lim(a, c, o.strokes.X), Y: lim(b, d, o.strokes.Y), U: [-o.uv, o.uv], V: [-o.uv, o.uv] }; const s = cnc.path.find(s => !s.rapid); this.start = s ? s.from : { X: 0, Y: 0 }; this.reset(); },
    reset() { kerf.count = 0; kerf.instanceMatrix.needsUpdate = true; acc = 0; const [x, y] = pos(this.start); rod(hole, [x, y, o.top - .3], [x, y, zm + .3], o.hole || 2); },
    cut(f, t, cnc, s) { if (!s || s.rapid || !cnc.wire) return; const L = Math.hypot(t.X - f.X, t.Y - f.Y, t.U - f.U, t.V - f.V); acc += L; if (acc < step * .98 || kerf.count >= N) return; acc = 0; const [x, y] = pos(t), k = v => (v - o.zl) / (o.zu - o.zl), a = k(o.top - .4), b = k(zm + .4); A.set(x + t.U * a, y + t.V * a, o.top - .4); B.set(x + t.U * b, y + t.V * b, zm + .4); D.subVectors(B, A); const H = D.length(); Q.setFromUnitVectors(Zv, D.normalize()); S.set(o.r, H, o.r); kerf.setMatrixAt(kerf.count++, M.compose(A.add(B).multiplyScalar(.5), Q, S)); kerf.instanceMatrix.needsUpdate = true; },
    apply(cnc, dt) {
      const a = cnc.ax, [x, y] = pos(a), dx = x - o.w[0], dy = y - o.w[1]; o.low.g.position.set(dx, dy, 0); o.up.g.position.set(dx, dy, 0); o.uvPart?.g.position.set(a.U, a.V, 0); wire.visible = cnc.wire; rod(wire, [x, y, o.zl], [x + a.U, y + a.V, o.zu], .9); const j = cnc.cool && cnc.on; jets.forEach(q => q.visible = j); if (j) { const w = 4 + Math.random() * 1.2; rod(jets[0], [x + a.U, y + a.V, o.zu], [x + a.U * .5, y + a.V * .5, zm], w); rod(jets[1], [x, y, o.zl], [x, y, o.top], w); }
      glow.visible = !!cnc.cutting && cnc.wire; glow.position.set(x, y, zm + 1); glow.scale.setScalar(.5 + Math.random() * .7); if (tk) { lvl += Math.max(-dt / 5, Math.min(dt / 5, (cnc.fill && cnc.on ? 1 : 0) - lvl)); tk.visible = lvl > .01; const [x0, x1, y0, y1, z0, z1] = o.tank; tk.position.set((x0 + x1) / 2, (y0 + y1) / 2, z0 + (z1 - z0) * lvl / 2); tk.scale.set(x1 - x0, y1 - y0, Math.max(.01, (z1 - z0) * lvl)); return lvl !== (cnc.fill && cnc.on ? 1 : 0); }
    },
  };
}

// ---- Freze kütüğü: yükseklik ızgarası ----
export function millStock(parent, z0) {
  const g = new T.Group(); parent.g.add(g); let ms, nx, ny, cs, X0, Y0, H, dirty = false, top = 1, thick = 64;
  const vise = [];
  return {
    g, vise,
    prepare(cnc) {
      const [a, b, c, d] = cnc.bounds; let zmin = 0; cnc.path.forEach(s => { if (!s.rapid && s.to.Z < zmin) zmin = s.to.Z; }); let w = 150, h = 100, cx = 0, cy = 0; const small = a > -130 && c < 130 && b > -85 && d < 85; if (!small) { w = Math.min(1100, c - a); h = Math.min(560, d - b); cx = (a + c) / 2; cy = (b + d) / 2; } vise.forEach(p => p.g.visible = small); thick = Math.max(small ? 64 : 40, Math.min(152, -zmin + 4)); if (!small) thick = 152; this.size = [w, h]; cs = Math.max(1, w / 260, h / 260); nx = Math.round(w / cs) + 1; ny = Math.round(h / cs) + 1; X0 = cx - w / 2; Y0 = cy - h / 2; this.reset();
    },
    reset() {
      if (ms) { g.remove(ms); ms.geometry.dispose(); } H = new Float32Array(nx * ny).fill(top); const P = [], I = [], nv = nx * ny; for (let j = 0; j < ny; j++) for (let i = 0; i < nx; i++) P.push(X0 + i * cs, Y0 + j * cs, z0 + top); for (let j = 0; j < ny - 1; j++) for (let i = 0; i < nx - 1; i++) { const a = j * nx + i; I.push(a, a + 1, a + nx + 1, a, a + nx + 1, a + nx); }
      const ring = []; for (let i = 0; i < nx; i++) ring.push(i); for (let j = 1; j < ny; j++) ring.push(j * nx + nx - 1); for (let i = nx - 2; i >= 0; i--) ring.push((ny - 1) * nx + i); for (let j = ny - 2; j > 0; j--) ring.push(j * nx); const n = ring.length; this.ring = ring; this.nv = nv; ring.forEach(v => P.push(P[v * 3], P[v * 3 + 1], z0 + top)); ring.forEach(v => P.push(P[v * 3], P[v * 3 + 1], z0 - thick)); for (let k = 0; k < n; k++) { const q = (k + 1) % n, a = nv + k, b = nv + q; I.push(a, a + n, b + n, a, b + n, b); }
      const ge = new T.BufferGeometry(); ge.setAttribute('position', new T.Float32BufferAttribute(P, 3)); ge.setIndex(I); ge.computeVertexNormals(); ms = new T.Mesh(ge, cutM); ms.castShadow = ms.receiveShadow = true; g.add(ms);
    },
    cut(f, t, r, ball, cone) { // takım ucu yolu, r yarıçap
      const zl = Math.min(f.Z, t.Z); if (zl >= top) return; const i0 = Math.max(0, Math.ceil((Math.min(f.X, t.X) - r - X0) / cs)), i1 = Math.min(nx - 1, Math.floor((Math.max(f.X, t.X) + r - X0) / cs)), j0 = Math.max(0, Math.ceil((Math.min(f.Y, t.Y) - r - Y0) / cs)), j1 = Math.min(ny - 1, Math.floor((Math.max(f.Y, t.Y) + r - Y0) / cs)), dx = t.X - f.X, dy = t.Y - f.Y, L2 = dx * dx + dy * dy, r2 = r * r;
      for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) { const x = X0 + i * cs - f.X, y = Y0 + j * cs - f.Y, k = L2 ? Math.max(0, Math.min(1, (x * dx + y * dy) / L2)) : 1, q = (x - dx * k) ** 2 + (y - dy * k) ** 2; if (q > r2) continue; let z = L2 ? f.Z + (t.Z - f.Z) * k : zl; if (ball) z += r - Math.sqrt(r2 - q); else if (cone) z += Math.sqrt(q) * .36; const n = j * nx + i; if (z < H[n]) { H[n] = Math.max(z, -thick); dirty = true; } }
    },
    flush() { if (!dirty) return false; dirty = false; const p = ms.geometry.attributes.position, a = p.array; for (let k = 0; k < nx * ny; k++) a[k * 3 + 2] = z0 + H[k]; this.ring.forEach((v, k) => a[(this.nv + k) * 3 + 2] = z0 + H[v]); p.needsUpdate = true; ms.geometry.computeVertexNormals(); return true; },
  };
}

// ---- Torna parçası: her Z diliminde dış ve iç yarıçap ----
export function latheStock(parent, xf, bore = 0) { // xf: parça alnının ayna eksenindeki yeri
  const st = .5, SG = 64; let ms, n, L = 172, R0 = 27.5, o, i, dirty = false;
  return {
    get r() { return R0; },
    prepare(cnc) { let x = 0, z = 0; cnc.path.forEach(s => { if (!s.rapid) { x = Math.max(x, Math.min(s.from.X, s.to.X)); z = Math.min(z, s.to.Z); } }); R0 = Math.min(110, Math.max(12, Math.ceil(x / 2 + .5))); this.reset(); },
    reset() {
      n = Math.round((L + 2 + 76) / st) + 1; o = new Float32Array(n).fill(R0); i = new Float32Array(n); if (ms) { parent.g.remove(ms); ms.geometry.dispose(); } const P = new Float32Array(2 * n * (SG + 1) * 3), I = [], w = SG + 1; for (let a = 0; a < 2 * n - 1; a++) for (let b = 0; b < SG; b++) { const k = a * w + b; I.push(k, k + 1, k + w, k + 1, k + w + 1, k + w); }
      const g = new T.BufferGeometry(); g.setAttribute('position', new T.BufferAttribute(P, 3)); g.setAttribute('normal', new T.BufferAttribute(new Float32Array(P.length), 3)); g.setIndex(I); ms = new T.Mesh(g, cutM); ms.castShadow = ms.receiveShadow = true; ms.frustumCulled = false; parent.g.add(ms); dirty = true; this.flush();
    },
    cut(f, t, kind, dr) { const z0 = Math.min(f.Z, t.Z), z1 = Math.max(f.Z, t.Z), at = z => (z + L + 76) / st, dz = t.Z - f.Z; let a = Math.round(at(kind === 'drill' ? z0 : z0)), b = Math.round(at(z1)); if (kind === 'drill') b = n - 1; a = Math.max(0, a); b = Math.min(n - 1, b); for (let k = a; k <= b; k++) { const z = k * st - L - 76, u = Math.abs(dz) < 1e-6 ? 1 : Math.max(0, Math.min(1, (z - f.Z) / dz)), x = Math.abs(dz) < 1e-6 ? Math.min(f.X, t.X) : f.X + (t.X - f.X) * u, r = Math.max(0, x / 2); if (kind === 'od') { if (r < o[k]) { o[k] = r; dirty = true; } } else { const q = kind === 'drill' ? Math.min(dr, (z - z0) * 1.7) : r; if (q > i[k]) { i[k] = Math.min(q, o[k]); dirty = true; } } } },
    flush() {
      if (!dirty) return false; dirty = false; const g = ms.geometry, P = g.attributes.position.array, N = g.attributes.normal.array, w = SG + 1; const rows = 2 * n, rr = k => k < n ? o[k] : Math.min(i[2 * n - 1 - k], o[2 * n - 1 - k]), zz = k => xf + (k < n ? k : 2 * n - 1 - k) * st - L - 76; for (let k = 0; k < rows; k++) { const r = rr(k), k0 = Math.max(0, k - 1), k1 = Math.min(rows - 1, k + 1), dr = rr(k1) - rr(k0), dx = zz(k1) - zz(k0), l = Math.hypot(dr, dx) || 1, nr = dx / l, nx = -dr / l; for (let b = 0; b <= SG; b++) { const a = b / SG * 2 * Math.PI, q = (k * w + b) * 3, c = Math.cos(a), s = Math.sin(a); P[q] = zz(k); P[q + 1] = r * c; P[q + 2] = r * s; N[q] = nx; N[q + 1] = nr * c; N[q + 2] = nr * s; } } g.attributes.position.needsUpdate = g.attributes.normal.needsUpdate = true; return true;
    },
  };
}
// Freze takımı: programdaki T satırının açıklamasından çap ve tür
export function millTools(text, def) {
  const o = { ...def }; for (const l of text.toUpperCase().split('\n')) { const t = l.match(/\bT(\d+)\b/), d = l.match(/(?:D|Ø|R)\s*(\d+(?:\.\d+)?)/); if (!t || !d || !/\(/.test(l)) continue; const n = +t[1], c = l.slice(l.indexOf('(')); const dd = c.match(/\bD\s*(\d+(?:\.\d*)?)/); if (dd) o[n] = { d: +dd[1], kind: /MATKAP|DRILL/.test(c) ? 'drill' : /KURE|KÜRE|BALL|BILYA/.test(c) ? 'ball' : +dd[1] >= 40 ? 'face' : 'flat', name: c.replace(/[()]/g, '').trim().slice(0, 34) }; } return o;
}
export function buildTool(sp, t, tip) {
  const p = new Part('Takım', sp), r = t.d / 2, z = tip; if (t.kind === 'face') { p.rev(m.dsteel, 'z', [0, 0, z + 3], [[0, 0], [r - 4, 0], [r - 2, 6], [r - 2, 26], [20, 34], [16, 52], [0, 52]]); for (let i = 0; i < 5; i++) { const a = i * 1.2566, c = Math.cos(a), s = Math.sin(a); p.box(m.gold, c * (r - 5) - 4, c * (r - 5) + 4, s * (r - 5) - 4, s * (r - 5) + 4, z, z + 9, 1); } }
  else { const L = 44; p.rev(m.gold, 'z', [0, 0, z], t.kind === 'ball' ? [[0, 0], [r * .5, r * .134], [r * .87, r * .5], [r, r], [r, L], [0, L]] : t.kind === 'drill' ? [[0, 0], [r, r * .36], [r, L], [0, L]] : [[0, 0], [r, 0], [r, L * .55], [r, L], [0, L]], 24); if (t.kind !== 'ball') for (let i = 0; i < 26; i++) { const a = i * .33, c = Math.cos(a) * r * .8, s = Math.sin(a) * r * .8; for (const q of [1, -1]) p.box(m.oxide, q * c - r * .24, q * c + r * .24, q * s - r * .24, q * s + r * .24, z + 1 + i * 1.05, z + 2.4 + i * 1.05, 0); } }
  p.done(); sp.kids.pop(); return p;
}
export function jet(R, list) { const L = list.map(() => { const c = cylM(water); R.g.add(c); return c; }); return on => L.forEach((c, i) => { c.visible = on; if (on) { const [a, b] = list[i](); rod(c, a, b, 1.6 + Math.random() * .7); } }); }
