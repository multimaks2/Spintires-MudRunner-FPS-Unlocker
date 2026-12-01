<div align="center">

# MudRunner FPS Unlocker

[Русский](README.md) · **English**

### More frames. Familiar controls.

A console FPS unlocker for MudRunner with separate simulation timestep, UI and camera corrections.

<img src="assets/badges/platform.svg" alt="Platform: Windows 10 / 11">
<img src="assets/badges/architecture.svg" alt="Architecture: x64">
<img src="assets/badges/language.svg" alt="Language: C++17">
<img src="assets/badges/game.svg" alt="MudRunner version: 28.09.22">

**Author: LLIEPLLIEHb**

</div>

---

> **No frame generation and no replacement game executable.** This is a runtime patch: the unlocker temporarily changes instructions in the running game's memory. Additional frames are rendered by the game itself, not produced through frame generation or interpolation. The original `MudRunner.exe` on disk is not modified. Keep the unlocker console open while playing.

## In game

![MudRunner before and after unlocking, plus the unlocker console](screenshots/mudrunner-fps-comparison.png)

My screenshots show **60 → 180 FPS** and **1% low: 45 → 176 FPS**. These are results on my computer, not a performance guarantee for all hardware. The views differ, so this is not a controlled benchmark of an identical scene.

<details>
<summary>View original screenshots</summary>

<p><strong>Without the unlocker</strong></p>
<p><img src="screenshots/game%20origin%20lock.png" alt="Without the unlocker"></p>
<p><strong>With the unlocker</strong></p>
<p><img src="screenshots/game%20unlock.png" alt="With the unlocker"></p>
<p><strong>Application window</strong></p>
<p><img src="screenshots/unlocker.png" alt="MudRunner FPS Unlocker console"></p>

</details>

## Features

- Removes the 60 FPS cap using a temporary memory patch.
- Corrects the simulation timestep: uses the actual frame time instead of a `1/60` lower bound.
- Applies a separate mouse input correction for the UI.
- Dynamically corrects the camera using actual frame time, not a hard-coded 180 FPS value or monitor refresh rate.
- Automatically finds the game or requests a Steam launch, with no command-line arguments.
- Live console showing PID, connection state, game version, SHA-256, monitor refresh rate and all four patch states.
- Reattaches after the game is closed and started again.
- Prevents a second unlocker instance and refuses to patch when multiple game processes are found.

## Quick start

1. Obtain `MudRunnerFpsUnlocker.exe`: build the project or download a package from a successful GitHub Actions run, if available in the repository.
2. Run the EXE without arguments. If MudRunner is already running, the unlocker finds it. Otherwise, it asks Steam to launch the game.
3. Wait until the console reports **«Все патчи активны»** (all patches active) and leave it open while playing.
4. Press **Ctrl+C** to exit and restore the patches. Closing the window, Alt+F4 and Ctrl+Break are also handled as exit requests.

The EXE does not need to be placed in the game's directory. If the game is elevated, run the unlocker at the same privilege level; administrator privileges are not normally required.

> Closing only MudRunner leaves the unlocker waiting for the next game launch, when it checks compatibility again. If you close the unlocker, start it again to reconnect.

## How it works

The unlocker finds the game process, checks the game version and file hash, then applies four small memory patches. Simply removing a frame cap changes the behavior of calculations tied to frame time, so simulation timing, UI input and camera input are corrected separately.

**Monitor refresh rate is informational and does not set an FPS ceiling.** The unlocker does not introduce a new 180 FPS cap: if your hardware and settings allow the game to run at 300 FPS, a displayed 180 Hz refresh rate does not make the unlocker cap it at 180 FPS. An external limiter or V-Sync can still limit FPS independently. The camera correction uses actual frame time from the game. It does not scale gamepad input.

On normal exit, the main thread restores original instructions and checks them by reading memory back. The console close handler waits for cleanup to finish instead of merely setting a stop signal and returning immediately.

## Compatibility and limitations

- Target platform: **Windows 10 / 11, x64**. There is no 32-bit build.
- Supported MudRunner version: **28.09.22**, only with the SHA-256 below.
- Automatic launching requires Steam and an accessible game installation.
- Only one game instance may be running.
- Another game build or a modification affecting the same code may fail compatibility checks. Unknown instructions are not overwritten.
- Forced process termination, OS failure or the system's console-close deadline can prevent cleanup. Restarting the game clears any memory patches left behind.
- Actual FPS depends on hardware, game settings and external synchronization limits.

**I haven't tested multiplayer yet.** I'm 99% sure everything will work; the remaining 1% is because I haven't tested multiplayer XD.

### What limits FPS after unlocking

I remove the built-in frame wait instead of setting a new ceiling. The unlocker has no 180 or 300 FPS cap, and monitor refresh rate does not set one either. Actual FPS then depends on CPU and GPU performance, the game's workload and graphics settings. V-Sync and external FPS limiters can impose their own limits independently of the unlocker.

The dynamic camera correction clamps its coefficient to **0.25–4**. This bounds the mouse input calculation, not FPS. Compatibility checks also remain in place: you need the supported game version with a matching hash, Windows x64 and a single MudRunner process.

**SHA-256 of the supported game executable** (not the unlocker):

```text
d030802772c9148a2e986abd99de94eda47b8ba92b94ee44cee8503cfefbd926
```

## Project layout

```text
.
├── MudRunnerFpsUnlocker.sln       Visual Studio solution
├── MudRunnerFpsUnlocker.vcxproj   C++ and MASM build settings
├── build.cmd                     Release x64 build through MSBuild
├── src/
│   ├── main.cpp                  Game discovery, checks, patch installation and cleanup
│   ├── PatchDefinitions.h        Patch sites and original instruction bytes
│   ├── CameraMouseDeltaPatch.asm Dynamic camera correction, x64 MASM
│   └── ConsoleDashboard.h/.cpp   Live color console
├── screenshots/                  Original screenshots and comparison collage
├── assets/badges/                Local README SVG badges
├── ghidra-tools/                  Optional research scripts
│   └── analysis/                 Local database and reports, excluded from Git
├── .github/workflows/build.yml   GitHub Actions build workflow
├── bin/                          Build output EXE, generated locally
└── obj/                          Intermediate build files, generated locally
```

## Building locally

### Requirements

- Visual Studio or Build Tools with **Desktop development with C++** components.
- MSVC **v145**, as specified in the project, including x64 tools, MSBuild and MASM.
- Windows SDK **10.0.26100.0**, as specified in the project.
- **C++17** support. No third-party C++ libraries or package managers are required; the application uses WinAPI and CRT.

**Ghidra, Java, Steam and the game itself are not needed to compile the project.** They are only needed for research or in-game testing.

### Visual Studio

Open `MudRunnerFpsUnlocker.sln`, select **Release | x64** and build the solution. Output: `bin/MudRunnerFpsUnlocker.exe`.

### One command

Run from the project root in a command prompt:

```bat
build.cmd
```

The script discovers Visual Studio using `vswhere` and invokes MSBuild. Build errors are returned as a nonzero exit code. Use `build.cmd --check` to check MSBuild discovery without compiling; this does not verify that all SDK components are installed.

If MSVC v143 is installed, you can explicitly override the toolset, as the GitHub Actions workflow does, without editing the project:

```bat
build.cmd /p:PlatformToolset=v143
```

The SDK remains `10.0.26100.0`. This path is configured for CI; successful compilation is only confirmed by a passing build run.

## GitHub automated builds

`.github/workflows/build.yml` runs for source and build configuration changes on push / pull request, and can also be started manually using `workflow_dispatch`.

- Environment: `windows-2025`, **Release x64**, MSVC **v143**.
- Checkout and artifact upload actions are pinned to full commit hashes.
- Repository permissions are read-only; no additional secrets are required.
- A successful run produces `MudRunnerFpsUnlocker-windows-x64-<commit>`, containing the EXE, both READMEs, images and `SHA256SUMS.txt` for the EXE.
- PDB files, the Ghidra database and local logs are not packaged. CI does not launch the unlocker or patch a game.
- Artifacts are retained for 30 days. Downloading an Actions artifact requires signing in to GitHub. No GitHub Release is published automatically.

The configuration becomes active after the project is uploaded to a GitHub repository with Actions enabled. A workflow file by itself is not evidence of a successful build.

## Research tools and privacy

Ghidra scripts are separate from the application: [analysis tools documentation, in Russian](ghidra-tools/README.md).

`.gitignore` uses an explicit allowlist. Build output, service folders, reverse-engineering databases, reports and personal configuration stay local. New files or directories must be deliberately allowed before Git will suggest adding them.

Personal tool paths are kept in the ignored `ghidra_env.local.bat`. `.gitignore` does not remove files from existing history and does not automatically untrack files already in Git. Review the commit contents before publication.

---

<div align="center">

**Author: LLIEPLLIEHb** · MudRunner FPS Unlocker

[Документация на русском](README.md)

</div>
