# Working on Rising Sun Classic

Use this repository for the Mac port. Maintain the matching decompilation
in its own checkout. A local reconstructed DOL is an optional read-only input.

- Preserve the original gameplay in Classic. Keep experimental gameplay changes
  out of the baseline.
- Keep generated code, translated libraries, game data, screenshots, sound,
  disc paths and virtual cards out of Git. Use `.build/` for local work.
- Run `python3 -m unittest discover -s tests -v` for tool changes. Build and
  run the [boot test](docs/Validation.md) for runtime changes when images are
  available. Document which scenes and inputs were actually exercised.
- Before pushing, inspect the staged diff and run `python3 scripts/check_tree.py`.
  Never upload an app bundle, module, dump or a test directory.
