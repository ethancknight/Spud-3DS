"""Finds and loads files from a decompiled Godot 3 project.

Resources only store what differs from their script's declared defaults in
some cases, so the declared "export var" lines are read too. No other part of
a script is read or used.
"""
import os
import re

from .godot_text import Call, ParseError, Reader, parse

_EXPORT = re.compile(
    r"^export\s*(?:\((?P<hint>.*?)\))?\s*var\s+(?P<name>\w+)\s*"
    r"(?::\s*(?P<type>\w+)?\s*)?(?:=\s*(?P<default>.+?))?\s*$")
_EXTENDS = re.compile(r'^(?:class_name\s+\w+\s+)?extends\s+(?:"([^"]+)"|(\w+))', re.M)
_CLASS = re.compile(r"^class_name\s+(\w+)", re.M)
_ENUM = re.compile(r"^enum\s+(\w+)\s*\{(.*?)\}", re.M | re.S)
_ENUM_REF = re.compile(r"^(?:\w+\.)?(\w+)\.(\w+)$")
_EMPTY = {"int": 0, "float": 0.0, "bool": False, "String": ""}


class Resource:
    """A loaded resource: where it came from, its script and its values."""

    def __init__(self, path, script, props):
        self.path = path
        self.script = script
        self.props = props

    def get(self, name, default=None):
        return self.props.get(name, default)


class FileRef:
    """A pointer to another file in the project that is not loaded yet."""
    __slots__ = ("path", "type")

    def __init__(self, path, type_):
        self.path = path
        self.type = type_


class Scene:
    """A scene after its parent scenes were merged in. Nodes by path."""

    def __init__(self, path):
        self.path = path
        self.nodes = {}


class Project:
    def __init__(self, root):
        self.root = os.path.abspath(root)
        self.missing = {}       # path -> first file that wanted it
        self.errors = {}        # path -> message
        self.notes = set()
        self._resources = {}
        self._scenes = {}
        self._defaults = {}
        self._classes = None

    # ---- files ----------------------------------------------------------
    def disk_path(self, path):
        relative = path[6:] if path.startswith("res://") else path
        return os.path.join(self.root, *relative.split("/"))

    def exists(self, path):
        return os.path.isfile(self.disk_path(path))

    def read(self, path, wanted_by=""):
        try:
            with open(self.disk_path(path), encoding="utf-8-sig") as handle:
                return handle.read()
        except FileNotFoundError:
            self.missing.setdefault(path, wanted_by)
        except (OSError, UnicodeDecodeError) as problem:
            self.errors[path] = str(problem)
        return None

    def _sections(self, path, wanted_by):
        text = self.read(path, wanted_by)
        if text is None:
            return None
        try:
            return parse(text)
        except (ParseError, RecursionError) as problem:
            self.errors[path] = str(problem)
            return None

    # ---- declared defaults ----------------------------------------------
    def _class_path(self, name):
        if self._classes is None:
            self._classes = {}
            for folder, dirs, files in os.walk(self.root):
                dirs[:] = [d for d in dirs if not d.startswith(".")]
                for file in files:
                    if not file.endswith(".gd"):
                        continue
                    full = os.path.join(folder, file)
                    path = "res://" + os.path.relpath(full, self.root).replace(os.sep, "/")
                    text = self.read(path)
                    match = _CLASS.search(text) if text else None
                    if match:
                        self._classes[match.group(1)] = path
        return self._classes.get(name)

    def defaults(self, script, _chain=()):
        """Returns ({name: default}, {enum: {member: number}}) for a script."""
        if script in self._defaults:
            return self._defaults[script]
        if script in _chain:
            return {}, {}
        text = self.read(script, _chain[-1] if _chain else "")
        if text is None:
            return {}, {}
        values, enums = {}, {}
        match = _EXTENDS.search(text)
        if match:
            parent = match.group(1) or self._class_path(match.group(2))
            if parent:
                up_values, up_enums = self.defaults(parent, _chain + (script,))
                values.update(up_values)
                enums.update(up_enums)
        for name, body in _ENUM.findall(text):
            enums[name] = self._enum(body)
        for line in text.splitlines():
            match = _EXPORT.match(re.sub(r"\s+setget\b.*$", "", line))
            if match:
                values[match["name"]] = self._default(script, match, enums)
        self._defaults[script] = (values, enums)
        return values, enums

    @staticmethod
    def _enum(body):
        members, number = {}, 0
        for part in re.sub(r"#[^\n]*", "", body).split(","):
            name, _, given = (piece.strip() for piece in part.partition("="))
            if not name:
                continue
            if given:
                try:
                    number = int(given, 0)
                except ValueError:
                    pass
            members[name] = number
            number += 1
        return members

    def _default(self, script, match, enums):
        raw = match["default"]
        hint = (match["hint"] or match["type"] or "").split(",")[0].strip()
        if raw is None:
            return [] if hint == "Array" else 0 if hint in enums else _EMPTY.get(hint)
        raw = re.sub(r'\s+#[^"]*$', "", raw).strip()
        raw = re.sub(r"^([+-])\s+(?=[\d.])", r"\1", raw)       # "- 1" means -1
        ref = _ENUM_REF.match(raw)
        if ref and ref[2] in enums.get(ref[1], {}):
            return enums[ref[1]][ref[2]]
        try:
            reader = Reader(raw)
            value = reader.value()
            if reader.peek():
                raise ParseError(raw)
        except ParseError:
            value = Call(raw, [])
        if isinstance(value, Call) and not value.args:
            self.notes.add("%s: default for '%s' is not a plain value (%s)"
                           % (script, match["name"], raw))
            return None
        return float(value) if hint == "float" and isinstance(value, int) else value

    # ---- resources ------------------------------------------------------
    def _linker(self, path, sections):
        """Returns a function that turns ExtResource/SubResource into objects."""
        external = {s.attrs.get("id"): FileRef(s.attrs.get("path", ""), s.attrs.get("type", ""))
                    for s in sections if s.tag == "ext_resource"}
        internal = {s.attrs.get("id"): s for s in sections if s.tag == "sub_resource"}
        built = {}

        def link(value):
            if isinstance(value, Call):
                if value.name == "ExtResource" and value.args:
                    if value.args[0] not in external:
                        self.errors.setdefault(path, "points at unknown file number %r" % value.args[0])
                    return external.get(value.args[0])
                if value.name == "SubResource" and value.args:
                    key = value.args[0]
                    if key not in internal:
                        self.errors.setdefault(path, "points at unknown part number %r" % key)
                        return None
                    if key not in built:
                        built[key] = Resource("%s::%s" % (path, key), None, {})
                        built[key].type = internal[key].attrs.get("type", "")
                        self._fill(built[key], internal[key].props, link)
                    return built[key]
                return Call(value.name, [link(a) for a in value.args])
            if isinstance(value, list):
                return [link(v) for v in value]
            if isinstance(value, tuple):
                return tuple(link(v) for v in value)
            if isinstance(value, dict):
                return {k: link(v) for k, v in value.items()}
            return value
        return link

    def _fill(self, resource, raw, link):
        props = {name: link(value) for name, value in raw.items()}
        script = props.pop("script", None)
        if isinstance(script, FileRef):
            resource.script = script.path
            resource.props.update(self.defaults(script.path)[0])
        resource.props.update(props)

    def resource(self, ref, wanted_by=""):
        """Loads a .tres file. Returns None (and records why) if it can't."""
        if ref is None or isinstance(ref, Resource):
            return ref
        path = ref.path if isinstance(ref, FileRef) else ref
        if path not in self._resources:
            self._resources[path] = None
            sections = self._sections(path, wanted_by)
            if sections:
                body = next((s for s in sections if s.tag == "resource"), None)
                if body is None:
                    self.errors[path] = "has no data in it"
                else:
                    loaded = Resource(path, None, {})
                    self._fill(loaded, body.props, self._linker(path, sections))
                    self._resources[path] = loaded
        return self._resources[path]

    # ---- scenes ---------------------------------------------------------
    def scene(self, ref, wanted_by=""):
        """Loads a .tscn with everything it inherits already merged in."""
        path = ref.path if isinstance(ref, FileRef) else ref
        if path in self._scenes:
            return self._scenes[path]
        self._scenes[path] = None       # also stops a scene that contains itself
        sections = self._sections(path, wanted_by)
        if sections is None:
            return None
        link = self._linker(path, sections)
        scene = Scene(path)
        for section in sections:
            if section.tag != "node":
                continue
            parent = section.attrs.get("parent")
            name = section.attrs.get("name", "")
            node_path = "." if parent is None else name if parent == "." else parent + "/" + name
            instance = link(section.attrs.get("instance"))
            if isinstance(instance, FileRef):
                base = self.scene(instance, path)
                for sub, node in (base.nodes.items() if base else ()):
                    full = node_path if sub == "." else sub if node_path == "." else node_path + "/" + sub
                    scene.nodes[full] = dict(node)
            node = scene.nodes.setdefault(node_path, {})
            if "type" in section.attrs:
                node["type"] = section.attrs["type"]
            node.update({k: link(v) for k, v in section.props.items()})
        self._scenes[path] = scene
        return scene

    def script_values(self, node):
        """A scripted node's settings, with declared defaults filled in."""
        script = node.get("script")
        if not isinstance(script, FileRef):
            return None, {}
        declared = self.defaults(script.path)[0]
        return script.path, {k: node.get(k, v) for k, v in declared.items()}
