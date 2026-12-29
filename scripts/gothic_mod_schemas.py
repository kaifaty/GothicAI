#!/usr/bin/env python3
"""Standalone JSON Schema (Draft 2020-12 subset) validator for GothicAI Modkit SDK v4.

Validates `mod.json`, all 21 `data/*.json` domains, `patches/*.json`, `ui/*.json`,
M1 media/system JSONs (`sfx`, `music`, `vfx`, `particles`, `cameras`, `fight_ai`,
`meshes`, `materials`, `fonts`), `ai/*.json` (`WorldPack`), and `catalog.json`
without requiring external Python packages.
"""

from __future__ import annotations

import fnmatch
import json
import math
import re
from functools import lru_cache
from pathlib import Path, PurePosixPath
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SCHEMAS_DIR = REPO_ROOT / "sdk" / "v4" / "schemas"
DEFAULT_MAX_ERRORS = 50
MAX_WATER_BODIES_PER_WORLD = 256
MAX_WATER_SOURCES_PER_WORLD = 512
MAX_WATER_SINKS_PER_WORLD = 512
MAX_WATER_PORTS_PER_BODY = 32
MAX_WATER_BODY_OVERLAP_DEPTH = 16
MAX_WATER_ID_LEN = 256
MAX_WATER_COORD_CM = 1000000.0
MAX_WATER_FLOW_CM_S = 100000.0
MAX_WATER_RATE_CM_S = 100000.0
MAX_WATER_VISCOSITY = 10000.0


@lru_cache(maxsize=512)
def _compile_regex(pattern: str) -> re.Pattern[str]:
    return re.compile(pattern)


@lru_cache(maxsize=128)
def _load_json_cached(path_str: str) -> Any:
    return json.loads(Path(path_str).read_text(encoding="utf-8"))


def load_schema_index(schemas_dir: Path | None = None) -> dict[str, Any]:
    root = (schemas_dir or DEFAULT_SCHEMAS_DIR).resolve()
    index_path = root / "index.json"
    if not index_path.is_file():
        raise FileNotFoundError(f"schema index not found: {index_path}")
    data = _load_json_cached(str(index_path))
    if not isinstance(data, dict):
        raise ValueError(f"{index_path}: schema index must be a JSON object")
    return data


def load_schema(schema_rel: str, schemas_dir: Path | None = None) -> dict[str, Any]:
    root = (schemas_dir or DEFAULT_SCHEMAS_DIR).resolve()
    path = (root / schema_rel).resolve()
    try:
        path.relative_to(root)
    except ValueError as exc:
        raise ValueError(f"schema path escapes schemas root: {schema_rel!r}") from exc
    if not path.is_file():
        raise FileNotFoundError(f"schema file not found: {path}")
    data = _load_json_cached(str(path))
    if not isinstance(data, dict):
        raise ValueError(f"{path}: JSON schema must be an object")
    return data


def _type_name(val: Any) -> str:
    if val is None:
        return "null"
    if isinstance(val, bool):
        return "boolean"
    if isinstance(val, int):
        return "integer"
    if isinstance(val, float):
        return "number"
    if isinstance(val, str):
        return "string"
    if isinstance(val, list):
        return "array"
    if isinstance(val, dict):
        return "object"
    return type(val).__name__


def _matches_type(val: Any, expected: str) -> bool:
    if expected == "null":
        return val is None
    if expected == "boolean":
        return isinstance(val, bool)
    if expected == "integer":
        return isinstance(val, int) and not isinstance(val, bool)
    if expected == "number":
        return isinstance(val, (int, float)) and not isinstance(val, bool)
    if expected == "string":
        return isinstance(val, str)
    if expected == "array":
        return isinstance(val, list)
    if expected == "object":
        return isinstance(val, dict)
    return True


def _resolve_ref(ref: str, root_schema: dict[str, Any]) -> dict[str, Any]:
    if not ref.startswith("#/"):
        raise ValueError(f"unsupported external $ref: {ref!r}")
    node: Any = root_schema
    for raw_part in ref[2:].split("/"):
        part = raw_part.replace("~1", "/").replace("~0", "~")
        if not isinstance(node, dict) or part not in node:
            raise ValueError(f"unresolvable $ref: {ref!r}")
        node = node[part]
    if not isinstance(node, dict):
        raise ValueError(f"$ref target is not an object schema: {ref!r}")
    return node


def _validate_node(
    val: Any,
    schema: dict[str, Any],
    root_schema: dict[str, Any],
    path: str,
    label: str,
    errors: list[str],
    max_errors: int,
) -> None:
    if len(errors) >= max_errors:
        return

    if "$ref" in schema:
        target = _resolve_ref(str(schema["$ref"]), root_schema)
        _validate_node(val, target, root_schema, path, label, errors, max_errors)
        if len(schema) == 1 or len(errors) >= max_errors:
            return

    if "const" in schema:
        const_val = schema["const"]
        if type(val) is not type(const_val) or val != const_val:
            errors.append(f"{label}: {path}: expected {const_val!r}, got {val!r}")
            return

    if "enum" in schema:
        allowed = schema["enum"]
        if not any(type(val) is type(a) and val == a for a in allowed):
            errors.append(f"{label}: {path}: invalid value {val!r}; expected one of {allowed!r}")
            return

    expected_type = schema.get("type")
    if expected_type is not None:
        if isinstance(expected_type, str):
            if not _matches_type(val, expected_type):
                errors.append(f"{label}: {path}: expected {expected_type}, got {_type_name(val)}")
                return
        elif isinstance(expected_type, list):
            if not any(_matches_type(val, t) for t in expected_type):
                joined = " | ".join(expected_type)
                errors.append(f"{label}: {path}: expected {joined}, got {_type_name(val)}")
                return

    if isinstance(val, str):
        min_len = schema.get("minLength")
        if isinstance(min_len, int) and len(val) < min_len:
            errors.append(f"{label}: {path}: string shorter than minLength {min_len}")
        max_len = schema.get("maxLength")
        if isinstance(max_len, int) and len(val) > max_len:
            errors.append(f"{label}: {path}: string longer than maxLength {max_len}")
        pattern = schema.get("pattern")
        if isinstance(pattern, str) and not _compile_regex(pattern).search(val):
            errors.append(f"{label}: {path}: value {val!r} does not match pattern {pattern!r}")

    if isinstance(val, (int, float)) and not isinstance(val, bool):
        if isinstance(val, float) and not math.isfinite(val):
            errors.append(f"{label}: {path}: value {val} must be finite")
            return
        minimum = schema.get("minimum")
        if isinstance(minimum, (int, float)) and not isinstance(minimum, bool) and val < minimum:
            errors.append(f"{label}: {path}: value {val} is less than minimum {minimum}")
        maximum = schema.get("maximum")
        if isinstance(maximum, (int, float)) and not isinstance(maximum, bool) and val > maximum:
            errors.append(f"{label}: {path}: value {val} exceeds maximum {maximum}")
        ex_min = schema.get("exclusiveMinimum")
        if isinstance(ex_min, (int, float)) and not isinstance(ex_min, bool) and val <= ex_min:
            errors.append(f"{label}: {path}: value {val} must be > {ex_min}")
        ex_max = schema.get("exclusiveMaximum")
        if isinstance(ex_max, (int, float)) and not isinstance(ex_max, bool) and val >= ex_max:
            errors.append(f"{label}: {path}: value {val} must be < {ex_max}")

    if isinstance(val, list):
        min_items = schema.get("minItems")
        if isinstance(min_items, int) and len(val) < min_items:
            errors.append(f"{label}: {path}: array has {len(val)} items, minimum is {min_items}")
        max_items = schema.get("maxItems")
        if isinstance(max_items, int) and len(val) > max_items:
            errors.append(f"{label}: {path}: array has {len(val)} items, maximum is {max_items}")
        prefix_items = schema.get("prefixItems")
        start_idx = 0
        if isinstance(prefix_items, list):
            for idx, sub in enumerate(prefix_items):
                if idx < len(val) and isinstance(sub, dict):
                    _validate_node(val[idx], sub, root_schema, f"{path}[{idx}]", label, errors, max_errors)
            start_idx = len(prefix_items)
        items_schema = schema.get("items")
        if isinstance(items_schema, dict):
            for idx in range(start_idx, len(val)):
                _validate_node(val[idx], items_schema, root_schema, f"{path}[{idx}]", label, errors, max_errors)
                if len(errors) >= max_errors:
                    return
        elif items_schema is False and len(val) > start_idx:
            errors.append(f"{label}: {path}: unexpected additional array items beyond index {start_idx}")

    if isinstance(val, dict):
        min_props = schema.get("minProperties")
        if isinstance(min_props, int) and len(val) < min_props:
            errors.append(f"{label}: {path}: object has {len(val)} properties, minimum is {min_props}")
        max_props = schema.get("maxProperties")
        if isinstance(max_props, int) and len(val) > max_props:
            errors.append(f"{label}: {path}: object has {len(val)} properties, maximum is {max_props}")

        required = schema.get("required")
        if isinstance(required, list):
            for req in required:
                if req not in val:
                    errors.append(f"{label}: {path}: missing required property '{req}'")
                    if len(errors) >= max_errors:
                        return

        dep_req = schema.get("dependentRequired")
        if isinstance(dep_req, dict):
            for trigger_key, req_keys in dep_req.items():
                if trigger_key in val and isinstance(req_keys, list):
                    for rk in req_keys:
                        if rk not in val:
                            errors.append(
                                f"{label}: {path}: property '{trigger_key}' requires property '{rk}'"
                            )

        props = schema.get("properties")
        pat_props = schema.get("patternProperties")
        addl = schema.get("additionalProperties", True)

        for key, child_val in val.items():
            matched = False
            child_path = f"{path}.{key}"
            if isinstance(props, dict) and key in props:
                matched = True
                if isinstance(props[key], dict):
                    _validate_node(child_val, props[key], root_schema, child_path, label, errors, max_errors)
            if isinstance(pat_props, dict):
                for pat, pschema in pat_props.items():
                    if _compile_regex(pat).search(key):
                        matched = True
                        if isinstance(pschema, dict):
                            _validate_node(child_val, pschema, root_schema, child_path, label, errors, max_errors)
            if not matched:
                if addl is False:
                    errors.append(f"{label}: {child_path}: unexpected property '{key}'")
                elif isinstance(addl, dict):
                    _validate_node(child_val, addl, root_schema, child_path, label, errors, max_errors)
            if len(errors) >= max_errors:
                return

    if "allOf" in schema and isinstance(schema["allOf"], list):
        for sub in schema["allOf"]:
            if isinstance(sub, dict):
                _validate_node(val, sub, root_schema, path, label, errors, max_errors)
                if len(errors) >= max_errors:
                    return

    if "anyOf" in schema and isinstance(schema["anyOf"], list):
        branch_errors: list[list[str]] = []
        matched_any = False
        for sub in schema["anyOf"]:
            if not isinstance(sub, dict):
                continue
            sub_errs: list[str] = []
            _validate_node(val, sub, root_schema, path, label, sub_errs, max_errors=5)
            if not sub_errs:
                matched_any = True
                break
            branch_errors.append(sub_errs)
        if not matched_any:
            hint = branch_errors[0][0] if branch_errors and branch_errors[0] else "no matching variant"
            errors.append(f"{label}: {path}: value does not match any allowed schema ({hint})")
            return

    if "oneOf" in schema and isinstance(schema["oneOf"], list):
        matches = 0
        first_err: str | None = None
        for sub in schema["oneOf"]:
            if not isinstance(sub, dict):
                continue
            sub_errs: list[str] = []
            _validate_node(val, sub, root_schema, path, label, sub_errs, max_errors=5)
            if not sub_errs:
                matches += 1
            elif first_err is None:
                first_err = sub_errs[0]
        if matches != 1:
            detail = first_err if matches == 0 and first_err else f"matched {matches} variants, expected 1"
            errors.append(f"{label}: {path}: value does not match oneOf constraint ({detail})")
            return

    if "not" in schema and isinstance(schema["not"], dict):
        sub_errs = []
        _validate_node(val, schema["not"], root_schema, path, label, sub_errs, max_errors=1)
        if not sub_errs:
            errors.append(f"{label}: {path}: value matches forbidden 'not' schema")
            return

    if "if" in schema and isinstance(schema["if"], dict):
        cond_errs: list[str] = []
        _validate_node(val, schema["if"], root_schema, path, label, cond_errs, max_errors=1)
        if not cond_errs:
            if "then" in schema and isinstance(schema["then"], dict):
                _validate_node(val, schema["then"], root_schema, path, label, errors, max_errors)
        else:
            if "else" in schema and isinstance(schema["else"], dict):
                _validate_node(val, schema["else"], root_schema, path, label, errors, max_errors)


def validate_instance(
    data: Any,
    schema: dict[str, Any],
    *,
    label: str = "<input>",
    max_errors: int = DEFAULT_MAX_ERRORS,
) -> list[str]:
    errors: list[str] = []
    _validate_node(data, schema, schema, "$", label, errors, max_errors)
    return errors


def validate_with_schema_file(
    data: Any,
    schema_rel: str,
    *,
    label: str,
    schemas_dir: Path | None = None,
    max_errors: int = DEFAULT_MAX_ERRORS,
) -> list[str]:
    schema = load_schema(schema_rel, schemas_dir)
    return validate_instance(data, schema, label=label, max_errors=max_errors)


def is_base_cache_dir(mod_dir: Path, index: dict[str, Any]) -> bool:
    for marker in index.get("base_cache_ignore_files", []):
        if (mod_dir / marker).is_file():
            return True
    return False


def is_ignored_base_artifact(rel_posix: str, index: dict[str, Any]) -> bool:
    ignore_files = set(index.get("base_cache_ignore_files", []))
    if rel_posix in ignore_files:
        return True
    parts = PurePosixPath(rel_posix).parts
    for ign_dir in index.get("base_cache_ignore_dirs", []):
        ign_parts = PurePosixPath(ign_dir).parts
        if len(parts) >= len(ign_parts) and parts[: len(ign_parts)] == ign_parts:
            return True
    return False


def _match_media_schema(rel_posix: str, index: dict[str, Any]) -> str | None:
    media_globs = index.get("media_globs", {})
    if rel_posix in media_globs:
        return str(media_globs[rel_posix])
    for pattern, schema_rel in media_globs.items():
        if fnmatch.fnmatch(rel_posix, pattern):
            return str(schema_rel)
    return None


def resolve_data_schemas(rel_posix: str, payload: Any, index: dict[str, Any]) -> list[str]:
    """Determine schema file(s) for a `data/*.json` file by section keys and path."""
    matched: list[str] = []
    seen: set[str] = set()

    def add(srel: str) -> None:
        if srel not in seen:
            seen.add(srel)
            matched.append(srel)

    media_match = _match_media_schema(rel_posix, index)
    if media_match is not None:
        add(media_match)
        return matched

    if isinstance(payload, dict):
        section_map = index.get("data_sections", {})
        for key in payload:
            if key in section_map:
                add(str(section_map[key]))

    if not matched:
        data_files = index.get("data_files", {})
        if rel_posix in data_files:
            add(str(data_files[rel_posix]))
    return matched


def _is_finite_number(val: Any) -> bool:
    return isinstance(val, (int, float)) and not isinstance(val, bool) and math.isfinite(float(val))


def _fmt_bound(val: float) -> str:
    return f"{val:.0f}" if val.is_integer() else f"{val:g}"


def _extract_vec3(
    val: Any,
    path: str,
    label: str,
    errors: list[str],
    *,
    positive: bool = False,
    min_value: float | None = None,
    max_value: float | None = None,
) -> tuple[float, float, float] | None:
    if isinstance(val, list):
        if len(val) != 3:
            return None
        coords: list[float] = []
        ok = True
        for idx, comp in enumerate(val):
            if isinstance(comp, (int, float)) and not isinstance(comp, bool):
                fval = float(comp)
                if not math.isfinite(fval):
                    errors.append(f"{label}: {path}[{idx}]: value {comp} must be finite")
                    ok = False
                elif positive and fval <= 0.0:
                    errors.append(f"{label}: {path}[{idx}]: value {comp} must be > 0")
                    ok = False
                elif min_value is not None and fval < min_value:
                    errors.append(f"{label}: {path}[{idx}]: value {comp} must be >= {_fmt_bound(min_value)}")
                    ok = False
                elif max_value is not None and fval > max_value:
                    errors.append(f"{label}: {path}[{idx}]: value {comp} exceeds maximum {_fmt_bound(max_value)}")
                    ok = False
                else:
                    coords.append(fval)
            else:
                ok = False
        return (coords[0], coords[1], coords[2]) if ok and len(coords) == 3 else None

    if isinstance(val, dict):
        coords_map: dict[str, float] = {}
        ok = True
        for axis in ("x", "y", "z"):
            if axis not in val:
                ok = False
                continue
            comp = val[axis]
            if isinstance(comp, (int, float)) and not isinstance(comp, bool):
                fval = float(comp)
                if not math.isfinite(fval):
                    errors.append(f"{label}: {path}.{axis}: value {comp} must be finite")
                    ok = False
                elif positive and fval <= 0.0:
                    errors.append(f"{label}: {path}.{axis}: value {comp} must be > 0")
                    ok = False
                elif min_value is not None and fval < min_value:
                    errors.append(f"{label}: {path}.{axis}: value {comp} must be >= {_fmt_bound(min_value)}")
                    ok = False
                elif max_value is not None and fval > max_value:
                    errors.append(f"{label}: {path}.{axis}: value {comp} exceeds maximum {_fmt_bound(max_value)}")
                    ok = False
                else:
                    coords_map[axis] = fval
            else:
                ok = False
        if ok and len(coords_map) == 3:
            return (coords_map["x"], coords_map["y"], coords_map["z"])
    return None


def _find_water_overlap_excess(
    overlap_boxes: list[tuple[int, float, float, float, float, float, float]],
    limit: int,
) -> int | None:
    if len(overlap_boxes) <= limit:
        return None
    for b_i in overlap_boxes:
        _, x_min_i, _x_max_i, y_min_i, y_max_i, z_min_i, z_max_i = b_i
        cand = [
            b
            for b in overlap_boxes
            if b[1] <= x_min_i < b[2]
            and b[3] < y_max_i
            and y_min_i < b[4]
            and b[5] < z_max_i
            and z_min_i < b[6]
        ]
        if len(cand) <= limit:
            continue
        z_events: list[tuple[float, int, tuple[int, float, float, float, float, float, float]]] = []
        for b in cand:
            z_events.append((b[5], 1, b))
            z_events.append((b[6], -1, b))
        z_events.sort(key=lambda item: (item[0], item[1]))
        active_xz: dict[int, tuple[int, float, float, float, float, float, float]] = {}
        idx = 0
        n_ev = len(z_events)
        while idx < n_ev:
            z_val = z_events[idx][0]
            had_enter = False
            while idx < n_ev and z_events[idx][0] == z_val:
                _, kind, b = z_events[idx]
                if kind < 0:
                    active_xz.pop(b[0], None)
                else:
                    active_xz[b[0]] = b
                    had_enter = True
                idx += 1
            if not had_enter or len(active_xz) <= limit:
                continue
            y_events: list[tuple[float, int, int]] = []
            for b in active_xz.values():
                y_events.append((b[3], 1, b[0]))
                y_events.append((b[4], -1, b[0]))
            y_events.sort(key=lambda item: (item[0], item[1]))
            active_y: set[int] = set()
            y_idx = 0
            n_y = len(y_events)
            while y_idx < n_y:
                y_val = y_events[y_idx][0]
                while y_idx < n_y and y_events[y_idx][0] == y_val:
                    _, y_kind, b_id = y_events[y_idx]
                    if y_kind < 0:
                        active_y.discard(b_id)
                    else:
                        active_y.add(b_id)
                    y_idx += 1
                if len(active_y) > limit:
                    return max(active_y)
    return None


def _validate_world_water_semantics(payload: Any, label: str = "<input>") -> list[str]:
    if not isinstance(payload, dict):
        return []
    worlds = payload.get("worlds")
    if not isinstance(worlds, list):
        return []

    errors: list[str] = []
    for w_idx, world in enumerate(worlds):
        if not isinstance(world, dict) or "water" not in world:
            continue
        water = world["water"]
        if not isinstance(water, dict):
            continue
        water_path = f"$.worlds[{w_idx}].water"

        body_ids: set[str] = set()
        overlap_boxes: list[tuple[int, float, float, float, float, float, float]] = []
        bodies = water.get("bodies", [])
        if isinstance(bodies, list):
            if len(bodies) > MAX_WATER_BODIES_PER_WORLD:
                errors.append(
                    f"{label}: {water_path}.bodies: exceeds maximum count ({len(bodies)} > {MAX_WATER_BODIES_PER_WORLD})"
                )
            for b_idx, body in enumerate(bodies):
                if not isinstance(body, dict):
                    continue
                b_path = f"{water_path}.bodies[{b_idx}]"
                bid = body.get("id")
                if isinstance(bid, str) and bid:
                    if len(bid) > MAX_WATER_ID_LEN:
                        errors.append(
                            f"{label}: {b_path}.id: exceeds maximum length ({len(bid)} > {MAX_WATER_ID_LEN})"
                        )
                    if bid in body_ids:
                        errors.append(f"{label}: {b_path}.id: duplicate water body id '{bid}'")
                    else:
                        body_ids.add(bid)

                shape = body.get("shape")
                center_vec = (
                    _extract_vec3(
                        body["center"],
                        f"{b_path}.center",
                        label,
                        errors,
                        min_value=-MAX_WATER_COORD_CM,
                        max_value=MAX_WATER_COORD_CM,
                    )
                    if "center" in body
                    else None
                )
                half_extents_vec = (
                    _extract_vec3(
                        body["half_extents"],
                        f"{b_path}.half_extents",
                        label,
                        errors,
                        positive=True,
                        max_value=MAX_WATER_COORD_CM,
                    )
                    if "half_extents" in body
                    else None
                )
                if "flow" in body:
                    _extract_vec3(
                        body["flow"],
                        f"{b_path}.flow",
                        label,
                        errors,
                        min_value=-MAX_WATER_FLOW_CM_S,
                        max_value=MAX_WATER_FLOW_CM_S,
                    )

                for pos_key in ("radius", "half_height"):
                    if pos_key in body:
                        num = body[pos_key]
                        if isinstance(num, (int, float)) and not isinstance(num, bool):
                            if not math.isfinite(float(num)):
                                errors.append(f"{label}: {b_path}.{pos_key}: value {num} must be finite")
                            elif num <= 0:
                                errors.append(f"{label}: {b_path}.{pos_key}: value {num} must be > 0")
                            elif float(num) > MAX_WATER_COORD_CM:
                                errors.append(
                                    f"{label}: {b_path}.{pos_key}: value {num} exceeds maximum {_fmt_bound(MAX_WATER_COORD_CM)}"
                                )

                for nonneg_key, max_bound in (
                    ("viscosity", MAX_WATER_VISCOSITY),
                    ("recovery_rate", MAX_WATER_RATE_CM_S),
                ):
                    if nonneg_key in body:
                        num = body[nonneg_key]
                        if isinstance(num, (int, float)) and not isinstance(num, bool):
                            if not math.isfinite(float(num)):
                                errors.append(f"{label}: {b_path}.{nonneg_key}: value {num} must be finite")
                            elif num < 0:
                                errors.append(f"{label}: {b_path}.{nonneg_key}: value {num} must be >= 0")
                            elif float(num) > max_bound:
                                errors.append(
                                    f"{label}: {b_path}.{nonneg_key}: value {num} exceeds maximum {_fmt_bound(max_bound)}"
                                )

                for lvl_key in ("default_level", "level", "min_level", "max_level"):
                    if lvl_key in body:
                        num = body[lvl_key]
                        if isinstance(num, (int, float)) and not isinstance(num, bool):
                            fnum = float(num)
                            if not math.isfinite(fnum):
                                errors.append(f"{label}: {b_path}.{lvl_key}: value {num} must be finite")
                            elif fnum < -MAX_WATER_COORD_CM:
                                errors.append(
                                    f"{label}: {b_path}.{lvl_key}: value {num} must be >= {_fmt_bound(-MAX_WATER_COORD_CM)}"
                                )
                            elif fnum > MAX_WATER_COORD_CM:
                                errors.append(
                                    f"{label}: {b_path}.{lvl_key}: value {num} exceeds maximum {_fmt_bound(MAX_WATER_COORD_CM)}"
                                )

                if shape == "box" and "half_extents" not in body:
                    errors.append(f"{label}: {b_path}.half_extents: required for shape 'box'")
                elif shape == "cylinder":
                    if "radius" not in body:
                        errors.append(f"{label}: {b_path}.radius: required for shape 'cylinder'")
                    if "half_height" not in body:
                        errors.append(f"{label}: {b_path}.half_height: required for shape 'cylinder'")
                elif shape == "sphere" and "radius" not in body:
                    errors.append(f"{label}: {b_path}.radius: required for shape 'sphere'")

                has_default = "default_level" in body
                has_level = "level" in body
                if not has_default and not has_level:
                    errors.append(
                        f"{label}: {b_path}.default_level: at least one of 'default_level' or 'level' is required"
                    )

                vertical_half_span: float | None = None
                if shape == "box" and half_extents_vec is not None:
                    vertical_half_span = half_extents_vec[1]
                elif shape == "cylinder" and _is_finite_number(body.get("half_height")) and body["half_height"] > 0:
                    vertical_half_span = float(body["half_height"])
                elif shape == "sphere" and _is_finite_number(body.get("radius")) and body["radius"] > 0:
                    vertical_half_span = float(body["radius"])

                min_lvl: float | None = None
                if "min_level" in body:
                    if _is_finite_number(body["min_level"]):
                        min_lvl = float(body["min_level"])
                elif center_vec is not None and vertical_half_span is not None:
                    min_lvl = center_vec[1] - vertical_half_span

                max_lvl: float | None = None
                if "max_level" in body:
                    if _is_finite_number(body["max_level"]):
                        max_lvl = float(body["max_level"])
                elif center_vec is not None and vertical_half_span is not None:
                    max_lvl = center_vec[1] + vertical_half_span

                default_lvl = (
                    float(body["default_level"])
                    if _is_finite_number(body.get("default_level"))
                    else (float(body["level"]) if not has_default and _is_finite_number(body.get("level")) else None)
                )
                level_lvl = (
                    float(body["level"])
                    if _is_finite_number(body.get("level"))
                    else (float(body["default_level"]) if not has_level and _is_finite_number(body.get("default_level")) else None)
                )

                if min_lvl is not None and max_lvl is not None:
                    if max_lvl < min_lvl:
                        errors.append(f"{label}: {b_path}.max_level: must be >= min_level ({min_lvl})")
                    else:
                        if has_default and default_lvl is not None and (default_lvl < min_lvl or default_lvl > max_lvl):
                            errors.append(
                                f"{label}: {b_path}.default_level: value {default_lvl} must be in [{min_lvl}, {max_lvl}]"
                            )
                        if has_level and level_lvl is not None and (level_lvl < min_lvl or level_lvl > max_lvl):
                            errors.append(
                                f"{label}: {b_path}.level: value {level_lvl} must be in [{min_lvl}, {max_lvl}]"
                            )

                if center_vec is not None and vertical_half_span is not None and max_lvl is not None:
                    cx, cy, cz = center_vec
                    floor_y = cy - vertical_half_span
                    top_y = cy + vertical_half_span
                    min_x = max_x = min_z = max_z = None
                    max_y = top_y if shape == "sphere" else max(top_y, max_lvl)
                    if shape == "box" and half_extents_vec is not None:
                        hx, _, hz = half_extents_vec
                        min_x, max_x = cx - hx, cx + hx
                        min_z, max_z = cz - hz, cz + hz
                    elif shape in ("cylinder", "sphere") and _is_finite_number(body.get("radius")) and body["radius"] > 0:
                        rad = float(body["radius"])
                        min_x, max_x = cx - rad, cx + rad
                        min_z, max_z = cz - rad, cz + rad
                    if min_x is not None and max_x is not None and min_z is not None and max_z is not None:
                        if max_lvl >= floor_y and max_x > min_x and max_y > floor_y and max_z > min_z:
                            overlap_boxes.append((b_idx, min_x, max_x, floor_y, max_y, min_z, max_z))

            max_overlap_idx = _find_water_overlap_excess(overlap_boxes, MAX_WATER_BODY_OVERLAP_DEPTH)
            if max_overlap_idx is not None:
                errors.append(
                    f"{label}: {water_path}.bodies[{max_overlap_idx}]: "
                    f"exceeds maximum overlapping water-body depth ({MAX_WATER_BODY_OVERLAP_DEPTH})"
                )

        port_counts_by_body: dict[str, int] = {}
        for kind_key, singular, max_count in (
            ("sources", "source", MAX_WATER_SOURCES_PER_WORLD),
            ("sinks", "sink", MAX_WATER_SINKS_PER_WORLD),
        ):
            ports = water.get(kind_key, [])
            if not isinstance(ports, list):
                continue
            if len(ports) > max_count:
                errors.append(
                    f"{label}: {water_path}.{kind_key}: exceeds maximum count ({len(ports)} > {max_count})"
                )
            port_ids: set[str] = set()
            for p_idx, port in enumerate(ports):
                if not isinstance(port, dict):
                    continue
                p_path = f"{water_path}.{kind_key}[{p_idx}]"
                pid = port.get("id")
                if isinstance(pid, str) and pid:
                    if len(pid) > MAX_WATER_ID_LEN:
                        errors.append(
                            f"{label}: {p_path}.id: exceeds maximum length ({len(pid)} > {MAX_WATER_ID_LEN})"
                        )
                    if pid in port_ids:
                        errors.append(f"{label}: {p_path}.id: duplicate water {singular} id '{pid}'")
                    else:
                        port_ids.add(pid)
                body_ref = port.get("body_id")
                if isinstance(body_ref, str):
                    if not body_ref:
                        errors.append(f"{label}: {p_path}.body_id: must not be empty")
                    elif len(body_ref) > MAX_WATER_ID_LEN:
                        errors.append(
                            f"{label}: {p_path}.body_id: exceeds maximum length ({len(body_ref)} > {MAX_WATER_ID_LEN})"
                        )
                    elif body_ref not in body_ids:
                        errors.append(f"{label}: {p_path}.body_id: unknown water body '{body_ref}'")
                    else:
                        next_count = port_counts_by_body.get(body_ref, 0) + 1
                        port_counts_by_body[body_ref] = next_count
                        if next_count > MAX_WATER_PORTS_PER_BODY:
                            errors.append(
                                f"{label}: {p_path}.body_id: water body '{body_ref}' exceeds maximum port count ({next_count} > {MAX_WATER_PORTS_PER_BODY})"
                            )
                if "pos" in port:
                    _extract_vec3(
                        port["pos"],
                        f"{p_path}.pos",
                        label,
                        errors,
                        min_value=-MAX_WATER_COORD_CM,
                        max_value=MAX_WATER_COORD_CM,
                    )
                if "flow" in port:
                    _extract_vec3(
                        port["flow"],
                        f"{p_path}.flow",
                        label,
                        errors,
                        min_value=-MAX_WATER_FLOW_CM_S,
                        max_value=MAX_WATER_FLOW_CM_S,
                    )
                if "radius" in port:
                    r_val = port["radius"]
                    if isinstance(r_val, (int, float)) and not isinstance(r_val, bool):
                        if not math.isfinite(float(r_val)):
                            errors.append(f"{label}: {p_path}.radius: value {r_val} must be finite")
                        elif r_val <= 0:
                            errors.append(f"{label}: {p_path}.radius: value {r_val} must be > 0")
                        elif float(r_val) > MAX_WATER_COORD_CM:
                            errors.append(
                                f"{label}: {p_path}.radius: value {r_val} exceeds maximum {_fmt_bound(MAX_WATER_COORD_CM)}"
                            )
                if "rate" in port:
                    rate_val = port["rate"]
                    if isinstance(rate_val, (int, float)) and not isinstance(rate_val, bool):
                        if not math.isfinite(float(rate_val)):
                            errors.append(f"{label}: {p_path}.rate: value {rate_val} must be finite")
                        elif rate_val < 0:
                            errors.append(f"{label}: {p_path}.rate: value {rate_val} must be >= 0")
                        elif float(rate_val) > MAX_WATER_RATE_CM_S:
                            errors.append(
                                f"{label}: {p_path}.rate: value {rate_val} exceeds maximum {_fmt_bound(MAX_WATER_RATE_CM_S)}"
                            )

    return errors


def validate_catalog_schema(
    data: Any,
    *,
    label: str = "catalog.json",
    schemas_dir: Path | None = None,
) -> list[str]:
    index = load_schema_index(schemas_dir)
    return validate_with_schema_file(data, str(index["catalog"]), label=label, schemas_dir=schemas_dir)


def validate_mod_schemas(
    mod_dir: Path,
    manifest: dict[str, Any],
    *,
    schemas_dir: Path | None = None,
) -> list[str]:
    """Validate mod.json, data/*, patches/*, ui/*, M1 media JSONs, and ai/* against SDK v4 schemas."""
    index = load_schema_index(schemas_dir)
    errors: list[str] = []

    manifest_label = str(mod_dir / "mod.json")
    errors.extend(
        validate_with_schema_file(manifest, str(index["manifest"]), label=manifest_label, schemas_dir=schemas_dir)
    )

    validated_rels: set[str] = {"mod.json"}

    # 1. Manifest-declared data/*.json
    data_list = manifest.get("data", [])
    if isinstance(data_list, list):
        for rel in data_list:
            if not isinstance(rel, str):
                continue
            target = mod_dir / rel
            if not target.is_file():
                continue
            rel_posix = PurePosixPath(rel).as_posix()
            validated_rels.add(rel_posix)
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception:
                continue  # JSON parse error already reported by caller
            if isinstance(payload, dict) and "vob_physics" in payload:
                errors.append(f"{target}: use placements or physics_rules in SDK 4")
            schema_rels = resolve_data_schemas(rel_posix, payload, index)
            for srel in schema_rels:
                errors.extend(
                    validate_with_schema_file(payload, srel, label=str(target), schemas_dir=schemas_dir)
                )
            if "data/worlds.schema.json" in schema_rels:
                errors.extend(_validate_world_water_semantics(payload, str(target)))

    # 2. Manifest-declared patches/*.json
    patches_list = manifest.get("patches", [])
    if isinstance(patches_list, list):
        patch_schema = str(index["patches"])
        for rel in patches_list:
            if not isinstance(rel, str):
                continue
            target = mod_dir / rel
            if not target.is_file():
                continue
            validated_rels.add(PurePosixPath(rel).as_posix())
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception:
                continue
            errors.extend(
                validate_with_schema_file(payload, patch_schema, label=str(target), schemas_dir=schemas_dir)
            )

    # 3. Manifest-declared ui/*.json
    ui_list = manifest.get("ui", [])
    if isinstance(ui_list, list):
        ui_schema = str(index["ui"])
        for rel in ui_list:
            if not isinstance(rel, str):
                continue
            target = mod_dir / rel
            if not target.is_file():
                continue
            validated_rels.add(PurePosixPath(rel).as_posix())
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception:
                continue
            errors.extend(
                validate_with_schema_file(payload, ui_schema, label=str(target), schemas_dir=schemas_dir)
            )

    # 4. M1 media/system JSON files (data/sfx.json, content/sfx.d/*.json, content/particles.d/*.json, ...)
    for pattern, schema_rel in index.get("media_globs", {}).items():
        if "*" in pattern:
            matches = sorted(mod_dir.glob(pattern))
        else:
            cand = mod_dir / pattern
            matches = [cand] if cand.is_file() else []
        for target in matches:
            if not target.is_file():
                continue
            rel_posix = target.relative_to(mod_dir).as_posix()
            if rel_posix in validated_rels:
                continue
            validated_rels.add(rel_posix)
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception as exc:
                errors.append(f"{target}: invalid JSON ({exc})")
                continue
            errors.extend(
                validate_with_schema_file(payload, str(schema_rel), label=str(target), schemas_dir=schemas_dir)
            )
            if rel_posix.startswith("content/particles.d/") and not isinstance(payload, dict):
                errors.append(f"{target}: $: content/particles.d files must have a JSON object root with 'effects'")

    # 5. WorldPack ai/*.json (honors game.ai_pack if specified, defaults to ai/)
    ai_rel = "ai"
    game_cfg = manifest.get("game")
    if isinstance(game_cfg, dict) and isinstance(game_cfg.get("ai_pack"), str) and game_cfg["ai_pack"].strip():
        ai_rel = game_cfg["ai_pack"].strip()
    ai_dir = mod_dir / ai_rel
    if ai_dir.is_dir():
        ai_map = index.get("ai_files", {})
        for fname, schema_rel in sorted(ai_map.items()):
            target = ai_dir / fname
            if not target.is_file():
                continue
            try:
                payload = json.loads(target.read_text(encoding="utf-8"))
            except Exception as exc:
                errors.append(f"{target}: invalid JSON ({exc})")
                continue
            errors.extend(
                validate_with_schema_file(payload, str(schema_rel), label=str(target), schemas_dir=schemas_dir)
            )

    return errors
