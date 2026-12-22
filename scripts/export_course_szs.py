#!/usr/bin/env python3
"""Export the course IDs reported to WFC and their configured SZS filenames."""

from __future__ import annotations

import argparse
import json
import re
import struct
import zlib
from pathlib import Path

from export_track_slots import MESG_MAGIC, parse_config_sections, parse_track_entries, read_u32_be


def course_filenames(path: Path):
    data = path.read_bytes()
    cups, bmg = parse_config_sections(data)
    tracks = parse_track_entries(data, cups)
    if not data.startswith(MESG_MAGIC, bmg):
        raise ValueError("missing BMG section")

    offset = bmg + read_u32_be(data, bmg + 8)
    lines = data[offset:].removeprefix(b"\xef\xbb\xbf").splitlines()
    if not lines or lines[0] != b"FILE":
        raise ValueError("missing FILE section")

    names = {}
    for line in lines[1:]:
        match = re.match(rb"\s*([0-9a-fA-F]+)\s*=([^|]*)\|", line)
        if match:
            names[int(match[1], 16)] = match[2].strip()

    # Follow the CUPS counts to exclude the padding cup in odd-sized packs.
    for index, track in enumerate(tracks):
        for variant in range(track.variant_count + 1):
            key = (variant << 12) | index
            name = names.get(key)
            if not name or name == b"File":
                raise ValueError(f"missing SZS name for track {index}, variant {variant} (FILE key {key:X})")
            # CupsConfig stores up to 48 bytes before appending the extension.
            yield name[:48].decode("utf-8") + ".szs"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path, help="Retro Rewind pack folder or its Binaries folder")
    parser.add_argument("-o", "--output", type=Path, default=Path("CourseSZS.json"))
    args = parser.parse_args()
    binaries = args.pack / "Binaries" if (args.pack / "Binaries").is_dir() else args.pack

    mapping = {}
    for config in ("RT", "CT", "BT"):
        path = binaries / f"Config{config}.pul"
        try:
            for filename in course_filenames(path):
                key = f"{config}/{filename}"
                course_id = zlib.crc32(key.encode("utf-8"))
                if course_id in mapping:
                    old = mapping[course_id]
                    raise ValueError(f"duplicate ID {course_id} for {old['config']}/{old['filename']} and {key}")
                mapping[course_id] = {"config": config, "filename": filename}
        except (OSError, ValueError, struct.error) as exc:
            parser.error(f"{path}: {exc}")

    try:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(mapping, indent=2), encoding="utf-8")
    except OSError as exc:
        parser.error(str(exc))
    print(f"Wrote {len(mapping)} course IDs to {args.output}")


if __name__ == "__main__":
    main()
