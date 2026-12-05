# Standalone SNES games

Raw SNES `.sfc`/`.smc` files have no built-in loader. A supported standalone
SNES-emulator `.gba` can be launched as GBA software, with substantial emulator
limitations. Do not expect all games, full speed, complete graphics or SNES audio.

## Build a standalone SNES-emulator GBA file

Use Python 3.10+ on a computer, your own SNES dump, and the unmodified normal
**Snezziboy v0.26 `snezzi.gba`** from the original author's
[project files](https://sourceforge.net/projects/snezziboy/files/snezziboy%20%28binaries%2Bsource%29/v0.26/).
Use normal `snezzi.gba`, not the debugger/alternate core. Neither the core nor
SNES games are included in this update. The tool performs no downloads.

From the extracted update folder:

```sh
python3 source/tools/build_snezziboy.py MyGame.sfc --core /path/to/snezzi.gba -o MyGame.gba
```

An optional original `snezzi.dat` or compatible SNESAdvance SuperDAT can supply
exact-CRC speed/handshake patches:

```sh
python3 source/tools/build_snezziboy.py MyGame.smc --core /path/to/snezzi.gba --database /path/to/snezzi.dat -o MyGame.gba
```

The builder normalizes a 512-byte copier header before both CRC and payload
placement, checks mapping/size/patch bounds, and refuses to overwrite an existing
output. An unsupported input produces an error before an output file is opened.
It accepts ordinary power-of-two LoROM 32 KiB–4 MiB or HiROM 64 KiB–4 MiB, no
enhancement chips, and SNES save RAM up to 8 KiB. DAT metadata columns that this
emulator does not implement are not treated as supported settings. It applies
only PATCH data from an exact normalized-ROM CRC match.

Copy the generated `.gba` to the MicroSD, then **WRITE TO NOR CLEAN**. Keep save
selection **AUTO**, which selects 64 KiB cartridge SRAM for this homebrew image;
if a manual override exists, restore AUTO. The menu's manual SRAM choice is
32 KiB; it does not offer a separate 64 KiB SRAM choice. Although the tool limits the SNES game's own
save RAM to 8 KiB, the emulator uses configuration near `0x0E00FFF0`, at the top
of the full 64 KiB cartridge SRAM. Forcing 32 KiB would omit that region.
AUTO does not resize an existing unknown/homebrew save. A pre-existing `.sav`
for this image must already be 64 KiB for the full configuration region to
persist. Back up smaller files before any adjustment; do not discard progress.
Using a fresh distinct ROM basename creates a new 64 KiB blank save, while keeping
the old file untouched. The builder does not modify save files or recover missing
settings/progress. This launch/save guidance is source-based, not a physical
save-persistence test.

## Evidence and limits

Twenty builder tests passed, including the actual official v0.26 core, complete
synthetic payload preservation and every one of the original C builder's 2,050
mapping words for both LoROM/HiROM. These are layout/software checks, not proof
a particular SNES game is playable. Original Snezziboy documents incomplete
HDMA and games below full speed; its APU handshake stubs do not provide a full
SNES audio engine. No game FPS, audio or physical cart behavior was tested here.

Expected official core SHA256:

```text
6bc72b01df7f77ece7e40c05ebcf8e26fd5570031292995b5bfefc772f5da409
```

For dependable Mario Kart Super Circuit, use the original GBA version through
the native clean path; SNES Super Mario Kart would instead be limited by SNES
emulation and is not established as playable by this work.
