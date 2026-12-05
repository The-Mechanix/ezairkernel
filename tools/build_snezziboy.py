#!/usr/bin/env python3
"""Build one standalone GBA image from Snezziboy v0.26 and an owned SNES dump.

No emulator or game is embedded or downloaded. The table layout is documented
by bubble2k's original v0.26 source (snezzi.c and coderom.s):
https://sourceforge.net/projects/snezziboy/files/snezziboy%20%28binaries%2Bsource%29/v0.26/
This independently written tool intentionally supports a conservative subset:
ordinary, power-of-two LoROM/HiROM images, without enhancement chips.
On EZ-Flash Air, select the generated .gba file and use CLEAN boot. Keep the
homebrew/unknown 64 KiB cartridge SRAM save size: the emulator uses the top of
that SRAM for settings even when the SNES game's own save RAM is smaller.
"""

import argparse
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import re
import struct
import sys
import zlib


MAX_ROM_SIZE = 4 * 1024 * 1024
MAX_DATABASE_SIZE = 8 * 1024 * 1024
CORE_SHA256 = "6bc72b01df7f77ece7e40c05ebcf8e26fd5570031292995b5bfefc772f5da409"
MAP_ANCHOR = b"SMEMMAP0"
MAP_BYTES = (256 * 8 + 2) * 4
HEX = re.compile(r"[0-9a-fA-F]+\Z")
CRC_HEX = re.compile(r"[0-9a-fA-F]{8}\Z")


class BuildError(ValueError):
    """An input cannot be represented safely by the supported core format."""


@dataclass(frozen=True)
class RomInfo:
    mapping: str
    header_offset: int
    sram_bytes: int
    cartridge_type: int
    size_code: int
    map_mode: int


@dataclass(frozen=True)
class BuildResult:
    image: bytes
    crc32: int
    copier_header_removed: bool
    mapping: str
    rom_offset: int
    patch_count: int
    database_title: str | None


def normalize_rom(raw: bytes) -> tuple[bytes, bool]:
    """A 512-byte copier header is outside the SNES address space and CRC."""
    if len(raw) > MAX_ROM_SIZE + 512:
        raise BuildError("ROM exceeds the supported 4 MiB limit")
    headered = len(raw) % 1024 == 512
    rom = raw[512:] if headered else raw
    size = len(rom)
    if size < 32768 or size > MAX_ROM_SIZE or size & (size - 1):
        raise BuildError("ROM must be a power-of-two size from 32 KiB to 4 MiB after header removal")
    return rom, headered


def inspect_rom(rom: bytes) -> RomInfo:
    candidates = []
    for mapping, offset, modes in (("LoROM", 0x7FC0, (0x20, 0x30)),
                                   ("HiROM", 0xFFC0, (0x21, 0x31))):
        if offset + 64 > len(rom):
            continue
        inverse, checksum = struct.unpack_from("<HH", rom, offset + 28)
        mode = rom[offset + 21]
        if inverse ^ checksum != 0xFFFF or mode not in modes:
            continue
        cartridge_type = rom[offset + 22]
        size_code = rom[offset + 23]
        sram_code = rom[offset + 24]
        if cartridge_type not in (0, 1, 2):
            raise BuildError("SNES enhancement-chip or unsupported cartridge type")
        if size_code > 12 or (1 << (size_code + 10)) != len(rom):
            raise BuildError("SNES header ROM size does not match the dump size")
        # The original v0.26 builder handles codes 0..3. Its mapping table
        # aliases save accesses through an 8 KiB window; a larger mask alone
        # cannot safely add support for larger SNES save RAM.
        if sram_code > 3:
            raise BuildError("SNES save RAM above 8 KiB is outside this core's supported subset")
        sram_bytes = (1024 << sram_code) if sram_code else 0
        candidates.append(RomInfo(mapping, offset, sram_bytes, cartridge_type, size_code, mode))
    if len(candidates) != 1:
        raise BuildError("SNES header must identify exactly one ordinary LoROM or HiROM mapping")
    return candidates[0]


def validate_core(core: bytes) -> int:
    if hashlib.sha256(core).hexdigest() != CORE_SHA256:
        raise BuildError("core must be the unmodified official Snezziboy v0.26 snezzi.gba (see documentation)")
    positions = []
    for marker in (MAP_ANCHOR, b".IWRAMSTART", b".IWRAMEND"):
        position = core.find(marker)
        if position < 0 or core.find(marker, position + 1) >= 0:
            raise BuildError("core has missing or repeated format anchors")
        positions.append(position)
    anchor, start, end = positions
    if anchor + len(MAP_ANCHOR) + MAP_BYTES > start or not start < end < len(core):
        raise BuildError("core memory-map reservation or IWRAM anchors are invalid")
    if end - start > 32 * 1024 - 512:
        raise BuildError("core IWRAM reservation exceeds the original format's limit")
    if len(core) < 0xC0 or core[0xB2] != 0x96 or core[0xBD] != (-(sum(core[0xA0:0xBD]) + 0x19)) & 0xFF:
        raise BuildError("core has an invalid GBA header")
    return anchor + len(MAP_ANCHOR)


def parse_patches(field: str, context: str) -> tuple[tuple[int, bytes], ...]:
    if not field.strip():
        return ()
    patches = []
    items = field.split(",")
    for index, item in enumerate(items):
        # Empty final items occur in documented DAT syntax; interior empty
        # items are rejected so a mistyped record does not silently change.
        if not item.strip() and index == len(items) - 1:
            continue
        pair = item.strip().split("=")
        if (len(pair) != 2 or not HEX.fullmatch(pair[0]) or len(pair[0]) > 8
                or not HEX.fullmatch(pair[1]) or len(pair[1]) % 2):
            raise BuildError(f"{context}: expected hexadecimal OFFSET=BYTES patches")
        offset = int(pair[0], 16)
        payload = bytes.fromhex(pair[1])
        # A SuperDAT may contain unrelated games larger than this tool's
        # supported subset. Only a CRC-matched record is bounded by this ROM.
        if len(payload) > 0x100000000 - offset:
            raise BuildError(f"{context}: patch exceeds the 32-bit offset format")
        patches.append((offset, payload))
    return tuple(patches)


def database_patches(text: str | None, crc: int) -> tuple[tuple[tuple[int, bytes], ...], str | None]:
    """Match the CRC column exactly; metadata columns do not select a ROM."""
    found = None
    title = None
    for number, raw in enumerate((text or "").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith(("#", ";")):
            continue
        context = f"DAT line {number}"
        columns = [field.strip() for field in line.split("|")]
        if len(columns) not in (3, 8, 9) or not CRC_HEX.fullmatch(columns[0]) or not columns[1]:
            raise BuildError(f"{context}: expected a Snezziboy or SNESAdvance SuperDAT record")
        if len(columns) in (8, 9) and any(not HEX.fullmatch(value) for value in columns[2:8]):
            raise BuildError(f"{context}: invalid SuperDAT metadata")
        patches = parse_patches(columns[-1], context) if len(columns) in (3, 9) else ()
        if int(columns[0], 16) == crc:
            # The original DAT repeats one CRC with the same patch and a
            # different title. Identical duplicates are unambiguous.
            if found is not None and found != patches:
                raise BuildError(f"{context}: conflicting duplicate CRC records")
            found, title = patches, columns[1]
    return found or (), title


def form_memory_map(info: RomInfo, rom_size: int, rom_offset: int) -> bytes:
    """Emit 256 banks x eight 8 KiB regions, followed by SRAM mask and ROM base."""
    base = 0x08000000 + rom_offset
    entries = []
    for bank in range(256):
        low_bank = bank & 0x7F
        for region in range(8):
            address = (bank << 16) | (region << 13)
            kind = "ROM"
            if bank == 0x7E:
                kind = "LRAM"
            elif bank == 0x7F:
                kind = "HRAM"
            elif low_bank < 0x40:
                if region == 0:
                    kind = "LRAM"
                elif region in (1, 2):
                    kind = "IO"
                elif region == 3:
                    kind = "SRAM" if low_bank >= 0x30 else "NOP"
            elif 0x70 <= bank <= 0x7D and region < 4:
                kind = "SRAM"
            elif info.mapping == "LoROM" and bank < 0x70 and region < 4:
                kind = "NOP"
            if kind == "ROM":
                if info.mapping == "LoROM":
                    translated = base + (address & 0x7FFF) + ((address >> 1) & ((rom_size - 1) & ~0x7FFF))
                else:
                    translated = base + (address & 0xFFFF) + (address & ((rom_size - 1) & ~0xFFFF))
            elif kind == "LRAM":
                translated = 0x02000000 | (address & 0xFFFF)
            elif kind == "HRAM":
                translated = 0x02010000 | (address & 0xFFFF)
            elif kind == "IO":
                translated = 0x80000000 | (address & 0xFFFF)
            elif kind == "SRAM":
                translated = 0x80006000 + (address & 0x1FFF)
            else:
                translated = 0
            entries.append((translated - address) & 0xFFFFFFFF)
    entries.extend((max(info.sram_bytes, 1) - 1, base))
    return struct.pack("<2050I", *entries)


def build_image(core: bytes, raw_rom: bytes, database: str | None = None) -> BuildResult:
    map_offset = validate_core(core)
    rom, headered = normalize_rom(raw_rom)
    info = inspect_rom(rom)
    crc = zlib.crc32(rom)
    patches, title = database_patches(database, crc)
    patched = bytearray(rom)
    written = {}
    for offset, payload in patches:
        if offset > len(rom) or len(payload) > len(rom) - offset:
            raise BuildError("matched DAT patch lies outside this ROM")
        for position, value in enumerate(payload, offset):
            if position in written and written[position] != value:
                raise BuildError("matched DAT patches write conflicting bytes")
            written[position] = value
        patched[offset:offset + len(payload)] = payload
    # Speed patches must not change the mapper, save size, or cartridge type.
    header = info.header_offset
    if patched[header + 21:header + 25] != rom[header + 21:header + 25]:
        raise BuildError("DAT patch changes cartridge mapping, ROM size, or save RAM")
    # Original builder rounds the core to the *next* 4 KiB boundary, then
    # to 64 KiB, even when already aligned. Preserve that exact convention.
    core_aligned = ((len(core) + 4096) // 4096) * 4096
    rom_offset = ((core_aligned + 65535) // 65536) * 65536
    image = bytearray(core)
    memory_map = form_memory_map(info, len(rom), rom_offset)
    if len(memory_map) != MAP_BYTES:
        raise BuildError("internal memory-map length mismatch")
    image[map_offset:map_offset + MAP_BYTES] = memory_map
    image.extend(bytes(rom_offset - len(image)))
    image.extend(patched)
    if len(image) > 32 * 1024 * 1024 or image[rom_offset:] != patched:
        raise BuildError("internal GBA image layout mismatch")
    return BuildResult(bytes(image), crc, headered, info.mapping, rom_offset, len(patches), title)


def read_bounded(path: Path, limit: int, label: str) -> bytes:
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    if len(data) > limit:
        raise BuildError(f"{label} exceeds the supported size limit")
    return data


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path, help="your own ordinary .sfc or .smc dump")
    parser.add_argument("--core", required=True, type=Path, help="official v0.26 snezzi.gba")
    parser.add_argument("--database", type=Path, help="optional snezzi.dat or SNESAdvance SuperDAT")
    parser.add_argument("-o", "--output", type=Path, help="new .gba file; defaults to input name with .gba suffix")
    args = parser.parse_args(argv)
    output = args.output or args.rom.with_suffix(".gba")
    try:
        if args.rom.suffix.lower() not in (".sfc", ".smc") or output.suffix.lower() != ".gba":
            raise BuildError("input must be .sfc/.smc and output must be .gba")
        core = read_bounded(args.core, 2 * 1024 * 1024, "core")
        rom = read_bounded(args.rom, MAX_ROM_SIZE + 512, "ROM")
        database = (read_bounded(args.database, MAX_DATABASE_SIZE, "DAT").decode("latin1")
                    if args.database else None)
        result = build_image(core, rom, database)
        # Exclusive creation protects inputs and existing outputs, including
        # symlinks. All validation completes before the output is opened.
        created = False
        try:
            with output.open("xb") as stream:
                created = True
                stream.write(result.image)
                stream.flush()
                os.fsync(stream.fileno())
        except OSError:
            if created:
                output.unlink(missing_ok=True)
            raise
        print(f"Created {output}: {len(result.image)} bytes; {result.mapping}; CRC32 {result.crc32:08X}; "
              f"{result.patch_count} patches; copier header {'removed' if result.copier_header_removed else 'absent'}")
        print(f"SHA256 {hashlib.sha256(result.image).hexdigest()}")
        print("Launch as a clean GBA game. Use 64 KiB SRAM saving; SNES compatibility/speed/audio remain limited.")
        return 0
    except (OSError, BuildError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
