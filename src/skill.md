---
name: sheaf
description: >
  Merge, split, reorder, rotate, extract, render, and compress PDFs (and turn
  images into PDF pages) from the command line with Sheaf, without a display.
---

# Sheaf CLI

Every command below runs headless (`--json` supported, exits `0` on success or `1` with an error on stderr) and saves atomically without mutating original files.

## Commands

- Inspect a PDF or image:
  `sheaf info report.pdf --json`
- Extract text or search inside a PDF:
  `sheaf text report.pdf --pages 1-3 --json`
  `sheaf search report.pdf "invoice" --json`
- Merge PDFs and/or images (PNG, JPG, WebP, BMP, TIFF) into one PDF:
  `sheaf merge cover.png report.pdf appendix.pdf -o combined.pdf --json`
- Extract, reorder, duplicate, or rotate pages (`1`-based, `end` supported, optional `r90`/`r180`/`r270` suffix):
  `sheaf extract combined.pdf --pages 1,3-5,2r90,end -o trimmed.pdf --json`
- Rotate all or specific pages:
  `sheaf rotate scan.pdf --degrees 90 --pages 2,4-6 -o fixed.pdf --json`
- Split into multiple PDFs:
  `sheaf split combined.pdf -o ./parts --every 2 --json`
  `sheaf split combined.pdf -o ./parts --ranges "1-3, 4-6, 7" --json`
- Compress a PDF (`screen` = 72 dpi, `ebook` = 150 dpi, `printer` = 300 dpi):
  `sheaf compress scan.pdf -o small.pdf --preset ebook --json`
- Render pages to PNG:
  `sheaf render report.pdf -o ./previews --pages 1-2 --width 1200 --json`
- List saved signatures or stamp a signature / date / text / checkmark onto a PDF:
  `sheaf signatures --json`
  `sheaf sign contract.pdf -o signed.pdf --signature "Yann" --page 1 --x 0.3 --y 0.82 --json`
  `sheaf sign contract.pdf -o dated.pdf --date --page 1 --x 0.75 --y 0.82 --json`
- Open in the GUI:
  `sheaf open report.pdf`
