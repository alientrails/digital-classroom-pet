#!/usr/bin/env python3
"""Turn the raw Runway art into the small files the firmware loads.

    assets/raw/ + assets/runway-manifest.json  -->  data/   (flashed as LittleFS)

Run from anywhere:  python3 tools/convert_assets.py
Needs Pillow and NumPy (and SciPy, only if a strip's frames overlap cells).

Output layout
    data/pets.json                              everything the firmware needs to know
    data/pets/<id>[/<coat>]/<id>_r_<frame>.png  192x192, facing right
    data/pets/<id>[/<coat>]/<id>_l_<frame>.png  same, mirrored (LVGL 8.3 can't flip)
    data/pets/<id>[/<coat>]/portrait.bin        256x256, for the pet picker (see save_raw)
    data/hand/<style>/<tone>_<frame>.png        192x192, sleeve cuff on the top edge
    data/scenes/<scene>.jpg                     1920x480 background
    data/items/<item>.png  data/ui/<icon>.png   96x96 toys, 72x72 menu icons
    data/numbers/<1-10>.png                     180 tall: left half the number, right half
                                                the order it is written in (black = first)
"""
import json
import shutil
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parent.parent
RAW, OUT = ROOT / "assets/raw", ROOT / "data"

CANVAS = 192      # sprite width and height
FEET_Y = 184      # the row a pet's feet stand on inside its sprite
SOLID = 16        # alpha above this counts as "part of the drawing"
DEFAULT_GROUND_Y = 336

# The brief puts the ground at y=336, but in the finished paintings that row is
# a wall, a shop door or a flower bed. These rows are where the walkable ground
# really is. Scenes not listed here use DEFAULT_GROUND_Y.
GROUND_Y = {"home": 400, "park": 392, "forest": 396, "garden": 396, "city": 420,
            "sky": 380, "meadow": 390, "beach": 392, "desert": 382, "canyon": 382}

# How a hand writes each number: the middle of the marker line, as (x, y) points on
# numbers.png shrunk to 1280x720. A number with two lists lifts the marker in between.
STROKES = {
    1: [[(125, 90), (123, 292)]],
    2: [[(310, 123), (330, 100), (368, 88), (405, 105), (415, 140), (395, 180), (360, 220),
         (310, 285), (340, 292), (390, 285), (438, 283)]],
    3: [[(568, 102), (615, 86), (655, 100), (660, 130), (640, 160), (607, 178), (650, 190),
         (682, 230), (670, 280), (620, 303), (575, 290), (557, 270)]],
    4: [[(827, 95), (808, 170), (806, 200), (860, 202), (920, 195)], [(928, 92), (922, 180), (918, 296)]],
    5: [[(1188, 90), (1103, 96), (1092, 140), (1078, 185), (1130, 173), (1175, 190), (1196, 240),
         (1175, 285), (1120, 305), (1080, 292), (1066, 278)]],
    6: [[(143, 445), (105, 470), (65, 530), (48, 590), (60, 635), (110, 660), (165, 640), (187, 590),
         (165, 555), (125, 545), (75, 580)]],
    7: [[(302, 458), (360, 455), (418, 453), (395, 515), (360, 590), (338, 655)]],
    8: [[(655, 475), (640, 455), (605, 447), (560, 465), (552, 495), (600, 530), (650, 565), (662, 605),
         (640, 650), (597, 663), (550, 650), (533, 610), (550, 570), (600, 532), (650, 505), (655, 475)]],
    9: [[(898, 470), (880, 450), (845, 445), (800, 465), (785, 505), (800, 545), (835, 555), (875, 535),
         (895, 490), (895, 570), (890, 660)]],
    10: [[(1052, 462), (1048, 550), (1042, 658)],
         [(1170, 462), (1130, 485), (1108, 540), (1108, 600), (1130, 645), (1165, 655), (1205, 640),
          (1230, 590), (1232, 530), (1215, 480), (1170, 462)]],
}
NUMBER_HEIGHT = 180

TOY = {"cat": "yarn", "bird": "feather_wand"}   # everyone else gets the ball


def alpha(im):
    """True wherever the picture has something drawn."""
    return np.array(im)[:, :, 3] > SOLID


def trim(im):
    """Crop away the transparent border."""
    ys, xs = np.nonzero(alpha(im))
    return im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))


def split(path):
    """Cut a 4-frame strip into 4 full-height cells."""
    im = Image.open(path).convert("RGBA")
    w, h = im.size
    solid = alpha(im)
    if not any(solid[:, w * q // 4].any() for q in (1, 2, 3)):
        return [im.crop((w * q // 4, 0, w * (q + 1) // 4, h)) for q in range(4)]

    # A drawing crosses a cell border, so use the 4 largest separate shapes.
    from scipy import ndimage
    labels, count = ndimage.label(solid)
    if count < 4:
        raise SystemExit(f"{path}: cannot find 4 separate frames, needs a re-roll")
    sizes = ndimage.sum(solid, labels, range(1, count + 1))
    biggest = np.argsort(sizes)[-4:] + 1
    boxes = sorted((ndimage.find_objects(labels)[i - 1][1].start, i) for i in biggest)
    cells, pixels = [], np.array(im)
    for _, i in boxes:
        cells.append(Image.fromarray(np.where((labels == i)[..., None], pixels, 0).astype("uint8")))
    return cells


def union_crop(cells):
    """Crop all cells to one shared box, so an animation does not jitter."""
    b = [Image.fromarray(alpha(c)).getbbox() for c in cells]
    box = (min(x[0] for x in b), min(x[1] for x in b), max(x[2] for x in b), max(x[3] for x in b))
    return [c.crop(box) for c in cells]


def resize(im, f):
    return im.resize((max(1, round(im.width * f)), max(1, round(im.height * f))), Image.LANCZOS)


def save(im, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path, optimize=True)


def save_raw(im, path):
    """Save as the bytes LVGL draws: 16-bit colour (low byte first), then transparency.

    Unpacking a PNG this big needs more spare memory than the board has left.
    """
    p = np.array(im).astype(int)
    c = (p[..., 0] >> 3) << 11 | (p[..., 1] >> 2) << 5 | p[..., 2] >> 3
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(np.stack([c & 255, c >> 8, p[..., 3]], -1).astype("uint8").tobytes())


def fit(im, size):
    """Trim, then centre in a size x size square."""
    im = trim(im)
    im = resize(im, (size - 2) / max(im.size))
    out = Image.new("RGBA", (size, size))
    out.paste(im, ((size - im.width) // 2, (size - im.height) // 2))
    return out


def convert_pet(pid, raw, out, manifest):
    """One pet (or one cat coat). Returns where a petting hand should land."""
    walk = dict(zip(manifest["walk_strip_order"], union_crop(split(raw / "walk_strip.png"))))
    pose = dict(zip(manifest["pose_strip_order"], map(trim, split(raw / "pose_strip.png"))))
    frames = {**walk, **pose}

    # One scale for every frame, so the pet never changes size.
    f = min((CANVAS - 4) / max(i.width for i in frames.values()),
            (FEET_Y - 4) / max(i.height for i in frames.values()))
    for name, im in frames.items():
        im = resize(im, f)
        sprite = Image.new("RGBA", (CANVAS, CANVAS))
        sprite.paste(im, ((CANVAS - im.width) // 2, FEET_Y - im.height))
        save(sprite, out / f"{pid}_r_{name}.png")
        save(ImageOps.mirror(sprite), out / f"{pid}_l_{name}.png")
        if name == "petted":
            # Look only at the front half: a raised tail can be taller than the head.
            ys, xs = np.nonzero(alpha(sprite))
            front = xs > (xs.min() + xs.max()) / 2
            top = int(ys[front].min())
            head = front & (ys < top + 24)
            spot = {"petted_top": top, "petted_x": int(xs[head].mean())}
    save_raw(fit(Image.open(raw / "base.png").convert("RGBA"), 256), out / "portrait.bin")
    return spot


def convert_hand(style, tones, order):
    """All tones of one hand style at one scale. Returns the touch point."""
    strips = {t: split(RAW / f"hand/{style}/{t}_strip.png") for t in tones}
    boxes = [Image.fromarray(alpha(c)).getbbox() for s in strips.values() for c in s]
    f = CANVAS / max(max(b[2] - b[0] for b in boxes), max(b[3] for b in boxes))
    for tone, cells in strips.items():
        for name, cell in zip(order, cells):
            # Trim the sides only where needed; the cuff is cut flat at the top.
            im = resize(trim(cell), f * 0.98)
            sprite = Image.new("RGBA", (CANVAS, CANVAS))
            sprite.paste(im, ((CANVAS - im.width) // 2, 0))
            save(sprite, OUT / f"hand/{style}/{tone}_{name}.png")
            if name == "rest":
                ys, xs = np.nonzero(alpha(sprite))
                low = ys > ys.max() - 12
                touch = {"touch_x": int(xs[low].mean()), "touch_y": int(ys.max())}
    return touch


def convert_number(sheet, n):
    """Cut out one number and work out the order in which its ink goes down."""
    scale = sheet.width / 1280
    corners = np.array([p for s in STROKES[n] for p in s])
    box = np.concatenate([corners.min(0) - 45, corners.max(0) + 45]) * scale
    cell = sheet.crop(tuple(int(v) for v in box))
    ink = np.array(cell)
    ink[ink[:, :, 3] < 40] = 0                       # drop faint specks
    cell = Image.fromarray(ink)
    left, top, right, bottom = Image.fromarray(alpha(cell)).getbbox()
    f = NUMBER_HEIGHT / (bottom - top)
    im = resize(cell.crop((left, top, right, bottom)), f)
    im = im.crop((0, 0, im.width, NUMBER_HEIGHT))

    # Points along the strokes, evenly spaced, in the small picture's pixels.
    dots = []
    for stroke in STROKES[n]:
        for a, b in zip(stroke, stroke[1:]):
            a, b = ((np.array(p) * scale - box[:2].astype(int) - (left, top)) * f for p in (a, b))
            steps = max(2, int(np.hypot(*(b - a))))
            dots += [a + (b - a) * t for t in np.linspace(0, 1, steps, endpoint=False)]
    dots = np.array(dots)
    # Each pixel is inked when the marker passes the nearest point.
    ys, xs = np.mgrid[:im.height, :im.width]
    far = (xs[..., None] - dots[:, 0]) ** 2 + (ys[..., None] - dots[:, 1]) ** 2
    order = (far.argmin(-1) * 255 // (len(dots) - 1)).astype("uint8")

    both = Image.new("RGBA", (im.width * 2, im.height))
    both.paste(im, (0, 0))
    both.paste(Image.fromarray(order), (im.width, 0))
    save(both, OUT / f"numbers/{n}.png")


def title(s):
    return s.replace("_", " ").capitalize()


def main():
    manifest = json.loads((ROOT / "assets/runway-manifest.json").read_text())
    shutil.rmtree(OUT, ignore_errors=True)   # data/ is entirely generated
    result = {"pets": [], "scenes": {}, "hand": {"tones": [], "styles": {}}}

    for pid, p in manifest["pets"].items():
        fly = p["walk_mode"] == "fly"
        entry = {"id": pid, "name": title(pid), "walk_mode": p["walk_mode"],
                 "speed": 60 if fly else 40, "scenes": p["scenes"],
                 "hand_style": p["hand_style"], "toy": TOY.get(pid, "ball"), "coats": []}
        if "coats" in p:   # default coat first
            for c in sorted(p["coats"], key=lambda c: (c != p["default_coat"], c)):
                spot = convert_pet(pid, RAW / f"pets/{pid}/{c}", OUT / f"pets/{pid}/{c}", manifest)
                entry["coats"].append({"id": c, "name": title(c), **spot})
        else:
            entry.update(convert_pet(pid, RAW / f"pets/{pid}", OUT / f"pets/{pid}", manifest))
        result["pets"].append(entry)

    hand = manifest["hand"]
    for style, tones in hand["styles"].items():
        result["hand"]["styles"][style] = convert_hand(style, tones, hand["strip_order"])
        result["hand"]["tones"] = list(tones)
    result["hand"]["default_tone"] = hand["default_tone"]

    for s in manifest["scenes"]:
        im = Image.open(RAW / f"scenes/{s}.jpg").convert("RGB").resize((1920, 480), Image.LANCZOS)
        (OUT / "scenes").mkdir(exist_ok=True)
        im.save(OUT / f"scenes/{s}.jpg", quality=85, progressive=False)  # decoder needs baseline
        result["scenes"][s] = {"ground_y": GROUND_Y.get(s, DEFAULT_GROUND_Y)}

    for im, name in zip(split(RAW / "items/items_strip.png"), manifest["items_strip"]["order"]):
        save(fit(im, 96), OUT / f"items/{name}.png")
    for im, name in zip(split(RAW / "ui/icons_strip.png"), manifest["ui_icons_strip"]["order"]):
        save(fit(im, 72), OUT / f"ui/{name}.png")

    sheet = Image.open(RAW / "numbers/numbers.png").convert("RGBA")
    for n in STROKES:
        convert_number(sheet, n)

    # The little heart that floats up after petting, drawn big then shrunk smooth.
    heart = Image.new("RGBA", (320, 320))
    d = ImageDraw.Draw(heart)
    for x in (20, 140):
        d.ellipse((x, 40, x + 160, 200), fill="#ef7f8e")
    d.polygon([(32, 158), (288, 158), (160, 300)], fill="#ef7f8e")
    save(heart.resize((40, 40), Image.LANCZOS), OUT / "ui/heart.png")

    (OUT / "pets.json").write_text(json.dumps(result, indent=1) + "\n")
    files = [f for f in OUT.rglob("*") if f.is_file()]
    print(f"{len(files)} files, {sum(f.stat().st_size for f in files) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
