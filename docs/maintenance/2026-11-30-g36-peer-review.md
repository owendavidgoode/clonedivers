# G36 independent source and small-asset readback review

Reviewed `build-lego-stud-blaster-candidate.py` and
`validate-lego-stud-blaster-candidate.py`, then exercised the existing tiny
candidate through the validator. No rebuild, game process, staging, installation,
native executable/dump inspection or shader instruction analysis occurred.
The asset owner delegated only the focused validator fixes; builder and
candidate bytes remain unchanged.

Two concrete acceptance gaps were reproduced before correction:

1. Zeroing both visible draw-group lengths in mesh4 still passed, even though
   that LOD would submit no triangles.
2. Collapsing the first LOD footer's box to zero still passed, despite excluding
   almost the entire geometry.

The corrected readback requires positive geometry/draw lengths, contiguous
nonoverlapping draw spans covering the complete index buffer, matching triangle
topology across shadow/visible LODs, consistent visible material assignment,
and finite conservative LOD boxes containing the packed points in both local
and model coordinates. The latter enforces this builder's stated conservative
box contract; it does not establish the engine's full culling behavior or the
semantics of the footer's seventh float, which retained primary source labels
unknown. No radius claim was added.

`tools/test_lego_stud_readback_review.py` reads only the cached supported native
UNIT/main material and the existing3MB candidate. Cached inputs are SHA-pinned.
The shader companion is treated as opaque bytes with its expected hash; no
instruction stream is decoded. **6 test methods /10 cases including subtests
passed**: unchanged candidate positive, both original gaps, gap/overlap draw
spans, differing topology, and original controller/index/material/bone controls.

Saved evidence under `D:/ClaudeWork/qa/v230-holistic/`:

- `g36-independent-readback-before.log`: two failures reproduced, positive passed.
- `g36-independent-readback-after.log`: all focused tests passed.
- `g36-independent-readback-report.json`: positive decoded report, validator hash,
  candidate archive-triplet hashes and explicit acceptance limits.

The unmodified candidate still decodes9 meshes with872 triangles each. This
closes the demonstrated validator gaps only. Actual shader/color visibility,
selector, grip, aiming/muzzle, reload, swap, culling and LEGO wearer checks remain
root-owned live acceptance. `runtimeAccepted` remains false.
