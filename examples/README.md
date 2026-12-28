# From a test signal to eight lights

Follow the snare across the lamps. Watch the bass alternate between the center and the edges. This example runs the game’s analyzer in memory and prints two bars of virtual lighting. It requires only a C++17 compiler. It plays no audio and sends no fixture commands.

Run from the repository root on macOS or Linux.

```sh
mkdir -p build
c++ -std=c++17 -O2 -I Source/IslandCore examples/cues.cpp -o build/cues
build/cues
```

Each row samples eight lights 40 ms after a test event. A `#` means the level exceeds 50%, a `+` means it exceeds 5% up to 50%, and a `.` marks everything dimmer. Here is the output with Apple Clang 17 on Apple silicon.

```text
seconds   bass       snare
4.165     ........   ...+#+..
4.790     ...##...   ........
5.165     ........   ....+#+.
5.790     #......#   ........
6.165     ........   .....+#+
6.790     ...##...   ........
7.165     ........   ......+#
7.790     #......#   ........
```

## Try a change

In [cues.cpp](cues.cpp), set the last argument of `cues.Read` to `true` and rebuild. That selects the game's reduced-flashing envelope. Notice the lower peak and the longer fade.

The test supplies 32 seconds of mono samples at 44.1 kHz and a known beat grid. [BoothArc](../Source/IslandCore/BoothArc.h) estimates the track structure. [BoothPattern](../Source/IslandCore/BoothPattern.h) detects individual attacks. [BoothAccents](../Source/IslandCore/BoothAccents.h) converts those events into light levels at a given playback position.

This demonstrates the software path only. Physical fixture timing still needs a venue test.
