---
name: telejet-ship-and-launch
description: >-
  End-to-end delivery workflow for TeleJet tasks. Activate whenever the user
  assigns a feature, bugfix, UI change, or performance optimization for
  TeleJet: implement completely, build the Windows Release binary, verify via
  smoke test, commit and push to GitHub, and launch the updated TeleJet.exe.
---

# TeleJet End-to-End Ship & Launch Workflow

When the user assigns a task in this repository, complete the entire lifecycle from code changes through Release build, smoke verification, GitHub push, and launching the updated desktop app. Do not stop at code edits alone.

## Steps

### 1. Implement Completely
- Complete all required C++ (`Telegram/SourceFiles/telejet/` and minimal upstream hooks), localization (`Telegram/Resources/langs/lang.strings`), and CMake/CI updates.
- Keep upstream `tdesktop` edits minimal and clearly annotated with `// TeleJet:` comments.
- Preserve cross-platform builds (`Q_OS_WIN`, `Q_OS_MACOS`, `Q_OS_LINUX`) and clean warning checks (`/W4 /w15038 /w14265`).

### 2. Handle Locked Binary Before Linking
- On Windows, `link.exe` fails with `LNK1104` if `out/Release/TeleJet.exe` is currently running.
- Before building, if `TeleJet.exe` is running, rename `out/Release/TeleJet.exe` to `out/Release/TeleJet.prev.exe` (or close it gracefully with `-quit`) so the linker can write the fresh executable.

### 3. Build Release Binary
- Run the incremental Windows x64 Release build:
  ```powershell
  cmd /c "tools\build_win64.cmd Release"
  ```
- Fix any compile or link issues until the build finishes with exit code `0` and writes a fresh `out/Release/TeleJet.exe`.

### 4. Run Isolated Smoke Test
- Launch the built executable against a clean temporary `-workdir` with `-debug` (never touching the user's live `tdata`), wait a few seconds, send `-quit`, inspect `log.txt` for expected initialization/telemetry lines and zero crashes, then delete the temporary folder.

### 5. Commit & Push to GitHub
- Review `git status` and `git diff --stat`.
- Commit the scoped changes cleanly and push to `origin dev`.
- Confirm the push succeeded and capture the pushed commit SHA.

### 6. Launch the Updated Version on the User's PC
- Close any previous running `TeleJet` instance cleanly (`-quit`) and remove `out/Release/TeleJet.prev.exe` if present.
- Launch `out/Release/TeleJet.exe` via `Start-Process`.
- Verify the window is visible on the user's interactive desktop. If the command runner operates on an isolated non-interactive desktop where GUI windows cannot appear on the user's screen, stop any invisible process immediately (do not leave a hidden process locking `tdata`, and never attempt sandbox/session bypasses), inform the user clearly, and provide the exact binary path.

### 7. Final Summary
- Report concisely: what was implemented, verification results, pushed commit SHA, and app launch status.
