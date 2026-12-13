# Märmel

<img width="1032" height="505" alt="Image" src="https://github.com/user-attachments/assets/c4e4c3a6-0b7d-49eb-8e89-03f09a1a9fce" />

Märmel is a compact sample player for SFZ instruments, combined with a fixed sound structure inspired by simple analog synthesizers. But does the world really need another sampler?

Well, I needed one! There are samplers that can do almost anything, with disk streaming, scripting and endless modulation options. And there are very simple samplers that just play back a few samples, but are rarely designed with live use in a classic keyboard setup in mind.

I wanted something in between: a flexible sampler for short multisamples that I can operate with just a few moves in dim stage light. All controls on one scalable screen, from a small laptop display to a large studio monitor, with fixed modulation routings you can find right away. No modulation matrix, no text files just to make velocity affect the filter, and no user interface I'd have to script myself first. But velocity splits, layers, round robins and keyswitches from the SFZ file should still work.

And that's exactly where Märmel shines: short multisamples, some of them smaller than 1 MB, really come alive through filter, drive, variable sample start and modulation - via velocity, mod wheel and aftertouch. And if you're into chip music or classic video game sounds, KeyShift and Lo-Fi let you bend even high-quality samples in that direction.

More than 150 of my favorite instruments are available as a separate download on the [Releases page](../../releases). You're free to use them in commercial productions, too. Unzip them into any folder, open Märmel in your DAW and select that folder with the PATH button - and you're ready to play.

My personal use case: in the studio, I play a sound that I want to use live. I sample a handful of notes, loop and map them with my usual tools, and copy the result to my stage computer. Done.

Märmel is lean by design:

- small downloads for macOS (10.11 and later), Windows (10 and later) and Linux (x86_64, e.g. Ubuntu 22.04 or newer) - see the [Releases page](../../releases)
- signed binaries for macOS (notarized) and Windows
- low CPU usage, all samples in RAM
- value ranges and modulation depths tuned for live playing
- instruments in a simple folder structure that you organize however you like
- an open format (SFZ) - you always have access to every single sample
- supports uncompressed WAV and AIFF files
- no copy protection, no ads, no installation managers, no "call home" and certainly no collecting of personal data

The first routines for this project were written more than 20 years ago on a classic Mac. Since then, I've given up on it several times and started over, because platforms and standards kept changing. Only with Claude (Anthropic) did I clean up the old code, fix lots of bugs and finally finish Märmel - as open source with readable code. On my own, I wouldn't be there yet.

There are surely a thousand things Märmel can't do. But this one thing, I think, it does really well.

So, with that: Welcome to Märmel!


  


Technical overview of the source code (in German): see `inhalt.md`.


## Feedback and contributing

Märmel is a one-person project, developed in my spare time. Bug reports, feedback and ideas are very welcome - please use the issue templates on GitHub, and be patient: answers may take a while. Before contributing code, please read `CONTRIBUTING.md`.

How to build Märmel and run the tests: see `BUILDING.md`.


## License

Märmel - SFZ Sample Player
Copyright (C) 2026 Björn Bojahr - https://www.bjoernbojahr.de/

Licensed under the GNU Affero General Public License, version 3 or later (AGPL-3.0-or-later),
with additional terms under section 7 (attribution and name) - see `NOTICE.md` and `LICENSE`.

EXS24 and Logic are trademarks of Apple Inc. Märmel is not affiliated with Apple.

The factory sounds are licensed under CC BY-SA 4.0. This license applies only to redistributing the sample files themselves. As the licensor, I additionally grant everyone permission to use the sounds - with or without Märmel - to create their own music, songs and commercial audio productions without any restrictions. Such works are not subject to CC BY-SA 4.0.

