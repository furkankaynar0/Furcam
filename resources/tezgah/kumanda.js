(() => {
  var __defProp = Object.defineProperty;
  var __defProps = Object.defineProperties;
  var __getOwnPropDescs = Object.getOwnPropertyDescriptors;
  var __getOwnPropSymbols = Object.getOwnPropertySymbols;
  var __hasOwnProp = Object.prototype.hasOwnProperty;
  var __propIsEnum = Object.prototype.propertyIsEnumerable;
  var __defNormalProp = (obj, key2, value) => key2 in obj ? __defProp(obj, key2, { enumerable: true, configurable: true, writable: true, value }) : obj[key2] = value;
  var __spreadValues = (a, b) => {
    for (var prop in b || (b = {}))
      if (__hasOwnProp.call(b, prop))
        __defNormalProp(a, prop, b[prop]);
    if (__getOwnPropSymbols)
      for (var prop of __getOwnPropSymbols(b)) {
        if (__propIsEnum.call(b, prop))
          __defNormalProp(a, prop, b[prop]);
      }
    return a;
  };
  var __spreadProps = (a, b) => __defProps(a, __getOwnPropDescs(b));

  // cnc.js
  var R2 = (v) => Math.round(v * 1e4) / 1e4;
  var BIG = "\0";
  var IGN = /* @__PURE__ */ new Set([4, 9, 10, 17, 18, 19, 20, 21, 22, 23, 25, 40, 43, 44, 49, 50, 54, 55, 56, 57, 58, 59, 61, 64, 69, 80, 94, 95, 98, 99, 29, 149, 249, 27, 11, 13.1, 5.1, 61.1, 187]);
  function words(raw) {
    let s = raw.toUpperCase().replace(/\([^)]*\)?/g, " ").replace(/;.*/, " ").trim();
    if (!s || s === "%" || s === "L/") return [];
    if (s[0] === "/") s = s.slice(1);
    if (/^[HC]\d+ *=/.test(s)) return [];
    if (/#|WHILE|IF *\[|GOTO|END *\d/.test(s)) return [[BIG, "MAKRO"]];
    const o = [], re = /(TP|TN|QAIC|[A-Z])\s*([+-]?\d*\.?\d+\.?|[+-]?\d+\.)?/g;
    let m;
    while (m = re.exec(s)) o.push([m[1], m[2] === void 0 ? NaN : parseFloat(m[2])]);
    return o;
  }
  function compile(text, kind, opt = {}) {
    const L = text.replace(/\r/g, "").split("\n"), seg = [], lathe = kind === "lathe", wire = kind === "wire", AX = lathe ? ["X", "Z"] : wire ? ["X", "Y", "U", "V"] : ["X", "Y", "Z", "A"];
    const st = __spreadValues({}, opt.start || {});
    AX.forEach((a) => {
      var _a;
      return (_a = st[a]) != null ? _a : st[a] = 0;
    });
    const off2 = {};
    AX.forEach((a) => off2[a] = 0);
    let g = 0, abs = true, F = wire ? opt.feed || 3 : 200, S = 0, T = 0, css = false, smax = opt.smax || 4e3, fpr = lathe, cyc = null, warnU = /* @__PURE__ */ new Set(), depth = 0;
    const warns = [];
    const err = (i, s) => {
      seg.push({ t: "alarm", line: i, msg: s });
      throw 0;
    };
    const rpm = () => css ? Math.min(smax, S * 1e3 / (Math.PI * Math.max(1, Math.abs(st.X)))) : S;
    const mv = (i, to, o = {}) => {
      const from = __spreadValues({}, st), len = Math.hypot(...AX.map((a) => {
        var _a;
        return a === "A" ? 0 : (((_a = to[a]) != null ? _a : st[a]) - st[a]) * (lathe && a === "X" ? 0.5 : 1);
      }));
      AX.forEach((a) => {
        if (to[a] !== void 0) st[a] = R2(to[a]);
      });
      const s = __spreadValues({ t: "move", line: i, from, to: __spreadValues({}, st), rapid: !!o.rapid, len, feed: o.rapid ? 0 : fpr ? F * Math.max(1, rpm()) : F, F, S, rpm: rpm(), T }, o);
      if (!len && !o.arc) {
        if (AX.includes("A") && from.A !== st.A) s.len = Math.abs(from.A - st.A) / 6;
        else return;
      }
      seg.push(s);
    };
    const arc = (i, w, to, cw) => {
      var _a, _b, _c;
      const [p, q] = lathe ? ["Z", "X"] : ["X", "Y"], k = lathe ? 0.5 : 1, a0 = st[p], b0 = st[q] * k, a1 = (_a = to[p]) != null ? _a : st[p], b1 = ((_b = to[q]) != null ? _b : st[q]) * k;
      let ca, cb;
      if (!isNaN((_c = w.R) != null ? _c : NaN)) {
        const d = Math.hypot(a1 - a0, b1 - b0), r2 = Math.abs(w.R);
        if (d < 1e-6 || d > 2 * r2 + 0.02) err(i, "YAY YARIÇAPI HATALI");
        const h = Math.sqrt(Math.max(0, r2 * r2 - d * d / 4)), sg = (cw ? -1 : 1) * (w.R < 0 ? -1 : 1);
        ca = (a0 + a1) / 2 - sg * h * (b1 - b0) / d;
        cb = (b0 + b1) / 2 + sg * h * (a1 - a0) / d;
      } else {
        const ip = lathe ? w.K : w.I, iq = lathe ? w.I : w.J;
        ca = a0 + (ip || 0);
        cb = b0 + (iq || 0);
      }
      const r = Math.hypot(a0 - ca, b0 - cb), r1 = Math.hypot(a1 - ca, b1 - cb);
      if (r < 1e-6 || Math.abs(r - r1) > 0.05) err(i, "YAY BİTİŞ NOKTASI HATALI");
      let s0 = Math.atan2(b0 - cb, a0 - ca), sw = Math.atan2(b1 - cb, a1 - ca) - s0;
      if (cw) {
        while (sw >= -1e-7) sw -= 2 * Math.PI;
      } else while (sw <= 1e-7) sw += 2 * Math.PI;
      if (Math.abs(a1 - a0) + Math.abs(b1 - b0) > 1e-5 && Math.abs(Math.abs(sw) - 2 * Math.PI) < 1e-6) sw = 0;
      mv(i, to, { arc: { p, q, k, ca, cb, r, s0, sw } });
      const s = seg.at(-1), o = [...AX].filter((a) => a !== p && a !== q)[0];
      s.len = Math.hypot(r * sw, !lathe && o === "Z" ? s.to.Z - s.from.Z : 0);
    };
    const lineNo = (letter, n, from = 0) => {
      for (let i = from; i < L.length; i++) {
        const w = words(L[i])[0];
        if (w && w[0] === letter && w[1] === n) return i;
      }
      return -1;
    };
    const prof = (P, Q) => {
      const a = lineNo("N", P), b = lineNo("N", Q, a), pts = [];
      if (a < 0 || b < 0) return null;
      return [a, b, pts];
    };
    const run = (i0, i1, sub) => {
      var _a, _b, _c, _d, _e, _f, _g, _h;
      for (let i = i0; i <= i1 && i < L.length; i++) {
        const W = words(L[i]);
        if (!W.length) continue;
        if (W[0][0] === BIG) {
          if (opt.skipMacro) {
            warn("Makro satırları (WHILE, #) atlandı, bir tur gösteriliyor");
            continue;
          }
          err(i, "MAKRO DESTEKLENMİYOR");
        }
        if (seg.length > 2e5) err(i, "PROGRAM ÇOK UZUN");
        const w = {}, G = [], M = [];
        for (const [k, v] of W) k === "G" ? G.push(v) : k === "M" ? M.push(v) : w[k] = v;
        let motion = null, home = false, g92 = false;
        const n0 = seg.length;
        seg.push({ t: "line", line: i });
        for (const v of G) {
          if (v <= 3) {
            g = v;
            motion = v;
            cyc = null;
          } else if (v === 90) abs = true;
          else if (v === 91) abs = false;
          else if (v === 28 || v === 30) home = true;
          else if (v === 92) {
            if (!lathe) g92 = true;
            else if (w.S) smax = w.S;
          } else if (v === 96) css = true;
          else if (v === 97) css = false;
          else if (v === 98 && lathe) fpr = false;
          else if (v === 99 && lathe) fpr = true;
          else if (v === 50 && lathe) {
            if (w.S) smax = w.S;
            delete w.S;
            delete w.X;
            delete w.Z;
          } else if (v === 80) cyc = null;
          else if (v === 41 || v === 42) warn(wire ? "Tel ofseti (G41 / G42) çizimde uygulanmaz, tel program çizgisinden yürür" : "Yarıçap telafisi (G41 / G42) çizimde uygulanmaz");
          else if ((v === 51 || v === 52) && wire) warn("Konik (G51 / G52) çizimde uygulanmaz");
          else if ([73, 81, 82, 83, 84, 85].includes(v) && kind === "mill") cyc = { g: v, R: st.Z, Z: 0, Q: 0, z0: st.Z };
          else if ((v === 71 || v === 70) && lathe) home = v;
          else if (v === 5.1 || IGN.has(v)) {
            if (v === 4) {
              seg.push({ t: "dwell", line: i, s: w.P ? w.P / 1e3 : w.X || w.U || 0 });
              delete w.X;
              delete w.U;
              delete w.P;
            }
          } else err(i, "G" + v + " BURADA YOK");
        }
        if (w.F > 0) F = w.F;
        if (!isNaN((_a = w.S) != null ? _a : NaN)) {
          S = w.S;
          seg.push({ t: "S", line: i, S });
        }
        if (!isNaN((_b = w.T) != null ? _b : NaN)) {
          if (lathe) {
            T = Math.floor(w.T / 100) || w.T;
            seg.push({ t: "tool", line: i, T });
          } else if (wire) {
            const q = w.T;
            seg.push({ t: "aux", line: i, code: "T" + q, wire: q === 91 ? 1 : q === 90 ? 0 : void 0, water: q === 84 ? 1 : q === 85 ? 0 : void 0 });
          } else {
            T = w.T;
            if (!M.includes(6)) seg.push({ t: "aux", line: i, code: "T" + T });
          }
        }
        for (const v of M) {
          if (v === 6) seg.push({ t: "tool", line: i, T });
          else if (v === 98) {
            const p = lineNo("O", w.P) >= 0 ? lineNo("O", w.P) : lineNo("N", w.P);
            if (p < 0) err(i, "ALT PROGRAM P" + w.P + " YOK");
            if (++depth > 8) err(i, "ALT PROGRAM ÇOK DERİN");
            for (let r = 0; r < Math.min(200, w.L || w.K || 1); r++) run(p, L.length - 1, true);
            depth--;
          } else if (v === 99) {
            if (sub) return true;
          } else if (v === 0 || v === 1) seg.push({ t: v ? "opt" : "stop", line: i });
          else if (v === 2 || v === 30) {
            seg.push({ t: "end", line: i });
            throw 1;
          } else seg.push({ t: "aux", line: i, code: "M" + String(v).padStart(2, "0"), spin: kind === "wire" ? void 0 : v === 3 ? 1 : v === 4 ? -1 : v === 5 ? 0 : void 0, water: v === 8 || wire && v === 80 ? 1 : v === 9 || wire && v === 81 ? 0 : void 0, wire: wire ? v === 20 ? 1 : v === 21 ? 0 : void 0 : void 0 });
        }
        if (M.includes(98)) continue;
        if (lathe && (home === 71 || home === 70)) {
          i = (_c = rough(i, w, home, i1)) != null ? _c : i;
          continue;
        }
        const inc = lathe ? { X: w.U, Z: w.W } : null, tg = {};
        for (const a of AX) {
          if (!isNaN((_d = w[a]) != null ? _d : NaN)) tg[a] = abs ? off2[a] + w[a] : st[a] + w[a];
          if (inc && !isNaN((_e = inc[a]) != null ? _e : NaN)) tg[a] = st[a] + inc[a];
        }
        if (g92) {
          for (const a of AX) if (!isNaN((_f = w[a]) != null ? _f : NaN)) off2[a] = R2(st[a] - w[a]);
          seg.push({ t: "off", line: i, off: __spreadValues({}, off2) });
          continue;
        }
        if (home) {
          const h = opt.home || {}, to = {};
          for (const a of AX) if (tg[a] !== void 0 || !Object.keys(tg).length) to[a] = (_g = h[a]) != null ? _g : st[a];
          mv(i, to, { rapid: true, home: 1 });
          continue;
        }
        if (cyc) {
          if (!isNaN((_h = w.R) != null ? _h : NaN)) cyc.R = off2.Z + w.R;
          if (tg.Z !== void 0) cyc.Z = tg.Z;
          if (w.Q) cyc.Q = w.Q;
          const { X, Y } = tg;
          if (X === void 0 && Y === void 0 && !G.some((v) => v > 72 && v < 86)) continue;
          mv(i, { X, Y }, { rapid: true });
          mv(i, { Z: cyc.R }, { rapid: true });
          const F0 = F;
          if (cyc.g === 84) F = F * Math.max(1, S);
          if ((cyc.g === 83 || cyc.g === 73) && cyc.Q > 0) {
            let z = cyc.R;
            while (z > cyc.Z + 1e-6) {
              const n = Math.max(cyc.Z, z - cyc.Q);
              if (z < cyc.R) mv(i, { Z: z + 0.5 }, { rapid: true });
              mv(i, { Z: n });
              mv(i, { Z: cyc.g === 83 ? cyc.R : n + 0.5 }, { rapid: true });
              z = n;
            }
          } else mv(i, { Z: cyc.Z }, {});
          if (cyc.g === 84 || cyc.g === 85) mv(i, { Z: cyc.R });
          F = F0;
          mv(i, { Z: G.includes(99) ? cyc.R : Math.max(cyc.z0, cyc.R) }, { rapid: true });
          continue;
        }
        if (Object.keys(tg).length || (g === 2 || g === 3) && motion !== null && (w.I || w.J || w.K)) {
          if (g === 0) mv(i, tg, { rapid: true });
          else if (g === 1) mv(i, tg);
          else arc(i, w, tg, g === 2);
        }
        if (seg.length === n0 + 1 && !G.length && !M.length && w.N === void 0 && w.O === void 0 && !Object.keys(w).length) seg.pop();
      }
    };
    function rough(i, w, code, end) {
      var _a;
      if (isNaN((_a = w.P) != null ? _a : NaN)) {
        rough.d = w.U || rough.d || 2;
        rough.r = w.R || 1;
        return;
      }
      const pr = prof(w.P, w.Q);
      if (!pr) err(i, "G" + code + " PROFİLİ YOK");
      const [a, b] = pr, keep = seg.length, s0 = __spreadValues({}, st), F0 = F, g0 = g;
      run(a, b, true);
      const moves = seg.splice(keep).filter((s) => s.t === "move"), end0 = __spreadValues({}, st);
      Object.assign(st, s0);
      F = F0;
      g = g0;
      if (code === 70) {
        for (const m of moves) seg.push(__spreadProps(__spreadValues({}, m), { line: m.line }));
        Object.assign(st, end0);
        mv(i, { Z: s0.Z, X: s0.X }, { rapid: true });
        return;
      }
      const pts = [];
      for (const m of moves) for (let k = 0; k <= 12; k++) {
        const q = at(m, k / 12);
        pts.push([q.X + (w.U || 0), q.Z + (w.W || 0)]);
      }
      const zmin = Math.min(...pts.map((p) => p[1])), xmin = Math.min(...pts.map((p) => p[0]));
      for (let x = s0.X - 2 * rough.d; x > xmin - 2 * rough.d + 1e-6; x -= 2 * rough.d) {
        const X = Math.max(x, xmin);
        let z = zmin;
        for (let k = 1; k < pts.length; k++) if (pts[k][0] >= X && pts[k - 1][0] < X + 1e-9 && pts[k][1] <= pts[k - 1][1] + 1e-6) {
          const [x0, z0] = pts[k - 1], [x1, z1] = pts[k];
          z = x1 - x0 > 1e-6 ? z0 + (z1 - z0) * (X - x0) / (x1 - x0) : z1;
          break;
        }
        mv(i, { X }, { rapid: true });
        if (z < s0.Z) mv(i, { Z: z });
        mv(i, { X: X + 2 * rough.r });
        mv(i, { Z: s0.Z }, { rapid: true });
        if (X === xmin) break;
      }
      mv(i, { X: pts[0][0] }, { rapid: true });
      let l = null;
      for (const [X, Z] of pts) {
        if (l && Math.hypot(l[0] - X, l[1] - Z) < 0.05) continue;
        mv(i, { X, Z });
        l = [X, Z];
      }
      mv(i, { X: s0.X }, { rapid: true });
      mv(i, { Z: s0.Z }, { rapid: true });
      return b;
    }
    function warn(s) {
      if (!warnU.has(s)) {
        warnU.add(s);
        warns.push(s);
      }
    }
    try {
      run(opt.from || 0, L.length - 1);
      seg.push({ t: "end", line: L.length - 1 });
    } catch (e) {
      if (e !== 0 && e !== 1) throw e;
    }
    return { seg, lines: L, warns };
  }
  function at(s, t) {
    const o = {};
    for (const a in s.to) o[a] = s.from[a] + (s.to[a] - s.from[a]) * t;
    if (s.arc) {
      const { p, q, k, ca, cb, r, s0, sw } = s.arc, a = s0 + sw * t;
      o[p] = ca + r * Math.cos(a);
      o[q] = (cb + r * Math.sin(a)) / k;
    }
    return o;
  }
  var Cnc = class {
    constructor(cfg) {
      Object.assign(this, { kind: cfg.kind, cfg, ax: __spreadValues({}, cfg.home), off: {}, on: true, est: false, mode: "AUTO", page: "prog", run: false, hold: false, single: false, opt: false, ovr: 100, spin: 0, S: 0, F: 0, T: cfg.tool || 0, cool: false, light: true, wire: true, alarm: "", msg: "", buf: "", cur: 0, i: 0, d: 0, wait: 0, cyc: 0, count: 0, jogging: "", step: 0, trail: [], ver: 0, prog: null, blockEnd: false });
      this.axes = Object.keys(cfg.home);
      this.axes.forEach((a) => this.off[a] = 0);
    }
    load(text) {
      this.text = text;
      this.mdi = null;
      this.prog = compile(text, this.kind, this.opts());
      this.lines = this.prog.lines;
      this.name = (text.match(/^\s*[OL]?(\d{1,5})\s*$/m) || text.match(/O(\d{1,5})/) || [, "0001"])[1];
      this.rewind();
      this.cur = 0;
      this.msg = this.prog.warns[0] || "";
      this.path = this.prog.seg.filter((s) => s.t === "move" && !s.home);
      this.bounds = this.box();
      this.ver++;
    }
    opts(from) {
      return { start: this.kind === "wire" && !(this.mode === "MDI") ? __spreadValues({}, this.cfg.home) : __spreadValues({}, this.ax), home: this.cfg.home, feed: this.cfg.feed, smax: this.cfg.smax, skipMacro: true, from };
    }
    box() {
      const [p, q] = this.kind === "lathe" ? ["Z", "X"] : ["X", "Y"], b = [1e9, 1e9, -1e9, -1e9];
      for (const s of this.path) if (!s.rapid) for (const t of [0, 0.5, 1]) {
        const o = at(s, t);
        b[0] = Math.min(b[0], o[p]);
        b[1] = Math.min(b[1], o[q]);
        b[2] = Math.max(b[2], o[p]);
        b[3] = Math.max(b[3], o[q]);
      }
      return b[0] > b[2] ? [-10, -10, 10, 10] : b;
    }
    rewind() {
      this.i = 0;
      this.d = 0;
      this.wait = 0;
      this.run = this.hold = false;
      this.cur = 0;
      this.trail = [];
      this.axes.forEach((a) => this.off[a] = 0);
      this.ver++;
    }
    err(s) {
      this.alarm = s;
      this.run = this.hold = false;
      this.jogging = "";
      this.spin = 0;
      this.page = "alarm";
      this.ver++;
    }
    // Tuşlar
    press(a) {
      var _a;
      const [k, v] = a.split(":");
      this.ver++;
      if (k === "power") {
        this.on = v ? v === "on" : !this.on;
        if (!this.on) {
          this.run = false;
          this.spin = 0;
          this.cool = false;
          this.jogging = "";
        } else this.page = "pos";
        return;
      }
      if (k === "estop") {
        this.est = !this.est;
        if (this.est) {
          this.err("ACİL STOP");
          this.cool = false;
        } else this.msg = "RESET’e bas";
        return;
      }
      if (!this.on) return;
      if (k === "reset") {
        if (this.est) return;
        this.alarm = "";
        this.buf = "";
        if (this.mdi !== null && this.mdi !== void 0) this.load(this.text);
        else this.rewind();
        this.msg = "";
        this.spin = 0;
        this.cool = false;
        if (this.page === "alarm") this.page = "pos";
        return;
      }
      if (k === "page") {
        this.page = v;
        if (!this.run && (this.mode === "EDIT" || this.mode === "MDI" && !this.mdi) && v !== "prog") {
          this.mode = "AUTO";
          this.buf = "";
        }
        return;
      }
      if (k === "none") {
        this.msg = v.trim() ? v + ": burada görevi yok" : "";
        return;
      }
      if (k === "fill") {
        this.fill = v === "1";
        return;
      }
      if (this.alarm) {
        this.msg = "Önce RESET";
        return;
      }
      if (k === "start") return this.start();
      if (k === "hold") {
        if (this.run) {
          this.hold = true;
          this.run = false;
        }
        return;
      }
      if (k === "mode") {
        if (this.run) {
          this.msg = "Program çalışıyor";
          return;
        }
        this.mode = v;
        this.buf = "";
        this.msg = "";
        if (v === "EDIT" || v === "MDI") this.page = "prog";
        if (v === "JOG" || v === "REF") this.page = "pos";
        return;
      }
      if (k === "single" || k === "opt" || k === "light") {
        this[k] = !this[k];
        return;
      }
      if (k === "cool") {
        this.cool = v ? v === "1" : !this.cool;
        return;
      }
      if (k === "thread") {
        this.wire = v === "1";
        return;
      }
      if (k === "ovr") {
        this.ovr = v === "100" ? 100 : Math.max(0, Math.min(200, this.ovr + +v));
        return;
      }
      if (k === "spin") {
        if (this.run) return;
        if (!this.S) this.S = 500;
        this.spin = +v;
        return;
      }
      if (k === "home") {
        this.goHome();
        return;
      }
      if (k === "jog") {
        if (this.run || this.hold) {
          this.msg = "Program çalışırken elle hareket olmaz";
          return;
        }
        if (this.mode !== "JOG") this.mode = "JOG";
        this.jogging = v;
        return;
      }
      if (k === "cur") {
        const n = this.lines.length;
        if (this.mode === "EDIT" || !this.run && !this.hold) this.cur = Math.max(0, Math.min(n - 1, this.cur + +v));
        return;
      }
      if (k === "key") {
        if (this.mode !== "EDIT" && this.mode !== "MDI") {
          this.msg = "Yazmak için EDIT ya da MDI seç";
          return;
        }
        if (this.buf.length < 60) this.buf += v === "SP" ? " " : v;
        return;
      }
      if (k === "can") {
        this.buf = this.buf.slice(0, -1);
        return;
      }
      if (k === "insert" || k === "alter" || k === "delete") {
        if (this.mode === "MDI" && k === "insert") {
          if (this.buf) {
            this.mdi = this.buf;
            this.buf = "";
            this.msg = "MDI hazır, START’a bas";
          }
          return;
        }
        if (this.mode !== "EDIT") {
          this.msg = "Önce EDIT";
          return;
        }
        const L = this.text.split("\n"), c = this.cur;
        if (k !== "delete" && !this.buf) return;
        if (k === "insert") L.splice(c + 1, 0, this.buf);
        else if (k === "alter") L[c] = this.buf;
        else L.splice(c, 1);
        this.load(L.join("\n"));
        this.cur = Math.max(0, Math.min(L.length - 1, k === "insert" ? c + 1 : c));
        this.buf = "";
        (_a = this.edited) == null ? void 0 : _a.call(this, this.text);
        return;
      }
    }
    goHome() {
      if (this.run) return;
      this.mode = "REF";
      this.temp({ seg: [{ t: "move", line: this.cur, from: __spreadValues({}, this.ax), to: __spreadValues({}, this.cfg.home), rapid: true, len: Math.hypot(...this.axes.map((a) => this.cfg.home[a] - this.ax[a])) || 0.01, home: 1 }, { t: "end", line: this.cur, quiet: 1 }] });
    }
    temp(p) {
      this.save = { prog: this.prog, i: this.i, d: this.d };
      this.prog = __spreadProps(__spreadValues({}, p), { lines: this.lines });
      this.i = 0;
      this.d = 0;
      this.run = true;
      this.hold = false;
    }
    start() {
      var _a;
      if (this.est) return;
      if (this.hold) {
        this.hold = false;
        this.run = true;
        return;
      }
      if (this.run) return;
      if (this.mode === "MDI") {
        if (!this.mdi) {
          this.msg = "Komutu yaz, INPUT’a bas";
          return;
        }
        const p = compile(this.mdi, this.kind, this.opts()), cur = this.cur;
        p.seg.forEach((s) => {
          s.line = cur;
          if (s.t === "end") s.quiet = 1;
        });
        this.temp(p);
        return;
      }
      this.mode = "AUTO";
      if (this.i === 0 && this.d === 0) {
        this.prog = compile(this.text, this.kind, this.opts());
        if (this.kind === "wire") {
          const h = this.cfg.home, n = Math.hypot(...this.axes.map((a) => h[a] - this.ax[a]));
          if (n > 1e-6) this.prog.seg.unshift({ t: "move", line: 0, from: __spreadValues({}, this.ax), to: __spreadValues({}, h), rapid: true, len: n, home: 1 });
        }
        this.trail = [];
        this.cyc = 0;
        (_a = this.reset) == null ? void 0 : _a.call(this);
      }
      this.run = true;
      if (this.page === "alarm") this.page = "prog";
    }
    lim(o) {
      const l = this.cfg.limit;
      for (const a in l) if (o[a] < l[a][0] - 1e-6 || o[a] > l[a][1] + 1e-6) return a + (o[a] < l[a][0] ? "-" : "+");
      return "";
    }
    tick(dt, scale) {
      var _a, _b;
      this.t = (this.t || 0) + dt;
      if (!this.on) return false;
      let act = this.spin !== 0;
      if (this.jogging && !this.alarm) {
        const [a, s] = this.jogging, v = (this.cfg.jog || 1500) / 60 * (a === "A" ? 0.5 : a === "U" || a === "V" ? 0.1 : 1) * Math.max(0.05, this.ovr / 100), o = __spreadValues({}, this.ax);
        o[a] += (s === "+" ? 1 : -1) * v * dt;
        const e = this.lim(o);
        if (e) {
          this.jogging = "";
          this.msg = e + " strok sonu";
        } else {
          (_a = this.cut) == null ? void 0 : _a.call(this, this.ax, o, this);
          this.ax = o;
        }
        this.ver++;
        return true;
      }
      if (!this.run) {
        this.cutting = false;
        return act;
      }
      this.cyc += this.wait ? dt : dt * scale;
      let left = dt * scale, guard = 0;
      while (left > 0 && this.run && guard++ < 4e3) {
        const s = this.prog.seg[this.i];
        if (!s) {
          this.run = false;
          break;
        }
        if (s.t !== "end" || !s.quiet) this.cur = s.line;
        if (s.t === "move") {
          if (!s.rapid && this.kind !== "wire" && !this.spin && !s.home) {
            this.err("İŞ MİLİ DURUYOR");
            break;
          }
          const e = this.lim(s.to);
          if (e) {
            this.err(e + " EKSENİ STROK DIŞI");
            break;
          }
          const v = (s.rapid ? this.cfg.rapid * Math.min(1, Math.max(0.05, this.ovr / 100)) : s.feed * this.ovr / 100) / 60;
          this.F = s.rapid ? this.cfg.rapid : Math.round(s.feed);
          if (s.rpm) this.S = Math.round(s.rpm);
          if (v <= 0) break;
          const go = Math.min(s.len - this.d, v * left, this.cfg.substep || 1.5), o = at(s, s.len ? Math.min(1, (this.d + go) / s.len) : 1);
          (_b = this.cut) == null ? void 0 : _b.call(this, this.ax, o, this, s);
          this.ax = o;
          this.d += go;
          left -= go / v;
          act = true;
          this.cutting = !s.rapid;
          if (this.d >= s.len - 1e-7) {
            this.ax = __spreadValues({}, s.to);
            this.trail.length > 6e3 || this.trail.push(s);
            this.next();
          }
        } else if (s.t === "tool") {
          if (!this.wait) {
            this.wait = 2.2;
            this.nextT = s.T;
          }
          const k = Math.min(this.wait, dt);
          this.wait -= k;
          left = 0;
          act = true;
          this.toolT = 1 - this.wait / 2.2;
          if (this.toolT > 0.5) this.T = s.T;
          if (this.wait <= 1e-6) {
            this.wait = 0;
            this.toolT = 0;
            this.T = s.T;
            this.next();
          }
        } else if (s.t === "dwell") {
          this.d += left;
          left = 0;
          if (this.d >= s.s) this.next();
          act = true;
        } else if (s.t === "alarm") {
          this.err(s.msg + "  (satır " + (s.line + 1) + ")");
        } else if (s.t === "stop" || s.t === "opt" && this.opt) {
          this.next();
          this.run = false;
          this.hold = true;
          this.msg = s.t === "stop" ? "M00: program durdu, START ile devam" : "M01: isteğe bağlı durma";
        } else if (s.t === "end") {
          this.run = false;
          this.spin = 0;
          if (this.save) {
            Object.assign(this, this.save);
            this.save = null;
            if (this.mdi) this.mdi = null;
          } else {
            this.cool = false;
            this.fill = false;
            this.count++;
            this.i = 0;
            this.d = 0;
            this.msg = "Program bitti";
          }
        } else {
          if (s.t === "S") this.S = s.S;
          if (s.t === "off") this.off = __spreadValues({}, s.off);
          if (s.spin !== void 0) {
            this.spin = s.spin;
          }
          if (s.water !== void 0) this.cool = !!s.water;
          if (s.wire !== void 0) this.wire = !!s.wire;
          if (s.code === "M78") this.fill = true;
          if (s.t === "line") this.msg = "";
          this.next();
        }
      }
      this.ver++;
      return act || this.run;
    }
    next() {
      const a = this.prog.seg[this.i];
      this.i++;
      this.d = 0;
      const b = this.prog.seg[this.i];
      if (this.single && !this.save && b && b.t === "line" && a.line !== b.line) {
        this.run = false;
        this.hold = true;
        this.msg = "Tek satır: START ile sonraki satır";
      }
    }
    prg(a) {
      return this.ax[a] - (this.off[a] || 0);
    }
    led(a) {
      const [k, v] = a.split(":");
      return k === "mode" ? this.mode === v : k === "page" ? this.page === v : k === "start" ? this.run : k === "hold" ? this.hold : k === "single" || k === "opt" || k === "light" ? this[k] : k === "cool" ? v ? this.cool === (v === "1") && v === "1" : this.cool : k === "spin" ? this.spin === +v && this.spin !== 0 : k === "power" ? v === "on" && this.on : k === "estop" ? this.est : k === "fill" ? v === "1" ? !!this.fill : !this.fill : k === "thread" ? v === "1" && this.wire : k === "jog" ? this.jogging === v : false;
    }
  };

  // panels.js
  var MONO = '"Consolas","DejaVu Sans Mono",monospace';
  var SANS = 'Arial,"Liberation Sans",sans-serif';
  var num = (v, d = 3) => (Math.abs(v) < 5e-5 ? 0 : v).toFixed(d);
  var hms = (s) => {
    s = Math.floor(s);
    return `${Math.floor(s / 3600)}:${String(Math.floor(s / 60) % 60).padStart(2, "0")}:${String(s % 60).padStart(2, "0")}`;
  };
  var tx = (c, s, x, y, h, col, o = {}) => {
    c.font = `${o.w || 400} ${h}px ${o.f || MONO}`;
    c.fillStyle = col;
    c.textAlign = o.a || "left";
    c.textBaseline = "alphabetic";
    o.m ? c.fillText(s, x, y, o.m) : c.fillText(s, x, y);
    c.textAlign = "left";
  };
  var rc = (c, x, y, w, h, col) => {
    c.fillStyle = col;
    c.fillRect(x, y, w, h);
  };
  var lum = (h) => {
    const q = h.length === 4 ? [...h.slice(1)].map((v) => parseInt(v + v, 16)) : [1, 3, 5].map((i) => parseInt(h.slice(i, i + 2), 16));
    return q[0] * 0.3 + q[1] * 0.59 + q[2] * 0.11;
  };
  var none = (t) => "none:" + String(t).replace(/\n/g, " ");
  function key(c, reg, st, x, y, w, h, t, a, col = "#e6e4da", o = {}) {
    var _a;
    a || (a = none(t));
    const dn = st.flash === a, on = st.led(a), r = Math.min(w, h) * ((_a = o.r) != null ? _a : 0.13);
    c.fillStyle = "rgba(0,0,0,.45)";
    c.beginPath();
    c.roundRect(x, y + h * 0.05, w, h, r);
    c.fill();
    c.fillStyle = dn ? "#ffb45e" : col;
    c.beginPath();
    c.roundRect(x, y + (dn ? h * 0.04 : 0), w, h, r);
    c.fill();
    c.fillStyle = "rgba(255,255,255,.13)";
    c.beginPath();
    c.roundRect(x + w * 0.06, y + h * 0.06, w * 0.88, h * 0.38, r);
    c.fill();
    if (o.led || on) {
      c.fillStyle = on ? "#39ff4a" : "#34383a";
      c.beginPath();
      c.arc(x + Math.min(w, h) * 0.17, y + Math.min(w, h) * 0.17, Math.min(w, h) * 0.085, 0, 7);
      c.fill();
    }
    const T = String(t).split("\n"), fg = dn ? "#111" : o.fg || (lum(col) < 120 ? "#f2f2ee" : "#23262a"), fs = Math.min(h * (T.length > 1 ? 0.31 : o.s || 0.46), w * 0.9 / Math.max(1.5, Math.max(...T.map((q) => q.length)) * 0.62));
    T.forEach((q, k) => tx(c, q, x + w / 2, y + h * 0.5 + fs * 0.36 + (k - (T.length - 1) / 2) * fs * 1.12, fs, fg, { w: 600, f: SANS, a: "center" }));
    reg(x, y, w, h, a);
  }
  function grid(c, reg, st, x, y, w, h, cols, list, o = {}) {
    var _a;
    const rows = o.rows || Math.ceil(list.reduce((s, i2) => s + ((i2 == null ? void 0 : i2[3]) || 1), 0) / cols), kw = w / cols, kh = h / rows, g = (_a = o.gap) != null ? _a : 0.1;
    let i = 0;
    for (const q of list) {
      if (q) key(c, reg, st, x + (i % cols + g / 2) * kw, y + (Math.floor(i / cols) + g / 2) * kh, kw * ((q[3] || 1) - g), kh * (1 - g), q[0], q[1], q[2] || o.bg, o);
      i += (q == null ? void 0 : q[3]) || 1;
    }
  }
  function dial(c, reg, st, x, y, r, items, cur, title, fg = "#e9ebec") {
    const g = c.createRadialGradient(x - r * 0.2, y - r * 0.2, r * 0.05, x, y, r * 0.62);
    g.addColorStop(0, "#5a5e63");
    g.addColorStop(1, "#101113");
    c.fillStyle = "#8a8d90";
    c.beginPath();
    c.arc(x, y, r * 0.66, 0, 7);
    c.fill();
    c.fillStyle = g;
    c.beginPath();
    c.arc(x, y, r * 0.6, 0, 7);
    c.fill();
    if (title) tx(c, title, x, y - r * 1.32, r * 0.22, fg, { w: 700, f: SANS, a: "center" });
    let ang = -90;
    for (const [t, a, d, on] of items) {
      const q2 = d * Math.PI / 180, px = x + Math.cos(q2) * r, py = y + Math.sin(q2) * r;
      if (on) ang = d;
      tx(c, t, px, py + r * 0.08, r * 0.22, on ? "#ffb45e" : fg, { w: 700, f: SANS, a: "center" });
      if (a) reg(px - r * 0.3, py - r * 0.2, r * 0.6, r * 0.4, a);
    }
    const q = (cur != null ? cur : ang) * Math.PI / 180;
    c.strokeStyle = "#fff";
    c.lineWidth = r * 0.07;
    c.beginPath();
    c.moveTo(x + Math.cos(q) * r * 0.15, y + Math.sin(q) * r * 0.15);
    c.lineTo(x + Math.cos(q) * r * 0.56, y + Math.sin(q) * r * 0.56);
    c.stroke();
  }
  var ovr = (c, reg, st, x, y, r, t) => {
    dial(c, reg, st, x, y, r, [0, 50, 100, 150, 200].map((v, i) => [String(v), "", 135 + i * 67.5]), 135 + st.ovr * 1.35, t);
    reg(x - r, y - r, r, 2 * r, "ovr:-10");
    reg(x, y - r, r, 2 * r, "ovr:10");
  };
  var modeDial = (c, reg, st, x, y, r) => dial(c, reg, st, x, y, r, [["EDIT", "mode:EDIT", 160], ["MEM", "mode:AUTO", 205], ["MDI", "mode:MDI", 250], ["MPG", none("MPG"), 292], ["JOG", "mode:JOG", 335], ["HOME", "home", 20]].map((q) => [...q, st.led(q[1]) || q[0] === "HOME" && st.mode === "REF"]), void 0, "MODE");
  function program(c, st, x, y, w, h, n, col, semi) {
    const lh = h / n, cur = st.cur, a = Math.max(0, Math.min(st.lines.length - n, cur - Math.floor(n / 3)));
    c.save();
    c.beginPath();
    c.rect(x, y, w, h);
    c.clip();
    for (let i = 0; i < n && a + i < st.lines.length; i++) {
      const on = a + i === cur;
      if (on) rc(c, x, y + i * lh, w, lh, col.hl);
      let s = st.lines[a + i];
      if (semi && s && !/;\s*$/.test(s)) s += ";";
      tx(c, s, x + lh * 0.3, y + (i + 0.77) * lh, lh * 0.78, on ? col.hlt : col.txt);
    }
    c.restore();
  }
  function graph(c, st, x, y, w, h, col) {
    const lathe = st.kind === "lathe", [a0, b0, a1, b1] = st.bounds, k = lathe ? 0.5 : 1, bx = Math.max(1, a1 - a0), by = Math.max(1, (b1 - b0) * k), s = Math.min(w * 0.84 / bx, h * 0.8 / by), P = lathe ? "Z" : "X", Q = lathe ? "X" : "Y", mx = x + w / 2, my = y + h / 2, X = (v) => mx + (v - (a0 + a1) / 2) * s, Y = (v) => my - (v - (b0 + b1) / 2) * k * s;
    c.save();
    c.beginPath();
    c.rect(x, y, w, h);
    c.clip();
    const line = (S2, part) => {
      const N = S2.arc ? Math.max(6, Math.ceil(Math.abs(S2.arc.sw) * 6)) : 1;
      let o = S2.from;
      c.moveTo(X(o[P]), Y(o[Q]));
      for (let i = 1; i <= N; i++) {
        o = at(S2, i / N * part);
        c.lineTo(X(o[P]), Y(o[Q]));
      }
    }, many = (L2, cl, lw) => {
      c.strokeStyle = cl;
      c.lineWidth = lw;
      c.beginPath();
      L2.forEach((S2) => line(S2, 1));
      c.stroke();
    };
    const e = Math.ceil(st.path.length / 2500), L = st.path.filter((_, i) => i % e === 0);
    many(L.filter((S2) => S2.rapid), col.rap, 0.4);
    many(L.filter((S2) => !S2.rapid), col.path, 0.6);
    const D = st.trail.filter((S2) => !S2.home && !S2.rapid);
    many(D.slice(-3e3), col.done, 1.1);
    const S = st.prog.seg[st.i];
    if (st.run && (S == null ? void 0 : S.t) === "move" && !S.rapid && S.len) {
      c.strokeStyle = col.done;
      c.lineWidth = 1.1;
      c.beginPath();
      line(S, st.d / S.len);
      c.stroke();
    }
    c.strokeStyle = col.tool;
    c.lineWidth = 0.8;
    const px = X(st.ax[P]), py = Y(st.ax[Q]);
    c.beginPath();
    c.moveTo(px - 5, py);
    c.lineTo(px + 5, py);
    c.moveTo(px, py - 5);
    c.lineTo(px, py + 5);
    c.stroke();
    c.restore();
  }
  var edit = (st) => st.mode === "EDIT" || st.mode === "MDI";
  var help = (st) => st.est ? "Acil stop düğmesine yeniden bas, sonra RESET" : "RESET tuşuna bas";
  var togo = (st, a) => st.run && st.target ? st.target[a] - st.ax[a] : 0;
  var off = (c, W, H) => rc(c, 0, 0, W, H, "#08090b");
  function scrM80(c, W, H, st, reg) {
    if (!st.on) return off(c, W, H);
    const D = "#1a2230", t = H * 0.06, col = { txt: D, hl: "#1c3ea8", hlt: "#fff", path: "#8d97a8", rap: "#d3d8e0", done: "#c81e1e", tool: "#0a7a2c" };
    rc(c, 0, 0, W, H, "#f2f0ec");
    rc(c, 0, 0, W, t, "#6e7787");
    rc(c, W * 0.01, t * 0.14, W * 0.13, t * 0.8, "#e8e6e1");
    tx(c, "M80", W * 0.05, t * 0.76, t * 0.66, D);
    rc(c, W * 0.31, t * 0.14, W * 0.16, t * 0.8, "#fff");
    tx(c, { AUTO: "HAFIZA", MDI: "MDI", JOG: "JOG", EDIT: "EDIT", REF: "REFERANS" }[st.mode], W * 0.39, t * 0.76, t * 0.66, D, { a: "center" });
    [["Monitr", "page:pos"], ["Setup", "page:offset"], ["Edit", "mode:EDIT"], ["Teşhis", "page:alarm"], ["Bakım", none("Bakım")]].forEach(([l, a], i) => {
      const on = i === 0 ? !edit(st) && ["pos", "prog", "graph"].includes(st.page) : i === 2 ? edit(st) : st.page === a.slice(5), x = W * (0.485 + i * 0.103);
      c.fillStyle = on ? "#1c3ea8" : "#a9b0bb";
      c.beginPath();
      c.roundRect(x, t * 0.1, W * 0.1, t * 0.95, t * 0.2);
      c.fill();
      tx(c, l, x + W * 0.05, t * 0.77, t * 0.64, on ? "#fff" : "#3c4452", { a: "center" });
      reg(x, 0, W * 0.1, t, a);
    });
    const y0 = t, y1 = H * 0.845, h = y1 - y0, L = W * 0.615, ln = (a, b, d, e) => {
      c.strokeStyle = "#2b3a78";
      c.lineWidth = 0.7;
      c.beginPath();
      c.moveTo(a, b);
      c.lineTo(d, e);
      c.stroke();
    };
    const quad = (x, y, w, t1, f) => {
      tx(c, t1, x + 2, y + h * 0.045, h * 0.042, D);
      st.axes.forEach((a, i) => {
        const yy = y + h * (0.105 + i * 0.058);
        rc(c, x + 1.5, yy - h * 0.045, w * 0.12, h * 0.052, "#dcdad4");
        tx(c, a, x + 4, yy, h * 0.052, D);
        tx(c, num(f(a)), x + w * 0.94, yy, h * 0.056, D, { a: "right", w: 600 });
      });
    };
    if (edit(st)) {
      tx(c, st.mode === "MDI" ? "MDI" : `DÜZENLE  O${st.name}`, 4, y0 + h * 0.05, h * 0.045, D);
      program(c, st, 3, y0 + h * 0.07, W - 6, h * 0.8, 15, col, 1);
      rc(c, 3, y1 - h * 0.1, W - 6, h * 0.08, "#fff");
      c.strokeStyle = "#2b3a78";
      c.strokeRect(3, y1 - h * 0.1, W - 6, h * 0.08);
      tx(c, st.buf + "_", 6, y1 - h * 0.04, h * 0.055, D);
    } else if (st.page === "alarm") {
      tx(c, "Teşhis   Alarm", 5, y0 + h * 0.07, h * 0.06, D, { w: 700 });
      tx(c, st.alarm || "Alarm yok", 5, y0 + h * 0.2, h * 0.06, st.alarm ? "#c81e1e" : D, { w: 700, m: W - 10 });
      if (st.alarm) tx(c, help(st), 5, y0 + h * 0.3, h * 0.048, D);
    } else if (st.page === "offset") {
      tx(c, "Takım listesi", 5, y0 + h * 0.07, h * 0.055, D, { w: 700 });
      (st.cfg.tools || []).slice(0, 10).forEach((q, i) => {
        const y = y0 + h * (0.1 + i * 0.08);
        if (q[0] === st.T) rc(c, 3, y, W - 6, h * 0.075, "#1c3ea8");
        tx(c, q[1], 8, y + h * 0.055, h * 0.052, q[0] === st.T ? "#fff" : D);
      });
    } else {
      if (st.page === "graph") {
        rc(c, 2, y0 + 2, L - 4, h * 0.66, "#fff");
        graph(c, st, 2, y0 + 2, L - 4, h * 0.66, col);
        tx(c, st.axes.slice(0, 3).map((a) => a + num(st.prg(a))).join("  "), 5, y0 + h * 0.06, h * 0.045, D);
      } else {
        quad(1, y0, L / 2, "Tip  G54", st.prg.bind(st));
        quad(L / 2 + 1, y0, L / 2, "Prog pozis", (a) => st.prg(a) + togo(st, a));
        quad(1, y0 + h * 0.34, L / 2, "Makina pozis", (a) => {
          var _a;
          return st.ax[a] - (((_a = st.cfg.mz) == null ? void 0 : _a[a]) || 0);
        });
        quad(L / 2 + 1, y0 + h * 0.34, L / 2, "Göreli posn", (a) => st.ax[a]);
        ln(0, y0 + h * 0.335, L, y0 + h * 0.335);
        ln(L / 2, y0, L / 2, y0 + h * 0.68);
      }
      ln(0, y0 + h * 0.68, L, y0 + h * 0.68);
      ln(0, y0 + h * 0.78, L * 0.72, y0 + h * 0.78);
      ln(0, y0 + h * 0.89, L, y0 + h * 0.89);
      ln(L * 0.72, y0 + h * 0.68, L * 0.72, y1);
      ln(L, y0, L, y1);
      [["T", String(st.T), ""], ["S", st.spin ? String(st.S) : "0", "min⁻¹"], ["F", st.run ? num(st.F, 1) : "0.000", "mm/min"]].forEach(([a, b, u], i) => {
        const y = y0 + h * (0.752 + i * 0.108);
        tx(c, a, 3, y, h * 0.065, D);
        tx(c, b, L * 0.42, y, h * 0.056, D, { a: "right", w: 600 });
        tx(c, u, L * 0.44, y, h * 0.04, D);
      });
      rc(c, L * 0.74, y0 + h * 0.8, L * 0.16, h * 0.045, "#c3cad4");
      rc(c, L * 0.74, y0 + h * 0.8, L * 0.16 * Math.min(1, st.spin ? 0.25 + (st.cutting ? 0.35 : 0) : 0), h * 0.045, "#2f9e44");
      tx(c, `%${st.ovr}`, L * 0.92, y0 + h * 0.84, h * 0.042, D);
      tx(c, "CYC " + hms(st.cyc), L * 0.735, y0 + h * 0.955, h * 0.038, D);
      tx(c, st.cool ? "M08" : "M09", L * 0.74, y0 + h * 0.75, h * 0.046, D);
      const R = W - L;
      rc(c, L + 1, y0 + 1, R - 2, h * 0.1, "#e4e2dc");
      tx(c, `HAF  O${st.name}   N   B`, L + 4, y0 + h * 0.065, h * 0.048, D, { m: R - 8 });
      program(c, st, L + 2, y0 + h * 0.13, R - 5, h * 0.6, 12, col, 1);
      ln(L, y0 + h * 0.75, W, y0 + h * 0.75);
      tx(c, `G90 G54 G40`, L + 4, y0 + h * 0.81, h * 0.044, D);
      tx(c, `G49 H${st.T}`, L + 4, y0 + h * 0.87, h * 0.044, D);
      tx(c, `İş  ${st.count}`, L + 4, y0 + h * 0.95, h * 0.05, D);
    }
    const bh = H * 0.055;
    rc(c, 0, y1, W, bh, "#59606e");
    rc(c, W * 0.03, y1 + bh * 0.15, W * 0.06, bh * 0.7, st.alarm ? "#e03a2a" : st.run ? "#35c04a" : "#9be31c");
    tx(c, st.alarm ? "ALM" : st.run ? "AUT" : st.hold ? "HLD" : "RDY", W * 0.06, y1 + bh * 0.7, bh * 0.6, "#102", { a: "center" });
    tx(c, st.alarm || st.msg, W * 0.11, y1 + bh * 0.7, bh * 0.62, st.alarm ? "#ffb0a6" : "#fff", { m: W * 0.85 });
    const sy = y1 + bh, sh = H - sy;
    rc(c, 0, sy, W, sh, "#3d434e");
    [["Ara", "cur:-1", "%◄"], ["Tkr Ara", "cur:1", "►:"], ["Değştr", "mode:EDIT", "✎"], ["İzle", "page:graph", "⌁"], ["Kontrol", "page:prog", "☑"], ["Ofset", "page:offset", "⌶"], ["Koord", "page:pos", "⌖"], ["", "", ""], ["EkrDğş.", "light", "▣"]].forEach(([l, a, ic], i) => {
      if (!l) return;
      const x = W * (0.012 + i * 0.109), w = W * 0.104;
      rc(c, x, sy + sh * 0.06, w, sh * 0.88, st.flash === a ? "#ffb45e" : "#e9e7e2");
      tx(c, ic, x + w / 2, sy + sh * 0.45, sh * 0.38, "#1c3ea8", { a: "center", f: SANS });
      tx(c, l, x + w / 2, sy + sh * 0.85, sh * 0.32, D, { a: "center", m: w });
      reg(x, sy, w, sh, a);
    });
  }
  var FS = (st) => edit(st) || st.page === "prog" ? [["PROGRAM", "page:prog"], ["DIR", none("DIR")], ["NEXT", "cur:1"], ["CHECK", "page:pos"], ["(OPRT)", none("OPRT")]] : st.page === "graph" ? [["GRAPH", "page:graph"], ["START", "start"], ["END", "hold"], ["CLEAR", "reset"], ["SCALE", none("SCALE")]] : st.page === "offset" ? [["WEAR", "page:offset"], ["GEOM", "page:offset"], ["WORK", none("WORK")], ["", ""], ["(OPRT)", none("OPRT")]] : [["ABSOLUTE", "page:pos"], ["RELATIVE", "page:pos"], ["ALL", "page:pos"], ["HNDL", none("HNDL")], ["(OPRT)", none("OPRT")]];
  function scrFanuc(c, W, H, st, reg) {
    var _a;
    if (!st.on) return off(c, W, H);
    const G = "#8ff0d0", w = "#f4f6f6", col = { txt: w, hl: "#19e6f0", hlt: "#062", path: "#9a9a9a", rap: "#3c3c3c", done: "#ff3a3a", tool: "#ffe14a" }, P = edit(st) ? "prog" : st.page;
    rc(c, 0, 0, W, H, "#33373a");
    const ti = { pos: "ACTUAL POSITION", prog: "PROGRAM", graph: "PATH GRAPHIC", offset: "OFFSET / GEOMETRY", alarm: "ALARM MESSAGE" }[P];
    tx(c, ti, 3, H * 0.045, H * 0.036, w);
    tx(c, `O${st.name.padStart(4, "0")} N${String(((_a = (st.lines[st.cur] || "").match(/N(\d+)/)) == null ? void 0 : _a[1]) || 0).padStart(5, "0")}`, W - 4, H * 0.062, H * 0.066, G, { a: "right" });
    const y0 = H * 0.08, y1 = H * 0.8, h = y1 - y0, box = (x, y, ww, hh, bg = "#2a2d30") => {
      rc(c, x, y, ww, hh, bg);
      c.strokeStyle = "#6d7377";
      c.lineWidth = 0.5;
      c.strokeRect(x, y, ww, hh);
    };
    if (P === "pos") {
      const L = W * 0.49;
      box(2, y0, L - 4, h * 0.5);
      tx(c, "ABSOLUTE", L * 0.5, y0 + h * 0.055, h * 0.042, w, { a: "center" });
      st.axes.forEach((a, i) => {
        const y = y0 + h * (0.15 + i * 0.12);
        tx(c, a, 6, y, h * 0.115, G);
        tx(c, num(st.prg(a)), L - 8, y, h * 0.115, w, { a: "right" });
      });
      box(2, y0 + h * 0.52, L - 4, h * 0.48);
      tx(c, "MODAL", L * 0.5, y0 + h * 0.57, h * 0.042, G, { a: "center" });
      ["G00 G80  F " + num(st.F, 1), "G97 G67  M " + (st.spin ? "03" : "05"), "G69 G54  T " + String(st.T * 101).padStart(4, "0"), "G99 G64  S " + st.S, "G21 G18", "G40 G22"].forEach((s, i) => tx(c, s, 6, y0 + h * (0.64 + i * 0.058), h * 0.046, w));
      tx(c, `S ${st.spin ? st.S : 0}/MIN`, L - 8, y0 + h * 0.975, h * 0.046, w, { a: "right" });
      box(L, y0, W - L - 2, h * 0.26);
      tx(c, "F", L + 4, y0 + h * 0.09, h * 0.09, G);
      tx(c, st.run ? num(st.F, 0) : "0", W - W * 0.12, y0 + h * 0.09, h * 0.1, w, { a: "right" });
      tx(c, "MM/MIN", W - 4, y0 + h * 0.09, h * 0.035, w, { a: "right" });
      [["PARTS COUNT", String(st.count)], ["RUN TIME", hms(st.t || 0)], ["CYCLE TIME", hms(st.cyc)]].forEach(([a, b], i) => {
        const y = y0 + h * (0.145 + i * 0.048);
        tx(c, a, L + 4, y, h * 0.04, G);
        tx(c, b, W - 6, y, h * 0.04, w, { a: "right" });
      });
      box(L, y0 + h * 0.28, W - L - 2, h * 0.72);
      tx(c, "PROGRAM", L + (W - L) / 2, y0 + h * 0.325, h * 0.042, w, { a: "center" });
      program(c, st, L + 3, y0 + h * 0.35, W - L - 8, h * 0.63, 13, col, 1);
    } else if (P === "prog") {
      box(2, y0, W - 4, h);
      program(c, st, 5, y0 + 3, W - 10, h - 6, 16, col, 1);
    } else if (P === "graph") {
      rc(c, 2, y0, W - 4, h, "#000");
      graph(c, st, 2, y0, W - 4, h, col);
      ["X", "Z"].forEach((a, i) => tx(c, `${a} ${num(st.prg(a)).padStart(9)}`, W - 6, y0 + h * (0.07 + i * 0.055), h * 0.05, w, { a: "right" }));
      tx(c, `F ${Math.round(st.F)}  S ${st.S}  T ${String(st.T * 101).padStart(4, "0")}`, W - 6, y0 + h * 0.18, h * 0.044, w, { a: "right" });
    } else if (P === "offset") {
      box(2, y0, W - 4, h);
      (st.cfg.tools || []).slice(0, 12).forEach((q, i) => {
        const y = y0 + h * (0.02 + i * 0.078);
        if (q[0] === st.T) rc(c, 4, y, W - 8, h * 0.072, "#ffe14a");
        tx(c, q[1], 8, y + h * 0.054, h * 0.052, q[0] === st.T ? "#111" : w);
      });
    } else {
      box(2, y0, W - 4, h);
      tx(c, st.alarm || "ALARM YOK", 8, y0 + h * 0.12, h * 0.07, st.alarm ? "#ff5a4a" : w, { m: W - 16 });
      if (st.alarm) tx(c, help(st), 8, y0 + h * 0.22, h * 0.055, w);
    }
    rc(c, W * 0.3, H * 0.81, W * 0.7 - 3, H * 0.042, "#fff");
    tx(c, "A>" + st.buf + "_", W * 0.31, H * 0.844, H * 0.036, "#1626c0");
    if (st.msg) tx(c, st.msg, 4, H * 0.844, H * 0.036, "#ffd34d", { m: W * 0.29 });
    rc(c, 2, H * 0.858, W - 4, H * 0.04, "#1d2022");
    tx(c, `${{ AUTO: "MEM ", MDI: "MDI ", JOG: "JOG ", EDIT: "EDIT", REF: "REF " }[st.mode]}  ${st.run ? "STRT MTN" : st.hold ? "HOLD ***" : "**** ***"} ${st.alarm ? "ALM" : "***"}   ${hms(st.cyc)}`, 6, H * 0.889, H * 0.034, st.alarm ? "#ff6a5a" : w);
    FS(st).forEach(([l, a], i) => {
      const x = W * (0.03 + i * 0.19), ww = W * 0.18;
      rc(c, x, H * 0.905, ww, H * 0.088, st.flash === a ? "#ffb45e" : "#6e7579");
      rc(c, x, H * 0.905, ww, 1, "#aab");
      tx(c, l, x + ww / 2, H * 0.962, H * 0.036, st.led(a) ? "#8fffb0" : w, { a: "center", m: ww });
      if (l) reg(x, H * 0.905, ww, H * 0.088, a);
    });
  }
  var softFanuc = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#2c2f33");
    const q = FS(st);
    for (let i = 0; i < 7; i++) {
      const s = q[i - 1];
      key(c, reg, st, W * (i / 7 + 0.02), H * 0.15, W * 0.1, H * 0.7, i === 0 ? "◄" : i === 6 ? "►" : " ", (s == null ? void 0 : s[1]) || none("soft"), "#141517");
    }
  };
  function mdiFanuc(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#3b3f43");
    const b = "#15171a", L = [["O", "P"], ["N", "Q"], ["G", "R"], ["7", ""], ["8", ""], ["9", ""], ["X", "C"], ["Z", "Y"], ["F", "L"], ["4", ""], ["5", ""], ["6", ""], ["M", "I"], ["S", "K"], ["T", "J"], ["1", ""], ["2", ""], ["3", ""], ["U", "H"], ["W", "V"], [";", "E"], ["-", ""], ["0", ""], [".", ""]], kw = W / 6, kh = H / 9;
    L.forEach(([a, s], i) => {
      const x = i % 6 * kw, y = Math.floor(i / 6) * kh;
      key(c, reg, st, x + 1, y + 1, kw - 2, kh - 3, a === ";" ? "EOB" : a, "key:" + a, b);
      if (s) {
        tx(c, s, x + kw - 3, y + kh - 5, kh * 0.27, "#cdd", { a: "right", f: SANS });
        reg(x + kw * 0.62, y + kh * 0.5, kw * 0.35, kh * 0.5, "key:" + s);
      }
    });
    grid(c, reg, st, 0, kh * 4.1, W, kh * 2, 6, [["POS", "page:pos"], ["PROG", "page:prog"], ["OFS\nSET", "page:offset"], ["SHIFT", "key:SP"], ["CAN", "can"], ["INPUT", "insert"], ["SYS\nTEM", none("SYSTEM")], ["MES\nSAGE", "page:alarm"], ["CSTM\nGRPH", "page:graph"], ["ALTER", "alter"], ["INSERT", "insert"], ["DELETE", "delete"]], { bg: b });
    const k = (t, a, x, y, col = b) => key(c, reg, st, x * kw + 1, y * kh + 1, kw - 2, kh - 3, t, a, col);
    k("PAGE\n▲", "cur:-10", 0, 6.3);
    k("PAGE\n▼", "cur:10", 0, 7.4);
    k("◄", "cur:-1", 1.2, 6.85);
    k("▲", "cur:-1", 2.3, 6.3);
    k("▼", "cur:1", 2.3, 7.4);
    k("►", "cur:1", 3.4, 6.85);
    k("HELP", none("HELP"), 5, 6.3);
    k("RESET", "reset", 5, 7.4, "#f3f3ef");
  }
  function opFanuc(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#2b2e32");
    const b = "#eae7da";
    grid(c, reg, st, 4, 3, W * 0.52, H - 6, 8, [["EDIT", "mode:EDIT", b], ["MEM", "mode:AUTO", b], ["MDI", "mode:MDI", b], ["JOG", "mode:JOG", b], ["ZRN", "home", b], ["SBK", "single", b], ["OPT\nSTOP", "opt", b], ["DRY\nRUN", "", b], ["COOL", "cool", b], ["LIGHT", "light", b], ["DOOR", "door", b], ["CHUCK", "", b], ["TAIL\nFWD", "", b], ["TAIL\nBWD", "", b], ["CONV\nFWD", "", b], ["CONV\nREV", "", b], ["SPDL\nCW", "spin:1", b], ["SPDL\nSTOP", "spin:0", "#e0a03a"], ["SPDL\nCCW", "spin:-1", b], ["F-", "ovr:-10", b], ["F100", "ovr:100", b], ["F+", "ovr:10", b], ["TURR", "", b], ["RESET", "reset", "#e0a03a"]], { led: 1 });
    const x = W * 0.56, k = H / 3;
    [["-X", "jog:X-", 1, 0], ["-Z", "jog:Z-", 0, 1], ["RAPID", "", 1, 1], ["+Z", "jog:Z+", 2, 1], ["+X", "jog:X+", 1, 2]].forEach(([t, a, i, j]) => key(c, reg, st, x + i * k + 2, j * k + 2, k - 4, k - 5, t, a, b));
    key(c, reg, st, W * 0.84, H * 0.08, W * 0.14, H * 0.38, "CYCLE\nSTART", "start", "#1f8b3c", { led: 1 });
    key(c, reg, st, W * 0.84, H * 0.54, W * 0.14, H * 0.38, "FEED\nHOLD", "hold", "#b3261e", { led: 1 });
  }
  var dialFanuc = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#2b2e32");
    modeDial(c, reg, st, W * 0.2, H * 0.58, H * 0.36);
    ovr(c, reg, st, W * 0.55, H * 0.58, H * 0.36, "FEEDRATE OVERRIDE");
    dial(c, reg, st, W * 0.86, H * 0.58, H * 0.36, [["F0", "", 200], ["25", "", 245], ["50", "", 295], ["100", "", 340, 1]], void 0, "RAPID");
  };
  function keyM80(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#17191c");
    const b = "#26292d", g = "#6a6e72", w = "#f0efe6", u = W / 14.2, v = H / 7.4, k = (t, a, x, y, col = b, s = 1) => key(c, reg, st, u * (0.2 + x) + 0.8, v * (0.15 + y) + 0.8, u * s - 1.6, v - 1.8, t, a, col);
    rc(c, u * 0.5, v * 0.01, u * 0.35, v * 0.1, st.on ? "#39ff4a" : "#333");
    [["MONI", "page:pos"], ["SETUP", "page:offset"], ["EDIT", "mode:EDIT"], ["DIAGN", "page:alarm"], ["MAINT", ""], ["◄", "cur:-1"], ["►", "cur:1"], ["BACK", "page:prog"], ["SFP", ""], ["F0", "page:graph"]].forEach(([t, a], i) => k(t, a, i, 0, g));
    [["LIST", "page:prog"], ["?", ""], ["⤢", "page:graph"]].forEach(([t, a], i) => k(t, a, 10.8 + i, 0, g));
    [..."QWERTYUIOP"].forEach((q, i) => k(q, "key:" + q, i, 1, "TY".includes(q) ? w : b));
    [..."ASDFGHJKL"].forEach((q, i) => k(q, "key:" + q, i + 0.5, 2, "SFG".includes(q) ? w : b));
    k("SHIFT", "key:SP", 0, 3);
    [..."ZXCVBNM,"].forEach((q, i) => k(q, "key:" + q, i + 1, 3, "ZXM".includes(q) ? w : b));
    ["U1", "U2", "U3", "U4"].forEach((q, i) => k(q, "", i, 4));
    [["ABC", ""], ["INSERT", "insert"], ["C·B\nCAN", "can"], ["DELETE", "delete"], [";/EOB", "key:;"]].forEach(([t, a], i) => k(t, a, 5 + i, 4));
    [..."()[]"].forEach((q, i) => k(q, "key:" + q, 1.5 + i, 5));
    [["PAGE\n▲", "cur:-10"], ["|◄", "cur:-999"], ["▲", "cur:-1"], ["►|", "cur:999"]].forEach(([t, a], i) => k(t, a, 6 + i, 5));
    k("RESET", "reset", 0, 6, w);
    [["CTRL", ""], ["ALTER", "alter"], ["#", "key:#"], ["=", "key:="]].forEach(([t, a], i) => k(t, a, 1.5 + i, 6));
    [["PAGE\n▼", "cur:10"], ["◄", "cur:-1"], ["▼", "cur:1"], ["►", "cur:1"]].forEach(([t, a], i) => k(t, a, 6 + i, 6));
    "789456123".split("").forEach((q, i) => k(q, "key:" + q, 10.8 + i % 3, 1 + Math.floor(i / 3), w));
    k("-", "key:-", 10.8, 4);
    k("0", "key:0", 11.8, 4, w);
    k(".", "key:.", 12.8, 4);
    k("+", "key:+", 10.8, 5);
    k("/", "key:/", 11.8, 5);
    k("*", "key:*", 12.8, 5);
    k("INPUT", "insert", 12.8, 6, "#2f8f86");
  }
  function opM80(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#0e0f11");
    const b = "#e9e9e4", o = "#f0b429";
    grid(c, reg, st, W * 0.17, 4, W * 0.36, H * 0.52, 6, [["EDIT", "mode:EDIT", b], ["MEM", "mode:AUTO", b], ["MDI", "mode:MDI", b], ["JOG", "mode:JOG", b], ["ZRN", "home", b], ["SBK", "single", b], ["M01", "opt", b], ["BDT", "", b], ["DRN", "", b], ["LIGHT", "light", b], ["COOL", "cool", b], ["DOOR", "door", b], ["SPD\nCW", "spin:1", b], ["SPD\nSTOP", "spin:0", o], ["SPD\nCCW", "spin:-1", b], ["MAG\nCW", "", b], ["MAG\nCCW", "", b], ["CHIP", "", b]], { led: 1 });
    grid(c, reg, st, W * 0.56, 4, W * 0.2, H * 0.52, 3, [["+4", "jog:A+", b], ["+Z", "jog:Z+", b], ["-Y", "jog:Y-", b], ["+X", "jog:X+", b], ["RAPID", "", o], ["-X", "jog:X-", b], ["+Y", "jog:Y+", b], ["-Z", "jog:Z-", b], ["-4", "jog:A-", b]]);
    [["MAG. TOOL", st.T], ["SPD. TOOL", st.T]].forEach(([t, v], i) => {
      const x = W * (0.79 + i * 0.105);
      tx(c, t, x + W * 0.045, H * 0.09, 5.4, "#eee", { a: "center", f: SANS, w: 700 });
      rc(c, x, H * 0.12, W * 0.09, H * 0.19, "#2a0606");
      tx(c, st.on ? String(v % 100).padStart(2, "0") : "", x + W * 0.045, H * 0.28, H * 0.17, "#ff3a2a", { a: "center", w: 700 });
    });
    key(c, reg, st, W * 0.8, H * 0.37, W * 0.18, H * 0.16, "OVR %100", "ovr:100", b);
    modeDial(c, reg, st, W * 0.39, H * 0.81, H * 0.135);
    ovr(c, reg, st, W * 0.6, H * 0.81, H * 0.135, "FEEDRATE OVERRIDE");
    dial(c, reg, st, W * 0.81, H * 0.81, H * 0.135, [["F0", "", 200], ["25", "", 245], ["50", "", 295], ["100", "", 340, 1]], void 0, "RAPID OVERRIDE");
    tx(c, "CYCLE START", W * 0.07, H * 0.97, 5, "#eee", { a: "center", f: SANS, w: 700 });
    tx(c, "CYCLE STOP", W * 0.2, H * 0.97, 5, "#eee", { a: "center", f: SANS, w: 700 });
  }
  function scrLn2w(c, W, H, st, reg) {
    if (!st.on) return off(c, W, H);
    const R = W * 0.84, h1 = H * 0.036, B = "#1b3f8f", w = "#f2f6fb", col = { txt: w, hl: "#1ea6e8", hlt: "#fff", path: "#9d5a86", rap: "#333a46", done: "#ffe14a", tool: "#3cf04a" }, P = edit(st) ? "edit" : st.page;
    rc(c, 0, 0, W, H, "#d9d9d6");
    rc(c, 0, 0, R, h1, "#0c1530");
    rc(c, 0, 0, W * 0.09, h1, st.run ? "#39d32b" : "#5fe0e0");
    tx(c, st.run ? "Run" : st.hold ? "Hold" : "Ready", W * 0.045, h1 * 0.75, h1 * 0.66, "#114", { a: "center", f: SANS });
    tx(c, st.name, W * 0.1, h1 * 0.75, h1 * 0.7, "#5dff6a");
    tx(c, st.alarm ? "ALARM" : "Memory", W * 0.55, h1 * 0.75, h1 * 0.66, st.alarm ? "#ff6a5a" : "#5dff6a");
    const y0 = h1, y1 = H * 0.945;
    if (P === "edit" || P === "prog" || P === "pos") {
      let y = y0;
      if (P === "edit") {
        rc(c, 0, y, R, H * 0.036, "#dfe6ee");
        rc(c, 2, y + 1, W * 0.24, H * 0.03, "#fff");
        tx(c, st.name, 4, y + H * 0.026, H * 0.022, "#335");
        [["New", ""], ["Load", ""], ["Save", "insert"], ["Undo", ""], ["Redo", ""]].forEach(([l, a], i) => {
          const x = W * (0.26 + i * 0.09);
          rc(c, x, y + 1, W * 0.086, H * 0.03, i < 3 ? "#1484d6" : "#b9c4cf");
          tx(c, l, x + W * 0.043, y + H * 0.025, H * 0.021, "#fff", { a: "center", f: SANS });
          reg(x, y, W * 0.086, H * 0.036, a || none(l));
        });
        tx(c, `Row ${st.cur + 1}`, W * 0.73, y + H * 0.026, H * 0.022, "#123");
        y += H * 0.036;
      } else {
        const hh = H * 0.27;
        rc(c, 0, y, R, hh, "#050708");
        st.axes.forEach((a, i) => {
          const yy = y + hh * (0.2 + i * 0.22);
          tx(c, a, 4, yy, hh * 0.2, "#5dff6a");
          tx(c, num(st.prg(a), 4), W * 0.33, yy, hh * 0.2, "#ffe14a", { a: "right" });
        });
        [["Feed", st.run ? num(st.F, 2) : "0.00"], ["Ovr", st.ovr + "%"], ["Wire", st.wire ? "ON" : "CUT"], ["Pump", st.cool ? "ON" : "OFF"], ["Time", hms(st.cyc)], ["Count", String(st.count)]].forEach(([a, b], i) => {
          const x = W * (i < 3 ? 0.37 : 0.61), yy = y + hh * (0.2 + i % 3 * 0.28);
          tx(c, a, x, yy, hh * 0.13, "#7fd8ff");
          tx(c, b, x + W * 0.21, yy, hh * 0.15, "#fff", { a: "right" });
        });
        y += hh;
      }
      rc(c, 0, y, R - W * 0.02, y1 - y, B);
      rc(c, R - W * 0.02, y, W * 0.02, y1 - y, "#e3e3e0");
      const n = st.lines.length;
      rc(c, R - W * 0.018, y + (y1 - y) * 0.9 * st.cur / Math.max(1, n), W * 0.016, (y1 - y) * 0.1, "#9aa4b0");
      program(c, st, 1, y + 2, R - W * 0.03, y1 - y - H * 0.05, P === "edit" ? 25 : 17, col, 1);
    } else if (P === "graph") {
      rc(c, 0, y0, R, y1 - y0, "#0b0c0f");
      graph(c, st, 0, y0, R, y1 - y0, col);
      tx(c, st.axes.slice(0, 2).map((a) => a + " " + num(st.prg(a), 4)).join("   "), 5, y0 + H * 0.05, H * 0.034, "#5dff6a");
    } else if (P === "offset") {
      rc(c, 0, y0, R, y1 - y0, "#8ce6d2");
      tx(c, "Condition", 6, y0 + H * 0.06, H * 0.036, "#123", { w: 700 });
      (st.cfg.tools || []).forEach((q, i) => tx(c, q[1], 6, y0 + H * (0.13 + i * 0.055), H * 0.032, "#123", { m: R - 12 }));
    } else {
      rc(c, 0, y0, R, y1 - y0, B);
      tx(c, st.alarm || "Alarm yok", 6, y0 + H * 0.1, H * 0.045, st.alarm ? "#ff8a7a" : w, { w: 700, m: R - 12 });
      if (st.alarm) tx(c, help(st), 6, y0 + H * 0.17, H * 0.035, w);
    }
    if (P !== "alarm") {
      rc(c, 0, y1 - H * 0.042, R, H * 0.042, "#0c1530");
      tx(c, edit(st) && !st.msg ? ">" + st.buf + "_" : st.msg, 5, y1 - H * 0.012, H * 0.029, edit(st) ? "#fff" : "#ffd34d", { m: R - 10 });
    }
    const sb = W - R, mh = H * 0.0665, M = [["Help", "", "#e4e4e4"], ["Manual", "mode:JOG"], ["Edit", "mode:EDIT"], ["Run", "mode:AUTO"], ["Display", "page:pos"], ["Setting", "page:offset"], ["Manage", "page:alarm"], ["UTY", ""], null, ["NC Edit", "page:prog", "#7ea6ee"], ["File", "", "#e6e6ee"], ["Graphic", "page:graph", "#e6e6ee"], ["Condition\nSearch", "page:offset", "#e6e6ee"], ["Next", "", "#e6e6ee"], ["Cond\nC001", "page:offset", "#d8f2ee"]];
    M.forEach((q, i) => {
      rc(c, R + 1, i * mh + 0.5, sb - 1, mh - 1.2, "#dff5d5");
      if (!q) return;
      const [l, a, bg] = q, on = i > 0 && i < 7 && st.led(a) && (i !== 3 || !edit(st));
      rc(c, R + 1, i * mh + 0.5, sb - 1, mh - 1.2, st.flash === a ? "#ffb45e" : on ? "#3fe02a" : bg || "#dff5d5");
      l.split("\n").forEach((s, k, A) => tx(c, s, R + sb / 2, (i + 0.62 + (k - (A.length - 1) / 2) * 0.42) * mh, H * 0.028, "#22303a", { a: "center", f: 'Georgia,"Liberation Serif",serif' }));
      reg(R, i * mh, sb, mh, a || none(l));
    });
    ["Csr/Out", "Block", "Copy", "Cut", "Paste", "Find", "Replace", "Split", "Jump", "Insert", "Next"].forEach((l, i) => {
      const x = i * R / 11, a = { Jump: "cur:10", Next: "cur:1", Cut: "delete", Insert: "insert", Replace: "alter" }[l];
      rc(c, x + 0.4, y1, R / 11 - 0.8, H - y1, st.flash === a ? "#ffb45e" : "#f1f1ee");
      tx(c, l, x + R / 22, H * 0.982, H * 0.022, "#445", { a: "center", f: SANS });
      reg(x, y1, R / 11, H - y1, a || none(l));
    });
  }
  function keyLn2w(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#cdbf94");
    const L = W * 0.235;
    rc(c, 0, 0, L, H, "#2f2d29");
    const y = "#d9c98e", e = L / 3, r = H / 7;
    [["CUT", "thread:0", "AWT", "THREAD", "thread:1"], ["OFF", "", "TENSION", "ON", ""], ["STOP", "cool:0", "WIRE", "RUN", "cool:1"]].forEach(([a, x, t, b, z], i) => {
      key(c, reg, st, 2, i * r + 2, e - 3, r - 4, a, x, y, { led: 1 });
      tx(c, t, e * 1.5, (i + 0.62) * r, r * 0.27, "#d8d2bc", { a: "center", f: SANS });
      key(c, reg, st, e * 2 + 1, i * r + 2, e - 3, r - 4, b, z, y, { led: 1 });
    });
    [["U-", "jog:U-", 0, 3], ["Y+", "jog:Y+", 1, 3], ["U+", "jog:U+", 2, 3], ["X-", "jog:X-", 0, 4], ["ZRN", "home", 1, 4], ["X+", "jog:X+", 2, 4], ["V-", "jog:V-", 0, 5], ["Y-", "jog:Y-", 1, 5], ["V+", "jog:V+", 2, 5], ["OFF", "hold", 0, 6, "#c63a34"], ["ACK", "reset", 1, 6, "#3f64b8"], ["ENT", "start", 2, 6, "#3f9a4a"]].forEach(([t, a, i, j, col]) => key(c, reg, st, i * e + 2, j * r + 2, e - 4, r - 4, t, a, col || y));
    const d = "#6d6552", l = "#cbbd92", X = L + 3, w = W - L - 5, u = w / 19, v = H / 6, k = (t, a, x, yy, s = 1, col = d) => key(c, reg, st, X + x * u + 0.6, yy * v + 1, u * s - 1.2, v - 2.4, t, a, col);
    const F = { F1: "page:pos", F2: "page:prog", F3: "page:graph", F4: "page:offset", F5: "page:alarm", F6: "mode:AUTO", F7: "mode:EDIT", F8: "mode:MDI", F9: "single", F10: "opt", F11: "light", F12: "door" };
    k("Esc", "reset", 0, 0, 1, l);
    k("PrtSc", "", 1, 0, 1, l);
    for (let i = 1; i < 13; i++) k("F" + i, F["F" + i], i + 1, 0, 1, i > 4 && i < 9 ? l : d);
    [["Home", "cur:-999"], ["End", "cur:999"], ["Ins", "insert"], ["Del", "delete"], ["BS", "can"]].forEach(([t, a], i) => k(t, a, 14 + i, 0, 1, l));
    [..."`1234567890-="].forEach((q, i) => k(q, "key:" + q, i, 1));
    k("◄—", "can", 13, 1, 1.8, l);
    k("Tab", "", 0, 2, 1.4, l);
    [..."QWERTYUIOP[]"].forEach((q, i) => k(q, "key:" + q, i + 1.4, 2));
    k("Caps", "", 0, 3, 1.7, l);
    [..."ASDFGHJKL;#"].forEach((q, i) => k(q, "key:" + q, i + 1.7, 3));
    k("Enter", "insert", 12.7, 3, 2.1, l);
    k("Shift", "", 0, 4, 2.2, l);
    [..."ZXCVBNM,./"].forEach((q, i) => k(q, "key:" + q, i + 2.2, 4));
    k("Shift", "", 12.2, 4, 1.6, l);
    k("▲", "cur:-1", 13.8, 4);
    k("Ctrl", "", 0, 5, 1.5, l);
    k("Alt", "alter", 1.5, 5, 1.5, l);
    k(" ", "key:SP", 3, 5, 7);
    k("(", "key:(", 10, 5);
    k(")", "key:)", 11, 5);
    k("◄", "ovr:-10", 12.8, 5);
    k("▼", "cur:1", 13.8, 5);
    k("►", "ovr:10", 14.8, 5);
    [..."789456123"].forEach((q, i) => k(q, "key:" + q, 16 + i % 3, 1 + Math.floor(i / 3), 1));
    k("0", "key:0", 16, 4, 2);
    k(".", "key:.", 18, 4);
    k("Enter", "insert", 16, 5, 3, l);
  }
  var padSodick = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#25272a");
    grid(c, reg, st, 1, 1, W - 2, H - 2, 4, [["CUT", "thread:0"], ["THR", "thread:1"], ["PUMP", "cool"], ["LAMP", "light"], ["X-", "jog:X-"], ["X+", "jog:X+"], ["Y-", "jog:Y-"], ["Y+", "jog:Y+"], ["U-", "jog:U-"], ["U+", "jog:U+"], ["V-", "jog:V-"], ["V+", "jog:V+"]], { bg: "#d9d4b8" });
  };
  var remSodick = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#1a1b1d");
    grid(c, reg, st, 1, 1, W - 2, H - 2, 2, [["X-", "jog:X-", "#d8d8d2"], ["X+", "jog:X+", "#d8d8d2"], ["Y-", "jog:Y-", "#d8d8d2"], ["Y+", "jog:Y+", "#d8d8d2"], ["OFF", "hold", "#d23a34"], ["UV", "jog:U+", "#d8d8d2"], ["ACK", "reset", "#2f66c8"], ["ZRN", "home", "#d8d8d2"], ["ENT", "start", "#2fa04a"], ["MFR", "ovr:100", "#d8d8d2"], ["CUT", "thread:0", "#d8d8d2"], ["THR", "thread:1", "#d8d8d2"]]);
  };
  function scrFx(c, W, H, st, reg) {
    if (!st.on) return off(c, W, H);
    const G = "#5be85b", Y = "#e8f03a", C = "#5ad8f0", w = "#f4f4f4", M = "#e03ad0", col = { txt: G, hl: M, hlt: "#fff", path: "#4a48d0", rap: "#2a3a2a", done: "#fff", tool: "#ff4a3a" }, P = edit(st) ? "prog" : st.page, s = H * 0.036;
    rc(c, 0, 0, W, H, "#030405");
    if (P === "pos") {
      rc(c, 2, 2, W * 0.13, s, M);
      tx(c, "►MCHN-POS", 3, s * 0.95, s * 0.85, "#fff", { m: W * 0.125 });
      tx(c, "PRE-MCN", W * 0.42, s * 0.95, s * 0.85, C);
      tx(c, "TAPER-Z", W * 0.84, s * 0.95, s * 0.85, C);
      st.axes.forEach((a, i) => {
        const y = H * (0.125 + i * 0.085);
        tx(c, a, 5, y, H * 0.08, C, { w: 700 });
        tx(c, num(st.prg(a), 4), W * 0.36, y, H * 0.08, Y, { a: "right", w: 700 });
      });
      c.strokeStyle = w;
      c.lineWidth = 0.8;
      c.beginPath();
      c.moveTo(W * 0.5, H * 0.06);
      c.lineTo(W * 0.5, H * 0.86);
      c.moveTo(0, H * 0.47);
      c.lineTo(W * 0.5, H * 0.47);
      c.stroke();
      const X = W * 0.72;
      for (const [y, q] of [[0.1, 1], [0.36, -1]]) {
        c.beginPath();
        c.moveTo(X - 14, H * y - q * 6);
        c.lineTo(X - 14, H * y + q * 5);
        c.lineTo(X - 5, H * y + q * 18);
        c.lineTo(X + 5, H * y + q * 18);
        c.lineTo(X + 14, H * y + q * 5);
        c.lineTo(X + 14, H * y - q * 6);
        c.stroke();
      }
      rc(c, W * 0.54, H * 0.225, W * 0.36, 2, w);
      c.strokeStyle = G;
      c.beginPath();
      c.moveTo(X + st.ax.U * 0.5, H * 0.1);
      c.lineTo(X, H * 0.36);
      c.stroke();
      tx(c, "TABLE", W * 0.53, H * 0.27, s * 0.8, w);
      tx(c, "►REL-POS◄", 4, H * 0.52, s * 0.85, w);
      st.axes.forEach((a, i) => {
        tx(c, a, 5, H * (0.57 + i * 0.045), s, C);
        tx(c, num(st.ax[a], 4), W * 0.24, H * (0.57 + i * 0.045), s, Y, { a: "right" });
      });
      [["FEED", st.run ? num(st.F, 2) : "0.00"], ["OVR", st.ovr + "%"], ["WIRE", st.wire ? "ON" : "CUT"], ["FLUID", st.cool ? "ON" : "OFF"], ["TIME", hms(st.cyc)]].forEach(([a, b], i) => {
        tx(c, a, W * 0.53, H * (0.54 + i * 0.05), s, C);
        tx(c, b, W * 0.82, H * (0.54 + i * 0.05), s, Y, { a: "right" });
      });
    } else if (P === "alarm") {
      tx(c, "ALARM", 6, H * 0.1, H * 0.06, C);
      tx(c, st.alarm || "Alarm yok", 6, H * 0.2, H * 0.05, st.alarm ? "#ff5a4a" : G, { m: W - 12 });
      if (st.alarm) tx(c, help(st), 6, H * 0.28, s, w);
    } else if (P === "offset") {
      tx(c, "►E-PACK", 6, H * 0.08, H * 0.05, C);
      (st.cfg.tools || []).forEach((q, i) => tx(c, q[1], 6, H * (0.15 + i * 0.055), s, i ? G : Y, { m: W - 12 }));
    } else {
      tx(c, `L ${st.name}`, 3, s, s * 0.9, G);
      tx(c, P === "prog" ? "PROGRAM" : "MC. MON", W * 0.38, s, s * 0.9, C);
      const L = W * 0.53, y0 = H * 0.05, h = H * 0.77;
      c.strokeStyle = G;
      c.lineWidth = 0.8;
      c.strokeRect(2, y0, L - 4, h);
      if (P === "graph") {
        graph(c, st, 2, y0, L - 4, h, col);
        for (let i = 1; i < 6; i++) rc(c, 2, y0 + h * i / 6, 4, 0.8, G);
      } else program(c, st, 3, y0 + 1, L - 6, h - 2, 19, col, 0);
      const T = (t, x, y, q = w) => tx(c, t, W * x, H * y, s * 0.88, q);
      T("►FEEDRATE", 0.55, 0.07);
      T("FA", 0.55, 0.115, C);
      tx(c, st.run ? num(st.F, 3) : "0.000", W * 0.73, H * 0.115, s * 0.88, Y, { a: "right" });
      T("►E-PACK", 0.76, 0.07);
      T("E" + (st.epack || "1241"), 0.77, 0.115, Y);
      [["Vº", 16], ["IP", 10], ["OFF", 1], ["SA", 6], ["SB", 8], ["WS", 12], ["WT", 10], ["PT", 14]].forEach(([a, b], i) => {
        T(a, 0.9, 0.07 + i * 0.045, C);
        T(String(b), 0.955, 0.07 + i * 0.045, G);
      });
      T("►OFFSET", 0.55, 0.175);
      T("H1 = 0.165", 0.55, 0.22, Y);
      T("►START ON", 0.55, 0.28);
      T(hms(st.cyc), 0.57, 0.325, Y);
      T("►FC OVERRIDE", 0.55, 0.385);
      for (let i = 0; i < 10; i++) rc(c, W * (0.56 + i * 0.03), H * 0.405, W * 0.026, H * 0.03, i < st.ovr / 20 ? i === 4 ? "#3ad05a" : "#e8e8e8" : "#333");
      T("<PROG-POS>", 0.55, 0.485, C);
      T("►REL-POS", 0.77, 0.485);
      st.axes.forEach((a, i) => {
        const y = 0.53 + i * 0.046;
        T(a, 0.56, y, C);
        tx(c, num(st.prg(a), 4), W * 0.75, H * y, s * 0.88, Y, { a: "right" });
        tx(c, num(st.ax[a], 4), W * 0.97, H * y, s * 0.88, Y, { a: "right" });
      });
      rc(c, W * 0.55, H * 0.74, W * 0.09, H * 0.06, "#0a0a80");
      tx(c, "PM", W * 0.57, H * 0.785, s, "#6aa0ff", { w: 700 });
      c.strokeStyle = w;
      c.lineWidth = 0.8;
      c.beginPath();
      c.moveTo(W * 0.67, H * 0.77);
      c.lineTo(W * 0.95, H * 0.77);
      for (let i = 0; i < 6; i++) {
        c.moveTo(W * (0.67 + i * 0.056), H * 0.76);
        c.lineTo(W * (0.67 + i * 0.056), H * 0.78);
      }
      c.stroke();
      const v = st.cutting ? 47 + Math.sin(st.ver * 0.7) * 6 : 0;
      rc(c, W * (0.67 + v / 150 * 0.28), H * 0.73, 2, H * 0.04, Y);
      tx(c, `V ${v.toFixed(0)}`, W * 0.8, H * 0.82, s * 0.88, G);
    }
    tx(c, edit(st) && !st.msg ? "►" + st.buf + "█" : st.msg, 3, H * 0.868, s, edit(st) ? w : "#ffb04a", { m: W * 0.97 });
    tx(c, "AXIS-ROT", W * 0.4, H * 0.908, s * 0.8, "#4a5af0");
    rc(c, W * 0.8, H * 0.88, W * 0.19, s, st.alarm ? "#e02020" : st.run ? "#1c8a34" : "#c01c1c");
    tx(c, st.alarm ? "ALARM" : { AUTO: "MEMORY", JOG: "JOG", EDIT: "EDIT", MDI: "MDI", REF: "ZERO-RTN" }[st.mode], W * 0.895, H * 0.88 + s * 0.82, s * 0.85, "#fff", { a: "center" });
    [["PROGRAM", "page:prog"], ["FIGURE", "page:graph"], ["POSITION", "page:pos"], ["E-PACK", "page:offset"], ["ALARM", "page:alarm"], ["MEMORY", "mode:AUTO"], ["MDI", "mode:MDI"], ["JOG", "mode:JOG"], ["EDIT", "mode:EDIT"]].forEach(([l, a], i) => {
      const x = W * i / 9;
      rc(c, x + 0.6, H * 0.925, W / 9 - 1.2, H * 0.068, st.flash === a ? "#ffb45e" : st.led(a) ? "#c01c1c" : "#101a5a");
      tx(c, l, x + W / 18, H * 0.97, s * 0.82, "#fff", { a: "center", m: W / 9 - 3 });
      reg(x, H * 0.925, W / 9, H * 0.075, a);
    });
  }
  var FXS = ["page:prog", "page:graph", "page:pos", "page:offset", "page:alarm", "mode:AUTO", "mode:MDI", "mode:JOG", "mode:EDIT"];
  function fnFx(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#dedbcf");
    const g = "#8f8f88", p = "#d3d0c4", u = W / 10;
    for (let i = 0; i < 9; i++) key(c, reg, st, u * i + 3, 4, u - 6, H * 0.3, String(i + 1), FXS[i], g);
    [["WORK\nPIECE\nSET UP", "page:pos"], ["MACHIN\nING\nDATA", "page:offset"], ["PRO\nGRAM\nEDIT", "mode:EDIT"], ["F M", ""], ["PRO\nGRAM\nCHECK", "page:graph"], ["MONI\nTOR", "page:prog"], ["USER\nSWITCH", "light"], ["MAINTE\nNANCE", "page:alarm"], ["GUI\nDANCE", "door"]].forEach(([t, a], i) => key(c, reg, st, u * i + 3, H * 0.45, u - 6, H * 0.48, t, a, p, { led: 1 }));
    key(c, reg, st, u * 9 + 3, 5, u - 6, H * 0.26, "BACK", "cur:-1", p);
    key(c, reg, st, u * 9 + 3, H * 0.55, u - 6, H * 0.26, "NEXT", "cur:1", p);
  }
  function keyFx(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#e2dfd3");
    const g = "#8f8f8c", p = "#c9c8c2", o = { led: 1 }, u = W / 5, v = H / 14.8, k = (t, a, i, j, col = g, l = 0, s = 1) => key(c, reg, st, i * u + 1.6, j * v + 2, u * s - 3.2, v - 4, t, a, col, l ? o : {});
    k("RESET", "reset", 0, 0, "#4c5872");
    k("AF\nINSERT", "thread:1", 1, 0, p, 1);
    k("F.HIGH\nF.LOW", "", 2, 0, p, 1);
    k("FLUID\nON", "cool", 3, 0, p, 1);
    tx(c, "● CONTACT", 4 * u + 2, v * 0.4, 5, "#334", { f: SANS });
    tx(c, "● ALARM", 4 * u + 2, v * 0.75, 5, st.alarm ? "#e02020" : "#334", { f: SANS });
    k("AF\nCUT", "thread:0", 1, 1, p, 1);
    k("RAPID\nFILL", "fill:1", 2, 1, p, 1);
    k("WIRE\nFEED", "", 3, 1, p, 1);
    k("KEY\nLOCK", "", 4, 1, p, 1);
    k("▲", "ovr:10", 0, 2, p);
    k("ADAPT\nCTRL", "", 1, 2, p, 1);
    k("DRAIN", "fill:0", 2, 2, p, 1);
    k("SINGLE\nBLOCK", "single", 3, 2, p, 1);
    k("MANUAL\nAUTO", st.mode === "JOG" ? "mode:AUTO" : "mode:JOG", 4, 2, p, 1);
    k("▼", "ovr:-10", 0, 3, p);
    k("AUTO\nRETURN", "home", 1, 3, p, 1);
    k("OPT\nSTOP", "opt", 2, 3, p, 1);
    k("START", "start", 3, 3, "#3f9a52", 1);
    k("STOP", "hold", 4, 3, "#cf3a4a", 1);
    [..."ABCDEFGHIJKLMNOPQRSTUVW;=XYZ()"].forEach((q, i) => k(q, "key:" + q, i % 5, 4.3 + Math.floor(i / 5)));
    const n = [["INSERT", "insert", 0, 0], ["DELETE", "delete", 1, 0], ["7", "key:7", 2, 0], ["8", "key:8", 3, 0], ["9", "key:9", 4, 0], ["ALTER", "alter", 0, 1], ["CAN", "can", 1, 1], ["4", "key:4", 2, 1], ["5", "key:5", 3, 1], ["6", "key:6", 4, 1], ["▲", "cur:-1", 0.5, 2], ["1", "key:1", 2, 2], ["2", "key:2", 3, 2], ["3", "key:3", 4, 2]];
    n.forEach(([t, a, i, j]) => k(t, a, i, 10.6 + j));
    k("▼", "cur:1", 0.5, 13.6);
    k("-", "key:-", 2, 13.6);
    k("0", "key:0", 3, 13.6);
    k(".", "key:.", 4, 13.6);
  }
  var handFx = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#4d5256");
    rc(c, W * 0.37, H * 0.1, W * 0.26, H * 0.6, "#c3d64a");
    if (st.on) {
      tx(c, "X" + num(st.prg("X")), W * 0.38, H * 0.34, H * 0.2, "#1d2a08", { m: W * 0.24 });
      tx(c, "Y" + num(st.prg("Y")), W * 0.38, H * 0.6, H * 0.2, "#1d2a08", { m: W * 0.24 });
    }
    const b = "#e3e5e4";
    grid(c, reg, st, 3, 3, W * 0.34, H - 6, 4, [["U-", "jog:U-", b], ["Y+", "jog:Y+", b], ["U+", "jog:U+", b], ["V+", "jog:V+", b], ["X-", "jog:X-", b], ["ZRN", "home", b], ["X+", "jog:X+", b], ["V-", "jog:V-", b], ["F-", "ovr:-10", b], ["Y-", "jog:Y-", b], ["F+", "ovr:10", b], ["100", "ovr:100", b]]);
    grid(c, reg, st, W * 0.655, 3, W * 0.335, H - 6, 4, [["AF\nINS", "thread:1", b], ["AF\nCUT", "thread:0", b], ["FLUID", "cool", b], ["FILL", "fill:1", b], ["SBK", "single", b], ["OPT", "opt", b], ["LAMP", "light", b], ["DRAIN", "fill:0", b], ["RESET", "reset", "#4c5872"], ["DOOR", "door", b], ["STOP", "hold", "#d9434f"], ["START", "start", "#3f9a52"]]);
  };

  // kumanda.js
  var Panel = { scrM80, scrFanuc, softFanuc, mdiFanuc, opFanuc, dialFanuc, keyM80, opM80, scrLn2w, keyLn2w, padSodick, remSodick, scrFx, fnFx, keyFx, handFx };
  if (!Array.prototype.at) Array.prototype.at = function(i) {
    return this[i < 0 ? this.length + i : i];
  };
  if (!String.prototype.matchAll) String.prototype.matchAll = function(re) {
    const o = [];
    let m;
    const r = new RegExp(re.source, "g");
    while (m = r.exec(this)) o.push(m);
    return o;
  };
  var Host = class extends Cnc {
    constructor(cfg, emit) {
      super(cfg);
      this.emit = emit;
      this.prog = { seg: [] };
      this.lines = [""];
      this.text = "";
      this.name = "0001";
      this.path = [];
      this.bounds = [-10, -10, 10, 10];
      this.manual = false;
      this.at = 0;
    }
    // seg: [hızlı mı, yatay0, dikey0, yatay1, dikey1] sayılarının düz listesi
    program(text, name, seg) {
      this.text = text;
      this.lines = text.replace(/\r/g, "").split("\n");
      this.name = name;
      const [p, q] = this.kind === "lathe" ? ["Z", "X"] : ["X", "Y"], L = [];
      for (let i = 0; i + 4 < seg.length; i += 5) L.push({ t: "move", rapid: !!seg[i], len: 1, from: { [p]: seg[i + 1], [q]: seg[i + 2] }, to: { [p]: seg[i + 3], [q]: seg[i + 4] } });
      this.path = L;
      this.prog = { seg: L };
      this.bounds = this.box();
      this.save = null;
      this.cur = 0;
      this.at = 0;
      this.manual = false;
      this.mdi = null;
      this.ver++;
    }
    // Simülasyonun o anki yeri; elle hareket varsa biter
    sync(o) {
      if (this.manual) {
        this.manual = false;
        this.jogging = "";
        if (this.save) {
          this.prog = this.save.prog;
          this.save = null;
        }
      }
      for (const k in o) this[k] = o[k];
      this.i = this.at;
      this.d = o.part || 0;
      this.ver++;
    }
    play(run) {
      if (this.save) return;
      if (run) {
        this.manual = false;
        this.mode = "AUTO";
        if (this.page === "alarm") this.page = "prog";
        this.msg = "";
        this.hold = false;
      } else if (this.run) this.hold = true;
      if (this.run !== run) {
        this.run = run;
        this.ver++;
      }
    }
    press(a) {
      const [k, v] = a.split(":");
      if (k === "door") {
        if (this.on) this.emit("door");
        return;
      }
      if (k === "estop" || k === "power" && this.on && v !== "on") {
        this.emit("hold");
        this.stopTemp();
        return super.press(a);
      }
      if (!this.on) return super.press(a);
      if (k === "reset") {
        if (this.est) return;
        this.ver++;
        this.stopTemp();
        this.alarm = this.buf = this.msg = "";
        this.mdi = null;
        this.hold = this.run = false;
        this.spin = 0;
        this.cool = false;
        if (this.page === "alarm") this.page = "pos";
        this.emit("reset");
        return;
      }
      if (k === "hold" && !this.save) {
        if (this.run) this.emit("hold");
        return;
      }
      if (this.alarm) return super.press(a);
      if (k === "jog") {
        this.ver++;
        if (this.run) {
          this.msg = "Program çalışırken elle hareket olmaz";
          return;
        }
        this.mode = "JOG";
        this.hold = false;
        this.manual = true;
        this.jogging = v;
        this.msg = "Elle hareket: malzeme kesilmez, START program yerine döner";
        return;
      }
      if (k === "home") {
        if (!this.run) {
          this.hold = false;
          this.manual = true;
        }
        return super.press(a);
      }
      if ((k === "insert" || k === "alter" || k === "delete") && this.mode === "EDIT") {
        this.ver++;
        this.buf = "";
        this.msg = "Program FurCam işlemlerinden değiştirilir";
        return;
      }
      if (k === "cur" && this.hold) {
        this.ver++;
        this.cur = Math.max(0, Math.min(this.lines.length - 1, this.cur + +v));
        return;
      }
      super.press(a);
    }
    stopTemp() {
      if (this.save) {
        this.prog = this.save.prog;
        this.save = null;
        this.run = false;
      }
      this.jogging = "";
    }
    start() {
      if (this.est || this.run) return;
      if (this.mode !== "MDI" || this.hold) {
        this.hold = false;
        this.emit("start");
        return;
      }
      if (!this.mdi) {
        this.msg = "Komutu yaz, INPUT’a bas";
        return;
      }
      const p = compile(this.mdi, this.kind, __spreadProps(__spreadValues({}, this.opts()), { start: __spreadValues({}, this.ax) })), cur = this.cur;
      if (p.seg.some((s) => s.t === "tool")) {
        this.mdi = null;
        this.msg = "Takım burada değişmez, işlemden gelir";
        return;
      }
      p.seg.forEach((s) => {
        s.line = cur;
        if (s.t === "end") s.quiet = 1;
      });
      this.manual = true;
      this.temp(p);
    }
    tick(dt) {
      if (!this.on || !(this.jogging || this.save)) return false;
      const m = super.tick(dt, 1);
      if (this.alarm) this.stopTemp();
      return m;
    }
    draw(fn, c, W, H) {
      if (this.page === "graph" && !this.save) this.trail = this.path.slice(0, this.at);
      const r = [];
      Panel[fn](c, W, H, this, (x, y, w, h, a) => {
        if (a) r.push(x, y, w, h, a);
      });
      return r;
    }
    sig() {
      return [this.flash, this.mode, this.page, this.run, this.hold, this.single, this.opt, this.light, this.cool, this.spin, this.wire, this.jogging, this.alarm, this.on, this.ovr, this.T].join();
    }
  };
  var Pen = class {
    constructor(q) {
      this.q = q;
      this.fillStyle = "#000";
      this.strokeStyle = "#000";
      this.lineWidth = 1;
      this.font = "400 10px Arial";
      this.textAlign = "left";
      this.textBaseline = "alphabetic";
    }
    save() {
      this.q.save();
    }
    restore() {
      this.q.restore();
    }
    beginPath() {
      this.q.beginPath();
    }
    closePath() {
      this.q.closePath();
    }
    moveTo(x, y) {
      this.q.moveTo(x, y);
    }
    lineTo(x, y) {
      this.q.lineTo(x, y);
    }
    rect(x, y, w, h) {
      this.q.rect(x, y, w, h);
    }
    roundRect(x, y, w, h, r) {
      this.q.roundRect(x, y, w, h, r);
    }
    arc(x, y, r, a, b, ccw) {
      this.q.arc(x, y, r, a, b, !!ccw);
    }
    clip() {
      this.q.clip();
    }
    createRadialGradient(x0, y0, r0, x1, y1, r1) {
      return { x0, y0, x1, y1, r1, s: [], addColorStop(t, c) {
        this.s.push(t, c);
      } };
    }
    fill() {
      const f = this.fillStyle;
      typeof f === "string" ? this.q.fill(f) : this.q.fillRadial(f.x0, f.y0, f.x1, f.y1, f.r1, f.s);
    }
    stroke() {
      this.q.stroke(this.strokeStyle, this.lineWidth);
    }
    fillRect(x, y, w, h) {
      this.q.fillRect(x, y, w, h, this.fillStyle);
    }
    strokeRect(x, y, w, h) {
      this.q.strokeRect(x, y, w, h, this.strokeStyle, this.lineWidth);
    }
    fillText(s, x, y, m) {
      this.q.text(String(s), x, y, m || 0, this.font, this.textAlign, this.fillStyle);
    }
  };
  Object.assign(Tezgah, { create: (cfg, out) => new Host(cfg, (c) => out.send(c)), pen: (q) => new Pen(q) });
})();
