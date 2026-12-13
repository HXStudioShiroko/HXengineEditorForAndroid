# Assimp for Android arm64

`lib/android/arm64-v8a/libassimp.so` is a stripped arm64-v8a build of Assimp
(import-only, shared, Release) built from the upstream Assimp master source with
the Android NDK r27c toolchain.

- ABI: arm64-v8a only
- C API exports: `aiImportFile`, `aiReleaseImport`, `aiGetErrorString`
- Importers include FBX, glTF/GLB, DAE, OBJ, MMD/PMX, etc.
- License: see `LICENSE` (Assimp BSD-3-Clause).

The Android editor links this library only on `arm64-v8a`; no x86_64 Assimp is
shipped. Runtime playback uses baked `.hxskel` and never needs Assimp.
