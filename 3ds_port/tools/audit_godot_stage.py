"""Read-only inventory of a Godot 4 level scene (.tscn) for stage porting.

    python audit_godot_stage.py <path_to_level.tscn> [--all] [--limit N]

Prints the tile map layers and tileset, the camera zones (activation and
limit rects in world coordinates), checkpoints, the player spawn, boss
shutter doors, enemy/boss spawners and triggers, and the decorative or
interactive Sprite2D / AnimatedSprite2D props with world coordinates and
their offset / centered metadata.

World positions add the `position` of every ancestor that is present in the
scene file.  Nodes that only exist inside an instanced sub-scene are not
visible here, so their offsets count as zero.  Scale and rotation are not
applied; nodes that carry them are flagged with `*`.
"""
import argparse
import re
import sys
from pathlib import Path

NODE_RE = re.compile(r"^\[node\s+(.*)\]\s*$")
EXT_RE = re.compile(r"^\[ext_resource\s+(.*)\]\s*$")
ATTR_RE = re.compile(r'(\w+)=("(?:[^"\\]|\\.)*"|\w+\([^)]*\)|\[[^\]]*\]|[^\s\]]+)')
VEC_RE = re.compile(r"Vector2\(\s*([-\d.e]+)\s*,\s*([-\d.e]+)\s*\)")
RECT_RE = re.compile(r"Rect2\(\s*([-\d.e]+)\s*,\s*([-\d.e]+)\s*,\s*([-\d.e]+)\s*,\s*([-\d.e]+)\s*\)")
EXT_ID_RE = re.compile(r'ExtResource\("?([^")]+)"?\)')
BYTES_RE = re.compile(r'PackedByteArray\("([^"]*)"\)')


class Node:
    def __init__(self, attrs):
        self.name = attrs.get("name", "").strip('"')
        self.type = attrs.get("type", "").strip('"')
        self.parent = attrs.get("parent", "").strip('"') if "parent" in attrs else None
        self.instance = attrs.get("instance", "")
        self.groups = attrs.get("groups", "")
        self.props = {}
        self.path = None


def parse(path):
    exts, nodes = {}, []
    current = None
    for raw in Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.rstrip()
        m = EXT_RE.match(line)
        if m:
            attrs = dict(ATTR_RE.findall(m.group(1)))
            exts[attrs.get("id", "").strip('"')] = (attrs.get("type", "").strip('"'),
                                                    attrs.get("path", "").strip('"'))
            continue
        m = NODE_RE.match(line)
        if m:
            current = Node(dict(ATTR_RE.findall(m.group(1))))
            nodes.append(current)
            continue
        if line.startswith("["):
            current = None
            continue
        if current is not None and " = " in line:
            key, value = line.split(" = ", 1)
            current.props[key.strip()] = value.strip()
    by_path = {}
    for node in nodes:
        if node.parent is None:
            node.path = "."
        elif node.parent == ".":
            node.path = node.name
        else:
            node.path = node.parent + "/" + node.name
        by_path[node.path] = node
    return exts, nodes, by_path


def vec(node, key, default=(0.0, 0.0)):
    m = VEC_RE.search(node.props.get(key, ""))
    return (float(m.group(1)), float(m.group(2))) if m else default


def world_pos(node, by_path):
    x, y = vec(node, "position")
    parent = node.parent
    while parent is not None:
        p = by_path.get(parent)
        if p is None:
            parent = parent.rsplit("/", 1)[0] if "/" in parent else (None if parent == "." else ".")
            continue
        px, py = vec(p, "position")
        x, y = x + px, y + py
        parent = p.parent
    return x, y


def is_transformed(node, by_path):
    cur = node
    while cur is not None:
        if "scale" in cur.props or "rotation" in cur.props or "transform" in cur.props:
            return True
        cur = by_path.get(cur.parent) if cur.parent not in (None,) else None
    return False


def rect_world(node, key, by_path):
    m = RECT_RE.search(node.props.get(key, ""))
    if not m:
        return None
    ox, oy = world_pos(node, by_path)
    x, y, w, h = (float(v) for v in m.groups())
    return (ox + x, oy + y, ox + x + w, oy + y + h)


def instance_path(node, exts):
    m = EXT_ID_RE.search(node.instance)
    return exts.get(m.group(1), ("", ""))[1] if m else ""


def res_path(value, exts):
    m = EXT_ID_RE.search(value or "")
    return exts.get(m.group(1), ("", "?"))[1].replace("res://", "") if m else None


def fmt_rect(r):
    return f"({r[0]:.0f},{r[1]:.0f})-({r[2]:.0f},{r[3]:.0f})  [{r[2]-r[0]:.0f}x{r[3]-r[1]:.0f}]"


def section(title, rows, limit, show_all):
    print(f"\n== {title} ({len(rows)}) ==")
    shown = rows if show_all else rows[:limit]
    for row in shown:
        print("  " + row)
    if len(rows) > len(shown):
        print(f"  ... {len(rows) - len(shown)} more (use --all)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("scene", help="path to a Godot .tscn level")
    ap.add_argument("--all", action="store_true", help="do not truncate long lists")
    ap.add_argument("--limit", type=int, default=25, help="rows per section (default 25)")
    args = ap.parse_args()

    scene = Path(args.scene)
    if not scene.is_file():
        print(f"not a file: {scene}", file=sys.stderr)
        return 1
    exts, nodes, by_path = parse(scene)
    print(f"Scene: {scene}  ({len(nodes)} nodes)")

    def mark(n):
        return "*" if is_transformed(n, by_path) else ""

    # Tile map layers
    rows = []
    for n in nodes:
        if n.type in ("TileMapLayer", "TileMap"):
            ts = res_path(n.props.get("tile_set"), exts) or "-"
            data = BYTES_RE.search(n.props.get("tile_map_data", ""))
            cells = ""
            if data:
                try:
                    import base64
                    raw = base64.b64decode(data.group(1) + "===")
                    cells = f" ~{max(0, (len(raw) - 2) // 12)} cells"
                except Exception:
                    pass
            col = n.props.get("collision_enabled", "default(true)")
            rows.append(f"{n.path:<16} z={n.props.get('z_index', '0'):>3} collision={col}{cells}  tileset={ts}")
    section("TileMap layers / tilesets", rows, args.limit, args.all)

    # Camera zones
    rows = []
    for n in nodes:
        if "activation_rect" in n.props or "limit_rect" in n.props:
            act = rect_world(n, "activation_rect", by_path)
            lim = rect_world(n, "limit_rect", by_path)
            rows.append(f"{n.name}\n      activate {fmt_rect(act) if act else '-'}\n      limits   {fmt_rect(lim) if lim else '-'}")
    section("CameraZone nodes (world rects)", rows, args.limit, args.all)

    # Spawn, checkpoints, doors, spawners
    def classify(n):
        low = (n.name + " " + instance_path(n, exts) + " " + n.type).lower()
        if "checkpoint" in low or "check_point" in low:
            return "checkpoint"
        if n.name.lower().startswith("player") and n.type != "" or "player.tscn" in low:
            return "spawn"
        if any(k in low for k in ("boss_door", "bossdoor", "shutter", "boss_gate")):
            return "door"
        if "spawnpoint" in low and n.type == "Marker2D":
            return "marker"
        if any(k in low for k in ("spawner", "boss", "scenes/enemies/", "enemy", "trigger", "event", "relocate")):
            return "spawner"
        return None

    groups = {"spawn": [], "checkpoint": [], "door": [], "spawner": [], "marker": []}
    for n in nodes:
        kind = classify(n)
        if not kind:
            continue
        if "/Light" in n.path or "Light2D" in n.type:
            continue
        x, y = world_pos(n, by_path)
        what = instance_path(n, exts).replace("res://scenes/", "") or n.type
        extra = ""
        if n.type == "Area2D" or "CollisionShape2D" in n.type:
            extra = " (trigger area)"
        groups[kind].append(f"{n.path:<38} ({x:.0f},{y:.0f}){mark(n)}  {what}{extra}")
    section("Player spawn", groups["spawn"], args.limit, args.all)
    section("Checkpoints", groups["checkpoint"], args.limit, args.all)
    section("Boss shutter / boss doors", groups["door"], args.limit, args.all)
    section("Enemy / boss spawners and triggers", groups["spawner"], args.limit, args.all)
    markers = groups["marker"]
    print(f"\n== Spawn markers: {len(markers)} Marker2D SpawnPoint nodes"
          f"{'' if not markers else ' (first: ' + markers[0].split('  ')[0].strip() + ')'} ==")

    # Sprites
    rows = []
    for n in nodes:
        if n.type not in ("Sprite2D", "AnimatedSprite2D"):
            continue
        if "Light2D" in n.path.split("/")[-2:][0] or "/PointLight" in n.path:
            continue
        x, y = world_pos(n, by_path)
        off = vec(n, "offset")
        centered = n.props.get("centered", "true")
        tex = res_path(n.props.get("texture"), exts) or ("frames" if "sprite_frames" in n.props else "-")
        tex = tex.split("/")[-1] if tex else "-"
        rows.append(f"{'A' if n.type.startswith('A') else 'S'} {n.path:<44} ({x:.0f},{y:.0f}){mark(n)} offset=({off[0]:.0f},{off[1]:.0f}) "
                    f"centered={centered} z={n.props.get('z_index', '0')} {tex}")
    section("Sprite2D / AnimatedSprite2D props (S=Sprite2D, AS=Animated)", rows, args.limit, args.all)

    # Instanced scenes summary
    counts = {}
    for n in nodes:
        p = instance_path(n, exts)
        if p:
            key = p.replace("res://scenes/", "")
            counts[key] = counts.get(key, 0) + 1
    rows = [f"{c:>3} x {k}" for k, c in sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))]
    section("Instanced scenes", rows, args.limit, args.all)
    print("\n(* = an ancestor has scale/rotation/transform; world coords ignore it)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
