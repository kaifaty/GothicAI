"""Exercise the prepared SDK package path independently of installed games."""
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "sdk/content"


def check_package(convert: Path, reader: Path):
    convert = convert.resolve()
    with tempfile.TemporaryDirectory() as work:
        root = Path(work).resolve()
        env = {k: v for k, v in os.environ.items() if not k.startswith("JIVAT_")}
        env.update(JIVAT_BASE_CACHE=str(root / "cache"), JIVAT_BASE_STORE=str(root / "store"))
        empty = root / "Игры Götik 🙂"
        empty.mkdir()
        for args, code, message in [([], 2, "usage: content-convert"),
                                    (["resolve", empty], 1, f"no ready base for {empty}")]:
            result = subprocess.run([convert, *args], cwd=root, env=env, capture_output=True, encoding="utf-8")
            if result.returncode != code or result.stdout or message not in result.stderr:
                raise RuntimeError(f"Unexpected converter response: {result}")

        # Only the coordinator and its validator are available beside the executable.
        standalone = shutil.copy2(convert, root)
        for dll in convert.parent.glob("*.dll"):
            shutil.copy2(dll, root)
        shutil.copy2(convert.with_name("content-validate.py"), root)
        package = shutil.copytree(SDK / "example", empty / "Пример")
        output = subprocess.check_output([standalone, "resolve", package], cwd=root, env=env, encoding="utf-8")
        prepared = Path(output.rstrip("\n"))
        if output != f"{prepared}\n" or not prepared.samefile(package):
            raise RuntimeError(f"Unexpected prepared package: {output!r}")

        # Resolve the authored instance through the reader shipped with the game.
        manifest = runpy.run_path(str(reader))["validate"](prepared)
        instance, = manifest["instances"]
        template = next(t for t in manifest["templates"] if t["id"] == instance["template"])
        key, = template["resources"]
        resource = next(r for r in manifest["resources"] if r["id"] == key)
        if resource["codec"] != "text/plain" or (prepared / resource["path"]).read_bytes() != b"Welcome":
            raise RuntimeError("Unexpected content in the author example")


if __name__ == "__main__":
    check_package(Path(sys.argv[1]), SDK / "validate.py")
