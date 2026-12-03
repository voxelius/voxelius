"""
Convert a Blockbench/Bedrock export into the native actor model format.

Blockbench writes a geometry file and an animation file; this tool merges them
into one model document because the engine keeps the clips next to the geometry.

    python misc/bb2vmodel.py player.geo.json player.animation.json player.json
    python misc/bb2vmodel.py player.bbmodel player.json

A Blockbench project is read directly: its groups become bones and its cubes
become the bone geometry. Exported Bedrock files are still accepted.

Only the subset the engine implements is translated: bones with pivots, cubes
with box or per-face UV, and numeric keyframes. Molang expressions, animation
controllers and render controllers are dropped with a warning.
"""

import argparse
import json
import re
import sys
from pathlib import Path

BE_FACES = ("north", "east", "south", "west", "up", "down")
CHANNELS = ("rotation", "position", "scale")


def warn(message):
    print(f"bb2vmodel: {message}", file=sys.stderr)


def convert_cube(source, layers):
    origin = source["origin"]
    size = source["size"]

    cube = {
        "min": origin,
        "max": [origin[axis] + size[axis] for axis in range(3)],
    }

    raw_uv = source.get("uv", [0, 0])

    if isinstance(raw_uv, list):
        cube["uv"] = raw_uv
    else:
        cube["uv"] = {}

        for face in BE_FACES:
            if face not in raw_uv:
                continue

            value = raw_uv[face]

            if isinstance(value, list):
                u, v = value
                w, h = size[0], size[1]
            else:
                u, v = value["uv"]
                w, h = value.get("uv_size", (size[0], size[1]))

            cube["uv"][face] = [u, v, w, h]

    if "inflate" in source:
        cube["inflate"] = source["inflate"]

    if source.get("mirror"):
        cube["mirror"] = True

    if "rotation" in source or "pivot" in source:
        cube["rotation"] = source.get("rotation", [0, 0, 0])
        cube["pivot"] = source.get("pivot", [0, 0, 0])

    if raw_uv and isinstance(raw_uv, dict):
        material_layers = {value.get("material_instance") for value in raw_uv.values() if isinstance(value, dict)}

        for layer in material_layers:
            if layer and layer not in layers:
                layers.append(layer)

    return cube


def convert_bone(source, layers):
    bone = {
        "name": source["name"],
        "pivot": source.get("pivot", [0, 0, 0]),
    }

    if "parent" in source:
        bone["parent"] = source["parent"]

    if "rotation" in source:
        bone["rotation"] = source["rotation"]

    if source.get("cubes"):
        bone["cubes"] = [convert_cube(cube, layers) for cube in source["cubes"]]

    if "locators" in source:
        bone["locators"] = source["locators"]

    return bone


def convert_key(time, value):
    if isinstance(value, dict) and ("pre" in value or "post" in value):
        pre = value.get("pre", value.get("post"))
        post = value.get("post", value.get("pre"))

        return [[time, pre], [time, post]]

    if isinstance(value, list):
        return [[time, value]]

    if isinstance(value, (int, float)):
        return [[time, [value, value, value]]]

    warn(f"keyframe at {time} is not numeric, skipped")
    return []


def convert_clip(name, source):
    leaf = re.split(r"[.:]", name)[-1]
    loop = source.get("loop", False)

    clip = {
        "length": source.get("animation_length", 0.0),
        "loop": loop is True,
        "bones": {},
    }

    if loop == "hold_on_last_frame":
        clip["hold"] = True

    for bone_name, channels in source.get("bones", {}).items():
        tracks = {}

        for channel in CHANNELS:
            raw = channels.get(channel)

            if not raw:
                continue

            keys = []

            if isinstance(raw, dict):
                for time_text, value in raw.items():
                    keys.extend(convert_key(float(time_text), value))
            elif isinstance(raw, (int, float)):
                keys.extend(convert_key(0.0, raw))
            else:
                for time, value in enumerate(raw):
                    warn(f"{name}/{bone_name}/{channel}: a bare list is a uniform value, skipped")
                    break

            if keys:
                keys.sort(key=lambda key: key[0])
                tracks[channel] = keys

        if tracks:
            clip["bones"][bone_name] = tracks

    return leaf, clip


def convert_bb_element(element, faces):
    if not element.get("export", True):
        return None

    cube = {
        "min": element["from"],
        "max": element["to"],
    }

    box_uv = element.get("box_uv", False)

    if box_uv:
        cube["uv"] = element.get("uv_offset", [0, 0])
    else:
        rects = {}

        for face in BE_FACES:
            value = element.get("faces", {}).get(face)

            if value is None:
                continue

            u1, v1, u2, v2 = value["uv"]
            rects[face] = [u1, v1, u2 - u1, v2 - v1]

        if not rects:
            return None

        cube["uv"] = rects

    if "inflate" in element and element["inflate"]:
        cube["inflate"] = element["inflate"]

    rotation = element.get("rotation", [0, 0, 0])

    if any(rotation):
        cube["rotation"] = rotation
        cube["pivot"] = element.get("origin", [0, 0, 0])

    return cube


def convert_bbmodel(source):
    data = json.loads(source.read_text(encoding="utf-8"))

    if data.get("meta", {}).get("model_format") != "bedrock":
        warn("the project is not a Bedrock model, the result may be wrong")

    resolution = data.get("resolution", {"width": 64, "height": 64})
    elements = {element["uuid"]: element for element in data.get("elements", [])}
    groups = {group["uuid"]: group for group in data.get("groups", [])}
    bones = []
    used_names = set()

    def unique_name(name):
        base = name if name else "bone"
        candidate = base
        index = 1

        while candidate in used_names:
            candidate = f"{base}_{index}"
            index += 1

        used_names.add(candidate)
        return candidate

    def add_element(element, bone, depth):
        cube = convert_bb_element(element, BE_FACES)

        if cube is None:
            return

        bone.setdefault("cubes", []).append(cube)

    def add_group(node, parent, depth):
        group = groups.get(node.get("uuid"), {})

        bone = {
            "name": unique_name(group.get("name")),
            "pivot": group.get("origin", [0, 0, 0]),
        }

        if parent is not None:
            bone["parent"] = parent

        rotation = group.get("rotation", [0, 0, 0])

        if any(rotation):
            bone["rotation"] = rotation

        bones.append(bone)

        for child in node.get("children", []):
            if isinstance(child, str):
                element = elements.get(child)

                if element is None:
                    warn(f"unknown element {child}, skipped")
                    continue

                add_element(element, bone, depth + 1)
            else:
                add_group(child, bone["name"], depth + 1)

    for node in data.get("outliner", []):
        if isinstance(node, dict):
            add_group(node, None, 0)
        else:
            element = elements.get(node)

            if element is None:
                warn(f"unknown element {node}, skipped")
                continue

            bone = {"name": unique_name(f"bone_{len(bones)}"), "pivot": [0, 0, 0]}
            add_element(element, bone, 0)
            bones.append(bone)

    model = {
        "texture": {
            "width": resolution.get("width", 64),
            "height": resolution.get("height", 64),
        },
        "scale": 1.0,
        "bounds": {"width": 1.0, "height": 2.0, "depth": 1.0},
        "bones": bones,
        "layers": ["base"],
        "clips": {},
    }

    return model


def convert(geometry_path, animation_path):
    if geometry_path.suffix == ".bbmodel":
        return convert_bbmodel(geometry_path)

    geometry = json.loads(geometry_path.read_text(encoding="utf-8"))

    if "minecraft:geometry" in geometry:
        geometry = geometry["minecraft:geometry"][0]
    elif "geometry" in geometry:
        geometry = next(iter(geometry["geometry"].values()))

    description = geometry.get("description", {})
    layers = ["base"]

    model = {
        "texture": {
            "width": description.get("texture_width", 64),
            "height": description.get("texture_height", 64),
        },
        "scale": 1.0,
        "bounds": {
            "width": description.get("visible_bounds_width", 1.0),
            "height": description.get("visible_bounds_height", 2.0),
            "depth": description.get("visible_bounds_width", 1.0),
        },
        "bones": [convert_bone(bone, layers) for bone in geometry["bones"]],
        "layers": layers,
        "clips": {},
    }

    if animation_path is not None:
        animations = json.loads(animation_path.read_text(encoding="utf-8")).get("animations", {})

        for name, source in animations.items():
            leaf, clip = convert_clip(name, source)
            model["clips"][leaf] = clip

    return model


def format_value(value, indent):
    pad = "  " * indent

    if isinstance(value, dict):
        if not value:
            return "{}"

        lines = ["{"]

        for index, (key, item) in enumerate(value.items()):
            comma = "," if index + 1 < len(value) else ""
            lines.append(f'{pad}  {json.dumps(key)}: {format_value(item, indent + 1)}{comma}')

        lines.append(f"{pad}}}")
        return "\n".join(lines)

    if isinstance(value, list):
        if all(not isinstance(item, (dict, list)) for item in value):
            return "[" + ", ".join(json.dumps(item) for item in value) + "]"

        lines = ["["]

        for index, item in enumerate(value):
            comma = "," if index + 1 < len(value) else ""
            lines.append(f"{pad}  {format_value(item, indent + 1)}{comma}")

        lines.append(f"{pad}]")
        return "\n".join(lines)

    return json.dumps(value)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("geometry", type=Path, help="Blockbench .geo.json or legacy geometry file")
    parser.add_argument("animation", type=Path, nargs="?", help="Blockbench .animation.json file")
    parser.add_argument("output", type=Path, help="Output native model JSON")
    args = parser.parse_args()

    model = convert(args.geometry, args.animation)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(format_value(model, 0) + "\n", encoding="utf-8", newline="\r\n")

    print(f"Wrote {args.output} ({len(model['bones'])} bones, {len(model['clips'])} clips)")


if __name__ == "__main__":
    main()
