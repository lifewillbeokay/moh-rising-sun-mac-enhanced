# Sustained fire on Guadalcanal

Use two private registrations of the **same checkpoint** to distinguish gameplay
slowdown from a fall in Adaptive's presentation rate. Registration copies
the state to the local checkpoint library. The example window applies to
the slot 3 mount in this investigation. Omit both endpoints to discover
a window for a different save.

```sh
python3 scripts/performance.py add gun-idle /path/to/state.sav --mission 4 --start 23680 --end 24160
python3 scripts/performance.py add gun-fire /path/to/state.sav --mission 4 --start 23680 --end 24160 --hold-fire
python3 scripts/performance.py run gun-idle gun-fire --performance --repeat 2
python3 scripts/verify_eagl.py gun-idle gun-fire --play --present
```

The first run measures game pacing. The second exercises Direct and checks
actual Metal presentation. Use a lit, unlocked screen for presentation.
Discard runs with zero display timestamps. Compare **game FPS, presented
FPS and intermediate frames separately**. For a renderer change compare
the firing sequence, player and actor traces with the same scripted input.

The muted replay holds only R from the first measured update. Check the
game's clamped trigger on every update after startup and require evidence
of firing in both halves of the window. A mounted gun can leave the carried
weapon clip and accuracy statistics unchanged. The read-only probe checks
the active mount flag and the mounted weapon's fired bit. CWeapon::Update
clears it before firing and FireBullet sets it on success. Count updates
with fire, not bullets or credited shots. A weapon that goes dry can fail
this test by design. Use a different save or shorten its window.

## Observed before renderer changes

US Disc 1, Midnight Raid on Guadalcanal, map 1, level 3. Direct, Adaptive,
1920 px, 2× MSAA, 16:9, 100% FOV, Performance, 60 Hz. Two muted runs per
input, in fire / idle / idle / fire order. Results reflect one Mac.

| Input | Game FPS | Presented FPS | Last update with an intermediate frame |
| --- | ---: | ---: | ---: |
| Idle | 29.97 / 29.97 | 56.3 / 56.6 | Through the end |
| R held | 29.94 / 29.97 | 31.3 / 31.3 | 23701 in both runs |

The first sustained loss of intermediate frames starts at 23702, about
0.73 seconds after pressing R. The simulations keep advancing. Turning
Adaptive off yields about 30 presented FPS. The completed GPU time in
the ordinary timing log includes different passes, so it cannot by itself
identify the cost that rejected extra views. Inspect the Direct scene
timer and pair eligibility before changing CPU timing or image quality.

A separate instrumented replay confirmed 238 mounted firing updates in
the 480 intervals, while the accuracy tally stayed at 406 and the carried
clip at 1. These are test observations, not a new scoring rule.
