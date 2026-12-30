"""Turns what items, weapons and characters do into lines the 3DS program understands.

Every effect becomes "bonus" lines (a stat goes up or down, perhaps only at
certain times) and "power" lines (when this happens, do that). Descriptions
come from the game's own text file. Anything not covered here is left out of
data.pak, so nothing in the shop ever does less than it says.
"""
import re

STATS = ["max_hp", "hp_regeneration", "lifesteal", "percent_damage", "melee_damage", "ranged_damage",
         "elemental_damage", "attack_speed", "crit_chance", "engineering", "range", "armor", "dodge", "speed",
         "luck", "harvesting", "levels"]
# Numbers the game keeps that aren't on the stats panel. Same order as StatId in pack.h.
EXTRAS = ["knockback", "piercing", "bounce", "projectiles", "accuracy", "pickup_range", "xp_gain", "enemy_health",
          "enemy_damage", "enemy_speed", "number_of_enemies", "items_price", "weapons_price", "recycling_gains",
          "free_rerolls", "harvesting_growth", "consumable_heal", "explosion_damage", "explosion_size",
          "burning_cooldown_reduction", "burning_spread", "burning_enemy_hp_percent_damage", "giant_crit_damage",
          "piercing_damage", "bounce_damage", "damage_against_bosses", "remove_speed", "lose_hp_per_second", "torture", "no_heal",
          "hp_regen_bonus", "heal_when_pickup_gold", "heal_on_crit_kill", "gold_on_crit_kill", "item_box_gold",
          "chance_double_gold", "gold_drops", "enemy_gold_drops", "instant_gold_attracting",
          "gain_pct_gold_start_wave", "hit_protection", "hp_start_wave", "hp_start_next_wave", "one_shot_trees",
          "trees", "map_size", "structure_attack_speed", "structure_percent_damage", "structures_can_crit",
          "structures_cooldown_reduction", "group_structures", "minimum_weapon_cooldowns", "dodge_cap", "weapon_slot",
          "min_weapon_tier", "max_weapon_tier", "max_melee_weapons", "max_ranged_weapons", "no_melee_weapons",
          "no_ranged_weapons", "no_duplicate_weapons", "minimum_weapons_in_shop", "destroy_weapons",
          "all_weapons_count_for_sets", "weapon_set_bonus", "next_level_xp_needed", "pacifist", "cryptid",
          "can_attack_while_moving", "upgrade_random_weapon", "extra_loot_aliens_next_wave", "die_in_one_hit", "trees_start_wave",
          "extra_enemies_next_wave", "enemy_percent_damage_taken", "damage_taken_seconds", "enemy_fruit_drops",
          "item_hourglass", "gain_random_primary_stats_on_go_to_next_wave", "extra_elite_next_wave_chance",
          "percent_materials", "percent_materials_most", "hp_shop", "weapon_slot_upgrades", "upgraded_baits",
          "beast_master_effect"]
IDS = {("stat_" + name): i for i, name in enumerate(STATS)}
IDS.update({name: len(STATS) + i for i, name in enumerate(EXTRAS)})

# When a bonus counts. Same order as When in pack.h.
WHENS = ["always", "set", "gains", "wave_end", "level_up", "next_wave", "still", "moving", "hurt", "dodge", "low",
         "timer", "full_fruit", "per_stat", "per_basic", "per_family", "per_weapon", "per_top", "per_low",
         "cap", "scales", "class", "new_item", "burn_kills", "per_item", "half_wave", "swap_materials"]
TIMED = {"stats_end_of_wave": "wave_end", "stats_on_level_up": "level_up", "stats_next_wave": "next_wave",
         "temp_stats_while_not_moving": "still", "temp_stats_while_moving": "moving", "temp_stats_on_hit": "hurt",
         "temp_stats_on_dodge": "dodge", "stats_below_half_health": "low", "unique_weapon_effects": "per_family",
         "additional_weapon_effects": "per_weapon", "tier_iv_weapon_effects": "per_top",
         "tier_i_weapon_effects": "per_low", "weapon_scaling_stats": "scales"}
# Things other than stats that can be counted. Same order as Counted in pack.h.
COUNTED = ["materials", "living_enemy", "burning_enemy", "percent_player_missing_health", "common_item",
           "legendary_item", "structure", "living_tree", "pet"]
# What a weapon class bonus changes. Same order as ClassField in pack.h.
CLASS_FIELDS = ["attack_speed_mod", "max_range", "damage", "lifesteal", "stat_percent_damage"]
TRIGGERS = ["hit", "kill", "crit_kill", "pickup", "dodge", "hurt", "fruit", "heal", "tree", "start", "every", "kills"]
ACTIONS = ["strike", "heal", "explode", "shoot", "burn", "gold", "stat", "turret", "mine", "garden", "medic",
           "slow_shot", "one_shot", "slow", "pet", "pet_arms"]
# Same order as PetType in pack.h.
PETS = ["ratzilla", "bonk_dog", "blazemander", "catling_gun", "bot_o_mine", "doc_moth", "lootworm", "scapegoat",
        "jellyshield", "wandering_bot"]
STRIKES = {"dmg_when_pickup_gold": "pickup", "dmg_when_death": "kill", "dmg_on_dodge": "dodge",
           "dmg_when_heal": "heal"}
BLASTS = {"explode_on_consumable": "fruit", "explode_on_death": "kill", "explode_on_hit": "hurt"}
# These don't change anything on the 3DS, so items that have them still work.
NOT_NEEDED = {"fog_visibility", "boosted_wanted_item_tag"}
UNLIMITED = {"max_melee_weapons", "max_ranged_weapons"}
PERCENT = {"items_price", "weapons_price", "recycling_gains", "gold_drops", "enemy_gold_drops", "chance_double_gold",
           "instant_gold_attracting", "heal_when_pickup_gold", "heal_on_crit_kill", "gold_on_crit_kill",
           "damage_against_bosses", "gain_pct_gold_start_wave", "pickup_range", "map_size", "number_of_enemies",
           "burning_cooldown_reduction", "structures_cooldown_reduction", "dodge_cap", "piercing_damage", "bounce_damage",
           "harvesting_growth", "remove_speed", "next_level_xp_needed", "accuracy", "burning_enemy_hp_percent_damage",
           "giant_crit_damage", "xp_gain"}
UNSIGNED = {"free_rerolls", "extra_loot_aliens_next_wave", "dodge_cap", "remove_speed", "chance_double_gold",
            "instant_gold_attracting", "heal_when_pickup_gold", "heal_on_crit_kill", "gold_on_crit_kill", "torture",
            "burning_cooldown_reduction", "structures_cooldown_reduction", "burning_enemy_hp_percent_damage",
            "giant_crit_damage", "lose_hp_per_second", "recycling_gains", "extra_starting_weapon_choices"}


class Unsupported(Exception):
    pass


def tail(path):
    return str(path).split("/")[-1].split(".")[0]


def number(value):
    return "%g" % round(float(value), 2)


class Effects:
    """Converts entries. `pack` supplies names, hidden weapons and set numbers."""

    def __init__(self, pack):
        self.pack = pack
        self.names = pack.extractor.names

    def convert(self, entry, weapon=False):
        """(lines, notes, extras) for an entry. Raises Unsupported if something isn't covered."""
        lines, notes, extras = [], [], {"items": [], "weapons": [], "picks": 1, "always": [], "prices": []}
        for effect in entry["effects"]:
            before = len(lines)
            self.one(effect, entry, weapon, lines, extras)
            row = lines[before] if len(lines) > before else None
            if row and row[0] == "bonus" and row[3] == 0 and row[1] < len(STATS) - 1:
                continue            # the program writes plain stat lines itself
            text = self.describe(effect)
            if text:
                notes.append((self.mood(effect), text))
        return lines, notes, extras

    # ---- rules ----------------------------------------------------------------
    def one(self, effect, entry, weapon, lines, extras):
        script, key = tail(effect["script"]), str(effect.get("key") or "").lower()
        custom, value = str(effect.get("custom_key") or "").lower(), effect.get("value") or 0

        def stat(name):
            if name not in IDS:
                raise Unsupported(name)
            return IDS[name]

        def bonus(name, amount, when="always", of=0, every=0):
            lines.append(("bonus", stat(name), amount, WHENS.index(when), of, every))

        def power(trigger, action, chance=1.0, amount=0, of=0, arms=-1):
            lines.append(("power", TRIGGERS.index(trigger), ACTIONS.index(action), chance, amount, of, arms))

        def pet(kind, count, arms=-1, facts=None):
            self.pack.pet(kind, facts or {})
            power("start", "pet", 1, max(1, count), PETS.index(kind), arms)

        if key in NOT_NEEDED or custom in NOT_NEEDED:
            return
        if script == "effect":
            if custom == "starting_item":
                extras["items"] += [key] * int(value)
            elif custom == "starting_weapon":
                extras["weapons"] += [key] * int(value)
            elif custom == "guaranteed_shop_items":
                extras["always"].append(key)
            elif custom == "specific_items_price":
                extras["prices"].append((key, value))
            elif key == "jellyshield_count":
                pet("jellyshield", value)
            elif custom == "consumable_stats_while_max":
                bonus(key, value, "full_fruit", 0, 9999)
            elif custom == "structures_cooldown_reduction":
                bonus(custom, value)
            elif custom == "upgrade_random_weapon":
                bonus(key, value, "always", 0, 0)
                lines.pop()
                bonus(custom, 1)
                lines.append(("bonus_if_none", stat(key), value))
            elif custom in TIMED:
                bonus(key, value, TIMED[custom])
            elif custom == "gold_on_crit_kill":
                bonus(custom, value)
            elif custom and custom != "die_in_one_hit":
                raise Unsupported(custom)
            elif key == "extra_starting_weapon_choices":
                extras["picks"] += int(value)
            elif not key and "EXPLANATION" in str(effect.get("text_key")):
                return
            elif (key.endswith("_next_wave") and key in IDS and not key.startswith("gain_")) or key == "item_hourglass":
                bonus(key, value, "next_wave")
            elif effect.get("storage_method") == 2:
                bonus(key, value, "set")
            else:
                tree = key == "tree_turrets"
                if tree:
                    turret = self.pack.pick("items", "item_turret")["effects"][0]
                    power("tree", "turret", 1, value, 0, self.structure(turret))
                else:
                    bonus(key, value)
        elif script == "gain_stat_for_every_stat_effect":
            source = effect["stat_scaled"]
            if source in (self.pack.item_ids or {}):
                bonus(key, value, "per_item", self.pack.item_ids[source], effect["nb_stat_scaled"])
                return
            when = "per_basic" if effect.get("perm_stats_only") else "per_stat"
            of = IDS[source] if source in IDS else None
            if of is None:
                if source not in COUNTED:
                    raise Unsupported(source)
                of = 100 + COUNTED.index(source)
            bonus(key, value, when, of, effect["nb_stat_scaled"])
        elif script == "extra_enemy_effect":
            self.pack.bait = effect["extra_group_data"]
            bonus(key, value, "next_wave")
        elif script == "percent_damage_effect" and custom == "enemy_percent_damage_taken" and key == "stat_elemental_damage":
            bonus(custom, value)
            bonus("damage_taken_seconds", effect["duration_secs"])
        elif script == "gain_stat_for_killed_enemies_while_burning":
            bonus(key, effect["value2"], "burn_kills", int(effect["value3"]), value)
        elif script == "stat_gains_modification_effect":
            for name in effect["stats_modified"]:
                bonus(name, value, "gains")
        elif script == "stat_cap_effect":
            bonus(effect["set_cap_to_current_stat"], 0, "cap")
        elif script == "class_bonus_effect":
            if effect["set_id"] not in self.pack.set_ids or effect["stat_name"] not in CLASS_FIELDS:
                raise Unsupported("class bonus")
            lines.append(("bonus", 0, value, WHENS.index("class"), self.pack.set_ids[effect["set_id"]],
                          CLASS_FIELDS.index(effect["stat_name"])))
        elif script == "temp_stats_per_interval_effect":
            bonus(key, value, "timer", 0, effect["interval"])
        elif script == "double_key_value_effect" and custom == "gain_stat_for_equipped_item_with_stat":
            bonus(key, value, "new_item", stat(effect["key2"]))
        elif script == "convert_stat_effect" and custom == "convert_stats_half_wave":
            lines.append(("bonus", stat(key), effect["to_value"] / value * effect["pct_converted"] / 100,
                          WHENS.index("half_wave"), stat(effect["to_stat"]), 0))
        elif script == "convert_stat_effect" and custom == "convert_stats_end_of_wave" and key == "materials":
            bonus(effect["to_stat"], effect["to_value"], "swap_materials", int(effect["pct_converted"]), value)
        elif script == "double_value_effect" and key == "percent_materials":
            bonus(key, value)
            bonus("percent_materials_most", effect["value2"])
        elif script == "double_value_effect":
            if custom == "consumable_stats_while_max":
                bonus(key, value, "full_fruit", 0, effect["value2"])
            elif key in ("hp_regen_bonus", "gain_random_primary_stats_on_go_to_next_wave") or (key in IDS and key in (
                    "giant_crit_damage", "burning_enemy_hp_percent_damage", "remove_speed")):
                bonus(key, value)
            else:
                raise Unsupported(key or custom)
        elif script == "weapon_cooldown_effect":
            bonus(key, value)
        elif script == "chance_stat_damage_effect":
            if custom in STRIKES:
                power(STRIKES[custom], "strike", effect["chance"] / 100, value / 100, stat(key))
            elif custom == "heal_on_dodge":
                power("dodge", "heal", effect["chance"] / 100, value)
            else:
                raise Unsupported(custom)
        elif script == "item_exploding_effect" and key in BLASTS:
            power(BLASTS[key], "explode", effect["chance"], effect["scale"], 0, self.pack.hidden(effect["stats"]))
        elif script == "exploding_effect" or (script == "item_exploding_effect" and not key):
            power("hit", "explode", effect["chance"], effect["scale"])
        elif script == "projectile_effect" and key == "alien_eyes":
            power("every", "shoot", effect["cooldown"], value, 0, self.pack.hidden(effect["weapon_stats"]))
        elif script == "projectile_effect" and key == "projectiles_on_death":
            power("kill", "shoot", 1, value, int(effect.get("auto_target_enemy", True)), self.pack.hidden(effect["weapon_stats"]))
        elif script == "projectiles_on_hit_effect":
            slows = "SLOW" in str(effect.get("key") or effect.get("text_key")).upper()
            power("hit", "slow_shot" if slows else "shoot", 1, value, int(effect.get("auto_target_enemy", True)), self.pack.hidden(effect["weapon_stats"]))
        elif script in ("burning_effect", "burn_chance_effect"):
            power("hit", "burn", effect["burning_data"]["chance"], 0, 0, self.burn(effect["burning_data"]))
        elif script == "gain_stat_every_killed_enemies_effect":
            power("kills", "stat", value, effect["stat_nb"], stat(effect["stat"]))
        elif script == "null_effect" and key in ("gold_on_crit_kill", "bounce_on_crit", "pierce_on_crit"):
            if key == "gold_on_crit_kill":
                power("crit_kill", "gold", value / 100, 1)
            else:
                lines.append(("w", key, float(value)))
        elif script == "weapon_stack_effect" and effect.get("stat_name") == "damage":
            lines.append(("w", "stacks", float(value)))
        elif script == "player_no_hit_effect":
            lines += [("w", "unhurt_damage", float(value)), ("w", "unhurt_every", float(effect["interval"]))]
        elif script == "one_shot_on_hit_effect":
            power("hit", "one_shot", value / 100)
        elif script == "slow_in_zone_effect":
            power("hit", "slow", 1, 0)
        elif script == "weapon_slow_on_hit_effect":
            power("hit", "slow", 1, value, stat(effect["scaling_stat"]))
        elif script == "pet_effect":
            return
        elif tail(effect.get("scene")) in PETS:
            kind = tail(effect["scene"])
            arms = effect.get("weapon_stats")
            burning = [{"script": "burning_effect", "burning_data": effect["burning_data"]}] if effect.get("burning_data") else []
            pet(kind, value, self.pack.pet_arms(arms, burning) if arms else -1, effect)
            other = effect.get("ranged_weapon_stats")
            if other:
                power("start", "pet_arms", 1, 0, PETS.index(kind), self.pack.pet_arms(other, burning))
            blast = effect.get("explosion_effect")
            if blast:
                power("start", "pet_arms", 1, blast["scale"], PETS.index(kind), self.pack.hidden(blast["stats"]))
            mine = effect.get("landmine_effect_stat")
            if mine:
                power("start", "pet_arms", 1, mine["spawn_cooldown"] / 60, PETS.index(kind), self.structure(mine))
        elif script in ("turret_effect", "structure_effect"):
            place = tail(effect.get("scene"))
            action = {"turret": "turret", "flame_turret": "turret", "laser_turret": "turret", "rocket_turret": "turret",
                      "tyler": "turret", "healing_turret": "medic", "garden": "garden", "landmine": "mine"}.get(place)
            if action is None:
                raise Unsupported(place)
            seconds = effect["stats"]["cooldown"] / 60 if action == "garden" else max(0, effect["spawn_cooldown"])
            power("start", action, seconds, max(1, value), 0, self.structure(effect))
        else:
            raise Unsupported(script)

    def structure(self, effect):
        return self.pack.hidden(effect["stats"], effect.get("effects") or [], effect["scene"])

    def burn(self, data):
        return self.pack.hidden({"damage": data["damage"], "scaling_stats": data["scaling_stats"], "cooldown": 60,
                                 "burn_time": data["duration"],
                                 "source": "global burn" if data.get("is_global_burn") else "burn"})

    # ---- words ------------------------------------------------------------------
    def stat_name(self, key):
        return self.names.get(str(key).upper(), self.names.get("EFFECT_" + str(key).upper(), str(key))).lstrip("% ")

    def percent(self, key):
        return "%" if self.names.get(str(key).upper(), "").startswith("%") or key in PERCENT else ""

    def signed(self, key, value):
        return "%+g%s" % (value, self.percent(key))

    def scaling(self, stats):
        parts = ["%d%% %s" % (round(share * 100), self.stat_name(name)) for name, share in stats["scaling_stats"]]
        return ", ".join(parts) if parts else "no scaling"

    def mood(self, effect):
        """+1 for good news, -1 for bad, 0 for neither. effect_sign says if up is good."""
        value = effect.get("value") or 0
        key = str(effect.get("key") or "")
        if key in ("enemy_health", "enemy_damage", "enemy_speed", "number_of_enemies", "items_price", "weapons_price",
                   "next_level_xp_needed", "lose_hp_per_second", "extra_elite_next_wave_chance"):
            value = -value
        if tail(effect["script"]) == "effect":
            return (value > 0) - (value < 0)
        return 0

    def describe(self, effect):
        script, key = tail(effect["script"]), str(effect.get("key") or "").lower()
        text_key = str(effect.get("text_key") or effect.get("key") or "").upper()
        custom, value = str(effect.get("custom_key") or "").lower(), effect.get("value") or 0
        if key in NOT_NEEDED or key == "trees_start_wave" or text_key == "[EMPTY]":
            return None
        text = self.names.get(text_key) or self.names.get("EFFECT_" + text_key)
        if not text:
            return None
        if "{" not in text and script == "effect" and text_key.lower() == key and not text_key.startswith("EFFECT"):
            return "%s %s" % (self.signed(key, value), text.lstrip("% "))
        arg = {0: number(value) + self.percent(key) if key in UNSIGNED or custom in UNSIGNED else self.signed(key, value),
               1: self.stat_name(key)}
        arms = effect.get("weapon_stats") or effect.get("stats")
        if script == "gain_stat_for_every_stat_effect":
            share = "%" if effect["stat_scaled"] == "percent_player_missing_health" else ""
            arg.update({2: number(effect["nb_stat_scaled"]) + share, 3: self.stat_name(effect["stat_scaled"])})
        elif script == "stat_gains_modification_effect":
            arg = {0: self.stat_name(effect["stat_displayed"]), 1: "%g%%" % abs(value)}
        elif script == "class_bonus_effect":
            name = effect["stat_displayed_name"]
            arg = {0: self.signed(name, value), 1: self.stat_name(name), 2: self.set_name(effect["set_id"])}
        elif script == "chance_stat_damage_effect":
            arg = {0: "%d%%" % effect["chance"], 1: number(value) if custom == "heal_on_dodge" else "%d%%" % value,
                   2: self.stat_name(key)}
            if custom != "heal_on_dodge":
                text = text.replace("{1} ({2})", "{1} {2} as")
        elif script == "item_exploding_effect":
            arg = {0: "%d%%" % round(effect["chance"] * 100), 1: number(arms["damage"]), 2: self.scaling(arms)}
        elif script == "exploding_effect":
            arg = {0: "%d%%" % round(effect["chance"] * 100)}
        elif script in ("projectile_effect", "projectiles_on_hit_effect"):
            arg = {0: number(value), 1: number(arms["damage"]), 2: number(arms.get("bounce") or 0),
                   3: self.scaling(arms), 4: number(effect.get("cooldown") or 0)}
        elif script in ("burning_effect", "burn_chance_effect"):
            data = effect["burning_data"]
            arg = {0: number(data["damage"]), 1: number(data["duration"]), 2: self.scaling(data)}
            if script == "burn_chance_effect":
                arg = {0: "%d%%" % round(data["chance"] * 100), 1: arg[0], 2: arg[1], 3: arg[2]}
        elif script == "gain_stat_every_killed_enemies_effect":
            arg = {0: self.signed(effect["stat"], effect["stat_nb"]), 1: self.stat_name(effect["stat"]), 2: number(value)}
        elif script == "null_effect":
            arg = {0: number(value) + ("%" if key == "gold_on_crit_kill" else "")}
        elif script == "weapon_stack_effect":
            arg = {0: "%+g" % value, 1: self.stat_name(effect["stat_displayed_name"]), 2: self.name(effect["weapon_stacked_name"])}
        elif script == "player_no_hit_effect":
            arg = {0: "%+g" % value, 1: number(effect["interval"])}
        elif script == "one_shot_on_hit_effect":
            arg = {0: "%g%%" % value}
        elif script == "weapon_slow_on_hit_effect":
            arg = {0: "%g%%" % value, 1: "1", 2: self.stat_name(effect["scaling_stat"])}
        elif script == "structure_effect":
            arg = {1: number(effect["spawn_cooldown"]), 2: number(arms["damage"]), 3: self.scaling(arms)}
        elif script == "turret_effect":
            arg = {0: number(arms["damage"]), 1: self.scaling(arms), 2: number(arms.get("nb_projectiles") or 1)}
            if tail(effect["scene"]) == "garden":
                arg = {0: number(arms["cooldown"] / 60)}
            for extra in effect.get("effects") or []:
                if extra.get("burning_data"):
                    data = extra["burning_data"]
                    arg = {0: number(data["damage"]), 1: number(data["duration"]), 2: self.scaling(data)}
        elif script == "convert_stat_effect":
            arg = {0: "%g%%" % effect["pct_converted"], 1: self.stat_name(key), 2: self.stat_name(effect["to_stat"]),
                   3: number(value), 4: number(effect["to_value"])}
        elif key == "percent_materials":
            arg = {0: "+%g%%" % value, 2: "+" + number(effect["value2"])}
        elif key == "weapon_slot_upgrades":
            arg = {0: number(value)}
        elif custom == "starting_weapon":
            arg = {0: number(value), 1: self.name(key) + " " + ["I", "II", "III", "IV"][int(key[-1]) - 1 if key[-1] in "1234" else 0]}
        elif custom == "guaranteed_shop_items":
            arg = {0: self.name(key)}
        elif custom == "specific_items_price":
            arg = {0: "%+g%%" % value, 1: self.name(key)}
        elif tail(effect.get("scene")) in PETS:
            def words(stats):
                return (number(stats["damage"]), self.scaling(stats)) if stats else ("", "")
            arms, kind = effect.get("weapon_stats"), tail(effect["scene"])
            arg = dict(enumerate(words(arms)))
            if kind == "bonk_dog":
                more = effect["explosion_effect"]["stats"]
                arg.update({2: number(more["cooldown"] / 60), 3: words(more)[0], 4: words(more)[1]})
            elif kind == "bot_o_mine":
                more = effect["landmine_effect_stat"]
                arg.update({2: number(more["spawn_cooldown"] / 60), 3: words(more["stats"])[0], 4: words(more["stats"])[1]})
            elif kind == "blazemander":
                more, fire = effect["ranged_weapon_stats"], effect["burning_data"]
                arg.update({2: number(fire["damage"]), 3: number(fire["duration"]), 4: self.scaling(fire),
                            5: number(more["cooldown"] / 60), 6: words(more)[0], 7: words(more)[1]})
            elif kind == "lootworm":
                arg = {0: "%g%%" % (effect["double_chance"] * 100)}
        elif script == "percent_damage_effect":
            arg = {0: "%g%%" % value, 1: number(effect["duration_secs"]), 2: self.stat_name(key)}
        elif script == "gain_stat_for_killed_enemies_while_burning":
            arg = {0: number(value), 1: self.stat_name(key), 2: self.signed(key, effect["value2"]), 3: "+" + number(effect["value3"])}
        elif key == "extra_elite_next_wave_chance":
            arg = {0: "%g%%" % value}
        elif key in ("item_hourglass", "gain_random_primary_stats_on_go_to_next_wave"):
            arg = {0: number(value)}
        elif script == "stat_cap_effect":
            arg = {}
        elif script == "weapon_cooldown_effect":
            arg = {0: number(value / 60)}
        elif script == "temp_stats_per_interval_effect":
            arg[2] = number(effect["interval"])
        elif script == "double_key_value_effect":
            arg[3] = self.stat_name(effect["key2"])
        elif script == "double_value_effect":
            arg[2] = number(effect["value2"]) + ("" if custom else "%")
        elif custom == "weapon_scaling_stats":
            arg[0] = "%g%%" % value
        elif custom == "starting_item":
            arg = {0: number(value), 1: self.name(key)}
        elif key in ("no_melee_weapons", "torture", "hit_protection", "piercing", "weapon_slot", "max_melee_weapons"):
            arg[0] = number(value)
        elif key in ("min_weapon_tier", "max_weapon_tier"):
            arg[0] = ["I", "II", "III", "IV"][min(3, int(value))]
        elif key == "pacifist":
            arg[0] = number(value / 100)
        elif key == "cryptid":
            arg[0] = number(value)
        elif key == "hp_start_wave":
            arg[0] = "%d%%" % (100 + value)
        elif key == "burning_cooldown_reduction":
            arg[0] = "%g%%" % abs(value)
        text = re.sub(r"\s*[\[(](?:stops[^)\]]*|\{\d+\})[\])]\s*$", "", text) if script != "turret_effect" else text
        text = re.sub(r"\s*\[\{\d+\}\]", "", text)
        text = re.sub(r"\{(\d+)\}", lambda m: str(arg.get(int(m.group(1)), "")), text)
        return re.sub(r"\s+", " ", text.replace("\n", ". ")).strip()

    def name(self, key):
        key = re.sub(r"_\d+$", "", str(key))
        return self.names.get(key.upper(), key.split("_", 1)[-1].replace("_", " ").title())

    def set_name(self, key):
        entry = self.pack.tables["sets"].get(key)
        return entry["label"] if entry else key
