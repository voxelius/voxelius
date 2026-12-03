"""
Generate the builtin player actor model.

The geometry follows the 64x64 player skin layout: head at 0,0, body at 16,16,
right arm at 40,16, left arm at 32,48, right leg at 0,16 and left leg at 16,48.
The arms are three units wide by default, which is what an Alex skin expects;
pass --classic for the four unit arms of a Steve skin. The UV space is always
the 64x64 layout, so the skin image may be any integer multiple of it.

The walk cycle follows the Java edition humanoid model: the legs swing
cos(angle) * 1.4 rad and the arms cos(angle + pi) * 1.0 rad, and the clip plays
one full cycle per second. The game scales its weight and playback rate by the
travel speed, the same way the Java edition scales the swing by the distance
covered. The idle clip holds the rest pose because the Java edition has no idle
animation.
"""

import argparse
import json
import math
from pathlib import Path

BODY_HALF_WIDTH = 4.0
BODY_BOTTOM = 12.0
BODY_TOP = 24.0
HEAD_TOP = 32.0
HIP = 12.0
SHOULDER = 22.0
SLIM_ARM_WIDTH = 3.0
CLASSIC_ARM_WIDTH = 4.0


def cube(min_corner, max_corner, uv):
    return {"min": min_corner, "max": max_corner, "uv": uv}


def build_bones(arm_width):
    arm_pivot = BODY_HALF_WIDTH + arm_width * 0.5
    arm_min = BODY_HALF_WIDTH + arm_width

    return [
        {"name": "root", "pivot": [0.0, 0.0, 0.0]},
        {
            "name": "body",
            "parent": "root",
            "pivot": [0.0, BODY_TOP, 0.0],
            "cubes": [cube([-BODY_HALF_WIDTH, BODY_BOTTOM, -2.0], [BODY_HALF_WIDTH, BODY_TOP, 2.0], [16, 16])],
        },
        {
            "name": "head",
            "parent": "body",
            "pivot": [0.0, BODY_TOP, 0.0],
            "cubes": [cube([-4.0, BODY_TOP, -4.0], [4.0, HEAD_TOP, 4.0], [0, 0])],
        },
        {
            "name": "arm_r",
            "parent": "body",
            "pivot": [-arm_pivot, SHOULDER, 0.0],
            "cubes": [cube([-arm_min, HIP, -2.0], [-BODY_HALF_WIDTH, BODY_TOP, 2.0], [40, 16])],
        },
        {
            "name": "arm_l",
            "parent": "body",
            "pivot": [arm_pivot, SHOULDER, 0.0],
            "cubes": [cube([BODY_HALF_WIDTH, HIP, -2.0], [arm_min, BODY_TOP, 2.0], [32, 48])],
        },
        {
            "name": "leg_r",
            "parent": "root",
            "pivot": [-2.0, HIP, 0.0],
            "cubes": [cube([-4.0, 0.0, -2.0], [0.0, HIP, 2.0], [0, 16])],
        },
        {
            "name": "leg_l",
            "parent": "root",
            "pivot": [2.0, HIP, 0.0],
            "cubes": [cube([0.0, 0.0, -2.0], [4.0, HIP, 2.0], [16, 48])],
        },
    ]


def build_masks():
    return {"upper": ["body", "head", "arm_r", "arm_l"]}


WALK_LEG_AMPLITUDE = math.degrees(1.4)
WALK_ARM_AMPLITUDE = math.degrees(1.0)
WALK_SAMPLES = 24


def build_walk_clip():
    bones = {
        "leg_r": {"rotation": []},
        "leg_l": {"rotation": []},
        "arm_r": {"rotation": []},
        "arm_l": {"rotation": []},
    }

    for index in range(WALK_SAMPLES + 1):
        time = index / WALK_SAMPLES
        angle = 2.0 * math.pi * time
        forward = math.cos(angle)
        backward = -forward

        bones["leg_r"]["rotation"].append([time, [round(WALK_LEG_AMPLITUDE * forward, 4), 0.0, 0.0]])
        bones["leg_l"]["rotation"].append([time, [round(WALK_LEG_AMPLITUDE * backward, 4), 0.0, 0.0]])
        bones["arm_r"]["rotation"].append([time, [round(WALK_ARM_AMPLITUDE * backward, 4), 0.0, 0.0]])
        bones["arm_l"]["rotation"].append([time, [round(WALK_ARM_AMPLITUDE * forward, 4), 0.0, 0.0]])

    return {"length": 1.0, "loop": True, "bones": bones}


def build_clips():
    return {
        "idle": {
            "length": 1.0,
            "loop": True,
            "bones": {},
        },
        "walk": build_walk_clip(),
        "swing": {
            "length": 0.5,
            "loop": False,
            "bones": {
                "arm_r": {"rotation": [[0.0, [0.0, 0.0, 0.0]], [0.1, [-110.0, 0.0, 0.0]], [0.25, [-70.0, 0.0, 0.0]], [0.5, [0.0, 0.0, 0.0]]]},
                "body": {"rotation": [[0.0, [0.0, 0.0, 0.0]], [0.1, [0.0, -10.0, 0.0]], [0.5, [0.0, 0.0, 0.0]]]},
            },
        },
    }


def build_model(slim):
    arm_width = SLIM_ARM_WIDTH if slim else CLASSIC_ARM_WIDTH

    return {
        "texture": {"width": 64, "height": 64},
        "layers": ["base"],
        "scale": 0.9375,
        "bounds": {"width": 0.6, "height": 1.8, "depth": 0.6},
        "bones": build_bones(arm_width),
        "masks": build_masks(),
        "clips": build_clips(),
    }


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
    parser.add_argument(
        "-o",
        "--output",
        type=Path,
        default=Path(__file__).parent.parent / "data" / "builtin" / "models" / "actor" / "player.json",
        help="Output model JSON path (default: data/builtin/models/actor/player.json)",
    )
    parser.add_argument(
        "--classic",
        action="store_true",
        help="Use four unit arms for a Steve skin instead of three unit arms for an Alex skin",
    )
    args = parser.parse_args()

    model = build_model(not args.classic)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(format_value(model, 0) + "\n", encoding="utf-8", newline="\r\n")

    print(f"Wrote {args.output} ({len(model['bones'])} bones, {len(model['clips'])} clips)")


if __name__ == "__main__":
    main()
