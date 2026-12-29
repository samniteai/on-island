# Contributing to On Island

Start with the [code tour](README.md#follow-a-track-through-the-game) or trace a synthetic beat through the [lighting example](examples/README.md). For a security concern, follow the [private reporting guidance](SECURITY.md).

## Make a focused change

- Follow the [formatting rules](.clang-format) and keep formatting changes separate from behavior changes. Leave the generated headers last in the include list. Preserve the inference tables between the `NET BEGIN` and `NET END` markers unless you intend to update the model.
- For lighting changes, describe which event should move or change brightness. If you change the expected output, update the example and explain why.
- For importer changes, add a case to [the Mac tests](tests/run.py) using temporary folders, synthetic metadata and silent audio. Keep real music, library exports and personal paths out of the patch.

## Check your work

Run the checks from the repository root with Python 3.7 or newer and a C++17 compiler. The macOS importer tests also require the Xcode Command Line Tools with C++20 support.

```sh
python3 -IBu tests/check.py
```

On Linux, this checks the lighting example and lamp behavior. On macOS, it also runs the importer tests. Neither path builds the full Unreal game or exercises a physical lighting rig.

## Open a pull request

Describe the behavior before and after the change. List the platform, compiler and checks you ran, and call out anything you couldn’t test. Include a short output excerpt when it makes the difference easier to see.

Review the [noncommercial license](LICENSE.md) before sharing changes. Only include material you have permission to distribute.
