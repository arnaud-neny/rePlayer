# Third-party notices

## NostalgicPlayer

These players are ports of the C# players in [NostalgicPlayer](https://github.com/neumatho/NostalgicPlayer) by
Thomas Neumann, used under its MIT license. `players/fred_np` and `players/futurecomposer` also contain ports of its
Fred Editor and Future Composer 1.3 module converters.

- `players/actionamics`
- `players/activisionpro`
- `players/artofnoise`
- `players/bendaglish`
- `players/davidwhittaker`
- `players/deltamusic1`
- `players/digmug`
- `players/dss`
- `players/facethemusic`
- `players/fred_np`
- `players/futurecomposer`
- `players/gmc`
- `players/instereo1`
- `players/instereo2`
- `players/musicassembler`
- `players/oktalyzer`
- `players/quadracomposer`
- `players/ronklaren`
- `players/sidmon1`
- `players/sidmon2`
- `players/sonicarranger`
- `players/soundcontrol`
- `players/soundfactory`
- `players/soundfx`
- `players/soundmon`
- `players/synthesis`
- `players/voodoo`

```
MIT License

Copyright (c) 2023 Thomas Neumann

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The auto slide effect in `players/soundfx` (effect 9) comes from NostalgicPlayer, which says its implementation is
based on [Flod](https://www.neoartcr.com/flod.htm) 4.1 by Christian Corti.

## UADE

Most players in nuade are C translations of the 68000 Amiga replay routines shipped by the
[`dragnet` branch](https://gitlab.com/mvtiaine/uade/-/tree/dragnet) of mvtiaine's fork of
[UADE](https://gitlab.com/uade-music-player/uade) (Unix Amiga Delitracker Emulator), which is based on UADE 3.05
(released October 6, 2024) with post-3.05 additions including `FaceTheMusic`, `JochenHippelCOSO`, `NoiseTracker`, and
`Octa-MED-Ss`, or of the replayer code inside the modules themselves. That fork is also used as the reference player
for A/B testing (an exact commit hash is not recorded).

Per UADE's `COPYING`, the UAE emulation code is licensed under the GNU GPL, the `amigasrc/score/` sound core is
licensed under the GNU LGPL, and files under `players/` have their own licenses and copyright holders (most state no
license). Nuade does not vendor or copy UADE's emulator source code.

## Eagleplayer data

These files hold data copied unchanged from the eagleplayers that UADE ships. They are not covered by nuade's MIT
license; the eagleplayers state no license.

- `players/pokeynoise/pn_waves.c`: the waveforms of POKEYNoise V0.25alpha by Achim Härtel.
- `players/davidhanney/dh_data.c`: the waves and tables of the David Hanney player module V1.1 ((c) 1992 David
  Hanney, adapted by Mr.Larmer/Wanted Team & DEFECT).
- `players/majortom/mt_data.c`: the noise waveform and period table of the Major-Tom-Player-Module 1.1 (Major Tom of
  Classified, adapted by marley/INFECT & Eagleeye/DEFECT).
- `players/steveturner/steveturner.c`: the period table, and the player itself, translated from the Steve Turner player
  module V1.3 ("Steve Turner_v4.asm", engine (c) 1989-90 Steve Turner, adapted by Mr.Larmer/Wanted Team; from the game
  Off Road Racer).
- `players/richardjosephrj/richardjosephrj.c`, `rjg_module.c`: the player, translated from the Richard Joseph player module
  V1.1 ("Richard Joseph_v2.asm", (c) 1989-92 Richard Joseph, adapted by Wanted Team) and from the driver code of the
  modules it plays (the sound driver of Cadaver, The Lure of the Temptress and Moonstone, which the Wanted Team
  conversions carry). The tables in `rjg_module.c` hold hashes and operand places of that code, not the code.
- `players/futureplayer/futureplayer.c`: the period table, and the player itself, translated from the Future Player
  replayer module V1.0 ("Future Player_v1.asm", (c) 1988-89 Paul van der Valk, adapted by Wanted Team; Hybris replayer
  (c) 1989 Discovery Software).
