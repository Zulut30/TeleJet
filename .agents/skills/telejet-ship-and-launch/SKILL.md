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

Measured on the owner's PC (Ryzen 9 5950X, 32 GB, SATA SSD), Release build, wall time of `tools\build_win64.cmd` including the link:

| Change | Rebuild cost |
|---|---|
| nothing (no-op) | ~5 s |
| one `telejet/*.cpp` file | ~19 s (compile 2-15 s, development link ~13 s; ~45 s when the objects are out of memory) |
| a heavy upstream `.cpp` (`history_widget.cpp`) | ~80 s (compile ~60 s) |
| `telejet/telejet_settings.h` | 18 translation units, ~60 s |
| a `lang.strings` key appended at the end | 1-3 translation units and the lang codegen, 30-90 s |
| a new source file | +20 s once: CMake re-runs its source globs |
| `ui/widgets/widgets.style` | ~710 translation units |
| `data/data_session.h` / `apiwrap.h` / `history/history.h` / `core/application.h` / `core/core_settings.h` | 580 / 360 / 340 / 300 / 260 translation units |
| full rebuild | ~19 min |

Keep every iteration on the first rows:

- **Strings:** declare new TeleJet strings as `TeleJet::Phrase{ u"English", u"Русский" }` (`telejet/telejet_lang.h`) next to the code that shows them; call `phrase()` for a live producer and `phrase(tr::now)` for the current value. Unlike a `lang.strings` key, it needs no codegen and no separate Russian override in `lang/lang_instance.cpp`.
- **Settings:** declare a feature's settings as `TeleJet::Option<bool|int|QString>` (`telejet/telejet_option.h`) in the feature's own file. They live in the same `telejet_settings.json` with the policy overlay; never add members to `telejet/telejet_settings.h`. Show a boolean one in the TeleJet settings section with `TeleJet::AddOptionToggle(builder, option, title, keywords)` (`telejet/telejet_settings_rows.h`).

A new feature then looks like this, with both files listed in `Telegram/CMakeLists.txt` next to the other `telejet/` files:

```cpp
// telejet/telejet_example.h
namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace TeleJet {

[[nodiscard]] bool ExampleEnabled(); // for the upstream hook
void AddExampleSettings(::Settings::Builder::SectionBuilder &builder);

} // namespace TeleJet

// telejet/telejet_example.cpp
namespace TeleJet {
namespace {

const auto kEnabled = Option<bool>(u"exampleEnabled"_q, false);
constexpr auto kTitle = Phrase{ u"Example", u"Пример" };

} // namespace

bool ExampleEnabled() {
	return kEnabled.current();
}

void AddExampleSettings(::Settings::Builder::SectionBuilder &builder) {
	AddOptionToggle(builder, kEnabled, kTitle, { u"example"_q, u"пример"_q });
}

} // namespace TeleJet
```

The TeleJet section builder (`telejet_settings_section.cpp`) calls `TeleJet::AddExampleSettings(builder)` where the row belongs, and the upstream `.cpp` hook calls `TeleJet::ExampleEnabled()`.
- **Styles:** never edit upstream `.style` files. Put TeleJet styles in `telejet/telejet.style`; when the first one is needed, create the file and add it to `style_files` in `Telegram/cmake/td_ui.cmake`.
- **State and logic** live in `telejet/` (own headers included only by the few files that need them). Upstream code gets one-line hooks in `.cpp` files that call into `telejet/`; avoid adding members to the heavy upstream headers above. Iterate inside `telejet/*.cpp` (5-15 s to compile); the biggest upstream files take 50 s alone and 4-6 min during a full rebuild (`history_widget.cpp`, `history_item.cpp`, `info_profile_actions.cpp`).
- **Submodules** (`Telegram/lib_*`, `Telegram/codegen`, `cmake`) are upstream repositories checked out detached; TeleJet cannot push changes to them. Keep every change in this repository, under `Telegram/SourceFiles`, `Telegram/cmake` or `Telegram/Resources`.
- **Batch:** draft several features, then build and fix them together; push to `dev` once per work block (each push runs the Linux CI check, full 3-platform builds run nightly). Windows and Linux CI builds reuse the compiled objects of the newest dev build and compile only what changed since; `gh workflow run telejet-build.yml -R Zulut30/TeleJet --ref dev -f clean_build=true` compiles everything, and so does the Sunday nightly.

Loop tools:

- `powershell -NoProfile -File tools\dev_win64.ps1 [-Restart] [-ReleaseLike] [-NoSmoke] [-NoClang]` is one iteration in one call: it loads a cached MSVC environment (no 2.6 s `vcvars64.bat`), runs the clang check next to the build, prints only the compiler, linker and CMake errors of every failing file (UTF-8, without repeats), runs the smoke test after a successful build and, with `-Restart`, restarts the user's TeleJet on the new build. Unchanged tree: ~3 s, ~11 s with the smoke test.
- `python tools/clang_check.py [files]` parses the changed C++ files with clang-cl in 5-15 s each and catches the GCC/Clang-only errors that the Linux CI job reports hours later. `cp tools/hooks/pre-push .git/hooks/pre-push` runs it before every push.
- `powershell -NoProfile -File tools\smoke_win64.ps1` starts the build on a fresh temporary profile (in the tray), waits for startup, quits through the app and scans the logs for assertion failures, in about 10 s.
- `tools\build_win64.cmd` keeps compiling after a failed file (`-k 0`), links development builds without identical code folding (13 s instead of 25 s; the binary is 311 MB instead of 254 MB) at below normal priority. Pass `--release-like` before measuring binary size, memory or speed.
- `python tools\compact_objects.py` compresses the 16 GB of objects and libraries that the link reads with Windows WOF (XPRESS16K, 12:1: about 85% of them is mangled template names), keeping file times so ninja sees no change. A link that finds them out of memory (after a break, or when other programs use the RAM) takes ~45 s instead of 85-120 s. `dev_win64.ps1` runs it after every build that linked, for the objects that build rewrote uncompressed.

## Release

Only when the user asks for one: a release is a publication. The version is `kVersionStr` in `telejet/telejet_version.h`, and dev always carries the next unreleased version.

1. `powershell -NoProfile -File tools\release.ps1` picks the newest commit that a nightly or manual full build packaged (commits after it may only change `tools/`, `docs/`, `.agents/` or Markdown files) and writes a notes draft from its commit subjects to `out\release-notes-<version>.md`. Without such a build it shows how to start one (`gh workflow run telejet-build.yml -R Zulut30/TeleJet --ref dev`, about 2.5 hours); `-Build` tags HEAD and lets the tag build the packages itself.
2. Rewrite the draft in Russian for users: what changed for them, not commit subjects. Keep the download section.
3. `powershell -NoProfile -File tools\release.ps1 -Notes out\release-notes-<version>.md` tags that commit (the tag message becomes the release text) and pushes the tag. CI checks that the tag names `kVersionStr` and publishes the packages of the earlier full build in a few minutes, with a standalone `TeleJet.exe` and `SHA256SUMS.txt`; versions with a `-` suffix are pre-releases. The script then commits the next development version (`-Next`, by default the last number plus one) and pushes dev.

## Steps

### 1. Implement Completely
- Complete all required C++ (`Telegram/SourceFiles/telejet/` and minimal upstream hooks), strings (`TeleJet::Phrase`), settings (`TeleJet::Option`), and CMake/CI updates.
- Keep upstream `tdesktop` edits minimal and clearly annotated with `// TeleJet:` comments.
- Preserve cross-platform builds (`Q_OS_WIN`, `Q_OS_MACOS`, `Q_OS_LINUX`) and clean warning checks (`/W4 /w15038 /w14265`). GCC rejects some code MSVC accepts (for example a `?:` between different `rpl` producer types); run `python tools/clang_check.py` before pushing.

### 2. Build Release Binary
- Run the incremental Windows x64 Release build, with the clang check and the smoke test (step 3), in one call. The build also moves a running `out/Release/TeleJet.exe` aside as `TeleJet.prev*.exe` so the linker can write the new one:
  ```powershell
  powershell -NoProfile -File tools\dev_win64.ps1
  ```
  `cmd /c "tools\build_win64.cmd Release"` builds alone, with the full output.
- Only build through this script: it pins the console code page that ninja needs to track header dependencies.
- Fix any compile or link issues until the build finishes with exit code `0` and writes a fresh `out/Release/TeleJet.exe`.

### 3. Run Isolated Smoke Test
- Run `powershell -NoProfile -File tools\smoke_win64.ps1`. It never touches the user's live `tdata`: it starts the build against a clean temporary `-workdir` with `-debug`, waits for the `Cold startup ready` line, quits through `-quit`, scans the logs for `Assertion Failed!` and deletes the folder (a failing run keeps it for inspection).

### 4. Commit & Push to GitHub
- Review `git status` and `git diff --stat`.
- Commit the scoped changes cleanly and push to `origin dev`.
- Confirm the push succeeded and capture the pushed commit SHA.

### 5. Launch the Updated Version on the User's PC
- Run `powershell -NoProfile -File tools\dev_win64.ps1 -Restart`: it quits the TeleJet that runs on the `out/Release` profile through `-quit` (smoke-test profiles are left alone), starts the new `out/Release/TeleJet.exe` and waits for its `Cold startup ready` line.
- Verify the window is visible on the user's interactive desktop. If the command runner operates on an isolated non-interactive desktop where GUI windows cannot appear on the user's screen, stop any invisible process immediately (do not leave a hidden process locking `tdata`, and never attempt sandbox/session bypasses), inform the user clearly, and provide the exact binary path.

### 6. Final Summary
- Report concisely: what was implemented, verification results, pushed commit SHA, and app launch status.
