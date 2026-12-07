# Changelog

## 2026-12-07 (localization and license)
### Changed
- Remaining Slovak comments and error messages in the downloader are now English.
### Added
- MIT License (`LICENSE`), with third-party licenses documented in `README.md`.

## 2026-12-07 (documentation)
### Added
- `README.md` with features, stack, installation, configuration, usage, screenshot, and known limitations.
- `docs/architecture.md` with the component map, data flow, portability rules, and threading model.
- `docs/screenshots/main-window.png`, captured from the running application.
### Changed
- `.gitignore` covers DLLs, `*.part` downloads, weights anywhere in the tree, editor folders, and common secret file names.

## 2026-12-07
### Changed
- Source and target images have independent zoom and pan. Mouse wheel zooms, dragging pans, and double-clicking the right mouse button resets only the image under the cursor (or clicked).

## 2026-12-06
### Fixed
- Inference subprocess now drains remaining stdout/stderr output on exit so final error lines are not lost, and sanitizes quotes/newlines in prompts passed to `sd.exe`.
- Downloader recovers from HTTP 416 (stale `.part` file) by restarting from byte 0, and checks for disk write errors.
- Image canvas now focuses on click so mouse-wheel zoom works, guards against minimized (0x0) paint, and validates bitmap stride.
- Main window cancels running inference/downloads on close (no zombie `sd.exe`), removes the 30 KB log console limit, accepts `,` as decimal separator in CFG, and validates that the input image exists before launching `sd.exe`.
- Post-processing checks bitmap allocation status and stride validity.

## 2026-12-03
### Fixed
- Input image is decoded with WIC (adds WEBP support); decoding failures are written to the log.
### Changed
- Side-by-side view always shows two panels (input and generated), with placeholders when empty.
- Progress bar is red, matching the Generate / Rebuild button.
- Generate / Rebuild button text is bold.

### Added
- Local git repository with automatic commit after a successful build (`autocommit.bat`).
- `SESSION_MEMORY.md` and `CHANGELOG.md`.
