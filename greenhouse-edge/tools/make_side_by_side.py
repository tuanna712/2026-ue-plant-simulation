"""Put a sim camera frame next to a reference photo from the same viewpoint (checklist step B1b.9).

    uv run python tools/make_side_by_side.py
    uv run python tools/make_side_by_side.py --photo other.jpg --sim ../greenhouse-sim/Saved/CameraRigCheck/Seed4/rgb.png

The sim frame defaults to the ReferenceView test capture (the photo viewpoint) (run the Unreal tests with Metal first). The photo is
centre-cropped to the sim frame's aspect ratio and scaled to its height, so both show the same field of view if the
photo was taken with a similar lens (the D435 colour camera: about 69 degrees horizontal). Each half gets a label.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SIM = ROOT / "greenhouse-sim" / "Saved" / "CameraRigCheck" / "Reference" / "rgb.png"
DEFAULT_PHOTO = ROOT / "greenhouse-edge" / "data" / "reference" / "row_01.png"
DEFAULT_OUT = ROOT / "greenhouse-edge" / "runs" / "side_by_side.png"
GAP_PX = 8
LABEL_PX = 28


def crop_to_aspect(image: Image.Image, aspect: float) -> Image.Image:
    """Largest centred crop with width / height = aspect."""
    w, h = image.size
    if w / h > aspect:
        new_w = round(h * aspect)
        left = (w - new_w) // 2
        return image.crop((left, 0, left + new_w, h))
    new_h = round(w / aspect)
    top = (h - new_h) // 2
    return image.crop((0, top, w, top + new_h))


def side_by_side(sim: Image.Image, photo: Image.Image, labels: tuple[str, str] = ("sim", "photo")) -> Image.Image:
    """Sim on the left, photo (cropped and scaled to the sim frame) on the right, a label strip below each."""
    sim = sim.convert("RGB")
    photo = crop_to_aspect(photo.convert("RGB"), sim.width / sim.height).resize(sim.size, Image.LANCZOS)
    out = Image.new("RGB", (2 * sim.width + GAP_PX, sim.height + LABEL_PX), (24, 24, 24))
    out.paste(sim, (0, 0))
    out.paste(photo, (sim.width + GAP_PX, 0))
    draw = ImageDraw.Draw(out)
    for x, text in ((0, labels[0]), (sim.width + GAP_PX, labels[1])):
        draw.text((x + 8, sim.height + 7), text, fill=(230, 230, 230))
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--photo", type=Path, default=DEFAULT_PHOTO,
                        help=f"reference photo from the camera's viewpoint (default {DEFAULT_PHOTO.relative_to(ROOT)})")
    parser.add_argument("--sim", type=Path, default=DEFAULT_SIM, help=f"sim frame (default {DEFAULT_SIM.relative_to(ROOT)})")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help=f"output PNG (default {DEFAULT_OUT.relative_to(ROOT)})")
    args = parser.parse_args(argv)
    for path in (args.sim, args.photo):
        if not path.is_file():
            print(f"make_side_by_side: no file {path}", file=sys.stderr)
            return 1
    out = side_by_side(Image.open(args.sim), Image.open(args.photo), ("sim: " + args.sim.parent.name, "photo: " + args.photo.name))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    out.save(args.out)
    print(f"make_side_by_side: wrote {args.out} ({out.width} x {out.height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
