# SPDX-License-Identifier: GPL-3.0-only
"""Publish the tested Windows package as the next stable Studio version."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_sources import ROOT, SOURCES, check_runtime, require_checkout, source_url

REPOSITORY = "Nyan33/ayaori"
VERSION = r"(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){2}"


def sha256(file: Path) -> str:
    with file.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def zip_folder(folder: Path, dest: Path) -> None:
    # Seekable ZIP32, plain regular files, no extra fields or data descriptors.
    with ZipFile(dest, "x", allowZip64=False) as archive:
        for file in sorted(folder.rglob("*")):
            if file.is_file():
                item = ZipInfo(file.relative_to(folder).as_posix())
                item.compress_type = ZIP_DEFLATED
                item.external_attr = 0o100644 << 16
                archive.writestr(item, file.read_bytes(), compresslevel=6)
    with ZipFile(dest) as archive:
        if archive.testzip() is not None:
            raise ValueError(f"ZIP integrity check failed: {dest.name}")


def packages(runtime: Path, sources: Path, out: Path, version: str, revision: str) -> list[Path]:
    check_runtime(runtime)
    exe = runtime / "AyaoriStudio.exe"
    manifest = json.loads((runtime / "release.json").read_text(encoding="ascii"))
    if manifest != dict(format="ayaori-studio", version=version, target="windows-x86_64",
                        sha256=sha256(exe)):
        raise ValueError("Runtime manifest disagrees with the release version or executable")
    needed = ["AyaoriStudio.exe", "ayaori-vst3-worker.exe", "qt.conf",
              "platforms/qwindows.dll", "tls/qschannelbackend.dll",
              "resources/startup/Ayaori-Spark-Soft-Tail.wav"]
    if not all((runtime / name).is_file() for name in needed):
        raise ValueError("Incomplete tested Windows runtime")
    source_index = (runtime / "SOURCE.txt").read_bytes()
    project = f"https://github.com/{REPOSITORY}/archive/{revision}.zip"
    if (project.encode() not in source_index.splitlines()
            or f"Ayaori Studio {version} (Windows x64)".encode() != source_index.splitlines()[0]
            or source_index != (sources / "SOURCE.txt").read_bytes()):
        raise ValueError("Source links must identify the exact checkout")
    expected = {source_url(key).rsplit("/", 1)[1]: digest for key, digest in SOURCES.items()}
    if {p.name for p in sources.iterdir()} != expected.keys() | {"SOURCE.txt"}:
        raise ValueError("Unexpected dependency-source inventory")
    if any(sha256(sources / name) != digest for name, digest in expected.items()):
        raise ValueError("Dependency-source digest mismatch")
    binary = out / f"AyaoriStudio-{version}-windows-x86_64.zip"
    companion = out / f"AyaoriStudio-dependency-sources-{revision}.zip"
    zip_folder(runtime, binary)
    zip_folder(sources, companion)
    return [binary, companion]


def api(path: str, *, method: str = "GET", body: dict | None = None, listing: bool = False):
    args = ["gh", "api", "--method", method, f"repos/{REPOSITORY}/{path}"]
    if listing:
        args.extend(["--paginate", "--jq", ".[] | @json"])
    if body is not None:
        args.extend(["--input", "-"])
    payload = subprocess.check_output(args, input=json.dumps(body) if body is not None else None,
                                      text=True, encoding="utf-8")
    if listing:
        return [json.loads(line) for line in payload.splitlines() if line]
    return json.loads(payload) if payload.strip() else None


def main_matches(revision: str) -> bool:
    head = api("git/ref/heads/main")["object"]
    return head["type"] == "commit" and head["sha"] == revision


def tags() -> dict[str, str]:
    return {item["name"]: item["commit"]["sha"] for item in api("tags?per_page=100", listing=True)}


def release_body(tag: str, revision: str, contract: dict) -> str:
    machine = json.dumps(contract, sort_keys=True, separators=(",", ":"))
    binary, sources = contract.keys()
    return (
        f"<!-- ayaori-studio-release {revision} {machine} -->\n"
        f"Download **{binary}**, extract the whole ZIP, and run `AyaoriStudio.exe`.\n\n"
        f"[Studio source for this exact build](https://github.com/{REPOSITORY}/archive/{revision}.zip) · "
        f"[Matching dependency sources and build links](https://github.com/{REPOSITORY}/releases/download/{tag}/{sources})\n\n"
        "The Windows ZIP contains binaries, runtime assets and notices. "
        "You do not need the separate sources to run Studio."
    )


def publish(runtime: Path, sources: Path, out: Path, version: str, revision: str) -> None:
    if not main_matches(revision):
        print("This tested commit is no longer main; no release was changed.")
        return
    tag = f"v{version}"
    known = tags()
    if tag in known and known[tag] != revision:
        print(f"{tag} already points to another commit. Bump the CMake version for a new release.")
        return
    if any(oid == revision and name != tag for name, oid in known.items()):
        raise ValueError("This commit is already tagged with another version")
    if any(re.fullmatch(f"v{VERSION}", name) and
           tuple(map(int, name[1:].split("."))) > tuple(map(int, version.split("."))) for name in known):
        print(f"A stable tag newer than {tag} exists. No release was changed.")
        return

    releases = api("releases?per_page=100", listing=True)
    if any(r["tag_name"] != tag and r["target_commitish"] == revision for r in releases):
        raise ValueError("Another release already targets the tested commit")
    matches = [r for r in releases if r["tag_name"] == tag]
    if len(matches) > 1:
        raise ValueError(f"Multiple releases claim {tag}")
    release = matches[0] if matches else None
    if release and not release["draft"]:
        if known.get(tag) != revision or release["prerelease"]:
            raise ValueError(f"Unexpected existing publication: {tag}")
        print(f"{tag} is already published. No tags or assets were changed.")
        return
    if release and known.get(tag) != revision:
        raise ValueError(f"Unowned release draft for {tag}")

    files = packages(runtime, sources, out, version, revision)
    local = {p.name: dict(digest="sha256:" + sha256(p), size=p.stat().st_size) for p in files}
    if not main_matches(revision):
        print("Main advanced while checking packages; stopped before tagging.")
        return
    if tag not in known:
        ref = api("git/refs", method="POST", body={"ref": f"refs/tags/{tag}", "sha": revision})
        if ref["object"]["sha"] != revision:
            raise ValueError("Tag does not point to the tested commit")
    if release is None:
        release = api("releases", method="POST", body=dict(
            tag_name=tag, target_commitish=revision, name=f"Ayaori Studio {version}",
            draft=True, prerelease=False, body=release_body(tag, revision, local)))
    route = f"releases/{release['id']}"
    release = api(route)
    marker = re.match(rf"<!-- ayaori-studio-release {revision} (.+) -->\n", release["body"])
    if not release["draft"] or release["prerelease"] or release["tag_name"] != tag or not marker:
        raise ValueError(f"Refusing to change an unowned or published release: {tag}")
    expected = json.loads(marker[1])
    if expected.keys() != local.keys():
        raise ValueError("Unexpected assets in the draft release journal")

    def assets_match(assets, complete: bool) -> bool:
        names = {a["name"] for a in assets}
        if len(names) != len(assets) or (complete and names != expected.keys()):
            return False
        return all(a["name"] in expected and a["state"] == "uploaded"
                   and all(a.get(k) == v for k, v in expected[a["name"]].items()) for a in assets)

    # GitHub may leave a zero-byte 'starter' after a failed asset upload.
    # Recover only an empty placeholder belonging to our still-unpublished draft.
    for asset in release["assets"]:
        if asset["name"] in expected and asset["state"] == "starter" and asset["size"] == 0:
            if not api(route)["draft"]:
                raise ValueError("Draft was published by another actor")
            api(f"releases/assets/{asset['id']}", method="DELETE")
    old = api(route)["assets"]
    if not assets_match(old, complete=False):
        raise ValueError("Unexpected existing draft asset; no files were overwritten")
    present = {a["name"] for a in old}
    missing = [p for p in files if p.name not in present]
    if any(local[p.name] != expected[p.name] for p in missing):
        raise ValueError("Retry the failed release job with the original tested build artifacts")
    for file in missing:
        if not api(route)["draft"]:
            raise ValueError("Draft was published by another actor")
        subprocess.run(["gh", "release", "upload", tag, str(file), "--repo", REPOSITORY], check=True)
    draft = api(route)
    if not draft["draft"] or draft["tag_name"] != tag or not assets_match(draft["assets"], complete=True):
        raise ValueError("The draft does not contain the exact two complete release assets")
    ref = api(f"git/ref/tags/{tag}")
    if ref["object"]["type"] != "commit" or ref["object"]["sha"] != revision:
        raise ValueError("The release tag changed after verification")
    if not main_matches(revision):
        print(f"Main advanced; {tag} was not published. Its complete draft and tag were left intact.")
        return
    published = api(route, method="PATCH", body={"draft": False})
    if published["draft"] or published["prerelease"] or published["tag_name"] != tag:
        raise ValueError("GitHub did not confirm stable publication")
    print(published["html_url"])


if __name__ == "__main__":
    if (os.environ.get("GITHUB_REPOSITORY"), os.environ.get("GITHUB_EVENT_NAME"),
            os.environ.get("GITHUB_REF")) != (REPOSITORY, "push", "refs/heads/main"):
        raise SystemExit("Only a successful main push in the official repository can release Studio")
    revision = os.environ["GITHUB_SHA"]
    require_checkout(ROOT, revision)
    version = re.search(rf"^project\(Ayaori VERSION ({VERSION}) ", (ROOT / "CMakeLists.txt").read_text(),
                        re.MULTILINE)[1]
    with tempfile.TemporaryDirectory() as temp:
        publish(Path(sys.argv[1]), Path(sys.argv[2]), Path(temp), version, revision)
