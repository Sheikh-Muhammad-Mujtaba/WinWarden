# Interface redesign

## Audit before edits

High: action states and focus were inconsistent; drive capacity was hidden;
the primary action competed with inactive tiles; progress lacked context.
Files had no search, sort, selection or hash-copy workflow. Findings lacked
filters and a focused evidence view. Status was scattered and the profile
claimed an administrator identity that the backend did not establish.
Contrast, reduced motion and localization were not verified.

Medium: one 1,450-line QML file repeated styling and instantiated every page.
Promotional headers displaced investigation content. Typography, spacing,
radii and icon meanings varied. Nested scrolling and compact navigation
made navigation harder. Settings lacked grouping and reset. Empty states,
tooltips and keyboard actions were inconsistent.

Verification gap: the previous screenshots did not reproduce the reported
header overlap, but showed overly tall content. Previous tests covered 100%
and 150%, not 125%/200% or the new table and command interactions.

## Decisions

- Ink surfaces and teal accent; dark by default, with an equally complete light theme.
- Bundled IBM Plex Sans (OFL), Lucide 0.468.0 vector icons (ISC).
- Preserve the user's original raster brand mark. Navigation and controls use vectors.
- Minimum 840 x 640 logical pixels permits the requested below-900 compact layout.
- Unknown scan totals remain indeterminate; no guessed ETA or fabricated trends.
- Severity expresses review priority, not a malware diagnosis. Evidence remains visible.
- File actions retain the backend identity, content and journal checks. Deletion is
  irreversible; undo is offered only for reversible dispositions.

## Step 1 — shared design foundation

Added Theme.qml with runtime palettes, bundled typography, spacing, shape,
layout, motion and semantic tokens. Existing screens are migrated in step 3.
