# Writes the tilemap test data in this folder: python3 tests/tilemaps/generate.py (from the repo root).
import base64, gzip, json, struct, zlib, os
out = "tests/tilemaps"

# ---- tiles.png: 4 x 2 tiles of 16 px. 1 red, 2 green, 3 blue, 4 yellow, 5 white, 6 magenta,
#      7: top half black / bottom half white, 8: left half black / right half white
colors = [(255,0,0),(0,255,0),(0,0,255),(255,255,0),(255,255,255),(255,0,255),None,None]
W, H = 64, 32
px = [[(0,0,0,255)]*W for _ in range(H)]
for t in range(8):
    tx, ty = (t % 4) * 16, (t // 4) * 16
    for y in range(16):
        for x in range(16):
            if t == 6: c = (0,0,0) if y < 8 else (255,255,255)
            elif t == 7: c = (0,0,0) if x < 8 else (255,255,255)
            else: c = colors[t]
            px[ty+y][tx+x] = c + (255,)
raw = b"".join(b"\x00" + bytes(v for p in row for v in p) for row in px)
def chunk(tag, data): return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
open(f"{out}/tiles.png", "wb").write(png)

# ---- tiles.tsj: an external Tiled tileset with per-tile data
tileset = {
    "type": "tileset", "name": "tiles", "image": "tiles.png", "imagewidth": 64, "imageheight": 32,
    "tilewidth": 16, "tileheight": 16, "columns": 4, "tilecount": 8, "margin": 0, "spacing": 0,
    "tiles": [
        {"id": 1, "properties": [{"name": "solid", "type": "bool", "value": True}]},  # green: solid
        {"id": 2, "objectgroup": {"objects": [{"id": 1, "x": 0, "y": 0, "polygon": [{"x": 0, "y": 16}, {"x": 16, "y": 0}, {"x": 16, "y": 16}]}]}},  # blue: slope
        {"id": 3, "properties": [{"name": "one_way", "type": "bool", "value": True}]},  # yellow: platform
        {"id": 4, "animation": [{"tileid": 4, "duration": 100}, {"tileid": 5, "duration": 100}],
         "properties": [{"name": "tag", "type": "string", "value": "spikes"}, {"name": "sensor", "type": "bool", "value": True}]},
    ],
}
open(f"{out}/tiles.tsj", "w").write(json.dumps(tileset, indent=1))

def b64(cells, mode):
    data = b"".join(struct.pack("<I", c) for c in cells)
    if mode == "zlib": data = zlib.compress(data)
    if mode == "gzip": data = gzip.compress(data)
    return base64.b64encode(data).decode()

# ---- tiled_basic.tmj: 8 x 6, 16 px
w, h = 8, 6
FH, FV, FD = 0x80000000, 0x40000000, 0x20000000
ground = [0] * (w * h)
for x in range(w): ground[(h - 1) * w + x] = 1          # bottom row: red, on a layer with collision = true
ground[4 * w + 0] = 1                                   # a block at (0, 4)
deco = [0] * (w * h)
deco[1 * w + 1] = 8                                     # (1,1) plain half-tile
deco[1 * w + 2] = 8 | FH                                # (2,1) flipped horizontally
deco[1 * w + 3] = 7 | FD                                # (3,1) diagonal flip of the top/bottom tile
deco[0 * w + 7] = 5                                     # animated
solid = [0] * (w * h)
solid[3 * w + 5] = 2                                    # green (solid by tile property) at (5,3)
solid[3 * w + 6] = 2                                    # and (6,3): merges with (5,3)
solid[4 * w + 7] = 3                                    # blue slope at (7,4)
solid[2 * w + 2] = 4                                    # yellow one-way at (2,2)
solid[2 * w + 3] = 4                                    # (3,2): merges into one platform
tiled = {
    "type": "map", "version": "1.10", "orientation": "orthogonal", "renderorder": "right-down", "infinite": False,
    "width": w, "height": h, "tilewidth": 16, "tileheight": 16,
    "properties": [{"name": "music", "type": "string", "value": "theme.ogg"}, {"name": "gravity", "type": "float", "value": 0.5},
                   {"name": "sky", "type": "color", "value": "#ff336699"}],
    "tilesets": [{"firstgid": 1, "source": "tiles.tsj"}],
    "layers": [
        {"type": "tilelayer", "name": "Ground", "width": w, "height": h, "data": ground, "visible": True, "opacity": 1,
         "properties": [{"name": "collision", "type": "bool", "value": True}]},
        {"type": "group", "name": "Details", "offsetx": 0, "offsety": 0, "layers": [
            {"type": "tilelayer", "name": "Deco", "width": w, "height": h, "encoding": "base64", "compression": "zlib", "data": b64(deco, "zlib")},
        ]},
        {"type": "tilelayer", "name": "Solid", "width": w, "height": h, "encoding": "base64", "compression": "gzip", "data": b64(solid, "gzip")},
        {"type": "objectgroup", "name": "Entities", "objects": [
            {"id": 1, "name": "spawn", "type": "Player", "x": 24, "y": 40, "width": 0, "height": 0, "point": True},
            {"id": 2, "name": "coin1", "class": "Coin", "x": 100, "y": 20, "width": 8, "height": 8,
             "properties": [{"name": "value", "type": "int", "value": 5}, {"name": "secret", "type": "bool", "value": True}]},
            {"id": 3, "name": "zone", "type": "Trigger", "x": 10, "y": 10, "width": 0, "height": 0,
             "polygon": [{"x": 0, "y": 0}, {"x": 20, "y": 0}, {"x": 10, "y": 15}]},
            {"id": 4, "name": "decor", "type": "", "gid": 6, "x": 64, "y": 48, "width": 16, "height": 16},
        ]},
        {"type": "objectgroup", "name": "Colliders", "properties": [{"name": "collision", "type": "bool", "value": True}], "objects": [
            {"id": 5, "name": "", "type": "", "x": 0, "y": 0, "width": 16, "height": 8},
            {"id": 6, "name": "", "type": "", "x": 40, "y": 0, "width": 10, "height": 10, "ellipse": True},
        ]},
    ],
}
open(f"{out}/tiled_basic.tmj", "w").write(json.dumps(tiled, indent=1))

# ---- tiled_infinite.tmj: chunks at negative coordinates, gzip data, embedded tileset
chunk_a = [1] * 16          # a 4x4 chunk of red at (-4, -4)
chunk_b = [0] * 15 + [2]    # a 4x4 chunk at (0, 0) with green in its last cell (3,3)
infinite = {
    "type": "map", "orientation": "orthogonal", "infinite": True, "width": 8, "height": 8, "tilewidth": 16, "tileheight": 16,
    "tilesets": [dict(tileset, firstgid=1, **{"type": None})],
    "layers": [{"type": "tilelayer", "name": "World", "encoding": "base64", "compression": "gzip", "chunks": [
        {"x": -4, "y": -4, "width": 4, "height": 4, "data": b64(chunk_a, "gzip")},
        {"x": 0, "y": 0, "width": 4, "height": 4, "data": b64(chunk_b, "gzip")},
    ], "startx": -4, "starty": -4, "width": 8, "height": 8}],
}
del infinite["tilesets"][0]["type"]
open(f"{out}/tiled_infinite.tmj", "w").write(json.dumps(infinite, indent=1))

# ---- tiled_zstd.tmj: an unsupported compression (error message test)
z = dict(tiled); z["layers"] = [{"type": "tilelayer", "name": "L", "width": w, "height": h, "encoding": "base64", "compression": "zstd", "data": "AAAA"}]
open(f"{out}/tiled_zstd.tmj", "w").write(json.dumps(z))

# ---- level.ldtk: one IntGrid (wall / one_way), a Tiles layer, entities with fields
cw, ch = 10, 6
grid = [0] * (cw * ch)
for x in range(cw): grid[(ch - 1) * cw + x] = 1      # bottom row: walls
grid[3 * cw + 4] = 2; grid[3 * cw + 5] = 2            # a one-way platform
ldtk = {
    "jsonVersion": "1.5.3", "defaultGridSize": 16, "externalLevels": False,
    "defs": {
        "layers": [{"uid": 10, "identifier": "Collision", "type": "IntGrid",
                    "intGridValues": [{"value": 1, "identifier": "wall"}, {"value": 2, "identifier": "one_way"}]},
                   {"uid": 11, "identifier": "Tiles", "type": "Tiles"}, {"uid": 12, "identifier": "Entities", "type": "Entities"}],
        "tilesets": [{"uid": 20, "identifier": "Tiles", "relPath": "tiles.png", "pxWid": 64, "pxHei": 32, "tileGridSize": 16,
                      "spacing": 0, "padding": 0, "__cWid": 4, "__cHei": 2}],
        "entities": [], "enums": [],
    },
    "levels": [{
        "identifier": "Level_0", "uid": 0, "worldX": 0, "worldY": 0, "pxWid": cw * 16, "pxHei": ch * 16,
        "fieldInstances": [{"__identifier": "title", "__type": "String", "__value": "First steps"}],
        "layerInstances": [
            {"__identifier": "Entities", "__type": "Entities", "__cWid": cw, "__cHei": ch, "__gridSize": 16, "__opacity": 1,
             "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "layerDefUid": 12, "visible": True,
             "entityInstances": [
                 {"__identifier": "Player", "iid": "p-1", "width": 16, "height": 24, "px": [40, 64], "__pivot": [0.5, 1],
                  "fieldInstances": [{"__identifier": "lives", "__type": "Int", "__value": 3},
                                     {"__identifier": "color", "__type": "Color", "__value": "#00FF80"},
                                     {"__identifier": "target", "__type": "EntityRef", "__value": {"entityIid": "x"}}]},
             ], "gridTiles": [], "autoLayerTiles": [], "intGridCsv": []},
            {"__identifier": "Tiles", "__type": "Tiles", "__cWid": cw, "__cHei": ch, "__gridSize": 16, "__opacity": 1,
             "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "__tilesetDefUid": 20, "layerDefUid": 11, "visible": True,
             "gridTiles": [{"px": [0, 0], "src": [16, 0], "f": 0, "t": 1}, {"px": [16, 0], "src": [48, 16], "f": 1, "t": 7}],
             "autoLayerTiles": [], "intGridCsv": [], "entityInstances": []},
            {"__identifier": "Collision", "__type": "IntGrid", "__cWid": cw, "__cHei": ch, "__gridSize": 16, "__opacity": 1,
             "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0, "layerDefUid": 10, "visible": True, "intGridCsv": grid,
             "gridTiles": [], "autoLayerTiles": [], "entityInstances": []},
        ],
    }, {"identifier": "Level_1", "uid": 1, "pxWid": 32, "pxHei": 32, "fieldInstances": [], "layerInstances": [], "worldX": 0, "worldY": 0}],
}
open(f"{out}/level.ldtk", "w").write(json.dumps(ldtk, indent=1))
print("wrote", sorted(os.listdir(out)))
