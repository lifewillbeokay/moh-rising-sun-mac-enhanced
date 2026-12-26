# Checking gameplay across aspect ratios and builds

Build Enhanced and [register trusted local checkpoints](Performance.md#build-a-local-library).
The runner starts a fresh muted, offscreen smoke session for every case and aspect.
Set both disc variables as in [Validation](Validation.md). Choose your own local
case names or omit them to run the entire library.

```sh
python3 scripts/campaign.py --all-missions --updates 151
python3 scripts/campaign.py midnight --aspects 16:9 --updates 151 --seed 413
python3 scripts/campaign.py midnight --aspects 16:9 --updates 151 --seed 413 --compare .build/campaign-EXAMPLE/report.json
```

The first command requires coverage of all nine missions. It compares 4:3,
16:9 and 21:9 with the same inputs at each logical update. Add 16:10
explicitly to cover it. Omit `--updates` to use each full registered window.
A nonzero unsigned 32-bit seed replaces the checkpoint's input with repeatable
24-update bursts of movement, turning and triggers. The same seed generates
the same input even when controller poll counts change. Seed zero preserves
the original neutral or action sequence. Use several seeds to explore more
paths. This checks short gameplay sequences, not menus or mission completion.

The printed directory contains private logs and a report. Keep both local.
For a different build, use `--binary` with the same library, seed, windows
and aspect names and pass the earlier report to `--compare`. The case retains
the registered settings. The separate aspect field records the override.
`--direct` requests Direct with Adaptive. The gameplay comparison allows
a change of renderer. Use the rendering tests to verify which path drew the scene.

A nonzero exit reports missing evidence or the first differing update for each
comparison. Check controller samples before diagnosing movement or combat.
The trace records player position and aim, timer, shots, ammo, counts of
soldiers and hashes of their health, behavior, movement state and positions.
Floats in the player and soldier snapshots are rounded to thousandths.
A changed hash is a signal to inspect the scene. Equality doesn't establish
visual correctness, good tactics or identical results beyond the replay window.

## Initial check on Apple silicon

One checkpoint per mission ran for 151 updates at each of the three default
ratios, giving 4,077 samples. Pearl Harbor used neutral input on the boat.
The other eight used the registered action sequence. All compared fields matched
within each group. Two additional 16:9 Guadalcanal runs matched with seed 413.
All runs used disposable test directories. A separate 55-second fresh-card
boot recorded 1,308 frames and 18 captures.
