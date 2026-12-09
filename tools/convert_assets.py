#!/usr/bin/env python3
"""Turn the raw Runway art into the small files the firmware loads.

    assets/raw/ + assets/runway-manifest.json  -->  data/   (flashed as LittleFS)

Run from anywhere:  python3 tools/convert_assets.py
Needs Pillow and NumPy (and SciPy, only if a strip's frames overlap cells).

Output layout
    data/pets.json                              everything the firmware needs to know
    data/pets/<id>[/<coat>]/<id>_r_<frame>.png  192x192, facing right
    data/pets/<id>[/<coat>]/<id>_l_<frame>.png  same, mirrored (LVGL 8.3 can't flip)
    data/pets/<id>[/<coat>]/portrait.png        256x256, for the pet picker
    data/hand/<style>/<tone>_<frame>.png        192x192, sleeve cuff on the top edge
    data/scenes/<scene>.jpg                     1920x480 background
    data/items/<item>.png  data/ui/<icon>.png   96x96 toys, 72x72 menu icons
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

# These pets' "petted" drawings have a light-skinned hand painted in, which
# would clash with the chosen hand tone. Until they are re-rolled, the sitting
# pose stands in. Delete a pet from this set once its new pose strip is saved.
PETTED_HAS_HAND = {"cat", "dog", "unicorn", "dragon", "bird"}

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
    if pid in PETTED_HAS_HAND:
        pose["petted"] = pose["sit"]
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
    save(fit(Image.open(raw / "base.png").convert("RGBA"), 256), out / "portrait.png")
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
