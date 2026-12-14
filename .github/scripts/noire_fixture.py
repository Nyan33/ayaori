# SPDX-License-Identifier: GPL-3.0-only
"""Test the staged Windows Studio with a pinned external AyPlug, never bundled."""
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import urllib.request
import wave
import zipfile


URL = ("https://github.com/Nyan33/ayaori-noire-roku/releases/download/v1.0.0/"
       "NoireSix-1.0.0-windows-x86_64.zip")
ARCHIVE = "40598e264f9b3cf90a21811317dcf01eb22af59cd1581989daf16305e9939deb"
DSP = "ebfbd3828290354329c5e368600d69f7a88f926c2e9c124e2c3b847af901106f"
EDITOR = "39588f09e9748f04161d8325ddae84e5db5fbb0393058ef18406fc7b36c0bef9"
MODEL = "f6ed793a95571ff1dd71433c756fb2e054a0e13878d370fb832724662672cffe"
ID = "org.ayaori.noire-six"
ASSET = "resources/noire-six/NoireSix.glb"
PACKAGE = "NoireSix.ayplug"


def unpack(data: bytes, root: Path) -> Path:
    if hashlib.sha256(data).hexdigest() != ARCHIVE:
        raise ValueError("Unexpected Noire Six Windows release; review before changing pins")
    # Never extract downloaded paths, examples or source into the Studio tree.
    pins = {"NoireSix.dll": DSP, "NoireSixEditor.dll": EDITOR, ASSET: MODEL}
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        files = {f: archive.read(PACKAGE + "/" + f)
                 for f in (*pins, "manifest.json", "editor.json", "resources/noire-six/NOTICE")}
        if archive.read(PACKAGE + ".sha256").decode("ascii").strip() != DSP:
            raise ValueError("Processor pin disagrees with the release")
    for name, digest in pins.items():
        if hashlib.sha256(files[name]).hexdigest() != digest:
            raise ValueError("Unexpected bytes: " + name)
    manifest = {
        "format": "ayplug", "abi": 2, "id": ID, "name": "Noire Six", "vendor": "Ayaori",
        "version": "1.0.0", "role": "instrument", "target": "windows-x86_64",
        "module": "NoireSix.dll", "sha256": DSP, "inputs": 0, "outputs": 2, "midi": True,
    }
    editor = {
        "format": "ayeditor", "abi": 1, "id": ID, "backend": "qt6-widgets",
        "processorSha256": DSP, "module": "NoireSixEditor.dll", "sha256": EDITOR,
        "asset": ASSET, "assetSha256": MODEL,
    }
    if json.loads(files["manifest.json"]) != manifest or json.loads(files["editor.json"]) != editor:
        raise ValueError("Unexpected Noire Six processor or editor manifest")
    package = root / PACKAGE
    package.mkdir()
    for name, payload in files.items():
        path = package / name
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(payload)
    return package


def check_proof(proof: Path) -> None:
    for name in ("trust", "parameters", "commands", "slide", "missing", "editor-playing", "editor-detail"):
        if (proof / (name + ".png")).stat().st_size < 64:
            raise ValueError("Missing AyPlug capture: " + name)
    for rate in (44100, 48000):
        with wave.open(str(proof / f"check-{rate}.wav"), "rb") as wav:
            if (wav.getframerate(), wav.getnchannels(), wav.getsampwidth(), wav.getnframes()) != (rate, 2, 2, rate):
                raise ValueError("Unexpected AyPlug WAV format")
            samples = wav.readframes(rate)
            if len(samples) != 4 * rate or not any(samples):
                raise ValueError("Truncated or silent AyPlug WAV")


def test_studio() -> None:
    exe = Path("AyaoriStudio/AyaoriStudio.exe").resolve(strict=True)
    env = dict(os.environ, PATH=os.pathsep.join((os.environ["SystemRoot"] + r"\system32",
                                                 os.environ["SystemRoot"])),
               QT_PLUGIN_PATH="", QT_QPA_PLATFORM="windows", QT_MEDIA_BACKEND="windows",
               NOIRE_SIX_RENDERER="software", AYAORI_QA_EDITOR_CONTROL="param8301",
               AYAORI_QA_EDITOR_PREVIEW="instrument", AYAORI_QA_EDITOR_DETAIL="cameraFrets")
    with tempfile.TemporaryDirectory(prefix="noire-", dir=os.environ["RUNNER_TEMP"]) as folder:
        root = Path(folder).resolve()
        proof = root / "proof"
        with urllib.request.urlopen(URL, timeout=90) as response:
            package = unpack(response.read(1024 * 1024), root)
        # Pass independent approvals explicitly. Studio exercises the consent
        # dialog in a disposable profile, never a user's remembered permissions.
        subprocess.run([str(exe), "--smoke-ayplug", proof.as_posix(), package.as_posix(),
                        ID, DSP, EDITOR], cwd=root, env=env, check=True, timeout=150)
        check_proof(proof)
    for path in exe.parent.rglob("*"):
        if path.name.lower().startswith("noire") or path.suffix.lower() in {".ayplug", ".glb"}:
            raise ValueError("External instrument in Studio package: " + path.name)
    print("Noire Six 1.0.0: consent, companion, controls, two instances, reopen and stereo WAVs passed.")


if __name__ == "__main__":
    test_studio()
