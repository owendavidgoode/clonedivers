# Run61 picker opening: observed limit and proposed keyboard route

Run61's saved hover, 0.1-second physical click and 0.4-second physical click aftermath all show a closed yellow `MELEE: NONE` box. The independent image review is `D:/ClaudeWork/qa/v230-holistic/run61-picker-visual-peer-review.json`. This proves rendering/hover and failed opening in those attempts; it does not identify input consumption or a broken release edge as the cause. No list/selection/drawn-model acceptance follows.

The reviewed owned source is `forge-mods/dedicated-melee-slot/picker/src/melee_picker.lua`, SHA256 `2078f916d0341fad03140eae1ce6dfd970dfb5d876b7480283bad5b8c622e044`:

- `pointer_sample` (lines610–626) obtains the foreground game's OS cursor and client dimensions. It reads the left button through `engine.Mouse.button`; Win32 `GetAsyncKeyState(1)` is used only when that call fails, not when it successfully reports false. A yellow hover does not demonstrate which button state was sampled.
- `pointer_step` (lines631–643) requires an observed up→down→up sequence, with press and release on the same region. A button held on first observation does not arm. Losing the valid sample clears the arm. Drag movement beyond `6*scale` suppresses the click.
- The only closed-box opening branch is `clicked == "box"` near line875. W/S/Space handling near lines881–902 is conditional on the list already being open. J is not a picker opener. There is no source-supported closed-box keyboard alternative in this package.
- Opening itself emits no log line. An absent “open” line in MeleePicker.log therefore adds no diagnosis.

## Smallest proposed correction, not applied

Add a keyboard opening route to this Lua widget: while the valid foreground cursor is over the closed box, a fresh Space press opens the list. Reuse the existing ordinary Windows key-state API already used by W/S/Space. Preserve the mouse path rather than replacing or OR-combining button sources without evidence. This adds an accessible ordinary input route without new native hooks, signatures, binaries or configuration writes.

Use a separate release-armed state for opening. It must observe Space up while eligible before accepting down; reset eligibility on card disappearance, focus loss, cursor leaving the box, a held pointer/drag, and list closure. Suppress list navigation/selection on the opening frame and call the existing navigation blocking state so the opening press cannot also choose None or a weapon. Existing menu-key consumption should cover the opened frame and its existing closing grace period; do not broaden native consumption. Add a visible short hint describing Space to open and W/S/Space to choose, so the route is discoverable.

Required focused source controls before packaging: fresh eligible up→Space opens once; held-on-entry/focus-return does not; no cursor/card/focus does not; click and drag behavior remains unchanged; opening frame and held Space never select; release then a distinct Space press selects; leaving/re-entering and close/reopen require fresh release; W/S wrapping remains unchanged. These should run against extracted pure Lua input decisions with fake key state, not load the existing binary-oriented test harness. Runtime acceptance would still require visible opened list, visible chosen label, new pick-saved log and the existing dual-precedence proof before Ready. No claim that this fixes the mouse failure's root cause.

No active source, package, plan, helper or live preference was changed for this proposal. Apply only after root confirms run61 cleanup and authorizes the new reviewed package.

## Runtime dependency correction

The first run61 UI-helper invocation under standard `uv run --no-project` failed with `ModuleNotFoundError: No module named 'PIL'` before any action. The helper imports Pillow before reading the active manifest or creating its action receipt, so no action receipt is claimed for that import failure. Root preserved the failed tool output and used the same pinned helper in an environment including Pillow. Future invocation recipe: `uv run --offline --no-project --with pillow python D:/ClaudeWork/qa/v230-holistic/reviewed-melee61-ui.py ...` (omit `--offline` only if an approved environment needs dependency resolution). Adding the dependency to the invocation does not alter helper bytes. Keep current run61 pinned files unchanged.
