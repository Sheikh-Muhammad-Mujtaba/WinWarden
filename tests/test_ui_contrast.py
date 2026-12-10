"""Check the theme's actual foreground/background combinations (WCAG sRGB)."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'qml/Theme.qml').read_text(encoding='utf-8')
tokens = dict((name, (dark, light)) for name, dark, light in re.findall(
    r'property color (\w+): dark \? "(#[0-9a-fA-F]{6})" : "(#[0-9a-fA-F]{6})"', source))

def luminance(hex_value):
    rgb = [int(hex_value[i:i+2], 16) / 255 for i in (1, 3, 5)]
    rgb = [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055)**2.4 for x in rgb]
    return sum(a*b for a,b in zip(rgb, (0.2126, 0.7152, 0.0722)))

results = []
for theme, index in [('Dark', 0), ('Light', 1)]:
    pairs = [(fg,bg) for fg in ('textPrimary','textSecondary','textMuted','accent','success','warning','danger','info')
             for bg in ('background','surface','surfaceRaised','surfaceHover')]
    pairs += [('onAccent', 'accent')]
    pairs += [('primaryContent', bg) for bg in ('primary','primaryHover','primaryPressed')]
    for fg,bg in pairs:
        a,b = sorted([luminance(tokens[fg][index]), luminance(tokens[bg][index])])
        contrast = (b+0.05)/(a+0.05)
        assert contrast >= 4.5, f'{theme} {fg}/{bg}: {contrast:.2f}:1 fails body AA'
        results.append((theme,fg,bg,contrast))

out = ['# Theme contrast verification', '', 'Calculated from Theme.qml using WCAG sRGB relative luminance.',
       f'All {len(results)} text pairs meet the 4.5:1 body-text threshold; large text also passes.', '',
       '| Theme | Foreground | Background | Ratio |', '|---|---|---|---:|']
out += [f'| {t} | {fg} | {bg} | {c:.2f}:1 |' for t,fg,bg,c in results]
(ROOT / 'docs/UI_CONTRAST.md').write_text('\n'.join(out)+'\n', encoding='utf-8')
print(f'{len(results)} theme text pairs pass AA; minimum {min(r[3] for r in results):.2f}:1')
