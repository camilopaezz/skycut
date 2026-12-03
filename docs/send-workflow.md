# Send workflow and guide conversion

## Processes and routing

Corel's GMS calls `FindWindowA("#32770", "CameraCut")` and sends Windows
messages. That lookup must select the bridge at the installation root:

```text
Corel / SKYCut.gms
  -> CameraCut.exe          bridge; title CameraCut
  -> engine/CameraCut.exe   vendor engine; title CameraCut Vendor Engine
  -> CameraCutMch.exe       Camera Cutter; normalization, export, cutting
```

The vendor engine must retain the basename `CameraCut.exe`; renaming that
executable causes its setup loading to be skipped. Keep it under `engine/`.
Manifests use `asInvoker`, and vendor `runas` is patched to `open`. Daily use
runs as the normal Windows user. No MFC or Qt is needed by the bridge.

Both processes originally exposed the same dialog title and class, and Corel
selected the vendor directly. The bridge now identifies the engine by full
executable path/process ID, renames its dialog, and forwards to its HWND.
A 250 ms watchdog reasserts the title. Startup also compares full paths because
the bridge and engine share a basename.

`CameraCut.cfg` and `default.fil` are normally hardlinked between the root and
`engine/` so the bridge and engine share settings. Camera Cutter alone is not
the Corel entry point; an empty running window does not prove receipt of a job.

## Export sequence

| Message | Hex | Bridge behavior |
| --- | --- | --- |
| `WM_USER+104` | `0x468` | Pre-export handshake; mark export pending and forward handshake |
| `WM_USER+100` | `0x464` | Export complete; prepare the closed file, then forward original registration x/y |
| `WM_USER+103` | `0x467` | Reload bridge configuration and forward vendor settings message |
| `WM_USER+10` | `0x40A` | Legacy path notification; prepare an existing job before forwarding |

VBA embedded in `SKYCut.gms` issues `+104`, exports
`%TEMP%\skycutexport.job` using the `cdrPLT` filter, closes the file, then issues
`+100`. Do not read the previous export during `+104`. The bridge posts an
internal job-ready notification after `+100` and ignores duplicate final
notifications without another handshake. It does not debounce away a new Send.

## When conversion applies

The bridge reloads saved `CutOutlineEn` before each Send. Conversion runs only
when enabled. When disabled, the fresh job is forwarded unchanged without
creating a conversion backup. Other cutting settings remain the vendor's
responsibility.

The native Corel converter accepts the observed absolute, semicolon-delimited
`PU`/`PD` dialect, pen selections, and settings commands. It requires one closed,
four-sided, axis-aligned pen-1 frame enclosing real artwork with 40 plotter units
of clearance. Ambiguous frames, missing artwork, relative moves, scaling, and
unsupported commands leave the job unchanged.

The frame becomes four L-shaped corners with 400-unit arms and a 120-unit direction mark,
positioned from 640 to 520 units along the reference edge. Artwork commands
remain unchanged. Guides use pen 8 and separate `LT` blocks. Pen 3 is avoided
because the engine filters it when CutOutline is enabled. Inherited pen state
is restored if subsequent content does not select its own pen. These dimensions
and orientation handling have only been checked against the supplied samples.

## Files changed by Send

| File or data | Effect |
| --- | --- |
| `%TEMP%\skycutexport.job` | Corel writes each export; bridge replaces it atomically after successful conversion |
| `%TEMP%\skycutexport.job.before-guides` | Original job saved on conversion, replacing the previous conversion backup |
| `%LOCALAPPDATA%\CameraCut\bridge.log` | Appended diagnostics |
| Receiver input buffer | Provenance marker removed in memory before normalization |
| Corel document and unrelated PLTs | No bridge edits |
| User-selected PLT destination | Written by Camera Cutter when the user chooses Save to file |

Read/write/backup/replacement failures stop forwarding and are logged.
"Unchanged" can mean unsupported or ambiguous; it does not prove the rectangle
was removed. Preserve Temp evidence before another Send. Check timestamps:
`.before-guides` can belong to an older job when the new one was not converted.

## Scoped guide preservation

Camera Cutter removes small corner and direction marks during normalization.
Correct guide commands in the intermediate job can disappear from its PLT.

Successfully converted Corel jobs receive eight consecutive pen-up-only origin
tokens. They contain no cutting moves. The scoped receiver hook recognizes and
removes this marker from the received input before parsing. A flag on the
current normalization call's stack bypasses the two removal stages only for
that marked job. Unmarked jobs execute the original vendor branches.

There is no shared mode, next-job latch, timer, or sidecar controlling guide
preservation. A copied converted job retains its provenance until processed.
The marker is a compatibility convention, not cryptographic authentication.
The patch affects both export and eventual cutting of tagged jobs, and must
remain paired with the marker-emitting bridge.

See [the findings and limits](investigation-findings.md) and
[offline regression replay](testing.md).

## Standalone final-PLT conversion

Run from `camera-cut-bridge/`, with Python 3 and a new destination:

```powershell
python tools/plt_guides.py input.plt output-guias.plt
```

This utility handles the supplied space-delimited final cutter dialect, not
Corel intermediate HPGL. It expects `IN TB26,width,height CT1` and `U`/`D`
moves, allowing compensated/split frame sides within a 40-unit tolerance.
It preserves inner cuts and copies unsupported, ambiguous, or already guided
input unchanged. It refuses to overwrite the input or an existing output and
never sends to hardware.
