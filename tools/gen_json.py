#!/usr/bin/env python3
"""OpParams / FeatureSearchOptions / Stock / MachineLimits için JSON okuma-yazma kodu üretir.
Kullanım: python3 tools/gen_json.py > src/ProjectJson.inc
Yeni alan eklenince yeniden çalıştırın (test, bilinmeyen alan tipini yakalar)."""
import re, sys

def fields(path, struct):
    src = open(path, encoding='utf-8').read()
    m = re.search(r'\nstruct %s \{\n' % struct, src)
    i = m.end(); depth = 1; body = []
    lines = src[i:].split('\n')
    for ln in lines:
        s = re.sub(r'//.*', '', ln).strip()
        if s.startswith('struct ') and s.endswith('};'):
            continue  # iç içe tek satır yapı (Fixture)
        if '{' in s and not s.endswith('};') and '(' not in s:
            depth += s.count('{') - s.count('}')
            continue
        if s.startswith('}'):
            depth -= 1
            if depth == 0: break
            continue
        if not s or '(' in s.split('=')[0] or not s.endswith(';'): continue
        if s.startswith(('static ', 'enum ', 'using ')): continue
        if struct == 'Stock' and re.search(r'\bbody(Name|Key)?;$', s): continue  # gerçek kütük ProjectIO.cpp'de ayrıca yazılır
        body.append(s[:-1])
    out = []
    for decl in body:
        mm = re.match(r'((?:const\s+)?[\w:<>]+(?:<[\w:]+>)?)\s+(.*)$', decl)
        typ, rest = mm.group(1), mm.group(2)
        # virgülle ayrılmış adlar (QStringLiteral içindeki virgüller yok)
        depthp = 0; cur = ''; parts = []
        for ch in rest:
            if ch in '({': depthp += 1
            if ch in ')}': depthp -= 1
            if ch == ',' and depthp == 0: parts.append(cur); cur = ''
            else: cur += ch
        parts.append(cur)
        for p in parts:
            name = p.split('=')[0].strip()
            out.append((typ, name))
    return out

def emit(struct, path, prefix, enums):
    fl = fields(path, struct)
    w = []; r = []
    for typ, n in fl:
        if typ in ('double', 'int', 'bool', 'float'):
            w.append(f'    o["{n}"] = {"double(v." + n + ")" if typ == "float" else "v." + n};')
            conv = {'double': 'toDouble', 'int': 'toInt', 'bool': 'toBool', 'float': 'toDouble'}[typ]
            r.append(f'    if (o.contains("{n}")) v.{n} = {"float(" if typ=="float" else ""}o["{n}"].{conv}(){")" if typ=="float" else ""};')
        elif typ == 'QString':
            w.append(f'    o["{n}"] = v.{n};')
            r.append(f'    if (o.contains("{n}")) v.{n} = o["{n}"].toString();')
        elif typ == 'QStringList':
            w.append(f'    o["{n}"] = QJsonArray::fromStringList(v.{n});')
            r.append(f'    if (o.contains("{n}")) {{ v.{n}.clear(); for (const auto &x : o["{n}"].toArray()) v.{n} << x.toString(); }}')
        elif typ == 'QVector3D':
            w.append(f'    o["{n}"] = QJsonArray{{v.{n}.x(), v.{n}.y(), v.{n}.z()}};')
            r.append(f'    if (o.contains("{n}")) {{ const auto a = o["{n}"].toArray(); v.{n} = QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble())); }}')
        elif typ == 'Bounds':
            w.append(f'    o["{n}"] = boundsJson(v.{n});')
            r.append(f'    if (o.contains("{n}")) v.{n} = boundsFrom(o["{n}"].toObject());')
        elif typ == 'std::vector<int>':
            w.append(f'    {{ QJsonArray a; for (int x : v.{n}) a.append(x); o["{n}"] = a; }}')
            r.append(f'    if (o.contains("{n}")) {{ v.{n}.clear(); for (const auto &x : o["{n}"].toArray()) v.{n}.push_back(x.toInt()); }}')
        elif typ == 'std::vector<Fixture>':
            w.append(f'    {{ QJsonArray a; for (const auto &f : v.{n}) a.append(QJsonArray{{f.x0, f.y0, f.x1, f.y1, f.top}}); o["{n}"] = a; }}')
            r.append(f'    if (o.contains("{n}")) {{ v.{n}.clear(); for (const auto &x : o["{n}"].toArray()) {{ const auto a = x.toArray(); OpParams::Fixture f; f.x0 = a[0].toDouble(); f.y0 = a[1].toDouble(); f.x1 = a[2].toDouble(); f.y1 = a[3].toDouble(); f.top = a[4].toDouble(); v.{n}.push_back(f); }} }}')
        elif typ in enums:
            w.append(f'    o["{n}"] = int(v.{n});')
            r.append(f'    if (o.contains("{n}")) v.{n} = static_cast<{typ}>(o["{n}"].toInt());')
        else:
            sys.exit(f'bilinmeyen tip: {struct}.{n}: {typ}')
    print(f'// ---- {struct} ({len(fl)} alan) — tools/gen_json.py ile üretildi, elle değiştirmeyin\n'
          f'QJsonObject {prefix}ToJson(const {struct} &v) {{\n    QJsonObject o;\n' + '\n'.join(w) + '\n    return o;\n}\n'
          f'void {prefix}FromJson(const QJsonObject &o, {struct} &v) {{\n' + '\n'.join(r) + '\n}\n'
          f'constexpr int k{prefix}FieldCount = {len(fl)};\n')

emit('OpParams', 'src/Operations.h', 'params', {'ContourSide', 'DrillCycle::Kind'})
emit('FeatureSearchOptions', 'src/Features.h', 'featOpts', set())
emit('Stock', 'src/Stock.h', 'stock', {'OriginMode'})
emit('MachineLimits', 'src/Stock.h', 'machine', set())
