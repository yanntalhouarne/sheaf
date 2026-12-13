# Sheaf

![Sheaf](docs/screenshot.png)

**Sheaf** is a native PDF page workbench for [Omarchy](https://omarchy.org): merge PDFs and images, reorder pages by keyboard or drag-and-drop, rotate, duplicate, delete, extract, split, and compress locally — without uploading private files or modifying originals.

Built in C++20 and Qt Quick on `poppler-qt6`, `libqpdf`, and Ghostscript (`gs`), following the active Omarchy theme, Hyprland corner rounding, and system language live.

## Features

- **Visual page grid:** Asynchronous off-thread thumbnail rendering with responsive zoom (`+`/`-`/`0`), multi-selection, and instant zero-flicker rotation.
- **Mix PDFs and images:** Open or drag-and-drop multiple PDFs and images (PNG, JPEG, WebP, BMP, TIFF) into one unified document.
- **Full-page preview:** Press `Space` (or double-click any page) for a high-resolution preview with live rotation and page stepping.
- **Split & extract:** Extract selected pages into a new PDF, split right after the focused page, split one PDF per page, split every N pages, or split by custom ranges (`1-3, 4-6, 7`).
- **Local compression:** Shrink scans and large PDFs with `Smallest (72 dpi)`, `Balanced (150 dpi)`, or `Print quality (300 dpi)` presets via Ghostscript, reporting exact before/after size savings.
- **Safe by default:** Unlimited-feel undo/redo (100 steps), content-based dirty tracking, unsaved-change prompt on quit, and atomic saves via `QSaveFile` (`setDirectWriteFallback(false)`). Original files are never silently overwritten.
- **Headless CLI for scripts & agents:** Every operation runs without a display (`--json` supported), plus a bundled agent skill (`sheaf skill install`).

## Keyboard Shortcuts

| Keys | Action |
| --- | --- |
| `O` / `Ctrl+O` | Open PDFs or images |
| `A` | Add (append) PDFs or images |
| `Arrows` / `H` `J` `K` `L` | Move focus across pages |
| `Space` / `Return` | Preview focused page |
| `X` / `Ctrl+A` / `Esc` | Toggle selection / select all / clear selection |
| `R` / `Shift+R` | Rotate clockwise / counterclockwise |
| `[` / `]` or `Shift+Left` / `Shift+Right` | Move selected pages earlier / later |
| `D` | Duplicate selected pages |
| `Delete` / `Backspace` | Remove selected pages |
| `E` | Extract selected pages to a new PDF |
| `Shift+S` | Open Split PDF dialog |
| `C` | Open Compress PDF dialog |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `+` / `-` / `0` | Zoom thumbnails in / out / reset |
| `?` | Show or hide shortcuts |
| `Q` / `Ctrl+Q` | Quit (prompts if there are unsaved changes) |

## Command Line

All CLI commands run headless without a display, exit `0` on success or `1` with an error on `stderr`, and support `--json`:

```bash
sheaf info report.pdf --json
sheaf merge cover.png report.pdf appendix.pdf -o combined.pdf --json
sheaf extract combined.pdf --pages 1,3-5,2r90,end -o trimmed.pdf --json
sheaf rotate scan.pdf --degrees 90 --pages 2,4-6 -o fixed.pdf --json
sheaf split combined.pdf -o ./parts --every 2 --json
sheaf split combined.pdf -o ./parts --ranges "1-3, 4-6, 7" --json
sheaf compress scan.pdf -o small.pdf --preset ebook --json
sheaf render report.pdf -o ./previews --pages 1-2 --width 1200 --json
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
