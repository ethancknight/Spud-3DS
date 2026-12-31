"""Builds data.pak: the only file with game content the 3DS program reads.

Layout: "SPUD", version, text length, texture side, texture length, sound
length (32-bit numbers), then the text, the texture and the sounds. The text
is one fact per line, so it can be read by eye. Lines that describe part of
something (like "w damage 12") belong to the last thing named above them.
"""
import configparser
import math
import re
import struct
import textwrap

from .effects import PETS, IDS, STATS, Effects, Unsupported
from . import shapes, shop
from .goals import KINDS, Goals
from .extract import stem
from .godot_text import Call
from .image import Atlas, read_png, to_3ds
from .project import FileRef, Resource
from .sound import RATE, SoundError, read_wav, to_bytes

VERSION = 9
TILE = 64                   # game units per ground tile
MAX_GROUNDS = 8             # same as in pack.h
SHARP_SHEETS = 6            # same as MAX_SHEETS in pack.h
ICON = 32                   # pixels, for menus
UNIT = "res://entities/units/player/"
PLAYER = UNIT + "player.tscn"
BULLET = "res://projectiles/bullet/frame0001.png"
BULLET_SCENE = "res://projectiles/bullet/bullet_projectile.tscn"
ENEMY_BULLET = "res://projectiles/bullet_enemy/bullet_enemy.png"
SLASH = "res://projectiles/slash/sprites/slash_0003.png"
MATERIAL = "res://items/materials/material_0000.png"
MATERIAL_ICON = "res://items/materials/material_ui.png"
WARNING = "res://entities/birth/entity_birth.png"

WEAPON_FACTS = ("cooldown", "damage", "accuracy", "crit_chance", "crit_damage", "min_range", "max_range",
                "knockback", "lifesteal", "recoil", "recoil_duration", "nb_projectiles", "projectile_spread",
                "piercing", "piercing_dmg_reduction", "bounce", "bounce_dmg_reduction", "projectile_speed",
                "additional_cooldown_every_x_shots", "additional_cooldown_multiplier", "burn_time", "knockback_piercing")
NOTE_WIDTH = 40     # letters in one line of a description
MOVES = {
    "movement_behavior": "still",
    "follow_target_movement_behavior": "chase",
    "target_rand_pos_movement_behavior": "wander",
    "target_rand_pos_around_player_movement_behavior": "circle",
    "follow_rand_pos_around_player_movement_behavior": "shadow",
    "stay_in_range_from_player_movement_behavior": "distance",
    "target_rand_gold_pos_behavior": "eat",
}
ATTACKS = {"attack_behavior": "none", "shooting_attack_behavior": "shoot", "charging_attack_behavior": "charge",
           "spawning_attack_behavior": "spawn"}
ELITES = {"rhino", "boss", "monk", "croc", "colossus", "mantis", "mom", "gargoyle"}
OWN_RULES = {"enemy", "neutral", "looter", "fly", "horned_fly", "healer", "spawner", "buffer", "pursuer",
             "slasher_egg", "evil_mob", "predator", "invoker", "lamprey",
             "bloated_spawner", "corrupted_buffer", "infected_slasher_egg"} | ELITES
# Extra attacks some elites use in each of their states (from the in-game codex).
SHOOTS_1, SHOOTS_2 = "ChargingShootProjectilesBehavior", "ChargingShootProjectilesBehavior2"
EXTRA_ATTACKS = {("rhino", 0): [SHOOTS_1], ("rhino", 1): [SHOOTS_2], ("croc", 0): [SHOOTS_1],
                 ("croc", 1): [SHOOTS_2], ("mantis", 1): [SHOOTS_1], ("lamprey", 0): [SHOOTS_1], ("mom", 1): ["SpawningShootingBehavior"]}
# How much faster or slower they get in later states, and what isn't in the files as data (game wiki).
STATE_SPEED = {("monk", 1): -50, ("monk", 2): 25, ("monk", 3): -50, ("gargoyle", 1): -25, ("gargoyle", 2): -40, ("invoker", 2): 150}
RANDOM_AIM = {("mantis", 0)}
PILLAR = "res://projectiles/pillar_enemy/sprites/bullet_pillar_0003.png"
SOUND_EVENTS = {
    "pickup": ["res://items/materials/water_drop_drip_single_0%d.wav" % n for n in (1, 2, 3)],
    "level": ["res://resources/sounds/level_up.wav"],
    "eat": ["res://items/consumables/fruit/comedy_bite_chew_0%d.wav" % n for n in (1, 2)],
}


class PackError(Exception):
    pass


def found(data, name):
    """Whether a setting is on anywhere inside this data."""
    if isinstance(data, dict):
        return bool(data.get(name)) or any(found(v, name) for v in data.values())
    return isinstance(data, list) and any(found(v, name) for v in data)


def numbers(value, count=2):
    if isinstance(value, Call):
        value = value.args
    if isinstance(value, (list, tuple)) and len(value) >= count:
        return [float(v) for v in value[:count]]
    return [0.0] * count


def show(value):
    if isinstance(value, bool):
        return str(int(value))
    if isinstance(value, float):
        return "%.6g" % value
    return str(value)


class Pack:
    def __init__(self, extractor, settings_path, character):
        self.extractor, self.project = extractor, extractor.project
        self.tables = extractor.tables
        self.settings = configparser.ConfigParser()
        with open(settings_path, encoding="utf-8-sig") as handle:
            self.settings.read_file(handle)
        self.character = character
        self.lines, self.skipped = [], []
        self.atlas, self.sharp, self.offsets = Atlas(), Atlas(), {}      # sharp: the same art twice as big
        self.high = b""
        self.images, self.names = {}, {}
        self.effects, self.hidden_made, self.hidden_ids = Effects(self), [], {}
        self.pets_made, self.item_ids = set(), {}
        self.bait = None            # the group of enemies that Bait brings
        self.sounds, self.sound_ids = bytearray(), {}
        self.scale = self.settings.getint("screen", "tile_pixels") / TILE

    # ---- helpers ---------------------------------------------------------
    def line(self, *values):
        self.lines.append(" ".join(show(v).replace("\n", " ") for v in values))

    def pick(self, table, key):
        if key not in self.tables[table]:
            raise PackError("There is no '%s' in %s." % (key, table))
        return self.tables[table][key]

    def image(self, path):
        if path not in self.images:
            if not path or not self.project.exists(path):
                raise PackError("Missing art: %s" % path)
            self.images[path] = read_png(self.project.disk_path(path))
        return self.images[path]

    def shrink(self, name, picture, width, height, solid=False):
        """Adds a picture to both sizes of art. The sharp one is never bigger than the original."""
        small = max(1, round(width)), max(1, round(height))
        self.atlas.add(name, picture.resized(*small), solid)
        self.sharp.add(name, picture.resized(max(small[0], min(picture.width, small[0] * 2)),
                                             max(small[1], min(picture.height, small[1] * 2))), solid)

    def sprite(self, path, name=None, part=None, grow=1.0):
        """Adds trimmed, shrunk art once and returns its name."""
        key = (path, part, grow)
        if key in self.names and name is None:
            return self.names[key]
        name = name or "a%d" % len(self.names)
        self.names[key] = name
        picture = self.image(path)
        x0, y0, full_w, full_h = part or (0, 0, picture.width, picture.height)
        picture = picture.crop(x0, y0, full_w, full_h)
        x, y, w, h = picture.bounds()
        self.shrink(name, picture.crop(x, y, w, h), w * grow * self.scale, h * grow * self.scale)
        self.offsets[name] = tuple(
            v * grow for v in (x + w / 2 - full_w / 2, y + h / 2 - full_h / 2, w, h))
        return name

    def icon(self, path):
        key = (path, "icon")
        if key not in self.names:
            self.names[key] = "i%d" % len(self.names)
            picture = self.image(path)
            x, y, w, h = picture.bounds()
            size = ICON / max(w, h)
            self.shrink(self.names[key], picture.crop(x, y, w, h), w * size, h * size)
        return self.names[key]

    def sound(self, path):
        """Adds a sound once. Returns its number, or None if it can't be used."""
        if path not in self.sound_ids:
            self.sound_ids[path] = None
            if path and self.project.exists(path):
                try:
                    data = to_bytes(read_wav(self.project.disk_path(path)))
                except SoundError as problem:
                    self.skipped.append("Sound %s" % problem)
                else:
                    self.sound_ids[path] = sum(1 for n in self.sound_ids.values() if n is not None)
                    self.line("sound", len(self.sounds), len(data) // 2)
                    self.sounds += data
        return self.sound_ids[path]

    def color(self, name, scene_path, node):
        scene = self.project.scene(scene_path)
        color = scene.nodes.get(node, {}).get("modulate") if scene else None
        values = numbers(color, 3) if color else [1.0, 1.0, 1.0]
        self.line(name, *(round(min(1.0, v) * 255) for v in values))

    def perks(self, converted):
        """Writes what an item, weapon or character does, and its description."""
        rows, notes, _ = converted
        for row in rows:
            self.line(*row)
        for mood, text in notes:
            for part in textwrap.wrap(text, NOTE_WIDTH):
                self.line("note", mood, part)

    def understand(self, table):
        """What each entry does. Entries with something not covered yet are left out."""
        found, missing = {}, []
        for key, entry in self.tables[table].items():
            if table in ("items", "upgrades") and not entry["can_be_looted"]:
                continue
            try:
                found[key] = self.effects.convert(entry)
            except Unsupported:
                missing.append(entry["label"])
        if missing:
            self.skipped.append("%d of %d %s: %s" % (len(missing), len(self.tables[table]), table, ", ".join(missing)))
        return found

    # ---- contents ----------------------------------------------------------
    def build(self):
        for section in self.settings.sections():
            for name, value in self.settings.items(section):
                try:
                    self.line("setting", name, float(value))
                except ValueError:
                    raise PackError("settings.ini: %s should be a number" % name)
        self.line("setting", "scale", self.scale)
        blast = shapes.circle(self.project, "res://projectiles/explosion.tscn", "Hitbox/Collision")
        if blast:
            self.line("setting", "blast_radius", blast)
        text = self.project.read(shop.SOURCE) or ""
        for name, value in shop.numbers(text).items():
            self.line("setting", name, value)
        for path, wanted in shop.MORE_NUMBERS.items():
            for name, value in shop.numbers(self.project.read(path) or "", wanted).items():
                self.line("setting", name, value)
        self.item_groups = shop.item_groups(text)
        self.boosted_tags = shop.numbers(text, {"BOOSTED_WANTED_ITEM_TAG": "boost"}).get("boost", 0.1)
        if self.item_groups is None:
            self.item_groups = {}
            self.skipped.append("Item groups that some characters never see in the shop")
        self.line("sound_rate", RATE)
        for number, stat in enumerate(STATS):
            self.line("stat_name", number, self.extractor.names.get("STAT_" + stat.upper(), stat.title()))
        self.zone()
        self.player()
        self.sets()
        self.weapons()
        self.goods("item", "items")
        self.goods("upgrade", "upgrades")
        self.characters()
        self.goals()
        for _, made in sorted(self.hidden_made):        # in number order, after every real weapon
            self.lines += made
        self.waves()
        self.pickups()
        for event, paths in SOUND_EVENTS.items():
            self.event(event, paths)

        sheet, spots = self.atlas.pack()
        sharp, places = self.sharp.pack_sheets(sheet.width, SHARP_SHEETS)
        sizes = {name: (image.width, image.height) for name, image, _ in self.sharp.entries}
        for name, image, _ in self.atlas.entries:
            size = self.offsets.get(name, (0.0, 0.0, image.width / self.scale, image.height / self.scale))
            self.line("sprite", name, *spots[name], image.width, image.height, *size)
            self.line("sharp", *places[name], *sizes[name])
        text = ("\n".join(self.lines) + "\n").encode("utf-8")
        texture = to_3ds(sheet)
        mark = 2166136261           # the 3DS works this out too, so it knows both files belong together
        for byte in text:
            mark = (mark ^ byte) * 16777619 & 0xffffffff
        self.high = struct.pack("<4s3I", b"SHRP", mark, sheet.width, len(sharp)) + b"".join(map(to_3ds, sharp))
        return struct.pack("<4s5I", b"SPUD", VERSION, len(text), sheet.width, len(texture), len(self.sounds)) \
            + text + texture + bytes(self.sounds)

    def event(self, name, paths, loudness=0.0):
        numbers_ = [n for n in map(self.sound, paths) if n is not None]
        if numbers_:
            self.line("event", name, 10 ** (loudness / 20), *numbers_[:3])

    def zone(self):
        zone = self.pick("zones", "0")
        self.line("zone", zone["width"] * TILE, zone["height"] * TILE, zone["label"])
        pixels, made = round(TILE * self.scale), 0
        for ground in zone["default_backgrounds"][:MAX_GROUNDS]:
            tiles, count, tally = self.image(ground["tiles_sprite"]), 0, {}
            for y in range(0, tiles.height - TILE + 1, TILE):
                for x in range(0, tiles.width - TILE + 1, TILE):
                    name = "ground_%d" % (made + count)
                    self.shrink(name, tiles.crop(x, y, TILE, TILE), pixels, pixels, True)
                    self.offsets[name] = (0.0, 0.0, TILE, TILE)
                    count += 1
            for i in range(0, len(tiles.data), 4):
                color = bytes(tiles.data[i:i + 3])
                tally[color] = tally.get(color, 0) + 1
            self.line("ground", made, count, *max(tally, key=tally.get), *(round(c * 255) for c in ground["outline_color"][:3]))
            made += count

    def player(self):
        scene = self.project.scene(PLAYER)
        base = self.project.resource(UNIT + "player_stats.tres")
        if scene is None or base is None:
            raise PackError("The player files are missing from the project.")
        nodes = scene.nodes

        def at(path):
            return numbers(nodes.get(path, {}).get("position"))

        def radius(path):
            shape = nodes.get(path, {}).get("shape")
            if not isinstance(shape, Resource) or shape.get("radius") is None:
                raise PackError("The player scene has no size for %s." % path)
            return shape.get("radius")

        self.line("player_speed", base.get("speed"))
        self.line("player_body", radius("Collision"))
        hurt = [a + b for a, b in zip(at("Hurtbox"), at("Hurtbox/Collision"))]
        self.line("player_hurt", *hurt, radius("Hurtbox/Collision"))
        self.line("player_pickup", radius("ItemAttractArea/CollisionShape2D"),
                  radius("ItemPickupArea/CollisionShape2D"))
        self.line("player_center", *at("Animation"))
        for count, word in enumerate(("One", "Two", "Three", "Four", "Five", "Six"), 1):
            for slot in range(1, count + 1):
                spot = at("Weapons/%s/Attach%d" % (word, slot))
                self.line("hold", count, slot, *(a + b for a, b in zip(at("Weapons"), spot)))

        legs = nodes.get("Animation/Legs/LegL/Sprite", {}).get("texture")
        path = legs.path if isinstance(legs, FileRef) else UNIT + "legs.png"
        picture = self.image(path)
        half = picture.width // 2
        for side in ("L", "R"):
            node = "Animation/Legs/Leg" + side
            frame = int(nodes.get(node + "/Sprite", {}).get("frame") or 0)
            self.line("player_leg", self.sprite(path, part=(half * frame, 0, half, picture.height)),
                      *at(node), *at(node + "/Sprite"))

    def sets(self):
        self.set_ids = {}
        for key, entry in self.tables["sets"].items():
            effects = [(index + 2, e) for index, group in enumerate(entry["set_bonuses"]) for e in group]
            if any(e["key"] not in IDS or e["custom_key"] for _, e in effects):
                self.skipped.append("Weapon class %s" % entry["label"])
                continue
            self.set_ids[key] = len(self.set_ids)
            self.line("set", entry["label"])
            for need, effect in effects:
                self.line("set_bonus", need, IDS[effect["key"]], effect["value"])

    def bullet_art(self, scene_path):
        path = BULLET
        scene = self.project.scene(scene_path) if scene_path and scene_path != BULLET_SCENE else None
        spot = "Sprite" if scene and "Sprite" in scene.nodes else "Contents/Sprite"
        texture = scene.nodes.get(spot, {}).get("texture") if scene else None
        if isinstance(texture, FileRef) and self.project.exists(texture.path):
            path = texture.path
        return self.sprite(path)

    def weapon_facts(self, stats, scene_path=None):
        for name in WEAPON_FACTS:
            if stats.get(name):
                self.line("w", name, float(stats[name]))
        shot = stats.get("projectile_scene")
        beam = shapes.box(self.project, shot, "Contents/Hitbox/Collision")
        for name, value in (("hit_radius", shapes.circle(self.project, shot, "Hitbox/Collision")),
                            ("slow_radius", shapes.circle(self.project, shot, "SlowHitbox/Collision")),
                            ("beam", beam and beam[1]),
                            ("beam_time", beam and shapes.moments(self.project, shot, "fire").get("length", [None])[0])):
            if value:
                self.line("w", name, float(value))
        if stats.get("can_bounce") is False:
            self.line("w", "never_bounces", 1)
        area = shapes.swing_area(self.project, scene_path)
        if area:
            self.line("w_area", *area)
        for name, key in (("alternates", "alternate_attack_type"), ("hits_twice", "deal_dmg_on_return"), ("faster_with_range", "increase_projectile_speed_with_range")):
            if stats.get(key):
                self.line("w", name, 1)
        self.line("w", "loudness", 10 ** ((stats.get("sound_db_mod") or 0) / 20))
        sounds = stats.get("shooting_sounds") or []
        if sounds and not any(path.lower().endswith(".wav") for path in sounds):    # Fireball's is an MP3, so borrow another fire sound
            sounds = self.tables["weapons"].get("weapon_flamethrower_2", {}).get("stats", {}).get("shooting_sounds") or []
        for path in sounds[:2]:
            if self.sound(path) is not None:
                self.line("w_sound", self.sound(path))
        for stat, share in stats["scaling_stats"]:
            if stat not in IDS:
                raise PackError("A weapon grows with '%s', which the 3DS version doesn't know." % stat)
            self.line("w_scaling", IDS[stat], share)

    def weapons(self):
        usable, families = {}, {}
        self.families = {}
        for key, gun in self.tables["weapons"].items():
            scene = gun["scene_info"]
            if scene and scene["sprite"]:
                usable[key] = len(usable)
            else:
                self.skipped.append("Weapon %s: its scene can't be read" % gun["label"])
        self.weapon_ids = usable
        effects = self.understand("weapons")
        for key in usable:
            gun = self.tables["weapons"][key]
            stats, scene = gun["stats"], gun["scene_info"]
            family = self.families[key] = families.setdefault(gun["weapon_id"], len(families))
            better = gun["upgrades_into"]["ref"] if isinstance(gun["upgrades_into"], dict) else None
            melee, ready = gun["type"] == 0, key in effects
            self.line("weapon", family, gun["tier"] if ready else -1, gun["value"], usable.get(better, -1), melee,
                      stats.get("attack_type") == 1, self.sprite(scene["sprite"]), self.icon(gun["icon"]),
                      "-" if melee else self.bullet_art(stats.get("projectile_scene")), gun["label"])
            self.weapon_facts(stats, gun["scene"] if melee else None)
            for ref in gun["sets"]:
                if ref["ref"] in self.set_ids:
                    self.line("w_set", self.set_ids[ref["ref"]])
            empty = stats.get("custom_on_cooldown_sprite")
            if empty and self.project.exists(empty):
                self.line("w_empty", self.sprite(empty))
            if ready:
                rows, notes, extras = effects[key]
                self.perks((rows, self.weapon_notes(stats) + notes, extras))
            self.line("w_offset", *(-v for v in scene["attach_position"]))
            self.line("w_art", *scene["sprite_position"])
            self.line("w_muzzle", *(a + b for a, b in zip(scene["sprite_position"], scene["muzzle_position"])))

    def weapon_notes(self, stats):
        """What the game says about a weapon that isn't one of its listed effects."""
        names, notes = self.extractor.names, []
        every = stats.get("additional_cooldown_every_x_shots") or -1
        if every > 0 and "ADDITIONAL_COOLDOWN_EVERY_X_SHOTS" in names:      # the 3DS fills in {0}, the time
            notes.append((0, names["ADDITIONAL_COOLDOWN_EVERY_X_SHOTS"].replace("{1}", "%d" % every)))
        if stats.get("alternate_attack_type") and "ALTERNATES_ATTACK_TYPE" in names:
            notes.append((0, names["ALTERNATES_ATTACK_TYPE"]))
        return notes

    def hidden(self, stats, effects=(), scene_path=None):
        """A weapon you never hold: what a turret, an explosion or an item's shots use."""
        name = str((stats.get("source"), stats.get("damage"), stats.get("burn_time"), stats["scaling_stats"], scene_path))
        if name in self.hidden_ids:
            return self.hidden_ids[name]
        rows, _, _ = self.effects.convert({"effects": list(effects)})       # may add hidden weapons itself
        number_ = self.hidden_ids[name] = len(self.weapon_ids) + len(self.hidden_ids)
        art = "-"
        if scene_path:
            scene = self.project.scene(scene_path)
            texture = scene.nodes.get("Animation/Sprite", {}).get("texture") if scene else None
            if not isinstance(texture, FileRef):
                raise Unsupported("no picture for %s" % scene_path)
            art = self.sprite(texture.path)
        kept, self.lines = self.lines, []
        self.line("weapon", -1, -1, 0, -1, False, False, art, "-", self.bullet_art(stats.get("projectile_scene")), "-")
        self.weapon_facts(stats)
        if scene_path:
            pressed = shapes.capsule(self.project, scene_path, "Area2D/CollisionShape2D")
            if pressed:
                self.line("w", "press_length", pressed[0])
                self.line("w", "press_radius", pressed[1])
            self.line("w", "hits_trees", shapes.reacts_to_trees(self.project, scene_path))
        for row in rows:
            self.line(*row)
        sounds = [row for row in self.lines if row.startswith("sound ")]    # new sounds can go anywhere before use
        self.hidden_made.append((number_, [row for row in self.lines if not row.startswith("sound ")]))
        self.lines = kept + sounds
        return number_

    def goods(self, word, table):
        """Items and level upgrades have the same shape."""
        effects, ids = self.understand(table), {}
        for key, converted in effects.items():
            entry = self.tables[table][key]
            ids[key] = len(ids)
            self.line(word, entry["tier"], entry["value"], entry["max_nb"], self.icon(entry["icon"]), entry["label"])
            self.perks(converted)
        if word == "item":
            self.item_ids = ids
        else:
            self.upgrade_ids = ids

    def shop_rules(self, hero):
        """Items this character sees more often, and items and upgrades it never sees."""
        items, wanted = self.tables["items"], set(hero["wanted_tags"] or [])
        def names(refs):
            return {r["ref"] if isinstance(r, dict) else str(r) for r in refs or []}
        banned = names(hero["banned_items"])
        for group in hero["banned_item_groups"] or []:
            if self.item_groups and group not in self.item_groups:
                raise PackError("%s can't find the item group '%s'." % (hero["label"], group))
            banned.update(self.item_groups.get(group, []))
        for key, number_ in self.item_ids.items():
            if key in banned:
                self.line("c_ban", number_)
            elif wanted & set(items[key]["tags"] or []):
                self.line("c_want", number_)
        never = names(hero["banned_upgrades"])
        for key, number_ in self.upgrade_ids.items():
            if self.tables["upgrades"][key]["upgrade_id"] in never:
                self.line("c_no_upgrade", number_)

    def characters(self):
        effects, self.hero_ids = self.understand("characters"), {}
        if self.character not in effects:
            raise PackError("The character '%s' can't be used." % self.character)
        for key in sorted(effects, key=lambda k: k != self.character):
            hero, extras = self.tables["characters"][key], effects[key][2]
            gifts_to_pick = [self.item_ids.get(i["ref"]) for i in hero["starting_items"] if isinstance(i, dict) and "ref" in i]
            guns = [self.weapon_ids.get(w["ref"]) for w in hero["starting_weapons"] if isinstance(w, dict) and "ref" in w]
            gifts = [self.item_ids.get(i) for i in extras["items"]]
            held = [self.weapon_ids.get(w) for w in extras["weapons"]]
            if None in gifts or None in held:
                self.skipped.append("Character %s" % hero["label"])
                continue
            self.hero_ids[key] = len(self.hero_ids)
            self.line("character", self.icon(hero["icon"]), extras["picks"], hero["label"])
            self.perks(effects[key])
            self.shop_rules(hero)
            if any(e["key"] == "boosted_wanted_item_tag" for e in hero["effects"]):
                self.line("c_tag_chance", self.boosted_tags)
            for key_ in extras["always"]:
                self.line("c_always", self.item_ids[key_])
            for key_, percent in extras["prices"]:
                self.line("c_price", self.item_ids[key_], percent)
            for word, ids in (("c_choice_item", gifts_to_pick), ("c_choice", guns), ("c_item", gifts), ("c_weapon", held)):
                for number_ in ids:
                    if number_ is not None:
                        self.line(word, number_)
            parts = [(UNIT + "potato.png", 0)] + [(p["sprite"], p["depth"]) for p in hero["item_appearances"] if p["sprite"]]
            for path, _ in sorted(parts, key=lambda p: p[1]):
                self.line("c_part", self.sprite(path))

    def goals(self):
        """What has to be done to unlock things. Without a way to unlock it, something isn't locked."""
        goals = Goals(self.extractor.challenges, self.tables, self.extractor.names)
        numbers_, opened = {"items": self.item_ids, "characters": self.hero_ids, "weapons": self.families}, set()
        for goal in goals.found:
            table, key = goal["reward"]["table"], goal["reward"]["ref"]
            family = self.families.get(key) if table == "weapons" else key
            if key not in numbers_[table] or (table, family) in opened or self.tables[table][key].get("unlocked_by_default"):
                continue
            about = {"item": self.item_ids, "win_as": self.hero_ids}.get(KINDS[goal["kind"]], {})
            needs = [self.item_ids.get(n) for n in goal["needs"]]
            if (goal["target"] != -1 and goal["target"] not in about) or None in needs:
                goals.unknown.append(goal["name"])
                continue
            opened.add((table, family))
            self.line("goal", goal["key"], goal["kind"], goal["first"], goal["second"], goal["stat"],
                      about.get(goal["target"], -1), ("items", "weapons", "characters").index(table), numbers_[table][key], goal["name"])
            for part in textwrap.wrap(goal["text"], NOTE_WIDTH, break_on_hyphens=False):
                self.line("goal_text", part)
            for need in needs:
                self.line("goal_need", need)
        self.goal_count = len(opened)
        if goals.unknown:
            self.skipped.append("%d challenges, so what they unlock is there from the start: %s" % (len(goals.unknown), ", ".join(goals.unknown)))
        free = [e["label"] for t in ("items", "characters") for k, e in self.tables[t].items()
                if k in numbers_[t] and not e.get("unlocked_by_default") and (t, k) not in opened]
        if free and self.extractor.challenges:
            self.skipped.append("A challenge for %s, unlocked from the start" % ", ".join(free))

    # ---- enemies and waves ---------------------------------------------------
    def plan(self, enemy, prefix=""):
        """(movement, attacks) of an enemy, or of one of its later states."""
        def mine(rows):
            return [r for r in rows if r["node"] in (prefix + "MovementBehavior", prefix + "AttackBehavior")]
        return mine(enemy["movement"]), mine(enemy["attacks"])

    def supported(self, enemy):
        """Why an enemy can't be used yet, or None if it can."""
        if stem(enemy["script"]) not in OWN_RULES:
            return "has behavior of its own"
        moves, attacks = self.plan(enemy)
        if enemy["kinds"][0] == "neutral" and stem(enemy["script"]) != "neutral":
            return "has behavior of its own"
        if any(stem(m["script"]) not in MOVES for m in moves):
            return "moves in a way that isn't written yet"
        if any(stem(a["script"]) not in ATTACKS for a in attacks):
            return "attacks in a way that isn't written yet"
        for shape in ("Hurtbox/Collision", "Hitbox/Collision"):
            if "radius" not in enemy["shapes"].get(shape, {}) and enemy["kinds"][0] != "neutral":
                return "has an unusual shape"
        return None

    def kind(self, key):
        """Adds an enemy once. Returns its number, or None if unsupported."""
        if key in self.kinds:
            return self.kinds[key]
        enemy = self.tables["enemies"].get(key)
        reason = self.supported(enemy) if enemy else "was not found"
        if reason:
            self.kinds[key] = None
            self.skipped.append("Enemy %s: %s" % (enemy["label"] if enemy else key, reason))
            return None
        rule, settings = stem(enemy["script"]), enemy["settings"]
        child = self.spawned(settings["enemy_to_spawn"]) if rule in ("spawner", "bloated_spawner") else None
        spawns = {}         # attack node -> what it spawns; these must be added first
        for attack in enemy["attacks"]:
            if stem(attack["script"]) == "spawning_attack_behavior":
                spawns[attack["node"]] = self.spawned(attack["settings"]["enemy_to_spawn"])
        number = self.kinds[key] = self.kind_count
        self.kind_count += 1
        stats, areas = enemy["stats"], enemy["shapes"]
        scene = self.project.scene(enemy["source"])
        if scene is None:
            raise PackError("Missing enemy file: %s" % enemy["source"])

        def at(path):
            return numbers(scene.nodes.get(path, {}).get("position"))

        self.line("enemy", self.sprite(enemy["sprite"]), enemy["label"].replace("_", " ").title())
        for name in ("health", "health_increase_each_wave", "speed", "speed_randomization", "damage",
                     "damage_increase_each_wave", "value", "knockback_resistance", "armor", "base_drop_chance",
                     "item_drop_chance", "always_drop_consumables"):
            self.line("e", name, float(stats[name]))
        for name, holder in (("e_hurt", "Hurtbox"), ("e_hit", "Hitbox")):
            shape = areas.get(holder + "/Collision", {})
            spot = [a + b for a, b in zip(at(holder), shape.get("position", (0, 0)))]
            self.line(name, *spot, shape.get("radius", 0))
        self.line("e", "body", areas.get("Collision", {}).get("radius", 16))
        self.line("e_center", *(a + b for a, b in zip(at("Animation"), at("Animation/Sprite"))))
        kinds = enemy["kinds"]
        self.line("e", "is_boss", "boss" in kinds or "elite" in kinds)
        self.line("e", "is_tree", rule == "neutral")
        self.line("e", "is_flying", bool(settings.get("is_flying")))
        self.line("e", "never_drops", not stats.get("can_drop_consumables", True))
        self.line("e", "never_buffed", not settings.get("can_be_boosted", True))
        self.line("e", "leaves_first", bool(settings.get("to_be_removed_in_priority")))
        self.line("e", "shots_vanish", found(enemy, "delete_projectile_on_death"))

        aura = areas.get("BoostZone/BoostCollision", {}).get("radius", 0)
        if rule in ("fly", "horned_fly"):
            self.line("e", "shoot_when_hit", settings["proj_chance"])
        elif rule == "healer":
            self.line("e", "heal", settings["heal"])
            self.line("e", "heal_per_wave", settings["heal_increase_each_wave"])
            self.line("e", "aura", aura)
        elif rule in ("buffer", "corrupted_buffer"):
            self.line("e", "buff_every", settings["boost_cooldown"])
            self.line("e", "buff_count", settings["nb_entities_boosted_at_once"])
            for name in ("hp", "damage", "speed"):
                self.line("e", "buff_" + name, settings[name + "_boost"])
            self.line("e", "aura", aura)
        elif rule == "pursuer":
            self.line("e", "hurry_every", settings["boost_cooldown"])
            self.line("e", "hurry_speed", settings["speed_on_boost"])
            self.line("e", "hurry_most", settings["max_boosts"])
        elif child is not None:
            self.line("e", "leaves_kind", child)
            text = self.extractor.names.get(enemy["id"].upper() + "_BEHAVIOUR_DESCRIPTION", "")
            count = re.search(r"[Ss]pawns (\d+)", text)
            self.line("e", "leaves_count", int(count.group(1)) if count else self.settings.getint("enemies", "spawner_count"))
        elif rule == "evil_mob":
            self.line("e", "eats", self.settings.getfloat("enemies", "gobbler_meal"))
            self.line("e", "eats_slower", settings["decrease_speed_by_evolve"])
            for number_ in (1, 2):
                self.line("e_grown", self.sprite(enemy["source"].replace(".tscn", "_%d.png" % number_)))
            self.line("e", "eats_health", self.settings.getfloat("enemies", "gobbler_health"))
        elif rule in ("slasher_egg", "infected_slasher_egg"):
            self.line("e", "hatches", 1)

        states = sorted({m["node"].split("/")[1] for m in enemy["movement"] if m["node"].startswith("States/")})
        for number_, prefix in enumerate([""] + ["States/%s/" % name for name in states]):
            moves, attacks = self.plan(enemy, prefix)
            extra = EXTRA_ATTACKS.get((enemy["id"], number_), [])
            attacks += [a for name in extra for a in enemy["attacks"] if a["node"] == name]
            pose = shapes.moments(self.project, enemy["source"], "shoot")
            windup, whole = pose.get("shoot", [None])[0], pose.get("length", [None])[0]
            self.behavior(moves, attacks, spawns, windup, whole, (enemy["id"], number_) in RANDOM_AIM)
            if number_:
                state = shapes.node(self.project, enemy["source"], prefix[:-1])
                seconds = state.get("timer_start") or self.settings.getfloat("enemies", "boss_change_seconds")
                self.line("e_state", float(state.get("hp_start") or 0), float(seconds), STATE_SPEED.get((enemy["id"], number_), 0))
        if rule == "predator":
            pivot = shapes.node(self.project, enemy["source"], "Pivot")
            self.line("e", "orbit_speed", float(pivot.get("rotation_speed") or 1.2))
            self.line("e", "orbit_radius", shapes.circle(self.project, "res://projectiles/bullet_enemy/enemy_projectile.tscn", "Hitbox/Collision") or 17)
            for path in [n for n in scene.nodes if n.startswith("Pivot/EnemyProjectile") and "/" not in n[6:]][:12]:
                bullet = scene.nodes[path]
                self.line("e", "orbit_damage", float(bullet.get("damage") or 1))
                self.line("e", "orbit_growth", float(bullet.get("damage_increase_each_wave") or 0))
                self.line("e_orbit", float(bullet.get("min_target_distance") or 250))
            self.pending.append(("orbit_art", self.sprite(ENEMY_BULLET)))
        return number

    def spawned(self, target):
        """An enemy that another enemy creates. It may not appear in any wave."""
        if isinstance(target, dict):
            return self.kind(target["ref"])
        if stem(target) not in self.tables["enemies"]:
            self.extractor.enemy(FileRef(target, "PackedScene"), "spawned", target)
        return self.kind(stem(target))

    def behavior(self, moves, attacks, spawns=None, windup=None, whole=None, random_aim=False):
        move = moves[0] if moves else {"script": "movement_behavior.gd", "settings": {}}
        s = move["settings"]
        self.line("e_move", MOVES[stem(move["script"])], s.get("range_around_player", s.get("target_range", 0)),
                  s.get("range_randomization", s.get("target_range_randomization", 0)), bool(s.get("allow_within")))
        for attack in attacks:
            how, s = ATTACKS[stem(attack["script"])], attack["settings"]
            if how == "none":
                continue
            if how == "spawn":
                if (spawns or {}).get(attack["node"]) is None:
                    continue
                self.line("e_attack", how, "-")
                self.line("a", "spawns", spawns[attack["node"]])
                self.line("a", "number_projectiles", s["nb_to_spawn"])
                self.line("a", "area", s.get("spawn_in_radius_around_unit") or 0)
            elif how == "charge":
                self.line("e_attack", how, "-")
            else:
                scene = s.get("projectile_scene")
                scene = str(scene[0] if isinstance(scene, list) and scene else scene)
                pillar = PILLAR if self.project.exists(PILLAR) else ENEMY_BULLET
                self.line("e_attack", how, self.sprite(
                    SLASH if "slash" in scene else pillar if "pillar" in scene else ENEMY_BULLET))
                self.line("a", "area", s.get("projectile_spawn_spread") or 0)
                radius, hurts = shapes.circle(self.project, scene, "Hitbox/Collision"), shapes.hurting_time(self.project, scene)
                if radius:
                    self.line("a", "hit_radius", radius)
                if hurts:
                    self.line("a", "hurts_after", hurts[0])
                    self.line("a", "hurts_for", hurts[1])
                if "slash" in scene:            # as long and thin as its picture, some start further out
                    self.line("a", "long", 122)
                    self.line("a", "ahead", 165 if "slash_projectile_2" in scene else 0)
                for name, setting in (("on_target", "spawn_projectiles_on_target"),
                                      ("in_ring", "projectile_spawn_only_on_borders"),
                                      ("outward", "shoot_away_from_unit"),
                                      ("one_direct", "atleast_one_projectile_on_target"),
                                      ("along_move", "shoot_in_unit_direction"),
                                      ("from_unit", "aim_from_unit"),
                                      ("turns_art", "rotate_projectile")):
                    if s.get(setting):
                        self.line("a", name, 1)
                spots = s.get("specific_degrees_spawns") or []
                if s.get("shoot_from_proj_pos_towards_player") and len(spots) == 2:
                    self.line("a", "spot_a", math.radians(spots[0]))
                    self.line("a", "spot_b", math.radians(spots[1]))
                    self.line("a", "from_spots", 1)
                if random_aim:
                    self.line("a", "random_direction", 1)
                if attack["node"].startswith("ChargingShoot"):
                    self.line("a", "mid_charge", 1)
                if attack["node"].startswith("SpawningShoot"):
                    self.line("a", "with_spawn", 1)
            if windup:
                self.line("a", "windup", windup)
                self.line("a", "rest", max(0, (whole or 0) - windup))
            if not s.get("max_range"):
                self.line("a", "max_range", 99999)
            for name in ("cooldown", "max_cd_randomization", "min_range", "max_range", "attack_anim_speed",
                         "projectile_speed", "damage", "damage_increase_each_wave", "number_projectiles",
                         "projectile_spread", "constant_spread", "random_direction", "charge_duration",
                         "charge_speed", "initial_cooldown"):
                if s.get(name):
                    self.line("a", name, float(s[name]))

    def group(self, group):
        units = [(self.kind(u["enemy"]), u) for u in group["units"] if u["enemy"]]
        units = [(number, u) for number, u in units if number is not None]
        if not units:
            return
        self.pending.append(("group", group["spawn_chance"], group["spawn_timing"], group["repeating"],
                             group["repeating_interval"], group["reduce_repeating_interval"],
                             group["min_repeating_interval"], group["area"], group["spawn_edge_of_map"],
                             group["spawn_dist_away_from_edges"], group["min_difficulty"],
                             min(group["max_difficulty"], 99), group.get("min_wave", 0), min(group.get("max_wave", 9999), 9999),
                             bool(group.get("prevent_if_elite") or group.get("prevent_if_horde"))))
        for number, unit in units:
            self.pending.append(("unit", number, unit["min_number"], unit["max_number"], unit["spawn_chance"]))

    def waves(self):
        """Enemies are written before the waves that use them."""
        self.kinds, self.kind_count, self.pending = {}, 0, []
        zone = self.pick("zones", "0")
        self.pending.append(("every_wave",))
        for group in zone["groups_data_in_all_waves"]:
            self.group(group)
        for wave in zone["waves"]:
            self.pending.append(("wave", wave["wave_duration"], wave["max_enemies"]))
            for group in wave["groups"]:
                self.group(group)
        for word, table in (("boss", "bosses"), ("elite", "elites")):
            for boss in zone[table]:
                number = self.kind(boss["enemy"])
                if number is not None:
                    self.pending.append((word, number))
        if self.kinds.get("looter") is not None:
            self.pending.append(("looter", self.kinds["looter"]))
        self.pending.append(("horde_wave",))
        for group in zone["horde_groups"]:
            self.group(group)
        if self.bait:
            self.pending.append(("bait_wave",))
            self.group(dict(self.bait, units=[dict(unit, enemy=stem(unit["unit_scene"])) for unit in self.bait["wave_units_data"]]))
        for entry in sorted(self.tables["difficulties"].values(), key=lambda e: e["value"]):
            effects = {str(e["key"]).lower(): e["value"] for e in entry["effects"]}
            special = 3 if "effect_more_elites" in effects else 1 if "effect_elites" in effects else 0
            self.pending.append(("danger", effects.get("danger_enemy_health", 0), effects.get("danger_enemy_damage", 0),
                                 special, effects.get("double_boss", 0), effects.get("danger_enemy_speed", 0),
                                 effects.get("inflation_modifier", 0), effects.get("fog_of_war_event", 0),
                                 effects.get("bullet_hell_event", 0)))
        for word, table in (("endless", "endless_enemy_scenes"), ("endless_nightmare", "endless_nightmare_enemy_scenes")):
            for name in zone[table]:
                number = self.kind(name)
                if number is not None:
                    self.pending.append((word, number))
        self.hail()
        for row in self.pending:
            self.line(*row)
        first = next((e for e in self.tables["enemies"].values() if e["settings"].get("hurt_sounds")), None)
        if first:
            self.event("hit", first["settings"]["hurt_sounds"][:3], -8)
            self.event("crit", first["settings"]["crit_sounds"][:2], -10)
            self.event("ouch", first["settings"]["hurt_sounds"][3:5])

    def hail(self):
        """Nightmare's patterns of shots that fly across the map."""
        folder = "res://projectiles/bullet_hells/"
        for side in ("Bottom", "Left", "Right", "Top"):
            for number in ("", "_2", "_3"):
                scene = self.project.scene(folder + "BulletHell_%s%s.tscn" % (side, number))
                if scene is None:
                    continue
                top = scene.nodes["."]
                self.pending.append(("hail", top["projectile_speed"], top["spawn_rate"]))
                for name, node in scene.nodes.items():
                    if name == "." or "anchor_position" not in node:
                        continue
                    self.pending.append(("hail_row", int(node["anchor_position"]), *numbers(node.get("offset_anchor_positon")),
                                         int(node.get("duplication_constant_along", 0)),
                                         *numbers(node.get("duplication_offset_position")),
                                         float(node.get("spawn_rate_factor", 1)), float(node.get("start_cool_down", 0)),
                                         *(numbers(node["direction"]) if "direction" in node else (1.0, 0.0)),
                                         *numbers(node.get("sinusoidal_motion")), *numbers(node.get("sinusoidal_motion_speed")),
                                         float(node.get("speed_factor", 1)), *numbers(node.get("position_spawn_randomness")),
                                         float(node.get("duplication_offset_start_cd", 0))))
        if self.project.exists(folder + "bullet_environment.png"):
            self.sprite(folder + "bullet_environment.png", "hail")

    def pet_arms(self, stats, effects):
        return self.hidden(stats, effects)

    def pet(self, kind, facts):
        """How a pet looks and moves. Written once per kind."""
        if kind in self.pets_made:
            return
        self.pets_made.add(kind)
        number_ = PETS.index(kind)
        bot = kind == "wandering_bot"
        path = "res://entities/" + ("structures/turret/wandering_bot/wandering_bot" if bot else "units/pet/%s/%s" % (kind, kind))
        scene = self.project.scene(path + ".tscn")
        if scene is None:
            raise Unsupported("no scene for %s" % kind)
        top = scene.nodes["."]
        stats = self.project.resource(top["stats"], path + ".tscn") if top.get("stats") else None
        def radius(name):
            return shapes.circle(self.project, path + ".tscn", name) or 0
        self.line("pet", number_, self.sprite(path + (".png" if bot else "_icon.png")))
        for name, value in (
                ("speed", stats.get("speed") if stats else 0), ("health", stats.get("health") if stats else 0),
                ("hit", radius("Hitbox/Collision") or radius("Hurtbox/Collision") or radius("SlowHitbox/Collision")),
                ("sees", radius("TargetBehavior/Range/CollisionShape2D") or radius("TargetTriggerZone/CollisionShape2D")
                 or radius("TreeArea2D/CollisionShape2D")),
                ("zone", radius("BoostZone/CollisionShape2D") or radius("PlayerTriggerZone/CollisionShape2D")
                 or radius("HealingTriggeringZone/CollisionShape2D") or top.get("radius") or facts.get("spawn_around_player")),
                ("leap_time", top.get("charge_duration")), ("leap_least", (top.get("min_squared_distance_for_jump_attack") or 0) ** 0.5),
                ("hurry", top.get("boosted_attack_speed_ratio")), ("tree_damage", top.get("tree_damage_ratio")),
                ("doubles", facts.get("double_chance")), ("revive", facts.get("revive_duration"))):
            if value:
                self.line("pet_fact", number_, name, float(value))

    def pickups(self):
        self.color("material_color", "res://items/materials/gold.tscn", ".")
        self.color("warning_color", "res://entities/birth/entity_birth.tscn", "Sprite")
        self.sprite(MATERIAL, "material")
        self.sprite(MATERIAL_ICON, "material_icon")
        fruit = self.pick("consumables", "consumable_fruit")
        self.sprite(fruit["icon"], "fruit")
        heals = [self.pick("consumables", "consumable_" + name)["effects"] for name in ("fruit", "item_box", "legendary_item_box")]
        self.line("fruit_heal", *(effects[0]["value"] if effects else 0 for effects in heals))
        self.sprite(self.pick("consumables", "consumable_item_box")["icon"], "crate")
        birth = self.project.scene("res://entities/birth/entity_birth.tscn")
        grow = numbers(birth.nodes.get("Sprite", {}).get("scale"))[0] if birth else 0
        self.sprite(WARNING, "warning", grow=grow or 1.0)
