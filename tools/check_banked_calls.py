#!/usr/bin/env python3
"""Reject ROM callees in the selected flash routines' linked instruction graph.

These routines can run while a game NOR bank is selected or the flash chip is
busy. All their instruction dependencies must remain in IWRAM. The checker
follows explicit branches and function-valued literal words, including the
Thumb/ARM veneers emitted by the verified devkitARM r53 linker. This is a guard
for these compiled dependencies, not a full proof of arbitrary indirect calls,
physical banking behavior, flash completion, or runtime safety.
"""
import argparse
import re
import subprocess
import sys

IWRAM_START = 0x03000000
IWRAM_END = 0x03008000
BANKED_ROOTS = (
    'GetFileListFromNor', 'my_memcpy', 'my_memcmp', 'SetRompage_MODE',
    'Chip_Reset', 'Read_S98NOR_ID', 'Block_Erase', 'AirProgramGameBlock', 'AirHashNORBlock',
    'WriteFlash_with64word', 'AirEraseGameBlock', 'NorFirstNonblank', 'AirCommitModeBHeader',
    'Save_info_2_NOR', 'Save_sav_info', 'Save_NORgame_info', 'Save_SET_info',
    'Save_NOR_FAT_info',
    # Game launch has already replaced the OS ROM mapping before BIOS reset.
    'SetRompageWithHardReset', 'HardReset', 'RegisterRamReset',
)
# Literal pointers to these register windows are MMIO operands, not calls.
REGISTER_ADDRESSES = {0x08000000, 0x08020000, 0x08040000, 0x09FE0000, 0x09FC0000}
HEADER = re.compile(r'^([0-9a-fA-F]+) <([^>]+)>:$')
TARGET = re.compile(r'\b(b[a-z]*(?:\.[nw])?)\s+([0-9a-fA-F]+)\s+<([^>]+)>')
WORD = re.compile(r'\.word\s+0x([0-9a-fA-F]+)\b')


def parse_disassembly(text):
    functions = {}
    current = None
    for line in text.splitlines():
        match = HEADER.match(line.strip())
        if match:
            current = match.group(2)
            functions[current] = {'address': int(match.group(1), 16), 'lines': []}
        elif current is not None:
            functions[current]['lines'].append(line)
    return functions


def check_banked_calls(text, roots=BANKED_ROOTS):
    functions = parse_disassembly(text)
    missing = set(roots) - set(functions)
    if missing:
        raise ValueError('missing required flash functions: ' + ', '.join(sorted(missing)))
    by_address = {data['address']: name for name, data in functions.items()}
    edges = {name: set() for name in functions}
    for name, data in functions.items():
        for line in data['lines']:
            target = TARGET.search(line)
            if target:
                address = int(target.group(2), 16) & ~1
                symbol = target.group(3).split('+', 1)[0]
                if symbol != name:
                    if symbol in functions:
                        edges[name].add(symbol)
                    elif address in by_address:
                        edges[name].add(by_address[address])
                    else:
                        edges[name].add(symbol)
            word = WORD.search(line)
            if word:
                value = int(word.group(1), 16)
                address = value & ~1
                # Resolve actual linked function pointers, including veneer pools.
                if value not in REGISTER_ADDRESSES and address in by_address:
                    target_name = by_address[address]
                    if target_name != name:
                        edges[name].add(target_name)
    visited = set()
    pending = [(root, [root]) for root in roots]
    while pending:
        name, path = pending.pop()
        if name in visited:
            continue
        visited.add(name)
        if name not in functions:
            raise ValueError('unresolved linked instruction dependency: ' + ' -> '.join(path))
        address = functions[name]['address']
        if not IWRAM_START <= address < IWRAM_END:
            raise ValueError('ROM/non-IWRAM instruction dependency: %s at 0x%08x' %
                             (' -> '.join(path), address))
        pending.extend((callee, path + [callee]) for callee in sorted(edges[name]))
    return {'roots': len(roots), 'iwram_functions_checked': len(visited)}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--objdump', default='arm-none-eabi-objdump')
    args = parser.parse_args(argv)
    try:
        # r53 objdump retains a wrong ARM/Thumb mode across .crt0 -> .iwram
        # in a whole-file dump. Separate section invocations preserve mappings.
        sections = []
        for section in ('.iwram', '.text'):
            result = subprocess.run([args.objdump, '-d', '--no-show-raw-insn',
                                     '-j', section, args.elf],
                                    check=True, capture_output=True, text=True)
            sections.append(result.stdout)
        checked = check_banked_calls('\n'.join(sections))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print('check_banked_calls: %s' % error, file=sys.stderr)
        return 1
    print('Banked flash instruction dependencies: %(roots)d roots / '
          '%(iwram_functions_checked)d linked IWRAM functions; no ROM callees' % checked)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
