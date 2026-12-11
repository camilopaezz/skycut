# Guide-conversion investigation findings

Recorded November 10, 2026. These findings distinguish observed file/process
behavior from unverified firmware or physical cutter behavior. Reference inputs
are in [tests/fixtures](../camera-cut-bridge/tests/fixtures/).

## Confirmed causes

### Corel bypassed the bridge

Both the bridge and vendor had class `#32770` and title `CameraCut`.
Corel's exact window lookup returned the vendor HWND. The Temp file changed,
but the bridge received no Send event. Reserving that title for the bridge
fixed the routing collision. Engine forwarding uses its verified process and
HWND; startup compares full paths to distinguish the identical basenames.
The title watchdog is defensive protection, not evidence of another conversion
failure.

### Camera Cutter removed valid guides downstream

The intermediate job contained guides. Read-only inspection found corner
commands in Camera Cutter's received buffer, while the final PLT omitted them.
Offline replay of the actual vendor normalization instructions reproduced
removal of all four corner guides and the short direction mark.

For the supported 32-bit image, preferred base `0x400000`:

| RVA | Original site | Effect |
| --- | --- | --- |
| `0xED38` / `0xED3F` | Removal-flag comparison and conditional branch | Skip paths classified as corner marks |
| `0xEDAE` / `0xEDB5` | Mode comparison and conditional branch | Enter additional short origin/direction mark removal pass |

The scoped patch adds position-independent hooks and an executable section,
reserves a private stack slot, removes the bridge marker from the received
input, and selects preservation only for that invocation. When migrating from
the earlier global patch, it first restores the original vendor branches.

### Pen 3 has special handling

The manual Corel job used pen 3 for the direction mark, pen 8 for four separate
`LT` corner objects, and pen 5 for the artwork. The engine filters pen 3 with
CutOutline enabled, so generated direction and corner marks use pen 8.
The manual geometry and artwork matched after accounting for its document's
Y translation of -7064 plotter units.

## Approaches that did not solve the loss

- Moving guides from pen 1 to the artwork's pen 5 did not restore them. That
  workaround and its single-artwork-pen restriction were removed.
- Matching manual pen assignments and separate `LT` blocks alone did not
  restore final guides. The working conversion retains this structure; its
  independent necessity has not been isolated.
- An isolated replay of the engine's raw path parser accepted all generated
  guide paths. That limited replay did not validate downstream normalization.
- A global Camera Cutter patch produced the correct sample but changed other
  files too. It was replaced by the scoped marker-based patch.
- The later "not opening" report was not a crash: Camera Cutter was responsive
  with a visible window and `Loaded 2 = 898`. No rollback was needed.

## CutOutline observations

The user confirmed that only CutOutline changed between `corteLaTest.plt` and
`corteLaTest2.plt`. The former had no `TB26`/`CT1` header and one trailing `@`;
the latter added `TB26,4800,40800 CT1` and had two trailing `@` tokens.
Their motion commands were identical, including the outer rectangle.
`corteLaTest2.plt` matched the original `corteLa.plt`.

The original and second Corel intermediate exports were both 1,157 bytes and
byte-identical despite toggling CutOutline. Their SHA-256 was:

```text
99e3055a792f61af3a2bfffcd34614c6a6f4ad425d7847782dc8bb4aaba5204f
```

The bridge therefore reads saved configuration; it does not infer CutOutline
from this intermediate format. These observations do not establish firmware
meanings for `TB26`, `CT1`, or the extra terminator.

## Live export verification

`skycut_test2.plt`, `skycut_test3.plt`, and `skycut_test5.plt` lacked the outer
frame but also lacked guides. Frame removal alone was not a sufficient check.

The global-patch `skycut_test6.plt` and scoped-patch `skycut_test7.plt` were
byte-identical. Both contained all four corners and the direction mark, omitted
the original outer frame, and preserved all 67 artwork motion commands.
Every motion command matched manual `corteLaGuias.plt`. The provenance marker
was absent from the final test7 PLT.

The live outputs retained `TB26,4800,40800 CT1` and an extra trailing `@`, unlike
the manual reference. Matching geometry does not establish equivalent firmware
handling.

### Physical cut, December 2026

Preserving the marks through Camera Cutter made the plotter cut them. The
bridge no longer emits the provenance marker, so Camera Cutter's original
normalization strips the marks from the cut path. A real print-and-cut of the
supplied sample with CutOutline and CutOrder enabled registered on the marks
and cut only the artwork. Other sizes, dialects and orientations have not been
cut physically.

## Supported receiver versions

The patcher checks full SHA-256 hashes and expected instruction bytes. These
identify one supported image, not a general vendor API.

| State | SHA-256 |
| --- | --- |
| Original, manifest-patched receiver | `36635db74e73e7735828bf954b972c59f5e380cce5c92a51739dacea78170ffc` |
| Superseded global patch, accepted only for migration | `feda6236b7caeba5a6c773a0bbca705f380fab5b245c51892b15a1136c3fea41` |
| Scoped receiver output | `f11f4b69622a2390495bbe111d0f43165b6b3d9b68f39fa1dd2b6dfb95a82ec4` |

The patch is idempotent for its known scoped output and rejects unknown vendor
versions. It writes a separate output, never overwriting its source. Existing
manifest/runas compatibility changes solve elevation/setup issues; they were
not the cause of guide stripping.

## Maintenance limits

Disassemblies, memory-inspection scripts, and staged executables are not runtime
dependencies. Preserve reference fixtures, regression tests, and a suitable
rollback snapshot. Removing the title watchdog or simplifying guide pen/grouping
is a separate change requiring regression and live export verification.
Other dimensions, dialects, registration offsets, and document orientations
need validation beyond the supplied samples.
