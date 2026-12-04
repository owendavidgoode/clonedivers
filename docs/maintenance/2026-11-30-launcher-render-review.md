# Launcher preview render review

Root executed the pinned local Windows review build through its existing
`--ui-render-all` API. This preview mode uses `PreviewForgeHost`, bypasses the
normal instance lock and does not mutate saved preferences. The existing
installed launcher was left running and untouched. No Computer Use fallback,
real install, account synchronization, network setup or deployment occurred.

Evidence: `C:/Users/goode/Clonedivers-QA/launcher-visual-20261130-cache`.
The executable SHA256 is
`2b0ca5cb5fbd5e94ddff4dc3d42ae74208e64bf5e193bbdf8593dbf370403dce`.
All 34 expected PNGs (17 presets at 100% and 150% render scale) were produced,
stderr is empty, stdout reports completion, and the render process exited.
The real preference file remains SHA256
`d2a816172786d5c30e57d9d9e0a94e40c66fdbb9abcb9bf3c1c73d1afdc48796`,
matching the saved post-consolidation value.

Root reviewed both scales for Customize, Advanced Customize, Settings and all
four setup steps. Controls and text fit the captured viewports; Advanced's
partially visible preceding row is within its intentionally scrolled content.
The support report is intentionally scrollable. Individual image hashes and
findings are in `root-layout-review.json`.

One concrete inconsistency was reproduced: setup step 4 recommends Full at
12 GB+ VRAM and High at 8–11 GB, while Customize reflects the current advisor's
Full threshold above 18 GB VRAM with at least 40 GB RAM, and High at 8–18 GB.
The release reviewer owns the correction and subsequent focused build/renders.
These original images remain the before evidence.

This qualifies only preview layout at the captured render scales. It does not
qualify actual cache/account/install status, OS DPI switching, keyboard
navigation, screen reader output, tray behavior, Linux runtime or release.
