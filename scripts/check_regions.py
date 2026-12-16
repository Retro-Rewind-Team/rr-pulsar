"""Check the absolute writes Kamek linked before packaging Code.pul."""

from collections import Counter
from configparser import ConfigParser
from struct import unpack_from


def patch_sites(binary):
    if len(binary) < 32 or binary[:8] != b"Kamek\x00\x00\x02":
        raise ValueError("expected a Kamek v2 binary")
    code_size = unpack_from(">I", binary, 12)[0]
    cursor = 32 + code_size
    if cursor > len(binary) or (len(binary) - cursor) % 4:
        raise ValueError("invalid Kamek command stream")

    # The loader uses one argument per command, plus a comparison for conditional writes.
    sites = Counter()
    while cursor < len(binary):
        word = unpack_from(">I", binary, cursor)[0]
        cursor += 4
        command = word >> 24
        if command not in (1, 4, 5, 6, 10, 32, 33, 34, 35, 36, 37, 38, 64, 65):
            raise ValueError(f"unknown Kamek command {command} at offset {cursor - 4:#x}")
        absolute = word & 0xFFFFFF == 0xFFFFFE
        size = 8 if 35 <= command <= 38 else 4
        if absolute:
            size += 4
        if cursor + size > len(binary):
            raise ValueError(f"truncated Kamek command at offset {cursor - 4:#x}")
        if absolute:
            address = unpack_from(">I", binary, cursor)[0]
            sites[command, address] += 1
        cursor += size
    return sites


def check_regions(versions, binaries):
    config = ConfigParser(interpolation=None, delimiters=(":",), inline_comment_prefixes=("#",))
    config.read_file(versions)
    if config.defaults():
        raise ValueError("versions.txt must specify mappings per region")
    pal = patch_sites(binaries["P"])
    errors = []
    for region, binary in binaries.items():
        if region == "P":
            continue
        if not config.has_section(region):
            raise ValueError(f"missing [{region}] in versions.txt")
        ranges = []
        for bounds, delta in config[region].items():
            first, last = bounds.split("-")
            start = int(first, 16)
            end = 0xFFFFFFFF if last == "*" else int(last, 16)
            if not 0 <= start <= end <= 0xFFFFFFFF:
                raise ValueError(f"[{region}] invalid versions.txt range {bounds}")
            ranges.append((start, end, int(delta, 16)))
        sites = patch_sites(binary)
        for (command, address), count in sorted(pal.items()):
            # Kamek silently keeps the PAL address when no range matches.
            matches = [address + delta for first, last, delta in ranges if first <= address <= last]
            if not matches:
                errors.append(f"[{region}] missing versions.txt mapping for PAL patch {address:#010x}")
            elif len(matches) > 1:
                errors.append(f"[{region}] overlapping versions.txt mappings for PAL patch {address:#010x}")
            else:
                target = matches[0]
                sites[command, target] -= count
                if sites[command, target] < 0:
                    errors.append(f"[{region}] PAL patch {address:#010x} did not link at {target:#010x}")
        for (command, address), count in sorted(sites.items()):
            if count > 0:
                errors.append(f"[{region}] {count} unexpected write(s) at {address:#010x} (command {command})")
    if errors:
        raise ValueError("\n".join(errors))
