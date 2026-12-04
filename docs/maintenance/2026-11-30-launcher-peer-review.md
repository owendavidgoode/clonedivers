# Independent launcher source review

Reviewed the current ActionCardBorder keyboard/automation changes in
`Clonedivers/Ui/ForgeShellWindow.cs` and Discord response validation in
`Clonedivers/DiscordRpcClient.cs`. No production source was edited. No UI was
shown or foregrounded, and no socket, named pipe or network call was made.
The release agent owns these source files and existing integration tests.

## Discord response parser

Compiled the exact current DiscordRpcClient.cs source in memory using the local
PowerShell C# compiler, then invoked its private ReadReplyAsync parser against
in-memory framed messages. All24 targeted cases passed. This independently
extends the existing nine in-memory integration checks without repeating the
launcher-wide suite or its named-pipe integration tests.

Cases cover null/array/boolean/number/string JSON roots; empty object and invalid
JSON; wrong or non-string command; missing/null/non-string nonce; boolean/array/
empty/error evt; valid null or absent evt; wrong nonce followed by matching ack;
unrelated dispatch followed by matching ack; Close/unknown opcode/malformed
frame before a valid ack. Invalid JSON throws within the parser and is caught
by the public Set/ClearPresence handlers, which reset the connection. The peer
test records this exception explicitly rather than claiming a direct false return.

No false-positive acknowledgement was reproduced in these cases. The existing
64-frame/time bound remains deliberate. A matching activity acknowledgement
proves protocol receipt, not externally visible Discord presence.

Evidence under `D:/ClaudeWork/qa/v230-holistic/`:

- `launcher-rpc-peer-review.ps1`: reproducible offline source-only test.
- `launcher-rpc-peer-review.json`:24/24 results and exact source SHA256
  `d117029960ccd2380092ff169482d2aa71163d2381b5a622af24b943723304aa`.

The first compiler setup needed `#nullable enable` to match the project's nullable
context; no product failure follows from that harness setup correction.

## Keyboard follow-up candidates, not live-qualified findings

Two narrow gaps were sent to the release owner before proposing any source edit:

1. `RefreshSetup` clears and rebuilds every drive card. Selecting a drive calls
   `SelectSetupDrive`, which raises StateChanged and queues RefreshAll, which
   calls RefreshSetup while setup is visible. The newly focusable selected card
   is therefore detached/replaced; no explicit focus restoration is present.
   Existing unshown tests prove one Enter selection but do not cover focus
   continuity afterward or a refresh while navigating. Confirm this in an
   unshown/headless focus fixture or later user-visible QA before claiming a
   keyboard-navigation regression. Retaining cards by drive identity or restoring
   the previously focused drive would address it if reproduced.
2. ActionCardBorder invokes the callback on every unmodified Enter/Space KeyDown.
   There is no pressed/released state. Thus repeated Space key-down events can
   call ToggleAdvancedSectionAsync repeatedly before release. Existing tests
   send one event per key and do not specify repeat/key-up behavior. A focused
   keyboard fixture should define this contract; conventional button Space
   activation occurs once on release. This review did not synthesize real OS
   autorepeat or visually verify resulting expansion/scrolling.

Disabled ancestry and queued-disable automation checks use IsEffectivelyEnabled
at request and dispatch, which addresses the previously reproduced defect.
No release acceptance or accessible-screen-reader/visible-focus qualification
is inferred from these source observations.
