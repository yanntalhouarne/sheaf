# Sheaf

![Sheaf — Read Mode](docs/screenshot-read.png)
![Sheaf — Pages Mode](docs/screenshot.png)

**Sheaf** is a native PDF viewer, signer, and page workbench for [Omarchy](https://omarchy.org): read, search, sign & fill forms, copy text, navigate outlines, merge PDFs and images, reorder pages by keyboard or drag-and-drop, rotate, duplicate, delete, extract, split, and compress locally — without uploading private files or modifying originals.

Built in C++20 and Qt Quick on `poppler-qt6`, `libqpdf`, and Ghostscript (`gs`), following the active Omarchy theme, Hyprland corner rounding, and system language live.

## Features

- **Everyday PDF reader (`Read` mode):** Opening a single PDF launches straight into a fast continuous vertical reader with smooth trackpad pinch-to-zoom, 2D two-finger horizontal/vertical panning (`Shift+Scroll` and middle-drag supported too), `Ctrl+Scroll` zoom (`40%–400%`, Fit Width / Fit Page), collapsible **Outline / Table of Contents** (`T`), full-document async **`Ctrl+F` search** with accent match highlights, **drag-to-select text + `Ctrl+C` copy**, and quick **Go to page** (`G`).
- **Built-in Sign & Fill (`S`):** Draw a signature with mouse/trackpad, type a styled signature, or import a PNG/scan (auto-strips paper background), plus reuse any signatures already saved by Omarchy's Signed app. Click anywhere to place **Signatures**, editable **Text**, **Today's Date**, or vector **Checkmarks (`✓`)**, drag to move/resize, and save as vector-sharp PDF Form XObjects without degrading underlying text.
- **Visual page workbench (`Pages` mode):** Press `Tab` anytime to flip into the responsive thumbnail grid — drag-and-drop or keyboard-reorder pages, multi-select, rotate with instant zero-flicker feedback, duplicate, delete, or reverse page order.
- **Mix PDFs and images:** Open or drag-and-drop multiple PDFs and images (PNG, JPEG, WebP, BMP, TIFF) into one unified document.
- **Split & extract:** Extract selected pages into a new PDF, split right after the focused page, split one PDF per page, split every N pages, or split by custom ranges (`1-3, 4-6, 7`).
- **Local compression:** Shrink scans and large PDFs with `Smallest (72 dpi)`, `Balanced (150 dpi)`, or `Print quality (300 dpi)` presets via Ghostscript, reporting exact before/after size savings.
- **Safe by default:** 100-step undo/redo, content-based dirty tracking, unsaved-change prompt on quit, and atomic saves via `QSaveFile` (`setDirectWriteFallback(false)`). Original files are never silently overwritten.
- **Headless CLI for scripts & agents:** Every operation runs without a display (`--json` supported), plus a bundled agent skill (`sheaf skill install`).

## Keyboard Shortcuts

| Keys | Action |
| --- | --- |
| `Tab` | Switch between `Pages` and `Read` modes |
| `O` / `Ctrl+O` | Open PDFs or images |
| `A` | Add (append) PDFs or images |
| `Ctrl+F` | Find text in document (`Enter` / `Shift+Enter` next / previous) |
| `S` | Toggle Sign & Fill mode (signatures, text, date, checkmarks) |
| `T` / `G` / `F` | Toggle outline / Go to page / Toggle Fit width & Fit page |
| `Ctrl+C` / `Ctrl+Shift+C` | Copy selected text / Copy full page text |
| `Arrows` or `H` `J` `K` `L` | Scroll (Read) or move focus (Pages) |
| `Space` / `PgUp` / `PgDn` | Read page (Pages) / Scroll by screen (Read) |
| `X` / `Ctrl+A` / `Esc` | Toggle selection / select all / clear or exit |
| `R` / `Shift+R` | Rotate clockwise / counterclockwise |
| `[` / `]` or `Shift+Left` / `Shift+Right` | Move selected pages earlier / later |
| `D` / `Delete` | Duplicate / Remove selected pages |
| `E` / `Shift+S` / `C` | Extract / Split / Compress PDF |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `+` / `-` / `0` / Pinch / `Ctrl+Scroll` | Zoom in / out / reset |
| `?` / `Q` | Show shortcuts / Quit (prompts if unsaved) |

## Command Line

All CLI commands run headless without a display, exit `0` on success or `1` with an error on `stderr`, and support `--json`:

```bash
sheaf info report.pdf --json
sheaf text report.pdf --pages 1-3 --json
sheaf search report.pdf "invoice" --json
sheaf merge cover.png report.pdf appendix.pdf -o combined.pdf --json
sheaf extract combined.pdf --pages 1,3-5,2r90,end -o trimmed.pdf --json
sheaf rotate scan.pdf --degrees 90 --pages 2,4-6 -o fixed.pdf --json
sheaf split combined.pdf -o ./parts --every 2 --json
sheaf split combined.pdf -o ./parts --ranges "1-3, 4-6, 7" --json
sheaf compress scan.pdf -o small.pdf --preset ebook --json
sheaf render report.pdf -o ./previews --pages 1-2 --width 1200 --json
sheaf signatures --json
sheaf sign contract.pdf -o signed.pdf --signature "Primary" --page 1 --x 0.3 --y 0.82 --json
sheaf sign contract.pdf -o dated.pdf --date --page 1 --x 0.75 --y 0.82 --json
sheaf skill install
```

## Build & Test

Dependencies on Arch / Omarchy: `cmake`, `qt6-base`, `qt6-declarative`, `qt6-svg`, `qt6-wayland`, `poppler-qt6`, `qpdf`, and `ghostscript`.

```bash
./bin/build
./bin/test -V
cmake --install build --prefix ~/.local
```

## License

MIT License — see [LICENSE](LICENSE). Starter architecture and `PortalFilePicker` adapted from the Omarchy app templates and [Omacut](https://github.com/omacom/omacut) (MIT).
