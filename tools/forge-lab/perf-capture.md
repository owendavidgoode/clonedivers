# Local Windows frame and memory QA

Run from tools/forge-lab after confirming a private fixture is at the ship. Supply the session.json written by the supervisor with pid and created (UTC FILETIME). Use a new directory for each capture. No download, upload, settings change, elevation or operator input is needed.

```
python -B perf_capture.py capture --session <session.json> --out <new-folder> --seconds 1800
python -B perf_capture.py frames --csv <frames.csv> --pid <game-pid>
python -B perf_capture.py memory <memory.jsonl>
python -B perf_capture.py pools <archived-watch_native_pools.jsonl>
python -B -m unittest test_perf_capture
```

Capture verifies the bundled PresentMon 2.5.1 hash, game executable name and creation time, and retains a Windows process handle. It uses a distinct ETW session and disables input tracking. The duration is bounded at 3600 s. The monitor checks the game handle independently of PresentMon. Early game exit, a recorder timeout, or an interruption produces an incomplete receipt with partial memory and any readable frame summaries. On timeout it requests closure of its own randomly named ETW session, waits for the recorder, then ends only its own recorder child handle if still running. A complete capture is not endurance qualification. If frames are unavailable, memory samples continue. Check summary.json and presentmon.log for errors before scoring.

- Present intervals are per swap chain. Rate uses total intervals over elapsed present time. These are application presents, not display delivery. Check each chain separately. A long stall or static screen may produce no events. Verify observed duration and sample continuity against session timestamps.
- PDH samples every two seconds. GPU bytes are WDDM estimates summed across adapters, potentially including shared allocations. They cannot establish texture residency. GPU engine percentage is the busiest per-PID instance. Private committed bytes and working set are distinct from physical GPU memory. Missing counters remain unknown.
- The offline memory command adds mission boundaries if an archived hellforge-session/backend is a sibling of the log. Intervals after end can include debrief, return and shutdown. Match actual screenshots before interpreting them. The pools command reports observed use and capacity separately.
- Repeat matched scenes across Full and a lighter profile, recording hardware and configured tier, both missions and the transition. Pair timestamps with visual checks for smear, frame stalls and cleanup. Check absence of allocation failures. No single summary qualifies endurance.

Historical v230-holistic evidence showed one pool at 262144/262144 and four subsequent peaks from 263378 to 297236 of 524288. The Dec 2 second D12 trace had active mission median private memory 31.66 then 31.48 GiB and working set 16.18 then 7.04 GiB. That is not proof of a leak or recovery. No matching present trace established second-mission pacing. The archived v220 UK1/UK2 traces are about 35 s each and too short for endurance qualification.
