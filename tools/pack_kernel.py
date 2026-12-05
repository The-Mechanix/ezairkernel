#!/usr/bin/env python3
"""Package the AIR kernel and the fixed-layout assets shipped at ceab997.

The assets are addressed directly from 0x08100000 in source/ez_define.h, so
they must start exactly 1 MiB after the ROM base.  A successful package is a
build artifact, not evidence that the kernel was tested on cartridge hardware.
"""

import argparse
import hashlib
import struct
import os
from pathlib import Path
import sys
import tempfile
import zlib


ASSET_OFFSET = 0x100000
ASSET_SIZE = 0x1066A0
FIRMWARE_OFFSET = 0x95000
FIRMWARE_SIZE = 0x716A0
FIRMWARE_CRC32 = 0xA6AAFD98
# Exact 156-byte GBA logo checked against the pinned devkitARM gbafix source.
GBA_LOGO_SHA256 = "08a0153cfd6b0ea54b938f7d209933fa849da0d56f5a34c481060c9ff2fad818"


def validate_header(kernel):
    """Reject corrupt code images before replacing an installable package."""
    if len(kernel) < 0xC4:
        raise ValueError("kernel is too short for a GBA header and reset instruction")
    if hashlib.sha256(kernel[4:0xA0]).hexdigest() != GBA_LOGO_SHA256:
        raise ValueError("kernel GBA logo is invalid")
    if kernel[0xB2] != 0x96:
        raise ValueError("kernel GBA fixed header byte is invalid")
    if kernel[0xBD] != (-sum(kernel[0xA0:0xBD]) - 0x19) & 0xFF:
        raise ValueError("kernel GBA header complement is invalid")
    instruction = struct.unpack_from("<I", kernel)[0]
    if instruction >> 24 != 0xEA:
        raise ValueError("kernel reset entry must be an unconditional ARM branch")
    displacement = instruction & 0xFFFFFF
    if displacement & 0x800000:
        displacement -= 0x1000000
    target = 8 + displacement * 4
    if target < 0xC0 or target + 4 > len(kernel):
        raise ValueError("kernel reset branch lies outside executable code")


def read_bounded(path, maximum):
    """Do not consume an arbitrary amount of memory for a mistaken input."""
    with Path(path).open("rb") as stream:
        return stream.read(maximum + 1)


def validate_inputs(kernel, assets):
    if not kernel:
        raise ValueError("kernel is empty")
    if len(kernel) > ASSET_OFFSET:
        raise ValueError(
            "kernel exceeds the 1 MiB code area; packing would overwrite code"
        )
    validate_header(kernel)
    if len(assets) != ASSET_SIZE:
        raise ValueError(
            "image.bin has an unexpected size: expected 0x%X bytes, got 0x%X"
            % (ASSET_SIZE, len(assets))
        )
    firmware_end = FIRMWARE_OFFSET + FIRMWARE_SIZE
    if firmware_end != len(assets):
        raise ValueError("embedded firmware bounds do not match the asset layout")
    actual_crc = zlib.crc32(assets[FIRMWARE_OFFSET:firmware_end]) & 0xFFFFFFFF
    if actual_crc != FIRMWARE_CRC32:
        raise ValueError(
            "embedded FW5 CRC32 mismatch: expected %08X, got %08X"
            % (FIRMWARE_CRC32, actual_crc)
        )


def pack_kernel(kernel_path, assets_path, output_path):
    kernel_path, assets_path, output_path = map(
        Path, (kernel_path, assets_path, output_path)
    )
    for input_path in (kernel_path, assets_path):
        if output_path.resolve() == input_path.resolve() or (
            output_path.exists() and os.path.samefile(output_path, input_path)
        ):
            raise ValueError("output must be different from both input files")

    kernel = read_bounded(kernel_path, ASSET_OFFSET)
    assets = read_bounded(assets_path, ASSET_SIZE)
    validate_inputs(kernel, assets)

    # Validate before touching the destination.  Atomic replacement also leaves
    # a previous successful package intact if a write fails partway through.
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", prefix=output_path.name + ".", suffix=".tmp",
            dir=output_path.parent, delete=False
        ) as stream:
            temporary = Path(stream.name)
            stream.write(kernel)
            stream.write(b"\0" * (ASSET_OFFSET - len(kernel)))
            stream.write(assets)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, output_path)
        temporary = None
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return len(kernel), ASSET_OFFSET + len(assets)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", type=Path, default=Path("ezairkernel.gba"))
    parser.add_argument("--assets", type=Path, default=Path("image.bin"))
    parser.add_argument("--output", type=Path, default=Path("ezairkernel.bin"))
    args = parser.parse_args(argv)
    try:
        code_size, package_size = pack_kernel(args.kernel, args.assets, args.output)
    except (OSError, ValueError) as error:
        print("pack_kernel: %s" % error, file=sys.stderr)
        return 1
    print(
        "%s: %d bytes; kernel %d / %d bytes; embedded FW5 CRC32 %08X"
        % (args.output, package_size, code_size, ASSET_OFFSET, FIRMWARE_CRC32)
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
