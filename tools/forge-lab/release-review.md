# Full candidate review

Run the following commands at the repository root on the candidate revision. Use a new output path for each attempt. A missing case counts as blocked. A changed build, selection, criteria or manifest requires a new review.

```sh
python tools/forge-lab/scope_ledger.py --out /private/qa/scope.json
python tools/forge-lab/release_review.py --out /private/qa/first-review.json
python tools/forge-lab/release_review.py --review /private/qa/reviews.json --out /private/qa/reconciled.json
```

Exit code 2 means hold. A successful run can recommend independent review only. This tool cannot verify a signature, publish a package, waive a case or approve a release. Keep recordings, reviewer documents and private logs outside the checkout.

The report links each original request, issue and inherited gate to the relevant plan rows, including the six deferred items, prototypes G35 and G36, the inactive repair route and missing Empire hull evidence. Each live case has its own result. Q01 and Q02 inherit missing or failed cases. Q03 requires evidence for each of the four workflows. Q04 requires the complete set plus rollback and sign-off records.

## Input records

Copy the exact `binding` object from the first report. The review file contains this object and a `reviews` array. Each entry needs `id`, `status`, `owner`, `evidence` and `sha256`. Use a relative path under the review folder. Evidence file hashes cover raw bytes. The permitted status values are `FAIL`, `INVALID`, `BLOCKED` and `PASS`.

Use the plan row ID, `W04/empire-origin`, `case/<registry ID>`, `workflow/<workflow filename without .yml>`, `scope-signature`, `qa-signature` or `rollback-owner`. Keep signed documents for independent inspection. The result contains their hashes. The full route accepts no owner exceptions. Any reduction in scope needs a separately reviewed plan.

A case record has the same `binding` and `status`, plus `case` with its exact registry ID. A passing case also records `caseDigest`, computed with `qa_manifest.digest` on the matching `qa_cases.registry()` entry, `assisted` as false, `restored` as true and a `participants` array in registry order. Use distinct lab aliases in `machine` and include `platform`, `role` and individual `status`. Keep the recordings, measurements and full reports for each client alongside the review packet.

The optional `--board` input uses the normalized plan SHA and a complete `items` map. A work log can surface failures and open external checks. A local progress label never certifies acceptance.
