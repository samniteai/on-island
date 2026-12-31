<div align="center">

<img src="docs/icon.png" width="140" alt="On Island app icon, a pixel-art island on a yellow-green tile">

# On Island

A first-person DJ simulator whose lights and crowd follow your mix.

[![Version 0.2.9](https://img.shields.io/badge/version-0.2.9-blue)](CHANGELOG.md)
[![License: PolyForm Noncommercial 1.0.0](https://img.shields.io/badge/license-PolyForm%20Noncommercial%201.0.0-lightgrey)](LICENSE.md)

</div>

Load a track, step behind the decks in one of seven rooms and watch the lights play the bass line. The game analyzes music you supply. It doesn’t generate music.

This repository holds the source of the Mac beta, version 0.2.9: the C++ and Objective-C++ game systems and both sets of trained inference weights. The lighting example runs on macOS and Linux, and the music importer can be tested on macOS. The playable game also needs content that isn’t included here. See [Building in Unreal Engine](#building-in-unreal-engine).

## Contents

- [Quick start](#quick-start)
- [Running the tests](#running-the-tests)
- [How it works](#how-it-works)
- [Your music and files](#your-music-and-files)
- [DJ controllers](#dj-controllers)
- [Building in Unreal Engine](#building-in-unreal-engine)
- [Contributing](#contributing)
- [License](#license)

## Quick start

See the lighting analysis work in a terminal. All you need is a C++17 compiler.

```sh
git clone https://github.com/samniteai/on-island.git
cd on-island
mkdir -p build
c++ -std=c++17 -O2 -I Source/IslandCore examples/cues.cpp -o build/cues
./build/cues
```

The example feeds a synthetic beat through the game’s analyzer. Each group of eight symbols shows the same eight virtual lamps. The bass alternates between the center and the edges while the snare travels to the right.

```text
seconds   bass       snare
4.165     ........   ...+#+..
4.790     ...##...   ........
5.165     ........   ....+#+.
5.790     #......#   ........
```

The [example guide](examples/README.md) explains the brightness scale, shows all eight rows and walks through changing the fade.

## Running the tests

You need Python 3.7 or newer and a C++17 compiler. On macOS, the importer tests also need the Xcode Command Line Tools with C++20 support.

```sh
python3 -IBu tests/check.py
```

This compares the example with its documented output and tests playback speed, reduced flashing, snare movement, loops, beat effects and controller maps. On macOS it also runs the importer against temporary folders, silent audio and synthetic metadata. To run only those, use `python3 -IBu tests/run.py`.

## How it works

A track passes through these parts in order.

| Part | What it does |
| --- | --- |
| [Library](Source/IslandCore/IslandLibrary.mm) | Reads local music folders and rekordbox exports on macOS. |
| [Song](Source/IslandCore/BoothSong.cpp) | Runs the two analysis stages in `FindArc` and `FindPattern`, then reads lighting cues at playback time in `AddAccents`. |
| [Structure](Source/IslandCore/BoothArc.h) | Estimates kick and bass activity over the beat grid and groups beats into sections. |
| [Patterns](Source/IslandCore/BoothPattern.h) | Finds repeating phrases and individual attacks in a mixed track. Both analysis headers carry their weights inline. |
| [Decks](Source/IslandCore/BoothDeck.cpp) | Connects playback, effects, mixing and monitoring. |
| [Controllers](Source/IslandCore/BoothMidi.cpp) | Reads a DJ controller over MIDI. Each model has a map in [controllers](controllers). |
| [Lighting](Source/IslandCore/BoothAccents.h) | Turns detected attacks into levels for eight virtual lamps. [The show controller](Source/IslandCore/BoothFx.cpp) applies cues to the scene. |
| [Crowd](Source/IslandCore/BoothCrowd.cpp) | Coordinates movement, reactions, sight lines and sound. |

```text
Source/IslandCore/   Unreal Engine module: analysis, audio, lights, crowd and menus
controllers/         MIDI maps, one file for each DJ controller
examples/            Lighting example that runs in a terminal
tests/               Portable lighting, loop and effect checks and macOS importer tests
```

## Your music and files

The [music menu](Source/IslandCore/BoothMusic.inl) checks known rekordbox locations at startup. A saved library choice can trigger a fresh scan. Selecting the included track skips that scan and leaves the previous index on disk.

**Find XML** looks for rekordbox exports up to three folders deep in Music, Downloads, Desktop and Documents. It also checks known rekordbox folders, the top of your home folder, the Shared folder, iCloud Drive and connected drives. If the newest export is still in iCloud, it asks macOS to download it. macOS may ask for access. When you reconnect a library, the importer checks for a newer export in the places you’ve already been asked about. You can also select an export or USB drive yourself.

The [importer](Source/IslandCore/IslandLibrary.mm) writes a local index that can contain file paths, track metadata, playlists and cue points. Keep that index and your exports out of bug reports.

## DJ controllers

Plug in a controller before you press start. The club mixes for itself until you touch the controller, then the decks are yours. The game reads its maps from `Content/Data/controllers`, so copy the files from [controllers](controllers) there when you build.

The DDJ-FLX4 map covers the decks, mixer, browser, loops and BEAT FX. Loops snap to the beat: use LOOP IN and OUT, or the pads in BEAT LOOP mode. BEAT FX SELECT steps through echo, reverb, flanger and trans, and the BEAT buttons set their length. Headphone cueing, hot cues and the other pad modes aren’t supported.

## Building in Unreal Engine

The module targets Unreal Engine 5.9 and uses its renderer internals. You need a compatible engine installation, the dependencies in [IslandCore.Build.cs](Source/IslandCore/IslandCore.Build.cs) and your own content.

This source differs from the packaged game in a few places:

- Rooms and guests have different identifiers.
- The snare sample is silent.
- Animation probes, reach measurements and hand positions are stand-ins.
- The development exporter and the app’s terms prompt are left out.

No engine code, maps, meshes, animations, recordings, stems, training examples, installer or signing material is included. The virtual lighting output has not been verified on a physical rig.

## Contributing

Bug reports and focused pull requests are welcome. Start with the [contributing guide](CONTRIBUTING.md), and see the [changelog](CHANGELOG.md) for what changed. Report security concerns privately, as described in the [security policy](SECURITY.md).

## License

The source is available under the [PolyForm Noncommercial License 1.0.0](LICENSE.md). You can study, modify and share it, including both sets of embedded inference weights, for the noncommercial purposes the license allows. Include the license or its official URL and preserve required notices when you share copies or changes.

The license covers the code, examples, tests, documentation and embedded weights in this repository, to the extent the licensor holds those rights. It does not cover the app icon, Mac app, website, music, game assets, branding, Unreal Engine or other third-party materials. The playable beta has separate terms.

rekordbox is a trademark of its owner. On Island is an independent project and is not affiliated with or endorsed by the makers of rekordbox.
