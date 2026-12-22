<div align="center">

<img src="docs/assets/gate-nx-banner.jpg" alt="GATE NX: Experimental Native Port of Abiotic Factor" width="100%" />

# GATE NX

**Experimental Custom Native C++ Runtime for *Abiotic Factor* — Windows PC & Nintendo Switch (`deko3d`)**

<p align="center">
  <img src="https://img.shields.io/badge/PLATFORM-WINDOWS%20PC%20%7C%20SWITCH-0E7C86?style=for-the-badge&labelColor=06181E&logo=nintendo-switch&logoColor=43FFF6" height="28" alt="Windows PC and Nintendo Switch" />
  <img src="https://img.shields.io/badge/RENDERER-OPENGL%204.6%20%7C%20DEKO3D-138A94?style=for-the-badge&labelColor=06181E&logo=nvidia&logoColor=43FFF6" height="28" alt="OpenGL and deko3d" />
  <img src="https://img.shields.io/badge/LANG-C%2B%2B17%20%2F%20C%2B%2B20-4DB8A4?style=for-the-badge&labelColor=06181E&logo=cplusplus&logoColor=43FFF6" height="28" alt="C++17 / C++20" />
  <img src="https://img.shields.io/badge/STATUS-EXPERIMENTAL-D99B26?style=for-the-badge&labelColor=06181E" height="28" alt="Experimental" />
  <img src="https://img.shields.io/badge/BUILD-CP229%20(PC)-0B6E75?style=for-the-badge&labelColor=06181E" height="28" alt="Build CP229" />
</p>

<p align="center">
  <a href="https://boosty.to/vasin228">
    <img src="https://img.shields.io/badge/SUPPORT%20GATE%20NX-DONATE%20ON%20BOOSTY-D99B26?style=for-the-badge&labelColor=06181E&logo=boosty&logoColor=FFB928" height="34" alt="Support on Boosty" />
  </a>
</p>

<p>
  <a href="docs/STATUS.md">Status & Verification Bounds</a> ·
  <a href="docs/ROADMAP.md">Roadmap</a> ·
  <a href="docs/WINDOWS_PLATFORM.md">Windows Platform Code</a>
</p>

</div>

---

> **⚠️ Experimental Project — No Warranty**  
> **GATE NX is an early, experimental research project.** It is provided **"AS IS"**, with **no guarantees or warranties of any kind** — stability, completeness, save compatibility, performance, or visual parity are **not** guaranteed. Expect unfinished systems, rough edges, and breaking changes between checkpoints.
>
> **Original game assets, copyrighted code, Unreal Engine files, models, textures, audio, and prebuilt binaries (`.exe` / `.nro`) are NOT included in this repository.** You must supply your own legally owned PC copy of *Abiotic Factor* to prepare local runtime data.

---

## What Is GATE NX? (Not Static Recompilation)

**No — this is NOT static binary recompilation, and NOT emulation.**

- **Not Unreal Engine:** The original developers' UE5 source code is not available.
- **Not Static Recompilation:** We are not translating the original game's x86-64 executable instructions into C++.
- **Not Wine / x86 Emulation:** Nothing runs through a Windows compatibility layer.
- **What it actually is:** A **custom, from-scratch native C++ runtime** (`OpenGL 4.6` on Windows PC, `deko3d` on Nintendo Switch) that loads reconstructed scenes, geometry, and materials from the port's internal **`ABFG v6`** container and implements gameplay mechanics, physics, survival, UI, and progression natively.

---

## Screenshots (Live Native Port)

Captured directly from the native Windows x64 runtime (`CP218` live capture — latest `CP225`–`CP229` rounded-pill Settings, smooth Title vignette, and Character Creator tile grid are compiled and pending fresh captures):

| `Office1` HUD & Workbench | Inventory & 3D Portrait |
| :---: | :---: |
| <img src="docs/assets/port-office-hud.png" alt="GATE NX Office1 HUD" width="100%" /> | <img src="docs/assets/port-inventory.png" alt="GATE NX Inventory" width="100%" /> |
| **Settings — Gameplay** | **Settings — Controls** |
| <img src="docs/assets/port-settings-gameplay.png" alt="GATE NX Settings Gameplay" width="100%" /> | <img src="docs/assets/port-settings-tabs.png" alt="GATE NX Settings Controls" width="100%" /> |

---

## Join the Development!

**Everyone is welcome to join and contribute!** Whether you write C++, work on `deko3d` / OpenGL shaders, reverse-engineer formats, refine UI layouts, or test builds and file clear bug reports — help push this port forward:

1. **Fork** this repository to your GitHub account.
2. Create a branch for your fix or feature.
3. Submit a **Pull Request** or open an **Issue** with clear reproduction steps and logs.

---

## Current Milestones

| Target | Milestone | Summary |
| --- | --- | --- |
| **Windows PC (Active Focus)** | `CP229` | Unified authored UI across Title Menu (smooth 32-band vignette, drop-shadow glyphs, aligned terminal stack), 6-tab Settings (rounded ocean-teal/mint pills & checkmarks), Character Creator (3-col teal icon tile grid + `<` / `>` rotate chips + right-aligned look/voice panels), Sandbox Settings (`World Setup`), Career (Job / Traits / Review), `Office1` HUD & Inventory (3D portrait, widened backpack badge), Workbench Crafting, Journal, Dialogue, Build, Pause, Signal Lost, and `V_Intro` HUD. Headless geometry audit: **`22/22 PASS`** (`0` overflow, `0` out-of-bounds). |
| **Windows PC Prologue** | `CP130`–`CP140` | All 14 `V_Intro` training objectives completed end-to-end; boot video playback (`768/768` frames) leading into interactive menu. |
| **Nintendo Switch (Paused)** | `CP216` / `CP227` | Earlier `ABF-008` builds ran `Office1` on physical Switch hardware via `deko3d`; `CP216` native `.nro` builds cleanly with `13` DKSH shaders; `CP227` verified unified `ui210.{vert,frag}.dksh` Maxwell shaders via `uam`. Active work is currently focused on PC first. |

### Still Missing

- Full campaign progression beyond reconstructed `V_Intro` and `Office1` slices
- Complete 1:1 visual parity and lighting comparison across all scenes
- Full NPC dialogue/AI/animation parity and multiplayer
- Syncing the latest `CP218`–`CP229` PC UI pipeline onto the Nintendo Switch `deko3d` build and verifying on hardware

---

## What Is in This Repository

To keep this repository clean of copyrighted assets, it uses a strict allow-list `.gitignore` and hosts **only reviewed, project-owned source code, screenshots of our own runtime, and documentation**:

- [ABFG v6 format validator](src/cp111/abfg_v6.hpp) (`src/cp111/`) — internal geometry/material container used by the port (not the original game format)
- [Windows platform helpers & boot blit shaders](docs/WINDOWS_PLATFORM.md) (`src/windows/`)
- Asset-free smoke tests:
  - [`tests/abfg_v6_smoke.cpp`](tests/abfg_v6_smoke.cpp)
  - [`tests/windows_boot_blit_smoke.cpp`](tests/windows_boot_blit_smoke.cpp)
- Project docs: [`docs/STATUS.md`](docs/STATUS.md), [`docs/ROADMAP.md`](docs/ROADMAP.md), [`docs/WINDOWS_PLATFORM.md`](docs/WINDOWS_PLATFORM.md)

The published files do **not** form a standalone playable build.

---

## Running the Asset-Free Smoke Tests

```bash
# ABFG v6 validator smoke test (no game files required)
g++ -std=c++20 -O2 -Isrc/cp111 tests/abfg_v6_smoke.cpp -o abfg_v6_smoke
./abfg_v6_smoke

# Windows WGL presentation smoke test (requires Windows + OpenGL)
g++ -std=c++20 -O2 -Isrc/windows tests/windows_boot_blit_smoke.cpp -lopengl32 -lgdi32 -luser32 -o boot_smoke.exe
./boot_smoke.exe
```

---

## Support & Community

<p>
  <a href="https://boosty.to/vasin228">
    <img src="https://img.shields.io/badge/SUPPORT%20GATE%20NX-DONATE%20ON%20BOOSTY-D99B26?style=for-the-badge&labelColor=06181E&logo=boosty&logoColor=FFB928" height="32" alt="Support on Boosty" />
  </a>
</p>

You can also help simply by starring the repo, reporting bugs in **Issues**, or submitting **Pull Requests**.

---

## License & Disclaimer

*Abiotic Factor* is a trademark of its respective owners / developers (Deep Field Games / Playstack). Nintendo Switch is a trademark of Nintendo. **GATE NX is an unofficial, independent, non-commercial experimental project** and is **not** affiliated with or endorsed by the developers of *Abiotic Factor* or Nintendo.

No original game assets, decompiled game code, Unreal Engine code, extracted textures/audio/models, or compiled `.exe`/`.nro` binaries are distributed here.
