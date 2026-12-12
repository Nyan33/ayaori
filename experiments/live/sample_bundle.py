# SPDX-License-Identifier: GPL-3.0-only
"""Build or verify the pinned Note Expression Synth privately, without redistributing it."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import zipfile

SDK = "3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96"
CONTROL = "dbd5c897cada1dabdf48cea01a0b28ce134f898d74f181e01aa1cb7cb479bc3a"
COMPONENTS = ("base", "cmake", "pluginterfaces", "public.sdk", "vstgui4")
NAME = "note-expression-synth.vst3"
MODULE = NAME + "/Contents/x86_64-win/" + NAME
RESOURCES = NAME + "/Contents/Resources/"
UI = RESOURCES + "note_expression_synth.uidesc"
HERE = Path(__file__).resolve().parent


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def command(*args, cwd=None, timeout=900):
    subprocess.run(args, cwd=cwd, check=True, timeout=timeout)


def git(root, *args):
    return subprocess.check_output(["git", "-C", root, *args], text=True, timeout=60).strip()


def check_sdk(sdk):
    require(git(sdk, "rev-parse", "HEAD") == SDK, "wrong SDK revision")
    revisions = {}
    for part in COMPONENTS:
        pinned = git(sdk, "rev-parse", "HEAD:" + part)
        require(git(sdk / part, "rev-parse", "HEAD") == pinned, "wrong submodule: " + part)
        revisions[part] = pinned
    for folder in (sdk, *(sdk / part for part in COMPONENTS)):
        require(not git(folder, "status", "--porcelain", "--untracked-files=normal"),
                "unclean SDK checkout: " + str(folder))
    return revisions


def selected(name):
    if name in (MODULE, UI, NAME + "/desktop.ini", NAME + "/PlugIn.ico"):
        return True
    if not name.startswith(RESOURCES):
        return False
    return bool(re.fullmatch(r"(?:Snapshots/)?[A-Za-z0-9_. -]+\.png", name[len(RESOURCES):]))


def unpack(archive, target, private_sha=None):
    # The public workflow must always consume the exact original object.
    # An explicit private digest is for an offline, user-built fixture only.
    if private_sha is not None:
        require("GITHUB_ACTIONS" not in os.environ, "no private overrides in CI")
        require(re.fullmatch("[a-f0-9]{64}", private_sha), "expected private SHA-256")
    require(sha(archive) == (private_sha or CONTROL), "unexpected Windows ZIP SHA-256")
    with zipfile.ZipFile(archive) as source:
        entries = source.infolist()
        require(len({i.filename for i in entries}) == len(entries), "duplicate ZIP members")
        require(source.getinfo("SHA256SUMS").file_size < 65536, "oversized manifest")
        hashes = {}
        for line in source.read("SHA256SUMS").decode("utf-8-sig").splitlines():
            value, name = line.split("  ", 1)
            require(name not in hashes and re.fullmatch("[a-f0-9]{64}", value), "invalid manifest")
            hashes[name] = value
        files = [i for i in entries if selected(i.filename)]
        names = {i.filename for i in files}
        require({MODULE, UI, RESOURCES + "background.png"} <= names, "incomplete instrument")
        require(len(names) <= 64 and sum(i.file_size for i in files) <= 32*1024*1024,
                "oversized instrument")
        require({i.filename for i in entries if not i.is_dir() and
                 i.filename.startswith(NAME + "/")} == names, "unexpected instrument resource")
        require({n for n in hashes if n.startswith(NAME + "/")} == names, "incomplete manifest")
        target.mkdir(parents=True, exist_ok=False)
        for ent in files:
            data = source.read(ent)
            require(hashlib.sha256(data).hexdigest() == hashes[ent.filename],
                    "member hash mismatch: " + ent.filename)
            if ent.filename == MODULE:
                require(len(data) > 64 and data[:2] == b"MZ", "not a PE file")
                offset = struct.unpack_from("<I", data, 60)[0]
                require(data[offset:offset+6] == b"PE\0\0\x64\x86", "not a Windows x64 module")
            dest = target / ent.filename
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
        print("PRIVATE_PE_OK" if private_sha else "PINNED_PE_OK", hashes[MODULE])
        return hashes[MODULE]


def package(instrument, archive):
    manifest = []
    with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED) as out:
        for path in sorted(instrument.rglob("*")):
            if not path.is_file():
                continue
            name = path.relative_to(instrument.parent).as_posix()
            require(selected(name), "unexpected resource: " + name)
            manifest.append(f"{sha(path)}  {name}\n")
            out.write(path, name)
        out.writestr("SHA256SUMS", "".join(manifest))
    return sha(archive)


def build(sdk, output):
    require(os.name == "nt", "build with Windows x64, MSVC and an interactive desktop")
    require(not output.is_relative_to(sdk), "build outside the SDK source tree")
    revisions = check_sdk(sdk)
    output.mkdir(parents=True, exist_ok=False)
    sample, host = output / "sample-build", output / "live-build"
    for src, dest, targets in ((HERE.parent / "vst3-offline", sample, ["host"]),
                               (HERE, host, ["stream", "editor"])):
        command("cmake", "-S", src, "-B", dest, "-A", "x64", "-DVST3_SDK=" + str(sdk),
                "-DSMTG_CREATE_BUNDLE_FOR_WINDOWS=ON")
        command("cmake", "--build", dest, "--config", "Release", "--target", *targets, "--parallel", "4")
    instrument = sample / "VST3" / "Release" / NAME
    workers, controls = output / "workers", output / "evidence"
    workers.mkdir()
    controls.mkdir()
    for name in ("stream.exe", "editor.exe"):
        shutil.copyfile(host / "Release" / name, workers / name)
    command(sys.executable, "-B", HERE / "control.py", workers / "stream.exe", instrument, cwd=workers, timeout=90)
    for mode in ("control", "edit"):
        command(sys.executable, "-B", HERE / "integrated.py", workers / "editor.exe",
                instrument, "--mode", mode, cwd=controls, timeout=120)
    private = output / "windows.zip"
    digest = package(instrument, private)
    report = {"sdk": SDK, "submodules": revisions, "windows.zip": digest,
              "module_sha256": sha(instrument / "Contents" / "x86_64-win" / NAME),
              "pcm_sha256": (workers / "stream.sha256").read_text().strip(),
              "worker_sha256": {p.name: sha(p) for p in workers.glob("*.exe")}}
    (controls / "rebuild.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PRIVATE_REFERENCE_OK", json.dumps(report))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    rebuild = modes.add_parser("build")
    rebuild.add_argument("sdk", type=Path)
    rebuild.add_argument("output", type=Path)
    verify = modes.add_parser("unpack")
    verify.add_argument("archive", type=Path)
    verify.add_argument("target", type=Path)
    args = parser.parse_args()
    if args.mode == "build":
        build(args.sdk.resolve(), args.output.resolve())
    else:
        unpack(args.archive, args.target, os.environ.get("AYAORI_PRIVATE_SAMPLE_SHA256"))


if __name__ == "__main__":
    main()
