# Testing and troubleshooting

Run commands from `camera-cut-bridge/`. Offline tests do not send jobs to a cutter.

## Native regression tests

On the verified Visual Studio 2026/x64 setup:

```powershell
cmake -S . -B build-vs2026 -G "Visual Studio 18 2026" -A x64
cmake --build build-vs2026 --config Release
ctest --test-dir build-vs2026 -C Release --output-on-failure
```

| Test | Coverage |
| --- | --- |
| `job_send` | Preparation before forwarding, CutOutline and CutOrder changes, backups, registration parameters, repeated sends, unchanged inputs, write/replace failures |
| `settings` | Windows dialog with a temporary configuration, repeated open, Cancel, validation, read-only failure, Apply and unrelated key preservation |
| `ipc_send` | Settings routing and fallback, pre-export handshake, ready notifications, duplicates, parameters, next send, legacy path |
| `plt_guides` | Final-PLT and Corel conversion, manual geometry/grouping, no marker, artwork preservation, unsupported/ambiguous/already guided inputs |
| `cut_order` | Exact and tolerance-based node reduction, protected corners and marks, long strokes, zigzag rows bottom to top, rows across tall outlines, stroke reversal, closed-shape entry, nesting, pen groups, pen-3 marks kept whole, guide block kept first, preserved geometry, unsupported inputs |

IPC tests use the real dispatcher with a simulated queue. Send tests use the
real job handler, in-memory Win32 file operations, and a fake vendor receiver.
The Corel comparison aligns `manual-guides.job` by +7064 in Y, changes direction
pen 3 to 8, and checks that no provenance marker is emitted before comparing
guide/artwork content.

Native tests also run on Linux without the Windows SDK:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Python final-PLT utility

```powershell
python -m unittest discover -s tests -p 'test_plt_guides.py'
```

This covers the standalone final cutter dialect, not live vendor processing.

## Scoped receiver replay

Developer dependencies are `pefile` and `unicorn`; neither is needed for daily
use or by the patcher. Supply an original manifest-patched receiver and a scoped
artifact. Proprietary executables are not repository test fixtures.

```powershell
python tools/patch_mch_guides_scoped.py ORIGINAL_MCH.exe NEW_SCOPED_MCH.exe
python tests/test_mch_scope.py ORIGINAL_MCH.exe NEW_SCOPED_MCH.exe
```

Choose a new output filename. The patcher also accepts the known superseded
global binary for migration, but the replay's first argument must have the
original, unmodified normalization behavior.

The replay runs actual receiver instructions in an isolated x86 emulator with
selected library calls replaced by in-memory implementations. It checks tagged
guide preservation and marker removal; byte-identical original behavior for
unmarked guided/ordinary/incomplete-marker inputs; stale-mode reset; untouched
artwork; and executable relocation. No Windows/USB APIs run. This does not prove
equivalence for every vendor feature or physical device.

## Live export checks

Use the normal user-driven Corel Send workflow, then Camera Cutter's **Save to
file**, with a new filename. A live Send can reach the vendor cutting pipeline;
it is not a substitute for an offline test. Do not initiate physical cutting
as part of routine file verification.

1. Verify the exact Corel window lookup selects the bridge. `sendmsg.exe find`
   prints HWND/PID without sending a job; confirm the process's full path.
2. Check the fresh job timestamp and conversion/forwarding log events. Preserve
   Temp evidence before another Send.
3. In the intermediate `%TEMP%\skycutexport.job`, confirm the outer rectangle
   is absent and all four corners plus the direction mark are present.
4. Compare artwork motion with the original and guide geometry with the manual
   fixture, accounting for translation.
5. Confirm the corner and direction marks are absent from the final PLT;
   Camera Cutter strips them before cutting.
6. Test an ordinary, unconverted file separately for original behavior.

Test7 passed the converted-job live checks. Unmarked behavior was checked
against original vendor instructions offline. Broader live-file and physical
cutting coverage has not been established. Do not silently discard header or
terminator differences when evaluating firmware behavior.

## Troubleshooting

- **No bridge Send event:** check the exact window lookup, class/title, and
  process path. A same-title vendor window can bypass the bridge.
- **Rectangle gone, guides missing from final PLT:** expected. Camera Cutter
  strips the marks before cutting. Check the intermediate job for them instead.
- **Marks are cut:** the bridge is an older build that still emits the
  provenance marker. Redeploy the current bridge.
- **Job logged unchanged:** inspect its syntax and enclosing-frame conditions.
  Unsupported/ambiguous input is not successful conversion.
- **App appears not to open:** check taskbar/Alt+Tab and Camera Cutter's loaded
  status. An existing window may be behind Corel; that is not evidence of a crash.
- **Stale `.before-guides`:** compare timestamps; unconverted jobs do not
  refresh this backup.
- **USB unavailable:** device access is separate from conversion/routing; the
  bridge does not grant USB permissions.

Logs: `%LOCALAPPDATA%\CameraCut\bridge.log`.

`sendmsg` also exposes ping/go/path/config/raw commands. Those are active
operations, not harmless diagnostics. Use them only deliberately in an isolated
setup. `fake_mch` supplies a `Camera Cutter` dialog for scratch tests without
vendor USB code; it is not a real cut engine.
