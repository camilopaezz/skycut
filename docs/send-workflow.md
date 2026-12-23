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
| `WM_USER+103` | `0x467` | Open or focus the bridge settings window. Fall back to vendor setup if loading or opening fails |
| `WM_USER+10` | `0x40A` | Legacy path notification; prepare an existing job before forwarding |

VBA embedded in `SKYCut.gms` issues `+104`, exports
`%TEMP%\skycutexport.job` using the `cdrPLT` filter, closes the file, then issues
`+100`. Do not read the previous export during `+104`. The bridge posts an
internal job-ready notification after `+100` and ignores duplicate final
notifications without another handshake. It does not debounce away a new Send.

## Cut settings

Corel's Settings command opens a single modeless window before export. It
does not load a job. Apply writes only changed settings to the shared
`CameraCut.cfg` in place to preserve its hard link. Cancel, Esc and closing
the window discard edits. Send uses saved settings even when the dialog
is open.

The bridge reads `[BRIDGE] CutOrder` and `[SETUP] CutOutlineEn` on each
Send. The vendor handles blade offset, closing and dashes. Distances
accept a comma or point and up to two decimal places in millimetres.
Disabled fields keep their saved values. Hover over a setting, distance field
(including disabled fields), or action button for a description.

CorelDRAW is the active program when it requests this window, and it starts a
closed bridge minimized. The bridge therefore brings the window to the front
itself instead of relying on `SetForegroundWindow` alone.

Cut outline is the setting people open this window for, so it is the first,
largest card and has the focus: Space toggles it and Enter applies. The dash
lengths appear only while dashed cut is on. `SettingsPaint.cpp` draws the window
and follows the Windows light, dark, accent and high contrast settings. Each
switch is a standard checkbox with custom drawing, so keyboard and
accessibility behavior stay native.

An "Extra" badge marks options this bridge adds to the original CameraCut
(`Row::extra` in `Settings.cpp`). Currently that is only cut order.

**Cut outline** is the vendor's `CutOutlineEn`. **Language** is `[LANGUAGE] Lan`
(`English` or `Chinese`), also read by Camera Cutter.

The vendor engine reads `CameraCut.cfg` only at startup. When Apply changes a
`[SETUP]` or `[LANGUAGE]` value, the bridge closes the engine and starts it
again. It never kills the engine. If the engine does not close, the bridge
retries on the next Send and does not send a job while old settings are loaded.

## When conversion applies

The bridge reloads saved `CutOutlineEn` before each Send. Conversion runs only
when enabled. Cut order is independent. When both options are
disabled the job goes straight to the vendor without a backup.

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

## Cut order

With `CutOrder=1` under `[BRIDGE]` in `CameraCut.cfg`, the bridge reorders the
Corel export's cut objects before forwarding. The setting defaults to 0, is
reloaded before each Send, and works with or without CutOutline. When both are
on, guide conversion runs first and the guide block stays at the start.

Ordering uses Corel page coordinates. On the cutter, page left/right is the
knife carriage and page up/down is the rollers. Rows go from bottom to top and
alternate left-to-right and right-to-left, so the carriage continues from where
the previous row ended and the rollers mostly feed one way.

Rows hold only innermost shapes: those that contain no other shape. A row is as
tall as the median innermost shape, measured between shape centres. A tall
outline, such as one around a column of lettering, therefore never makes its
contents one row. Within that order:

- An open single stroke starts at the end nearer the knife.
- A closed shape keeps its outline and winding but starts on the segment whose
  midpoint is nearest the knife.
- Shapes inside a closed shape on the same pen are cut before it, so an outline
  never frees material whose details are still uncut. The outline is cut as
  soon as the last shape inside it is done.
- Objects are reordered only within their pen, and pens keep the order the
  export first used them.
- A combined or grouped Corel object exports as one block with several
  shapes. Each shape is ordered as its own object on the same pen.
- Pen 3 holds manual registration marks. Those blocks stay whole, unchanged,
  and in their export position.

Only the observed Corel dialect is reordered (`IN`, settings, then `LT; SPn;`
objects with absolute `PU`/`PD` moves). Other input, including the final cutter
dialect, is forwarded unchanged. Jobs above 20,000 objects keep export order.
A live export (`violet.plt`, December 4, 2026) confirmed Camera Cutter keeps the
bridge's order in its final PLT.

## Files changed by Send

| File or data | Effect |
| --- | --- |
| `%TEMP%\skycutexport.job` | Corel writes each export; bridge replaces it atomically after guide conversion or reordering |
| `%TEMP%\skycutexport.job.before-guides` | Original job saved whenever the bridge changes it, replacing the previous backup |
| `%LOCALAPPDATA%\CameraCut\bridge.log` | Appended diagnostics |
| Corel document and unrelated PLTs | No bridge edits |
| User-selected PLT destination | Written by Camera Cutter when the user chooses Save to file |

Read/write/backup/replacement failures stop forwarding and are logged.
"Unchanged" can mean unsupported or ambiguous; it does not prove the rectangle
was removed. Preserve Temp evidence before another Send. Check timestamps:
`.before-guides` can belong to an older job when the new one was not converted.

## Guide stripping by Camera Cutter

Camera Cutter removes small corner and direction marks during normalization,
so they do not appear in its PLT and are not cut. The bridge relies on this:
it sends the marks for registration and lets the vendor code strip them.

### Superseded scoped preservation

An earlier bridge tagged converted Corel jobs with eight consecutive pen-up-only origin
tokens. They contain no cutting moves. The scoped receiver hook recognizes and
removes this marker from the received input before parsing. A flag on the
current normalization call's stack bypasses the two removal stages only for
that marked job. Unmarked jobs execute the original vendor branches.

There is no shared mode, next-job latch, timer, or sidecar controlling guide
preservation. A copied converted job retains its provenance until processed.
The marker is a compatibility convention, not cryptographic authentication.
Preserved marks were then cut by the plotter, so the bridge no longer emits
the marker. Without it, the scoped receiver runs the original vendor branches.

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
