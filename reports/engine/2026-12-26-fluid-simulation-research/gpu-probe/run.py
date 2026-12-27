#!/usr/bin/env python3
"""Trial shallow-water solver on the RTX 3080: python3 run.py PROBE_DIR OUT_DIR

PROBE_DIR holds b5.npz and b5_2.0.npz of the NumPy probe (made from game data, kept out of Git).
The timing series runs as one `quiet` job of the shared queue.
"""
import json, os, subprocess, sys
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
import ryzen_win as rw  # noqa: E402

HOST, TASK = rw.WIN_HOST_DEFAULT, r"D:\gothic-ai\fluid-gpu-probe"
probe, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
send = out / "send"
send.mkdir(parents=True, exist_ok=True)


def shaders():
    def glsl(src, name, *d):
        subprocess.run(["glslangValidator", "-V", "--quiet", "--target-env", "vulkan1.2", *d, str(src), "-o", str(send / f"{name}.spv")], check=True)
    for p in ("VEL", "LIM", "DEPTH", "SURF"):
        glsl(HERE / "swe.comp", f"{p}_fix32", f"-D{p}", "-DUV_FORMAT=rg32f")
        glsl(HERE / "swe.comp", f"{p}_fix16", f"-D{p}", "-DUV_FORMAT=rg16f")
        glsl(HERE / "swe.comp", f"{p}_win16", f"-D{p}", "-DUV_FORMAT=rg16f", "-DWINDOW")
    glsl(HERE / "trash.comp", "trash")
    glsl(ROOT / "OpenGothic/shader/water/river_sim.comp", "river_sim")


def put(name, **arrays):
    for k, v in arrays.items():  # probe arrays are [x][z], files are rows along z
        np.ascontiguousarray(v.T, dtype=np.float32).tofile(send / f"{name}_{k}.f32")


def up2(a):
    """50 cm to 25 cm, bilinear about cell centres."""
    for axis in (0, 1):
        n = a.shape[axis]
        x = np.clip((np.arange(2 * n) + .5) / 2 - .5, 0, n - 1)
        i = np.minimum(x.astype(int), n - 2)
        f = (x - i).reshape((-1, 1) if axis == 0 else (1, -1))
        a = np.take(a, i, axis) * (1 - f) + np.take(a, i + 1, axis) * f
    return a


def inputs():
    d = np.load(probe / "b5.npz")
    bed, wat = d["bed"].astype(np.float32), d["wat"]
    hole = np.isnan(bed)
    bed[hole] = 60
    cov = ~np.isnan(wat) & ~hole
    h = np.where(cov, np.maximum(np.nan_to_num(wat) - bed, 0), 0).astype(np.float32)
    z = -300 + (np.arange(bed.shape[1]) + .5) * .5
    src = cov & (z[None, :] < -254) & (np.nan_to_num(wat) > 27.5)
    put("val", bed=bed, h=h, src=src)
    # The river after 90 s, resampled to the working cell size
    b, w = up2(bed), up2(np.load(probe / "b5_2.0.npz")["h"])
    cut = {}
    for n in (256, 512, 1024):
        px, pz = max(n - b.shape[0], 0), max(n - b.shape[1], 0)
        pad = ((px // 2, px - px // 2), (0, pz))
        B, W = np.pad(b, pad, mode="symmetric"), np.pad(w, pad, mode="symmetric")
        x, y = (B.shape[0] - n) // 2, 0
        B, W = B[x:x + n, y:y + n], W[x:x + n, y:y + n]
        put(f"river{n}", bed=B, h=W, src=0 * W)
        cut[f"river{n}"] = float((W > .001).mean())
    x, y = np.meshgrid(np.arange(512) * .25, np.arange(512) * .25, indexing="ij")
    B = -1.6 + .7 * np.sin(x * .31) * np.cos(y * .23) + .3 * np.sin(x * 1.7 + y)
    put("full512", bed=B, h=-B + .6 * np.exp(-((x - 64) ** 2 + (y - 64) ** 2) / 18), src=0 * B)
    cut["full512"] = 1.0
    # Same calm sheet over a 20 m bed: far beyond what one 1/60 s step holds without the flux depth limit
    B = B - 18.4
    put("deep512", bed=B, h=-B + .6 * np.exp(-((x - 64) ** 2 + (y - 64) ** 2) / 18), src=0 * B)
    # Working cell and step on the whole probe area, with the same inflow
    put("fine", bed=b, h=up2(h), src=np.repeat(np.repeat(src, 2, 0), 2, 1))
    # The river window stored with a toroidal offset must give the same answer
    for k in ("bed", "h", "src"):
        a = np.fromfile(send / f"river512_{k}.f32", "<f4").reshape(512, 512)
        np.roll(a, (300, 137), (0, 1)).tofile(send / f"rolled_{k}.f32")
    return float(src.sum()), cut


def main():
    shaders()
    nsrc, wet = inputs()
    q = 2.0 / (nsrc * .25)
    val = f"nx=240 nz=352 dx=0.5 dt=0.025 steps=3600 src={q:.9g}"
    jobs = [("val32", f"in=val var=fix32 {val} out=val32"), ("val16", f"in=val var=fix16 {val} out=val16"),
            ("long", "in=river512 var=win16 hmax=3.058 steps=36000 out=long"),
            ("roll", "in=rolled var=win16 hmax=3.058 steps=36000 ox=137 oz=300 out=roll"),
            ("fine", f"in=fine var=fix16 nx=480 nz=704 hmax=3.058 steps=5400 src={q:.9g} out=fine"),
            ("deep", "in=deep512 var=win16 hmax=3.058 steps=3600 out=deep"),
            ("deepnolim", "in=deep512 var=win16 steps=600 out=deepnolim"),
            ("riverlight", "in=river512 var=win16 hmax=3.058 frames=2000 trash=1 rwet=0.25 ractors=2 rfalls=0"),
            ("riverfalls", "in=river512 var=win16 hmax=3.058 frames=2000 trash=1 rwet=0.25 ractors=20"),
            ("bump", "in=full512 var=win16 hmax=3.058 steps=600 relax=0.1 out=bump")]
    for rep in range(3):
        for case, n, sub, tr in (("river512", 512, 1, 1), ("full512", 512, 1, 1), ("river256", 256, 1, 1), ("river1024", 1024, 1, 1),
                                 ("river512", 512, 2, 1), ("river512", 512, 1, 0)):
            jobs.append((f"t_{case}_s{sub}_c{tr}_{rep}", f"in={case} var=win16 nx={n} nz={n} hmax=3.058 steps=600 sub={sub} trash={tr} frames=2000"))
    lines = ["$ErrorActionPreference='Stop'", "Set-Location $PSScriptRoot",
             "$smi = Start-Process nvidia-smi -ArgumentList '--query-gpu=clocks.gr,clocks.mem,utilization.gpu,power.draw,pstate --format=csv,noheader -lms 100' -RedirectStandardOutput smi.csv -PassThru -NoNewWindow",
             "try {"]
    for name, args in jobs:
        a = " ".join(x.replace("=", " ", 1) for x in args.split())
        lines += [f"'## {name} ' + @(Get-Content smi.csv).Count", f".\\probe.exe dir . {a}", "if($LASTEXITCODE) { throw 'probe failed' }"]
    lines += ["} finally { Stop-Process -Id $smi.Id }"]
    (send / "go.ps1").write_text("\r\n".join(lines))
    (send / "main.cpp").write_bytes((HERE / "main.cpp").read_bytes())
    (send / "build.ps1").write_text("\r\n".join([
        "$ErrorActionPreference='Stop'", "Set-Location $PSScriptRoot", ". .\\common.ps1", "Import-VsEnvironment (Find-VisualStudio)", "$sdk = Find-VulkanSdk",
        "cl.exe /nologo /std:c++17 /O2 /EHsc /MT /D_CRT_SECURE_NO_WARNINGS /I \"$sdk\\Include\" main.cpp /Fe:probe.exe /link \"$sdk\\Lib\\vulkan-1.lib\"", "exit $LASTEXITCODE"]))
    for n in ("common.ps1", "messages.ru.json"):
        (send / n).write_bytes((ROOT / "scripts/windows" / n).read_bytes())

    rw.run_ps(HOST, f"New-Item -ItemType Directory -Force '{TASK}' | Out-Null", check=True)
    subprocess.run(["scp", "-q", *map(str, send.iterdir()), f"{HOST}:{TASK.replace(chr(92), '/')}/"], check=True)

    def gq(cls, script, name, mx):
        extra = [] if cls == "quiet" else ["--gpu-mem", "1G"]
        r = subprocess.run([str(ROOT / "scripts/gq"), "run", "--class", cls, "--threads", "4", "--mem", "2G", *extra, "--max", mx,
                            "--wait-max", "600", "--name", name, "--", r"C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", f"{TASK}\\{script}"],
                           capture_output=True, text=True, errors="replace")
        (out / f"{script}.log").write_text(r.stdout + r.stderr)
        print((r.stdout + r.stderr)[-1500:] if r.returncode else f"{script}: ok")
        if r.returncode:
            sys.exit(r.returncode)
    gq("quick", "build.ps1", "fluid probe build", "3m")
    gq("quiet", "go.ps1", "fluid probe timing", "10m")
    fmt = {"val32": "f32", "val16": "f16", "long": "f16", "roll": "f16", "fine": "f16", "deep": "f16", "deepnolim": "f16", "bump": "f16"}
    names = ["smi.csv", *[f"{n}_h.f32" for n in fmt], *[f"{n}_uv.{f}" for n, f in fmt.items()]]
    subprocess.run(["scp", "-q", *[f"{HOST}:{TASK.replace(chr(92), '/')}/{n}" for n in names], str(out)], check=True)
    (out / "wet.json").write_text(json.dumps(wet))


main()
