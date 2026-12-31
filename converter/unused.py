"""Finds settings in your files that the 3DS version doesn't use.

While the data pack is being made, every setting it looks up is noted. What was
never looked up, but isn't the same everywhere, may be something the PC game
does and the 3DS version doesn't.
"""
import collections
import json

# Settings that don't matter here, and why.
HARMLESS = {
    "only names, menus and text": """id my_id source script name label icon tracking_text tracking_key text_key arg_index arg_sign
        arg_value arg_format arg_key effect_sign display_priority table ref is_lockable unlock_codex_descr_after_get_it enemy_id
        custom_args item_appearances my_id_hash weapon_id_hash key_hash storage_method""",
    "goals.py knows how things are unlocked": "unlocked_by_default unlocked unlocked_by_default_in_coop required_item_set",
    "only looks or sounds": """effect_scale base_smoke_amount shader generate_blood mirror_sprite_with_movement gold_spread shooting_animation_speed
        explosion_scene outline_color ambient_stream ambient_volume_db fruit_sprite item_box_sprite legendary_box_sprite
        structures_generation sound_db_mod animation_speed sprite position depth pickup_sounds auto_generated""",
    "the 3DS version knows this another way": """is_global_burn is_burning is_healing is_spawning is_pet is_structure is_loot is_elite
        is_boss is_horde is_neutral number type tier can_be_grouped to_be_processed_at_end_of_wave long_cooldown attack_cd
        shoot_in_unit_direction aim_from_unit base_direction_constant_spread target""",
    "belongs to paid DLC": """is_cursed curse_factor is_meca is_mutant banned_consumables banned_meca_stats can_be_cursed can_be_charmed required_dlc_stat dlc_id
        meca_elites mutant_elites""",
}
SKIP = {name: why for why, names in HARMLESS.items() for name in names.split()}


class Watched(dict):
    """A dictionary that remembers which of its keys were looked up."""
    seen = None

    def __getitem__(self, key):
        self.seen.add(key)
        return dict.__getitem__(self, key)

    def get(self, key, default=None):
        self.seen.add(key)
        return dict.get(self, key, default)


def watch(data, seen):
    if isinstance(data, dict):
        out = Watched((k, watch(v, seen)) for k, v in data.items())
        out.seen = seen
        return out
    if isinstance(data, list):
        return [watch(v, seen) for v in data]
    return data


def watch_tables(tables):
    """Returns the same tables, watched, and {table: names looked up so far}."""
    seen = {name: set() for name in tables}
    out = {}
    for name, rows in tables.items():
        out[name] = {key: watch(row, seen[name]) for key, row in rows.items()}
    return out, seen


def _leaves(data):
    if isinstance(data, dict):
        for key, value in dict.items(data):
            if isinstance(value, (dict, list)) and not _plain(value):
                yield from _leaves(value)
            else:
                yield key, json.dumps(value, default=str)
    elif isinstance(data, list):
        for value in data:
            yield from _leaves(value)


def _plain(value):
    return isinstance(value, list) and not any(isinstance(v, (dict, list)) for v in value)


def find(tables, seen):
    """[(table, setting, usual value, {other value: [who has it]})], most widespread first."""
    found = []
    for table, rows in tables.items():
        values = collections.defaultdict(lambda: collections.defaultdict(list))
        for key, row in rows.items():
            who = dict.get(row, "label") or key
            for name, value in _leaves(row):
                if name not in seen[table] and name not in SKIP and who not in values[name][value]:
                    values[name][value].append(who)
        for name, options in values.items():
            if len(options) < 2:
                continue
            usual = max(options, key=lambda v: len(options[v]))
            found.append((table, name, usual, {v: w for v, w in options.items() if v != usual}))
    return sorted(found, key=lambda f: (f[0], f[1]))


def write(found, path):
    lines = ["Settings in your files that the 3DS version doesn't use yet.", "",
             "Not every line is a problem, but each one is a place where the PC game may do",
             "something this version doesn't.", ""]
    table = None
    for name, setting, usual, others in found:
        if name != table:
            table = name
            lines += ["", name.upper(), ""]
        lines.append("%s: usually %s" % (setting, usual))
        for value, who in list(others.items())[:6]:
            lines.append("    %s: %s%s" % (value[:60], ", ".join(map(str, who[:8])), " and %d more" % (len(who) - 8) if len(who) > 8 else ""))
        if len(others) > 6:
            lines.append("    and %d other values" % (len(others) - 6))
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
