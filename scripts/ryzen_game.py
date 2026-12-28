#!/usr/bin/env python3
"""Select the prepared Ryzen game settings and content fingerprints."""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys


def _installation_identity(identity, kind):
    """Return installation inputs, excluding import-generated base bindings."""
    keys = ("archives", "loose_files") if kind == "base" else ("sources",)
    return [identity[key] for key in keys]


def _identity(directory, kind):
    try:
        metadata = json.loads((directory / ("base.json" if kind == "base" else "videos.json")).read_bytes())
        identity = metadata if kind == "base" else json.loads(metadata["identity"])
        format_sha256 = identity["format_sha256"]
        if not isinstance(format_sha256, str) or not re.fullmatch("[0-9a-f]{64}", format_sha256):
            return None
        return format_sha256, _installation_identity(identity, kind)
    except (OSError, ValueError, KeyError, TypeError, UnicodeError):
        return None


def _ready_script_base(directory, *, native, catalog_version=None, import_sha256=None):
    try:
        metadata = json.loads((directory / "base.json").read_bytes())
    except (OSError, ValueError):
        return False
    if not isinstance(metadata, dict) or "no_programs_fixture" in metadata:
        return False
    if import_sha256 is not None and metadata.get("import_sha256") != import_sha256:
        return False
    if not native:
        return "native_script_base" not in metadata
    marker = metadata.get("native_script_base")
    return (isinstance(marker, dict) and marker.get("version") == 3
            and type(marker.get("catalog_version")) is int and marker["catalog_version"] > 0
            and (catalog_version is None or marker["catalog_version"] == catalog_version))


def _compatible_fingerprint(kind, fingerprint, expected, roots, ready=None):
    directories = roots if kind == "base" else [root / "videos" for root in roots]
    pointed = next((identity for root in directories
                    if (identity := _identity(root / fingerprint, kind)) is not None), None)
    if pointed is None:
        return fingerprint
    if pointed[0] == expected and (ready is None or any(ready(root / fingerprint) for root in directories)):
        return fingerprint
    for root in directories:
        for directory in sorted(root.glob("*")):
            if not re.fullmatch("[0-9a-f]{64}", directory.name):
                continue
            candidate = _identity(directory, kind)
            if (candidate is not None and candidate == (expected, pointed[1])
                    and (ready is None or ready(directory))):
                return directory.name
    if kind == "base":
        locations = " or ".join(str(root) for root in roots)
        if pointed[0] == expected:
            raise ValueError(
                "no ready base of the same installation for the selected importer and script profile "
                f"in {locations}. Run scripts/ryzen.sh setup."
            )
        raise ValueError(
            f"game-base.json names base {fingerprint} of importer format {pointed[0][:12]}, "
            f"but this engine needs {expected[:12]}; no ready base of the same installation "
            f"in that format in {locations}. Run scripts/ryzen.sh setup."
        )
    return fingerprint


def game_environment(home=None, environ=None, assets=None, converter=None):
    """Read setup without creating directories; retain caller content overrides."""
    home = Path.home() if home is None else Path(home)
    environ = os.environ if environ is None else environ
    settings = home / "gothic-ai/game-settings"
    selected = assets if assets is not None else environ.get("GOTHIC_DIR") or settings
    overrides = {key: value for key, value in environ.items()
                 if key.startswith("JIVAT_BASE") or key == "JIVAT_VIDEOS_FINGERPRINT"}
    # Generic runner tools also accept installations unrelated to Ryzen setup.
    if Path(selected).expanduser() != settings:
        return {"GOTHIC_DIR": str(selected), **overrides}
    try:
        parts = json.loads((home / "gothic-ai/game-base.json").read_text())
        base, videos = parts["base"], parts["videos"]
        if not isinstance(base, str) or not re.fullmatch("[0-9a-f]{64}", base):
            raise ValueError("invalid base fingerprint")
        if not isinstance(videos, str) or (videos and not re.fullmatch("[0-9a-f]{64}", videos)):
            raise ValueError("invalid video fingerprint")
        if not all((settings / "system" / name).is_file() for name in ("Gothic.ini", "SystemPack.ini")):
            raise ValueError("game settings are missing")
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise ValueError(f"Run scripts/ryzen.sh setup first: {error}") from None
    result = {
        "GOTHIC_DIR": str(selected),
        "JIVAT_BASE_FINGERPRINT": base,
        "JIVAT_VIDEOS_FINGERPRINT": videos,
    }
    result.update(overrides)
    if not result["JIVAT_BASE_FINGERPRINT"]:
        result["JIVAT_BASE_FINGERPRINT"] = base
    if converter is not None:
        try:
            output = subprocess.run([str(converter), "formats"], capture_output=True, check=True, timeout=5)
            formats = json.loads(output.stdout)
            if not all(isinstance(formats[key], str) and re.fullmatch("[0-9a-f]{64}", formats[key])
                       for key in ("base", "videos")):
                return result
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError, UnicodeError):
            return result
        cache = environ.get("JIVAT_BASE_CACHE", str(home / ".cache/gothic-ai/base"))
        if not cache:
            return result  # Let the engine report an explicitly empty cache path.
        roots = [Path(cache).resolve()]
        store = environ.get("JIVAT_BASE_STORE")
        if store is None:
            shared = Path("/mnt/shared/gothic-ai")
            store = str(shared) if shared.is_dir() else ""
        if store:
            roots.append(Path(store) / "base")
        if not environ.get("JIVAT_BASE") and not environ.get("JIVAT_BASE_FINGERPRINT"):
            native = formats.get("script_base") == "native"
            result["JIVAT_BASE_FINGERPRINT"] = _compatible_fingerprint(
                "base", base, formats["base"], roots,
                ready=lambda directory: _ready_script_base(
                    directory, native=native, catalog_version=formats.get("catalog_version"),
                    import_sha256=formats.get("import_sha256"),
                ),
            )
        if videos and "JIVAT_VIDEOS_FINGERPRINT" not in environ:
            result["JIVAT_VIDEOS_FINGERPRINT"] = _compatible_fingerprint("videos", videos, formats["videos"], roots)
    return result


def prepare_base(action, inputs, converter):
    """Run the checkout converter on a private snapshot before game admission."""
    inputs = Path(inputs)
    native = action != "pytest"
    selected = subprocess.check_output(
        [converter, "resolve" if native else "resolve-base", inputs / "installation"],
        env=dict(os.environ, JIVAT_BASE_STORE="", JIVAT_VIDEOS_FINGERPRINT=""), text=True)
    base = Path(selected.strip())
    formats = json.loads(subprocess.check_output([converter, "formats"]))
    identity = _identity(base, "base")
    if (not base.is_absolute() or not re.fullmatch("[0-9a-f]{64}", base.name)
            or not identity or identity[0] != formats["base"]
            or json.loads((base / "base.json").read_bytes())["fingerprint"] != base.name
            or not _ready_script_base(base, native=native, catalog_version=formats["catalog_version"],
                                      import_sha256=formats.get("import_sha256"))):
        raise ValueError("Ryzen: converter returned an incompatible base")

    # Pin this run even if a concurrent setup changes the host default.
    (inputs / "native-base-path").write_text(str(base) + "\n")
    pointer = Path.home() / "gothic-ai/game-base.json"
    try:
        previous = game_environment(environ={})["JIVAT_BASE_FINGERPRINT"]
        roots = (Path.home() / ".cache/gothic-ai/base", Path("/mnt/shared/gothic-ai/base"))
        usable = any(_identity(root / previous, "base") for root in roots)
    except ValueError:
        usable = False
    if action == "setup" or not usable:
        tmp = pointer.with_suffix(f".json.tmp-{os.getpid()}")
        parts = {"base": base.name, "videos": os.environ.get("JIVAT_VIDEOS_FINGERPRINT", "")}
        tmp.write_text(json.dumps(parts) + "\n")
        os.replace(tmp, pointer)
    print(f"Ryzen: {action} prepared {base.name}")


def gpu_required_mib(*, starting):
    return 3300 + (2048 if starting else 0)


def gpu_busy_reason(*, starting):
    """Leave 3300 MiB for model bursts, including after a new 2 GiB reservation."""
    def query(*args):
        return subprocess.check_output(["nvidia-smi", *args], text=True, timeout=2)

    try:
        free = int(query("--query-gpu=memory.free", "--format=csv,noheader,nounits"))
        if free < gpu_required_mib(starting=starting):
            return f"only {free} MiB GPU memory free"
        rows = query("pmon", "-s", "u", "-c", "1").splitlines()
        samples = [line.split() for line in rows if line.strip() and not line.startswith("#")]
        if not samples:
            return "GPU activity unavailable"
        for fields in samples:
            # Vulkan appears as C+G on this host. Ignore concurrent game instances.
            if len(fields) < 6 or fields[0] != "0" or fields[2] not in ("C", "G", "C+G"):
                return "unknown GPU activity"
            if fields[-1] == "Gothic2Notr" and fields[2] in ("G", "C+G"):
                continue
            if any(value not in ("-", "0") for value in fields[3:5]):
                return f"GPU busy with {fields[-1]}"
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return f"GPU monitoring failed: {error}"
    return None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--check", action="store_true")
    output.add_argument("--json", action="store_true")
    parser.add_argument("--assets")
    parser.add_argument("--converter", type=Path)
    args = parser.parse_args(argv)
    try:
        environment = game_environment(assets=args.assets, converter=args.converter)
    except ValueError as error:
        print(error, file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(environment))
    elif not args.check:
        for key, value in environment.items():
            print(f"export {key}={shlex.quote(value)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
