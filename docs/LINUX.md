# Linux and Steam Deck

The port builds for Linux x64 (SteamOS and desktop distributions) on the SDK's SDL3 + Vulkan
backend. Direct3D 12 does not exist there, so everything that is Direct3D 12 only is not in this
build. You bring your own copy of the game, as on Windows.

**Status.** The build starts, runs the recompiled game and reaches the title screen. That was checked
in a container with a software Vulkan driver (llvmpipe) and a null sound card; it has **not** been run
on real hardware, a Steam Deck included, so performance, controller feel and audio are untested.

## What differs from Windows

- Renderer: Vulkan only. `render_target_path_d3d12`, DLSS and the Direct3D 12 widescreen patches
  (`0021`, `0025`/`0027`) do not apply. The widescreen picture above 1280 pixels width on Vulkan has not
  been looked at; if the half-resolution light shafts show hard-edged rectangles, set
  `gow2_widescreen = "off"`.
- The in-game keyboard prompts (keycaps), the live prompt swap and the key rebinding screens are
  Windows only for now; on Linux the game shows its controller prompts and the pad works through SDL.
- No crash watch, UTF-8 guard or XamInput guard from the Windows build. The SDK does the equivalent
  itself (`sdk/patches/0026-posix-input-lock-utf8.patch`); `linux/gow2_linux_glue.cpp` supplies the few
  symbols the app code expects.
- **A sound device is required.** Without one (no PulseAudio/PipeWire/ALSA device) the game's audio
  start fails and the guest later reads a null pointer. A Steam Deck always has one.

## Building

Needs Docker; nothing is installed on the host. The image is Ubuntu 24.04 with clang 19 (the SDK needs
`std::expected`, which clang 18 with libstdc++ 13 lacks), libstdc++ 14 and the SDL3 / Vulkan
development packages.

```bash
docker build -t gow2-linux-build linux
docker run --rm -v "$PWD:/src" gow2-linux-build bash /src/linux/build.sh
bash scripts/package-linux.sh
```

`game/default.xex` from your own copy has to be in the repo: the build recompiles it with the Linux `rexglue`, as `scripts/build.ps1` does on Windows. `linux/build.sh` clones the SDK at the pinned commit, applies `sdk/patches`, builds and installs
it into `out/sdk-linux`, then builds the game into `out/linux`. The tarball is
`out/gow2-linux-x64-<version>.tar.gz`.

The binary needs glibc 2.38 and libstdc++ from GCC 13 or newer at run time (SteamOS 3.5 and later, and
current desktop distributions, have both).

## Running on a Steam Deck

1. Copy the tarball to the Deck (Desktop mode), unpack it, and put your own game folder (the one with
   `default.xex` and `GearGame`) somewhere on the Deck.
2. `./gow2.sh /path/to/game`. The folder is remembered in `~/.config/gow2/game_root`, so later starts
   need no argument.
3. To start it from Game mode, add `gow2.sh` as a non-Steam game (Add a Game > Add a Non-Steam Game)
   and give it the game folder as launch option. Steam Input's gamepad template works; the port reads
   the pad through SDL.

Settings are in `gow2.toml` next to the executable, as on Windows.
