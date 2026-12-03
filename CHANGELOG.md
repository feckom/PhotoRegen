# Changelog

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
