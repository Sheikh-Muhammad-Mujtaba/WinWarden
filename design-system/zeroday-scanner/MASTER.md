# ZeroDay Scanner design system

Project: ZeroDay Scanner  
Platform: Windows desktop, Qt 6 Quick/QML  
Design dials: variance 4/10, motion 2/10, density 8/10  
Antislop dials: ENERGY 2 / RHYTHM 2 / MOTION 1

## Direction

An evidence-first investigation workspace. It should feel quiet, exact and accountable rather than theatrical. The UI supports prolonged inspection of dense local data, makes coverage limits visible, and keeps destructive actions separate from read-only analysis.

## Color

Use the semantic tokens in `qml/Theme.qml`. Neutral ink surfaces carry the workspace. Light teal marks focus and data accents. Filled actions use darker teal with white content. Green, amber and red communicate supported semantic states and always appear with text or an icon.

Do not add per-screen color literals, blue-purple gradients, decorative glows or low-contrast gray text.

## Type

Use the bundled IBM Plex Sans for interface text. Its open forms stay readable at the app's dense desktop scale and it is already included in distribution checks. Use Consolas only for paths, hashes, addresses and command output. Keep the 12, 13, 14, 18, 24 and 30 px type roles defined in `Theme.qml`.

## Layout

- Use a 4/8 px spacing rhythm and the shared density-aware tokens.
- Put the page title and bounded description first, followed by the user's next decision and then supporting evidence.
- Use cards only for a coherent status, action set or evidence region. Use virtualized rows and tables for repeated data.
- Keep one primary action per decision region. Secondary actions stay visually quieter.
- Preserve the 840 x 640 minimum, 1120 px sidebar boundary and tested high-DPI behavior.
- Reserve scrollbar tracks so selection and focus surfaces never sit beneath a thumb.

## Surfaces and icons

Panels stay flat with a one-pixel boundary. Small, medium and large radii distinguish controls, panels and dialogs. The existing themed SVG icon family stays in place because its consistent stroke supports fast recognition. A framed icon field may mark one status per card; it must represent real state or content.

## Interaction and motion

Use 120-200 ms color or opacity transitions for hover, press, focus and state replacement. Do not animate layout geometry. Reduced-motion removes transitions. Every control needs a visible focus state, accessible name, hover, pressed and disabled state. Loading work longer than 300 ms needs progress feedback and duplicate actions must disable while running.

## Copy

Use direct evidence language. Do not claim that an observation proves compromise. Name coverage gaps and recovery paths. Buttons describe the exact action, such as `Start quick scan`, `Open scan center` or `Export report`.

## Decision reasons

- Teal remains the single accent because it belongs to the existing product and stays distinct from warning and danger states.
- Dark mode is the default for prolonged inspection; the complete light theme remains one click away.
- Dense spacing supports data-heavy investigation, while larger section gaps separate decisions from evidence.
- IBM Plex Sans remains because replacing a bundled, tested font adds distribution risk without improving identity.
- Motion stays minimal so it communicates cause and effect without distracting from live scan progress.

## Pre-delivery checks

- Run QML lint, the desktop build, CTest and schema tests.
- Render both themes at compact, regular and high-DPI sizes.
- Verify keyboard traversal, visible focus, Escape handling and reduced motion.
- Recalculate contrast for all semantic text and surface pairs.
- Confirm empty, loading, partial, cancelled and error states remain truthful.
