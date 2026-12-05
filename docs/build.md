# Build and tests

The C4.2 Beta 1 source base is MIDI R4. The source archive already includes the upstream DSP, fonts, logo, favorites and their provenance. See [credits](../CREDITS.md) and [upstream notices](../upstream/LICENSING.md).

## Linux toolchain

Install the devkitPro `3ds-dev` group, Python 3 with Pillow, makerom and bannertool. The R4 build notes record devkitARM GCC 16.1, makerom at `d52c2b0` and bannertool 1.2.2. Keep generated files out of Git. Adjust `DEVKITPRO` and tool paths if needed.

```sh
make -j4 all cia DEVKITPRO=/opt/devkitpro
make host-test c3-test rtp-test
```

`all` builds the 3DSX. `cia` adds icon and banner packaging to the same ELF. The R4 title ID is `000400000F534D00`. The [R4 checksums](../R4-SHA256SUMS.txt) identify the two archived device artifacts.

The host suite covers DSP, song persistence, the sequencer, MIDI channel ownership and RTP-MIDI interoperability. A console test covers both launch formats, preservation of an existing project, live MIDI recording, and the FBI QR download.
