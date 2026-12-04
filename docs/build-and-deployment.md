# Build and deployment

Run these commands from `camera-cut-bridge/`.

MSVC on Windows (any recent Visual Studio that ships a C++ toolset). Prefer **x64** for CorelDRAW 26 / Windows 11 (`FindWindow`/`SendMessage` work across bitness). Use `-A Win32` only for old 32-bit Corel X4 installs.

CMake only cares about the generator name matching *your* VS install:

| Visual Studio | CMake `-G` | Notes |
| --- | --- | --- |
| **2026** | `"Visual Studio 18 2026"` | Needs **CMake ≥ 4.2** ([generator docs](https://cmake.org/cmake/help/latest/generator/Visual%20Studio%2018%202026.html)); default toolset `v145` |
| 2022 | `"Visual Studio 17 2022"` | CMake 3.21+ |
| 2019 | `"Visual Studio 16 2019"` | |
| 2017 | `"Visual Studio 15 2017"` | |

**Visual Studio 2026** (used for the verified Windows deployment):

```
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

If `cmake -G` does not list `Visual Studio 18 2026`, your CMake is too old — use the CMake that ships with VS 2026 (Developer PowerShell: `cmake --version`), or install a newer CMake, or open the folder in VS (**File → Open → CMake…**) and build there.

VS 2022 fallback (if the 2026 generator is unavailable but the VS 2022 toolset is installed):

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Or open `CMakeLists.txt` in Visual Studio (**File → Open → CMake…**) / VS Code CMake Tools and build the `CameraCut` target — no generator string needed.

Ninja + Developer Command Prompt also works:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Need: **Desktop development with C++** workload (MSVC, Windows SDK, CMake optional). No MFC required.

Targets: `CameraCut`, `sendmsg`, `fake_mch`.

## CI and release zip

`.github/workflows/build.yml` builds the bridge on `windows-latest` (x64,
Release), runs the native and Python tests, and packages the result with
`.github/package.ps1`. Every push and PR to `main` uploads a `skycut-dev-<sha>`
workflow artifact. Pushing a version tag (for example `1.2`) also publishes
`skycut-<tag>.zip` as a GitHub release.

The zip mirrors the repository layout, so `install.ps1` finds its patchers in
`..\tools\`. It holds the Corel macros, the vendor `CameraCut/` files, the
built `camera-cut-bridge/bin/CameraCut.exe` and `sendmsg.exe`, the install
scripts, the docs, `INSTALL.txt`, and `SHA256SUMS.txt`.

## Install

Elevated, once:

```
powershell -ExecutionPolicy Bypass -File install\install.ps1 -BridgeExe path\to\CameraCut.exe
```

`-InstallDir` defaults to `C:\Program Files\CameraCut`. `-RepoMch` is an optional vendor `CameraCutMch.exe` (file or directory).

The script backs up existing `CameraCut.exe` / `CameraCutMch.exe` to `*.vendor.bak` (does not overwrite an existing bak), copies the bridge over `CameraCut.exe`, patches the Mch manifest if present, and grants modify on the install dir to Builtin Users **by SID** (`*S-1-5-32-545`) plus the current user so SKYMark can write `CameraCut.cfg` on non-English Windows (e.g. `Usuarios`).

Uninstall:

```
powershell -ExecutionPolicy Bypass -File install\uninstall.ps1
```

Restores `*.vendor.bak` if present. Does not undo ACL changes unless `-ResetAcl`.

## Scoped guías patch (not needed)

The current bridge emits no provenance marker, so this patch has no effect on
its jobs and the marks are not cut. It is kept for reference only. To apply it
anyway, from `camera-cut-bridge/`, elevated:

```powershell
powershell -ExecutionPolicy Bypass -File install\install.ps1 -BridgeExe .\build\Release\CameraCut.exe -PreserveGuides
```

Python 3 is needed by installation/patch tools, not daily automatic conversion.
The scoped patcher uses only the Python standard library. It rejects unknown
vendor binaries; do not transplant offsets to another version.

`-PreserveGuides` applies the scoped patch after the manifest patch. Omitting
the option does not undo an existing scoped patch. To disable it, restore a
known original receiver or a matching full deployment snapshot.

The installer can replace the engine, seed configuration, create hardlinks,
and update ACLs. For a routine bridge-only update, back up the installation,
stop the relevant processes, replace only the intended executable, verify
its hash, and restart as the normal user. Stop both CameraCut processes and
Camera Cutter before updating a complete deployment.

## Backups and rollback

Keep a timestamped installation snapshot outside Program Files before updating,
including the engine, configuration, and existing vendor backups. Record and
verify SHA-256 hashes. A `*.vendor.bak` is a vendor original, not necessarily
the last working bridge deployment.

For runtime rollback, stop the relevant processes and restore the matching
bridge and receiver from one snapshot. Restore settings only if intended;
preserve the sharing/hardlink arrangement for `CameraCut.cfg` and `default.fil`.
Avoid pairing the marker-emitting bridge with an unsupported receiver.

Tag `1.0` points to main commit `48b043bad36661eeaaae652dfbb9dcc6b267bae4`.
It predates this guide-conversion work. It is a source baseline, not the
verified test7 deployment. Git tags do not contain uncommitted changes or
installed executables.

See [testing](testing.md) before deployment and
[the findings](investigation-findings.md) for supported hashes and limits.

