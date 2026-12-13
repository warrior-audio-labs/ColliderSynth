#!/usr/bin/env python3
"""Convert Ambika goldencard .PRO programs to Collider Synth factory presets.

Parses all 486 .PRO files under reference/ambika (RIFF MBKS container:
name chunk + obj chunks holding the 112-byte Patch and the 84-byte
PartData after a 4-byte header), maps fields to Collider Synth
parameters/data with the same rules as AmbikaPresetLoader.hpp +
ColliderSynth::applyAmbikaSettings, validates every field, and writes:
  - presets/ColliderSynth/<bank>/<Name>.vcvpreset (curated 64-file
    evenly spaced selection across the sorted 486-file list)
  - Operation Sparkel / Operation Sparkel 2 recreation presets (design SS14)
  - tools/preset_manifest.json (conversion + validation report)
Build-time only; generated presets ship in the plugin package.
"""
import json
import math
import pathlib
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
REPO = ROOT / "reference" / "ambika"
OUTDIR = ROOT / "presets" / "ColliderSynth"
MANIFEST = ROOT / "tools" / "preset_manifest.json"
TARGET_COUNT = 64


def clamp(v, lo, hi):
    return lo if v < lo else (hi if v > hi else v)


def remap_source(fw):
    if fw >= 14:
        return clamp(fw - 3, 0, 27)
    if fw in (11, 12, 13):
        return 22  # Constant 128 fallback (sequencer sources removed)
    return clamp(fw, 0, 27)


def env_sec(byte):
    return 0.001 * (66000.0 ** (byte / 127.0))


def parse_pro(data):
    if len(data) != 256 or data[:4] != b"RIFF" or data[8:12] != b"MBKS":
        return None
    name = ""
    objs = []
    pos = 12
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        cs = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        payload = data[pos + 8:pos + 8 + cs]
        if len(payload) < cs:
            return None
        if cid == b"name":
            name = payload[:16].decode("ascii", "replace").strip().rstrip("\x00").strip()
        elif cid == b"obj ":
            objs.append(payload)
        pos += 8 + cs + (cs & 1)
    if len(objs) != 2 or len(objs[0]) < 116 or len(objs[1]) < 88:
        return None
    return name, objs[0][4:4 + 112], objs[1][4:4 + 84]


def validate(patch, part):
    errs = []
    if patch[0] > 37 or patch[4] > 37:
        errs.append("osc shape out of range")
    if patch[9] > 5:
        errs.append("crossmod op out of range")
    if patch[11] > 10:
        errs.append("sub shape out of range")
    for i in range(14):
        if patch[50 + i * 3] > 30:
            errs.append(f"mod {i} source out of range")
        if patch[50 + i * 3 + 1] > 18:
            errs.append(f"mod {i} destination out of range")
    for i in range(4):
        if patch[92 + i * 3] > 30 or patch[92 + i * 3 + 1] > 30:
            errs.append(f"modifier {i} source out of range")
        if patch[92 + i * 3 + 2] > 10:
            errs.append(f"modifier {i} op out of range")
    if not (-5 <= struct.unpack("<b", bytes([part[1]]))[0] <= 5):
        errs.append("part octave out of clone range")
    return errs


def i8(b):
    return struct.unpack("<b", bytes([b]))[0]


def convert(patch, part):
    """Return (params list of 48, data dict) mirroring applyAmbikaSettings."""
    p = [0.0] * 48

    def osc(base, o):
        p[base + 0] = float(clamp(patch[o * 4 + 0], 0, 37))
        p[base + 1] = clamp(patch[o * 4 + 1] / 127.0, 0, 1)
        p[base + 2] = clamp(float(i8(patch[o * 4 + 2])), -36, 36)
        p[base + 3] = clamp(i8(patch[o * 4 + 3]) * 100.0 / 128.0, -50, 50)

    osc(0, 0)
    osc(4, 1)
    p[8] = clamp((patch[8] - 63.5) / 63.5, -1, 1)
    p[9] = float(clamp(patch[9], 0, 5))
    p[10] = clamp(patch[10] / 127.0, 0, 1)
    p[11] = float(clamp(patch[11], 0, 10))
    p[12] = clamp(patch[12] / 127.0, 0, 1)
    p[13] = clamp(patch[13] / 127.0, 0, 1)
    p[14] = clamp(patch[14] / 127.0, 0, 1)
    p[15] = clamp(patch[15] / 127.0, 0, 1)
    cut1, res1, mode1 = patch[16], patch[17], patch[18]
    cut2, res2, mode2 = patch[19], patch[20], patch[21]
    second_differs = (cut2, res2, mode2) != (cut1, res1, mode1)
    if second_differs:
        p[16] = 2.0
        p[17] = clamp(cut2 / 127.0, 0, 1)
        p[18] = clamp(res2 / 127.0, 0, 1)
        p[19] = float(clamp(mode2, 0, 3))
    else:
        p[16] = 0.0
        p[17] = clamp(cut1 / 127.0, 0, 1)
        p[18] = clamp(res1 / 127.0, 0, 1)
        p[19] = float(clamp(mode1, 0, 3))
    p[20] = clamp(i8(patch[22]) / 63.0, -1, 1)
    p[21] = clamp(i8(patch[23]) / 63.0, -1, 1)

    gens = []
    for i in range(3):
        e = patch[24 + i * 8:24 + i * 8 + 8]
        rate = e[5]
        if rate < 15:
            rate_mode, division, rate_norm = 1, clamp(rate, 0, 14), clamp(rate, 0, 14) / 14.0
        else:
            rate_mode, division, rate_norm = 0, 4, clamp((rate - 15) / 127.0, 0, 1)
        gens.append({
            "a": env_sec(e[0]), "d": env_sec(e[1]), "s": e[2] / 127.0, "r": env_sec(e[3]),
            "rn": rate_norm, "wf": clamp(e[4], 0, 19), "tm": clamp(e[7], 0, 2),
            "rm": rate_mode, "dv": division,
        })
    for i in range(3):
        e = patch[24 + i * 8:24 + i * 8 + 8]
        rate = e[5]
        if rate < 15:
            rate_mode, division, rate_norm = 1, clamp(rate, 0, 14), clamp(rate, 0, 14) / 14.0
        else:
            rate_mode, division, rate_norm = 0, 4, clamp((rate - 15) / 127.0, 0, 1)
        gens.append({
            "a": env_sec(e[0]), "d": env_sec(e[1]), "s": e[2] / 127.0, "r": env_sec(e[3]),
            "rn": rate_norm, "wf": clamp(e[4], 0, 19), "tm": clamp(e[7], 0, 2),
            "rm": rate_mode, "dv": division,
        })
    gens.append({
        "a": 0.001, "d": 0.0329, "s": 0.0, "r": 0.0329,
        "rn": clamp(patch[49] / 127.0, 0, 1), "wf": clamp(patch[48], 0, 19),
        "tm": 0, "rm": 0, "dv": 4,
    })

    slots = []
    for i in range(14):
        fw_src, dst, amt = patch[50 + i * 3], patch[51 + i * 3], i8(patch[52 + i * 3])
        if fw_src in (11, 12) and dst == 12:
            src = 17
        else:
            src = remap_source(fw_src)
        slots.append({"src": src, "dst": clamp(dst, 0, 18), "amt": clamp(amt, -64, 63)})
    mods = []
    for i in range(4):
        mods.append({
            "in1": remap_source(patch[92 + i * 3]),
            "in2": remap_source(patch[93 + i * 3]),
            "op": clamp(patch[94 + i * 3], 0, 10),
        })

    # Editor params mirror generator 0 / slot 0 / modifier 0 (fresh-module sync state).
    p[22] = 0.0
    # attack/decay/release editor norms are byte/127 by construction of env_sec.
    e0 = patch[24:32]
    p[23] = e0[0] / 127.0
    p[24] = e0[1] / 127.0
    p[25] = e0[2] / 127.0
    p[26] = e0[3] / 127.0
    p[27] = gens[0]["rn"]
    p[28] = float(gens[0]["wf"])
    p[29] = float(gens[0]["tm"])
    p[30] = float(gens[0]["rm"])
    p[31] = 0.0
    p[32] = float(slots[0]["src"])
    p[33] = float(slots[0]["dst"])
    p[34] = clamp(slots[0]["amt"] / 63.0, -1, 1)
    p[35] = 0.0
    p[36] = float(mods[0]["in1"])
    p[37] = float(mods[0]["in2"])
    p[38] = float(mods[0]["op"])

    if part is not None:
        p[39] = {0: 1.0, 2: 2.0}.get(part[15], 0.0)  # MONO->Mono(1), UNISON_2X->Duo(2), else Poly(0)
        p[40] = 1.0 if part[5] else 0.0
        p[41] = clamp(part[6] / 127.0, 0, 1)
        p[42] = clamp(part[3] * 50.0 / 127.0, 0, 50)
        p[43] = float(clamp(i8(part[1]), -5, 5))
        p[44] = clamp(i8(part[2]) * 100.0 / 127.0, -100, 100)
        p[45] = clamp(part[0] / 127.0, 0, 1)
    else:
        p[39], p[40], p[41], p[42], p[43], p[44], p[45] = 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 120 / 127.0
    p[46] = 0.0
    p[47] = 0.0
    data = {"gens": gens, "slots": slots, "modifiers": mods}
    return p, data


def default_data():
    """Module-constructor default stored data (mirrors resetStores())."""
    def gen(sus, rel, rn):
        return {"a": 0.001, "d": 0.0329, "s": sus, "r": rel, "rn": rn, "wf": 0, "tm": 0, "rm": 0, "dv": 4}
    gens = [gen(20 / 127, 0.1887, 24 / 127), gen(0.0, 0.0329, 32 / 127), gen(100 / 127, 0.0329, 48 / 127),
            gen(0.0, 0.0329, 24 / 127), gen(0.0, 0.0329, 24 / 127), gen(0.0, 0.0329, 24 / 127),
            gen(0.0, 0.0329, 72 / 127)]
    raw_slots = [(0, 0, 0), (0, 1, 0), (3, 2, 0), (3, 3, 0), (4, 0, 0), (4, 1, 0), (5, 6, 0),
                 (6, 12, 0), (17, 12, 63), (18, 18, 0), (2, 18, 63), (11, 18, 16), (13, 4, 5), (6, 4, 16)]
    slots = [{"src": s, "dst": d, "amt": a} for s, d, a in raw_slots]
    mods = [{"in1": a, "in2": b, "op": 0} for a, b in [(3, 4), (4, 5), (5, 22), (22, 23)]]
    return {"gens": gens, "slots": slots, "modifiers": mods}


def sparkel_params(crush):
    # Module constructor defaults with the Operation Sparkel tweaks (design SS14).
    p = [0.0] * 48
    vals = {
        0: 1.0, 1: 0.0, 2: 0.0, 3: 0.0,
        4: 2.0, 5: 32 / 127, 6: -12.0, 7: 9.375,
        8: -0.5, 9: 0.0, 10: 31 / 127, 11: 0.0, 12: 0.0, 13: 0.0, 14: 0.0, 15: crush,
        16: 1.0, 17: math.log(1200.0 / 10.0) / math.log(2000.0), 18: 0.35, 19: 0.0,
        20: 24 / 63, 21: 0.0,
        22: 0.0, 23: 0.0, 24: 0.3148, 25: 20 / 127, 26: 0.4722, 27: 24 / 127,
        28: 0.0, 29: 0.0, 30: 0.0,
        31: 0.0, 32: 0.0, 33: 0.0, 34: 0.0, 35: 0.0, 36: 3.0, 37: 4.0, 38: 0.0,
        39: 0.0, 40: 0.0, 41: 0.0, 42: 0.0, 43: 0.0, 44: 0.0, 45: 120 / 127, 46: 0.0, 47: 0.0,
    }
    for k, v in vals.items():
        p[k] = v
    return p


def write_preset(path, params, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    obj = {
        "plugin": "ColliderSynth",
        "model": "Collider Synth",
        "version": "2.0.0",
        "params": [{"id": j, "value": float(v)} for j, v in enumerate(params)],
        "data": data,
    }
    path.write_text(json.dumps(obj, indent=2))


def sanitize_name(name, fallback):
    n = "".join(c if c.isalnum() or c in " -_" else "-" for c in name).strip()
    n = " ".join(n.split())
    return n if n else fallback


def main():
    files = sorted(REPO.rglob("*.PRO"))
    print(f"found {len(files)} .PRO files")
    errors = []
    converted = []
    for f in files:
        parsed = parse_pro(f.read_bytes())
        if parsed is None:
            errors.append({"file": str(f.relative_to(REPO)), "error": "container parse failed"})
            continue
        name, patch, part = parsed
        ferrs = validate(patch, part)
        if ferrs:
            errors.append({"file": str(f.relative_to(REPO)), "error": "; ".join(ferrs)})
            continue
        params, data = convert(patch, part)
        converted.append((f, name, params, data))
    print(f"converted {len(converted)} with zero field errors; failures: {len(errors)}")
    for e in errors[:10]:
        print("  FAIL", e)
    if errors:
        print("ASSERT FAIL: conversion must have zero field errors", file=sys.stderr)
        sys.exit(1)

    # Curated selection: evenly spaced across the sorted full list.
    n = len(converted)
    picks = []
    seen_idx = set()
    for i in range(TARGET_COUNT):
        idx = round(i * (n - 1) / (TARGET_COUNT - 1))
        if idx in seen_idx:
            continue
        seen_idx.add(idx)
        picks.append(converted[idx])

    manifest = {"total_pro_files": len(files), "converted_ok": len(converted),
                "field_errors": errors, "selected": []}
    used_names = {}
    for f, name, params, data in picks:
        rel = f.relative_to(REPO)
        group = rel.parts[3] if len(rel.parts) > 4 and rel.parts[2] == "BANK" else "Root"
        if len(rel.parts) > 4 and rel.parts[2] == "BANK":
            group = rel.parts[3]
        elif len(rel.parts) > 2 and rel.parts[0] == "controller":
            group = "Root"
        disp = sanitize_name(name, f.stem)
        key = (group, disp.lower())
        count = used_names.get(key, 0) + 1
        used_names[key] = count
        fname = disp if count == 1 else f"{disp} {count}"
        rel_out = pathlib.Path(group) / (fname + ".vcvpreset")
        write_preset(OUTDIR / rel_out, params, data)
        manifest["selected"].append({"source": str(rel), "name": name, "preset": str(rel_out),
                                     "filter_type": int(params[16])})

    # Operation Sparkel recreations (design SS14).
    sdata = default_data()
    write_preset(OUTDIR / "Operation Sparkel.vcvpreset", sparkel_params(0.0), sdata)
    write_preset(OUTDIR / "Operation Sparkel 2.vcvpreset", sparkel_params(0.65), sdata)
    manifest["special_presets"] = ["Operation Sparkel.vcvpreset", "Operation Sparkel 2.vcvpreset"]
    manifest["selection_rule"] = (
        f"{TARGET_COUNT} of {n} converted programs, evenly spaced across the sorted "
        "relative-path list, grouped by source bank folder (Root = data/ programs)."
    )
    MANIFEST.write_text(json.dumps(manifest, indent=2))
    total_presets = len(list(OUTDIR.rglob("*.vcvpreset")))
    print(f"wrote {len(picks)} curated + 2 special presets ({total_presets} total) to {OUTDIR}")
    print(f"manifest: {MANIFEST}")


if __name__ == "__main__":
    main()
