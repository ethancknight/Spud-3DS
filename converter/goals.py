"""What you have to do to unlock characters, items and weapons.

Your files say what each challenge asks for, with which numbers, and what it
unlocks. RULES says which kind of counting in the 3DS version goes with each
description. A challenge that isn't here is left out, and what it would unlock
is simply there from the start.
"""
import re

from .effects import IDS

# Same order as GoalKind in pack.h.
KINDS = ["kills", "gathered", "trees", "gobblers", "juicy", "stat", "stat_built", "two_stats", "died", "hold", "turrets",
         "healed", "blast", "recycled", "eaten", "slayer", "item", "forest", "tier_weapons", "level", "end_health",
         "tier_items", "level_before", "families", "needs", "try_again", "no_locks", "burned", "scaling", "left", "shot",
         "win_as", "win_danger"]
RULES = {
    "SURVIVOR": "kills", "GATHERER": "gathered", "LUMBERJACK": "trees", "EVIL_HAT": "gobblers", "FRUIT_BASKET": "juicy",
    "STAT": "stat", "ADVANCED_TECHNOLOGY": "stat_built", "DOC_MOTH": "two_stats", "ROOKIE": "died", "HOARDER": "hold",
    "TURRETS": "turrets", "MEDICINE": "healed", "FIREWORKS": "blast", "RECYCLING": "recycled", "HUNGRY": "eaten",
    "GIANT_SLAYER": "slayer", "ITEM": "item", "FOREST": "forest", "BOURGEOISIE": "tier_weapons", "STUDENT": "level",
    "RECKLESS": "end_health", "SCAVENGER": "tier_items", "FAST_LEARNER": "level_before", "EXPERIMENTATION": "families",
    "PAWS_N_CLAWS": "needs", "HOURGLASS": "try_again", "CANDY_BAG": "no_locks", "WILL_O_THE_WISP": "burned",
    "BONK_DOG": "scaling", "CATLING_GUN": "scaling", "BOT_O_MINE": "scaling", "BLAZEMANDER": "scaling",
    "LOOTWORM": "left", "JELLYSHIELD": "shot", "CHARACTER": "win_as", "DIFFICULTY": "win_danger",
    "DIFFICULTY_NIGHTMARE_1": "win_danger"}
NIGHTMARE = 6
SCALES_WITH = {"BONK_DOG": "stat_melee_damage", "CATLING_GUN": "stat_ranged_damage", "BOT_O_MINE": "stat_engineering",
               "BLAZEMANDER": "stat_elemental_damage"}
# The buttons have other names here than on the PC.
OWN_TEXT = {"HOURGLASS": "In the last {0} seconds of wave {1} or later, pause and press B to go to the menu. "
                         "Then continue that wave from the character screen"}
TIERS = ["I", "II", "III", "IV"]


def _refs(data, table=None):
    """Every {ref, table} right inside a setting."""
    for value in data if isinstance(data, list) else [data]:
        if isinstance(value, dict) and "ref" in value and "table" in value and table in (None, value["table"]):
            yield value


def rule_of(row, names):
    """The part of the description's name that says what kind of challenge it is."""
    for key in (row.get("description"), row.get("name"), row.get("my_id"), row.get("id")):
        key = re.sub(r"^CHAL_", "", str(key or "").upper())
        for guess in (re.sub(r"_DESC$", "", key), re.sub(r"_\d+$", "", key)):
            if guess in RULES and "CHAL_%s_DESC" % guess in names:
                return guess
    return None


class Goals:
    def __init__(self, rows, tables, names):
        self.tables, self.names = tables, names
        self.found, self.unknown = [], []
        for key, row in rows.items():
            goal = self.read(key, row)
            if goal:
                self.found.append(goal)

    def reward(self, row):
        prizes = [r for name, value in row.items() if "reward" in name for r in _refs(value)]
        return next((r for r in prizes if r["table"] in ("items", "weapons", "characters")), None)

    def read(self, key, row):
        reward = self.reward(row)
        if not reward:
            return None                 # belongs to a DLC, or unlocks something this version doesn't have
        rule = rule_of(row, self.names)
        if rule is None:
            self.unknown.append(row.get("label") or key)
            return None
        kind, text = RULES[rule], self.names["CHAL_%s_DESC" % rule]
        plain = re.sub(r"\[/?[^\]]*\]", "", text)
        written = [int(n) for n in re.findall(r"(?<!\{)[+-]?\b\d+\b(?!\})", re.sub(r"([+-]) (?=\d)", r"\1", plain))]
        # {0} is the challenge's value, {1} its stat, and {2} whatever comes with it.
        extra = (row.get("additional_args") or [""])[0]
        first = int(row.get("value") or 0) if "{0}" in plain else written[0] if written else 0
        second = extra if isinstance(extra, int) else TIERS.index(extra) if extra in TIERS else written[1] if len(written) > 1 else 0
        stat = SCALES_WITH.get(rule, row.get("stat"))
        stat = stat if stat in IDS else None
        target, needs, shown = -1, [], {0: first, 1: self.names.get(str(stat).upper(), ""), 2: extra}
        if kind in ("stat", "stat_built", "scaling") and stat is None:
            self.unknown.append(row.get("label") or key)
            return None
        if kind == "item":
            target = next((k for k, item in self.tables["items"].items() if extra and item.get("name") == extra), None)
            shown[2] = self.tables["items"][target]["label"] if target else ""
        elif kind == "win_as":
            target = next((k for k, hero in self.tables["characters"].items() if hero.get("name") == row.get("name")), None)
            shown[0] = self.tables["characters"][target]["label"] if target else ""
        elif kind in ("tier_items", "tier_weapons"):
            shown[2] = second + 1       # the other screens say "Tier 1", not "Tier I"
        elif kind == "win_danger" and rule.startswith("DIFFICULTY_NIGHTMARE"):
            first = NIGHTMARE
        elif kind == "needs":
            needs = [k for k, item in self.tables["items"].items() if re.search(r"\b%s\b" % re.escape(item["label"]), plain)]
        elif kind == "try_again":
            plain, shown = OWN_TEXT[rule], {0: first, 1: second}
        if target is None or (kind == "needs" and not needs):
            self.unknown.append(row.get("label") or key)
            return None
        if str(shown[1]).startswith("%"):                  # "+60% Dodge" instead of "60 % Dodge"
            plain = plain.replace("{0} {1}", "%+d%s" % (first, shown[1]))
        plain = re.sub(r"\{(\d+)\}", lambda m: str(shown.get(int(m.group(1)), "")), plain)
        plain = re.sub(r"([+-]) (?=\d)", r"\1", plain)
        name = re.sub(r"\{\d+\}", self.numeral(key), row.get("label") or key).strip()
        if kind == "win_danger":
            name = "Nightmare" if first == NIGHTMARE else "Danger %d" % first
        return {"key": key, "kind": KINDS.index(kind), "first": first, "second": second, "stat": IDS.get(stat, 0),
                "target": target, "needs": needs, "reward": reward, "name": name, "text": re.sub(r"\s+", " ", plain).strip()}

    def numeral(self, key):
        number = re.search(r"_(\d+)$", key)
        return number.group(1) if number else ""
