#!/usr/bin/env python3
"""Check AIR memory budgets using the symbols in a devkitARM-linked ELF.

Older GBA linker scripts can place .sbss beyond physical EWRAM without
reporting an overflow.  Check the resulting addresses, not just link success.
The stack reserve is a build budget, not a measured worst-case stack usage.
"""

import argparse
import re
import subprocess
import sys


EWRAM_START = 0x02000000
EWRAM_END = 0x02040000
IWRAM_START = 0x03000000
USER_STACK_TOP = 0x03007F00
IRQ_STACK_TOP = 0x03007FA0
ROM_START = 0x08000000
ASSET_START = 0x08100000
STACK_RESERVE = 4096

REQUIRED_SYMBOLS = (
    "__ewram_start", "__eheap_start", "__eheap_end", "__sbss_end__",
    "__iwram_start", "__iheap_start", "__sp_usr", "__sp_irq", "__rom_end__",
)


def parse_nm(text):
    symbols = {}
    for line in text.splitlines():
        match = re.match(r"^([0-9a-fA-F]+)\s+\w\s+(\S+)\s*$", line)
        if match:
            symbols[match.group(2)] = int(match.group(1), 16)
    return symbols


def check_layout(symbols, stack_reserve=STACK_RESERVE):
    missing = [name for name in REQUIRED_SYMBOLS if name not in symbols]
    if missing:
        raise ValueError("missing linker symbols: " + ", ".join(missing))
    if stack_reserve < STACK_RESERVE:
        raise ValueError("user stack reserve must be at least %d bytes" % STACK_RESERVE)
    if symbols["__ewram_start"] != EWRAM_START or symbols["__eheap_end"] != EWRAM_END:
        raise ValueError("unexpected EWRAM memory map")
    ewram_used_end = max(symbols["__eheap_start"], symbols["__sbss_end__"])
    if ewram_used_end > EWRAM_END:
        raise ValueError(
            "EWRAM overflow: static data ends at 0x%08X, %d bytes past 256 KiB"
            % (ewram_used_end, ewram_used_end - EWRAM_END)
        )
    if ewram_used_end < EWRAM_START:
        raise ValueError("invalid EWRAM static data end")
    if symbols["__iwram_start"] != IWRAM_START:
        raise ValueError("unexpected IWRAM memory map")
    user_stack_top = symbols["__sp_usr"]
    irq_stack_top = symbols["__sp_irq"]
    if not IWRAM_START < user_stack_top <= USER_STACK_TOP:
        raise ValueError("user stack overlaps reserved IRQ/BIOS memory")
    if not user_stack_top < irq_stack_top <= IRQ_STACK_TOP:
        raise ValueError("IRQ stack overlaps reserved BIOS memory")
    iwram_used_end = symbols["__iheap_start"]
    if iwram_used_end < IWRAM_START:
        raise ValueError("invalid IWRAM static data end")
    stack_available = user_stack_top - iwram_used_end
    if stack_available < stack_reserve:
        raise ValueError(
            "IWRAM has %d bytes below the user stack top; at least %d required"
            % (stack_available, stack_reserve)
        )
    rom_end = symbols["__rom_end__"]
    if not ROM_START < rom_end <= ASSET_START:
        raise ValueError("kernel ROM data reaches the fixed asset area at 0x08100000")
    return {
        "rom_bytes": rom_end - ROM_START,
        "ewram_static_bytes": ewram_used_end - EWRAM_START,
        "ewram_free_bytes": EWRAM_END - ewram_used_end,
        "iwram_static_bytes": iwram_used_end - IWRAM_START,
        "user_stack_headroom_bytes": stack_available,
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf")
    parser.add_argument("--nm", default="arm-none-eabi-nm")
    parser.add_argument("--stack-reserve", type=int, default=STACK_RESERVE)
    args = parser.parse_args(argv)
    try:
        result = subprocess.run(
            [args.nm, "-n", "--defined-only", args.elf],
            check=True, capture_output=True, text=True,
        )
        layout = check_layout(parse_nm(result.stdout), args.stack_reserve)
    except (OSError, subprocess.CalledProcessError, ValueError) as error:
        print("check_layout: %s" % error, file=sys.stderr)
        return 1
    print(
        "ROM %(rom_bytes)d / 1048576 bytes; "
        "EWRAM static %(ewram_static_bytes)d / 262144 bytes "
        "(%(ewram_free_bytes)d free); IWRAM static %(iwram_static_bytes)d bytes; "
        "user stack headroom %(user_stack_headroom_bytes)d bytes" % layout
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
