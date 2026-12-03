# PhotoRegen — AGENTS.md

## Project Overview
Native Windows 11 Win32 C++17/C++20 desktop application for local AI image rebuilding ("image-to-image rebuild" from blurry/degraded inputs), optimized for 6 GB VRAM NVIDIA GPUs.

## Strict Portability
- Everything is 100% self-contained in `c:\Projects\PhotoRegen`.
- `.cache/` holds build intermediates and temp runtime files (incl. `.cache/tmp` for downloads staging).
- `bin/` holds the inference backend: `sd.exe` plus CUDA/ggml DLLs (`stable-diffusion.cpp`). Downloaded automatically from GitHub on first use.
- `models/` holds local weights (`.gguf`, `.safetensors`) and `models_manifest.json`. Missing weights and companion files (VAE, text encoders) are downloaded automatically.
- All runtime paths are relative to the exe folder; never use absolute paths.
- `src/` holds C++/Win32 sources, headers, and `.rc` manifest/resources.

## Toolchain
- Compiler: MinGW-w64 `g++` (`C:\Bin\mingw64\bin\g++.exe`), `windres`
- Build: `build.bat` -> compiles into `.cache/build/` and copies `PhotoRegen.exe` to project root.
- Run: `run.bat` -> sets `TMP`, `TEMP`, `HF_HOME`, `CACHE_DIR` to `.\.cache\` and launches `PhotoRegen.exe`.

## Architecture & File Map
- `src/main.cpp` — Win32 entry point, Common Controls v6, GDI+ init, main window loop.
- `src/vram_detector.h` / `src/vram_detector.cpp` — DXGI (`IDXGIFactory`/`IDXGIAdapter`) GPU & VRAM detection.
- `src/model_manifest.h` / `src/model_manifest.cpp` — JSON parser for `models/models_manifest.json` and local model scanner.
- `src/downloader.h` / `src/downloader.cpp` — WinHTTP async model downloader with progress callback.
- `src/inference.h` / `src/inference.cpp` — `stable-diffusion.cpp` subprocess manager with piped stdout/stderr & progress parsing.
- `src/backend_installer.h` / `src/backend_installer.cpp` — downloads latest `stable-diffusion.cpp` CUDA 12 build + CUDA runtime from GitHub, extracts into `bin/` (via `tar.exe`).
- `src/image_canvas.h` / `src/image_canvas.cpp` — GDI+ split/side-by-side comparison canvas with zoom/pan/fit-to-window.
- `src/resource.h` / `src/app.rc` / `src/app.manifest` — Win32 resources & Common Controls v6 manifest.

## Current State & Milestones
- [x] Milestone 1: Project skeleton, `.git`, `.gitignore`, `AGENTS.md`, `models/models_manifest.json`
- [ ] Milestone 2: Native Win32 window, DXGI VRAM detector, split image viewer, collapsible log panel
- [ ] Milestone 3: Inference backend integration (`stable-diffusion.cpp` wrapper + async worker + WinHTTP downloader)
- [ ] Milestone 4: `build.bat` and `run.bat` verified with clean compilation and zero linker/runtime errors

## Workflow
- Read `SESSION_MEMORY.md` at session start; update it after finishing work.
- Record every user-visible change in `CHANGELOG.md`.
- ALWAYS commit after every change, including docs-only edits, without being asked: `autocommit.bat "message"` (`build.bat` also commits on success).
