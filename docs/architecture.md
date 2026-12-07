# PhotoRegen architecture

PhotoRegen is a native Win32 application written in C++17. It drives a local
[stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp) binary (`sd.exe`) to
rebuild degraded or blurry photos using image-to-image diffusion. The UI is a single
main window; all heavy work runs in child processes or background threads so the window
stays responsive.

## Components

| File | Responsibility |
| --- | --- |
| `src/main.cpp` | Win32 entry point, Common Controls v6, GDI+ startup, main window, controls, event loop |
| `src/vram_detector.*` | DXGI adapter enumeration; reads GPU name and dedicated VRAM |
| `src/model_manifest.*` | Parses `models/models_manifest.json` and scans the local `models/` folder |
| `src/downloader.*` | WinHTTP downloader with resume (`.part` files), progress callback, cancellation |
| `src/backend_installer.*` | Fetches the latest stable-diffusion.cpp CUDA 12 build and CUDA runtime, extracts into `bin/` via `tar.exe` |
| `src/inference.*` | Starts `sd.exe` with piped stdout/stderr, parses progress, sanitizes prompt arguments |
| `src/postprocess.*` | Optional upscale / smoothing of the generated image, PNG export through GDI+ |
| `src/image_canvas.*` | GDI+ canvas with split and side-by-side views, independent zoom and pan per image |
| `src/app.rc`, `src/app.manifest`, `src/resource.h` | Icon and resources, Common Controls v6 manifest |

## Data flow

1. **Startup.** `main.cpp` detects the GPU and VRAM (`vram_detector`), chooses a VRAM
   profile (for example `12 GB VRAM`) and loads the model list from the manifest.
2. **Model acquisition.** Missing weights and companion files (VAE, CLIP, T5, LLM) are
   downloaded by `downloader` into `models/`. The backend is installed into `bin/` by
   `backend_installer` on first use.
3. **Generation.** The input image is decoded with WIC, and `sd.exe` is started with the prompt,
   denoise strength, steps, CFG, seed, and VRAM-related flags (`--vae-tiling`,
   `--flash-attn on`, `--mmap`, `--offload-to-cpu`). `inference` reads progress from stdout and forwards it
   to the progress bar and log panel.
4. **Output.** The result is loaded into the right-hand canvas; "Apply to last output"
   re-runs post-processing on the previous result.

## Portability rules

- All runtime paths are resolved relative to the executable folder.
- `run.bat` points `TMP`, `TEMP`, `HF_HOME`, and `CACHE_DIR` at `.cache\` and puts `bin\`
  on `PATH`, so nothing is written to the user profile.
- `build.bat` compiles into `.cache/build/` and copies `PhotoRegen.exe` to the project root.

## Threading model

- The Win32 message loop runs on the main thread and owns all window state.
- Downloads and backend installation run on worker threads and report back with
  window messages.
- Inference runs as a child process; closing the main window cancels it so no `sd.exe`
  process is left behind.
