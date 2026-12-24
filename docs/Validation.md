# Validating Classic

## Reproduce a boot

Run the source tests from the repository root with `python3 -m unittest discover -s tests -v`.
The image readers, invalid inputs, code map, boot evidence and Git checks use
synthetic fixtures. The worker test compiles the production idle check with
a small C++ fixture and verifies when the CPU must keep running. The
personal-image test skips unless you supply a path.

```sh
export RISING_SUN_DISC1="/path/to/Disc 1.iso"
export RISING_SUN_DISC2="/path/to/Disc 2.iso"
# Optional, for comparison with an existing matching build
export RISING_SUN_REBUILT="/path/to/build/reconstruction/rebuilt.dol"
python3 -m unittest discover -s tests -v

./scripts/build.sh "$RISING_SUN_DISC1" "$RISING_SUN_DISC2"
app=".build/Rising Sun Classic.app"
codesign --verify --deep --strict "$app"
"$app/Contents/MacOS/RisingSun" --verify "$RISING_SUN_DISC1" "$RISING_SUN_DISC2"
python3 scripts/smoke.py --seconds 210 --press
```

Omit the `RISING_SUN_REBUILT` export for a disc-only test. The app's
`--verify` checks the selected discs without starting the CPU or saving
preferences. Reversing the two command-line paths must fail.

The smoke test opens a real window, plays the original audio and stores
its own settings, virtual memory card, log and screenshots under a fresh
`.build/boot-*/` directory. It never uses your regular card. The optional
`--press` flag alternates Start and A on port 1. It can create a profile,
choose the first mission and repeatedly pause or resume. **Use normal launch
to play.** Increase the duration on a slower Mac.

The checker requires a clean exit and all of the following evidence.

- The native module ran, with a sampled dispatch in the main game ELF.
- The frame count progressed with the module active, reaching at least 30.
- A scene reached 100 or more draw calls, audio frames included nonzero
  samples and a local screenshot was written.
- With `--press`, a fresh game save appeared in the disposable Card A folder.

These checks cannot identify a mission or assess image and sound quality.
Inspect the local `ScreenShots/GR8E69/` captures. Verify the profile menu,
mission map and opening ship scene, then look for changes between frames.
Keep the whole test directory private.

## Measure game speed

Run these commands separately on an otherwise idle Mac. Each run starts
with a blank card and shader cache. The first one disables the additional
worker idle check for a control sample. Both use the production CPU clock,
renderer, module, disc checks and input path.

```sh
python3 scripts/smoke.py --baseline --seconds 145
python3 scripts/smoke.py --benchmark --seconds 145
```

A presses take the default menu choices. Once the mission is active, the
test releases A, pushes the control stick forward and turns the camera
periodically. The game's logical update number drives the input sequence.
Inspect the private screenshots to confirm what the player saw. Timing
differences can put the player in different positions, so the inputs alone
do not establish identical camera paths.

The probe wakes the AppKit event loop after each sample request and reads
the frame counters, clock and the following US revision 0 fields together
under the runtime's CPU thread guard. It reads whole big-endian words, including the
original compiler's four-byte shell flag.

| Address | Signal |
| --- | --- |
| `0x802F9CE4` | Game-flow shell flag, excludes profile and front-end screens |
| `0x802C5208` | Loop state 2 or 3, updating or waiting for presentation |
| `0x802C526C` | Logical update number |
| `0x803E7554` | First player pointer |
| `0x802F8050`, `0x802F8058`, `0x802C51F0` | Pause, menu and stopped simulation flags |

For the longest continuous active mission interval, divide the change in
guest ticks by 486,000,000 and then by elapsed monotonic seconds. A value of
1.0 means one second on the GameCube clock per second on the Mac. Frames
presented, logical updates and audio DMA underruns are reported separately.

The benchmark requires at least 30 seconds of gameplay. It checks the
configured clock, progressing frames and updates, and active audio.
Repeated clock readings or sample gaps over 2.5 seconds invalidate the run. Its
regression thresholds are 99–101% across the interval and 95–105% over
each rolling window of at least five seconds. The control prints the same
measurements without requiring real time. Brief stutters can still occur
within a passing window. The speed test does not certify every frame.

### M1 results in Day of Infamy

On an M1 MacBook Air, macOS `sample` showed heavy CPU activity in native
dispatch and the alarm and scheduler paths. An initial 135-second diagnostic
run counted 50,748,495 instruction fallbacks at `PPCMtdec` (`0x80231648`),
where the game programs its timer. That count includes startup. The retail
worker polls even with no work, as described in [Architecture](Architecture.md).
The matching source agrees with the disc.

The two 145-second runs below used the same signed app, Metal at 1×,
asynchronous shader compilation and a 486 MHz GameCube clock with
overclocking disabled. Only the worker idle check differed. A byte comparison
confirmed the translated game library was unchanged from the first build.

| Worker idle check | Active play | Clock speed | Rolling range | FPS | Updates/s | Audio DMA underruns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Disabled | 68.0 s | 73.16% | 68.12%–77.48% | 21.93 | 21.93 | 249 |
| Enabled (default) | 74.0 s | 100.01% | 99.86%–100.20% | 29.97 | 29.96 | 0 |

Each run created a profile and entered the ship. The control took longer
to reach gameplay, which left a shorter interval to measure. Captures
showed movement from the bunk area into the passageway and changes in
camera direction. The result covers the opening below deck. Combat on deck,
later levels and multiplayer still need separate measurements.

## First build results

| Check | Observation |
| --- | --- |
| Machine | Apple M1 MacBook Air, macOS 26.7.3, Xcode 27.3 |
| Tools | CMake 4.4.3, Ninja 1.13.2, Python 3.14.5 |
| Personal inputs | US revision 0 Disc 1 NKit ISO and Disc 2 CISO. Both passed. The app rejected reversed arguments. |
| Translation | The disc and verified reconstruction produced identical input. DolRecomp generated 655 chunks across four ranges with zero unknown instructions. |
| Package | ARM64 host and module. Ad hoc signature verified. No external Homebrew runtime libraries linked by the host. |
| 210-second run | 4,030 frames at shutdown, 67 local captures, 4,640,057,201 native dispatches. The test created a 65,600-byte PLAYER1 save. |
| Disc-only build | An incremental build without the reconstructed DOL reached the animated main menu without injected input. |
| Visual checks | Startup video, profile creation and save, mission map, Day of Infamy, crew animation, the Get Topside objective, pause and resume. |

The original build counts include movies, loading and pauses. They are observations from
one run, unsuitable as a gameplay frame-rate benchmark. Frame pacing was
uneven. The test injects pad inputs below the keyboard layer. Manual keyboard
and physical pad testing, save reload, mission completion, disc change and
later missions still need independent checks.

## Diagnostics

- **Crash in `usbi_create_event` before the first frame.** A preview built
  with the newer SDK weak-linked `pipe2` on a Mac where it resolved to null.
  [host.sh](../scripts/host.sh) sets `HAVE_PIPE2=OFF` to use libusb's portable
  path. Packaging rejects a remaining import. Rebuild the app with the current
  scripts and launch the newly signed bundle.
- **Disc rejected.** Check the region, revision and disc order. The manifest
  identifies a precise release. A file extension alone cannot establish it.
  Keep the original images outside the checkout.
- **First frame takes time.** The original loader runs before the game
  executable. Metal may still be preparing pipelines. Check `boot.log` for
  increasing frame counts, the active module and native dispatches at exit.
- **Chunk verification messages.** During the first run, the guarded ranges
  starting at `0x805223A0` and `0x802616A0` temporarily differed from the
  static input. The runtime can fall back for changed code and revalidate it.
  The final failed-chunk count was zero. Leave the guards enabled. The cause
  of those transient differences has not been isolated.
- **Keys do nothing.** Give the window focus, use Return for Start and X for
  GameCube A. Check the Mac's input permissions if the system requests them.
  Smoke-test input and physical keystrokes use different paths.
- **Clean build.** With the app closed, move `.build` out of the checkout
  and rebuild. This also retires local test cards and captures. Ordinary saves
  live in Application Support and are independent of the build directory.

Before publishing changes, review `git diff --cached`, run
`git diff --cached --check` and `python3 scripts/check_tree.py`. The last
command examines staged and tracked bytes, including force-added files.
It checks paths, file modes, size, UTF-8, binary markers, local user paths
and LFS pointers. Human review still matters for text containing game data.
