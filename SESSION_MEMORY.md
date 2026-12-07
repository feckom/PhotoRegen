# Session memory
Read at the start of a session, update at the end. Architecture is in `AGENTS.md`.

## 2026-12-03
- User communicates in Slovak.
- Done: two-panel view, red progress bar, bold Generate button, local git, auto-commit, changelog.
- Built successfully into PhotoRegen.exe. Pending: visual check of the UI by the user.
- Reported: input image not shown after loading. Switched loader to WIC; user confirmation pending.

## 2026-12-06
- Audited codebase and fixed bugs in `inference.cpp`, `downloader.cpp`, `image_canvas.cpp`, `main.cpp`, and `postprocess.cpp`.
- Built cleanly with zero warnings into `PhotoRegen.exe` and committed.

## 2026-12-07
- Source and target images now have separate zoom/pan state (`image_canvas.cpp`). Wheel zooms the image under the cursor, drag pans it, right double-click resets it. Built and committed.
- Published-project prep: added README, docs/architecture.md, screenshot, tightened .gitignore. No secrets found in tracked files. Repo: https://github.com/feckom/PhotoRegen (private).
- Localization pass: only Slovak left in source was in `downloader.cpp`; now English. Added MIT `LICENSE` (holder: feckom). Third-party licenses (ggml MIT, CUDA EULA, model weights) noted in README.
