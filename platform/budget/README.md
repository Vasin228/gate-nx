# Standalone resource-budget planner

Pure C11 logical accounting for caller-supplied synthetic dimensions, formats
and byte budgets. No real allocator, SDK, graphics API, files, driver or hardware.
The listed format sizes are a planning convention, not a native image layout.

## Model

- 2D textures and 2D arrays: each dimension 1..16384, 1..2048 layers,
  1..15 mip levels (not beyond the natural chain), one sample. Mip dimensions
  halve with a floor of one. No cubes, 3D images or sparse resources.
- Declared synthetic formats: RGBA8/BGRA8 4 B, RGBA16F 8 B, D16 2 B,
  D24S8/D32F 4 B, R8 1 B, and abstract 4x4 blocks of 8 or 16 B.
- Render targets: one mip, an uncompressed listed format, 1/2/4/8 samples;
  samples simply multiply row bytes. No resolve or auxiliary metadata.
- Vertex buffers: nonzero uint64 element count and stride 1..4096.
  Index buffers: stride 2 or 4. Irrelevant image fields must be zero and
  buffer row/subresource alignment must be one.
- All alignments are nonzero powers of two through 2^21, ordered
  row <= subresource <= allocation. For each mip, raw row bytes use
  ceiling block count, row pitch rounds to row alignment, each layer rounds
  to subresource alignment, and the level comprises all layers. Each mip
  begins at a subresource-aligned offset after the previous level. The
  final charge rounds the last end to allocation alignment. Buffer counts
  and strides are multiplied before allocation rounding. Checked uint64
  arithmetic rejects overflow; payload excludes padding.
- Charged bytes are logical accounting, **not an upper bound on physical VRAM**.
  Real layout, allocation metadata, fragmentation, tiling, descriptors,
  auxiliary images, transfer staging and driver reservations are not modeled.
  An independently verified backend budget is required before actual use.
- At most 64 active logical tickets; each reserve batch has 1..16 entries.
  One fixed byte cap per ledger lifetime. Every staged/live/retired entry
  counts toward used bytes; the high-water mark persists. Reservations are
  all-or-none; first free slot and monotonic uint64 ticket, no wrapping or
  reuse within the lifetime.
- Staged -> live (commit), staged -> free (cancel), live -> retired (retire),
  retired -> free (reclaim). Other transitions refuse. Reclaim releases
  **only a logical accounting entry**, never physical storage or an external
  resource; it is not evidence that GPU or I/O work completed.
- The caller provides valid complete allocation ranges, disjoint
  input/output/ledger, exclusive serialized access and immutable inputs.
  No concurrent mutation or copying a live ledger. Init requires a fresh or
  fully quiesced new lifetime; old tickets cannot cross lifetimes or ledgers.
  Integrity checks are not authentication of memory, ownership, or a caller.
  Refusal does not alter ledger or outputs. Structure padding is not a wire
  format and must not be used for portable serialization.

## Tests

From the repository root, `sh platform/check.sh host` and
`sh platform/check.sh sanitize` include the C fixture. The module alone
can also be compiled in a new output directory from this directory:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror gx_budget.c qa_budget.c -o qa_budget
./qa_budget
cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
  -fno-sanitize-recover=all -fno-omit-frame-pointer gx_budget.c qa_budget.c -o qa_budget_sanitize
./qa_budget_sanitize
```

Optional independent Python integer and ledger oracle (Python 3, POSIX host):

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared gx_budget.c -o libgx_budget.so
python3 test_oracle.py ./libgx_budget.so
```

`sh platform/check.sh link` also builds the ordinary ARM64 static library and
links its synthetic QA ELF against the standard target C runtime. The core
has no native provider or graphics API. The final ELF must have no undefined
symbols. No native test is executed or dispatched to a device. These tests are not measurements of GPU capability, actual memory
consumption, FPS or game behavior.
