from io import StringIO
from struct import pack
from unittest import TestCase

from check_regions import check_regions, patch_sites


def binary(*commands, version=2):
    stream = b"".join(pack(">I", word) for word in commands)
    return pack(">7sB7I", b"Kamek\0\0", version, 0, 4, 0, 0, 0, 0, 0) + stream


class CheckRegionsTests(TestCase):
    def test_requires_an_explicit_mapping_even_when_the_linker_keeps_the_address(self):
        hook = binary(0x01FFFFFE, 0x808B6C80, 0)
        with self.assertRaisesRegex(ValueError, r"\[E\] missing .*0x808b6c80"):
            check_regions(StringIO("[E]\n"), {"P": hook, "E": hook})
        check_regions(StringIO("[E]\n808b6c80-808b6c83: +0x0\n"), {"P": hook, "E": hook})

    def test_default_section_cannot_supply_a_missing_mapping(self):
        hook = binary(0x01FFFFFE, 0x808B6C80, 0)
        config = StringIO("[DEFAULT]\n80000000-*: +0x0\n[E]\n")
        with self.assertRaises(ValueError):
            check_regions(config, {"P": hook, "E": hook})

    def test_rejects_missing_or_overlapping_ranges_and_stale_outputs(self):
        hook = binary(0x01FFFFFE, 0x808B6C80, 0)
        mapping = "[E]\n808b6c80-808b6c83: -0x4b38\n"
        configs = ("[J]\n", mapping + "90000000-80000000: +0x0\n",
                   mapping + "808b6c00-808b6cff: -0x4b38\n", mapping)
        for config in configs:
            with self.subTest(config=config), self.assertRaises(ValueError):
                check_regions(StringIO(config), {"P": hook, "E": hook})

    def test_skips_relative_commands_and_counts_repeated_writes(self):
        pal = binary(0x01000000, 0x808B6C80, 0x24FFFFFE, 0x808B6C80, 0, 1,
                     0x01FFFFFE, 0x808B6C80, 0, 0x01FFFFFE, 0x808B6C80, 0)
        commands = [0x01FFFFFE, 0x808B5DE0, 0, 0x24FFFFFE, 0x808B5DE0, 0, 1]
        mapping = "[J]\n808b6c80-808b6c83: -0xea0\n"
        with self.assertRaisesRegex(ValueError, "did not link"):
            check_regions(StringIO(mapping), {"P": pal, "J": binary(*commands)})
        check_regions(StringIO(mapping), {"P": pal, "J": binary(*commands, *commands[:3])})

    def test_bad_command_streams_fail_closed(self):
        for data in (b"", binary(0xFF000000), binary(0x01FFFFFE), binary(0x23FFFFFE, 0, 1),
                     binary()[:-1], binary(version=3)):
            with self.subTest(data=data), self.assertRaises(ValueError):
                patch_sites(data)
