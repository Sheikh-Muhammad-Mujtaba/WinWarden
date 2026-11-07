"""Extract the user-supplied artwork without redrawing it (FFmpeg + Pillow)."""
import argparse
import base64
from pathlib import Path
import shutil
import subprocess

from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="The original 1536 x 1024 logo sheet")
    args = parser.parse_args()
    destination = Path(__file__).resolve().parents[1] / "assets" / "brand"
    destination.mkdir(parents=True, exist_ok=True)
    source = destination / "reference.png"
    with Image.open(args.source) as original:
        if original.size != (1536, 1024):
            parser.error("Expected the supplied 1536 x 1024 logo sheet; crop coordinates are specific to it.")
    if args.source.resolve() != source.resolve():
        shutil.copyfile(args.source, source)
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        parser.error("FFmpeg is required on PATH.")
    # Exact pixels from the upper brand lockup and lower-left application icon.
    crops = {"zeroday-logo": (1280, 416, 140, 88), "zeroday-mark": (340, 340, 208, 594)}
    for name, (width, height, x, y) in crops.items():
        png = destination / f"{name}.png"
        subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", str(source),
                        "-vf", f"crop={width}:{height}:{x}:{y}", "-frames:v", "1",
                        "-update", "1", str(png)], check=True)
        data = base64.b64encode(png.read_bytes()).decode("ascii")
        # Embedding is deliberate: vector tracing would change the supplied gradients/details.
        (destination / f"{name}.svg").write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            f'width="{width}" height="{height}" viewBox="0 0 {width} {height}">\n'
            f'  <title>ZeroDay Scanner — original supplied artwork</title>\n'
            f'  <desc>Lossless FFmpeg crop embedded as PNG; not a vector tracing.</desc>\n'
            f'  <image width="{width}" height="{height}" xlink:href="data:image/png;base64,{data}"/>\n'
            f'</svg>\n', encoding="utf-8")
    with Image.open(destination / "zeroday-mark.png") as mark:
        mark.save(destination / "zeroday.ico", sizes=[(16, 16), (24, 24), (32, 32),
                                                     (48, 48), (64, 64), (128, 128), (256, 256)])


if __name__ == "__main__":
    main()
