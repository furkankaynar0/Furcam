// Dört tezgahın çizimini programın okuduğu ikili dosyaya (.tzg, okuyan: src/MachineBody.cpp) çevirir.
// Gerekenler: npm i three playwright (başka bir klasörde). Kullanım:
//   NODE_PATH=KLASÖR/node_modules node cevir.js ../../resources/tezgah KLASÖR
const { chromium } = require('playwright'), http = require('http'), fs = require('fs'), path = require('path'), zlib = require('zlib');
(async () => {
  const out = process.argv[2], mods = process.argv[3]; const mime = f => f.endsWith('.js') ? 'text/javascript' : 'text/html';
  const sv = http.createServer((q, r) => { let u = q.url.split(/[?#]/)[0]; const f = u.startsWith('/src/') ? path.join(__dirname, u.slice(5)) : u === '/' ? '' : path.join(mods, u);
    if (!f) { r.writeHead(200, { 'content-type': 'text/html' }); return r.end('<script type="importmap">{"imports":{"three":"/node_modules/three/build/three.module.js","three/addons/":"/node_modules/three/examples/jsm/"}}</script>'); }
    fs.readFile(f, (e, d) => { r.writeHead(e ? 404 : 200, { 'content-type': mime(f) }); r.end(d); }); }).listen(0);
  const b = await chromium.launch(), p = await b.newPage(); p.on('pageerror', e => console.log('PE', e.stack)); p.on('console', m => m.type() === 'error' && console.log('ERR', m.text()));
  await p.goto(`http://localhost:${sv.address().port}/`);
  for (const id of ['wellon', 'smec', 'sodick', 'fx30']) {
    const r = await p.evaluate(async id => {
      const T = await import('three'), { mat } = await import('/src/kit.js'), mk = (await import(`/src/${id}.js`))[id], M = mk(), root = M.root.g; root.updateMatrixWorld(true);
      const GR = { wellon: { 'Kolon': 'column', 'Takım magazini': 'column', 'Kızak': 'saddle', 'Tabla': 'table', 'Divizör': 'divizor', 'Kafa': 'head' }, smec: { 'Z arabası': 'cz', 'X kızağı': 'cx', 'Punta': 'tail', 'Ayna bölmesi': 'bolme', 'İş mili kutusu': 'bolme' }, sodick: { 'Tank': 'tabla', 'Tank kapısı': 'tabla', 'Tabla': 'tabla', 'Alt kol': 'low', 'Z / UV başlığı': 'up' }, fx30: { 'Kafa': 'head', 'Kafa kapağı': 'head', 'Alt kol': 'low', 'Z / UV başlığı': 'up' } }[id];
      const SKIP = new Set(['Mengene', 'Pabuç', 'Ayna', 'Taret', 'İş mili']), PANEL = new Set(['M80 kumanda', 'Kumanda kolu', 'Fanuc kumanda', 'Kumanda', 'Kumanda dolabı', 'El kumandası']);
      const APART = new Set(['Talaş konveyörü', 'Dielektrik ünitesi', 'Soğutma']);  // yalnız tüm tezgahta görünür
      const kindOf = new Map(); const srgb = c => { const h = c.getHex(); return [h >> 16 & 255, h >> 8 & 255, h & 255].map(v => v / 255); };
      const colour = m => { let c = srgb(m.color), k; if (m === mat.lamp) return [1.32 + 2, 1.32, 1.28]; if (m === mat.inox || m === mat.ground) k = 3; else if (m.metalness > .5) k = 0; else if (m.roughness >= .55 || [mat.plastic, mat.cable, mat.bluehose, mat.orange].includes(m)) k = 2; else k = 1; return [c[0] + 2 * k, c[1], c[2]]; };
      const parts = [], faces = [], blobs = [], bySig = new Map(); let tower = 0; const towers = new Map();
      const F32 = a => { const u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode(...u.subarray(i, i + 32768)); return btoa(s); };
      const mat16 = m => m.elements.map(v => Math.round(v * 1e5) / 1e5);
      const get = (sig, o) => { if (!bySig.has(sig)) { bySig.set(sig, parts.length); parts.push({ ...o, pos: [], nor: [], col: [], tri: 0 }); } return parts[bySig.get(sig)]; };
      const walk = (g, st) => {
        const u = g.userData || {}, n = g.name; if (SKIP.has(n)) return; const s = { ...st };
        if (GR[n]) s.group = GR[n]; if (PANEL.has(n)) { s.panel = 1; s.cover = 0; } else if (u.cover || APART.has(n)) s.cover = 1;
        const own = u.act || u.slide || u.open || n === 'Disk'; if (own) { s.sig = 'own' + parts.length + ':' + n + g.id; s.m = g.matrixWorld.clone(); s.act = u.act || ''; s.slide = u.slide || null; s.open = u.open || null; s.name = n; }
        const inv = s.m ? s.m.clone().invert() : new T.Matrix4();
        for (const o of g.children) {
          if (o.isMesh && o.userData.base) {
            const m = o.material, glass = m.transparent ? 1 - m.opacity : 0, lamp = m === mat.lamp, tw = !lamp && m.emissive && m.emissive.getHex() && m.emissiveIntensity === 0; let tag = glass ? 'g' + glass : lamp ? 'isik' : ''; if (tw) { if (!towers.has(m)) towers.set(m, tower++); tag = 'kule' + towers.get(m); }
            const sig = [s.sig || '', s.group, s.cover, s.panel, tag].join('|'), P = get(sig, { group: s.group, cover: s.cover, panel: s.panel, act: s.act || '', slide: s.slide, open: s.open, m: s.m ? mat16(s.m) : null, glass, tag: glass ? '' : tag, name: s.name || n });
            const G = o.geometry.clone().applyMatrix4(inv.clone().multiply(o.matrixWorld)), a = G.index ? G.toNonIndexed() : G, A = a.attributes.position.array, N = a.attributes.normal.array, c = colour(m); P.pos.push(A); P.nor.push(N); P.col.push([A.length / 9, c]); P.tri += A.length / 9;
          } else if (o.isMesh && o.material.map) face(o, s, inv); else if (o.isGroup && !o.userData.act && o.children.length === 1 && o.children[0].isMesh && o.children[0].material.map && !o.name) face(o.children[0], s, inv); else if (o.isGroup) walk(o, s);
        }
      };
      const face = (o, s, inv) => { const L = o.userData.live, w = o.geometry.parameters.width, h = o.geometry.parameters.height, c = o.material.map.image; const sig = [s.sig || '', s.group, s.cover, s.panel, ''].join('|');
        faces.push({ sig, group: s.group, cover: s.cover, panel: s.panel, act: s.act || '', slide: s.slide, open: s.open, base: s.m ? mat16(s.m) : null, m: mat16(inv.clone().multiply(o.matrixWorld)), w, h, live: L ? o.userData.liveName : '', glow: o.material.emissiveMap ? 1 : 0, q: c.width / w, png: L ? '' : c.toDataURL('image/png').split(',')[1] }); };
      walk(root, { group: 'base', cover: 0, panel: 0 });
      return { parts: parts.map(P => { const n = P.tri * 9, a = new Float32Array(n), b = new Float32Array(n); let k = 0; for (const x of P.pos) { a.set(x, k); k += x.length; } k = 0; for (const x of P.nor) { b.set(x, k); k += x.length; } return { ...P, pos: F32(a), nor: F32(b) }; }), faces, info: { w: M.w, center: M.center, dir: M.dir, close: M.close, panel: M.panel, lamp: M.lamp } };
    }, id);
    // ---- sıkıştırma ----
    const bufs = [], pal = new Map(), png = []; const u8 = []; const vi = (o, v) => { while (v > 127) { o.push(v & 127 | 128); v >>>= 7; } o.push(v); };
    let tris = 0; const H = { info: r.info, parts: [], faces: [], pal: [] };
    for (const P of r.parts) {
      const A = new Float32Array(new Uint8Array(Buffer.from(P.pos, 'base64')).buffer), N = new Float32Array(new Uint8Array(Buffer.from(P.nor, 'base64')).buffer); let lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]; for (let i = 0; i < A.length; i++) { lo[i % 3] = Math.min(lo[i % 3], A[i]); hi[i % 3] = Math.max(hi[i % 3], A[i]); }
      const q = Math.max(.01, ...hi.map((v, i) => (v - lo[i]) / 65000)); const V = new Map(), vs = [], idx = [], ci = []; let t = 0; const cols = []; for (const [n, c] of P.col) { const k = c.map(v => v.toFixed(3)).join(); if (!pal.has(k)) { pal.set(k, H.pal.length); H.pal.push(c.map(v => +v.toFixed(4))); } cols.push([n, pal.get(k)]); }
      const runs = []; for (const [n, c] of cols) { let kept = 0; for (let e = t + n; t < e; t++) { const id3 = [], ks = []; for (let j = 0; j < 3; j++) { const o = t * 9 + j * 3, k = []; for (let x = 0; x < 3; x++) k.push(Math.round((A[o + x] - lo[x]) / q)); const L = Math.hypot(N[o], N[o + 1], N[o + 2]) || 1; for (let x = 0; x < 3; x++) k.push(Math.round(N[o + x] / L * 100)); ks.push(k); } const [x, y, z] = ks.map(k => k.slice(0, 3).join()); if (x === y || y === z || x === z) continue; for (const k of ks) { const s = k.join(); let i = V.get(s); if (i === undefined) { i = vs.length; V.set(s, i); vs.push(k); } id3.push(i); } idx.push(...id3); kept++; } runs.push([kept, c]); }
      const s = [[], [], [], [], [], [], []]; let last = [0, 0, 0, 0, 0, 0]; for (const v of vs) { v.forEach((x, i) => { const d = x - last[i]; vi(s[i], d >= 0 ? d * 2 : -d * 2 - 1); }); last = v; } let mx = -1; for (const i of idx) { vi(s[6], mx + 1 - i); mx = Math.max(mx, i); }
      const b = s.map(x => Buffer.from(x)); H.parts.push({ name: P.name, group: P.group, cover: P.cover, panel: P.panel, act: P.act, slide: P.slide, open: P.open, m: P.m, glass: +(P.glass).toFixed(3), tag: P.tag, lo, q, nv: vs.length, nt: idx.length / 3, runs, len: b.map(x => x.length) }); bufs.push(...b); tris += idx.length / 3;
    }
    for (const f of r.faces) { const b = Buffer.from(f.png, 'base64'); const { png: _, sig, ...o } = f; o.len = b.length; H.faces.push(o); bufs.push(b); }
    const h = Buffer.from(JSON.stringify(H)), n = Buffer.alloc(4); n.writeUInt32LE(h.length); const raw = Buffer.concat([n, h, ...bufs]), z = zlib.deflateSync(raw, { level: 9 }), be = Buffer.alloc(4); be.writeUInt32BE(raw.length); fs.writeFileSync(path.join(out, id + '.tzg'), Buffer.concat([be, z])); console.log(id, 'üçgen', tris, 'parça', H.parts.length, 'yüz', H.faces.length, 'bayt', z.length, H.parts.filter(p => p.nt > 8000).map(p => p.name + ' ' + p.group + ' ' + p.nt).join('; '));
  }
  await b.close(); sv.close();
})();
