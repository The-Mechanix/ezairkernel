#!/usr/bin/env python3
"""Rebuild the AIR A06 artwork using only the pinned vendor image and kernel font."""
import argparse
from array import array
from hashlib import sha256
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
ORIGINAL_SHA = 'a97a46124faf5a73dda597c1d047ac1b1e020fee22b6431d1d8ce326a778c101'
FPGA_SHA = 'f2416cacb492792bb2c56a7df864b88c7b2f0069c83cda7eea6c74cd00037f67'
FONT = bytes(int(v, 16) for v in re.findall(rb'0x([a-fA-F0-9]{2})\b', (ROOT/'source/asc126.h').read_bytes()))
COLORS = dict((key, int(value,16)) for key,value in re.findall(
    r'#define AIR_UI_(\w+)\s+(0x[0-9a-fA-F]+)', (ROOT/'source/air_theme.h').read_text()))
BG, PANEL, TEXT, MUTED, ACCENT, FOCUS = (COLORS[k] for k in ('BG','PANEL','TEXT','MUTED','ACCENT','FOCUS'))
INK = 0x1084
LINE = 0x3DCD
SHELL = 0x633A


class Canvas:
    def __init__(self, width, height, color):
        self.width, self.height = width, height
        self.pixels = array('H', [color]) * (width * height)

    def rect(self, x, y, w, h, color):
        assert 0 <= x <= x+w <= self.width and 0 <= y <= y+h <= self.height
        run = array('H', [color]) * w
        for row in range(y, y+h):
            start = row*self.width+x
            self.pixels[start:start+w] = run

    def text(self, x, y, label, color, scale=1):
        for c in label:
            for row in range(12):
                bits = FONT[ord(c)*12+row]
                for col in range(6):
                    if bits & (128 >> col):
                        self.rect(x+col*scale, y+row*scale, scale, scale, color)
            x += 6*scale

    def bytes(self):
        pixels = self.pixels[:]
        if sys.byteorder == 'big':
            pixels.byteswap()
        return pixels.tobytes()


def splash():
    page = Canvas(240,160,SHELL)
    page.rect(0,0,240,5,INK)
    page.rect(0,5,240,2,FOCUS)
    # The loader writes SD mount status into the top-left of the light shell.
    for y in range(14,48,5):
        page.rect(193,y,47,2,LINE)
    page.rect(12,53,216,85,INK)
    page.rect(14,55,212,81,BG)
    page.rect(14,55,212,2,ACCENT)
    page.text(28,69,'EZ-FLASH',MUTED)
    # Geometric wordmark with the A crossbar, I stem and R counter clear at 1x.
    for x,y,w,h in ((28,90,5,30),(33,85,15,5),(48,90,5,30),(33,100,15,5),
                    (60,85,15,5),(65,90,5,25),(60,115,15,5),
                    (82,85,5,35),(87,85,15,5),(102,90,5,10),(87,100,15,5),
                    (95,105,5,5),(100,110,5,5),(105,115,5,5)):
        page.rect(x,y,w,h,TEXT)
    # D-pad, lowered Select/Start slots and a diagonal pair of buttons.
    # Each side has an eight-pixel gap to the Select/Start group. The left
    # edge also sits eight pixels beyond the AIR wordmark.
    page.rect(127,91,9,27,PANEL); page.rect(118,100,27,9,PANEL)
    page.rect(130,94,3,21,MUTED); page.rect(121,103,21,3,MUTED)
    for x in (153,166):
        page.rect(x,121,8,2,LINE)
    for x,y in ((182,103),(198,95)):
        page.rect(x+2,y,8,12,FOCUS); page.rect(x,y+2,12,8,FOCUS)
        page.rect(x+3,y+2,6,2,ACCENT)
    page.rect(0,151,240,2,LINE)
    return page


def page_art(active):
    page = Canvas(240,160,BG)
    page.rect(0,0,240,18,INK)
    page.rect(0,18,240,1,LINE)
    tabs = ((0,29,'NOR'),(30,26,'SD'),(57,32,'SET'),(90,23,'?'))
    for i,(x,w,label) in enumerate(tabs):
        if i == active:
            page.rect(x,1,w,16,SHELL)
            page.rect(x,17,w,2,FOCUS)
        page.text(x+(w-6*len(label))//2,3,label,INK if i==active else MUTED)
    if active < 2:
        for y in range(33,160,14):
            page.rect(2,y,236,1,PANEL)
    elif active == 2:
        for i in range(5):
            page.rect(0,47+i*17,240,1,PANEL)
        page.rect(7,132,226,1,LINE)
    return page


def icon(kind):
    icon = Canvas(16,14,TEXT)  # same transparency key as DrawPic
    if kind == 'folder':
        icon.rect(1,3,7,2,SHELL); icon.rect(1,5,14,7,SHELL)
        icon.rect(2,7,12,4,LINE)
    elif kind == 'other':
        icon.rect(4,1,8,12,SHELL)
        for y in (4,6,8): icon.rect(6,y,4,1,LINE)
    elif kind == 'nor':
        icon.rect(3,3,10,8,LINE); icon.rect(5,4,6,6,MUTED)
        for x in (4,7,10):
            icon.rect(x,1,2,2,SHELL); icon.rect(x,11,2,2,SHELL)
    else:
        icon.rect(2,2,12,10,SHELL); icon.rect(3,3,10,6,LINE)
        if kind == 'nes':
            for x in (9,11): icon.rect(x,3,1,6,MUTED)
        if kind == 'gba': icon.rect(4,5,7,2,MUTED)
        if kind == 'gb': icon.rect(5,4,6,4,MUTED)
        icon.rect(5,11,6,2,MUTED)
    return icon


def thumbnail():
    page = Canvas(120,80,PANEL)
    page.rect(1,1,118,78,INK)
    page.rect(4,4,112,72,BG)
    # Outline of an empty cartridge socket.
    page.rect(47,17,26,24,LINE); page.rect(49,19,22,20,BG)
    page.rect(52,22,16,8,LINE); page.rect(55,37,10,2,MUTED)
    page.text(30,50,'NO PREVIEW',MUTED)
    return page


def menu():
    page = Canvas(128,110,INK)
    page.rect(1,1,126,108,LINE); page.rect(2,2,124,106,BG)
    page.rect(2,2,124,2,ACCENT)
    page.rect(3,89,122,1,PANEL)
    return page


def replacements():
    yield 0x4c90, splash().bytes()
    for i in range(4): yield 0x17890 + i*0x12c00, page_art(i).bytes()
    yield 0x88090, thumbnail().bytes()
    for i,kind in enumerate(('gba','folder','other','nes','gb','nor')):
        yield 0x8cb90 + i*0x1c0, icon(kind).bytes()
    yield 0x8d610, menu().bytes()
    for offset,color in ((0,TEXT),(2,FOCUS),(4,FOCUS),(12,LINE),(14,ACCENT),
                         (16,0x4716),(18,ACCENT),(20,FOCUS)):
        yield 0x94410+offset, struct.pack('<H',color)


def build(original):
    if sha256(original).hexdigest() != ORIGINAL_SHA:
        raise ValueError('AIR vendor image.bin hash differs from the pinned original')
    out = bytearray(original)
    end = 0
    for start,data in replacements():
        if start < end or start+len(data) > 0x94426:
            raise ValueError('Artwork falls outside its assigned layout')
        out[start:start+len(data)] = data
        end = start+len(data)
    if sha256(out[0x95000:]).hexdigest() != FPGA_SHA:
        raise ValueError('Embedded firmware verification failed')
    return bytes(out)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('original',type=Path)
    parser.add_argument('output',type=Path)
    args=parser.parse_args()
    if args.original.resolve()==args.output.resolve():
        parser.error('choose a separate output file')
    args.output.write_bytes(build(args.original.read_bytes()))
