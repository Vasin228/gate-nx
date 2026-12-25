# Consolidated synthetic smoke with a diagnostic journal

This fixture combines the existing portable input, audio, save, app, perf and
logical budget cores with the single-owner diagnostic journal. Its fake
providers, data, and ticks are invented; it does not render a frame, play
sound, open a real save, measure physical memory or FPS, or run the game.

Cases execute in this fixed order, each recorded as an `integration` stage
(the journal has no free-text scenario identifier):

1. Normal lifecycle: 384 synthetic steps, logical reservation/reclaim,
   stale/inactive gates, save round-trips and delayed fake audio release.
2. Expected fake append failure: QA passes only if the page remains retained,
   no terminal release or retry is invented, and accounting drops the frame.
3. Expected fake commit uncertainty: QA passes only if the save context
   refuses retries without writing the caller's destination and healthy audio
   closes. Fault contexts are separate and are never reused.

`PASS` is written only after each case's checks return; the consolidated
success line requires exactly three passes. The journal is sealed, checked,
sized, rendered as bounded deterministic text, then destroyed by the owner.
An assertion failure records FAIL and stops. A journal failure is nonzero
and cannot publish consolidated success. No ambiguous fake resources are
reported closed on failure.

The test-only command controls intentionally produce nonzero termination:

- `--inject-fail` (1): the second scenario supplies zero budget to the real
  portable budget initializer, whose refusal fails its ordinary QA check.
- `--cancel-selected` / `--cancel-running` (3): the second scenario is
  cancelled at its corresponding admission state, before running its body.
- `--deadline-expired` (4): an invented admission allowance of one scenario
  is exhausted at the second running admission. No real clock, signal,
  watchdog, asynchronous cancellation, or partial-resource recovery is tested.
- Unknown arguments (2); internal journal failure (5).

The first scenario actually runs before these injected terminal outcomes.
The third never runs in these modes. Host and sanitizer checks verify the
normal success plus each expected refusal and journal summary. ARM64
link-only uses the same source and standard native CRT, never executes it.
