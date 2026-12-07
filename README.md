# PhotoRegen

**PhotoRegen** is a native Windows 11 desktop application that rebuilds blurry, degraded, or
low-quality photos with local AI image-to-image generation. Everything runs on your own
machine: no cloud service, no account, and no uploads. It is tuned for NVIDIA GPUs with
about 6 GB of VRAM and scales its memory settings to larger cards.

![PhotoRegen main window](docs/screenshots/main-window.png)

## Features

- **Image-to-image rebuild** from a single input image, with denoise strength, steps, CFG,
  seed, and positive/negative prompts.
- **Model picker** with three bundled presets: FLUX.1-dev (GGUF Q4_K), Z-Image-Turbo
  (GGUF Q4_K), and SDXL Turbo (FP16). Missing weights and companion files (VAE, CLIP, T5,
  LLM) are downloaded automatically with resume support.
- **Automatic GPU and VRAM detection** through DXGI, with a VRAM profile that picks the
  memory-saving options (VAE tiling, text encoder on CPU, flash attention, offload to CPU).
- **Split and side-by-side comparison** of the original and rebuilt image, with independent
  zoom and pan for each (mouse wheel zooms, drag pans, right double-click resets).
- **Post-processing** on the result: upscale ×2 or ×4 and optional smoothing, re-applicable
  to the last output.
- **Drag and drop** input images, or use Browse. WebP and other formats supported by
  Windows Imaging Component are accepted.
- **Log panel** with live progress from the inference backend, and a Copy Log button.
- **Portable layout:** everything lives inside the project folder.

## Technology stack

| Area | Technology |
| --- | --- |
| Language | C++17 (MinGW-w64 g++, `-static`) |
| UI | Win32 API, Common Controls v6, DWM dark title bar |
| Graphics | GDI+ (rendering, PNG export), Windows Imaging Component (decoding) |
| GPU detection | DXGI |
| Networking | WinHTTP (resumable downloads, backend download) |
| Inference | [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp) (`sd.exe`, CUDA 12 build) run as a child process |
| Build | `build.bat` (windres + g++), `run.bat` launcher, `autocommit.bat` for local git commits |

## Architecture overview

The main window owns all UI state. Downloads, backend installation, inference, and
post-processing run on worker threads and report back to the window with `PostMessage`.
Inference is a separate `sd.exe` process whose output is parsed for progress; closing the
window terminates it.

See [docs/architecture.md](docs/architecture.md) for the component map, data flow, and
portability rules.

## Requirements

- Windows 11 (64-bit)
- NVIDIA GPU with a CUDA 12-compatible driver. The bundled backend is CUDA-based.
- Free disk space for the backend and the models you choose. The FLUX and Z-Image presets each
  pull several gigabytes of companion files.
- MinGW-w64 GCC to build from source (see below).

## Installation

### 1. Get the source

```bat
git clone https://github.com/feckom/PhotoRegen.git
cd PhotoRegen
```

### 2. Install the compiler (only needed to build)

PhotoRegen is built with MinGW-w64 g++. `build.bat` looks for it in `C:\Bin\mingw64\bin`,
then `C:\msys64\mingw64\bin`, then on `PATH`.

### 3. Build

```bat
build.bat
```

This compiles into `.cache\build\` and copies `PhotoRegen.exe` to the project folder. On
success it also creates a local git commit through `autocommit.bat`.

### 4. Run

```bat
run.bat
```

`run.bat` points `TMP`, `TEMP`, `HF_HOME`, and `CACHE_DIR` at `.cache\` and adds `bin\` to
`PATH`, then starts `PhotoRegen.exe`. If the exe is missing it runs `build.bat` first.

On first use, the app downloads the inference backend into `bin\` and the selected model
into `models\`. These downloads are large, and an interrupted download resumes from the
`.part` file the next time you start it.

## Configuration

### Models

Model presets are defined in [`models/models_manifest.json`](models/models_manifest.json).
Each entry lists the main weights file, its download URL, and optional companion files
(`vae_*`, `clip_l_*`, `t5xxl_*`, `llm_*`), plus defaults for steps, CFG, and denoise.
To add a model, add an entry with the same fields. Weights are fetched from their Hugging Face
repositories and remain under the licenses those repositories specify.

### VRAM profiles

The VRAM profile dropdown controls the memory-saving flags passed to `sd.exe`:

| Flag | Effect |
| --- | --- |
| `--vae-tiling` | Decodes the image in tiles to lower peak VRAM |
| `--backend te=cpu` | Runs the text encoders on the CPU |
| `--offload-to-cpu` | Keeps weights in system RAM and loads them to VRAM only when needed |
| `--flash-attn on` | Lower attention memory use and faster inference |
| `--mmap` | Memory-maps weights to reduce peak RAM when offloading |

The app detects the GPU and selects a tier automatically (the log shows the choice). You can
override each checkbox manually.

### Paths

All paths are relative to the folder that contains `PhotoRegen.exe`. Nothing is written
outside the project folder.

## Usage

1. Choose a model in **Model**. Click **Download** if it is not yet installed.
2. Drop an image onto **Input Image** or click **Browse...**.
3. Adjust the prompts, **Denoise**, **Steps**, and **CFG**. Lower denoise keeps more of the
   original image; higher denoise rebuilds more detail.
4. Click **Generate / Rebuild**. Progress appears in the bar and the log panel. **Cancel**
   stops the run.
5. Compare the result in the right panel. **Toggle Split / Side View** changes the layout.
   **Toggle Log Console** shows or hides the log.
6. Optionally choose an upscale factor and **Smooth**, then click **Apply to last output**.
7. Click **Save...** to write the result to disk as PNG.

## Screenshots

The screenshot above was taken from the running application on Windows 11 with the default
FLUX.1-dev preset selected, before any image was loaded or generated. It shows the controls,
the empty comparison panels, and the startup log that reports the detected GPU
(NVIDIA GeForce RTX 3060, 11.83 GB VRAM) and the chosen VRAM profile.

Screenshots are stored in [`docs/screenshots/`](docs/screenshots/).

## Known limitations

- **Windows only.** The UI uses the Win32 API directly. There is no Linux or macOS build.
- **NVIDIA/CUDA only.** The downloaded backend is a CUDA 12 build, so AMD and Intel GPUs are
  not supported.
- **Large downloads.** The models and backend total several gigabytes. Download time depends
  on your connection.
- **Generation quality varies.** Results depend on the model, prompt, denoise value, and input.
  Very low denoise changes little, and high denoise can alter faces and details.
- **Not yet verified end to end in this release.** The build and launch were checked, but a
  full generation run was not part of the publishing check because the model weights are
  several gigabytes and were not downloaded.
- **Third-party output stays in its original language.** Messages printed by `sd.exe` and
  other external tools are shown as the tools emit them.

## Project structure

```
PhotoRegen/
├── src/                 C++ sources, headers, resources
├── models/              models_manifest.json (weights are downloaded here, not committed)
├── docs/                architecture notes and screenshots
├── build.bat            compile to PhotoRegen.exe
├── run.bat              portable launcher
├── autocommit.bat       local git commit helper
├── AGENTS.md            contributor and workflow notes
└── CHANGELOG.md         user-visible changes
```

## License

PhotoRegen is released under the [MIT License](LICENSE). Copyright (c) 2026 feckom.

Third-party components keep their own licenses:

- **Inference backend** (`stable-diffusion.cpp`, downloaded into `bin\` at runtime). It
  bundles ggml (MIT), and libwebp, libwebm, and CUTLASS (BSD-style). Their notices ship next
  to the binaries in `bin\`.
- **CUDA runtime DLLs** (downloaded with the backend) are governed by the NVIDIA CUDA EULA.
- **AI model weights and companion files** (downloaded from Hugging Face) are *not* covered by
  the MIT License. Each model has its own license, often with non-commercial or attribution
  terms. Check the model card on its Hugging Face page before use or redistribution.

## Contributing

Build with `build.bat` and check that it completes without warnings. Record each user-visible
change in `CHANGELOG.md`.
