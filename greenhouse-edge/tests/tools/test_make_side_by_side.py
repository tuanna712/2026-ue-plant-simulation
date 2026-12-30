from PIL import Image

import make_side_by_side as msbs


def test_crop_to_aspect_keeps_the_centre():
    image = Image.new("RGB", (400, 100))
    image.paste((255, 0, 0), (150, 0, 250, 100))  # red centre band
    crop = msbs.crop_to_aspect(image, 1.0)
    assert crop.size == (100, 100)
    assert crop.getpixel((50, 50)) == (255, 0, 0)
    tall = msbs.crop_to_aspect(Image.new("RGB", (100, 400)), 2.0)
    assert tall.size == (100, 50)


def test_side_by_side_places_both_at_the_sim_size():
    sim = Image.new("RGB", (848, 480), (0, 200, 0))
    photo = Image.new("RGB", (4000, 3000), (0, 0, 200))  # 4:3 photo, cropped to 848:480
    out = msbs.side_by_side(sim, photo)
    assert out.size == (2 * 848 + msbs.GAP_PX, 480 + msbs.LABEL_PX)
    assert out.getpixel((10, 10)) == (0, 200, 0)
    assert out.getpixel((848 + msbs.GAP_PX + 10, 10)) == (0, 0, 200)


def test_main_writes_the_image(tmp_path):
    sim, photo, out = tmp_path / "sim.png", tmp_path / "photo.jpg", tmp_path / "out" / "sbs.png"
    Image.new("RGB", (848, 480)).save(sim)
    Image.new("RGB", (1200, 900)).save(photo)
    assert msbs.main(["--sim", str(sim), "--photo", str(photo), "--out", str(out)]) == 0
    assert Image.open(out).size == (2 * 848 + msbs.GAP_PX, 480 + msbs.LABEL_PX)
    assert msbs.main(["--sim", str(tmp_path / "missing.png"), "--photo", str(photo), "--out", str(out)]) == 1
