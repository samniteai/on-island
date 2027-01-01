"""Run the portable lighting checks and the native importer tests where available."""

import difflib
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
            os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-Wall", "-Wextra", *strict, "-pthread",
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


def main():
    with tempfile.TemporaryDirectory(prefix="island-check-") as tmp:
        build = Path(tmp)
        check_example(compile_and_run(ROOT / "examples" / "cues.cpp", build))
        compile_and_run(ROOT / "tests" / "accents.cpp", build)
        print("PASS playback, reduced flashing and snare movement")
        compile_and_run(ROOT / "tests" / "console_dsp.cpp", build)
        print("PASS manual DJ console DSP, Key Lock, Color/Beat FX, cue buffer and settings")

    if sys.platform == "darwin":
        subprocess.run([sys.executable, "-IBu", ROOT / "tests" / "run.py"], check=True)
    else:
        print("SKIP the importer requires macOS")


if __name__ == "__main__":
    main()
