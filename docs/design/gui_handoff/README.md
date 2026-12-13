# GUI handoff

Unpacked from `relic-gui-handoff.zip` (third revision, the one with the 1200 × 760 reference).
`GUI_HANDOFF.md` and `reference/` are kept exactly as delivered.

One change from the archive's layout: the archive's `assets/cbcb_logo_pink.png` is the only file
that ships, so it lives with the other shipped resources at `resources/images/cbcb_logo_pink.png`
and is embedded through BinaryData (`source/gui/CMakeLists.txt`). It is byte-identical to the
delivered file; it was moved, not re-exported.

`reference/` is design reference only. Nothing in it is compiled in or shipped.

What the editor does with this handoff, and every control that has no parameter to bind to yet, is
recorded in `docs/GUI_PARAMETER_REVIEW.md`.
