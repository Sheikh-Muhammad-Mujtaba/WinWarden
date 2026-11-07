# Original supplied artwork

`reference.png` is the user's supplied 1536 × 1024 logo sheet. The former hand-drawn
approximations have been replaced by lossless FFmpeg crops:

- `zeroday-logo.png`: upper brand lockup, crop `1280:416:140:88`.
- `zeroday-mark.png`: lower-left application icon, crop `340:340:208:594`.
- Matching SVGs embed those PNG pixels to preserve the original design. They are
  self-contained SVG image containers, **not editable vector outlines**.
- `zeroday.ico`: Windows icon sizes generated from the original application icon.

The app loads the PNGs directly; no SVG plugin is needed for its logo. Preserve
aspect ratio when displaying them. No background removal, recoloring, or tracing
has been applied.

Reproduce with Python/Pillow and FFmpeg on PATH:

```powershell
python scripts/prepare_brand.py assets/brand/reference.png
```
