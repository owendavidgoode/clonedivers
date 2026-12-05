# Forge gameplay and camera updates — December 4, 2026

**Unpublished candidate.** Shared gameplay r18, squad code r18-95cd, preserves existing optional-mod choices in both modes. Exact Chaos40/cleanup7 source `f21620a` passed package, source-readiness and legacy Linux CI, including the real installer checks. Downloaded application artifacts were inspected. Gameplay qualification remains open.

- **Chaos Invasions 0.5.40:** optional far-enemy recycling now requires current positive death evidence. Living or uncertain actors remain even under pressure; existing spawn limits remain, so occupied capacity can delay new waves. This corrects an intentional living-despawn path, without proving every reported disappearance fixed. It retains solo D7–11 replenishment, solo D12 private-request accounting, conservative carried spawn debt and a 30-second fresh-avatar window for new ground admissions. Authoritative co-op D12 hosts separate physical faction targeting from virtual battalions; co-op private ownership and sustained living balance remain unqualified. The approximate 80/10/10 target remains capacity-limited.
- **Cleanup 1.0.6-clonedivers.7-diagnostic:** records exact-victim prior kill evidence and bounded full-generation health observations before removal. Missing events or health records remain unknown. Cleanup decisions are unchanged; no living-enemy disappearance or freeze fix is claimed.
- **Heavy SEAF 1.2.0-clonedivers.10:** survivor LAAT cargo deliveries alongside real shootdowns, with ordinary combat damage and extraction exclusions retained.
- **Titanfall Walker HUD 0.1.2:** earlier occupied AT-TE overlay and explicit third-person fallback for blocked cockpit views. The native Imperial AT-ST intentionally skips this AT-TE overlay.
- **Empire Camera Pullback 0.1.7:** improved walker framing with scaled AT-ST overrides, wall checks and HUD handoff preserved.

D11/D12 support aircraft use mode-appropriate ships, eight payload profiles and incoming notices. API acceptance is separate from rendered impacts and joiner delivery. Partial mission and equipment evidence does not qualify a completed higher-difficulty mission or mature faction balance.

Native D12 selection and private births were observed, but completed higher-difficulty missions and sustained composition remain unqualified. A later Full test crashed in DStorage; its cause remains unresolved. Two monitored follow-ups stopped before gameplay because Windows commit headroom was insufficient, and a test-harness asset-validation latency regression is being corrected before another mission. These stops are not stability passes. Current co-op and the ship-join freeze remain unresolved. Stationary Windows FX12 testing captured authored startup, loop and natural shutdown alongside the dome collapsing. Perceived audibility, controlled impact sounds and Linux audio remain unqualified. Native Linux gameplay follows shipping through user feedback. Appearance packs are separate.

An Empire D11 test observed new births in a second mission in the same process, but both missions failed; sustained balance and completed higher-difficulty missions remain unqualified.

[Detailed qualification and open gates](https://github.com/owendavidgoode/clonedivers/blob/codex/dec03-playtest/docs/maintenance/2026-12-04-release-qualification-current.md).
