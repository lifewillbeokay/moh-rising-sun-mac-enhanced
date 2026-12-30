# Build your own Rising Sun Enhanced

Build a personal Mac app from your US GameCube copy of *Medal of Honor: Rising Sun*.
You can start with Disc 1. Keep the images in place after building because
the app reads them during play. Keep the app, generated files and images private.

[Requirements](#what-you-need) · [Build](#2-build-the-app) · [Play](#3-play) · [Update](#updating) · [Troubleshooting](#if-something-fails) · [All docs](README.md)

## What you need

- An **Apple silicon Mac** running **macOS 14 or later**, several GB of free
  space beyond your disc images and internet access for the first build.
- A recent [Xcode](https://developer.apple.com/xcode/) with the macOS SDK
  and C++23 support. Open Xcode once and finish its setup. Development
  builds have been tested with Xcode 27.3 on macOS 26.7.3.
- Git, CMake, Ninja, Python 3.10 or later and pkg-config. Xcode supplies
  Git. The commands below use [Homebrew](https://brew.sh/) for the rest.
- Your own **US GR8E69 revision 0** images. Supply both in disc order if
  you have them, or [add Disc 2 later](#adding-disc-2).

Extract any archives first and keep the images outside the repository.
The builder reads raw ISO or GCM, sparse CISO with 2 MiB blocks and NKit
ISO files whose GameCube filesystem is directly readable. It checks the
disc number, revision and [executable hashes](../config/GR8E69.json).
Changing a file extension won’t convert the image.

## 1. Set up your Mac

Open Terminal and check the architecture and SDK.

```sh
uname -m
xcrun --sdk macosx --show-sdk-path
```

The first command should print `arm64`. If it prints `x86_64`, turn off
**Open using Rosetta** in Terminal’s **Get Info** window in Finder, then
reopen Terminal. The second command should print a path to the macOS SDK.

Install the tools and clone the project. If you already have a checkout,
go to [Updating](#updating).

```sh
brew install cmake ninja python pkgconf
git clone https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced.git
cd moh-rising-sun-mac-enhanced
```

## 2. Build the app

Run **one** of the commands below in the same Terminal window. Replace the
example paths and keep the quotes. You can also type `./scripts/build.sh`,
press Space and drag each file from Finder into Terminal in disc order.

**With both discs**

```sh
./scripts/build.sh "/path/to/Disc 1.iso" "/path/to/Disc 2.iso"
```

**With Disc 1 only**

```sh
./scripts/build.sh "/path/to/Disc 1.iso"
```

Allow tens of minutes for the first build. The script checks the images,
downloads pinned dependencies, builds the Mac runtime, translates the
game and signs both app bundles locally. You can read about each step
in the [architecture guide](Architecture.md).

The output is **`.build/Rising Sun Enhanced.app`**. The build also creates
a [Classic comparison app](Playing.md#classic-proof-of-concept).
No separate Dolphin installation, decompilation checkout or developer
account is required.

## 3. Play

Launch Enhanced from the repository folder.

```sh
./scripts/run.sh
```

The launcher uses the image paths from the build. To use Finder instead,
run `open .build` and double-click **Rising Sun Enhanced**. If the file
picker appears, select your images together and click **Use Discs**.
Finder remembers your selection. It can reuse Classic’s disc locations
on the first launch. Hold **Option** while opening the app to choose again.

Press **Return** for Start, **E** for A and **C** for B. Create a profile
on the virtual memory card. Click inside the game to capture the mouse.
**Esc** releases it. **F1** opens the Mac settings.

See [Playing Rising Sun Enhanced](Playing.md) for gamepad mappings,
mouse aiming, widescreen settings, quick saves and performance diagnostics.

## Adding Disc 2

Quit the app, then use the method that matches how you launch it.

- **Terminal** — Repeat the [two-disc build](#2-build-the-app) with Disc 1
  first to update the paths used by `./scripts/run.sh`.
- **Finder** — Hold **Option** while opening the app and select both
  images together. You can do this without rebuilding.

Enhanced switches between the two images automatically during the campaign,
in mission selection and when you [load a tagged save](Playing.md#quick-saves-and-slots).
Keep both files accessible. For older saves without a disc label, use
**Disc → Insert Disc 1** or **Insert Disc 2** first. Classic uses the Disc
menu for every switch.

## Updating

Save your profile in the game, wait for the save indicator to clear and
quit with **⌘Q**. In your checkout on `main`, pull the latest changes and
repeat the build with your own image paths. Omit the second path for a
Disc 1 build.

```sh
git pull --ff-only
./scripts/build.sh "/path/to/Disc 1.iso" "/path/to/Disc 2.iso"
./scripts/run.sh
```

The build reuses work where it can. Your [virtual card and states](Playing.md#discs-settings-and-saves)
live in `~/Library/Application Support/Rising Sun Enhanced/`, outside the
build folder. Use profile saves for long-term progress. Restore quick
saves with the same build and disc setup that created them.

## If something fails

| Symptom | Try this |
| --- | --- |
| A build tool or SDK is missing | Finish Xcode setup, check **Xcode → Settings → Locations → Command Line Tools**, then repeat step 1. |
| Disc rejected | Check US revision 0, disc order and image format. Extract archives and check that each path points to a file. |
| Compiler runs out of memory | Prefix the build command with `JOBS=3` to reduce parallel compilation. |
| Dependency revision changed | Quit the app, move `.build` outside the checkout and build again. This also moves any local test captures and test cards. |
| Can’t find the app | From the checkout, use `open .build`. Finder normally hides folders beginning with a dot. |
| Moved a disc image | Rebuild with the new paths for `run.sh`. Hold **Option** on Finder launch to refresh its selection. |
| Native 60 is missing | Select **F1 → Display → Renderer → Direct**, quit, reopen and choose [Game timing → Native 60](Playing.md#frame-rate-and-renderer). |
| Rumble is silent | Enable **Vibrate** in the game. Check the active controller and [Rumble strength](Playing.md#aim-and-rumble) under **F1 → Controller**. |
| Function keys change brightness or volume | Hold **fn** while pressing the function key or use **Rising Sun Enhanced → Settings…**. |

For startup issues, see [diagnostics](Validation.md#diagnostics) or
[report a problem](../README.md#report-a-problem). Remove personal paths
from error messages and keep all build products private.
