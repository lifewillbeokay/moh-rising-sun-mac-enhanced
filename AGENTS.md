# Working on Rising Sun Enhanced

Enhanced is the default Mac app. See the [build guide](docs/BUILD_YOUR_OWN.md)
for setup and the [player guide](docs/Playing.md) for controls.

Maintain the matching decompilation in its own checkout. A local reconstructed
DOL is an optional read-only input.

- Preserve the original gameplay in Classic. Keep experimental gameplay changes
  out of the baseline.
- Keep generated code, translated libraries, game data, screenshots, sound,
  disc paths and virtual cards out of Git. Use `.build/` for local work.
- Run `python3 -m unittest discover -s tests -v` for tool changes. Build and
  run the [boot test](docs/Validation.md) for runtime changes when images are
  available. Document which scenes and inputs were actually exercised.
- Before pushing, inspect the staged diff and run `python3 scripts/check_tree.py`.
  Never upload an app bundle, module, dump or a test directory.

## Reviewing changes

- Keep each decision in one place. Use a table for repeated data and a tagged
  union when only some states carry data. Keep simple two-way switches simple.
- Keep guest layout, bounds and lifetime checks explicit. Compare replay traces
  when changing dispatch order, collision or timing. Preserve named test cases.
- For Python, run `ruff check --select F,B scripts tests` and
  `pyright --pythonversion 3.10 scripts tests`. Type shared inputs and results.
- For C++ and Objective-C++, use clang-tidy's `bugprone-branch-clone`,
  `bugprone-use-after-move` and `readability-function-cognitive-complexity`
  to guide review. Inspect functions over 25 for repeated decisions. Avoid
  suppressions, thin wrappers and compressed formatting to meet a metric.
