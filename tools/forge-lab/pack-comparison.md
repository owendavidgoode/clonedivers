# Rebuilding the private Clones comparison packs

Use this procedure with the reviewed local Clones r31 catalog for game build 25480438. The five texture profiles each require one SHA-256 named MAIN per changed slot. Keep the inputs and output in separate directories. No runtime, account, Steam data, server, feed or game installation is needed.

| Revision | Slot | Difference from r31 |
|---|---|---|
| 36 | 21 | Retire the alternate departure warning stream. The game supplies its installed recording. Pair with the matching 3.34-second departure caption in localization 0.2.11. |
| 38 | 13 | Retire the alternate medic backpack UNIT for a frame-time comparison. The installed game supplies its model. |
| 40 | 13 and 21 | Produce the union directly from the same r31 inputs. Treat the independently constructed r39 as a content check only. |

From the repository root, use Python 3.11 or newer. Example for PowerShell with a local content store and a new output folder.

```powershell
python -B tools/forge-lab/rebuild_comparison.py --catalog Clonedivers/Resources/hellforge-clones-r31.json --blob-root $localStore --revision 38 --out $newFolder
```

The builder verifies the source catalog, original MAIN, exact resource identity, neighboring row ordinals, payload positions and final hash of every changed MAIN. It requires the preverified SHA-256 of the complete target catalog for all three revisions before creating an output directory. It removes one resource directory row, adjusts the resource and type totals, renumbers the surviving rows and zeros the free directory slot. Payload offsets and file size stay fixed. All GPU data, audio payloads, companion streams, localization resources and other files remain intact. The recipe contains hashes and modifies no user settings. It never retrieves content. Catalog URLs follow the expected format for offline resolution and convey no availability.

Run the regression cases from `tools/forge-lab` with `python -B -m unittest test_rebuild_comparison`. The tests use synthetic inputs. For actual comparisons, reproduce each selected revision twice with fresh outputs. Reject any change to a selector, option, resolved slot, file order or unrelated payload. Use the launcher to resolve all 180 labels and verify required offline exports. Require zero missing bytes before export. Keep the current private defaults intact and preserve a full rollback copy.

These are diagnostic packs. Check the medic appearance in motion, timing and source of the actual warning, ordinary extraction and stability independently. A pinned asset directory alone provides no playback, render, stability or release approval.
