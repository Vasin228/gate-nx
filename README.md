<div align="center">

<img src="docs/assets/gate-nx-banner.jpg" alt="GATE NX: Experimental Native Port of Abiotic Factor" width="100%" />

# GATE NX

**Experimental Native Port of Abiotic Factor for Windows PC & Nintendo Switch (`deko3d`)**

<p align="center">
  <img src="https://img.shields.io/badge/Platform-Windows%20PC%20%7C%20Nintendo%20Switch-E60012?style=for-the-badge&logo=nintendo-switch&logoColor=white" height="28" alt="Windows PC and Nintendo Switch" />
  <img src="https://img.shields.io/badge/Renderer-OpenGL%204.6%20%7C%20deko3d-76B900?style=for-the-badge&logo=nvidia&logoColor=white" height="28" alt="OpenGL and deko3d" />
  <img src="https://img.shields.io/badge/Lang-C%2B%2B17%20%2F%20C%2B%2B20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" height="28" alt="C++17 / C++20" />
  <img src="https://img.shields.io/badge/Status-Experimental-F59E0B?style=for-the-badge" height="28" alt="Experimental" />
  <img src="https://img.shields.io/badge/Latest%20Milestone-CP229%20(PC)-2EA44F?style=for-the-badge" height="28" alt="Latest Milestone CP229" />
</p>

<p align="center">
  <a href="https://boosty.to/vasin228">
    <img src="https://img.shields.io/badge/Support%20the%20Project-Boosty%20Donate-F15F2C?style=for-the-badge&logo=boosty&logoColor=white" height="34" alt="Support on Boosty" />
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
> **GATE NX is an early, experimental native port research project.** It is provided **"AS IS"**, with **no guarantees or warranties of any kind** — stability, completeness, save compatibility, performance, or visual parity are **not** guaranteed. Expect rough edges, unfinished systems, and breaking changes between checkpoints.
>
> **Original game assets, copyrighted code, Unreal Engine files, models, textures, audio, and prebuilt binaries (`.exe` / `.nro`) are NOT included in this repository.** Users must provide their own legally owned PC copy of *Abiotic Factor* to prepare local runtime data.

---

## Join the Development!

**Everyone is welcome to join and contribute!** Whether you write C++, work on `deko3d`/OpenGL shaders, reverse-engineer formats, polish UI layouts, or test builds and file clear bug reports — your help moves this project forward.

1. **Fork** this repository to your GitHub account.
2. Create a branch for your fix or feature.
3. Submit a **Pull Request** or open an **Issue** with clear reproduction steps and logs.

---

## Project Overview

GATE NX is an unofficial, custom native C++ runtime designed to run reconstructed *Abiotic Factor* scenes and mechanics natively on **Windows PC** and **Nintendo Switch** (`ARM64`, `deko3d`, **not** Wine or x86 emulation).

### Current Milestones

| Target | Milestone | Summary |
| --- | --- | --- |
| **Windows PC (Active Focus)** | `CP229` | Unified authored UI system across Title Menu (smooth 32-band vignette, drop-shadow glyphs, aligned terminal stack), 6-tab Settings (rounded ocean-teal/mint pills & checkmarks), Character Creator (3-col teal icon tile grid + `<` / `>` rotate chips + right-aligned look/voice panels), Sandbox Settings (`World Setup`), Career (Job / Traits / Review), `Office1` HUD & Inventory (3D portrait, widened backpack badge), Workbench Crafting, Journal, Dialogue, Build, Pause, Signal Lost, and `V_Intro` HUD. Headless geometry audit: **`22/22 PASS`** (`0` overflow, `0` out-of-bounds). |
| **Windows PC Prologue** | `CP130`–`CP140` | All 14 `V_Intro` training objectives completed end-to-end; boot video playback (`768/768` frames) leading into interactive menu. |
| **Nintendo Switch (Paused)** | `CP216` / `CP227` | Earlier `ABF-008` builds ran `Office1` on real Switch hardware via `deko3d`; `CP216` native `.nro` builds cleanly with `13` DKSH shaders; `CP227` verified the unified `ui210.{vert,frag}.dksh` Maxwell shaders via `uam`. Active development is currently focused on PC first before syncing Switch. |

### What Is Still Missing

- Full campaign progression beyond reconstructed `V_Intro` and `Office1` slices
- Complete 1:1 visual parity and lighting comparison across all scenes
- Full NPC dialogue/AI/animation parity and multiplayer
- Syncing the latest `CP218`–`CP229` PC UI pipeline onto the Nintendo Switch `deko3d` build and verifying on hardware

---

## What Is in This Repository

To keep this repository completely free of copyrighted assets, it uses a strict allow-list `.gitignore` and hosts **only reviewed, project-owned source code and documentation**:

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

If you want to support ongoing research, testing, and development:

<p>
  <a href="https://boosty.to/vasin228">
    <img src="https://img.shields.io/badge/Support%20the%20Project-Boosty%20Donate-F15F2C?style=for-the-badge&logo=boosty&logoColor=white" height="32" alt="Support on Boosty" />
  </a>
</p>

You can also help simply by starring the repo, reporting bugs in **Issues**, or submitting **Pull Requests**.

---

## License & Disclaimer

*Abiotic Factor* is a trademark of its respective owners / developers (Deep Field Games / Playstack). Nintendo Switch is a trademark of Nintendo. **GATE NX is an unofficial, independent, non-commercial experimental project** and is **not** affiliated with or endorsed by the developers of *Abiotic Factor* or Nintendo.

No original game assets, decompiled game code, Unreal Engine code, extracted textures/audio/models, or compiled `.exe`/`.nro` binaries are distributed here.
