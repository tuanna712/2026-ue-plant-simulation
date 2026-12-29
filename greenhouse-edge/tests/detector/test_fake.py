from dataclasses import replace

import numpy as np
import pytest

from detector import FakeDetector, OracleDetector, iou, make_detector
from detector.http_client import HttpDetector
from profiles import DetectorSettings, FakeDetectorSettings
from protocol import Box, FrameMsg, GroundTruthMsg, Intrinsics, LesionGT, Pose

K = Intrinsics(width=848, height=480, fx=600.0, fy=600.0, cx=424.0, cy=240.0)
RGB = np.zeros((480, 848, 3), dtype=np.uint8)
DEPTH = np.full((480, 848), 500, dtype=np.uint16)
# Three lesions of different sizes, far apart.
LESIONS = (
    LesionGT(1, 0, 1, Box(100, 100, 104, 104), 10),
    LesionGT(2, 0, 2, Box(300, 200, 310, 210), 60),
    LesionGT(3, 0, 3, Box(600, 300, 620, 320), 250),
)


def frame(frame_id: int) -> FrameMsg:
    return FrameMsg(frame_id, 0, frame_id / 30, RGB, DEPTH, K, K, Pose.identity(), Pose.identity())


def gt(frame_id: int, lesions=LESIONS, stencil=None) -> GroundTruthMsg:
    return GroundTruthMsg(frame_id, lesions, stencil)


def matched(detections, lesion: LesionGT) -> bool:
    return any(iou(d.box, lesion.box) >= 0.3 for d in detections)


def test_oracle_returns_every_lesion_big_enough_with_score_one():
    result = OracleDetector(min_size_px=20).detect(frame(1), gt(1))
    assert [d.box for d in result.detections] == [LESIONS[1].box, LESIONS[2].box]
    assert all(d.score == 1.0 and d.label == "lesion" for d in result.detections)
    assert result.error is None


def test_ground_truth_backends_need_ground_truth():
    assert OracleDetector().detect(frame(1), None).error
    assert FakeDetector(FakeDetectorSettings()).detect(frame(1), None).error


def test_fake_recall_follows_size_curve():
    det = FakeDetector(FakeDetectorSettings(false_positives_per_frame=0.0, box_jitter_px=0.0), seed=3)
    n = 2000
    hits = np.zeros(3)
    for i in range(n):
        result = det.detect(frame(i), gt(i))
        hits += [matched(result.detections, lesion) for lesion in LESIONS]
    expected = [det.recall(lesion.size_px) for lesion in LESIONS]
    assert expected == pytest.approx([0.15, 0.55, 0.875])
    assert hits / n == pytest.approx(expected, abs=0.05)


def test_fake_false_positives_rate_and_placement():
    settings = FakeDetectorSettings(recall_by_size=((0.0, 0.0),), false_positives_per_frame=0.5)
    det = FakeDetector(settings, seed=1)
    n = 2000
    boxes = [d.box for i in range(n) for d in det.detect(frame(i), gt(i)).detections]
    assert len(boxes) / n == pytest.approx(0.5, abs=0.05)
    for b in boxes:
        assert 0 <= b.x_min < b.x_max <= 848 and 0 <= b.y_min < b.y_max <= 480
        assert all(iou(b, lesion.box) < 0.1 for lesion in LESIONS)


def test_fake_false_positives_land_on_the_stencil():
    stencil = np.zeros((480, 848), dtype=np.uint16)
    stencil[200:280, 400:480] = 7  # one leaf
    det = FakeDetector(FakeDetectorSettings(recall_by_size=((0.0, 0.0),), false_positives_per_frame=3.0), seed=2)
    centres = [
        ((d.box.x_min + d.box.x_max) / 2, (d.box.y_min + d.box.y_max) / 2)
        for i in range(200)
        for d in det.detect(frame(i), gt(i, lesions=(), stencil=stencil)).detections
    ]
    assert len(centres) > 300
    # A box is centred on a leaf pixel unless clipping at the image edge moved it (not here: the leaf is central).
    assert all(398 <= x <= 482 and 198 <= y <= 282 for x, y in centres)


def test_fake_box_jitter_size_and_tiny_boxes_survive():
    settings = FakeDetectorSettings(recall_by_size=((0.0, 1.0),), false_positives_per_frame=0.0, box_jitter_px=3.0)
    shifts = []
    for i in range(500):
        detections = FakeDetector(settings, seed=0).detect(frame(i), gt(i)).detections
        assert len(detections) == 3  # jitter never loses a detection, even on the 4 px box
        big = detections[2]  # lesions come out in GT order when all are detected
        shifts += [abs(a - b) for a, b in zip(big.box.to_wire(), LESIONS[2].box.to_wire())]
    # mean |N(0, 3)| = 3 * sqrt(2 / pi)
    assert np.mean(shifts) == pytest.approx(3.0 * np.sqrt(2 / np.pi), rel=0.1)


def test_fake_is_seeded_per_frame():
    det = FakeDetector(FakeDetectorSettings(false_positives_per_frame=1.0), seed=5)
    first = [det.detect(frame(i), gt(i)).detections for i in range(50)]
    backwards = [det.detect(frame(i), gt(i)).detections for i in reversed(range(50))][::-1]
    assert first == backwards
    other = [FakeDetector(FakeDetectorSettings(false_positives_per_frame=1.0), seed=6).detect(frame(i), gt(i)).detections for i in range(50)]
    assert other != first


def test_fake_scores_and_threshold():
    settings = FakeDetectorSettings(recall_by_size=((0.0, 1.0),), false_positives_per_frame=1.0, score_sd=0.05)
    all_scores = [d.score for i in range(300) for d in FakeDetector(settings, seed=0).detect(frame(i), gt(i)).detections]
    assert all(0.0 < s <= 1.0 for s in all_scores)
    kept = [d.score for i in range(300) for d in FakeDetector(settings, seed=0, score_threshold=0.6).detect(frame(i), gt(i)).detections]
    assert kept and all(s >= 0.6 for s in kept)
    # true positives (about 0.75) pass 0.6, false positives (about 0.4) do not
    assert len(kept) == pytest.approx(3 * 300, rel=0.05)


def test_fake_never_detects_below_min_size():
    det = FakeDetector(FakeDetectorSettings(recall_by_size=((0.0, 1.0),), false_positives_per_frame=0.0), min_size_px=20)
    for i in range(100):
        assert not matched(det.detect(frame(i), gt(i)).detections, LESIONS[0])


def test_make_detector_picks_the_backend():
    assert isinstance(make_detector(DetectorSettings(backend="oracle", min_size_px=5)), OracleDetector)
    fake = make_detector(DetectorSettings(backend="fake", score_threshold=0.3), seed=4)
    assert isinstance(fake, FakeDetector) and fake.seed == 4 and fake.score_threshold == 0.3
    http = make_detector(DetectorSettings(backend="http", url="http://example.invalid:1", timeout_s=0.5))
    assert isinstance(http, HttpDetector) and http.timeout_s == 0.5


def test_settings_reject_bad_values():
    with pytest.raises(ValueError, match="backend"):
        DetectorSettings(backend="yolo")
    with pytest.raises(ValueError, match="recall_by_size"):
        FakeDetectorSettings(recall_by_size=((100.0, 0.5), (20.0, 0.3)))
    with pytest.raises(ValueError, match="recall_by_size"):
        FakeDetectorSettings(recall_by_size=((0.0, 1.5),))
    with pytest.raises(ValueError):
        replace(DetectorSettings(), timeout_s=0.0)
