# Discrete test journal

This standalone coordinator helper stores a bounded history of typed test
lifecycle events. It does not sample duration, FPS, memory usage, or game
state, and does not read or write files, contact a network, or accept
arbitrary messages. The caller supplies only fixed stage, event, and
reason enums.

- A single live owner thread creates, records, seals, reads and destroys
  an opaque journal. Calls from other threads are refused before mutable
  state is accessed. Keep the owner thread alive and join other users
  before destruction; thread identity is not a security capability.
- Select a stage, start it, then record pass, fail, timeout or cancellation.
  A selected stage may be cancelled before starting. Invalid transitions
  are refused. Seal preserves an unfinished stage rather than inventing a
  result.
- The ring retains the latest 64 events, with monotonic nonzero sequence
  numbers, total/per-kind counts and exact overwrite count. Sequence
  exhaustion never wraps; valid refused appends are counted separately.
- Snapshot and event queries return copies. The optional deterministic
  ASCII renderer writes the aggregate and retained events to a caller-owned
  buffer (size query includes NUL). An insufficient buffer is unchanged
  and reports the required size. No locale or stdio in the journal core.

`qa_diag_journal.c` uses only synthetic events and POSIX threads. It checks
ring overwrite accounting, sequence exhaustion, invalid transitions,
wrong-owner refusal during concurrent calls, and exact formatted output.
The same fixture can be compiled and linked with libnx without a
hardware-specific adapter. Link success does not mean that a console
fixture was executed or that any game feature was tested.
