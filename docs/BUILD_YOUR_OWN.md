# Build your own Rising Sun Enhanced

Build a personal Mac app from your US GameCube copy of *Medal of Honor: Rising Sun*.
The build translates game code on your Mac. **Keep the app, generated files
and disc images private.** Leave the images where the app can read them
after the build.

[Requirements](#what-you-need) · [Build](#2-build-the-app) · [Play](#3-play) · [Update](#updating) · [Troubleshooting](#if-something-fails)

## What you need

- An **Apple silicon Mac** running **macOS 14 or later**, several GB of free
  space beyond your disc images and internet access for the first build.
- A recent [Xcode](https://developer.apple.com/xcode/) with the macOS SDK
  and C++23 support. Open Xcode once and finish its setup. Development
  builds have been tested with Xcode 27.3 on macOS 26.7.3.
- Git, CMake, Ninja, Python 3.10 or later and pkg-config. Xcode supplies
  Git. The commands below use [Homebrew](https://brew.sh/) for the rest.
- Your own **US GR8E69 revision 0** images. Start with **Disc 1**. Add
  **Disc 2** now if you have it, or follow [Adding Disc 2](#adding-disc-2)
  when you reach the disc change.

Extract any archives first and keep the images outside the repository.
The builder reads raw ISO or GCM, sparse CISO with 2 MiB blocks and NKit
ISO files whose GameCube filesystem is directly readable. It checks the
disc number, revision and [executable hashes](../config/GR8E69.json).
Changing a file extension won’t convert the image.

## 1. Set up your Mac

Open Terminal and run these commands. The first should print `arm64`.
If it prints `x86_64` on an Apple silicon Mac, reopen Terminal with
**Open using Rosetta** turned off in Finder’s **Get Info** window.

```sh
uname -m
xcrun --sdk macosx --show-sdk-path
brew install cmake ninja python pkgconf
git clone https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced.git
cd moh-rising-sun-mac-enhanced
```

Use the same Terminal window for the next steps. If you already cloned
the repository, open Terminal in that folder and skip the clone.

## 2. Build the app

Replace each example path with the actual path to your image. Keep the
quotes around paths that contain spaces. You can also type
`./scripts/build.sh`, press Space and drag the files from Finder into Terminal
in order, with a space between them.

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
Finder launches remember your selection. Hold **Option** while opening
the app to choose again.

Press **Return** for Start, **E** for A and **C** for B. Create a profile
on the virtual memory card. Click inside the game to capture the mouse.
**Esc** releases it. **F1** opens the Mac settings.

See [Playing Rising Sun Enhanced](Playing.md) for gamepad mappings,
mouse aiming, widescreen settings, quick saves and performance diagnostics.

## Adding Disc 2

If you started with Disc 1 alone, quit the app and repeat the
[two-disc build](#2-build-the-app) with Disc 1 first. Run `./scripts/run.sh`
again. If you launch from Finder, you can also hold **Option** at startup
and select both images together.

When the game asks you to switch, choose **Disc → Insert Disc 2** from the
Mac menu bar. Use **Disc → Insert Disc 1** to switch back. Select the
matching disc before restoring a quick save.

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
| Function keys change brightness or volume | Hold **fn** while pressing the function key or use **Rising Sun Enhanced → Settings…**. |

For startup issues, see [diagnostics](Validation.md#diagnostics) or
[report a problem](../README.md#report-a-problem). Remove personal paths
from error messages and keep all build products private.
