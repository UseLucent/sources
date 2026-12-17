# Building in Visual Studio 2022

`Clarity.sln` is checked in. Open it and press **F5**. Nothing to generate, no CMake in the loop
for building.

## Steps

1. Open **`Clarity.sln`** (repo root).
2. Platform **x64**, configuration **Debug**.
3. **F5**.

The output lands in `build\msbuild\<Config>\Clarity.exe` with Qt and onnxruntime already staged
next to it by the post-build step. Run it from there — a bare copied exe will not find its DLLs.

Dependencies (Qt 6.8.3, onnxruntime 1.23.0, libsodium, nlohmann_json, spdlog) are already
vendored under `third_party\`. If they are missing, run:

```
powershell -ExecutionPolicy Bypass -File tools\fetch-deps.ps1
powershell -ExecutionPolicy Bypass -File tools\fetch-deps.ps1 -Force
```

`fetch-deps.ps1 -Force` also installs the vcpkg packages into `third_party\vcpkg_installed`,
which the project links against.

## Requirements

Visual Studio 2022 with **Desktop development with C++** and a Windows 10/11 SDK. MSVC only —
the vendored Qt is an `msvc2022` prebuilt, so MinGW/g++ cannot link it.

## Editing rules

- **Adding a .cpp:** add it to `Clarity.vcxproj` as a `<ClCompile>` entry. Nothing picks it up
  automatically anymore.
- **Two files with the same name:** MSBuild collides their objects. Give one an
  `<ObjectFileName>` (see `client\core\dxgi.cpp` and `client\payload\capture\dxgi.cpp`).
- **Touching a `Q_OBJECT` header** (`client\gui\widgets.h`): run `tools\gen-moc.cmd`, then
  rebuild. Without that you get unresolved `metaObject`/`qt_metacall` symbols.
- **Adding an include/lib directory:** `AdditionalIncludeDirectories` /
  `AdditionalLibraryDirectories` in `Clarity.vcxproj`.

## When it fails

**`Cannot open include file` for a Qt or onnxruntime header**
Dependencies missing. Run the fetch above.

**Unresolved `QObject::metaObject` / `qt_metacall` / `staticMetaObject`**
A `Q_OBJECT` header changed and the committed moc output is stale. Run `tools\gen-moc.cmd`.

**`LNK1104: cannot open file 'Qt6...lib'`**
Same cause as above — dependency tree missing or the version moved. Re-run the fetch with
`-Force`.

**`LNK2005`/`LNK1169` duplicate symbol**
Two source files share a base name. Add an `<ObjectFileName>` to one of them.

**Exe exits instantly, no window, or `0xC0000135`**
The Qt DLLs/platform plugin were not staged. That is the post-build step — it only runs when you
build through the project, so build `Clarity` first, then run the exe from its own folder.

## What is not in the solution

`clarity_loader` (the small login exe) and the payload DLL are CMake-only for now, as are the
`parity_*` / `unit_*` tests. The GUI builds all the shared code itself, so everyday GUI work
needs none of it.

Run the suites with:

```
ctest --test-dir build\vs -C Debug --timeout 60
```
