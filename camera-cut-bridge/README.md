# CameraCut bridge

A Win32 `asInvoker` replacement for `CameraCut.exe` that receives Corel SKYCut
messages without elevation and forwards prepared jobs to the vendor engine.
Run Corel and CameraCut as the normal Windows user.

With **CutOutline enabled**, the bridge replaces a supported enclosing rectangle
with four corner guías and a direction mark while preserving artwork cuts.
Camera Cutter receives the marks and strips them from the cut path with its
original normalization, so the plotter cuts only the artwork. The bridge no
longer tags jobs for the scoped Camera Cutter patch; an installed scoped patch
treats bridge jobs like any other job.

With `CutOrder=1` under `[BRIDGE]` in `CameraCut.cfg`, the bridge also orders
cuts in zigzag rows from bottom to top: left to right, then right to left.
See [Cut order](../docs/send-workflow.md#cut-order).

**Reduce nodes** in Cut settings simplifies Corel artwork before vendor
processing. It defaults to off. See [Node reduction](../docs/send-workflow.md#node-reduction).

Offline replay of the receiver's normalization confirms the marks are removed
and the artwork is unchanged. A real print-and-cut of the supplied sample,
with CutOutline and CutOrder enabled, registered on the marks and cut only the
artwork. Other sizes and orientations have not been cut physically.

## Quick start

From this directory, with Visual Studio 2026's C++ workload and compatible CMake:

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Back up the installation and close the applications. Run installation once as
administrator, using the matching vendor binaries:

```powershell
powershell -ExecutionPolicy Bypass -File install\install.ps1 -BridgeExe .\build\Release\CameraCut.exe
```

Daily use needs no Python runtime. Installation/patch tools use Python 3.
The receiver patch supports only the exact checked vendor version.
[Build and deployment details](../docs/build-and-deployment.md) cover prerequisites,
alternative generators, installation effects, and rollback.

Logs: `%LOCALAPPDATA%\CameraCut\bridge.log`.

## Documentation

- [Send workflow and files modified](../docs/send-workflow.md)
- [Confirmed findings, failed approaches, and limitations](../docs/investigation-findings.md)
- [Tests and troubleshooting](../docs/testing.md)
- [All documentation](../docs/README.md)

## Standalone PLT conversion

For the supplied final cutter dialect, use a new output filename:

```powershell
python tools/plt_guides.py input.plt output-guias.plt
```

This file utility never sends to the cutter.
[Supported formats and conversion behavior](../docs/send-workflow.md) describe
its scope and the separate native Corel intermediate converter.
