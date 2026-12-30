"""Shop odds, read from the tables at the top of the game's item service.

Only named numbers and lists are read. How the shop uses them is written by
hand in app/source/run.c, following the public wiki.
"""
import ast
import re

SOURCE = "res://singletons/item_service.gd"

# name in the game -> name in data.pak
NUMBERS = {
    "CHANCE_WEAPON": "weapon_share",
    "CHANCE_SAME_WEAPON": "same_weapon",
    "CHANCE_SAME_WEAPON_SET": "same_class",
    "CHANCE_SAME_WEAPON_PER_UNIQUE_WEAPON": "same_weapon_each",
    "CHANCE_SAME_WEAPON_SET_PER_UNIQUE_WEAPON": "same_class_each",
    "MAX_UNIQUE_WEAPONS_FOR_SHOP_BONUS": "each_most",
    "BONUS_CHANCE_SAME_WEAPON": "same_weapon_early",
    "BONUS_CHANCE_SAME_WEAPON_SET": "same_class_early",
    "MAX_WAVE_TWO_WEAPONS_GUARANTEED": "two_weapons_until",
    "MAX_WAVE_ONE_WEAPON_GUARANTEED": "one_weapon_until",
    "CHANCE_WANTED_ITEM_TAG": "tag_chance",
}
# Other numbers the game gives a name, by file.
MORE_NUMBERS = {
    "res://singletons/weapon_service.gd": {"MIN_COOLDOWN": "least_cooldown"},
    "res://singletons/run_data.gd": {"BAN_MAX_TOKEN": "bans", "ENDLESS_HARVESTING_DECREASE": "endless_harvesting"},
    "res://singletons/player_run_data.gd": {"DEFAULT_MAX_HP": "base_max_hp"},
    "res://global/entity_spawner.gd": {"INITIAL_MIN_DIST_FROM_PLAYER": "safe_distance", "MAX_STRUCTURES": "most_built"},
    "res://main.gd": {"MAX_GOLDS": "most_on_ground", "MIN_GOLD_CHANCE": "least_drop_chance"},
}
RARITIES = ("blue", "purple", "red")


def _table(text, start):
    """The list or dictionary written out after start, or None."""
    found = re.search(start + r"\s*=\s*(?=[\[{])", text)
    if not found:
        return None
    depth = 0
    for at in range(found.end(), len(text)):
        depth += (text[at] in "[{") - (text[at] in "]}")
        if depth == 0:
            try:
                return ast.literal_eval(text[found.end():at + 1])
            except (ValueError, SyntaxError):
                return None
    return None


def numbers(text, wanted=None):
    """{setting name: number} for everything the text gives."""
    wanted = wanted or NUMBERS
    found = {}
    for name, value in re.findall(r"^const (\w+)\s*:?\s*\w*\s*=\s*([\d.]+)\s*$", text, re.M):
        if name in wanted:
            found[wanted[name]] = float(value)
    rows = _table(text, r"\b_tiers_data")
    if rows and len(rows) == 4 and all(len(row) >= 4 for row in rows):
        for word, row in zip(RARITIES, rows[1:]):
            first, _, gain, most = row[-4:]
            found.update({word + "_first": first + 1, word + "_gain": gain, word + "_most": most})
    return found


def item_groups(text):
    """{group name: [item ids]}, or None if it can't be found."""
    groups = _table(text, r"\bitem_groups\s*:?\s*\w*")
    return groups if isinstance(groups, dict) else None
