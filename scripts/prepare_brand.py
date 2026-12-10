"""Build WinWarden's brand files from the two supplied images (Pillow only).

Sources (supplied by the owner, 2026-12-11, transparent backgrounds):
  assets/brand/winwarden-mark-source.webp      castle "W" mark with keyhole, 1024 x 1024
  assets/brand/winwarden-wordmark-source.webp  lockup; only its "WinWarden" lettering is used,
                                               because its shield symbol resembles the Windows
                                               logo and Windows Defender's shield.
Outputs in assets/brand: winwarden-mark.png/.svg, winwarden-logo.png, winwarden.ico, and
dark-background variants (*-dark.*). The light files are the supplied pixels cropped, scaled
and placed. The dark files recolor them (owner request, 2026-12-11): the deep teal body
becomes the light teal, the light-teal keyhole becomes white, and dark lettering becomes the
app's light text colour, keeping every pixel's transparency so edges stay smooth.
"""
import base64
from pathlib import Path

from PIL import Image

BRAND = Path(__file__).resolve().parents[1] / "assets" / "brand"
ALPHA_FLOOR = 16          # ignore near-transparent edge noise when measuring content
MARK_SIZE = 512           # square app icon in the UI and reports
MARK_FILL = 0.92          # mark width as a share of the square
TEXT_START = 500          # the lettering starts right of the shield in the wordmark source
LOGO_HEIGHT = 480
LOGO_MARK_HEIGHT = 300
LOGO_TEXT_HEIGHT = 128
LOGO_GAP = 56
LOGO_PAD = 64
DEEP_TEAL = (0x00, 0x6B, 0x5F)      # light-theme primary
LIGHT_TEAL = (0x52, 0xD6, 0xBC)     # dark-theme accent
WHITE = (0xFF, 0xFF, 0xFF)
LIGHT_TEXT = (0xF2, 0xF5, 0xF6)     # dark-theme text on the app's dark surfaces
ICO_SIZES = [(16, 16), (20, 20), (24, 24), (32, 32), (40, 40), (48, 48), (64, 64), (128, 128), (256, 256)]


def content(image):
    """Crop to the visible pixels."""
    alpha = image.getchannel("A").point(lambda a: 255 if a > ALPHA_FLOOR else 0)
    return image.crop(alpha.getbbox())


def fit(image, width=None, height=None):
    scale = (width / image.width) if width else (height / image.height)
    return image.resize((round(image.width * scale), round(image.height * scale)), Image.LANCZOS)


def luminance(rgb):
    r, g, b = (c / 255 for c in rgb)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def recolor(image, dark_to, light_to):
    """Pixels darker than the midpoint between the two teals take `dark_to`, lighter ones
    `light_to`; alpha is kept as supplied."""
    split = (luminance(DEEP_TEAL) + luminance(LIGHT_TEAL)) / 2
    out = image.copy()
    pixels = out.load()
    for y in range(out.height):
        for x in range(out.width):
            r, g, b, a = pixels[x, y]
            if a:
                pixels[x, y] = (*(dark_to if luminance((r, g, b)) < split else light_to), a)
    return out


def save_mark(mark, suffix):
    square = Image.new("RGBA", (MARK_SIZE, MARK_SIZE), (0, 0, 0, 0))
    scaled = fit(mark, width=round(MARK_SIZE * MARK_FILL))
    square.alpha_composite(scaled, ((MARK_SIZE - scaled.width) // 2, (MARK_SIZE - scaled.height) // 2))
    square.save(BRAND / f"winwarden-mark{suffix}.png", optimize=True)
    square.save(BRAND / f"winwarden{suffix}.ico", sizes=ICO_SIZES)


def save_logo(mark, text, suffix):
    logo_mark = fit(mark, height=LOGO_MARK_HEIGHT)
    logo_text = fit(text, height=LOGO_TEXT_HEIGHT)
    width = LOGO_PAD * 2 + logo_mark.width + LOGO_GAP + logo_text.width
    logo = Image.new("RGBA", (width, LOGO_HEIGHT), (0, 0, 0, 0))
    logo.alpha_composite(logo_mark, (LOGO_PAD, (LOGO_HEIGHT - logo_mark.height) // 2))
    logo.alpha_composite(logo_text, (LOGO_PAD + logo_mark.width + LOGO_GAP, (LOGO_HEIGHT - logo_text.height) // 2))
    logo.save(BRAND / f"winwarden-logo{suffix}.png", optimize=True)


def main():
    mark = content(Image.open(BRAND / "winwarden-mark-source.webp").convert("RGBA"))
    dark_mark = recolor(mark, LIGHT_TEAL, WHITE)
    save_mark(mark, "")
    save_mark(dark_mark, "-dark")

    data = base64.b64encode((BRAND / "winwarden-mark.png").read_bytes()).decode("ascii")
    # Embedding keeps the supplied pixels exactly; this is an image container, not a tracing.
    (BRAND / "winwarden-mark.svg").write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        f'width="{MARK_SIZE}" height="{MARK_SIZE}" viewBox="0 0 {MARK_SIZE} {MARK_SIZE}">\n'
        f'  <title>WinWarden</title>\n'
        f'  <image width="{MARK_SIZE}" height="{MARK_SIZE}" xlink:href="data:image/png;base64,{data}"/>\n'
        f'</svg>\n', encoding="utf-8")

    wordmark = Image.open(BRAND / "winwarden-wordmark-source.webp").convert("RGBA")
    text = content(wordmark.crop((TEXT_START, 0, wordmark.width, wordmark.height)))
    save_logo(mark, text, "")
    save_logo(dark_mark, recolor(text, LIGHT_TEXT, LIGHT_TEXT), "-dark")


if __name__ == "__main__":
    main()
