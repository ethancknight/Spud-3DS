"""Works out what is plain data and what needs code written on the 3DS side."""
from collections import Counter, defaultdict

from .extract import BASIC_EFFECT, stem


def effects_of(entry):
    """All effects on an entry, including set bonuses and nested ones."""
    found, queue = [], [entry.get("effects"), entry.get("set_bonuses")]
    while queue:
        value = queue.pop(0)
        if isinstance(value, list):
            queue.extend(value)
        elif isinstance(value, dict) and "script" in value and "key" in value:
            found.append(value)
            queue.append(value.get("effects"))
    return found


def effect_kind(effect):
    """('stat' | 'rule' | 'script', name)"""
    if effect["script"] != BASIC_EFFECT:
        return "script", stem(effect["script"])
    key = str(effect.get("key") or "")
    plain = effect.get("storage_method") == 0 and not effect.get("custom_key")
    if plain and key.startswith("stat_"):
        return "stat", key
    if effect.get("custom_key"):
        return "rule", "%s: %s" % (effect["custom_key"], key) if key.startswith("stat_") \
            else str(effect["custom_key"])
    return "rule", key or str(effect.get("text_key") or "(blank)")


def heading(out, text):
    out += ["", text, "-" * len(text)]


def ranked(out, counter, limit=None):
    rows = sorted(counter.items(), key=lambda kv: (-kv[1], kv[0]))
    for name, count in rows[:limit]:
        out.append("  %4d  %s" % (count, name))
    if limit and len(rows) > limit:
        out.append("        ... and %d more" % (len(rows) - limit))


def build(extractor):
    project, tables = extractor.project, extractor.tables
    out = ["BROTATO CONVERTER - WHAT WAS FOUND", "=" * 34, ""]
    out.append("Project: %s" % project.root)
    for dlc_id, name in extractor.known_dlc.items():
        state = "INCLUDED" if dlc_id in extractor.dlc else "left out"
        out.append("DLC %s (%s): %s" % (name, dlc_id, state))

    heading(out, "Totals")
    waves = sum(len(z["waves"]) for z in tables["zones"].values())
    families = len({w.get("weapon_id") for w in tables["weapons"].values()})
    for name, rows in tables.items():
        extra = " (%d weapons across their tiers)" % families if name == "weapons" else \
                " (%d waves)" % waves if name == "zones" else ""
        out.append("  %4d  %s%s" % (len(rows), name, extra))

    kinds, users = {"stat": Counter(), "rule": Counter(), "script": Counter()}, defaultdict(list)
    ready = {}
    for table in ("items", "characters", "upgrades", "weapons", "sets", "consumables", "difficulties"):
        done = 0
        for key, entry in tables[table].items():
            simple = True
            for effect in effects_of(entry):
                kind, name = effect_kind(effect)
                kinds[kind][name] += 1
                if kind != "stat":
                    simple = False
                    users[kind, name].append(key)
            done += simple
        ready[table] = (done, len(tables[table]))

    heading(out, "Entries that need no special effect code")
    out.append("  (their effects, if any, only change ordinary stats)")
    for table, (done, total) in ready.items():
        out.append("  %4d of %-4d %s" % (done, total, table))

    heading(out, "Ordinary stats that effects change: %d" % len(kinds["stat"]))
    ranked(out, kinds["stat"])
    for kind, title in (("rule", "Named rules, each needing a little 3DS code"),
                        ("script", "Special effect types, each needing its own 3DS code")):
        heading(out, "%s: %d" % (title, len(kinds[kind])))
        for name, count in sorted(kinds[kind].items(), key=lambda kv: (-kv[1], kv[0])):
            who = users[kind, name]
            tail = ", ..." if len(who) > 4 else ""
            out.append("  %4d  %s   [%s%s]" % (count, name, ", ".join(who[:4]), tail))

    heading(out, "How weapons work (by script)")
    scripts = Counter(stem((w.get("scene_info") or {}).get("script") or "unknown")
                      for w in tables["weapons"].values())
    ranked(out, scripts)

    enemies = tables["enemies"].values()
    for title, group in (("How enemies move", "movement"), ("How enemies attack", "attacks")):
        counter = Counter(stem(b["script"]) for e in enemies for b in e[group])
        heading(out, "%s: %d kinds" % (title, len(counter)))
        ranked(out, counter)
    own = Counter(stem(e["script"]) for e in enemies
                  if e["script"] and stem(e["script"]) not in ("enemy", "boss"))
    heading(out, "Enemies with a script of their own: %d kinds" % len(own))
    ranked(out, own)
    heading(out, "Enemies")
    for entry in sorted(enemies, key=lambda e: (e["kinds"][0], e["id"])):
        stats = entry["stats"] or {}
        out.append("  %-28s %-16s health %s +%s/wave, speed %s, damage %s +%s/wave" % (
            entry["id"], "/".join(entry["kinds"]), stats.get("health"),
            stats.get("health_increase_each_wave"), stats.get("speed"),
            stats.get("damage"), stats.get("damage_increase_each_wave")))

    heading(out, "Waves")
    for zone in tables["zones"].values():
        out.append("  %s, %s x %s tiles" % (zone["label"], zone.get("width"), zone.get("height")))
        for wave in zone["waves"]:
            names = sorted({u["enemy"] for g in wave["groups"] for u in g["units"] if u["enemy"]})
            out.append("    %2d: %ss, up to %s enemies: %s" % (
                wave["number"], wave.get("wave_duration"), wave.get("max_enemies"), ", ".join(names)))

    sizes = extractor.image_sizes()
    sound = extractor.sound_bytes()
    heading(out, "Art and sound used")
    pixels = sum(w * h for w, h in sizes.values())
    out.append("  %d images, %.1f million pixels at full size" % (len(sizes), pixels / 1e6))
    big = sorted(((w * h, w, h, p) for p, (w, h) in sizes.items()), reverse=True)[:8]
    out += ["    largest: %d x %d  %s" % (w, h, p) for _, w, h, p in big]
    out.append("  %d sounds, %.1f MB before shrinking" % (len(extractor.sounds), sound / 1e6))

    heading(out, "Problems")
    problems = [("Files that could not be read", ["%s: %s" % kv for kv in sorted(project.errors.items())]),
                ("Files that are missing", ["%s (needed by %s)" % kv if kv[1] else kv[0]
                                            for kv in sorted(project.missing.items())]),
                ("Names with no English text", sorted(extractor.unnamed)),
                ("Things to look at", sorted(project.notes)),
                ("DLC content skipped", sorted(extractor.left_out))]
    for title, rows in problems:
        out.append("  %s: %d" % (title, len(rows)))
        out += ["    " + row for row in rows]
    summary = {"errors": len(project.errors), "missing": len(project.missing), "ready": ready}
    return "\n".join(out) + "\n", summary
