"""Contract tests for likeness-service (fake engine, no GPU/downloads) and pure metric unit tests."""
from __future__ import annotations

import numpy as np
import pytest
from aiohttp.test_utils import TestClient, TestServer

from gothic_likeness.metrics import (
    PORTRAIT_SIZE,
    SEG_HAIR,
    SEG_L_EYE,
    SEG_R_EYE,
    SEG_SKIN,
    SEG_U_LIP,
    align_portrait_by_eyes,
    compute_dinov2_zone_cosines,
    compute_landmark_geometry,
    compute_parsing_and_color_metrics,
    encode_image_b64,
    render_parsing_overlay,
    rgb_to_lab,
)
from gothic_likeness.service import LikenessService, create_app


class _FakeEngine:
    def __init__(self, device: str = "cpu", cache_dir=None, threads: int = 1) -> None:
        self.device = device

    def load(self) -> dict:
        return {"device": self.device, "ort_provider": "FakeProvider", "models": {"arcface": "fake"}}

    def compare(
        self, concept_rgb: np.ndarray, render_rgb: np.ndarray, *, return_overlays: bool = False
    ) -> dict:
        if concept_rgb.mean() < 1.0:
            raise ValueError("No face detected in image")
        out = {
            "identity_cosine": 0.8123,
            "det_scores": {"concept": 0.95, "render": 0.92},
            "landmarks_geom": {"nme_all_ipd": 0.031, "group_nme_ipd": {}, "proportions": {}},
            "parsing": {
                "part_iou": {"hair": 0.82},
                "forehead_skin_leak": 0.04,
                "cheek_hair_leak": 0.0,
                "color_lab": {},
            },
            "dinov2": {"global_cls_cosine": 0.78, "patch_mean_cosine": 0.72, "zone_cosines": {"eyes": 0.81}},
            "aligned_lm106": {"concept": [[0.0, 0.0]] * 106, "render": [[0.0, 0.0]] * 106},
        }
        if return_overlays:
            out["overlays"] = {
                "aligned_concept_b64": encode_image_b64(np.zeros((8, 8, 3), dtype=np.uint8)),
                "aligned_render_b64": encode_image_b64(np.zeros((8, 8, 3), dtype=np.uint8)),
                "parsing_overlay_b64": encode_image_b64(np.zeros((8, 8, 3), dtype=np.uint8)),
            }
        return out

    def analyze(self, rgb: np.ndarray) -> dict:
        return {"det_score": 0.96, "bbox": [10.0, 10.0, 90.0, 90.0], "kps5": [[30.0, 40.0]] * 5,
                "aligned_lm106": [[0.0, 0.0]] * 106, "seg_classes_present": [0, 1, 13]}


def test_metrics_parsing_color_and_forehead_leak() -> None:
    c = np.full((PORTRAIT_SIZE, PORTRAIT_SIZE, 3), [170, 125, 95], dtype=np.uint8)
    r = np.full((PORTRAIT_SIZE, PORTRAIT_SIZE, 3), [210, 185, 170], dtype=np.uint8)  # whitened render
    seg_c = np.full((PORTRAIT_SIZE, PORTRAIT_SIZE), SEG_SKIN, dtype=np.uint8)
    seg_c[:150, :] = SEG_HAIR
    seg_c[210:235, 180:220] = SEG_L_EYE
    seg_c[210:235, 290:330] = SEG_R_EYE
    seg_c[320:345, 210:300] = SEG_U_LIP

    # Render loses 10 px of forehead hair -> forehead_skin_leak > 0
    seg_r = seg_c.copy()
    seg_r[140:150, 150:360] = SEG_SKIN
    res = compute_parsing_and_color_metrics(c, r, seg_c, seg_r)
    assert res["part_iou"]["eyes"] == 1.0
    assert res["part_iou"]["hair"] is not None and res["part_iou"]["hair"] < 1.0
    assert res["forehead_skin_leak"] is not None and res["forehead_skin_leak"] > 0.5
    assert res["head_area_ratio"] == pytest.approx(1.0, abs=1e-4)
    assert res["head_width_ratio"] == pytest.approx(1.0, abs=1e-4)
    assert res["color_lab"]["skin"]["delta_l"] > 15.0  # detects skin whitening
    ov = render_parsing_overlay(c, r, seg_c, seg_r)
    assert ov.shape == (PORTRAIT_SIZE, PORTRAIT_SIZE, 3)

    # Narrowed head silhouette must reduce both head_area_ratio and head_width_ratio
    seg_narrow = np.zeros_like(seg_c)
    seg_narrow[:, 64:448] = seg_c[:, 64:448]
    res_narrow = compute_parsing_and_color_metrics(c, r, seg_c, seg_narrow)
    assert res_narrow["head_area_ratio"] == pytest.approx(0.75, abs=0.02)
    assert res_narrow["head_width_ratio"] == pytest.approx(0.75, abs=0.02)


def test_metrics_align_landmarks_and_dinov2() -> None:
    img = np.full((400, 400, 3), 120, dtype=np.uint8)
    kps5 = np.array([[150, 180], [250, 180], [200, 220], [165, 270], [235, 270]], dtype=np.float64)
    aligned, _ = align_portrait_by_eyes(img, kps5)
    assert aligned.shape == (PORTRAIT_SIZE, PORTRAIT_SIZE, 3)

    lm_c = np.zeros((106, 2), dtype=np.float64)
    lm_c[:, 0] = np.linspace(150.0, 360.0, 106)
    lm_c[:, 1] = np.linspace(150.0, 400.0, 106)
    # Eyes at y=220, lips at y=320, chin tip (lm[0]) at y=420 for height ratios
    lm_c[33:43, 1] = 220.0
    lm_c[87:97, 1] = 220.0
    lm_c[52:72, 1] = 320.0
    lm_c[0] = [256.0, 420.0]
    lm_r = lm_c.copy()
    lm_r[0:33, 0] = 256.0 + (lm_c[0:33, 0] - 256.0) * 0.85  # narrowed jaw
    lm_r[0, 1] = 220.0 + (420.0 - 220.0) * 0.90  # -10% chin squash
    lm_r[52:72, 1] = 220.0 + (320.0 - 220.0) * 0.95
    geom = compute_landmark_geometry(lm_c, lm_r)
    assert geom["proportions"]["jaw_width_ratio"] == pytest.approx(0.85, abs=0.01)
    assert geom["proportions"]["eye_to_chin_ratio"] == pytest.approx(0.90, abs=0.01)
    assert geom["proportions"]["eye_to_lip_ratio"] == pytest.approx(0.95, abs=0.01)

    rng = np.random.default_rng(7)
    cls_v = rng.normal(size=(384,))
    pat_v = rng.normal(size=(32, 32, 384))
    dino = compute_dinov2_zone_cosines(cls_v, cls_v, pat_v, pat_v)
    assert dino["global_cls_cosine"] == pytest.approx(1.0, abs=1e-4)
    assert all(v == pytest.approx(1.0, abs=1e-4) for v in dino["zone_cosines"].values())
    assert rgb_to_lab(np.array([[[255, 255, 255]]], dtype=np.uint8))[0, 0, 0] == pytest.approx(100.0, abs=0.5)


async def test_http_contract_health_compare_and_errors() -> None:
    svc = LikenessService(device="cpu", engine_factory=_FakeEngine)
    app = create_app(svc)
    async with TestClient(TestServer(app)) as client:
        # Before load -> 503
        r0 = await client.get("/health")
        assert r0.status == 503

        await svc.load()
        r1 = await client.get("/health")
        assert r1.status == 200
        j1 = await r1.json()
        assert j1["status"] == "ok" and j1["ort_provider"] == "FakeProvider"

        # Bad payload -> 400
        r_bad = await client.post("/compare", json={"concept_b64": ""})
        assert r_bad.status == 400

        # Valid compare with overlays -> 200
        img_b64 = encode_image_b64(np.full((32, 32, 3), 128, dtype=np.uint8))
        r_ok = await client.post(
            "/compare",
            json={"concept_b64": img_b64, "render_b64": img_b64, "return_overlays": True},
        )
        assert r_ok.status == 200
        j_ok = await r_ok.json()
        assert j_ok["identity_cosine"] == pytest.approx(0.8123)
        assert "overlays" in j_ok and "elapsed_ms" in j_ok

        # No face detected -> 422
        black_b64 = encode_image_b64(np.zeros((32, 32, 3), dtype=np.uint8))
        r_422 = await client.post("/compare", json={"concept_b64": black_b64, "render_b64": img_b64})
        assert r_422.status == 422

        # Analyze -> 200
        r_an = await client.post("/analyze", json={"image_b64": img_b64})
        assert r_an.status == 200
        assert (await r_an.json())["det_score"] == pytest.approx(0.96)
