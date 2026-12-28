# On Island

[Run the lighting example](examples/README.md) · [Noncommercial license](LICENSE.md)

A first-person DJ simulator with seven rooms. Load a track, step behind the decks and watch the room respond to your mix.

This repository contains the game’s C++ and Objective-C++ systems, including both sets of trained inference weights. The analysis reads the music you supply. It estimates musical events and drives lights and crowd behavior. It doesn’t generate music.

## Try the lights in a terminal

You can run this part without Unreal, a music library or a lighting desk. With a C++17 compiler, run these commands from the repository root.

```sh
mkdir -p build
c++ -std=c++17 -O2 -I Source/IslandCore examples/cues.cpp -o build/cues
./build/cues
```

The example sends a synthetic signal through the game’s analysis code. Each column represents a virtual lamp. Watch the low hits move from the center to the outside while the snare moves across the bank.

```text
seconds   bass       snare
4.165     ........   ...+#+..
4.790     ...##...   ........
5.165     ........   ....+#+.
5.790     #......#   ........
```

[Read the example](examples/README.md) to change the fade or trace one event from samples to light levels.

## Explore the game

| Start here | What it does |
| --- | --- |
| [Song structure](Source/IslandCore/BoothArc.h) | Estimates kick and bass activity over the beat grid and groups beats into sections. |
| [Pattern recognition](Source/IslandCore/BoothPattern.h) | Finds repeating phrases and attacks in a mixed track. Both analysis headers carry their weights inline. |
| [Lighting](Source/IslandCore/BoothAccents.h) | Turns detected attacks into levels for eight virtual lamps. [The show controller](Source/IslandCore/BoothFx.cpp) applies cues to the scene. |
| [Decks](Source/IslandCore/BoothDeck.cpp) | Connects playback, effects, mixing and monitoring. |
| [Crowd](Source/IslandCore/BoothCrowd.cpp) | Coordinates movement, reactions, sight lines and sound. |
| [Library](Source/IslandCore/IslandLibrary.mm) | Reads local music folders and rekordbox exports on macOS. |

## What runs here

The example is self-contained. To test the Mac importer with temporary folders, silent audio and synthetic metadata, install the Xcode command line tools and Python 3, then run `python3 -IBu tests/run.py`.

The remaining files are a source snapshot adapted from the Mac beta, not a complete playable project. The gameplay module targets Unreal Engine 5.9 and references its renderer internals. To integrate it you’ll need a compatible engine installation, the dependencies in [IslandCore.Build.cs](Source/IslandCore/IslandCore.Build.cs) and your own content. Room and guest identifiers have been changed. The sampled snare slot is silent, animation probes and hand positions use stand-ins, and the development exporter is disabled.

No engine code, maps, meshes, animations, recordings, stems, training examples, installer or signing material is included. Virtual lighting output has not been verified on a physical rig.

## Noncommercial reuse

You can study, modify and share the source and both sets of embedded inference weights for purposes allowed by the [PolyForm Noncommercial License 1.0.0](LICENSE.md). For example, try mapping the bass hits to your own visualizer for a hobby project. Include the license or its official URL and preserve required notices when sharing copies or changes.

This grant covers the code, examples, tests, documentation and embedded weights in this source branch to the extent the licensor holds those rights. It does not cover the Mac app, website, music, game assets, branding, Unreal Engine or other third-party materials. The playable beta has separate terms.
