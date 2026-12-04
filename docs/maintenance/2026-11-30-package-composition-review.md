# Offline package composition review — November 30

Run58 was independently verified restored10/10 at20:31:31Z, with no game process
and zero WAVs. This subsequent work performed no game input, installation, publishing
or release-pin changes.

## Reproduced companion metadata defect and fix

`tools/build-forge-companion.ps1` copied the bridge, then computed metadata from
the source file. An intervening rebuild could therefore describe different bytes
than those shipped. A deterministic copy-boundary fixture reproduced this:
`C:/Users/goode/Clonedivers-QA/companion-copy-review-before2/result.json` records
metadata SHA6cd004f6…fada while the copied bridge SHA was6dce9ad9…948.
The first mock used an incorrect variable scope and did not inject the mutation;
its non-reproduction is retained separately in `companion-copy-review-before`.

The builder now hashes the source before copying, verifies the copied bytes and
source against that initial hash, and writes the verified copied hash to metadata.
It refuses source drift or copy corruption before `companion.json` exists, retaining
incomplete output for inspection. Existing-output refusal remains unchanged.
Four focused fixture checks pass in `companion-package-focused-tests/results.json`:
stable copy, source change, corrupted copy and existing output. These are offline
fixtures, not a runtime bridge test. The new test is `tools/test-forge-companion.ps1`.

## Actual review package composition

The existing reviewed Windows EXE, native Linux launcher and bridge were assembled
using the workflow's companion builder and file list, including credits, licenses,
gameplay catalogue, preset and Forge channel marker. No executable was launched.
GNU tar from Git Bash ran the existing portable packager on Windows. The first
call used Windows colon paths and failed before producing an archive; the corrected
`/c/...` paths succeeded. This is archive tooling, not a configured Linux runtime.

`C:/Users/goode/Clonedivers-QA/package-composition-20261130/composition-review.json`
records **58 passing controls**: exact unique inventories, every archived payload
against its staging file, ZIP CRC, tar regular-file types and0644/0755 modes with
uid/gid0, component/channel pairing, companion bridge digest and prior reviewed
binary hashes. Minimal ELF class/architecture headers match linux-x64; this is
package-format inspection, not code disassembly. Windows FileVersion is2.3.0.0.

| Review artifact | Bytes | SHA256 |
|---|---:|---|
| Clonedivers-linux-x64.tar.gz |67640006|15c32bd43565b722be3fca0258e46c8ee29dbc6392c1cde7f129bb919e989cad|
| Clonedivers-windows-2.3.0.zip |71171229|c9fab77a24ebafce48d6c5caa480b4c3f628346dfd59d233f8e30a432fd7f284|

Both files and `SHA256SUMS` are under that same C review directory. The receipt
pins builder, test, portable packaging script and workflow source. Earlier review
binaries and archives remain intact. The targeted source diff check passed.

These unsigned local archives retain the existing embedded release pins and are
**not approved release packages**. They do not close the three known pin mismatches,
Linux deb build/install/upgrade, CI signing/service execution, real launcher
composition, gameplay, co-op or audio gates. A qualified final composition still
requires coordinated package promotion and the outstanding runtime evidence.

## 21:07 UTC follow-up: wrong-platform bridge input refused

A second concrete packaging defect was reproduced without executing binaries:
the prior builder accepted the actual reviewed Windows Clonedivers.exe and wrote
`control=native-linux` companion metadata. Evidence remains in
C:/Users/goode/Clonedivers-QA/companion-wrong-platform-before.

The builder now checks a complete64-byte ELF64/little-endian/x86-64 ET_EXEC or
ET_DYN header before output creation and again on the verified packaged copy.
This is a structural format gate, not full ELF validation, bridge identity or
runtime acceptance. It rejects wrong-platform inputs instead of publishing
misleading metadata. The existing copy/hash drift guard remains intact.

Ten focused fixture controls pass: prior stable/drift/corruption/overwrite cases
plus Windows PE, ARM64, ELF32, big-endian, relocatable and truncated headers.
The actual reviewed Linux bridge still packages with exact SHA7096cb80…b25;
the actual Windows EXE is refused before output. Final source hashes and evidence:
C:/Users/goode/Clonedivers-QA/companion-platform-review.json.

The earlier58 archive composition controls and root peer receipt apply to their
recorded earlier source state. Those ZIP/tar bytes are unchanged; no duplicate
archive extraction, republish or broad regression was run for this guard change.

Root independently reviewed the builder, ten fixture results and real-file receipt.
The Linux packaging job now runs these companion tests before publishing the bridge
or assembling packages. The command parses with PowerShell's AST parser; whitespace
checks pass. This is source validation, not an executed GitHub Actions/Linux run.
Receipt: C:/Users/goode/Clonedivers-QA/companion-platform-ci-peer-review.json.
