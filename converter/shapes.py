"""Hit sizes and attack timings, read from the game's scenes.

Each function returns None when a scene doesn't say, and the program then uses
the number from settings.ini.
"""
from .project import FileRef, Resource

DEFAULT_MASK = 1            # what an Area2D reacts to when its scene doesn't say
NEUTRAL_LAYER = 1           # trees are on this layer


def _props(value):
    return value.props if isinstance(value, Resource) else {}


def node(project, scene_path, name):
    scene = project.scene(scene_path) if scene_path else None
    return scene.nodes.get(name, {}) if scene else {}


def circle(project, scene_path, name):
    """The radius of a round hit area."""
    return _props(node(project, scene_path, name).get("shape")).get("radius")


def box(project, scene_path, name):
    """(half width, half height) of a rectangular hit area."""
    size = _props(node(project, scene_path, name).get("shape")).get("extents")
    return tuple(size.args) if size is not None else None


def spot(project, scene_path, *names):
    """Where something is, by adding up its place in each thing that holds it."""
    places = [node(project, scene_path, name).get("position") for name in names]
    return tuple(sum(p.args[i] for p in places if p is not None) for i in (0, 1))


def swing_area(project, scene_path):
    """What a melee weapon hits: (back, front, top, bottom), measured from its picture's middle."""
    size = box(project, scene_path, "Sprite/Hitbox/Collision")
    if size is None:
        return None
    x, y = spot(project, scene_path, "Sprite/Hitbox", "Sprite/Hitbox/Collision")
    return x - size[0], x + size[0], y - size[1], y + size[1]


def capsule(project, scene_path, name):
    """(half length, radius) of a pill-shaped area."""
    shape = _props(node(project, scene_path, name).get("shape"))
    if "radius" not in shape:
        return None
    return shape["radius"] + shape.get("height", 20.0) / 2, shape["radius"]


def reacts_to_trees(project, scene_path):
    """Whether a turret aims at trees too. Range is the area that looks for targets."""
    area = node(project, scene_path, "Range")
    return bool(int(area.get("collision_mask", DEFAULT_MASK)) & NEUTRAL_LAYER)


def moments(project, scene_path, animation):
    """{method: [seconds, ...]} for everything an animation sets off, plus its length."""
    found = node(project, scene_path, "AnimationPlayer").get("anims/" + animation)
    if isinstance(found, FileRef):
        found = project.resource(found, scene_path)
    props = _props(found)
    if not props:
        return {}
    calls = {"length": [float(props.get("length", 1.0))]}
    for key, value in props.items():
        if key.endswith("/keys") and props.get(key[:-4] + "type") == "method":
            for time, call in zip(value["times"].args, value["values"]):
                calls.setdefault(call["method"], []).append(float(time))
    return calls


def hurting_time(project, scene_path):
    """(seconds until a shot starts to hurt, seconds it keeps hurting)."""
    calls = moments(project, scene_path, "shoot")
    if "enable_hitbox" not in calls:
        return None
    start = calls["enable_hitbox"][0]
    ends = [t for t in calls.get("disable_hitbox", []) if t > start]
    return start, (min(ends) if ends else calls["length"][0]) - start
