#!/usr/bin/env python3
"""Generate Drum Insert's built-in kit layouts from the remidi engine catalog.

Source: https://github.com/nullcrimson/remidi (MIT License, (c) 2026 nullcrimson), engines/*.toml,
the same catalog Metalidim's factory maps come from. Each engine lists every MIDI note of a drum
library's default layout with a canonical drum name ("canon") such as snare1.rimshot. Run:

    python3 tools/gen_kit_layouts.py /path/to/remidi > src/core/KitLayouts.generated.inc

Every note becomes a named entry; the plain hit of each kit piece also gets its Drum Insert role
(kick, snare, hi-hat closed/open/pedal, toms, crashes, china, splash, ride, bell...).
"""
import re
import sys
import tomllib
import pathlib

SKIP = {
    "midiremap_standard": "the catalog's internal hub layout, not a product",
    "general_midi": "Drum Insert's own General MIDI layout covers it",
    "ssd5": "Drum Insert ships SSD5's full map, copied from SSD5's Map page",
}

PIECE = {"kick": "Kick", "snare1": "Snare", "snare2": "Snare 2", "hat": "Hi-Hat", "aux1": "Aux Hi-Hat",
         "aux2": "Aux Hi-Hat 2", "ride": "Ride", "crash": "Crash", "china": "China", "splash": "Splash",
         "stack": "Stack", "bell": "Bell", "perc": ""}
PART = {"main": "", "hit": "", "alt": "Alt", "left": "Left", "flam": "Flam", "ruff": "Ruff", "ghost": "Ghost",
        "rimshot": "Rimshot", "rim": "Rim Click", "sidestick": "Sidestick", "side": "Side", "sticks": "Sticks",
        "pedal": "Pedal", "pedalsplash": "Pedal Splash", "tip": "Tip", "edge": "Edge", "bow": "Bow",
        "bowtip": "Bow Tip", "bell": "Bell", "belltip": "Bell Tip", "mute": "Choke", "closed": "Closed",
        "tight": "Tight", "loose": "Loose", "cc": "CC", "misc": "Misc", "off": "Off", "high": "High",
        "low": "Low", "long": "Long", "short": "Short"}


def open_hat(level):
    order = [level]
    for d in range(1, 6):
        order += [level + d, level - d]
    out = []
    for l in order:
        if 1 <= l <= 6:
            out += [f"hat.open{l}.edge", f"hat.open{l}", f"hat.open{l}.tip"]
    return out + ["hat.loose.edge", "hat.loose", "hat.loose.tip"]


def cymbal(kind, idx):
    return [f"{kind}.{idx}.hit", f"{kind}.{idx}.bowtip", f"{kind}.{idx}.bow", f"{kind}.{idx}.edge"]


def pick(notes, cands):
    for c in cands:
        hits = [n for n in notes if n["canon"] == c]
        if hits:
            prim = [n for n in hits if n.get("primary")]
            return (prim or hits)[0]["note"]
    return None


def roles_for(engine):
    notes = engine["notes"]
    level = engine.get("open_hat_level", 2)
    r = {
        "kick": pick(notes, ["kick.main", "kick.alt", "kick.left"]),
        "snare": pick(notes, ["snare1.hit"]),
        "snareRimshot": pick(notes, ["snare1.rimshot", "snare1.rim"]),
        "snareSideStick": pick(notes, ["snare1.sidestick"]),
        "hihatClosed": pick(notes, ["hat.closed.tip", "hat.closed", "hat.closed.edge", "hat.tight.tip", "hat.tight"]),
        "hihatOpen": pick(notes, open_hat(level)),
        "hihatPedal": pick(notes, ["hat.pedal"]),
        "ride": pick(notes, ["ride.1.bowtip", "ride.1", "ride.1.bow"]),
        "rideBell": pick(notes, ["ride.1.bell", "ride.1.belltip"]),
        "china": pick(notes, cymbal("china", 1)),
        "splash": pick(notes, cymbal("splash", 1)),
        "cowbell": pick(notes, ["perc.cowbell"]),
        "tambourine": pick(notes, ["perc.tambourine"]),
    }
    # Crashes: the two lowest-numbered crashes the library has (some start at crash 2).
    crashes = [pick(notes, cymbal("crash", i)) for i in range(1, 7)]
    crashes = [c for c in crashes if c is not None]
    r["crash1"] = crashes[0] if crashes else None
    r["crash2"] = crashes[1] if len(crashes) > 1 else None
    # Toms high to low onto rack toms 1-4 and floor toms 1-2.
    racks = [pick(notes, [f"tom.rack{i}.hit"]) for i in range(1, 9)]
    floors = [pick(notes, [f"tom.floor{i}.hit"]) for i in range(1, 5)]
    racks = [t for t in racks if t is not None]
    floors = [t for t in floors if t is not None]
    for i, t in enumerate(racks[:4]):
        r[f"tom{i + 1}"] = t
    for i, t in enumerate(floors[:2]):
        r[f"floorTom{i + 1}"] = t
    return {k: v for k, v in r.items() if v is not None}


def name_for(canon, single_index):
    p = canon.split(".")
    if p[0] == "tom":
        m = re.match(r"(rack|floor)(\d)", p[1])
        words = [f"{'Rack' if m.group(1) == 'rack' else 'Floor'} Tom {m.group(2)}"]
        rest = p[2:]
    else:
        words = [PIECE.get(p[0], p[0].title())]
        rest = p[1:]
        if rest and rest[0].isdigit():
            if not single_index.get(p[0], False):
                words.append(rest[0])
            rest = rest[1:]
    for part in rest:
        m = re.match(r"open(\d)", part)
        words.append(f"Open {m.group(1)}" if m else PART.get(part, part.replace("_", " ").title()))
    return " ".join(w for w in words if w) or canon


def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    root = pathlib.Path(sys.argv[1]) / "engines"
    out = ["// GENERATED by tools/gen_kit_layouts.py - do not edit by hand.",
           "// Note data: remidi engine catalog, https://github.com/nullcrimson/remidi",
           "// MIT License, Copyright (c) 2026 nullcrimson. See THIRD_PARTY_NOTICES.md."]
    count = 0
    for f in sorted(root.glob("*.toml")):
        e = tomllib.loads(f.read_text(encoding="utf-8"))
        if e["id"] in SKIP:
            continue
        roles = roles_for(e)
        missing = [k for k in ("kick", "snare", "hihatClosed", "crash1", "tom1", "ride") if k not in roles]
        if missing:
            print(f"skipped {e['id']}: no {', '.join(missing)}", file=sys.stderr)
            continue

        indexes = {}
        for n in e["notes"]:
            p = n["canon"].split(".")
            if len(p) > 1 and p[1].isdigit():
                indexes.setdefault(p[0], set()).add(p[1])
        single = {k: len(v) == 1 for k, v in indexes.items()}

        by_note = {v: k for k, v in roles.items()}
        # Notes sharing a name: the primary one (or a role's note, else the lowest) keeps the plain
        # name, the others are "(alt 1)", "(alt 2)"...
        named = [(n, name_for(n["canon"], single)) for n in sorted(e["notes"], key=lambda n: n["note"])]
        groups = {}
        for n, name in named:
            groups.setdefault(name, []).append(n)
        label = {}
        for name, ns in groups.items():
            main = next((n for n in ns if n["note"] in by_note), None) \
                or next((n for n in ns if n.get("primary")), ns[0])
            alt = 0
            for n in ns:
                if n is main:
                    label[n["note"]] = name
                else:
                    alt += 1
                    label[n["note"]] = f"{name} (alt {alt})"
        rows = [f"    {{ {n['note']}, {cstr(label[n['note']])}, R::{by_note.get(n['note'], 'none')} }},"
                for n, _ in named]

        source = " ".join(l.strip().lstrip("#").strip() for l in f.read_text(encoding="utf-8").splitlines()
                          if l.strip().startswith("#"))
        out.append(f"{{ {cstr(e['id'])}, {cstr(e['name'])}, {cstr(e['vendor'])}, {cstr(source)}, {{")
        out += rows
        out.append("} },")
        count += 1
    print("\n".join(out))
    print(f"{count} layouts", file=sys.stderr)


main()
