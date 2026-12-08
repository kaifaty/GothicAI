# gothic-likeness

Лёгкий HTTP-микросервис на `dev-ubuntu` (порт `47836`) для автоматической оценки похожести голов NPC в конвейере ICT-FaceKit (issue #2071).

## Модели

1. **InsightFace `buffalo_l`** (`det_10g.onnx` + `w600k_r50.onnx` ArcFace + `2d106det.onnx`, ONNX Runtime CUDA): косинусная близость идентичности (`512d`), 106-точечные ориентиры лица, IPD-выравнивание в `512×512`.
2. **SegFormer Face Parsing** (`jonathandinu/face-parsing`, CelebAMask-HQ 19 классов, `fp16`): покомпонентный IoU (`hair`, `eyes`, `brows`, `lips`, `nose`, `skin`), утечка кожи через переднюю кромку волос (`forehead_skin_leak`), паразитные волосы на щеках (`cheek_hair_leak`) и медианный `CIELAB ΔE` по зонам.
3. **DINOv2-small** (`facebook/dinov2-small`, `fp16`, сетка патчей `32×32` на `448×448`): глобальный CLS-косинус и локальное сходство по зонам (`forehead_hairline`, `eyes`, `nose_bridge`, `nasolabial`, `lips_mustache`, `jaw_chin`).

## Контракт HTTP

- `GET /health` → `200 {"status": "ok", "device": ..., "ort_provider": ..., "models": ...}` (или `503` во время загрузки и прогрева).
- `POST /compare` → JSON `{"concept_b64": "...", "render_b64": "...", "return_overlays": false}` → `identity_cosine`, `landmarks_geom`, `parsing`, `dinov2`, `aligned_lm106`, опционально `overlays`.
- `POST /compare-dino` → JSON `{"concept_b64": "...", "render_b64": "..."}` → универсальное сравнение без детектора лица (для флоры и пропсов, использует уже загруженную `dinov2-small`, `0 МБ` лишней VRAM): `dinov2` (`global_cls_cosine`, `patch_fg_cosine`, `band_cosines`), `silhouette` (`iou`, `aspect_ratio_dev`, `fill_ratio_diff`), `color_lab`.
- `POST /analyze` → JSON `{"image_b64": "..."}` → `det_score`, `bbox`, `kps5`, `aligned_lm106`, `seg_classes_present`.

## Установка на GPU-сервер

В `.env` репозитория задать `GOTHIC_LIKENESS_URL=http://<tailscale-ip>:47836`, затем выполнить:

```bash
scripts/deploy-gpu.sh likeness
```

Отключение на `dev-ubuntu`: `systemctl --user disable --now gothic-likeness`.

## Проверки без GPU

```bash
cd likeness-service && uv run --locked pytest -q
```
