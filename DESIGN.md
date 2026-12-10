# ZeroDay Scanner interface direction

Reading this as: a Windows security investigation workspace for technically capable users, in an evidence-first editorial control-room style, dial ENERGY 2 / RHYTHM 2 / MOTION 1.

## Identity

Quiet, exact and accountable. The interface should feel like a place to inspect evidence, not a threat-themed marketing dashboard. It must distinguish observations, coverage gaps, user decisions and destructive actions without dramatizing them.

## System

- Palette: neutral ink surfaces with light teal for focus and data accents, plus a darker teal with white content for filled actions. Semantic green, amber and red always appear with text or an icon.
- Typography: bundled IBM Plex Sans for interface text because its open forms remain readable in dense Windows layouts. Consolas is reserved for paths, hashes and command output.
- Layout: compact, left-aligned and content-led. Pages use a strong title, a bounded description, then evidence and actions in the order a reviewer needs them.
- Navigation: collapse the sidebar before it competes with evidence content. Scroll tracks have reserved space and never overlay selected or focused items.
- Surfaces: mostly flat with one-pixel boundaries. Radius separates controls, panels and dialogs without turning every element into a pill.
- Motion: 120-200 ms state transitions only. Reduced-motion removes them. Scrolling, scanning and evidence review never depend on animation.
- Motif: a precise teal focus edge and small framed icon field identify the current action or status. It is a state signal, not decoration.

## Decision reasons

- Teal is the single accent family because it already belongs to the product and stays distinct from warning and danger states. Focus accents and filled actions use separate accessible tones.
- Dark mode is the default because prolonged inspection benefits from a low-luminance workspace; the complete light theme remains one click away.
- Dense spacing supports data-heavy investigation, while section gaps separate decisions from evidence.
- Cards are used only to group a coherent status, action set or evidence region. Rows and tables remain the default for repeated data.
- IBM Plex Sans stays because replacing a bundled, tested font would add distribution risk without improving the product identity.
