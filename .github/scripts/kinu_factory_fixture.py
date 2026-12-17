# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the actual external Kinu factory browser in the staged Windows Studio."""
import hashlib
import io
import json
import os
from pathlib import Path, PurePath
import re
import subprocess
import sys
import tempfile
import urllib.request
import zipfile


URL = ("https://github.com/Nyan33/ayaori-kinu/releases/download/v1.0.0/"
       "Kinu-1.0.0-Windows-x64.zip")
SIZE = 26_867_264
SHA256 = "1e7d9eaf62b6aa04f6fa16978af6f17833f94a2a17bdca57e2e31158daa2ceff"
ID = "org.ayaori.kinu"


def unpack(data, root):
    if len(data) != SIZE or hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError("Kinu archive does not match the reviewed Studio 1.0.0 catalog pin")
    pkg = root / "Kinu.ayplug"
    pkg.mkdir()
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        # Never execute paths from the archive or unpack unrelated extras into Studio.
        for item in archive.infolist():
            if item.is_dir() or not item.filename.startswith("Kinu.ayplug/"):
                continue
            name = item.filename.removeprefix("Kinu.ayplug/")
            if name in {"manifest.json", "Kinu.dll"}:
                pass
            elif (re.fullmatch(r"Presets/[\w &().-]+\.aypreset", name)
                  or re.fullmatch(r"media/[0-9a-f]{64}\.bin", name)):
                pass
            else:
                raise ValueError("Unexpected Kinu package member " + name)
            if item.file_size > 32*1024**2:
                raise ValueError("Oversized factory file")
            dest = pkg / name
            dest.parent.mkdir(exist_ok=True, parents=True)
            with dest.open("xb") as out:
                out.write(archive.read(item))
    module = pkg / "Kinu.dll"
    digest = hashlib.sha256(module.read_bytes()).hexdigest()
    manifest = json.loads((pkg / "manifest.json").read_bytes())
    if (manifest["id"], manifest["target"], manifest["module"], manifest["sha256"]) != (
            ID, "windows-x86_64", module.name, digest):
        raise ValueError("Unexpected Windows processor")
    if len(list((pkg / "Presets").glob("*.aypreset"))) != 108:
        raise ValueError("Incomplete factory preset list")
    return pkg, digest


FORGE_URL = ("https://github.com/Nyan33/ayaori-blanc-forge/releases/download/v1.0.1/"
             "BlancForge-1.0.1-windows-x86_64.zip")
FORGE_SIZE = 118162
FORGE_SHA = "07e694e9eaea5c6bada641cd608fd02909961dfd5ff0cdbdadc59c11e3d0e8a0"
FORGE_DSP = "e5c5309049f4ef9c6198b0cbb6eff8e7f59ae1cf87d96fa87ad074e49b518e4d"


def unpack_forge(data, root):
    if len(data) != FORGE_SIZE or hashlib.sha256(data).hexdigest() != FORGE_SHA:
        raise ValueError("Blanc Forge archive does not match Studio's release catalog")
    pkg = root / "BlancForge.ayplug"
    pkg.mkdir()
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for member in archive.infolist():
            if member.is_dir() or not member.filename.startswith(pkg.name + "/"):
                continue
            name = member.filename.removeprefix(pkg.name + "/")
            if (name not in {"manifest.json", "editor.json", "BlancForge.dll", "ForgePanel.dll"}
                    and not re.fullmatch(r"Presets/0[1-9] [A-Za-z0-9 ()._-]+\.aypreset", name)):
                raise ValueError("Unexpected Blanc Forge member " + name)
            if member.file_size > 4 * 1024**2:
                raise ValueError("Oversized Blanc Forge file")
            dest = pkg / name
            dest.parent.mkdir(exist_ok=True, parents=True)
            with dest.open("xb") as out:
                out.write(archive.read(member))
    if hashlib.sha256((pkg / "BlancForge.dll").read_bytes()).hexdigest() != FORGE_DSP:
        raise ValueError("Incorrect Windows Blanc Forge module")
    return pkg


def run_smoke(exe, args, *, cwd, env, timeout):
    # The host compares package arguments with QFileInfo::canonicalFilePath
    # (forward slashes even on Windows). Keep its strict trust checks intact.
    argv = [str(exe), *(arg.as_posix() if isinstance(arg, PurePath) else arg for arg in args)]
    # The GUI-subsystem executable needs explicit handles for diagnostics in Actions.
    result = subprocess.run(argv, cwd=cwd, env=env, timeout=timeout,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.stdout:
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.buffer.flush()
    result.check_returncode()


def main():
    exe = Path("AyaoriStudio/AyaoriStudio.exe").resolve(strict=True)
    proof = Path("proof-kinu/factory-browser").resolve()
    proof.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, PATH=os.pathsep.join((os.environ["SystemRoot"] + r"\system32",
                                                 os.environ["SystemRoot"])),
               QT_PLUGIN_PATH="", QT_QPA_PLATFORM="windows", QT_MEDIA_BACKEND="windows")
    with tempfile.TemporaryDirectory(prefix="kinu-factory-", dir=os.environ["RUNNER_TEMP"]) as folder:
        root = Path(folder).resolve()
        with urllib.request.urlopen(URL, timeout=45) as response:
            data = response.read(SIZE+1)
        pkg, digest = unpack(data, root)
        run_smoke(exe, ["--smoke-bank", proof, pkg, ID, digest, "--factory"],
                  cwd=root, env=env, timeout=120)
        with urllib.request.urlopen(FORGE_URL, timeout=30) as response:
            forge = unpack_forge(response.read(FORGE_SIZE+1), root)
        for args in (["--pinned", proof / "drum-map", forge, "org.ayaori.blanc-forge", FORGE_DSP],
                     ["--capture-selection", proof / "selection", forge, FORGE_DSP, pkg, digest]):
            run_smoke(exe, ["--smoke-ayplug", *args], cwd=root, env=env, timeout=60)
    for name in ("catalog.png", "factory-browser.png", "factory.png"):
        if (proof / name).stat().st_size < 64:
            raise ValueError("Missing factory UI capture: " + name)


if __name__ == "__main__":
    main()
