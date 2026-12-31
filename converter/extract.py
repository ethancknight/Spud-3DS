"""Collects weapons, items, characters, enemies and waves from the project."""
import csv
import io
import os
import struct

from .godot_text import Call
from .project import FileRef, Resource

ITEM_SERVICE = "res://singletons/item_service.tscn"
ZONE_SERVICE = "res://singletons/zone_service.tscn"
CHALLENGE_SERVICE = "res://singletons/challenge_service.tscn"
TRANSLATIONS = "res://resources/translations/translations.csv"
BASIC_EFFECT = "res://items/global/effect.gd"

IMAGES = (".png", ".jpg", ".jpeg", ".webp", ".svg")
SOUNDS = (".wav", ".ogg", ".mp3")


def stem(path):
    return path.rsplit("/", 1)[-1].rsplit(".", 1)[0]


class Extractor:
    def __init__(self, project, dlc=()):
        self.project = project
        self.dlc = set(dlc)
        self.known_dlc = {}         # id -> display name
        self.paid_folders = {}      # id -> folder
        self.paid_files = {}        # path -> id
        self.tables = {name: {} for name in (
            "weapons", "items", "characters", "upgrades", "consumables",
            "sets", "difficulties", "enemies", "zones")}
        self.challenges = {}        # what unlocks things
        self.sources = {}           # resource path -> (table, id)
        self.images = set()
        self.sounds = set()
        self.left_out = set()       # paid content that something pointed at
        self.unnamed = set()
        self.names = {}

    # ---- text -----------------------------------------------------------
    def load_names(self):
        text = self.project.read(TRANSLATIONS)
        if text is None:
            return
        rows = csv.reader(io.StringIO(text, newline=""))
        header = next(rows, [])
        if "en" not in header:
            self.project.errors[TRANSLATIONS] = "has no English column"
            return
        column = header.index("en")
        for row in rows:
            if len(row) > column and row[0] and row[column]:
                self.names[row[0].upper()] = row[column]

    def label(self, key):
        found = self.names.get(str(key or "").upper())
        if found is None and key:
            self.unnamed.add(str(key))
        return found if found is not None else str(key or "")

    # ---- turning loaded values into plain data ---------------------------
    def is_paid(self, path):
        """True for a file that belongs to a DLC that is not switched on."""
        owner = self.paid_files.get(path)
        if owner is None:
            owner = next((d for d, folder in self.paid_folders.items() if path.startswith(folder)), None)
        return owner is not None and owner not in self.dlc

    def plain(self, value, owner, trail=()):
        if isinstance(value, Call):
            return [self.plain(a, owner, trail) for a in value.args]
        if isinstance(value, dict):
            return {str(k): self.plain(v, owner, trail) for k, v in value.items()}
        if isinstance(value, (list, tuple)):
            out = []
            for item in value:
                if isinstance(item, FileRef) and self.is_paid(item.path):
                    self.left_out.add(item.path)
                    continue
                out.append(self.plain(item, owner, trail))
            return out
        if isinstance(value, FileRef):
            path = value.path
            if self.is_paid(path):
                self.left_out.add(path)
                return None
            if path in self.sources:
                return {"ref": self.sources[path][1], "table": self.sources[path][0]}
            lower = path.lower()
            if lower.endswith(IMAGES):
                self.images.add(path)
                return path
            if lower.endswith(SOUNDS):
                self.sounds.add(path)
                return path
            if not lower.endswith(".tres"):
                if not self.project.exists(path):
                    self.project.missing.setdefault(path, owner)
                return path
            value = self.project.resource(value, owner)
            if value is None:
                return None
        if isinstance(value, Resource):
            if value.path in trail:
                return {"ref": value.path}
            data = {"source": value.path}
            if value.script:
                data["script"] = value.script
            for key, item in value.props.items():
                data[key] = self.plain(item, value.path, trail + (value.path,))
            return data
        return value

    # ---- which content exists -------------------------------------------
    def registry(self):
        scene = self.project.scene(ITEM_SERVICE)
        if scene is None:
            return None, []
        node = scene.nodes.get(".", {})
        sets = [node.get("base_game_item_set")]
        for ref in node.get("update_data_list") or []:
            update = self.project.resource(ref, ITEM_SERVICE)
            if update is None:
                continue
            if update.get("dlc_data") is None:
                sets.append(update.get("item_set"))
                continue
            dlc_id = update.get("id") or stem(update.path)
            self.known_dlc[dlc_id] = self.label(update.get("name"))
            self.paid_folders[dlc_id] = update.get("dlc_data").path.rsplit("/", 1)[0] + "/"
            # Some DLC content is stored outside the DLC's own folder.
            contents = self.project.resource(update.get("item_set"), update.path)
            for table in ("items", "weapons", "characters", "stats", "challenges"):
                for item in (contents.get(table) if contents else None) or []:
                    if isinstance(item, FileRef):
                        self.paid_files[item.path] = dlc_id
            if dlc_id in self.dlc:
                sets.append(update.get("item_set"))
        return node, [s for s in sets if s is not None]

    def register(self, table, refs, wanted_by):
        """First pass: give every entry an id so others can point at it."""
        found = []
        for ref in refs or []:
            loaded = self.project.resource(ref, wanted_by)
            if loaded is None:
                continue
            key = str(loaded.get("my_id") or stem(loaded.path))
            if key in self.tables[table]:
                self.project.notes.add("%s: id '%s' is used twice" % (loaded.path, key))
                key = "%s@%s" % (key, stem(loaded.path))
            self.tables[table][key] = {}
            self.sources[loaded.path] = (table, key)
            found.append((key, loaded))
        return found

    def run(self):
        self.load_names()
        node, sets = self.registry()
        if node is None:
            return
        pending = []
        for ref in sets:
            item_set = self.project.resource(ref, ITEM_SERVICE)
            if item_set is None:
                continue
            for table in ("weapons", "items", "characters"):
                pending += [(table,) + entry for entry in
                            self.register(table, item_set.get(table), item_set.path)]
        for table in ("upgrades", "consumables", "sets", "difficulties"):
            refs = [r for r in node.get(table) or [] if not self.is_paid(getattr(r, "path", ""))]
            pending += [(table,) + entry for entry in self.register(table, refs, ITEM_SERVICE)]
        for table, key, loaded in pending:
            data = {"id": key, "source": loaded.path, "label": self.label(loaded.get("name"))}
            for name, value in loaded.props.items():
                data[name] = self.plain(value, loaded.path)
            if table == "weapons":
                data["scene_info"] = self.weapon_scene(loaded)
            self.tables[table][key] = data
        self.find_challenges(sets)
        self.zones()

    def find_challenges(self, sets):
        """Challenges are listed in a scene of their own, and maybe with the items they came with."""
        service, refs = self.project.scene(CHALLENGE_SERVICE), []
        if service:
            for value in service.nodes.get(".", {}).values():
                refs += value if isinstance(value, list) else []
        for ref in sets:
            item_set = self.project.resource(ref, ITEM_SERVICE)
            refs += (item_set.get("challenges") if item_set else None) or []
        for ref in refs:
            if not isinstance(ref, FileRef) or not ref.path.endswith(".tres") or self.is_paid(ref.path):
                continue
            loaded = self.project.resource(ref, CHALLENGE_SERVICE)
            if loaded is None or stem(loaded.script or "") != "challenge_data":
                continue
            key = str(loaded.get("my_id") or stem(loaded.path))
            row = {"id": key, "source": loaded.path, "label": self.label(loaded.get("name"))}
            row.update((name, self.plain(value, loaded.path)) for name, value in loaded.props.items())
            self.challenges.setdefault(key, row)

    def weapon_scene(self, weapon):
        ref = weapon.get("scene")
        scene = self.project.scene(ref, weapon.path) if isinstance(ref, FileRef) else None
        if scene is None:
            return None
        root = scene.nodes.get(".", {})
        sprite = scene.nodes.get("Sprite", {})
        muzzle = scene.nodes.get("Sprite/Muzzle", {})
        attach = scene.nodes.get("Attach", {})
        script, _ = self.project.script_values(root)
        return {
            "script": script,
            "sprite": self.plain(sprite.get("texture"), scene.path),
            "sprite_position": self.plain(sprite.get("position"), scene.path) or [0, 0],
            "muzzle_position": self.plain(muzzle.get("position"), scene.path) or [0, 0],
            "attach_position": self.plain(attach.get("position"), scene.path) or [0, 0],
        }

    # ---- enemies and waves ----------------------------------------------
    def enemy(self, ref, kind, wanted_by):
        """Adds an enemy (or tree, boss...) from its scene. Returns its id."""
        if not isinstance(ref, FileRef):
            return None
        if ref.path in self.sources:
            entry = self.tables["enemies"][self.sources[ref.path][1]]
            if kind not in entry["kinds"]:
                entry["kinds"].append(kind)
            return entry["id"]
        if self.is_paid(ref.path):
            self.left_out.add(ref.path)
            return None
        scene = self.project.scene(ref, wanted_by)
        if scene is None:
            return None
        root = scene.nodes.get(".", {})
        key = str(root.get("enemy_id") or stem(ref.path))
        if key in self.tables["enemies"]:
            key = stem(ref.path)
        while key in self.tables["enemies"]:
            key += "_2"
        entry = {"id": key, "source": ref.path, "kinds": [kind]}
        self.tables["enemies"][key] = entry
        self.sources[ref.path] = ("enemies", key)
        entry["label"] = self.names.get((key + "_name").upper(), key)
        entry["script"], entry["settings"] = self._behavior(root, scene.path)
        entry["stats"] = self.plain(root.get("stats"), scene.path)
        entry["settings"].pop("stats", None)
        entry["sprite"] = self.plain(
            scene.nodes.get("Animation/Sprite", {}).get("texture"), scene.path)
        entry["movement"], entry["attacks"], entry["shapes"] = [], [], {}
        for path, node in scene.nodes.items():
            shape = node.get("shape")
            if isinstance(shape, Resource):
                entry["shapes"][path] = dict(
                    {k: self.plain(v, scene.path) for k, v in shape.props.items()
                     if k in ("radius", "extents", "height")},
                    kind=getattr(shape, "type", ""),
                    position=self.plain(node.get("position"), scene.path) or [0, 0])
            script = node.get("script")
            if not isinstance(script, FileRef):
                continue
            group = ("movement" if "/movement_behaviors/" in script.path else
                     "attacks" if "/attack_behaviors/" in script.path else None)
            if group:
                name, settings = self._behavior(node, scene.path)
                entry[group].append({"node": path, "script": name, "settings": settings})
        return key

    def _behavior(self, node, owner):
        script, values = self.project.script_values(node)
        return script, {k: self.plain(v, owner) for k, v in values.items()}

    def group(self, ref, wanted_by):
        loaded = self.project.resource(ref, wanted_by)
        if loaded is None:
            return None
        data = {k: self.plain(v, loaded.path) for k, v in loaded.props.items()
                if k != "wave_units_data"}
        data["source"] = loaded.path
        data["units"] = []
        kind = ("boss" if loaded.get("is_boss") else "loot" if loaded.get("is_loot")
                else "neutral" if loaded.get("is_neutral") else "normal")
        for unit_ref in loaded.get("wave_units_data") or []:
            unit = self.project.resource(unit_ref, loaded.path)
            if unit is None:
                continue
            row = {k: self.plain(v, unit.path) for k, v in unit.props.items()
                   if k not in ("unit_scene", "unit_scene_name")}
            row["enemy"] = self.enemy(unit.get("unit_scene"), kind, unit.path)
            data["units"].append(row)
        return data

    def groups(self, refs, wanted_by):
        out = []
        for ref in refs or []:
            if isinstance(ref, FileRef) and self.is_paid(ref.path):
                self.left_out.add(ref.path)
                continue
            group = self.group(ref, wanted_by)
            if group is not None:
                out.append(group)
        return out

    def zones(self):
        service = self.project.scene(ZONE_SERVICE)
        if service is None:
            return
        for ref in service.nodes.get(".", {}).get("zones") or []:
            zone = self.project.resource(ref, ZONE_SERVICE)
            if zone is None:
                continue
            if zone.get("dlc_id") and zone.get("dlc_id") not in self.dlc:
                self.left_out.add(zone.path)
                continue
            key = str(zone.get("my_id"))
            data = {"id": key, "source": zone.path, "label": self.label(zone.get("name")), "waves": []}
            for number, wave_ref in enumerate(zone.get("waves_data") or [], 1):
                wave = self.project.resource(wave_ref, zone.path)
                if wave is None:
                    continue
                row = {k: self.plain(v, wave.path) for k, v in wave.props.items()
                       if k not in ("groups_data", "conditional_groups_data")}
                row["number"] = number
                row["source"] = wave.path
                row["groups"] = self.groups(wave.get("groups_data"), wave.path)
                row["conditional"] = self.plain(wave.get("conditional_groups_data"), wave.path)
                data["waves"].append(row)
            for name in ("loot_alien_groups", "groups_data_in_all_waves", "horde_groups"):
                data[name] = self.groups(zone.get(name), zone.path)
            for name, kind in (("endless_enemy_scenes", "endless"),
                               ("endless_nightmare_enemy_scenes", "endless")):
                ids = [self.enemy(s, kind, zone.path) for s in zone.get(name) or []]
                data[name] = [i for i in ids if i]
            for name, kind in (("bosses", "boss"), ("elites", "elite")):
                data[name] = []
                for boss_ref in zone.get(name) or []:
                    boss = self.project.resource(boss_ref, zone.path)
                    found = self.enemy(boss.get("scene"), kind, boss.path) if boss else None
                    if found:
                        data[name].append({"id": boss.get("my_id"), "enemy": found})
            for name, value in zone.props.items():
                if name not in data and name != "waves_data":
                    data[name] = self.plain(value, zone.path)
            self.tables["zones"][key] = data

    # ---- art ------------------------------------------------------------
    def image_sizes(self):
        """{path: (width, height)} for every PNG that is used."""
        sizes = {}
        for path in sorted(self.images):
            try:
                with open(self.project.disk_path(path), "rb") as handle:
                    head = handle.read(24)
            except OSError:
                self.project.missing.setdefault(path, "art used by the game data")
                continue
            if head[:8] == b"\x89PNG\r\n\x1a\n" and len(head) == 24:
                sizes[path] = struct.unpack(">II", head[16:24])
            else:
                self.project.notes.add("%s: not a PNG, size not checked" % path)
        return sizes

    def sound_bytes(self):
        total = 0
        for path in sorted(self.sounds):
            try:
                total += os.path.getsize(self.project.disk_path(path))
            except OSError:
                self.project.missing.setdefault(path, "sound used by the game data")
        return total
