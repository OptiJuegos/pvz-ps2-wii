#!/usr/bin/env python3
"""Build a PopCap-format main.pak from loose asset folders.

Written for the PS2 port: PakInterface::AddPakFile (PS2 branch) streams the
pak from disk, so packing the read-only asset tree replaces thousands of
per-file open()/close() round-trips over usbhdfsd (each one an IOP RPC plus a
FAT directory walk) with RAM index lookups plus seeks on one shared handle.

On-disk format (every byte XORed with 0xF7):
    u32  magic 0xBAC04AC0 (little-endian)
    u32  version (0)
    per file:
        u8   flags (0)
        u8   name length
        ...  name bytes (relative path, forward slashes)
        i32  size (little-endian)
        i64  filetime; for images 0xD1E5 << 48 | width << 16 | height, so that the
             consoles do not have to read each one to know its size; else 0
    u8   0x80 (FILEFLAGS_END)
    ...  each file's raw bytes concatenated in record order

Usage:
    python tools/build_pak.py <media_root> [-o OUTPUT] [--dirs DIR [DIR ...]]
                              [--exclude DIR [DIR ...]]

Example:
    python tools/build_pak.py "PVZ PS2 PORT V1.0 OptiJuegos/Version ELF"

Big-endian targets (Wii) must NOT ship compiled/. Those .compiled files are raw
struct dumps written by whichever machine compiled them, so their byte order and
ABI padding are baked in; a pak built on x86 is unreadable on PowerPC. The
schema CRC in DefinitionReadCompiledFile catches this and falls back to the XML
source, but shipping files that can only ever be rejected just wastes space:

    python tools/build_pak.py <wii_media_root> --exclude compiled

Either let the Wii build compile from XML on first boot (it has the RAM the PS2
did not) and cache the result, or generate compiled/ with the Wii toolchain and
pack that instead.

When sounds/mainmusic.mo3 is there, the consoles' tracker banks (.pvzb) are made
from it with tools/musicbank and packed in its place: the consoles cannot play
the mo3 itself. That needs CMake and a C++ compiler.

After building, the script re-parses its own output exactly the way
AddPakFile does and byte-compares every record against the source file.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

XOR_TABLE = bytes(b ^ 0xF7 for b in range(256))
MAGIC = 0xBAC04AC0
FILEFLAGS_END = 0x80

# Read-only asset dirs served through p_fopen. sounds/ is included: Music.cpp
# and Ps2SoundManager already read every track/SFX through p_fopen, so packing
# them collapses the "multi-MB read, seconds over USB 1.1" open()+FAT-walk on
# every tune change (and every SFX re-decode after a purge) into a seek+
# chunked-read on the one already-open shared pak handle. savedata/ is written
# at runtime and stays loose.
DEFAULT_DIRS = ["images", "reanim", "particles", "compiled", "data", "properties", "drm", "sounds"]


def collect_files(root, dirs):
    files = []
    for d in dirs:
        base = os.path.join(root, d)
        if not os.path.isdir(base):
            print(f"warning: '{d}' not found under {root}, skipping")
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames.sort()
            for name in sorted(filenames):
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, root).replace("\\", "/")
                files.append((rel, full, os.path.getsize(full)))
    return files


def make_music_banks(files, out_dir):
    """Replace the mo3 records with the banks made from mainmusic.mo3."""
    mo3 = next((full for rel, full, _ in files if rel.lower() == "sounds/mainmusic.mo3"), None)
    if mo3 is None:
        return files

    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "musicbank")
    build = os.path.join(os.path.dirname(os.path.dirname(source)), "build", "musicbank")
    cmake = shutil.which("cmake") or r"C:\Program Files\CMake\bin\cmake.exe"
    print("making the music banks from mainmusic.mo3...", flush=True)
    try:
        subprocess.run([cmake, "-S", source, "-B", build], check=True, stdout=subprocess.DEVNULL)
        subprocess.run([cmake, "--build", build, "--config", "Release"], check=True, stdout=subprocess.DEVNULL)
        candidates = [os.path.join(build, d, "musicbank" + e) for d in ("Release", "") for e in (".exe", "")]
        tool = next(c for c in candidates if os.path.isfile(c))
        subprocess.run([tool, mo3, out_dir], check=True)
    except (OSError, StopIteration, subprocess.CalledProcessError) as error:
        sys.exit(f"error: could not make the music banks: {error!r}")

    banks = sorted(os.listdir(out_dir))
    replaced = {f"sounds/{name}".lower() for name in banks} | {"sounds/mainmusic.mo3", "sounds/mainmusic_hihats.mo3"}
    files = [f for f in files if f[0].lower() not in replaced]
    for name in banks:
        full = os.path.join(out_dir, name)
        files.append((f"sounds/{name}", full, os.path.getsize(full)))
    return files


def image_dims(path):
    """(width, height) from the header of an image, or None."""
    ext = os.path.splitext(path)[1].lower()
    if ext not in (".png", ".gif", ".jpg", ".tga"):
        return None
    with open(path, "rb") as f:
        data = f.read()
    if ext == ".png" and data[:4] == b"\x89PNG" and len(data) >= 24:
        return struct.unpack_from(">II", data, 16)
    if ext == ".gif" and data[:3] == b"GIF" and len(data) >= 10:
        return struct.unpack_from("<HH", data, 6)
    if ext == ".tga" and len(data) >= 18:
        return struct.unpack_from("<HH", data, 12)
    if ext == ".jpg" and data[:2] == b"\xff\xd8":
        pos = 2
        while pos + 9 <= len(data) and data[pos] == 0xFF:
            marker = data[pos + 1]
            if marker == 0xFF:
                pos += 1
            elif marker == 0x01 or 0xD0 <= marker <= 0xD8:
                pos += 2
            elif 0xC0 <= marker <= 0xCF and marker not in (0xC4, 0xC8, 0xCC):
                height, width = struct.unpack_from(">HH", data, pos + 5)
                return width, height
            else:
                pos += 2 + struct.unpack_from(">H", data, pos + 2)[0]
    return None


def record_time(path):
    dims = image_dims(path)
    if dims is None or not all(0 < d < 65536 for d in dims):
        return 0
    return struct.unpack("<q", struct.pack("<Q", 0xD1E5 << 48 | dims[0] << 16 | dims[1]))[0]


def in_load_order(files):
    """Put the files of pak_order.txt first, in the order the game asks for them.
    Jumping around the pak is what makes loads from a USB stick slow."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "pak_order.txt")
    with open(path, encoding="latin-1") as f:
        rank = {name: i for i, name in enumerate(f.read().lower().splitlines())}
    return sorted(files, key=lambda record: rank.get(record[0].lower(), len(rank)))


def build_pak(root, out_path, dirs, bank_dir):
    files = in_load_order(make_music_banks(collect_files(root, dirs), bank_dir))
    if not files:
        sys.exit("error: no files found; nothing to pack")

    too_long = [rel for rel, _, _ in files if len(rel.encode("latin-1")) > 255]
    if too_long:
        sys.exit(f"error: path over 255 bytes (name length is a u8): {too_long[0]}")

    header = bytearray()
    header += struct.pack("<II", MAGIC, 0)
    for rel, full, size in files:
        name = rel.encode("latin-1")
        header += struct.pack("<BB", 0, len(name))
        header += name
        header += struct.pack("<iq", size, record_time(full))
    header.append(FILEFLAGS_END)

    total_data = sum(size for _, _, size in files)
    with open(out_path, "wb") as out:
        out.write(bytes(header).translate(XOR_TABLE))
        for rel, full, size in files:
            with open(full, "rb") as f:
                data = f.read()
            if len(data) != size:
                sys.exit(f"error: size of '{rel}' changed while packing")
            out.write(data.translate(XOR_TABLE))

    print(f"wrote {out_path}: {len(files)} records, "
          f"{len(header)} header bytes + {total_data} data bytes "
          f"({(len(header) + total_data) / (1024 * 1024):.1f} MB)")
    return files


def verify_pak(root, pak_path, files):
    """Re-parse the pak the way PakInterface::AddPakFile does and byte-compare
    every record against its source file."""
    with open(pak_path, "rb") as f:
        raw = f.read()
    data = raw.translate(XOR_TABLE)

    magic, version = struct.unpack_from("<II", data, 0)
    if magic != MAGIC or version != 0:
        sys.exit("verify FAILED: bad magic/version")

    pos = 8
    records = []
    while True:
        flags = data[pos]; pos += 1
        if flags & FILEFLAGS_END:
            break
        name_len = data[pos]; pos += 1
        name = data[pos:pos + name_len].decode("latin-1"); pos += name_len
        size, _filetime = struct.unpack_from("<iq", data, pos); pos += 12
        records.append((name, size))

    if len(records) != len(files):
        sys.exit(f"verify FAILED: {len(records)} records parsed, {len(files)} expected")

    offset = pos
    for (name, size), (rel, full, src_size) in zip(records, files):
        if name != rel or size != src_size:
            sys.exit(f"verify FAILED: record mismatch '{name}' vs '{rel}'")
        with open(full, "rb") as f:
            if data[offset:offset + size] != f.read():
                sys.exit(f"verify FAILED: data mismatch in '{rel}'")
        offset += size

    if offset != len(data):
        sys.exit(f"verify FAILED: {len(data) - offset} trailing bytes")
    print(f"verify OK: all {len(records)} records byte-identical to sources")


def main():
    ap = argparse.ArgumentParser(description="Build a PopCap main.pak from loose asset folders")
    ap.add_argument("root", help="media root (folder holding images/, reanim/, ...)")
    ap.add_argument("-o", "--output", default=None, help="output pak path (default: <root>/main.pak)")
    ap.add_argument("--dirs", nargs="+", default=DEFAULT_DIRS, help=f"folders to pack (default: {' '.join(DEFAULT_DIRS)})")
    ap.add_argument("--exclude", nargs="+", default=[], metavar="DIR",
                    help="drop these folders from the packed set (e.g. --exclude compiled for Wii)")
    args = ap.parse_args()

    unknown = [d for d in args.exclude if d not in args.dirs]
    if unknown:
        sys.exit(f"error: --exclude names a folder that is not being packed: {' '.join(unknown)}")
    dirs = [d for d in args.dirs if d not in args.exclude]
    if not dirs:
        sys.exit("error: --exclude removed every folder; nothing to pack")

    out_path = args.output or os.path.join(args.root, "main.pak")
    with tempfile.TemporaryDirectory() as bank_dir:
        files = build_pak(args.root, out_path, dirs, bank_dir)
        verify_pak(args.root, out_path, files)


if __name__ == "__main__":
    main()
