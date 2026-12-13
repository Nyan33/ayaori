# SPDX-License-Identifier: GPL-3.0-only
"""Fetch the pinned Dexed test instrument outside the package tree."""
import hashlib
import io
from pathlib import Path
import os
import urllib.request
import zipfile

URL = "https://github.com/asb2m10/dexed/releases/download/v1.1.1/Dexed-1.1.1-win.zip"
ARCHIVE_SHA = "567eabcfd15674aaae51ca8cbe30b003c6562aeb18ee5bef1f86249cbb3e319c"
MODULE = "Dexed.vst3/Contents/x86_64-win/Dexed.vst3"
MODULE_SHA = "1bba6da0ed613c990d2233b62afea93de5c46f197a78c3bbaf01d881a5508378"


def unpack(data: bytes, dest: Path) -> None:
    if hashlib.sha256(data).hexdigest() != ARCHIVE_SHA:
        raise ValueError("Unexpected Dexed archive; review the upstream release")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        module = archive.read(MODULE)
        if hashlib.sha256(module).hexdigest() != MODULE_SHA:
            raise ValueError("Unexpected Windows VST3 module")
        dest.mkdir()
        # Do not unpack the installer or other plugin formats.
        for name in (MODULE, "Dexed.vst3/Contents/Resources/moduleinfo.json", "LICENSE"):
            path = dest / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(module if name == MODULE else archive.read(name))


if __name__ == "__main__":
    with urllib.request.urlopen(URL, timeout=90) as response:
        unpack(response.read(16 * 1024 * 1024), Path(os.environ["RUNNER_TEMP"]) / "ayaori-dexed")
    print("Dexed 1.1.1 Windows VST3 SHA-256:", MODULE_SHA)
