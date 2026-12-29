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
            let z2 = cyc.R;
            while (z2 > cyc.Z + 1e-6) {
              const n = Math.max(cyc.Z, z2 - cyc.Q);
              if (z2 < cyc.R) mv(i, { Z: z2 + 0.5 }, { rapid: true });
              mv(i, { Z: n });
              mv(i, { Z: cyc.g === 83 ? cyc.R : n + 0.5 }, { rapid: true });
              z2 = n;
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
        let z2 = zmin;
        for (let k = 1; k < pts.length; k++) if (pts[k][0] >= X && pts[k - 1][0] < X + 1e-9 && pts[k][1] <= pts[k - 1][1] + 1e-6) {
          const [x0, z0] = pts[k - 1], [x1, z1] = pts[k];
          z2 = x1 - x0 > 1e-6 ? z0 + (z1 - z0) * (X - x0) / (x1 - x0) : z1;
          break;
        }
        mv(i, { X }, { rapid: true });
        if (z2 < s0.Z) mv(i, { Z: z2 });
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
      if (k === "mfr") {
        this.mfr = +v;
        return;
      }
      if (k === "ack") {
        if (!this.est) {
          this.alarm = this.msg = "";
          if (this.page === "alarm") this.page = "pos";
        }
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
        const [a, s] = this.jogging, v = (this.cfg.jog || 1500) / 60 * (a === "A" ? 0.5 : a === "U" || a === "V" ? 0.1 : 1) * Math.max(0.05, this.ovr / 100) * [1, 0.3, 0.1, 0.02][this.mfr || 0], o = __spreadValues({}, this.ax);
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
      return k === "mode" ? this.mode === v : k === "page" ? this.page === v : k === "start" ? this.run : k === "hold" ? this.hold : k === "single" || k === "opt" || k === "light" ? this[k] : k === "cool" ? v ? this.cool === (v === "1") && v === "1" : this.cool : k === "spin" ? this.spin === +v && this.spin !== 0 : k === "power" ? v === "on" && this.on : k === "estop" ? this.est : k === "fill" ? v === "1" ? !!this.fill : !this.fill : k === "thread" ? v === "1" && this.wire : k === "jog" ? this.jogging === v : k === "mfr" ? (this.mfr || 0) === +v : false;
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
    rc(c, 0, 0, W, H, "#3a3c3e");
    const q = FS(st);
    for (let i = 0; i < 12; i++) {
      const s = q[Math.floor((i - 1) / 2)];
      key(c, reg, st, W * (i / 12 + 0.012), H * 0.1, W * 0.058, H * 0.8, i === 0 ? "◄" : i === 11 ? "►" : " ", i % 11 && (s == null ? void 0 : s[1]) || none("Ekran tuşu"), "#232527");
    }
  };
  function mdiFanuc(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#2a2b2d");
    const b = "#0f1011", X = (x) => (x - 893) / 442 * W, Y = (y) => (y - 130) / 443 * H, kw = W * 0.07, kh = H * 0.07, k = (t, a, x, y, o = {}) => key(c, reg, st, X(x) - (o.w || 1) * kw / 2, Y(y) - kh / 2, kw * (o.w || 1), kh, t, a, o.bg || b, o);
    k("RESET", "reset", 950, 202, { bg: "#dcdad2" });
    k("ESC", "can", 950, 255);
    k("HELP", "", 950, 316);
    k("ABC\n/abc", none("Küçük harf"), 950, 375);
    k("SHIFT", none("SHIFT"), 950, 414);
    k("CTRL", "", 950, 466);
    k("ALT", "", 950, 504);
    [["POS", "page:pos"], ["PROG", "page:prog"], ["OFS\nSET", "page:offset"], ["MES\nSAGE", "page:alarm"], ["GRA\nPH", "page:graph"], ["S1", none("CUSTOM")], ["S2", none("SYSTEM")]].forEach(([t, a], i) => k(t, a, 1003 + i * 36.8, 207));
    k("▦", none("Menü"), 1286, 214);
    [["ONGP", "()EQ"], ["XZCY", "ABD?"], ["UWHV", "'J@_"], ["MSTL", "#=*+"], ["IKRF", "[]&%"]].forEach(([L, S], j) => [...L].forEach((q, i) => {
      const x = 1001 + i * 36.7, y = 259 + j * 39;
      k(q, "key:" + q, x, y);
      tx(c, S[i], X(x) - kw * 0.42, Y(y) - kh * 0.08, kh * 0.36, "#c9ced2", { f: SANS });
      reg(X(x) - kw / 2, Y(y) - kh / 2, kw * 0.4, kh * 0.45, "key:" + S[i]);
    }));
    k("~", "key:~", 1001, 452);
    k("$", "key:$", 1037, 452);
    k(" ", "key:SP", 1093, 452, { w: 2.05 });
    ["789", "456", "123", "-0."].forEach((r, j) => [...r].forEach((q, i) => k(q, "key:" + q, 1161 + i * 36, 262 + j * 39)));
    k("/", "key:/", 1161, 414);
    k("EOB", "key:;", 1197, 414);
    k("CAN", "can", 1233, 414);
    k("ALTER", "alter", 1285, 264);
    k("INSERT", "insert", 1285, 302);
    k("DELETE", "delete", 1285, 340);
    k("INPUT", "insert", 1285, 414);
    k("PAGE\n▲", "cur:-10", 1157, 466);
    k("PAGE\n▼", "cur:10", 1157, 504);
    k("TAB", "", 1104, 504);
    k("◄", "cur:-1", 1191, 485);
    k("▲", "cur:-1", 1226, 466);
    k("▼", "cur:1", 1226, 504);
    k("►", "cur:1", 1260, 485);
  }
  var ICO = {
    wave: [[0, 0.5, 0.15, 0.1, 0.3, 0.9, 0.45, 0.1, 0.6, 0.9, 0.75, 0.1, 0.9, 0.9, 1, 0.5]],
    box: [[0.1, 0, 0.7, 0, 1, 0.3, 1, 1, 0.1, 1, 0.1, 0], [0, 0.55, 0.6, 0.55, 0.45, 0.4], [0.6, 0.55, 0.45, 0.7]],
    wheel: [[0.5, 0, 0.85, 0.15, 1, 0.5, 0.85, 0.85, 0.5, 1, 0.15, 0.85, 0, 0.5, 0.15, 0.15, 0.5, 0], [0.5, 0.5, 0.5, 1], [0.5, 0.5, 0.1, 0.3], [0.5, 0.5, 0.9, 0.3]],
    chuck: [[0, 0.3, 0.4, 0.3, 0.4, 0.7, 0, 0.7], [0.4, 0.1, 0.65, 0.1, 0.65, 0.9, 0.4, 0.9, 0.4, 0.1], [0.65, 0.35, 1, 0.35], [0.65, 0.65, 1, 0.65]],
    tap: [[0, 0.35, 0.7, 0.35, 1, 0.6, 1, 1], [0, 0.7, 0.6, 0.7, 0.7, 1], [0.3, 0.35, 0.3, 0.05], [0.1, 0.05, 0.5, 0.05]],
    door: [[0, 0, 0.3, 0, 0.3, 1, 0, 1, 0, 0], [0.7, 0, 1, 0, 1, 1, 0.7, 1, 0.7, 0], [0.4, 0.5, 0.6, 0.5]],
    tail: [[0, 0.5, 0.25, 0.25, 0.6, 0.25, 0.6, 0.75, 0.25, 0.75, 0, 0.5], [0.6, 0.1, 1, 0.1, 1, 0.9, 0.6, 0.9]],
    step: [[0, 0.5, 0.8, 0.5, 0.6, 0.25], [0.8, 0.5, 0.6, 0.75], [1, 0, 1, 1]],
    lamp: [[0.3, 0.3, 0.7, 0.3, 0.7, 0.7, 0.3, 0.7, 0.3, 0.3], [0.5, 0, 0.5, 0.15], [0.5, 0.85, 0.5, 1], [0, 0.5, 0.15, 0.5], [0.85, 0.5, 1, 0.5]],
    conv: [[0, 0.3, 0.9, 0.3], [0, 0.7, 0.9, 0.7], [0.15, 0.1, 0.15, 0.3], [0.5, 0.1, 0.5, 0.3], [0.8, 0.1, 0.8, 0.3]],
    gun: [[0, 0.1, 0.8, 0.1, 1, 0.3, 0.8, 0.5, 0.4, 0.5, 0.5, 1, 0.25, 1, 0.15, 0.5, 0, 0.5, 0, 0.1]]
  };
  var icon = (c, n, x, y, s, col) => {
    c.strokeStyle = col;
    c.lineWidth = s * 0.1;
    for (const L of ICO[n] || []) {
      c.beginPath();
      for (let i = 0; i < L.length; i += 2) i ? c.lineTo(x + L[i] * s, y + L[i + 1] * s * 0.8) : c.moveTo(x + L[i] * s, y + L[i + 1] * s * 0.8);
      c.stroke();
    }
  };
  function whiteKnob(c, x, y, r, list, ang, title) {
    list.forEach((v, i) => {
      const q2 = (135 + i * 270 / (list.length - 1)) * Math.PI / 180, a = Math.cos(q2), b = Math.sin(q2);
      c.strokeStyle = "#cfd2d4";
      c.lineWidth = r * 0.035;
      c.beginPath();
      c.moveTo(x + a * r * 1.02, y + b * r * 1.02);
      c.lineTo(x + a * r * 1.14, y + b * r * 1.14);
      c.stroke();
      tx(c, String(v), x + a * r * 1.42, y + b * r * 1.36 + r * 0.08, r * 0.22, "#e6e8ea", { a: "center", f: SANS });
    });
    c.fillStyle = "#b9b2a4";
    c.beginPath();
    c.arc(x, y, r * 0.86, 0, 7);
    c.fill();
    for (let i = 0; i < 20; i++) {
      const q2 = i * Math.PI / 10;
      c.strokeStyle = i % 2 ? "#8d877b" : "#e6e0d4";
      c.lineWidth = r * 0.1;
      c.beginPath();
      c.moveTo(x + Math.cos(q2) * r * 0.6, y + Math.sin(q2) * r * 0.6);
      c.lineTo(x + Math.cos(q2) * r * 0.84, y + Math.sin(q2) * r * 0.84);
      c.stroke();
    }
    c.fillStyle = "#1a1b1c";
    c.beginPath();
    c.arc(x, y, r * 0.55, 0, 7);
    c.fill();
    const q = ang * Math.PI / 180;
    c.strokeStyle = "#fff";
    c.lineWidth = r * 0.1;
    c.beginPath();
    c.moveTo(x + Math.cos(q) * r * 0.55, y + Math.sin(q) * r * 0.55);
    c.lineTo(x + Math.cos(q) * r * 0.86, y + Math.sin(q) * r * 0.86);
    c.stroke();
    if (title) tx(c, title, x, y - r * 1.72, r * 0.3, "#e6e8ea", { a: "center", f: SANS, w: 700 });
  }
  var lit = (c, reg, st, x, y, w, h, t, a, col, fg = "#fff") => {
    rc(c, x - w / 2 - 2.2, y - h / 2 - 2.2, w + 4.4, h + 4.4, "#c9ccce");
    key(c, reg, st, x - w / 2, y - h / 2, w, h, t, a, col, { fg, r: 0.04 });
  };
  function opFanuc(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#25282d");
    const b = "#cfcbc0", kw = W * 0.044, kh = H * 0.069, k = (t, a, u, v, ic) => {
      const x = u * W - kw / 2, y = v * H - kh / 2;
      rc(c, x + kw * 0.1, y - kh * 0.24, kw * 0.8, kh * 0.1, st.led(a || "") ? "#ff4a30" : "#0d0e10");
      key(c, reg, st, x, y, kw, kh, " ", a || none(t || "Boş tuş"), b);
      if (ic) icon(c, ic, x + kw * 0.28, y + kh * 0.12, kw * 0.42, "#2a2c30");
      const L = t.split("\n"), n = L.length, fs = Math.min(ic ? kh * 0.3 : n > 1 ? kh * 0.27 : kh * 0.46, kw * 1.45 / Math.max(2, Math.max(...L.map((q) => q.length))));
      L.forEach((q, i) => tx(c, q, x + kw / 2, ic ? y + kh * 0.9 - (n - 1 - i) * fs : y + kh * 0.5 + fs * 0.36 + (i - (n - 1) / 2) * fs * 1.1, fs, "#232529", { a: "center", f: SANS, w: 700 }));
    };
    const U = [0.271, 0.329, 0.385, 0.441, 0.497];
    [["MEM", "mode:AUTO", "box"], ["EDIT", "mode:EDIT", "box"], ["MDI", "mode:MDI", "box"], ["RMT", "", "box"], ["HND", "", "wheel"]].forEach(([t, a, i], n) => k(t, a, U[n], 0.196, i));
    k("JOG", "mode:JOG", 0.549, 0.196, "wave");
    k("ZRN", "home", 0.603, 0.196, "wheel");
    k("CUSTOM", "", 0.676, 0.196, "box");
    k("−", none("Taret geri"), 0.746, 0.196);
    k("TURRET", "", 0.798, 0.196, "wheel");
    k("+", none("Taret ileri"), 0.85, 0.196);
    [["SBK", "single", "box"], ["OSP", "opt", "box"], ["BDT", "", "box"], ["DRN", "", "box"], ["AUTO\nPW OFF", ""]].forEach(([t, a, i], n) => k(t, a, U[n], 0.314, i));
    [["GUN", "", "gun"], ["ON", none("Konveyör"), "conv"], ["STOP", none("Konveyör"), "conv"], ["CLOSE", "door", "door"], ["OPEN", "door", "door"]].forEach(([t, a, i], n) => k(t, a, U[n], 0.407, i));
    [["ON", "cool:1", "tap"], ["OFF", "cool:0", "tap"], ["PSM", "", "wheel"], ["PST", "", "step"], ["PROG\nRESTART", ""]].forEach(([t, a, i], n) => k(t, a, U[n], 0.523, i));
    [["F0", none("Hızlı hareket F0"), "wave"], ["25%", none("Hızlı hareket %25"), "wave"], ["50%", none("Hızlı hareket %50"), "wave"], ["100%", none("Hızlı hareket %100"), "wave"], ["LIGHT", "light", "lamp"]].forEach(([t, a, i], n) => k(t, a, U[n], 0.614, i));
    [["X1", 0.357], ["X10", 0.412], ["X100", 0.466]].forEach(([t, u]) => k(t, none("El çarkı " + t), u, 0.722, "step"));
    k("+X", "jog:X+", 0.622, 0.338);
    k("", "", 0.674, 0.338);
    k("−Z", "jog:Z-", 0.57, 0.427);
    k("RPD", "", 0.622, 0.427, "wave");
    k("+Z", "jog:Z+", 0.674, 0.427);
    k("", "", 0.57, 0.516);
    k("−X", "jog:X-", 0.622, 0.516);
    k("+C", none("C ekseni"), 0.674, 0.516);
    k("", "", 0.57, 0.605);
    k("", "", 0.622, 0.605);
    k("−C", none("C ekseni"), 0.674, 0.605);
    k("MAIN", none("Ana iş mili"), 0.746, 0.31, "chuck");
    k("", "", 0.85, 0.31);
    k("C AXIS", none("C ekseni"), 0.746, 0.4, "chuck");
    k("ORT", "", 0.798, 0.4, "wheel");
    k("", "", 0.85, 0.4);
    k("CW", "spin:1", 0.746, 0.495, "chuck");
    k("STOP", "spin:0", 0.798, 0.495, "chuck");
    k("CCW", "spin:-1", 0.85, 0.495, "chuck");
    k("TS OUT", none("Punta"), 0.746, 0.61, "tail");
    k("TS IN", none("Punta"), 0.798, 0.61, "tail");
    k("TS INC", none("Punta"), 0.85, 0.61, "tail");
    rc(c, W * 0.272, H * 0.058, W * 0.17, H * 0.062, "#0c0d0f");
    ["X", "Z", "C", "ALM"].forEach((t, i) => tx(c, t, W * (0.293 + i * 0.042), H * 0.1, H * 0.026, i === 3 && st.alarm ? "#ff4a30" : i < 2 && !st.run && st.mode !== "EDIT" ? "#4a5a4a" : "#4a4d50", { a: "center", f: SANS, w: 700 }));
    rc(c, W * 0.53, H * 0.082, W * 0.145, H * 0.026, "#0c0d0f");
    const ld = st.cutting ? 0.35 : st.spin ? 0.08 : 0;
    rc(c, W * 0.53, H * 0.082, W * 0.145 * ld, H * 0.026, "#3fe05a");
    rc(c, W * 0.752, H * 0.05, W * 0.095, H * 0.066, "#0c0d0f");
    tx(c, String(st.T || 0).padStart(3, "0"), W * 0.8, H * 0.104, H * 0.062, st.on ? "#ff4a30" : "#2a1210", { a: "center", w: 700 });
    rc(c, W * 0.258, H * 0.69, W * 0.046, H * 0.098, "#0c0d0f");
    tx(c, String((st.T || 0) % 10), W * 0.281, H * 0.768, H * 0.085, st.on ? "#ff4a30" : "#2a1210", { a: "center" });
    lit(c, reg, st, W * 0.072, H * 0.43, W * 0.062, H * 0.082, "STAND-BY", none("Hazır"), st.on ? "#1fbf3a" : "#2c5a34", "#0a1a0c");
    lit(c, reg, st, W * 0.184, H * 0.43, W * 0.062, H * 0.082, "ALARM RST\nOT RES.", "ack", "#2f56b0");
    lit(c, reg, st, W * 0.93, H * 0.145, W * 0.05, H * 0.07, "I", "power:on", "#1a8f3a");
    lit(c, reg, st, W * 0.93, H * 0.31, W * 0.05, H * 0.07, "O", "power:off", "#a3182c");
    for (const [u, a, col, on, t] of [[0.08, "start", "#0f8a38", "#3dff70", "|"], [0.19, "hold", "#9a1420", "#ff4a50", "▽"]]) {
      const x = u * W, y = 0.875 * H, r = H * 0.052, dn = st.flash === a;
      c.fillStyle = "#b9bcbe";
      c.beginPath();
      c.arc(x, y, r * 1.18, 0, 7);
      c.fill();
      c.fillStyle = "#5a5d60";
      c.beginPath();
      c.arc(x, y, r * 1.05, 0, 7);
      c.fill();
      c.fillStyle = dn ? "#ffb45e" : st.led(a) ? on : col;
      c.beginPath();
      c.arc(x, y, r * 0.9, 0, 7);
      c.fill();
      c.strokeStyle = "rgba(0,0,0,.55)";
      c.lineWidth = r * 0.08;
      c.beginPath();
      c.arc(x, y, r * 0.48, 0, 7);
      c.stroke();
      tx(c, t, x, y + r * 0.2, r * 0.55, "#111", { a: "center", f: SANS, w: 700 });
      reg(x - r, y - r, 2 * r, 2 * r, a);
    }
    whiteKnob(c, W * 0.386, H * 0.885, H * 0.055, ["", "", ""], 250);
    const R = H * 0.068;
    whiteKnob(c, W * 0.602, H * 0.87, R, [0, 20, 40, 60, 80, 100, 120, 140, 160, 180, 200], 135 + st.ovr * 1.35, "İLERLEME %");
    reg(W * 0.602 - R * 1.6, H * 0.87 - R * 1.6, R * 1.6, R * 3.2, "ovr:-10");
    reg(W * 0.602, H * 0.87 - R * 1.6, R * 1.6, R * 3.2, "ovr:10");
    whiteKnob(c, W * 0.772, H * 0.87, R, [50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150], 270, "DEVİR %");
    reg(W * 0.772 - R, H * 0.87 - R, 2 * R, 2 * R, none("Devir ayarı"));
    tx(c, "SMEC", W * 0.925, H * 0.95, H * 0.07, "#eef0f2", { a: "center", f: SANS, w: 700 });
  }
  function keyM80(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#141518");
    const b = "#1d1f22", g = "#3b3e42", w = "#e9e7dc", V = (y) => (y - 375) / 440, X = (x, y) => {
      const v = V(y), l = 133 - 76 * v, r = 1378 + 102 * v;
      return (x - l) / (r - l) * W;
    }, kw = W * 0.0415, kh = H * 0.093;
    const k = (t, a, x, y, col = b, s = 1) => key(c, reg, st, X(x, y) - kw * s / 2, V(y) * H - kh / 2, kw * s, kh, t, a, col, { s: 0.52 });
    if (st.on) rc(c, X(210, 408), V(408) * H - 1, 5, 2, "#39ff4a");
    tx(c, "READY", X(232, 408), V(408) * H + 1.5, 4, "#8b8f94", { f: SANS });
    [["MONI\nTOR", "page:pos"], ["SET\nUP", "page:offset"], ["EDIT", "mode:EDIT"], ["DIAGN", "page:alarm"], ["MAINTE", none("MAINTE")], ["◄", "cur:-1"], ["►", "cur:1"], ["$↔$\nBACK", "page:prog"], ["SFP", ""], ["F0", "page:graph"]].forEach(([t, a], i) => k(t, a, 195 + i * 64.4, 445 - i * 0.6, g));
    [["LIST", "page:prog"], ["?", none("Yardım")], ["⤢", "page:graph"]].forEach(([t, a], i) => k(t, a, 1119 + i * 67, 427, g));
    [..."QWERTYUIOP"].forEach((q, i) => k(q, "key:" + q, 184 + i * 66, 508 - i, "TY".includes(q) ? w : b));
    [..."ASDFGHJKL"].forEach((q, i) => k(q, "key:" + q, 208 + i * 67.5, 565 - i, "SFG".includes(q) ? w : b));
    k("SHIFT", none("SHIFT"), 166, 625);
    [..."ZXCVBNM,"].forEach((q, i) => k(q, "key:" + q, 234 + i * 69, 623 - i, "ZXM".includes(q) ? w : b));
    ["(", ")", "[", "]", "#", "="].forEach((q, i) => k(q, "key:" + q, 295 + i * 70.5, 689 - i));
    k(";/EOB", "key:;", 784, 680);
    k("RESET", "reset", 146, 766, w);
    ["U1\nU5", "U2\nU6", "U3\nU7", "U4\nU8"].forEach((q, i) => k(q, none(q.slice(0, 2)), 289 + i * 71.5, 763 - i));
    ["789", "456", "123"].forEach((r, j) => [...r].forEach((q, i) => k(q, "key:" + q, 882 + j * 4 + i * 66, 435 + j * 53, w)));
    [["-", b], ["0", w], [".", b]].forEach(([q, l], i) => k(q, "key:" + q, 895 + i * 68, 597, l));
    ["+", "/", "*"].forEach((q, i) => k(q, "key:" + q, 900 + i * 69, 656));
    k("INPUT", "insert", 1050, 746, "#2f8f86");
    [["CTRL", none("CTRL")], ["ALTER", "alter"], ["ABC..", none("ABC")]].forEach(([t, a], i) => k(t, a, 1130 + i * 66, 482));
    [["INSERT", "insert"], ["C·B\nCAN", "can"], ["DELETE", "delete"]].forEach(([t, a], i) => k(t, a, 1146 + i * 69, 592));
    [["▲\nPAGE", "cur:-10"], ["|◄", "cur:-999"], ["▲", "cur:-1"], ["►|", "cur:999"]].forEach(([t, a], i) => k(t, a, 1161 + i * 69.5, 680));
    [["PAGE\n▼", "cur:10"], ["◄", "cur:-1"], ["▼", "cur:1"], ["►", "cur:1"]].forEach(([t, a], i) => k(t, a, 1169 + i * 70.5, 740));
  }
  var ivory = (c, x, y, r, ang) => {
    c.fillStyle = "rgba(0,0,0,.35)";
    c.beginPath();
    c.arc(x + r * 0.08, y + r * 0.12, r, 0, 7);
    c.fill();
    c.fillStyle = "#a9a594";
    c.beginPath();
    c.arc(x, y, r, 0, 7);
    c.fill();
    for (let i = 0; i < 24; i++) {
      const q2 = i * Math.PI / 12;
      c.strokeStyle = "#8b8776";
      c.lineWidth = r * 0.05;
      c.beginPath();
      c.moveTo(x + Math.cos(q2) * r * 0.86, y + Math.sin(q2) * r * 0.86);
      c.lineTo(x + Math.cos(q2) * r, y + Math.sin(q2) * r);
      c.stroke();
    }
    c.fillStyle = "#cbc8b8";
    c.beginPath();
    c.arc(x, y, r * 0.84, 0, 7);
    c.fill();
    const q = ang * Math.PI / 180, C = Math.cos(q), S = Math.sin(q);
    c.strokeStyle = "#1b1c1d";
    c.lineWidth = r * 0.09;
    c.beginPath();
    c.moveTo(x, y);
    c.lineTo(x + C * r * 0.74, y + S * r * 0.74);
    c.stroke();
    c.fillStyle = "#f4f3ea";
    c.beginPath();
    c.moveTo(x + C * r * 1.24, y + S * r * 1.24);
    c.lineTo(x + C * r * 0.98 - S * r * 0.16, y + S * r * 0.98 + C * r * 0.16);
    c.lineTo(x + C * r * 0.98 + S * r * 0.16, y + S * r * 0.98 - C * r * 0.16);
    c.fill();
  };
  var arrow = (c, x, y, s, g) => {
    const C = Math.cos(g), S = Math.sin(g), p = (u, v) => [x + (u * C - v * S) * s, y + (u * S + v * C) * s];
    c.strokeStyle = "#1d1f21";
    c.lineWidth = s * 0.22;
    c.beginPath();
    c.moveTo(...p(-1, 0));
    c.lineTo(...p(0.3, 0));
    c.stroke();
    c.fillStyle = "#1d1f21";
    c.beginPath();
    c.moveTo(...p(1, 0));
    c.lineTo(...p(0.15, 0.5));
    c.lineTo(...p(0.15, -0.5));
    c.fill();
  };
  function opM80(c, W, H, st, reg) {
    const X = (x) => (x - 110) / 1370 * W, Y = (y) => (y - 185) / 780 * H, F = "#191a1b", b = "#cfccbf", kw = W * 0.0405, kh = H * 0.054, T = (t, x, y, h, o = {}) => tx(c, t, X(x), Y(y), h, F, __spreadValues({ a: "center", f: SANS, w: 600 }, o));
    rc(c, 0, 0, W, H, "#6d665a");
    c.strokeStyle = "#1b1b1a";
    c.lineWidth = 0.8;
    c.strokeRect(1, 1, W - 2, H - 2);
    const k = (t, a, x, y, o = {}) => {
      a || (a = none(t.replace("\n", " ")));
      const px = X(x) - kw / 2, py = Y(y) - kh / 2, L = t.split("\n");
      c.fillStyle = st.led(a) ? "#39ff4a" : "#1c1d1e";
      c.beginPath();
      c.arc(X(x), py - H * 0.021, H * 75e-4, 0, 7);
      c.fill();
      key(c, reg, st, px, py, kw, kh, " ", a, b);
      const big = o.ar === void 0 && !o.ic, fs = Math.min(big ? kh * (L.length > 1 ? 0.36 : 0.52) : kh * 0.36, kw * 1.3 / Math.max(2, ...L.map((q) => q.length)));
      L.forEach((q, i) => tx(c, q, X(x), big ? Y(y) + fs * 0.36 + (i - (L.length - 1) / 2) * fs * 1.1 : py + kh * 0.37, fs, F, { a: "center", f: SANS, w: 700 }));
      if (o.ar !== void 0) arrow(c, X(x), py + kh * 0.7, kh * 0.24, o.ar * Math.PI / 180);
      if (o.ic) icon(c, o.ic, X(x) - kw * 0.17, py + kh * 0.5, kw * 0.34, "#2a2c30");
    };
    const R = [471, 554, 641], A = [212, 298, 384], B = [493, 579, 666, 751], C = [856, 943, 1028, 1115], D = [1225, 1312, 1400];
    [[["SBK", "single", "box"], ["OPT", "opt", "box"], ["DRN", "", "wave"]], [["BDT", "", "box"], ["ZLK", "", "box"], ["MST LK", "", "box"]], [["MLK", "", "box"], ["P.PRG", "", "box"], ["F1", ""]]].forEach((r, j) => r.forEach(([t, a, ic], i) => k(t, a, A[i], R[j], { ic })));
    [[["+4", none("+4 ekseni"), 45], ["+Z", "jog:Z+", -90], ["-Y", "jog:Y-", -45], ["+5", none("5. eksen")]], [["+X", "jog:X+", 180], ["RAPID", none("RAPID"), void 0, "wave"], ["-X", "jog:X-", 0], ["F2", ""]], [["+Y", "jog:Y+", 135], ["-Z", "jog:Z-", 90], ["-4", none("-4 ekseni"), 135], ["-5", none("5. eksen")]]].forEach((r, j) => r.forEach(([t, a, ar, ic], i) => k(t, a, B[i], R[j] - 3, { ar, ic })));
    [[["COOLANT", "cool", "tap"], ["WATER", "", "tap"], ["FLUSHING", "", "tap"], ["AIR BLOW", "", "gun"]], [["LUB", "", "gun"], ["A.P.OFF", "", "box"], ["CHIP CW", "", "conv"], ["CHIP CCW", "", "conv"]], [["SPD.CW", "spin:1", "chuck"], ["SPD.SP", "spin:0", "chuck"], ["SPD.CCW", "spin:-1", "chuck"], ["SPD.ORI", "", "chuck"]]].forEach((r, j) => r.forEach(([t, a, ic], i) => k(t, a, C[i], R[j] - 11, { ic })));
    [[["MAG CW", "", "wheel"], ["MAG JOG", "", "wheel"], ["MAG CCW", "", "wheel"]], [["HANDLE", "", "wheel"], ["Oil/Water\nSeparator", ""], ["F3", ""]], [["RESET", "reset", "box"], ["SHIFT", "", "step"], ["LIGHT", "light", "lamp"]]].forEach((r, j) => r.forEach(([t, a, ic], i) => k(t, a, D[i], R[j] - 17, { ic })));
    c.strokeStyle = F;
    c.lineWidth = 0.8;
    c.beginPath();
    c.roundRect(X(457), Y(255), X(783) - X(457), Y(377) - Y(255), 3);
    c.stroke();
    const led = (x, y, on, col) => {
      c.fillStyle = on ? col : "#17181a";
      c.beginPath();
      c.arc(X(x), Y(y), H * 85e-4, 0, 7);
      c.fill();
    }, home = (a) => {
      var _a, _b, _c;
      return st.on && Math.abs(((_a = st.ax[a]) != null ? _a : 1e9) - ((_c = (_b = st.cfg.home) == null ? void 0 : _b[a]) != null ? _c : 0)) < 0.01;
    };
    [["ALARM", st.alarm, "#ff3a2a"], ["LUB"], ["MAG"], ["NC", st.on && !st.alarm, "#39ff4a"], ["人"]].forEach(([t, on, col], i) => {
      led(484 + i * 67.5, 274, on, col);
      T(t, 484 + i * 67.5, 303, H * 0.019);
    });
    ["X", "Y", "Z", "4", "5"].forEach((t, i) => {
      const x = 484 + i * 67.5;
      led(x, 330, i < 3 && home(t), "#39ff4a");
      T(t, x - 9, 362, H * 0.024);
      c.strokeStyle = F;
      c.lineWidth = 0.7;
      c.beginPath();
      c.arc(X(x + 7), Y(355), H * 9e-3, 0, 7);
      c.stroke();
      rc(c, X(x + 7), Y(355) - H * 9e-3, H * 9e-3, H * 9e-3, F);
      rc(c, X(x + 7) - H * 9e-3, Y(355), H * 9e-3, H * 9e-3, F);
    });
    [["MAG.TOOL", st.T, 872], ["SPD.TOOL", st.T, 979], ["STATUS", st.alarm ? 99 : 0, 1087]].forEach(([t, v, x]) => {
      T(t, x, 268, H * 0.022);
      rc(c, X(x - 43), Y(280), X(86) - X(0), Y(62) - Y(0), "#131414");
      tx(c, "88", X(x), Y(332), H * 0.066, "#3a3c3b", { a: "center", w: 700 });
      if (st.on) tx(c, String(v % 100).padStart(2, "0"), X(x), Y(332), H * 0.066, "#ff4a34", { a: "center", w: 700 });
    });
    T("OFF", 1230, 219, H * 0.026);
    T("ON", 1366, 217, H * 0.026);
    T("CYCLE START", 224, 921, H * 0.024);
    T("CYCLE STOP", 364, 919, H * 0.024);
    const kr = H * 0.067, cy = 806, P = (x, d, r) => [X(x) + Math.cos(d * Math.PI / 180) * r, Y(cy) + Math.sin(d * Math.PI / 180) * r], lab = (t, x, d, r, h, a) => {
      const [u, v] = P(x, d, kr * r), on = a && st.led(a);
      tx(c, t, u, v + h * 0.36, h, on ? "#ffe9a0" : F, { a: "center", f: SANS, w: 700 });
    }, tick = (x, d) => {
      const p = P(x, d, kr * 1.1), q = P(x, d, kr * 1.28);
      c.strokeStyle = F;
      c.lineWidth = 0.5;
      c.beginPath();
      c.moveTo(...p);
      c.lineTo(...q);
      c.stroke();
    };
    const M = [["DNC", none("DNC"), 180], ["EDIT", "mode:EDIT", 212], ["MEM", "mode:AUTO", 240], ["MDI", "mode:MDI", 268], ["MPG", none("MPG"), 300], ["JOG", "mode:JOG", 330], ["ZRN", "home", 360]];
    let ma = 240;
    M.forEach(([t, a, d]) => {
      if (st.led(a) || a === "home" && st.mode === "REF") ma = d;
      tick(557, d);
      lab(t, 557, d, 1.72, H * 0.021, a);
      const [u, v] = P(557, d, kr * 1.6);
      reg(u - kr * 0.42, v - kr * 0.28, kr * 0.84, kr * 0.56, a);
    });
    ivory(c, X(557), Y(cy), kr, ma);
    T("MODE", 557, 917, H * 0.026);
    for (let v = 10; v <= 200; v += 10) {
      const d = 270 + (v - 100) * 1.4;
      tick(787, d);
      lab(String(v), 787, d, 1.52, H * 0.0165);
    }
    ivory(c, X(787), Y(cy), kr, 270 + (st.ovr - 100) * 1.4);
    reg(X(787) - kr * 1.6, Y(cy) - kr * 1.6, kr * 1.6, kr * 3.2, "ovr:-10");
    reg(X(787), Y(cy) - kr * 1.6, kr * 1.6, kr * 3.2, "ovr:10");
    T("FEEDING RATE", 787, 913, H * 0.026);
    [["F0", 215], ["25", 248], ["50", 284], ["100", 318]].forEach(([t, d]) => {
      tick(1007, d);
      lab(t, 1007, d, 1.52, H * 0.021);
    });
    ivory(c, X(1007), Y(cy), kr, 318);
    reg(X(1007) - kr, Y(cy) - kr, 2 * kr, 2 * kr, none("Hızlı hareket ayarı"));
    T("RAPID RATE", 1e3, 911, H * 0.026);
    for (let v = 50; v <= 120; v += 10) {
      const d = 270 + (v - 100) * 3;
      tick(1230, d);
      lab(String(v), 1230, d, 1.5, H * 0.02);
    }
    ivory(c, X(1230), Y(cy), kr, 270);
    reg(X(1230) - kr, Y(cy) - kr, 2 * kr, 2 * kr, none("Devir ayarı"));
    T("SPINDLE SPEED RATE", 1214, 909, H * 0.026);
    c.fillStyle = "#b9b9b4";
    c.beginPath();
    c.arc(X(1405), Y(792), H * 0.042, 0, 7);
    c.fill();
    c.fillStyle = "#17181a";
    c.beginPath();
    c.arc(X(1405), Y(792), H * 0.028, 0, 7);
    c.fill();
    c.beginPath();
    c.roundRect(X(1397), Y(765), X(16) - X(0), Y(75) - Y(0), 2);
    c.fill();
    reg(X(1375), Y(755), X(60) - X(0), Y(80) - Y(0), none("Program kilidi"));
    T("P.PROTECT", 1408, 905, H * 0.026);
  }
  function cutLen(st) {
    if (st.lenOf !== st.path) {
      let s = 0;
      st.lenOf = st.path;
      st.lens = [0];
      for (const q of st.path) {
        if (!q.rapid) s += Math.hypot(q.to.X - q.from.X, q.to.Y - q.from.Y);
        st.lens.push(s);
      }
    }
    const L = st.lens, all = L[L.length - 1], i = Math.max(0, Math.min(L.length - 2, st.i || 0)), a = L[i] || 0, b = L[i + 1] || a, done = Math.min(all, a + (b - a) * Math.min(1, st.d || 0));
    return { all, done, rest: Math.max(0, b - done) };
  }
  var hOf = (st) => {
    for (let i = Math.min(st.cur, st.lines.length - 1), n = 0; i >= 0 && n < 400; i--, n++) {
      const q = /H0*(\d+)\s*(?!\s*=)/.exec(st.lines[i]);
      if (q && !/=/.test(st.lines[i])) {
        const k = +q[1], d = st.lines.find((l) => new RegExp("^\\s*(?:N\\d+\\s*)?H0*" + k + "\\s*=").test(l));
        return ["H" + String(k).padStart(3, "0"), d ? Math.abs(parseFloat(d.split("=")[1])) || 0 : 0];
      }
    }
    return ["H000", 0];
  };
  var z = (v, n, d) => (v < 0 ? "-" : "") + Math.abs(v).toFixed(d).padStart(n + d + 1, "0");
  function scrLn2w(c, W, H, st, reg) {
    if (!st.on) return off(c, W, H);
    const R = W * 0.895, top = H * 0.345, C = "#35e6e6", G = "#3df03d", Y = "#ffe11a", w = "#f4f6f8", D = "#17181b", ed = edit(st), P = ed ? "edit" : st.page, f = H * 0.0255, box = (x0, y02, x1, y12, col = D) => rc(c, R * x0 + 0.6, top * y02 + 0.6, R * (x1 - x0) - 1.2, top * (y12 - y02) - 1.2, col), T = (s, x, y, col, o) => tx(c, s, R * x, top * y, f, col, o);
    rc(c, 0, 0, W, H, "#dcdee1");
    rc(c, 0, 0, R, top, "#eceef0");
    box(0, 0, 0.52, 0.1, "#0d1d5c");
    box(0.52, 0, 0.775, 0.1, "#0d1d5c");
    box(0.775, 0, 1, 0.1, "#0d1d5c");
    rc(c, 1, 1, R * 0.105, top * 0.085, st.alarm ? "#ff5a4a" : "#39e4ea");
    tx(c, st.alarm ? "Alarm" : { AUTO: "Run", JOG: "Manual", EDIT: "Edit", MDI: "MDI", REF: "Origin" }[st.mode], R * 0.053, top * 0.073, f * 0.95, "#0a4a5a", { a: "center", f: SANS });
    T(st.name, 0.115, 0.076, G);
    rc(c, R * 0.605, 1, R * 0.095, top * 0.085, "#5c6468");
    T("EXT Memory", 0.652, 0.074, C, { a: "center", f: SANS });
    box(0, 0.1, 0.313, 0.85);
    const ax = { X: G, Y: G, Z: Y, U: G, V: G };
    ["X", "Y", "Z", "U", "V"].forEach((a, i) => {
      const y = top * (0.225 + i * 0.143);
      tx(c, a, R * 0.012, y, top * 0.155, ax[a]);
      tx(c, num(a === "Z" ? 0 : st.prg(a), 4), R * 0.305, y, top * 0.155, ax[a], { a: "right" });
    });
    box(0.313, 0.1, 0.52, 0.5);
    T("W", 0.322, 0.225, Y, { w: 700 });
    tx(c, "0.0000", R * 0.51, top * 0.225, f * 1.3, Y, { a: "right" });
    box(0.313, 0.5, 0.52, 0.66);
    const t = /* @__PURE__ */ new Date(), p2 = (v) => String(v).padStart(2, "0");
    T("DATE", 0.32, 0.57, C, { m: R * 0.045 });
    T(`${t.getFullYear()}/${p2(t.getMonth() + 1)}/${p2(t.getDate())}`, 0.515, 0.57, w, { a: "right", m: R * 0.125 });
    T("TIME", 0.32, 0.64, C, { m: R * 0.045 });
    T(`${p2(t.getHours())}:${p2(t.getMinutes())}:${p2(t.getSeconds())}`, 0.515, 0.64, w, { a: "right" });
    box(0.313, 0.66, 0.52, 0.85, "#26282b");
    ["ALARM1", "ALARM2", "ALARM3", "ALARM4"].forEach((s, i) => T(s, 0.322 + i % 3 * 0.068, 0.74 + Math.floor(i / 3) * 0.08, st.alarm && !i ? "#ff5a4a" : "#6a6d70", { m: R * 0.062 }));
    box(0.52, 0.1, 0.775, 0.6);
    const [hn, hv] = hOf(st), rows = [["OFFSET", hn + " R", z(hv, 5, 4)], ["TAPER", "R", z(st.ax.U || st.ax.V ? Math.atan(Math.hypot(st.ax.U, st.ax.V) / 40) * 57.2958 : 0, 5, 4)], ["TBL-PROG", "", "+00000.0000"], ["TBL-NEXT", "", "+00000.0000"], ["ROTATION", "OFF", "ANGLE 0.0000"], ["LOOP", "1", "NEST   1"]];
    rows.forEach(([a, b, d], i) => {
      const y = 0.18 + i * 0.076;
      T(a, 0.527, y, C, { m: R * 0.075 });
      T(b, 0.668, y, w, { a: "right", m: R * 0.062 });
      T(d, 0.77, y, w, { a: "right", m: R * 0.098 });
    });
    box(0.52, 0.6, 0.775, 0.89, "#2b2d30");
    [["FLOAT"], ["ST"], ["HIPRS", st.cool], ["WATER", st.fill || st.cool], ["DRY"], ["SINGLE", st.single], ["SCALE"], ["GUIDE"], ["C.O"], [""], ["S LMT"], [""], [""], [""], [""], ["MAINT"]].forEach(([s, on], i) => {
      const x = 0.523 + i % 4 * 0.063, y = 0.605 + Math.floor(i / 4) * 0.07;
      if (on) rc(c, R * x, top * y, R * 0.061, top * 0.066, Y);
      T(s, x + 0.031, y + 0.056, on ? "#7a6a00" : "#777a7d", { a: "center", m: R * 0.056 });
    });
    box(0.52, 0.89, 0.775, 1);
    const q = cutLen(st);
    box(0.775, 0.1, 1, 0.6);
    [["SPEEDmm/min", num(st.run ? st.F : 0, 4)], ["TOTAL CUTTING", num(q.done, 4)], ["1REMAINING", num(q.rest, 4)], ["CUT TIME", hms(st.cyc).padStart(10, "0")]].forEach(([a, b], i) => {
      T(a, 0.781, 0.185 + i * 0.076, C, { m: R * 0.108 });
      T(b, 0.994, 0.185 + i * 0.076, w, { a: "right", m: R * 0.09 });
    });
    T("RESIST", 0.781, 0.55, C, { m: R * 0.06 });
    T("52000", 0.92, 0.55, w, { a: "right", m: R * 0.065 });
    T("Ωcm", 0.994, 0.55, C, { a: "right" });
    const V = st.cutting ? 48 + Math.sin(st.ver * 0.7) * 5 : 2, I = st.cutting ? 6 + Math.sin(st.ver * 0.9) : 0;
    [["VOL.", V.toFixed(0) + "V", "300V", V / 300, 0.6], ["ELE.", I.toFixed(1) + "A", "40.0A", I / 40, 0.8]].forEach(([a, b, d, k, y]) => {
      box(0.775, y, 1, y + 0.2);
      T(a, 0.782, y + 0.075, w);
      T(b, 0.9, y + 0.075, w, { a: "right" });
      T(d, 0.994, y + 0.075, w, { a: "right" });
      const x0 = R * 0.79, x1 = R * 0.985, yy = top * (y + 0.165);
      rc(c, x0, yy - top * 0.05, (x1 - x0) * k, top * 0.045, st.cutting ? Y : "#777");
      c.strokeStyle = w;
      c.lineWidth = 0.7;
      c.beginPath();
      c.moveTo(x0, yy);
      c.lineTo(x1, yy);
      for (let i = 0; i < 5; i++) {
        const x = x0 + (x1 - x0) * i / 4;
        c.moveTo(x, yy - top * 0.07);
        c.lineTo(x, yy);
      }
      c.stroke();
    });
    box(0, 0.85, 0.083, 1, "#0a0a0b");
    tx(c, st.alarm ? "A001" : st.run ? "R000" : "S000", R * 0.041, top * 0.965, top * 0.105, w, { a: "center", w: 700, m: R * 0.076 });
    box(0.083, 0.85, 0.52, 1, "#0a0a0b");
    const ms = st.alarm ? st.alarm + " " + help(st) : ed ? ">" + st.buf + "_" : st.msg || (st.run ? "İşleniyor" : st.hold ? "Bekletildi, ENT ile devam" : "Hazır");
    T(ms, 0.09, 0.945, st.alarm ? "#ff8a7a" : w, { m: R * 0.425 });
    const y0 = top, y1 = H * 0.945, h = y1 - y0, g = "#7f8386", win = (x, y, ww, hh, n) => {
      rc(c, x, y, ww, H * 0.034, "#d3d5d8");
      tx(c, "NC program", x + 3, y + H * 0.026, f * 0.95, "#7a93c8");
      rc(c, x, y + H * 0.034, ww, hh - H * 0.034, "#e9ebed");
      program(c, st, x, y + H * 0.036, ww, hh - H * 0.036, n, { txt: "#303338", hl: "#2f72d8", hlt: "#fff" }, 1);
    };
    if (P === "edit") {
      [["New", ""], ["Load", ""], ["Insert", "insert"], ["Replace", "alter"], ["Delete", "delete"]].forEach(([l, a], i) => {
        const x = R * (0.01 + i * 0.11);
        rc(c, x, y0 + 2, R * 0.104, H * 0.034, a ? "#1484d6" : "#aeb7bf");
        tx(c, l, x + R * 0.052, y0 + H * 0.031, f, "#fff", { a: "center", f: SANS });
        reg(x, y0, R * 0.104, H * 0.04, a || none(l));
      });
      tx(c, `Row ${st.cur + 1}`, R * 0.85, y0 + H * 0.031, f, "#234");
      win(2, y0 + H * 0.045, R - 4, h - H * 0.05, 14);
    } else if (P === "offset") {
      tx(c, "Condition", 6, y0 + H * 0.05, H * 0.036, "#123", { w: 700 });
      (st.cfg.tools || []).slice(0, 9).forEach((r, i) => tx(c, r[1], 6, y0 + H * (0.105 + i * 0.05), H * 0.031, "#234", { m: R - 12 }));
    } else if (P === "alarm") {
      tx(c, st.alarm || "Alarm yok", 6, y0 + H * 0.08, H * 0.045, st.alarm ? "#c01c1c" : "#234", { w: 700, m: R - 12 });
      if (st.alarm) tx(c, help(st), 6, y0 + H * 0.15, H * 0.035, "#234");
    } else {
      const full = P === "graph", gw = full ? R : R * 0.76;
      graph(c, st, 0, y0, gw, h, { path: g, rap: "#b4b8bb", done: "#2f72d8", tool: "#e02020" });
      c.strokeStyle = "#fff";
      c.lineWidth = 0.7;
      c.beginPath();
      c.moveTo(R * 0.06, y0 + h * 0.72);
      c.lineTo(R * 0.06, y0 + h * 0.82);
      c.stroke();
      c.strokeStyle = "#d04040";
      c.beginPath();
      c.moveTo(R * 0.06, y0 + h * 0.82);
      c.lineTo(R * 0.1, y0 + h * 0.82);
      c.stroke();
      if (!full) {
        const x = R * 0.775, k = q.all ? q.done / q.all : 0;
        T("0%", 0.775, 1 + 0.11, g);
        tx(c, "CUT PERCENT", R * 0.885, top * 1.11, f, g, { a: "center", m: R * 0.1 });
        tx(c, "100%", R * 0.99, top * 1.11, f, g, { a: "right", m: R * 0.04 });
        rc(c, x, top * 1.14, R * 0.215, top * 0.12, "#4a4f55");
        rc(c, x + 0.6, top * 1.14 + 0.6, R * 0.215 - 1.2, top * 0.12 - 1.2, "#fff");
        rc(c, x + 0.6, top * 1.14 + 0.6, (R * 0.215 - 1.2) * k, top * 0.12 - 1.2, "#5f8fdc");
        [["CUT PERIMETER", q.all], ["Cut Remain", q.all - q.done]].forEach(([a, v], i) => {
          tx(c, a, x, top * (1.36 + i * 0.12), f, g, { m: R * 0.115 });
          tx(c, z(v, 6, 4), R * 0.99, top * (1.36 + i * 0.12), f, "#7a8fd0", { a: "right", m: R * 0.1 });
        });
        win(R * 0.765, y0 + h * 0.57, R * 0.23, h * 0.42, 7);
      }
    }
    const sb = W - R, mh = H / 15;
    [["Help", "", "#e2e4e6"], ["Manual", "mode:JOG"], ["Edit", "mode:EDIT"], ["Run", "mode:AUTO"], ["Display", "page:graph"], ["Setting", "page:offset"], ["Manage", "page:alarm"], ["UTY", ""], null, ["NC Run", "page:prog", "#dfe2f4"], ["File", "", "#dfe2f4"], ["Port", "", "#dfe2f4"], ["Schedule", "", "#dfe2f4"], ["Remote\nRun", "", "#dfe2f4", 1], ["Cond\nC001", "page:offset", "#f4f8f6"]].forEach((r, i) => {
      const [l, a, bg, dim] = r || [""];
      const on = a && (a === "page:prog" ? !ed && (st.page === "prog" || st.page === "pos") : a !== "page:offset" || i === 5) && (a === "page:prog" || st.led(a));
      rc(c, R + 1, i * mh + 0.5, sb - 1, mh - 1, a && st.flash === a ? "#ffb45e" : on ? i === 9 ? "#5f8fdc" : i < 4 ? "#4be02a" : "#a8ec90" : bg || "#c9f2b4");
      if (!r) return;
      l.split("\n").forEach((s, k, A) => tx(c, s, R + sb / 2, (i + 0.62 + (k - (A.length - 1) / 2) * 0.4) * mh, H * 0.0265, dim ? "#9a9db0" : "#22303a", { a: "center", f: 'Georgia,"Liberation Serif",serif', m: sb - 3 }));
      reg(R, i * mh, sb, mh, a || none(l));
    });
    [["DRY", "0"], ["SINGLE", st.single ? "ON" : "OFF", "single"], ["NO MAN", "0"], ["SKIP", "OFF"], ["SCALE", "00001000", "", 1], ["MIRR.X", "OFF", "", 1], ["MIRR.Y", "OFF", "", 1], ["XY.CH", "OFF", "", 1], ["START", "G30", "", 1], ["Find", "", "", 1], null, ["GRAPH", P === "graph" ? "FULL" : "ON", P === "graph" ? "page:prog" : "page:graph"]].forEach((r, i) => {
      const x = i * R / 12, ww = R / 12;
      rc(c, x + 0.4, y1, ww - 0.8, H - y1, r && r[2] && st.flash === r[2] ? "#ffb45e" : "#f3f4f5");
      if (!r) return;
      const cl = r[3] ? "#a4a8ac" : "#3a3e42";
      tx(c, r[0], x + ww / 2, H * 0.967, H * 0.0205, cl, { a: "center", f: SANS, m: ww - 2 });
      tx(c, r[1], x + ww / 2, H * 0.993, H * 0.0205, cl, { a: "center", f: SANS, m: ww - 2 });
      reg(x, y1, ww, H - y1, r[2] || none(r[0]));
    });
  }
  function keyLn2w(c, W, H, st, reg) {
    const Y0 = "#d9cc9a", y = "#e0c878", d = "#645e52", l = "#cbbf95", X = (u) => (u - 25) / 1645 * W, V = (v) => (v - 128) / 560 * H;
    rc(c, 0, 0, W, H, "#d3c692");
    const L = X(480);
    rc(c, 0, 0, L, H, "#17171a");
    rc(c, X(170), 0, X(472) - X(170), H, "#38352f");
    rc(c, X(170), V(330), X(472) - X(170), V(470) - V(330), "#bdb48c");
    const k = (t, a, u0, u1, v0, v1, col = d, o = {}) => key(c, reg, st, X(u0), V(v0), X(u1) - X(u0), V(v1) - V(v0), t, a, col, o), RH = 68, r = (i) => 145 + i * RH;
    [["OFF", "reset", "#e0211c", 370], ["ACK", "ack", "#1f6fb0", 452], ["HALT", "hold", "#e0211c", 534], ["ENT", "start", "#18a83c", 616]].forEach(([t, a, col, v]) => k(t, a, 45, 150, v, v + 66, col, { fg: "#141414", led: 0 }));
    [["AWT", "I\nCUT", "thread:0", "II\nTHREAD", "thread:1"], ["TENSION", "OFF", none("Tel gerginliği"), "ON", none("Tel gerginliği")], ["WIRE", "STOP", none("Tel sürme"), "RUN", none("Tel sürme")], ["HIGH", "OFF", "cool:0", "ON", "cool:1"], ["LOW", "OFF", none("Alçak basınç"), "ON", none("Alçak basınç")], ["FILL", "OFF", "fill:0", "ON", "fill:1"], ["DRAIN", "OPEN", "fill:0", "CLOSE", "fill:1"], ["DOOR", "▽", "door", "△", "door"]].forEach(([t, a, x, b, q], i) => {
      const jet = i === 3 || i === 4, col = jet ? d : y, v = r(i);
      k(a, x, 190, 258, v, v + 58, col);
      k(b, q, 392, 460, v, v + 58, col, { led: 1 });
      tx(c, t, X(325), V(v + 38), H * 0.042, jet ? "#2e2c28" : "#d8d2bc", { a: "center", f: SANS });
    });
    const row = (list, u, v, w, g = 6) => list.forEach((q) => {
      if (q) {
        const s = q[3] || 1;
        k(q[0], q[1], u, u + w * s - g, v, v + 60, q[2] || d);
        u += w * s;
      } else u += w;
    });
    const F = ["page:pos", "page:prog", "page:graph", "page:offset", "page:alarm", "mode:AUTO", "mode:EDIT", "mode:MDI", "single", "opt", "light", "door"];
    row([["Esc", "can", l], ["Print\nScreen", "", l], ...F.map((a, i) => ["F" + (i + 1), a, i > 3 && i < 8 ? l : d])], 492, 145, 64);
    [["Home", "cur:-999", y], ["End", "cur:999", l], ["Page\nup", "cur:-10", l], ["Page\ndown", "cur:10", l]].forEach(([t, a, q], i) => k(t, a, 1398 + i * 63, 1455 + i * 63, 145, 203, q));
    const ch = (s) => [...s].map((q) => [q, "key:" + q]);
    row(ch("`1234567890-="), 492, 222, 64);
    k("BS", "can", 1324, 1385, 222, 282, y);
    k("Tab", "", 492, 549, 290, 350, l);
    row(ch("QWERTYUIOP[]"), 556, 290, 64);
    k("↵", "insert", 1330, 1385, 290, 418, l);
    k("Caps\nLock", "", 492, 549, 358, 418, l);
    row(ch("ASDFGHJKL;"), 590, 358, 64);
    k("Shift", none("SHIFT"), 492, 612, 426, 486, l);
    row(ch("ZXCVBNM,./"), 620, 426, 64);
    k("↑", "cur:-1", 1264, 1322, 426, 486, l);
    k("Shift", none("SHIFT"), 1328, 1385, 426, 486, l);
    k("Ctrl", "", 492, 549, 494, 554, l);
    k(" ", "", 556, 612, 494, 554, l);
    k("Alt", "", 620, 676, 494, 554, l);
    k("'", "key:'", 684, 740, 494, 554);
    k("Space", "key:SP", 748, 1130, 494, 554);
    k("\\", "key:\\", 1138, 1194, 494, 554);
    k("←", "ovr:-10", 1201, 1258, 494, 554, l);
    k("↓", "cur:1", 1264, 1322, 494, 554, l);
    k("→", "ovr:10", 1328, 1385, 494, 554, l);
    [["Del", "delete", l], ["/", "key:/", l], ["*", "key:*", l], ["Ins", "insert", l], ["7", "key:7"], ["8", "key:8"], ["9", "key:9"], ["-", "key:-", y], ["4", "key:4"], ["5", "key:5"], ["6", "key:6"], ["+", "key:+", l], ["1", "key:1"], ["2", "key:2"], ["3", "key:3"]].forEach(([t, a, q], i) => {
      const u = 1398 + i % 4 * 63, v = 222 + Math.floor(i / 4) * 68;
      k(t, a, u, u + 57, v, v + 60, q || d);
    });
    k("↵", "insert", 1587, 1644, 426, 554, y);
    k("0", "key:0", 1398, 1518, 494, 554);
    k(".", "key:.", 1524, 1581, 494, 554);
  }
  var padSodick = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#1f2022");
    const b = "#ddd8c2", kw = W / 4.5, kh = H / 4.55;
    [[["GUIDE", "CLOSE", none("Kılavuz")], ["", "OPEN", none("Kılavuz")], ["AWT", "I\nCUT", "thread:0"], ["", "II\nTHREAD", "thread:1"]], [["AWT WATER", "OFF", none("AWT suyu")], ["", "ON", none("AWT suyu")], ["TENSION", "OFF", none("Tel gerginliği")], ["", "ON", none("Tel gerginliği")]], [["AWT PIPE", "AIR", none("AWT borusu")], ["", " ", none("Boş tuş")], ["WIRE", "STOP", none("Tel sürme")], ["", "RUN", none("Tel sürme")]], [["AWT PIPE", "FREE", none("AWT borusu")], ["", " ", none("Boş tuş")], ["", " ", none("Boş tuş")], ["", " ", none("Boş tuş")]]].forEach((R, j) => R.forEach(([g, t, a], i) => {
      const x = W * 0.035 + i * kw * 1.03 + (i > 1 ? W * 0.03 : 0), y = H * 0.05 + j * kh * 1.08;
      rc(c, x, y - H * 0.035, kw, H * 0.05, "#b9b294");
      if (g) tx(c, g, x + 1, y + H * 6e-3, H * 0.038, "#333", { f: SANS, m: i % 2 ? kw : kw * 1.9 });
      key(c, reg, st, x + kw * 0.04, y + H * 0.02, kw * 0.9, kh * 0.78, t, a, b, { led: i % 2 });
    }));
  };
  var remSodick = (c, W, H, st, reg) => {
    rc(c, 0, 0, W, H, "#2a2b2d");
    const b = "#e6e2d2", y = "#e8cf86", g = "#a9a496", kw = W / 4, kh = H / 8.1, k = (t, a, i, j, col, s = 1, o = {}) => key(c, reg, st, i * kw + 1, j * kh + 1.4, kw * s - 2, kh - 2.8, t, a, col, o);
    for (let i = 0; i < 4; i++) {
      k("A" + i, none("A" + i), i, 0, b);
      k("MFR\n" + i, "mfr:" + i, i, 1, y, 1, { led: 1 });
    }
    [["OFF", "reset", "#e0302c"], ["ACK", "ack", "#1f6fc0"], ["HALT", "hold", "#d8242a"], ["ENT", "start", "#17b050"]].forEach(([t, a, col], i) => k(t, a, 0, 2 + i, col, 1.7, { fg: i < 1 || i === 2 ? "#141414" : "#fff" }));
    k("SHIFT", none("SHIFT"), 0, 6, b, 1.2);
    k("ST", none("ST"), 0, 7, b, 1);
    k("UV", none("UV"), 1, 7, g);
    k(" ", "", 2, 7, g);
    k(" ", "", 3, 7, g);
    ["X", "Y", "Z", "U", "V", "W"].forEach((a, i) => ["-", "+"].forEach((q, n) => k(a + q, a === "Z" || a === "W" ? none(a + " ekseni") : `jog:${a}${q}`, 2 + n, 2 + i * 0.83, i < 3 ? y : g)));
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
    rc(c, 0, 0, W, H, "#e4e0d6");
    const g = "#7d7f82", p = "#c3c1bd", u = W * 0.092, x = (i) => W * (0.07 + i * 0.092);
    for (let i = 0; i < 9; i++) key(c, reg, st, x(i), H * 0.08, u * 0.56, H * 0.22, String(i + 1), FXS[i], g, { fg: "#26282b" });
    [["WORK\nPIECE\nSET UP", "page:pos"], ["MACHIN\nING\nDATA", "page:offset"], ["PROGRAM\nEDIT", "mode:EDIT"], ["F M", none("F M")], ["PROGRAM\nCHECK", "page:graph"], ["MONITOR", "page:prog"], ["USER\nSWITCH", none("USER SWITCH")], ["MAINTE\nNANCE", "page:alarm"], ["GUI\nDANCE", none("GUIDANCE")]].forEach(([t, a], i) => {
      rc(c, x(i) - 1, H * 0.42, u * 0.64, H * 0.5, "#aeadaa");
      c.fillStyle = st.led(a) ? "#39ff4a" : "#26282a";
      c.beginPath();
      c.arc(x(i) + u * 0.3, H * 0.5, H * 0.026, 0, 7);
      c.fill();
      key(c, reg, st, x(i), H * 0.57, u * 0.58, H * 0.33, t, a, p);
    });
    key(c, reg, st, W * 0.915, H * 0.1, u * 0.56, H * 0.2, "BACK", "cur:-1", p);
    key(c, reg, st, W * 0.915, H * 0.5, u * 0.56, H * 0.2, "NEXT", "cur:1", p);
  }
  function keyFx(c, W, H, st, reg) {
    rc(c, 0, 0, W, H, "#e6dfd4");
    const g = "#6f7173", p = "#bdbbb8", o = { led: 1 }, u = W / 5.05, k = (t, a, i, y, col, l = 0, h = 0.056) => key(c, reg, st, W * 0.03 + i * u, H * (y - h / 2), u * 0.84, H * h, t, a, col, l ? o : {}), T = [0.055, 0.125, 0.195, 0.262];
    k("RESET", "reset", 0, T[0], "#2c4064");
    [["AF\nINSERT", "thread:1"], ["F.HIGH\nF.LOW", ""], ["FLUID\nON", "cool"]].forEach(([t, a], i) => k(t, a, i + 1, T[0], p, 1));
    [["CONTACT", "#334"], ["ALARM", st.alarm ? "#e02020" : "#334"]].forEach(([t, q], i) => {
      c.fillStyle = q;
      c.beginPath();
      c.arc(W * 0.83, H * (0.041 + i * 0.022), W * 9e-3, 0, 7);
      c.fill();
      tx(c, t, W * 0.845, H * (0.046 + i * 0.022), H * 0.0125, "#334", { f: SANS, m: W * 0.14 });
    });
    [["AF\nCUT", "thread:0"], ["RAPID\nFILL", "fill:1"], ["WIRE\nFEED", ""], ["KEY\nLOCK", ""]].forEach(([t, a], i) => k(t, a, i + 1, T[1], p, 1));
    k("▲", "ovr:10", 0, T[2], p);
    [["ADAPTIVE\nCONTROL", ""], ["DRAIN", "fill:0"], ["SINGLE\nBLOCK", "single"], ["MANUAL\nAUTO", st.mode === "JOG" ? "mode:AUTO" : "mode:JOG"]].forEach(([t, a], i) => k(t, a, i + 1, T[2], p, 1));
    k("▼", "ovr:-10", 0, T[3], p);
    k("AUTO\nRETURN", "home", 1, T[3], p, 1);
    k("OPTIONAL\nSTOP", "opt", 2, T[3], p, 1);
    k("START", "start", 3, T[3], "#2f9a50", 1);
    k("STOP", "hold", 4, T[3], "#d8424e", 1);
    [..."ABCDEFGHIJKLMNOPQRSTUVW[]XYZ#/"].forEach((q, i) => k(q, "key:" + q, i % 5, 0.346 + Math.floor(i / 5) * 0.0605, i > 22 && i % 5 > 2 ? "#c9c6c2" : g, 0, 0.047));
    [["(", 3, 4], [")", 4, 4], [",", 3, 5], ["*", 4, 5]].forEach(([q, i, j]) => {
      const x = W * 0.03 + i * u, y = H * (0.346 + j * 0.0605);
      tx(c, q, x + u * 0.68, y + H * 0.018, H * 0.02, "#23262a", { a: "center", f: SANS, w: 700 });
      reg(x + u * 0.45, y, u * 0.4, H * 0.024, "key:" + q);
    });
    const m = W / 6.15, n = (t, a, i, j, q = {}) => {
      const r = q.round, w = m * (q.s || 1) * 0.84, h = H * 0.044;
      key(c, reg, st, W * 0.03 + i * m + (r ? w * 0.06 : 0), H * (0.735 + j * 0.055) - h / 2, r ? w * 0.88 : w, h, t, a, q.bg || p, { r: r ? 0.48 : 0.13, led: q.led });
    };
    n("INSERT", "insert", 0, 0);
    n("DELETE", "delete", 1, 0);
    n("«", "cur:-10", 0, 1);
    n("»", "cur:10", 1, 1);
    n("↑", "cur:-1", 0.5, 2, { round: 1 });
    n("←", "ovr:-10", 0, 3, { round: 1 });
    n("→", "ovr:10", 1, 3, { round: 1 });
    n("↓", "cur:1", 0.5, 4, { round: 1 });
    ["789", "456", "123"].forEach((R, j) => [...R].forEach((q, i) => n(q, "key:" + q, 2 + i, j, { round: 1 })));
    n("-", "key:-", 2, 3);
    n("0", "key:0", 3, 3, { round: 1 });
    n(".", "key:.", 4, 3);
    n("+", "key:+", 2, 4);
    n("=", "key:=", 3, 4);
    n("SHIFT", none("SHIFT"), 5, 0, { led: 1 });
    n("C.B", "can", 5, 1);
    n("CANCEL", "can", 5, 2);
    n("EOB", "key:;", 5, 3);
    n("INPUT", "insert", 4, 4, { s: 2.1, bg: "#2f9a50" });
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
  var Panel = { scrM80, scrFanuc, softFanuc, mdiFanuc, opFanuc, keyM80, opM80, scrLn2w, keyLn2w, padSodick, remSodick, scrFx, fnFx, keyFx, handFx };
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
      return [this.flash, this.mode, this.page, this.run, this.hold, this.single, this.opt, this.light, this.cool, this.spin, this.wire, this.jogging, this.alarm, this.on, this.ovr, this.T, this.fill, this.mfr, this.cutting].join();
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
