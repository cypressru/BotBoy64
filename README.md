<p align="center"><img src="assets/banner.png" alt="BotBoy!64 box art" width="640"></p>

# BotBoy!64

A 3D platformer for the Nintendo 64, written in C on top of
[libdragon](https://github.com/DragonMinded/libdragon) and
[tiny3d](https://github.com/HailToDodongo/tiny3d). Made by a small team for
the N64brew Game Jam 2025. It runs on real hardware with an Expansion Pak.

<p align="center">
  <img src="docs/images/gameplay-factory.jpg" alt="BotBoy on a catwalk above lava" width="49%">
  <img src="docs/images/gameplay-lava.jpg" alt="Arms mode in the lava caves" width="49%">
</p>

## When it was made

- Built for the **N64brew Game Jam 2025**.
- Development ran from December 2025 to 2 February 2026. Most of the work
  happened in January and early February 2026.
- This repository is the cleaned-up release. The day-to-day history lives in
  a separate private repo with about 156 commits from two programmers.

## What it does

- **Story:** BotBoy is sent to fix up an abandoned strip mine that rogue AI
  has run into the ground. On the way he takes a fall and loses his limbs,
  and has to cross a hostile world to find his missing parts.
- **Limb-loss mechanic:** the body you have is the moveset you get, and each
  part you recover changes how the game controls.
  - **Torso:** just a head and body. Movement is charged hops: hold A to
    charge, and chain single, double and triple jumps.
  - **Arms:** drags himself around on his arms. Gets a spin attack, and
    spinning in the air lets him hover.
  - **Full body:** a regular platformer moveset, with crouch, kick, long
    jump and a high jump from a crouch.
- **Six levels:** poison fields, crystal caves, a sky-high fortress and
  molten lava pits. Puzzles use buttons, triggers, moving platforms,
  conveyors, fans and laser walls.
- **Enemies:** rats that patrol and pounce, slimes, security droids,
  turrets and a bulldozer, each with simple AI.
- **Other features:**
  - checkpoints
  - ranked, timed runs for each level
  - three save slots on EEPROM
  - slideshow cutscenes between chapters
  - two-player split screen
  - a jukebox with a party mode
  - dynamic lighting on some levels
  - a secret for anyone who 100%s the game
- **Tech notes:**
  - Levels are split into chunks with a BVH for culling.
  - Collision meshes are exported from the level `.glb` files by Python
    scripts in `tools/` and loaded from ROM at runtime.
  - Music is VADPCM-compressed and streamed through the libdragon mixer.

<p align="center"><img src="docs/images/cutscenes.png" alt="Cutscene frames" width="100%"></p>

## How to play

- **Goal:** get through each level and recover your missing parts.
  - Collect **bolts**. Some are in plain sight and some are well hidden.
  - **Golden screws** are the completionist collectible.
  - Each level gives a rank from D to S, based on deaths, bolts collected
    and time.
- **Controls, every mode:**
  - Start: pause
  - A against a wall: wall jump
  - C-Up / C-Down: camera distance
- **Torso:**
  - Tap A: hop
  - Hold A, then release: charged jump. Chain jumps for double and triple
    jumps.
- **Arms:**
  - A: jump
  - B: spin attack
  - B in the air: hover
- **Full body:**
  - A: jump
  - Z: crouch
  - Z + C-Left: kick
  - Run, hold Z, then A: long jump
  - Stand still, hold Z, then A: high jump
- **Main menu cheats:**
  - Giant mode: C-Up, C-Up, C-Down, C-Down, A
  - Tiny mode: C-Down, C-Down, C-Up, C-Up, B
  - Debug mode: Up, Up, Down, Down, Left, Right, Left, Right, B, A

## How to build

- **Requirements:**
  - The libdragon toolchain from the **`preview`** branch. The jam build used
    commit `6bf78d1` from 2026-01-07.
  - **tiny3d**, built and installed into the same `N64_INST`. The jam build
    used the `main` branch from January 2026.
  - Python 3 with `pygltflib` and `numpy`. The build runs code generators
    that read the level `.glb` files.
  - About 20 MB of disk for the converted assets.
- **Steps:**
  ```sh
  export N64_INST=/opt/libdragon        # wherever the toolchain is installed
  python3 -m pip install pygltflib numpy
  make -j4
  ```
- **Output:** `BotBoy64.z64`, a ROM of about 18 MB.
- **What the build does:**
  - Runs the generators in `tools/`, which rebuild the level chunks,
    collision data and registries.
  - Converts everything in `assets/` into `filesystem/`.
  - Packs `filesystem/` into the ROM.
  - `filesystem/` and `build/` are build output and aren't tracked in git.
- **Clean:** `make clean` removes the build output.
- **Helper scripts:**
  - `tools/run_emulator.sh` builds and launches the ROM. It uses ares by
    default; set `N64_EMULATOR` to use something else.
  - `tools/run_sc64.sh` uploads to a SummerCart64 and streams the debug
    log.

## Running it

- **Prebuilt ROMs** are attached to the GitHub Releases page.
- **Expansion Pak (8 MB) required.** The game saves to a 16 Kbit EEPROM.
- **Emulators:**
  - [ares](https://ares-emu.net/) is recommended. It's accurate enough for
    libdragon and tiny3d games.
  - Older HLE emulators and most libretro N64 cores (mupen64plus-next,
    parallel-n64) are hit and miss with modern libdragon homebrew.
- **Real hardware:**
  - Flash carts: SummerCart64, EverDrive-64 (X7/X5) and other carts that
    support EEPROM saves.
  - On an EverDrive, set the save type to EEPROM 16K if the cart doesn't
    pick it up from the ROM header.

## Art

- 3D models, level art and animation are hand-made for the game; see the
  credits below.
- **Cutscenes** are rendered stills played back as 128x128 slideshows.
- **Early build, December 2025:**
  <p><img src="docs/images/early-build-dec-2025.jpg" alt="Early test room from December 2025" width="480"></p>
- **Box art:** `assets/banner.png` is a fan-made, N64-style box cover.

<p align="center"><img src="docs/images/logo.png" alt="BotBoy!64 logo" width="256"></p>

## Credits

| Who | What |
|-----|------|
| **Cypress** (Psyops Studio) | Engine and rendering, level and collision pipeline, player and camera, menus, saves, multiplayer, cutscenes, enemy AI |
| **Nevedeven** | Enemy AI (rat patrols and pounce, turrets, security droids, bulldozer), player controls and physics (triple jump, full-body controls), sound integration, performance work |
| **Nupi** | Enemy AI, player controls |
| **Dakota** (DakodaComposer) | Music and sound effects |
| **DC.all** | Lead art, map design, 3D modelling and animation |
| **Statyc Tyr** | Concept art and character design |

- Built with [libdragon](https://github.com/DragonMinded/libdragon) and
  [tiny3d](https://github.com/HailToDodongo/tiny3d).
- QR code generation uses Project Nayuki's
  [QR Code generator library](https://www.nayuki.io/page/qr-code-generator-library)
  (MIT).

## License

- **Code:** the source code is MIT-licensed; see [LICENSE-CODE](LICENSE-CODE).
- **Content:** game content, character material and branding are not
  covered by the MIT license. See [LICENSE](LICENSE) for the full terms.
- **Trademarks:** Nintendo 64 is a trademark of Nintendo. This is an
  unofficial homebrew project and isn't affiliated with or endorsed by
  Nintendo.
