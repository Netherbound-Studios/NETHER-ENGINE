# Writes the animation test data in this folder: python3 tests/anim/generate.py (from the repo root).
# The image is tests/tilemaps/tiles.png: 4 x 2 frames of 16 px (frame 7: left black, right white).
import json
out = "tests/anim"
nether = {
    "image": "../tilemaps/tiles.png", "frame_width": 16, "frame_height": 16, "columns": 4, "rows": 2,
    "origin": [0.5, 1],
    "animations": [
        {"name": "idle", "frames": [0, 1, 2, 3], "fps": 10, "loop": "loop"},
        {"name": "jump", "frames": [4, 5], "durations": [50, 150], "loop": "once"},
        {"name": "wave", "frames": [0, 1, 2, 3], "fps": 10, "loop": "pingpong"},
        {"name": "half", "frames": [7], "fps": 1, "loop": "loop"},
    ],
}
open(f"{out}/hero.anim.json", "w").write(json.dumps(nether, indent=1))

def frame(x, y, w, h, sx, sy, duration):
    return {"frame": {"x": x, "y": y, "w": w, "h": h}, "rotated": False, "trimmed": (w, h) != (16, 16),
            "spriteSourceSize": {"x": sx, "y": sy, "w": w, "h": h}, "sourceSize": {"w": 16, "h": 16}, "duration": duration}
frames = [frame(0, 0, 16, 16, 0, 0, 100), frame(16, 0, 16, 16, 0, 0, 100), frame(32, 0, 16, 16, 0, 0, 200),
          frame(48, 0, 16, 16, 0, 0, 100), frame(56, 16, 8, 16, 8, 0, 100)]  # last: the white half, trimmed
meta = {"app": "https://www.aseprite.org/", "version": "1.3", "image": "../tilemaps/tiles.png", "format": "RGBA8888",
        "size": {"w": 64, "h": 32}, "scale": "1",
        "frameTags": [{"name": "walk", "from": 0, "to": 3, "direction": "forward", "color": "#000000ff"},
                      {"name": "back", "from": 0, "to": 3, "direction": "reverse", "color": "#000000ff"},
                      {"name": "bounce", "from": 0, "to": 2, "direction": "pingpong", "color": "#000000ff"},
                      {"name": "trimmed", "from": 4, "to": 4, "direction": "forward", "color": "#000000ff"}]}
open(f"{out}/aseprite_array.json", "w").write(json.dumps({"frames": frames, "meta": meta}, indent=1))
hash_frames = {f"hero {i}.aseprite": f for i, f in enumerate(frames[:3])}
open(f"{out}/aseprite_hash.json", "w").write(json.dumps({"frames": hash_frames, "meta": dict(meta, frameTags=[])}, indent=1))
bad = dict(nether, animations=[{"name": "oops", "frames": [99], "fps": 10}])
open(f"{out}/bad.anim.json", "w").write(json.dumps(bad))
print("ok")
