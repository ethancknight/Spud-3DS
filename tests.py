"""Self-checks. All data here is made up."""
import os
import re
import struct
import tempfile
import unittest
import wave
import zlib

import builder
import convert
from converter.goals import KINDS as GOAL_KINDS, Goals
from converter.effects import (ACTIONS, CLASS_FIELDS, COUNTED, EXTRAS, STATS, TRIGGERS, WHENS, Effects,
                               Unsupported)
from converter.godot_text import ParseError, parse
from converter.image import Atlas, Image, read_png, to_3ds
from converter.project import Project
from converter import shop
from converter.sound import RATE, SoundError, read_wav


class Parsing(unittest.TestCase):
    def test_values(self):
        body = parse('[gd_resource type="Resource" format=2]\r\n\r\n[resource]\r\n'
                     'a = -1.5e2\r\nb = [ [ "x", 1 ], Vector2( 1, -2 ) ]\r\n'
                     'c = {\r\n"k": null,\r\n"m": inf\r\n}\r\nd = "two\nlines \\"q\\" ]"\r\n'
                     'tracks/0/path = NodePath("A:b")\r\n')[1].props
        self.assertEqual(body["a"], -150.0)
        self.assertEqual(body["b"][0], ["x", 1])
        self.assertEqual(body["b"][1].args, [1, -2])
        self.assertEqual(body["c"], {"k": None, "m": float("inf")})
        self.assertEqual(body["d"], 'two\nlines "q" ]')
        self.assertIn("tracks/0/path", body)

    def test_broken_files_are_reported(self):
        for text in ("", "RSRC\x00", '[gd_resource]\n[resource]\na = [ 1, 2', '[gd_scene]\na = "x'):
            with self.assertRaises(ParseError):
                parse(text)


class Loading(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.write("base.gd", "class_name Base\nextends Resource\nenum Kind { A, B = 5, C }\n"
                              "export (int) var one = 1\nexport(Kind) var kind := Kind.C\n"
                              "export(float) var half: float = 2 # note\n"
                              "export (Array, String) var tags\nexport(int) var gap = - 1\n")
        self.write("child.gd", "extends Base\nexport var two = 2\n")

    def write(self, name, text):
        with open(os.path.join(self.folder.name, name), "w", encoding="utf-8") as handle:
            handle.write(text)

    def test_defaults_are_inherited(self):
        project = Project(self.folder.name)
        self.assertEqual(project.defaults("res://child.gd")[0],
                         {"one": 1, "kind": 6, "half": 2.0, "tags": [], "gap": -1, "two": 2})

    def test_saved_values_win(self):
        self.write("r.tres", '[gd_resource format=2]\n[ext_resource path="res://child.gd" '
                             'type="Script" id=1]\n[resource]\nscript = ExtResource( 1 )\none = 9\n')
        loaded = Project(self.folder.name).resource("res://r.tres")
        self.assertEqual((loaded.get("one"), loaded.get("two")), (9, 2))

    def test_scene_inheritance(self):
        self.write("a.tscn", '[gd_scene format=2]\n[node name="A" type="Node2D"]\nx = 1\ny = 1\n'
                             '[node name="Kid" type="Sprite" parent="."]\nz = 3\n')
        self.write("b.tscn", '[gd_scene format=2]\n[ext_resource path="res://a.tscn" type="PackedScene" id=1]\n'
                             '[node name="B" instance=ExtResource( 1 )]\ny = 2\n'
                             '[node name="Kid" parent="." index="0"]\nw = 4\n')
        nodes = Project(self.folder.name).scene("res://b.tscn").nodes
        self.assertEqual((nodes["."]["x"], nodes["."]["y"]), (1, 2))
        self.assertEqual((nodes["Kid"]["z"], nodes["Kid"]["w"]), (3, 4))

    def test_missing_file_does_not_crash(self):
        project = Project(self.folder.name)
        self.assertIsNone(project.resource("res://nope.tres", "test"))
        self.assertEqual(project.missing, {"res://nope.tres": "test"})


class Pictures(unittest.TestCase):
    def test_png_row_types(self):
        """Every PNG row type must decode to the same picture."""
        width, height = 5, 6
        pixels = bytes((x * 37 + 11 * (x // 7)) % 256 for x in range(width * height * 4))
        rows, above = b"", bytes(width * 4)
        for y in range(height):
            line, kind, out = pixels[y * 20:y * 20 + 20], y % 5, bytearray()
            for i in range(20):
                left, up = (line[i - 4] if i > 3 else 0), above[i]
                corner = above[i - 4] if i > 3 else 0
                p = left + up - corner
                paeth = min((abs(p - left), 0, left), (abs(p - up), 1, up), (abs(p - corner), 2, corner))[2]
                out.append((line[i] - (0, left, up, (left + up) // 2, paeth)[kind]) % 256)
            rows, above = rows + bytes([kind]) + out, line

        def chunk(name, body):
            return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "a.png")
            with open(path, "wb") as handle:
                handle.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
                             + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
            self.assertEqual(bytes(read_png(path).data), pixels)

    def test_shrinking_keeps_color(self):
        small = Image(10, 10, bytearray(b"\x64\xc8\x32\xff" * 100)).resized(3, 4)
        self.assertEqual(bytes(small.data), b"\x64\xc8\x32\xff" * 12)

    def test_3ds_order(self):
        image = Image(8, 8, bytearray(b"".join(bytes((x, y, 7, 9)) for y in range(8) for x in range(8))))
        out = to_3ds(image)
        self.assertEqual([tuple(out[i:i + 4]) for i in (0, 4, 8, 12, 16)],
                         [(9, 7, 0, 0), (9, 7, 0, 1), (9, 7, 1, 0), (9, 7, 1, 1), (9, 7, 0, 2)])

    def test_atlas_has_no_overlap(self):
        atlas = Atlas()
        for i in range(40):
            atlas.add(str(i), Image(5 + i, 40 - i, bytearray(b"\xff" * ((5 + i) * (40 - i) * 4))))
        sheet, _ = atlas.pack()
        self.assertEqual(sum(1 for a in sheet.data[3::4] if a), sum((5 + i) * (40 - i) for i in range(40)))


class Sounds(unittest.TestCase):
    def write(self, folder, channels, frames):
        path = os.path.join(folder, "a.wav")
        with wave.open(path, "wb") as out:
            out.setnchannels(channels)
            out.setsampwidth(2)
            out.setframerate(RATE * 2)
            out.writeframes(frames)
        return path

    def test_stereo_becomes_short_mono(self):
        with tempfile.TemporaryDirectory() as folder:
            path = self.write(folder, 2, struct.pack("<hh", 1000, 3000) * RATE * 4)
            samples = read_wav(path, longest=0.5)
            self.assertEqual(len(samples), RATE // 2)
            self.assertEqual(samples[100], 2000)
            self.assertEqual(samples[-1], 0)

    def test_empty_sound_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaises(SoundError):
                read_wav(self.write(folder, 1, b""))


class ShopTests(unittest.TestCase):
    TEXT = """const CHANCE_WEAPON: = 0.5
const SOMETHING_ELSE: = 3
var item_groups: Dictionary = {
	"red": ["a", "b"],
	"blue": ["c"],
}
func _ready():
	_tiers_data = [
		[[], 0, 1.0, 0.0, 1.0],
		[[], 0, 0.0, 0.1, 0.5],
		[[], 2, 0.0, 0.2, 0.4],
		[[], 6, 0.0, 0.3, 0.3]
	]
"""

    def test_odds_and_groups_are_read(self):
        found = shop.numbers(self.TEXT)
        self.assertEqual(found, {"weapon_share": 0.5, "blue_first": 1, "blue_gain": 0.1, "blue_most": 0.5,
                                 "purple_first": 3, "purple_gain": 0.2, "purple_most": 0.4,
                                 "red_first": 7, "red_gain": 0.3, "red_most": 0.3})
        self.assertEqual(shop.item_groups(self.TEXT), {"red": ["a", "b"], "blue": ["c"]})

    def test_missing_tables_are_noticed(self):
        self.assertEqual(shop.numbers(""), {})
        self.assertIsNone(shop.item_groups("nothing here"))


class EffectTests(unittest.TestCase):
    class FakePack:
        set_ids, tables = {}, {"sets": {}}

        class extractor:
            names = {"STAT_ARMOR": "Armor", "STAT_SPEED": "% Speed", "ON_HURT": "{0} {1} when hurt"}

        def hidden(self, stats, effects=(), scene=None):
            return 5

    def convert(self, **effect):
        row = {"script": "x/effect.gd", "key": "", "value": 0, "custom_key": "", "text_key": "", "storage_method": 0}
        row.update(effect)
        return Effects(self.FakePack()).convert({"effects": [row]})

    def test_plain_stat_needs_no_text(self):
        rows, notes, _ = self.convert(key="stat_armor", value=3)
        self.assertEqual((rows, notes), ([("bonus", STATS.index("armor"), 3, 0, 0, 0)], []))

    def test_timed_stat_gets_its_text(self):
        rows, notes, _ = self.convert(key="stat_speed", value=-2, custom_key="temp_stats_on_hit", text_key="on_hurt")
        self.assertEqual(rows[0][3], WHENS.index("hurt"))
        self.assertEqual(notes, [(-1, "-2% Speed when hurt")])

    def test_unknown_effects_are_refused(self):
        for effect in ({"key": "brand_new_thing"}, {"script": "x/unheard_of.gd"}, {"key": "stat_armor", "custom_key": "odd"}):
            with self.assertRaises(Unsupported):
                self.convert(value=1, **effect)

    def test_lists_match_the_3ds_program(self):
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "app", "source", "pack.h"), encoding="utf-8") as handle:
            header = re.sub(r"/\*.*?\*/", "", handle.read(), flags=re.S)
        for last, python in (("StatId", STATS + EXTRAS + [0]), ("When", WHENS + [0]), ("Counted", COUNTED + [0]),
                             ("ClassField", CLASS_FIELDS), ("Trigger", TRIGGERS + [0]), ("Action", ACTIONS + [0]), ("GoalKind", GOAL_KINDS + [0])):
            body = re.search(r"typedef enum \{([^}]*)\} %s;" % last, header).group(1)
            self.assertEqual(len([n for n in body.split(",") if n.strip()]), len(python), last)


class Challenges(unittest.TestCase):
    NAMES = {"CHAL_SURVIVOR_DESC": "Kill [color=#fff]{0}[/color] enemies", "CHAL_STAT_DESC": "Reach {0} {1}", "STAT_DODGE": "% Dodge",
             "CHAL_CHARACTER_DESC": "Win a run with {0}", "CHAL_JELLYSHIELD_DESC": "Get hit by 3 shots", "CHAL_NEW_DESC": "Do {0} flips",
             "CHAL_ITEM_DESC": "Get {0} {2}", "CHAL_SCAVENGER_DESC": "Get {0} different tier {2} items"}
    TABLES = {"items": {"item_hat": {"label": "Hat", "name": "ITEM_HAT"}}, "weapons": {},
              "characters": {"character_old": {"label": "Old", "name": "CHARACTER_OLD"}}}

    def read(self, key, **more):
        row = {"id": key, "label": "Name {0}", "reward": {"ref": "item_hat", "table": "items"}, "value": 1}
        goals = Goals({key: dict(row, **more)}, self.TABLES, self.NAMES)
        return goals.found[0] if goals.found else goals.unknown

    def test_numbers_and_text(self):
        goal = self.read("chal_survivor_2", description="CHAL_SURVIVOR_DESC", value=2000)
        self.assertEqual((GOAL_KINDS[goal["kind"]], goal["first"], goal["name"], goal["text"]), ("kills", 2000, "Name 2", "Kill 2000 enemies"))
        goal = self.read("chal_x", description="CHAL_STAT_DESC", value=60, stat="stat_dodge")
        self.assertEqual((GOAL_KINDS[goal["kind"]], goal["stat"], goal["text"]), ("stat", STATS.index("dodge"), "Reach +60% Dodge"))
        self.assertEqual(self.read("chal_jellyshield")["first"], 3)         # the number is only in the text

    def test_who_and_what_it_is_about(self):
        self.assertEqual(self.read("chal_old", name="CHARACTER_OLD", description="CHAL_CHARACTER_DESC")["target"], "character_old")
        goal = self.read("chal_y", description="CHAL_ITEM_DESC", value=2, number=7, additional_args=["ITEM_HAT"])
        self.assertEqual((goal["target"], goal["text"]), ("item_hat", "Get 2 Hat"))
        goal = self.read("chal_z", description="CHAL_SCAVENGER_DESC", value=10, additional_args=["IV"])
        self.assertEqual((goal["first"], goal["second"], goal["text"]), (10, 3, "Get 10 different tier 4 items"))

    def test_unknown_ones_are_left_out(self):
        self.assertEqual(self.read("chal_new", description="CHAL_NEW_DESC"), ["Name {0}"])
        self.assertEqual(self.read("chal_survivor_1", reward=None), [])     # its reward is DLC


class WeaponNotes(unittest.TestCase):
    def test_reloads_and_switching_attacks_are_described(self):
        from types import SimpleNamespace
        from converter.pack import Pack
        names = {"ADDITIONAL_COOLDOWN_EVERY_X_SHOTS": "{0} each {1}", "ALTERNATES_ATTACK_TYPE": "switches"}
        maker = SimpleNamespace(extractor=SimpleNamespace(names=names))
        self.assertEqual(Pack.weapon_notes(maker, {"additional_cooldown_every_x_shots": 6}), [(0, "{0} each 6")])
        self.assertEqual(Pack.weapon_notes(maker, {"additional_cooldown_every_x_shots": -1, "alternate_attack_type": True}), [(0, "switches")])


class UnusedSettings(unittest.TestCase):
    def test_only_ignored_differences_are_listed(self):
        from converter import unused
        rows = {"a": {"label": "A", "used": 1, "ignored": 1, "same": 5}, "b": {"label": "B", "used": 2, "ignored": 1, "same": 5},
                "c": {"label": "C", "used": 3, "ignored": 9, "same": 5}}
        tables, seen = unused.watch_tables({"things": rows})
        for row in tables["things"].values():
            row["used"]
        self.assertEqual(unused.find(tables, seen), [("things", "ignored", "1", {"9": ["C"]})])

    def test_named_numbers_are_read(self):
        from converter import shop
        text = "const A: = 300\nconst B: float = 0.25\nvar A = 5\nconst C = other"
        self.assertEqual(shop.numbers(text, {"A": "a", "B": "b", "C": "c"}), {"a": 300, "b": 0.25})


class Builder(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = os.path.realpath(folder.name)

    def project(self, name):
        path = os.path.join(self.top, name)
        inside = os.path.join(path, *builder.ITEM_SERVICE.replace("res://", "").split("/"))
        os.makedirs(os.path.dirname(inside))
        open(inside, "wb").close()
        return path

    def test_finds_the_project_or_the_folder_around_it(self):
        path = self.project("mine")
        self.assertEqual(builder.find_project(path), path)
        self.assertEqual(builder.find_project(self.top), path)

    def test_wrong_folders_are_explained(self):
        with self.assertRaisesRegex(convert.Problem, "no decompiled"):
            builder.find_project(self.top)
        open(os.path.join(self.top, "Brotato.pck"), "wb").close()
        with self.assertRaisesRegex(convert.Problem, "game itself"):
            builder.find_project(self.top)
        with self.assertRaisesRegex(convert.Problem, "first"):
            builder.find_project("")
        self.project("one"), self.project("two")
        with self.assertRaisesRegex(convert.Problem, "more than one"):
            builder.find_project(self.top)

    def test_never_writes_into_the_project(self):
        path = self.project("mine")
        for result in (path, os.path.join(path, "new", "folder")):
            with self.assertRaisesRegex(convert.Problem, "outside"):
                builder.make(path, result)
        self.assertFalse(os.path.exists(os.path.join(path, "new")))
        self.assertFalse(builder.within(path + "-other", path))


if __name__ == "__main__":
    unittest.main()
