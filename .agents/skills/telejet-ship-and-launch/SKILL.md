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

## Fast feature loop

Measured on the owner's PC (Ryzen 9 5950X, 32 GB, SATA SSD), Release build:

| Change | Rebuild cost |
|---|---|
| one `.cpp` file | 15-80 s compile + 40 s link (up to ~2 min with a cold file cache) |
| `telejet/telejet_settings.h` | ~15 translation units, ~1.5 min |
| a `lang.strings` key | ~650 translation units (`lang_auto.h`), ~10 min |
| `ui/widgets/widgets.style` | ~710 translation units |
| `data/data_session.h` / `apiwrap.h` / `history/history.h` / `core/application.h` / `core/core_settings.h` | 580 / 360 / 340 / 300 / 260 translation units |

Keep every iteration on the first rows:

- **Strings:** declare new TeleJet strings as `TeleJet::Phrase{ u"English", u"Русский" }` (`telejet/telejet_lang.h`) next to the code that shows them; call `phrase()` for a live producer and `phrase(tr::now)` for the current value. Do not add `lang.strings` keys.
- **Styles:** never edit upstream `.style` files. Put TeleJet styles in `telejet/telejet.style`; when the first one is needed, create the file and add it to `style_files` in `Telegram/cmake/td_ui.cmake`.
- **State and logic** live in `telejet/` (own headers included only by the few files that need them). Upstream code gets one-line hooks in `.cpp` files that call into `telejet/`; avoid adding members to the heavy upstream headers above.
- **Batch:** draft several features, then build and fix them together; push to `dev` once per work block (each push runs the Linux CI check, full 3-platform builds run nightly).

## Steps

### 1. Implement Completely
- Complete all required C++ (`Telegram/SourceFiles/telejet/` and minimal upstream hooks), strings (`TeleJet::Phrase`), and CMake/CI updates.
- Keep upstream `tdesktop` edits minimal and clearly annotated with `// TeleJet:` comments.
- Preserve cross-platform builds (`Q_OS_WIN`, `Q_OS_MACOS`, `Q_OS_LINUX`) and clean warning checks (`/W4 /w15038 /w14265`). GCC rejects some code MSVC accepts (for example a `?:` between different `rpl` producer types); the Linux CI check catches it.

### 2. Build Release Binary
- Run the incremental Windows x64 Release build (it also moves a running `out/Release/TeleJet.exe` aside as `TeleJet.prev*.exe` so the linker can write the new one):
  ```powershell
  cmd /c "tools\build_win64.cmd Release"
  ```
- Only build through this script: it pins the console code page that ninja needs to track header dependencies.
- Fix any compile or link issues until the build finishes with exit code `0` and writes a fresh `out/Release/TeleJet.exe`.

### 3. Run Isolated Smoke Test
- Launch the built executable against a clean temporary `-workdir` with `-debug` (never touching the user's live `tdata`), wait a few seconds, send `-quit`, inspect `log.txt` for expected initialization/telemetry lines and zero crashes, then delete the temporary folder.

### 4. Commit & Push to GitHub
- Review `git status` and `git diff --stat`.
- Commit the scoped changes cleanly and push to `origin dev`.
- Confirm the push succeeded and capture the pushed commit SHA.

### 5. Launch the Updated Version on the User's PC
- Close any previous running `TeleJet` instance cleanly (`-quit`).
- Launch `out/Release/TeleJet.exe` via `Start-Process`.
- Verify the window is visible on the user's interactive desktop. If the command runner operates on an isolated non-interactive desktop where GUI windows cannot appear on the user's screen, stop any invisible process immediately (do not leave a hidden process locking `tdata`, and never attempt sandbox/session bypasses), inform the user clearly, and provide the exact binary path.

### 6. Final Summary
- Report concisely: what was implemented, verification results, pushed commit SHA, and app launch status.
