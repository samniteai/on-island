# On Island

[Lighting example](examples/README.md) · [Contributing](CONTRIBUTING.md) · [Security](SECURITY.md) · [Noncommercial license](LICENSE.md)

On Island is a first-person DJ simulator with seven rooms. Load a track, step behind the decks and watch the lights and crowd respond to your mix. The game analyzes music you supply. It doesn’t generate music.

This **source snapshot of the Mac beta** matches version 0.2.9, apart from the substitutions listed under [Integrating the gameplay module](#integrating-the-gameplay-module). It includes the C++ and Objective-C++ game systems and both sets of trained inference weights. You can run the lighting example on macOS or Linux and test the music importer on macOS. The playable game requires additional content outside this repository.

## Try the lights in a terminal

With a C++17 compiler, run these commands from the repository root. You won’t need Unreal Engine, a music library or a lighting desk.

```sh
mkdir -p build
c++ -std=c++17 -O2 -I Source/IslandCore examples/cues.cpp -o build/cues
./build/cues
```

The example feeds a synthetic beat through the game’s analyzer. Each group of eight symbols shows the same eight virtual lamps. Watch the bass alternate between the center and the edges as the snare travels to the right.

```text
seconds   bass       snare
4.165     ........   ...+#+..
4.790     ...##...   ........
5.165     ........   ....+#+.
5.790     #......#   ........
```

The [example guide](examples/README.md) explains the brightness scale, shows all eight rows and walks through changing the fade.

## Run the checks

With Python 3.7 or newer and a C++17 compiler, run the following from the repository root. On macOS, the importer tests also require Xcode Command Line Tools with C++20 support.

```sh
python3 -IBu tests/check.py
```

The checks compare all eight rows with the example and test playback speed, reduced flashing and snare movement. On macOS they also exercise the importer with temporary folders, silent audio and synthetic metadata. To run just the Mac importer tests, use `python3 -IBu tests/run.py`.

## Follow a track through the game

| Start here | What it does |
| --- | --- |
| [Library](Source/IslandCore/IslandLibrary.mm) | Reads local music folders and rekordbox exports on macOS. |
| [Song](Source/IslandCore/BoothSong.cpp) | Runs the two analysis stages in `FindArc` and `FindPattern`, then reads lighting cues at playback time in `AddAccents`. |
| [Structure](Source/IslandCore/BoothArc.h) | Estimates kick and bass activity over the beat grid and groups beats into sections. |
| [Patterns](Source/IslandCore/BoothPattern.h) | Finds repeating phrases and individual attacks in a mixed track. Both analysis headers carry their weights inline. |
| [Decks](Source/IslandCore/BoothDeck.cpp) | Connects playback, effects, mixing and monitoring. |
| [Lighting](Source/IslandCore/BoothAccents.h) | Turns detected attacks into levels for eight virtual lamps. [The show controller](Source/IslandCore/BoothFx.cpp) applies cues to the scene. |
| [Crowd](Source/IslandCore/BoothCrowd.cpp) | Coordinates movement, reactions, sight lines and sound. |

## How the Mac importer uses files

The [music menu](Source/IslandCore/BoothMusic.inl) checks known rekordbox locations at startup. A saved library choice can trigger a fresh scan. Selecting the included track skips that scan and leaves the previous index on disk.

**Find XML** looks for rekordbox exports up to three folders deep in Music, Downloads, Desktop and Documents. It also checks known rekordbox folders, the top of your home folder, the Shared folder, iCloud Drive and connected drives. If the newest export is still in iCloud, it asks macOS to download it. macOS may ask for access. When you reconnect a library, the importer checks for a newer export in the places you’ve already been asked about.

You can also select an export or USB drive yourself. The [importer](Source/IslandCore/IslandLibrary.mm) writes a local index that can contain file paths, track metadata, playlists and cue points. Keep that index and your exports out of bug reports.

## Integrating the gameplay module

The module targets Unreal Engine 5.9 and uses its renderer internals. Integration requires a compatible engine installation, the dependencies in [IslandCore.Build.cs](Source/IslandCore/IslandCore.Build.cs) and your own content.

The snapshot uses different room and guest identifiers, a silent snare sample and stand-ins for animation probes, reach measurements and hand positions. The development exporter and the packaged app’s terms prompt are left out.

No engine code, maps, meshes, animations, recordings, stems, training examples, installer or signing material is included. Virtual lighting output has not been verified on a physical rig.

## Noncommercial reuse

You can study, modify and share the source and both sets of embedded inference weights for purposes allowed by the [PolyForm Noncommercial License 1.0.0](LICENSE.md). For example, try mapping the bass hits to your own visualizer for a hobby project. Include the license or its official URL and preserve required notices when sharing copies or changes.

This grant covers the code, examples, tests, documentation and embedded weights in this source branch to the extent the licensor holds those rights. It does not cover the Mac app, website, music, game assets, branding, Unreal Engine or other third-party materials. The playable beta has separate terms.
