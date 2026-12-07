"""GPU inference engine: InsightFace buffalo_l (ONNX) + SegFormer Face Parsing + DINOv2-small."""
from __future__ import annotations

import logging
import os
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

from .metrics import (
    ARCFACE_DST_112,
    PORTRAIT_SIZE,
    align_portrait_by_eyes,
    compute_dinov2_zone_cosines,
    compute_landmark_geometry,
    compute_object_dino_metrics,
    compute_parsing_and_color_metrics,
    encode_image_b64,
    extract_subject_mask,
    frame_subject_square,
    mask_head_foreground,
    render_parsing_overlay,
    transform_points_2d,
    umeyama_similarity_2d,
    warp_affine_rgb,
)

log = logging.getLogger(__name__)

BUFFALO_L_URL = "https://github.com/deepinsight/insightface/releases/download/v0.7/buffalo_l.zip"
PARSING_MODEL_ID = "jonathandinu/face-parsing"
DINOV2_MODEL_ID = "facebook/dinov2-small"
DEFAULT_CACHE_DIR = Path("~/.cache/gothic-ai/likeness").expanduser()


@dataclass(slots=True)
class FaceDetection:
    bbox: np.ndarray        # (4,) [x1, y1, x2, y2]
    score: float
    kps5: np.ndarray        # (5, 2) [left_eye, right_eye, nose, mouth_l, mouth_r]
    lm106: np.ndarray       # (106, 2)
    embedding: np.ndarray   # (512,) L2-normalized


def _ensure_buffalo_l(cache_dir: Path) -> Path:
    """Download and extract InsightFace buffalo_l ONNX models once into cache_dir/buffalo_l."""
    target = cache_dir / "buffalo_l"
    needed = ("det_10g.onnx", "w600k_r50.onnx", "2d106det.onnx")
    if all((target / name).is_file() for name in needed):
        return target
    target.mkdir(parents=True, exist_ok=True)
    zip_path = cache_dir / "buffalo_l.zip.part"
    log.info("Downloading InsightFace buffalo_l models -> %s", target)
    urllib.request.urlretrieve(BUFFALO_L_URL, zip_path)
    with zipfile.ZipFile(zip_path, "r") as zf:
        for member in zf.namelist():
            base = os.path.basename(member)
            if base in needed:
                (target / base).write_bytes(zf.read(member))
    zip_path.unlink(missing_ok=True)
    for name in needed:
        if not (target / name).is_file():
            raise RuntimeError(f"buffalo_l archive missing {name}")
    return target


def _nms(dets: np.ndarray, iou_thr: float = 0.4) -> list[int]:
    """Greedy NMS on (N, 5) [x1, y1, x2, y2, score]."""
    if len(dets) == 0:
        return []
    x1, y1, x2, y2, scores = dets[:, 0], dets[:, 1], dets[:, 2], dets[:, 3], dets[:, 4]
    areas = np.maximum(0.0, x2 - x1 + 1.0) * np.maximum(0.0, y2 - y1 + 1.0)
    order = scores.argsort()[::-1]
    keep: list[int] = []
    while order.size > 0:
        i = int(order[0])
        keep.append(i)
        xx1 = np.maximum(x1[i], x1[order[1:]])
        yy1 = np.maximum(y1[i], y1[order[1:]])
        xx2 = np.minimum(x2[i], x2[order[1:]])
        yy2 = np.minimum(y2[i], y2[order[1:]])
        inter = np.maximum(0.0, xx2 - xx1 + 1.0) * np.maximum(0.0, yy2 - yy1 + 1.0)
        iou = inter / np.maximum(areas[i] + areas[order[1:]] - inter, 1e-6)
        order = order[1:][iou <= iou_thr]
    return keep


class LikenessEngine:
    """Loads ArcFace + SCRFD + 2d106det (ORT) and SegFormer + DINOv2-small (Torch fp16)."""

    def __init__(self, device: str = "cuda", cache_dir: Path = DEFAULT_CACHE_DIR, threads: int = 4) -> None:
        self.device = device
        self.cache_dir = Path(cache_dir).expanduser()
        self.threads = threads
        self.det_sess = None
        self.rec_sess = None
        self.lm_sess = None
        self.seg_proc = None
        self.seg_model = None
        self.dino_proc = None
        self.dino_model = None
        self.providers: list[str] = []

    def load(self) -> dict[str, Any]:
        import onnxruntime as ort
        import torch
        from transformers import (
            AutoImageProcessor,
            AutoModel,
            SegformerForSemanticSegmentation,
            SegformerImageProcessor,
        )

        model_dir = _ensure_buffalo_l(self.cache_dir)
        opts = ort.SessionOptions()
        opts.intra_op_num_threads = self.threads
        opts.inter_op_num_threads = 1
        avail = ort.get_available_providers()
        if self.device == "cuda" and "CUDAExecutionProvider" in avail:
            providers = [
                ("CUDAExecutionProvider", {"gpu_mem_limit": 512 * 1024 * 1024}),
                "CPUExecutionProvider",
            ]
        else:
            providers = ["CPUExecutionProvider"]

        self.det_sess = ort.InferenceSession(str(model_dir / "det_10g.onnx"), opts, providers=providers)
        self.rec_sess = ort.InferenceSession(str(model_dir / "w600k_r50.onnx"), opts, providers=providers)
        self.lm_sess = ort.InferenceSession(str(model_dir / "2d106det.onnx"), opts, providers=providers)
        self.providers = list(self.rec_sess.get_providers())

        torch_dev = torch.device("cuda" if self.device == "cuda" and torch.cuda.is_available() else "cpu")
        dtype = torch.float16 if torch_dev.type == "cuda" else torch.float32
        self._torch_dev = torch_dev
        self._dtype = dtype

        self.seg_proc = SegformerImageProcessor(
            do_resize=True, size={"height": 512, "width": 512}, do_normalize=True,
        )
        self.seg_model = SegformerForSemanticSegmentation.from_pretrained(PARSING_MODEL_ID)
        self.seg_model.to(device=torch_dev, dtype=dtype).eval()

        self.dino_proc = AutoImageProcessor.from_pretrained(DINOV2_MODEL_ID)
        self.dino_model = AutoModel.from_pretrained(DINOV2_MODEL_ID)
        self.dino_model.to(device=torch_dev, dtype=dtype).eval()

        # Warmup once on a blank 512x512 RGB frame so first real request is < 0.35s
        blank = np.full((512, 512, 3), 128, dtype=np.uint8)
        self._detect_scrfd(blank, score_thr=0.99)
        self._parse_face(blank)
        self._dinov2_features(blank)
        return {
            "device": str(torch_dev),
            "ort_provider": self.providers[0] if self.providers else "unknown",
            "models": {
                "arcface": "buffalo_l/w600k_r50",
                "detector": "buffalo_l/det_10g",
                "landmarks": "buffalo_l/2d106det",
                "parsing": PARSING_MODEL_ID,
                "dinov2": DINOV2_MODEL_ID,
            },
        }

    def _detect_scrfd(self, rgb: np.ndarray, score_thr: float = 0.45) -> tuple[np.ndarray, np.ndarray]:
        """Run SCRFD det_10g.onnx on RGB image -> (dets [N, 5], kps5 [N, 5, 2])."""
        h, w = rgb.shape[:2]
        in_size = 640
        scale = min(in_size / float(h), in_size / float(w))
        nw, nh = max(1, int(round(w * scale))), max(1, int(round(h * scale)))
        resized = np.asarray(Image.fromarray(rgb).resize((nw, nh), Image.Resampling.BILINEAR), dtype=np.uint8)
        canvas = np.zeros((in_size, in_size, 3), dtype=np.uint8)
        canvas[:nh, :nw] = resized

        blob = ((canvas.astype(np.float32) - 127.5) / 128.0).transpose(2, 0, 1)[None, ...]
        in_name = self.det_sess.get_inputs()[0].name
        outs = self.det_sess.run(None, {in_name: blob})

        strides = (8, 16, 32)
        fmc = 3
        num_anchors = 2
        all_boxes: list[np.ndarray] = []
        all_scores: list[np.ndarray] = []
        all_kps: list[np.ndarray] = []
        for idx, stride in enumerate(strides):
            scores = outs[idx].reshape(-1)
            bbox_preds = outs[idx + fmc].reshape(-1, 4) * stride
            kps_preds = outs[idx + fmc * 2].reshape(-1, 10) * stride
            fh, fw = in_size // stride, in_size // stride
            gy, gx = np.mgrid[:fh, :fw]
            centers = np.stack([gx, gy], axis=-1).reshape(-1, 2).astype(np.float32) * stride
            centers = np.repeat(centers, num_anchors, axis=0)

            keep = np.nonzero(scores >= score_thr)[0]
            if len(keep) == 0:
                continue
            c = centers[keep]
            b = bbox_preds[keep]
            k = kps_preds[keep]
            boxes = np.stack(
                [c[:, 0] - b[:, 0], c[:, 1] - b[:, 1], c[:, 0] + b[:, 2], c[:, 1] + b[:, 3]], axis=-1
            )
            kps = np.empty((len(keep), 5, 2), dtype=np.float32)
            for j in range(5):
                kps[:, j, 0] = c[:, 0] + k[:, 2 * j]
                kps[:, j, 1] = c[:, 1] + k[:, 2 * j + 1]
            all_boxes.append(boxes)
            all_scores.append(scores[keep])
            all_kps.append(kps)

        if not all_boxes:
            return np.zeros((0, 5), dtype=np.float32), np.zeros((0, 5, 2), dtype=np.float32)
        boxes_cat = np.vstack(all_boxes) / scale
        scores_cat = np.concatenate(all_scores)
        kps_cat = np.vstack(all_kps) / scale
        dets = np.hstack([boxes_cat, scores_cat[:, None]])
        keep_idx = _nms(dets, iou_thr=0.4)
        return dets[keep_idx], kps_cat[keep_idx]

    def _select_primary_face(
        self, rgb: np.ndarray, dets: np.ndarray, kps: np.ndarray
    ) -> tuple[np.ndarray, float, np.ndarray]:
        """Select primary portrait face (large + near image center, ignoring tiny background NPCs)."""
        h, w = rgb.shape[:2]
        cx_im, cy_im = w * 0.5, h * 0.5
        best_i, best_rank = 0, -1e9
        for i in range(len(dets)):
            x1, y1, x2, y2, sc = dets[i]
            area = max(1.0, (x2 - x1) * (y2 - y1))
            fcx, fcy = 0.5 * (x1 + x2), 0.5 * (y1 + y2)
            dist = np.hypot((fcx - cx_im) / max(w, 1), (fcy - cy_im) / max(h, 1))
            rank = float(area) / (1.0 + 2.5 * dist * dist) * float(sc)
            if rank > best_rank:
                best_rank = rank
                best_i = i
        return dets[best_i, :4].astype(np.float64), float(dets[best_i, 4]), kps[best_i].astype(np.float64)

    def _extract_embedding(self, rgb: np.ndarray, kps5: np.ndarray) -> np.ndarray:
        """Align face to 112x112 canonical ArcFace crop and run w600k_r50.onnx."""
        mat = umeyama_similarity_2d(kps5, ARCFACE_DST_112)
        crop = warp_affine_rgb(rgb, mat, (112, 112))
        blob = ((crop.astype(np.float32) - 127.5) / 127.5).transpose(2, 0, 1)[None, ...]
        in_name = self.rec_sess.get_inputs()[0].name
        emb = self.rec_sess.run(None, {in_name: blob})[0][0].astype(np.float64)
        return emb / max(float(np.linalg.norm(emb)), 1e-9)

    def _extract_lm106(self, rgb: np.ndarray, bbox: np.ndarray) -> np.ndarray:
        """Run 2d106det.onnx on 192x192 bbox-centered crop -> (106, 2) image coordinates."""
        x1, y1, x2, y2 = bbox
        bw, bh = max(x2 - x1, 1.0), max(y2 - y1, 1.0)
        cx, cy = 0.5 * (x1 + x2), 0.5 * (y1 + y2)
        in_sz = 192.0
        scale = in_sz / (max(bw, bh) * 1.5)
        mat = np.array(
            [
                [scale, 0.0, in_sz * 0.5 - cx * scale],
                [0.0, scale, in_sz * 0.5 - cy * scale],
            ],
            dtype=np.float64,
        )
        crop = warp_affine_rgb(rgb, mat, (192, 192))
        blob = crop.astype(np.float32).transpose(2, 0, 1)[None, ...]
        in_name = self.lm_sess.get_inputs()[0].name
        pred = self.lm_sess.run(None, {in_name: blob})[0][0].reshape(106, 2).astype(np.float64)
        pts_192 = (pred + 1.0) * (in_sz * 0.5)
        m3 = np.eye(3, dtype=np.float64)
        m3[:2, :] = mat
        inv = np.linalg.inv(m3)[:2, :]
        return transform_points_2d(pts_192, inv)

    def _parse_face(self, aligned_rgb: np.ndarray) -> np.ndarray:
        """Run SegFormer face-parsing on 512x512 RGB -> (512, 512) uint8 label map (0..18)."""
        import torch
        import torch.nn.functional as F

        inputs = self.seg_proc(images=Image.fromarray(aligned_rgb), return_tensors="pt")
        pixel_values = inputs["pixel_values"].to(device=self._torch_dev, dtype=self._dtype)
        with torch.inference_mode():
            logits = self.seg_model(pixel_values=pixel_values).logits
            up = F.interpolate(
                logits.float(), size=aligned_rgb.shape[:2], mode="bilinear", align_corners=False
            )
            seg = up.argmax(dim=1)[0].cpu().numpy().astype(np.uint8)
        return seg

    def _dinov2_features(self, aligned_rgb: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Run DINOv2-small on 448x448 crop -> (cls [384], patches [32, 32, 384])."""
        import torch

        im448 = Image.fromarray(aligned_rgb).resize((448, 448), Image.Resampling.BICUBIC)
        inputs = self.dino_proc(images=im448, do_resize=False, do_center_crop=False, return_tensors="pt")
        pixel_values = inputs["pixel_values"].to(device=self._torch_dev, dtype=self._dtype)
        with torch.inference_mode():
            out = self.dino_model(pixel_values=pixel_values).last_hidden_state[0].float().cpu().numpy()
        cls_tok = out[0]
        patch_toks = out[1:]
        g = int(round(np.sqrt(len(patch_toks))))
        return cls_tok, patch_toks[: g * g].reshape(g, g, -1)

    def detect_face(self, rgb: np.ndarray) -> FaceDetection:
        dets, kps = self._detect_scrfd(rgb, score_thr=0.35)
        if len(dets) == 0:
            raise ValueError("No face detected in image")
        bbox, score, kps5 = self._select_primary_face(rgb, dets, kps)
        emb = self._extract_embedding(rgb, kps5)
        lm106 = self._extract_lm106(rgb, bbox)
        return FaceDetection(bbox=bbox, score=score, kps5=kps5, lm106=lm106, embedding=emb)

    def compare(
        self, concept_rgb: np.ndarray, render_rgb: np.ndarray, *, return_overlays: bool = False
    ) -> dict[str, Any]:
        """Run full 3-model GPU likeness evaluation between concept and render RGB frames."""
        fc = self.detect_face(concept_rgb)
        fr = self.detect_face(render_rgb)
        id_cos = float(np.dot(fc.embedding, fr.embedding))

        # Use high-precision 2d106det eye centers (192x192 face crop) instead of coarse 640px SCRFD kps5
        # so IPD alignment never introduces a 5-7% head-scale error on 50/50 splits & parsing area metrics!
        eyes_c = np.vstack([fc.lm106[33:43].mean(axis=0), fc.lm106[87:97].mean(axis=0)])
        eyes_r = np.vstack([fr.lm106[33:43].mean(axis=0), fr.lm106[87:97].mean(axis=0)])
        aligned_c, mat_c = align_portrait_by_eyes(concept_rgb, eyes_c, PORTRAIT_SIZE)
        aligned_r, mat_r = align_portrait_by_eyes(render_rgb, eyes_r, PORTRAIT_SIZE)
        lm_c_al = transform_points_2d(fc.lm106, mat_c)
        lm_r_al = transform_points_2d(fr.lm106, mat_r)

        seg_c = self._parse_face(aligned_c)
        seg_r = self._parse_face(aligned_r)
        parsing = compute_parsing_and_color_metrics(aligned_c, aligned_r, seg_c, seg_r)
        geom = compute_landmark_geometry(lm_c_al, lm_r_al)

        # Mask out background & armor/clothes so DINOv2 compares pure head+hair similarity!
        fg_c = mask_head_foreground(aligned_c, seg_c)
        fg_r = mask_head_foreground(aligned_r, seg_r)
        cls_c, pat_c = self._dinov2_features(fg_c)
        cls_r, pat_r = self._dinov2_features(fg_r)
        dino = compute_dinov2_zone_cosines(cls_c, cls_r, pat_c, pat_r)

        result: dict[str, Any] = {
            "identity_cosine": round(id_cos, 4),
            "det_scores": {"concept": round(fc.score, 4), "render": round(fr.score, 4)},
            "landmarks_geom": geom,
            "parsing": parsing,
            "dinov2": dino,
            "aligned_lm106": {
                "concept": np.round(lm_c_al, 2).tolist(),
                "render": np.round(lm_r_al, 2).tolist(),
            },
        }
        if return_overlays:
            overlay = render_parsing_overlay(aligned_c, aligned_r, seg_c, seg_r)
            result["overlays"] = {
                "aligned_concept_b64": encode_image_b64(aligned_c, fmt="JPEG", quality=92),
                "aligned_render_b64": encode_image_b64(aligned_r, fmt="JPEG", quality=92),
                "parsing_overlay_b64": encode_image_b64(overlay, fmt="JPEG", quality=90),
            }
        return result

    def analyze(self, rgb: np.ndarray) -> dict[str, Any]:
        """Single-image face detection + parsing + landmarks summary."""
        det = self.detect_face(rgb)
        eyes = np.vstack([det.lm106[33:43].mean(axis=0), det.lm106[87:97].mean(axis=0)])
        aligned, mat = align_portrait_by_eyes(rgb, eyes, PORTRAIT_SIZE)
        lm_al = transform_points_2d(det.lm106, mat)
        seg = self._parse_face(aligned)
        return {
            "det_score": round(det.score, 4),
            "bbox": [round(float(v), 1) for v in det.bbox],
            "kps5": np.round(det.kps5, 2).tolist(),
            "aligned_lm106": np.round(lm_al, 2).tolist(),
            "seg_classes_present": sorted(int(v) for v in np.unique(seg)),
        }

    def compare_dino(self, concept_rgb: np.ndarray, render_rgb: np.ndarray) -> dict[str, Any]:
        """Generic DINOv2 + silhouette + CIELAB comparison for non-face subjects (flora, props)."""
        mask_c = extract_subject_mask(concept_rgb)
        mask_r = extract_subject_mask(render_rgb)
        sq_c, sq_mc, asp_c = frame_subject_square(concept_rgb, mask_c, out_size=448)
        sq_r, sq_mr, asp_r = frame_subject_square(render_rgb, mask_r, out_size=448)
        cls_c, pat_c = self._dinov2_features(sq_c)
        cls_r, pat_r = self._dinov2_features(sq_r)
        return compute_object_dino_metrics(cls_c, cls_r, pat_c, pat_r, sq_c, sq_r, sq_mc, sq_mr, asp_c, asp_r)
