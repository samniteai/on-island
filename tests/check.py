"""Run the portable lighting checks and the native importer tests where available."""

import difflib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def compile_and_run(source, build):
    executable = build / source.stem
    # GCC reports false array-bounds errors inside std::vector at -O2, so only
    # Clang treats warnings as errors.
    strict = ["-Werror"] if sys.platform == "darwin" else []
    subprocess.run(
        [
            os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-Wall", "-Wextra", *strict,
            "-I", ROOT / "Source" / "IslandCore", source, "-o", executable,
        ],
        check=True,
    )
    return subprocess.check_output([executable], text=True, timeout=30)


def check_example(actual):
    # Keep the eight expected rows in one place, right next to the instructions.
    guide = (ROOT / "examples" / "README.md").read_text(encoding="utf-8")
    block = re.search(r"^`{3}text\n(seconds +bass +snare\n(?:[^\n]+\n){8})`{3}$", guide, re.MULTILINE)
    if not block:
        raise SystemExit("Expected the example guide to show eight rows of virtual lamp output.")
    expected = block.group(1)
    if actual != expected:
        diff = difflib.unified_diff(
            expected.splitlines(True), actual.splitlines(True), "examples/README.md", "cues"
        )
        raise SystemExit("".join(diff))
    print("PASS all eight lighting rows match the example guide")


def check_controllers():
    """Every control in a map must be one the game knows, and no two may share a MIDI code."""
    source = (ROOT / "Source" / "IslandCore" / "BoothMidi.cpp").read_text(encoding="utf-8")
    turns = re.search(r"Turns = \{([^}]*)\}", source).group(1)
    known = set(re.findall(r'Do == "(\w+)"', source)) | set(re.findall(r'"(\w+)"', turns))
    for file in sorted((ROOT / "controllers").glob("*.json")):
        layout = json.loads(file.read_text(encoding="utf-8"))
        assert layout["name"] and layout["match"], f"{file.name} needs a name and a match"
        codes = []
        for control in layout["controls"]:
            assert control["do"] in known, f"{file.name}: the game has no control called {control['do']}"
            assert control["do"] != "loop" or control["beats"] > 0, f"{file.name}: a loop needs its beats"
            codes += [tuple(control[key]) for key in ("midi", "fine") if key in control]
        assert all(0x80 <= status <= 0xEF and 0 <= number <= 127 for status, number in codes), file.name
        assert len(codes) == len(set(codes)), f"{file.name} uses a MIDI code twice"
        print(f"PASS {file.name}, {len(codes)} MIDI codes")


def main():
    with tempfile.TemporaryDirectory(prefix="island-check-") as tmp:
        build = Path(tmp)
        check_example(compile_and_run(ROOT / "examples" / "cues.cpp", build))
        compile_and_run(ROOT / "tests" / "accents.cpp", build)
        print("PASS playback, reduced flashing and snare movement")
        compile_and_run(ROOT / "tests" / "loops.cpp", build)
        print("PASS loop length, beat snapping and the picture's clock")
        compile_and_run(ROOT / "tests" / "fx.cpp", build)
        print("PASS echo timing, tails, chops and level of the beat effects")
    check_controllers()

    if sys.platform == "darwin":
        subprocess.run([sys.executable, "-IBu", ROOT / "tests" / "run.py"], check=True)
    else:
        print("SKIP the importer requires macOS")


if __name__ == "__main__":
    main()
