# SPDX-License-Identifier: GPL-3.0-only
"""Windows package only. Stage pinned local encoders; no dependency installer.

Used at build time, never by Studio. To reproduce offline, put the files named
below in the cache and run with --offline. No archive paths are extracted to
disk. Only the exact regular files listed below may become runtime modules.
"""
import argparse
import hashlib
import io
from pathlib import Path
import shutil
import subprocess
import tarfile
import urllib.error
import urllib.request

# https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-<name>
# version, SHA-256 of the .pkg.tar.zst, original DLL, notice in the package
PACKAGES = {
    "flac": ("1.5.0-3", "32b4366f6596a86f64528c5fbb019e40824c6260c1d928b48f565296e4ede1c9",
             "libFLAC.dll", "COPYING.Xiph"),
    "libogg": ("1.3.6-1", "110a34239e8f122da15e041b2601e2f3c6d4c909d738bdf978700601e0f64449",
               "libogg-0.dll", "COPYING"),
    "libwinpthread": ("14.0.0.r777.g38da246f8-2", "521ff237e112e56378d0a29457e88dabdccc1d8d1718d26cd813ab22e25ea875",
                      "libwinpthread-1.dll", "COPYING"),
    "lame": ("4.1-1", "62680c16fdcc8f1498551c9fca8996852de020af3e6294ee291781214a9520c0",
             "libmp3lame-0.dll", None),
    "mpg123": ("1.34.1-1", "1525d88d026995ca728e402e44077ed44617cc67d3234f56e81993ccd0401571",
               "libmpg123-0.dll", "COPYING"),
    "libopusenc": ("0.3-1", "c6e4de1c49e982afc7df6def7440222963b0c71291f54afea250af1c89f87b22",
                   "libopusenc-0.dll", None),
    "opus": ("1.6.1-2", "bb114bcf26225f50f874497ebfd6b8224fff2a20bda3f8ee45cd07ce5f02657b",
             "libopus-0.dll", "COPYING"),
}
# Matching full source archives, including MSYS2 build recipes and patches.
# Also obtain libopusenc's BSD notice, absent from its binary package.
SOURCES = {
    "lame": "3b8abb843ced7923663bb98d51ac2303298196582d1c01c2b78e95e12880f4f9",
    "mpg123": "0738455cb4c4f59c2981b7049987937aa6da0902f71e2b81f99d0ae8e23aa827",
    "libopusenc": "264bc7ddf7c13fe64558a3f9d787587f061a10274d606119def939fbe2ba8a47",
}


def pinned(cache: Path, url: str, expected: str, offline: bool) -> Path:
    cache.mkdir(parents=True, exist_ok=True)
    file = cache / url.rsplit("/", 1)[1]
    if file.exists():
        data = file.read_bytes()
    elif offline:
        raise FileNotFoundError(f"Missing pinned file: {file.name}")
    else:
        urls = [url]
        if url.startswith("https://repo.msys2.org/"):
            urls.append(url.replace("repo.msys2.org", "mirror.msys2.org"))
        for candidate in urls:
            try:
                request = urllib.request.Request(candidate, headers={"User-Agent": "Ayaori-Windows-build/1"})
                with urllib.request.urlopen(request, timeout=60) as response:
                    if not response.geturl().startswith("https://"):
                        raise ValueError("An HTTPS link is required")
                    data = response.read(8 * 1024 * 1024)
                break
            except (urllib.error.URLError, TimeoutError):
                if candidate == urls[-1]:
                    raise
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"SHA-256 mismatch: {file.name}. Review the upstream package.")
    if not file.exists():
        file.write_bytes(data)
    return file


def archive(file: Path):
    # zstd is included in the Windows 2022 runner. Only pinned bytes enter it.
    tool = shutil.which("zstd")
    if not tool:
        raise RuntimeError("The Windows packaging job requires zstd")
    payload = subprocess.check_output([tool, "-q", "-dc", str(file)], timeout=30)
    return tarfile.open(fileobj=io.BytesIO(payload), mode="r:")


def member(bundle: tarfile.TarFile, name: str) -> bytes:
    info = bundle.getmember(name)
    if not info.isfile() or not (0 < info.size < 8 * 1024 * 1024):
        raise ValueError(f"Unexpected member {name}")
    return bundle.extractfile(info).read()


def source_url(name: str) -> str:
    version = PACKAGES[name][0]
    return f"https://repo.msys2.org/mingw/sources/mingw-w64-{name}-{version}.src.tar.zst"


def stage(dest: Path, cache: Path, offline: bool) -> None:
    if cache.resolve().is_relative_to(dest.resolve()):
        raise ValueError("The package cache must be outside the application")
    base = "https://repo.msys2.org/mingw"
    codecs = dest / "codecs"
    notices = dest / "LICENSES" / "codecs"
    for folder in (codecs, notices):
        folder.mkdir(parents=True, exist_ok=False)
    for name, (version, sha, dll, notice) in PACKAGES.items():
        url = f"{base}/ucrt64/mingw-w64-ucrt-x86_64-{name}-{version}-any.pkg.tar.zst"
        with archive(pinned(cache, url, sha, offline)) as bundle:
            module = member(bundle, f"ucrt64/bin/{dll}")
            # Only the two entry DLLs change filename; their contents are unchanged.
            target = {"lame": "libmp3lame.dll", "libopusenc": "libopusenc.dll"}.get(name, dll)
            (codecs / target).write_bytes(module)
            if notice:
                (notices / f"{name}.txt").write_bytes(member(bundle, f"ucrt64/share/licenses/{name}/{notice}"))
            print(name, version, target, hashlib.sha256(module).hexdigest())
    for name, sha in SOURCES.items():
        version = PACKAGES[name][0]
        # Keep the verified archives in the build cache. The separate
        # source step rechecks them before staging its companion artifact.
        src = pinned(cache, source_url(name), sha, offline)
        if name != "mpg123":
            prefix = f"{name}-{version.rsplit('-', 1)[0]}"
            with archive(src) as bundle:
                upstream = member(bundle, f"mingw-w64-{name}/{prefix}.tar.gz")
            with tarfile.open(fileobj=io.BytesIO(upstream), mode="r:gz") as tar:
                (notices / f"{name}.txt").write_bytes(member(tar, f"{prefix}/COPYING"))
                if name == "lame":
                    (notices / "lame-usage.txt").write_bytes(member(tar, f"{prefix}/LICENSE"))
    for name in PACKAGES:
        if not (notices / f"{name}.txt").is_file():
            raise ValueError(f"Missing notice for {name}")
    shutil.copyfile(Path(__file__).resolve().parents[2] / "desktop/EXPORT.md", dest / "EXPORT.md")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("cache", type=Path)
    parser.add_argument("--offline", action="store_true")
    args = parser.parse_args()
    stage(args.destination, args.cache, args.offline)
