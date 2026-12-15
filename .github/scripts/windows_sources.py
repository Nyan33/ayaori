# SPDX-License-Identifier: GPL-3.0-only
"""Windows CI gate. Separate runtime notices from matching source downloads.

Run after the application has been staged and tested. Never fetch at runtime;
the only codec source inputs are the three archives verified at build time.
"""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_codecs import PACKAGES, SOURCES, pinned, source_url

ROOT = Path(__file__).resolve().parents[2]
QT = "6.8.3"
QT_SOURCE_SHA256 = "cdd3a69967208276bb01af7ace7dba0ba53e679f886a4cbe624225c60fb73f2c"
QT_LGPL_SHA256 = "da7eabb7bafdf7d3ae5e9f223aa5bdc1eece45ac569dc21b3b037520b4464768"
SDK = "3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96"
MODULES = {"base": "vst3_base", "cmake": "vst3_cmake",
           "pluginterfaces": "vst3_pluginterfaces", "public.sdk": "vst3_public_sdk"}


def git(root: Path, *args: str) -> str:
    return subprocess.check_output(["git", "-C", str(root), *args]).decode().strip()


def require_checkout(root: Path, revision: str) -> None:
    if (not re.fullmatch(r"[a-f0-9]{40}", revision)
            or git(root, "rev-parse", "HEAD") != revision
            or git(root, "status", "--porcelain", "--untracked-files=no")):
        raise ValueError(f"{root.name}: expected an unmodified checkout of {revision}")


def project_url(repository: str, revision: str) -> str:
    if not re.fullmatch(r"[\w-]+/[\w-][\w.-]*", repository, re.ASCII):
        raise ValueError("Invalid source repository")
    require_checkout(ROOT, revision)
    # GitHub's automatic archives use git archive. Refuse missing files
    # (including export-ignore) or modifications rather than link wrong code.
    tracked = set(git(ROOT, "ls-tree", "-r", "--name-only", "-z", revision).rstrip("\0").split("\0"))
    archive = subprocess.check_output(["git", "-C", str(ROOT), "archive", "--format=zip", revision])
    with zipfile.ZipFile(io.BytesIO(archive)) as bundle:
        names = {f.filename for f in bundle.infolist() if not f.is_dir()}
        if (names != tracked or bundle.testzip() is not None
                or not {"desktop/main.cpp", ".github/workflows/studio-smoke.yml",
                        ".github/scripts/windows_codecs.py", ".github/scripts/windows_sources.py",
                        "third_party/ayplug/SOURCE.md", "third_party/neptunia/SOURCE.md"} <= names):
            raise ValueError("Incomplete project source; supply matching source before distribution")
    return f"https://github.com/{repository}/archive/{revision}.zip"


def dependency_urls(upstream: Path) -> list[str]:
    require_checkout(upstream, SDK)
    if f"version: '{QT}'" not in (ROOT / ".github/workflows/studio-smoke.yml").read_text(encoding="utf-8"):
        raise ValueError("Review the pinned Qt source for this version")
    lines = [f"Qt {QT} (unmodified, includes qtbase and qtmultimedia):",
             f"https://download.qt.io/archive/qt/6.8/{QT}/single/qt-everywhere-src-{QT}.tar.xz",
             f"SHA-256: {QT_SOURCE_SHA256}", "", "Steinberg VST3 SDK and its four checked-out modules:",
             f"https://github.com/steinbergmedia/vst3sdk/archive/{SDK}.zip"]
    for folder, repo in MODULES.items():
        mode, kind, oid, name = git(upstream, "ls-tree", "HEAD", "--", folder).split()
        if (mode, kind, name) != ("160000", "commit", folder):
            raise ValueError(f"Missing SDK submodule: {folder}")
        require_checkout(upstream / folder, oid)
        lines.append(f"{folder}: https://github.com/steinbergmedia/{repo}/archive/{oid}.zip")
    return lines


def check_runtime(dest: Path) -> None:
    allowed = {".exe", ".dll", ".conf", ".json", ".png", ".wav", ".md", ".txt"}
    for item in dest.rglob("*"):
        if item.is_symlink() or getattr(item, "is_junction", lambda: False)():
            raise ValueError(f"Unexpected link: {item}")
        if item.is_dir():
            if item.name.lower() in {"source", "sources", "codec-sources", "dependencysources"}:
                raise ValueError(f"Source directory in Studio: {item}")
            continue
        if (item.name not in {"LICENSE", "LICENSE-assets", "NOTICE"}
                and item.suffix.lower() not in allowed):
            raise ValueError(f"Unexpected runtime file: {item}")
        with item.open("rb") as stream:
            magic = stream.read(6)
        if zipfile.is_zipfile(item) or magic.startswith((b"\x1f\x8b", b"\x28\xb5\x2f\xfd", b"\xfd7zXZ\x00")):
            raise ValueError(f"Archive in Studio: {item}")
    notices = ["LICENSE", "THIRD_PARTY.md", "resources/startup/NOTICE.md",
               "resources/neptunia/LICENSE-assets", "resources/neptunia/NOTICE",
               "LICENSES/VST3-SDK-MIT.txt", "LICENSES/LGPL-3.0-only.txt",
               "LICENSES/Neptunia-AGPL-3.0-only.txt", "LICENSES/Neptunia-NOTICE.txt",
               "LICENSES/codecs/lame-usage.txt", "LICENSES/puff.txt", "SOURCE.txt"]
    notices.extend(f"LICENSES/codecs/{key}.txt" for key in PACKAGES)
    for name in notices:
        if not (dest / name).read_bytes().strip():
            raise ValueError(f"Missing notice: {name}")
    if hashlib.sha256((dest / "LICENSES/LGPL-3.0-only.txt").read_bytes()).hexdigest() != QT_LGPL_SHA256:
        raise ValueError("Unexpected Qt LGPL-3.0-only license file")


def stage(dest: Path, companion: Path, cache: Path, upstream: Path) -> None:
    for folder in (companion, cache, upstream):
        if folder.resolve().is_relative_to(dest.resolve()) or dest.resolve().is_relative_to(folder.resolve()):
            raise ValueError("The application and build inputs need separate directories")
    revision = os.environ["GITHUB_SHA"]
    project = project_url(os.environ["GITHUB_REPOSITORY"], revision)
    digest = hashlib.sha256((dest / "AyaoriStudio.exe").read_bytes()).hexdigest()
    manifest = json.loads((dest / "release.json").read_text(encoding="ascii"))
    if (manifest.get("format") != "ayaori-studio" or manifest.get("target") != "windows-x86_64"
            or manifest.get("sha256") != digest
            or not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", str(manifest.get("version")))):
        raise ValueError("This manifest does not describe the staged Windows executable")
    lines = [f"Ayaori Studio {manifest['version']} (Windows x64)", f"EXE SHA-256: {digest}",
             "", "Project, vendored code and build scripts for this exact commit:",
             project, "Build: .github/workflows/studio-smoke.yml. Notices: THIRD_PARTY.md.",
             "Sources are optional. No extra download is needed to run Studio.", "",
             *dependency_urls(upstream), "",
             "Matching package sources, patches and recipes are also available separately:",
             f"AyaoriStudio-dependency-sources-{revision}"]
    companion.mkdir(parents=True, exist_ok=False)
    for key, expected in SOURCES.items():
        url = source_url(key)
        archive = pinned(cache, url, expected, offline=True)
        shutil.copyfile(archive, companion / archive.name)
        lines.extend(["", url, f"SHA-256: {expected}"])
    index = ("\n".join(lines) + "\n").encode()
    for folder in (dest, companion):
        (folder / "SOURCE.txt").write_bytes(index)
    # Ship the complete notice, not the C header and its declarations.
    notice, sep, _ = (ROOT / "third_party/puff/puff.h").read_bytes().partition(b"*/")
    if not sep or not notice.startswith(b"/* puff.h") or b"Mark Adler" not in notice:
        raise ValueError("Review the updated puff notice")
    (dest / "LICENSES/puff.txt").write_bytes(notice + sep + b"\n")
    check_runtime(dest)
    print("Source and runtime checks passed:", project, len(SOURCES), "separate source packages.")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ("application", "companion", "cache", "upstream"):
        cli.add_argument(name, type=Path)
    args = cli.parse_args()
    stage(args.application, args.companion, args.cache, args.upstream)
