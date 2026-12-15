# SPDX-License-Identifier: GPL-3.0-only
"""Decode and inspect files made by the packaged Studio; no test tools ship."""
import argparse
import base64
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import re
import sys
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from windows_codecs import pinned

TAGS = (
    "https://files.pythonhosted.org/packages/47/d8/a29e4e3991765e7ce4ed1f7e4074fe1ba9da03e0048639734de60f9cadb9/mutagen-1.48.1-py3-none-any.whl",
    "4f077fe87d3fc7fba259aa63d8c026b18382ca6a42ef37c61e16f1b1b5b82fe7",
)
DECODER = (
    "https://files.pythonhosted.org/packages/ed/97/b39c18ac1df45e755ca22b8b00e872929da5d107998a207a5e4ac831bfda/soundfile-0.14.0-py2.py3-none-win_amd64.whl",
    "299491d3499460fb1b74bb4bd78b57ffc2d243a5fafa7b6ec1b264875c78453e",
)
AUDIO = {".mp3", ".flac", ".wav", ".opus"}


class Info(C.Structure):
    _fields_ = [("frames", C.c_int64)] + [(n, C.c_int) for n in ("rate", "channels", "format", "sections", "seekable")]


class Decoder:
    def __init__(self, cache: Path, offline: bool):
        if os.name == "nt":
            with zipfile.ZipFile(pinned(cache, *DECODER, offline)) as wheel:
                dll = cache / "libsndfile_x64.dll"
                dll.write_bytes(wheel.read("_soundfile_data/libsndfile_x64.dll"))
            lib = C.CDLL(str(dll.resolve()))
            self.open = lib.sf_wchar_open
            self.open.argtypes = [C.c_wchar_p, C.c_int, C.POINTER(Info)]
        else:
            lib = C.CDLL("libsndfile.so.1")
            self.open = lib.sf_open
            self.open.argtypes = [C.c_char_p, C.c_int, C.POINTER(Info)]
        self.open.restype = C.c_void_p
        self.read = lib.sf_readf_int
        self.read.argtypes = [C.c_void_p, C.POINTER(C.c_int), C.c_int64]
        self.read.restype = C.c_int64
        self.close = lib.sf_close
        self.close.argtypes = [C.c_void_p]
        self.close.restype = C.c_int

    def decode(self, file: Path, expected_rate: int, expected_channels: int) -> bytes:
        info = Info()
        handle = self.open(str(file.resolve()) if os.name == "nt" else os.fsencode(file), 0x10, C.byref(info))
        if not handle:
            raise ValueError(f"{file}: independent decoder rejected the output")
        try:
            if info.channels != expected_channels or info.rate != expected_rate:
                raise ValueError(f"{file}: unexpected {info.rate} Hz, {info.channels} channels")
            frames = 2 * expected_rate
            pcm = (C.c_int * ((frames + 1) * expected_channels))()
            count = self.read(handle, pcm, frames + 1)
            if count != frames or not any(pcm):
                raise ValueError(f"{file}: decoded {count}/{frames} frames or all silent")
            return hashlib.sha256(bytes(pcm)).digest()
        finally:
            self.close(handle)


def verify(proof: Path, cache: Path, offline: bool):
    sys.path.insert(0, str(pinned(cache, *TAGS, offline).resolve()))
    import mutagen
    import mutagen.flac
    decoder = Decoder(cache, offline)
    (root,) = proof.glob("renders-*")
    (reset,) = proof.glob("reset-*")
    expected = bytes.fromhex(json.loads((root / "Night.v2.ayaori").read_text(encoding="utf-8"))["extensions"]["projectInfo"]["png"])
    tagged, pairs, decoded = 0, 0, {}
    for file in sorted(f for f in root.rglob("*") if f.suffix in AUDIO):
        batch, mode = map(int, re.search(r"set([0-4])-([0-2])", file.relative_to(root).as_posix()).groups())
        rate = (48000, 96000, 44100)[mode]
        if file.suffix == ".opus" or (file.suffix == ".mp3" and rate > 48000):
            rate = 48000
        decoded[file] = decoder.decode(file, rate, 1 if mode == 1 else 2)
        tags = mutagen.File(file)
        if b"STUDIO_ONLY_NEVER_EXPORT" in file.read_bytes():
            raise ValueError(f"{file}: private project notes leaked")
        if batch == 4:
            if tags.keys() or getattr(tags, "pictures", []) or expected in file.read_bytes():
                raise ValueError(f"{file}: disabled tags or cover still present")
            continue
        if file.suffix in {".wav", ".mp3"}:
            values = {"TIT2": "夜の路線", "TPE1": "Аяори & Zoë", "TALB": "Night.v2", "TPE2": "Écho",
                      "TCON": "Electronic", "TDRC": "2026-09-10", "TRCK": "3/8", "TPOS": "1/2"}
            if any(str(tags[k]) != v for k, v in values.items()):
                raise ValueError(f"{file}: ID3 mismatch")
            picture = tags["APIC:"]
        else:
            values = {"title": "夜の路線", "artist": "Аяори & Zoë", "album": "Night.v2", "albumartist": "Écho",
                      "genre": "Electronic", "date": "2026-09-10", "tracknumber": "3", "tracktotal": "8",
                      "discnumber": "1", "disctotal": "2"}
            if any(tags[k] != [v] for k, v in values.items()):
                raise ValueError(f"{file}: Vorbis comments mismatch")
            picture = (tags.pictures[0] if file.suffix == ".flac" else
                       mutagen.flac.Picture(base64.b64decode(tags["metadata_block_picture"][0])))
        if picture.data != expected or picture.type != 3:
            raise ValueError(f"{file}: wrong front cover")
        tagged += 1
    for file, digest in decoded.items():
        if file.suffix == ".flac":
            if decoded[file.with_suffix(".wav")] != digest:
                raise ValueError(f"{file}: FLAC differs from WAV")
            pairs += 1
    if (len(decoded), tagged, pairs) != (100, 80, 25):
        raise ValueError(f"Expected all formats: {len(decoded)} files, {tagged} tagged, {pairs} lossless pairs")
    for base in ("Notes.only", "Artist.only"):
        for suffix in AUDIO:
            file = reset / (base + suffix)
            tags = mutagen.File(file)
            wanted = "TPE1" if suffix in (".mp3", ".wav") else "artist"
            keys = [] if base == "Notes.only" else [wanted]
            if (list(tags.keys()) != keys or getattr(tags, "pictures", []) or
                    (keys and tags[wanted][0] != "Аяори & Zoë")):
                raise ValueError(f"{file}: cover or extra tags after reset")
    print("Decoded 100 GUI outputs; exact duration, rate and channels; 25 bit-identical WAV/FLAC pairs; "
          "80 Unicode tags + artwork, 20 untagged; 8 more verified after cover reset.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("proof", type=Path)
    parser.add_argument("cache", type=Path)
    parser.add_argument("--offline", action="store_true")
    args = parser.parse_args()
    verify(args.proof, args.cache, args.offline)
