# Rising Sun Enhanced documentation

[Project overview](../README.md) · [Build the app](BUILD_YOUR_OWN.md) · [Player guide](Playing.md) · [Report a problem](../README.md#report-a-problem)

## Build and play

| I want to… | Start here |
| --- | --- |
| Build on an Apple silicon Mac | [Requirements and supported images](BUILD_YOUR_OWN.md#what-you-need) · [Build steps](BUILD_YOUR_OWN.md#1-set-up-your-mac) · [Troubleshooting](BUILD_YOUR_OWN.md#if-something-fails) |
| Update without losing progress | [Updating](BUILD_YOUR_OWN.md#updating) · [Profiles and save states](Playing.md#discs-settings-and-saves) |
| Change discs | [Add Disc 2](BUILD_YOUR_OWN.md#adding-disc-2) · [Load a state from another disc](Playing.md#quick-saves-and-slots) |
| Set up a controller or mouse | [Button map](Playing.md#controls) · [Remapping](Playing.md#remap-controls) · [Aim and rumble](Playing.md#aim-and-rumble) |
| Choose a picture or frame rate | [Widescreen and graphics](Playing.md#display) · [Native 60, 30 FPS and Adaptive](Playing.md#frame-rate-and-renderer) |
| Diagnose a slowdown | [Read the counters](Playing.md#performance-diagnostics) · [Interpret a performance report](Performance.md#when-play-slows-down) |

## Test a change

Read the [contributor instructions](../AGENTS.md) first. Use your own images
and checkpoints. Keep captures, saves, traces and compiled game files local.

| Question | Test |
| --- | --- |
| Does a fresh profile reach gameplay? | [Source tests, boot and input checks](Validation.md#reproduce-a-boot) |
| Does Native 60 keep pace? | [Compare 30 and 60 updates per second](Native60.md#repeatable-comparisons) · [M1 results](Native60.md#pacing-on-60-hz-displays) |
| Do mission events still happen? | [Campaign replays across builds and aspects](Campaign.md) · [Native 60 objective checks](Native60Flow.md) |
| Which scene is slow? | [Register checkpoints](Performance.md#build-a-local-library) · [Compare builds](Performance.md#compare-changes) · [Sustained fire on Guadalcanal](SustainedFire.md) |
| Does Direct draw the right image? | [Renderer tests and fallback](NativeRendering.md#testing-and-fallback) · [M1 rendering experiments](NativeRenderingValidation.md) |

The boot benchmark and older campaign reports use a 30 FPS target. For
current player defaults, use the [player guide](Playing.md). Historical
results describe the build and settings used for each measurement.

## How it works

- **Runtime** — [Disc translation and Mac architecture](Architecture.md) · [Native engine queries](NativeEngine.md)
- **Rendering** — [Direct and Reference](NativeRendering.md) · [Persistent bodies](PersistentBodies.md)
- **Frame rate** — [Native 60](Native60.md) · [Gameplay clocks](Native60Systems.md) · [Weapon timing and recoil](Native60Weapons.md)
- **Interpolation** — [Adaptive Smooth Motion](SmoothMotion.md) · [Tracking animated objects between frames](AnimatedContinuity.md)
- **Campaign** — [Hearing, reinforcements and mission fixes](Behavior.md) · [Accuracy and medals](Scoring.md)
- **Movement** — [Navigation and following](Navigation.md) · [Obstacle avoidance](ObstacleAvoidance.md) · [Prop collision](PropCollision.md) · [Enemy fire and solid walls](ObstacleAvoidance.md#enemy-fire-and-solid-walls)
- **Combat** — [AI audit](AIAudit.md) · [Companion awareness](CompanionAwareness.md) · [Guadalcanal sightlines](FieldAI.md) · [Stalled rifleman](EnemyGround.md)

### GameCube data layouts

For the supported US revision, start with [how to verify a field](Architecture.md#adding-a-field-or-updating-the-reference).
The individual notes cover [players and scoring](PlayerLayout.md),
[soldiers](AILayout.md), [collision](WorldLayout.md), [rendering](RenderLayout.md),
[menus and movies](UILayout.md), [script objects](ScriptLayout.md) and
[delayed events](EventLayout.md).
