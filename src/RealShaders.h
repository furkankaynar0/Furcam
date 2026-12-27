#pragma once
// Kaplamalı 3B görünüm: normal + pürüzlülük + renk haritaları, GGX metal, yumuşak gölge (PCSS), temas gölgesi (SSAO), ACES
static const char *kRealFs = R"(#version 330 core
in vec3 vNormal; in vec3 vWorldN; in vec3 vColor; in vec3 vWorld; in vec3 vShadow; in vec2 vNdc; in vec3 vLocal; in vec3 vLocalN;
uniform vec4 uClip; uniform int uClipOn;
uniform int uShadowOn; uniform sampler2DShadow uShadowMap; uniform sampler2D uShadowRaw; uniform vec3 uLightDir; uniform float uTexel; uniform float uSoft; uniform int uTaps;
uniform float uGlass; uniform float uFade;
uniform sampler2D uAo; uniform vec2 uScreen;
uniform sampler2DArray uMapC, uMapN;
uniform vec3 uEye; uniform vec3 uFront; uniform int uOrtho;
uniform vec3 uEnvMin, uEnvMax;
uniform mat3 uRot;               // parça -> dünya (doku parçayla birlikte döner)
uniform int uPart;               // 0 tezgah / takım, 1 freze kütüğü, 2 torna parçası, 3 model, 4 tel parçası
uniform vec3 uStockMin, uStockMax; uniform float uStockR;
out vec4 fragColor;
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
vec3 lin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
// Yumuşak gölge: gölgeyi yapan yüzeye uzaklık arttıkça kenar genişler
float shadow() {
    if (uShadowOn == 0) return 1.0;
    if (any(lessThan(vShadow, vec3(0.0))) || any(greaterThan(vShadow, vec3(1.0)))) return 1.0;
    float rot = 6.2831853 * fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    float z = vShadow.z - 0.0010, sum = 0.0, cnt = 0.0;
    for (int i = 0; i < 16; ++i) {
        float r = sqrt((float(i) + 0.5) / 16.0), a = float(i) * 2.39996 + rot;
        float d = texture(uShadowRaw, vShadow.xy + vec2(cos(a), sin(a)) * r * uTexel * 26.0).r;
        if (d < z) { sum += d; cnt += 1.0; }
    }
    if (cnt < 0.5) return 1.0;
    float w = clamp((z - sum / cnt) * uSoft, 1.3 * uTexel, 26.0 * uTexel), s = 0.0;
    for (int i = 0; i < uTaps; ++i) {
        float r = sqrt((float(i) + 0.5) / float(uTaps)), a = float(i) * 2.39996 + rot;
        s += texture(uShadowMap, vec3(vShadow.xy + vec2(cos(a), sin(a)) * r * w, z));
    }
    return s / float(uTaps);
}
float strip(float x, float c, float w, float s) { return smoothstep(c - w - s, c - w + s, x) * (1.0 - smoothstep(c + w - s, c + w + s, x)); }
// Stüdyo: koyu zemin, açık ufuk, tepede büyük yumuşak ışık kutusu, yanlarda dikey ışıklar (yansıma yalnız yöne bağlı)
uniform int uMirror; uniform float uFloorZ, uMirrorH;
float box(vec2 p, vec2 h, float s) { vec2 q = smoothstep(-h - s, -h + s, p) * (1.0 - smoothstep(h - s, h + s, p)); return q.x * q.y; }
vec3 cabin(vec3 o, vec3 d, float rough) {
    vec3 ext = uEnvMax - uEnvMin;
    d = normalize(d + (o - 0.5 * (uEnvMin + uEnvMax)) / ext * (uPart == 3 || uPart == 4 ? 1.5 : 0.9));
    float s = 0.05 + rough * 0.75, e = 1.0 / (1.0 + rough * 2.2);
    vec3 c = mix(vec3(0.115, 0.12, 0.13), vec3(0.50, 0.515, 0.535), smoothstep(-0.16 - s, 0.10 + s, d.z));
    c = mix(c, vec3(0.20, 0.21, 0.225), smoothstep(0.12 - s * 0.4, 0.62 + s, d.z));
    if (d.z > 0.0) {
        vec2 q = d.xy / (d.z + 0.25);
        if (uPart == 3 || uPart == 4) {  // bakışı izleyen çapraz ışık bandı: düz yüzeyde ışık geçişi
            q += uFront.xy * 1.35;
            c += vec3(1.0, 1.005, 1.015) * (0.95 * exp(-pow((q.x + q.y * 0.35 + 0.12) / (0.17 + s * 0.35), 2.0)) + 0.10);
        } else c += vec3(1.0, 1.005, 1.015) * box(q - vec2(-0.22, -0.12), vec2(0.42, 0.30), s) * 2.6 * e;
    }
    float az = atan(d.y, d.x), wz = smoothstep(-0.10 - s, 0.05 + s, d.z) * (1.0 - smoothstep(0.50 - s * 0.4, 0.72 + s, d.z));
    for (int i = 0; i < 3; ++i) {
        float a = i == 0 ? -2.55 : i == 1 ? -0.55 : 1.45;
        float da = abs(mod(az - a + 3.14159, 6.28318) - 3.14159);
        c += vec3(1.0, 1.0, 1.01) * (1.0 - smoothstep(0.20 - s * 0.5, 0.20 + s, da)) * wz * (i == 0 ? 1.5 : 0.95) * e;
    }
    return c;
}
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }

struct Surf { vec3 alb; float rough; vec3 n; float cav; };
// Üç yönden kaplama: UV gerekmez, her parçada çalışır
Surf tex3(int layer, float size, float bumpK, vec3 p, vec3 ln, mat3 rot) {
    bumpK *= layer == 3 ? 0.8 : layer == 2 || layer == 4 ? 0.6 : layer == 1 || layer == 8 ? 0.20 : layer == 0 || layer == 7 ? 0.14 : 0.35;
    vec3 w = pow(abs(ln), vec3(10.0)); w /= w.x + w.y + w.z;
    vec2 ux = p.yz / size, uy = p.xz / size, uz = p.xy / size;
    float l = float(layer);
    vec4 cx = texture(uMapC, vec3(ux, l)), cy = texture(uMapC, vec3(uy, l)), cz = texture(uMapC, vec3(uz, l));
    vec3 nx = texture(uMapN, vec3(ux, l)).xyz, ny = texture(uMapN, vec3(uy, l)).xyz, nz = texture(uMapN, vec3(uz, l)).xyz;
    vec4 c = cx * w.x + cy * w.y + cz * w.z;
    vec2 tx = (nx.xy * 2.0 - 1.0) * bumpK, ty = (ny.xy * 2.0 - 1.0) * bumpK, tz = (nz.xy * 2.0 - 1.0) * bumpK;
    vec3 n = normalize(ln + vec3(0.0, tx) * w.x + vec3(ty.x, 0.0, ty.y) * w.y + vec3(tz, 0.0) * w.z);
    Surf s; bool strong = layer == 3 || layer == 2 || layer == 4; s.alb = mix(vec3(1.0), c.rgb * 2.0, strong ? 0.75 : layer == 1 || layer == 8 ? 0.22 : layer == 6 ? 0.5 : 0.06); s.rough = strong ? c.a * 0.85 : c.a * 0.70; s.n = normalize(rot * n); s.cav = nx.z * w.x + ny.z * w.y + nz.z * w.z;
    if (layer == 0 || layer == 7) { s.alb = vec3(1.0); s.rough = 0.34; s.cav = 1.0; }  // boya: düz, saten
    return s;
}
void main() {
    if (uClipOn != 0 && dot(uClip.xyz, vWorld) > uClip.w) discard;
    if (uFade > 0.0 && hash(gl_FragCoord.xy) < uFade) discard;
    int kind = int(floor(vColor.r * 0.5 + 0.001));
    vec3 raw = vColor - vec3(float(kind) * 2.0, 0.0, 0.0);
    vec3 ln = normalize(vLocalN), gn = normalize(vWorldN);
    if (!gl_FrontFacing) { gn = -gn; ln = -ln; }
    if (uClipOn != 0 && !gl_FrontFacing) { fragColor = vec4(0.80, 0.36, 0.24, 1.0); return; }
    vec3 W = vWorld;
    vec3 V = uOrtho != 0 ? uFront : normalize(uEye - vWorld);
    if (uMirror != 0) { gn = -gn; gn.z = -gn.z; ln = -ln; V.z = -V.z; W.z = 2.0 * uFloorZ - W.z; }
    vec2 sc = gl_FragCoord.xy / uScreen, at = 1.0 / uScreen;
    float ao = 0.0;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) ao += texture(uAo, sc + (vec2(i, j) - 2.0) * at).r;
    ao /= 16.0;
    if (uMirror != 0) ao = 1.0;
    if (kind == 1 && raw.r > 1.2) { fragColor = vec4(1.0, 1.0, 0.99, 1.0); return; }
    if (kind == 4) {
        float f = 0.03 + 0.97 * pow(1.0 - max(dot(gn, V), 0.0), 4.0);
        vec3 c = cabin(W, reflect(-V, gn), 0.05) * f + vec3(0.50, 0.60, 0.64) * (0.45 + 0.35 * max(gn.z, 0.0));
        fragColor = vec4(pow(aces(c * 1.05), vec3(1.0 / 2.2)), clamp(0.42 + 0.55 * f, 0.0, 0.9));
        return;
    }
    float metal = 1.0, sat = max(raw.r, max(raw.g, raw.b)) - min(raw.r, min(raw.g, raw.b)), lum = dot(raw, vec3(0.333));
    vec3 base = lin(raw);
    Surf s;
    mat3 I = mat3(1.0);
    if (uPart > 0) {
        bool marked = sat > 0.2;   // seçim, sapma ve uyarı renkleri: renk olduğu gibi okunmalı
        if (marked) { s = tex3(0, 60.0, 0.25, vLocal, ln, I); metal = 0.0; s.alb = vec3(1.0); s.rough = 0.36; s.n = gn; base = pow(base, vec3(1.35)) * 0.66; }
        else if (uPart == 1) {
            bool isRaw = raw.g < 0.7;
            if (abs(gn.z) < 0.6) isRaw = W.x < uStockMin.x + 0.05 || W.x > uStockMax.x - 0.05 || W.y < uStockMin.y + 0.05 || W.y > uStockMax.y - 0.05;
            if (isRaw) { s = tex3(3, 130.0, 0.7, vLocal, ln, I); base = vec3(0.20, 0.198, 0.196); metal = 0.7; }
            else if (gn.z > 0.9) {
                bool top = W.z > uStockMax.z - 1.6;
                s = tex3(2, top ? 66.0 : 20.0, 0.55, vLocal, ln, I); base = vec3(0.585, 0.615, 0.645);
                // freze izinin yönü kaplamanın alfasında: ışık izin üstünde yelpaze gibi açılır
                float th = (texture(uMapN, vec3(vLocal.xy / (top ? 66.0 : 20.0), 2.0)).a - 0.5) * 3.14159;
                vec2 vh = normalize(V.xy + uLightDir.xy * 0.7 + 1e-4);
                base = min(base * (0.76 + 0.80 * pow(1.0 - abs(cos(th) * vh.x + sin(th) * vh.y), 2.0)), vec3(0.95));
            } else { s = tex3(8, 24.0, 0.45, vLocal, ln, I); base = vec3(0.57, 0.60, 0.63); }
        } else if (uPart == 2) {
            float r = length(W.yz);
            bool isRaw = r > uStockR - 0.3 && abs(gn.x) < 0.3;
            if (isRaw) { s = tex3(3, 120.0, 0.6, vec3(vLocal.x, atan(vLocal.y, vLocal.z) * uStockR, 0.0), vec3(0, 0, 1), I); s.n = normalize(gn + (s.n - vec3(0, 0, 1)) * 0.6); base = vec3(0.20, 0.198, 0.196); metal = 0.7; }
            else {
                bool face = abs(gn.x) > 0.7;
                s = tex3(4, 20.0, 1.0, vec3(face ? r : vLocal.x, atan(vLocal.y, vLocal.z) * 6.0, 0.0), vec3(0, 0, 1), I);
                vec3 ax = face ? vec3(0.0, W.yz / max(r, 1e-3)) : vec3(1, 0, 0);
                s.n = normalize(gn + ax * s.n.x * 0.42);
                base = vec3(0.585, 0.605, 0.63);
            }
        } else if (uPart == 4) {
            if (abs(gn.z) > 0.7) { s = tex3(1, 70.0, 0.6, vLocal, ln, I); base = vec3(0.585, 0.61, 0.64); s.rough = clamp(s.rough * 0.8, 0.17, 0.30); }
            else { s = tex3(6, 16.0, 0.8, vLocal, ln, I); base = vec3(0.46, 0.45, 0.435); }
        } else {
            s = tex3(abs(ln.z) > 0.9 ? 1 : 8, clamp(length(uEnvMax - uEnvMin) * 0.02, 12.0, 90.0), 0.45, vLocal, ln, I);
            base = vec3(0.60, 0.62, 0.645) * clamp(lum / 0.72, 0.55, 1.15); s.rough = clamp(s.rough * 0.8, 0.17, 0.30);
        }
    } else if (kind == 1) {
        bool sheet = lum > 0.62;
        s = tex3(sheet ? 7 : 0, sheet ? 420.0 : 95.0, sheet ? 0.7 : 0.55, vLocal, ln, uRot); metal = 0.0;
        if (sheet) base *= 0.86;
        base = mix(base, base * vec3(0.45, 0.42, 0.37), smoothstep(0.45, 0.95, 1.0 - ao) * 0.5);
    } else if (kind == 2) { s = tex3(5, 34.0, 0.7, vLocal, ln, uRot); metal = 0.0; }
    else if (kind == 3) { s = tex3(1, 110.0, 0.8, vLocal, ln, uRot); base = min(base * 0.80, vec3(0.50, 0.51, 0.525)); s.alb = mix(vec3(1.0), s.alb, 0.8); s.n = normalize(mix(gn, s.n, 0.2)); s.rough = 0.34; s.cav = 1.0; }
    else if (raw.r - raw.b > 0.3) { s = tex3(9, 12.0, 0.4, vLocal, ln, uRot); base *= 1.05; s.rough -= 0.16; }
    else if (lum < 0.5) s = tex3(9, 60.0, 0.8, vLocal, ln, uRot);
    else { s = tex3(1, 45.0, 0.55, vLocal, ln, uRot); s.rough = mix(s.rough, 0.27, 0.8); s.n = normalize(mix(gn, s.n, 0.3)); s.cav = 1.0; s.alb = mix(vec3(1.0), s.alb, 0.7); }
    vec3 alb = base * s.alb, n = s.n;
    float rough = clamp(s.rough, 0.08, 0.95);
    ao *= mix(1.0, s.cav, 0.35);
    vec3 F0 = mix(vec3(0.04), alb, metal), dif = alb * (1.0 - metal);
    float nv = clamp(dot(n, V), 0.02, 1.0), sh = (uMirror != 0 ? 1.0 : shadow()) * smoothstep(-0.02, 0.10, dot(gn, uLightDir));
    vec3 L = uLightDir, H = normalize(L + V);
    float nl = max(dot(n, L), 0.0), nh = max(dot(n, H), 0.0), a = rough * rough + 0.02, a2 = a * a;
    float D = a2 / (3.14159 * pow(nh * nh * (a2 - 1.0) + 1.0, 2.0)), kg = a * 0.5;
    float G = 0.25 / ((nl * (1.0 - kg) + kg) * (nv * (1.0 - kg) + kg));
    vec3 Fd = F0 + (1.0 - F0) * pow(1.0 - max(dot(H, V), 0.0), 5.0);
    vec3 c = vec3(1.0, 0.99, 0.975) * 2.2 * sh * nl * (dif / 3.14159 * 1.5 + Fd * min(D * G, 7.0));
    vec3 amb = mix(vec3(0.20, 0.205, 0.215), vec3(0.78, 0.80, 0.83), n.z * 0.5 + 0.5);
    c += dif * amb * mix(ao, 1.0, 0.1) * mix(0.66, 1.0, sh);
    vec3 r = reflect(-V, n);
    vec4 b4 = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(b4.x * b4.x, exp2(-9.28 * nv)) * b4.x + b4.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + b4.zw;
    vec3 env = cabin(W, r, rough);
    if (uPart > 0) env = max(env, vec3(uPart == 3 ? 0.10 : uPart == 2 ? 0.10 : 0.13) * (0.45 + 0.55 * ao));  // çevredeki açık renk sac ve tabla
    float so = clamp(pow(nv + ao, 1.0 + rough) - 1.0 + ao, 0.0, 1.0);
    c += env * (F0 * ab.x + ab.y) * so * mix(0.58, 1.0, sh);
    c += alb * metal * amb * 0.24 * ao * mix(0.7, 1.0, sh);
    c = pow(aces(c * 1.13), vec3(1.0 / 2.2));
    fragColor = vec4(uGlass > 0.0 ? mix(c, raw, 0.35) : c, uMirror != 0 ? 0.52 * pow(clamp(1.0 - (W.z - uFloorZ) / uMirrorH, 0.0, 1.0), 1.6) : 1.0 - uGlass);
})";

static const char *kQuadVs = R"(#version 330 core
out vec2 vUv;
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); vUv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); })";
// Temas gölgesi: derinlikten, iki ölçekte (vida dibi ve gövde arası)
static const char *kAoFs = R"(#version 330 core
in vec2 vUv;
uniform sampler2D uDepth; uniform mat4 uProj; uniform mat4 uInv; uniform float uRadius;
out vec4 o;
vec3 pos(vec2 uv) { vec4 p = uInv * vec4(uv * 2.0 - 1.0, texture(uDepth, uv).r * 2.0 - 1.0, 1.0); return p.xyz / p.w; }
void main() {
    if (texture(uDepth, vUv).r >= 1.0) { o = vec4(1.0); return; }
    vec3 p = pos(vUv);
    vec2 t = 1.0 / vec2(textureSize(uDepth, 0));
    vec3 a = pos(vUv + vec2(t.x, 0)) - p, b = p - pos(vUv - vec2(t.x, 0)), c = pos(vUv + vec2(0, t.y)) - p, d = p - pos(vUv - vec2(0, t.y));
    vec3 n = normalize(cross(abs(a.z) < abs(b.z) ? a : b, abs(c.z) < abs(d.z) ? c : d));
    ivec2 g = ivec2(gl_FragCoord.xy) & 3;
    float rot = float((g.x * 4 + g.y * 7 + g.x * g.y * 3) & 15) / 16.0 * 6.2831853;
    float occ = 0.0;
    float scale = uProj[1][1] * 0.5 / (uProj[2][3] < -0.5 ? -p.z : 1.0);
    vec2 asp = vec2(uProj[0][0] / uProj[1][1], 1.0);
    for (int pass = 0; pass < 2; ++pass) {
        float R = pass == 0 ? uRadius : uRadius * 0.22, s = 0.0;
        for (int i = 0; i < 10; ++i) {
            float k = (float(i) + 0.5 + rot / 6.2831853 * 0.5) / 10.0, an = rot + float(i) * 2.39996;
            vec3 q = pos(vUv + vec2(cos(an), sin(an)) * k * R * scale * asp) - p;
            float l2 = dot(q, q), v = dot(q, n);
            s += max(0.0, v - 0.0015 * -p.z - 0.02 * R) / (l2 + 0.02 * R * R) * R * max(0.0, 1.0 - l2 / (R * R)) ;
        }
        occ += s / 10.0 * (pass == 0 ? 1.5 : 1.2);
    }
    o = vec4(pow(clamp(1.0 - occ, 0.0, 1.0), 1.25));
})";
