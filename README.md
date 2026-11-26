<p align="center">
  <img src="Telegram/Resources/art/telejet_master_logo.png" alt="TeleJet Logo" width="160" />
</p>

<h1 align="center">TeleJet</h1>

<p align="center">
  <strong>High-performance, security-focused cross-platform fork of Telegram Desktop for business &amp; IT professionals.</strong><br/>
  Native C++ / Qt for <b>Windows</b>, <b>macOS</b>, and <b>Linux</b>.
</p>

---

## Core Philosophy

**TeleJet** is engineered on top of official [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) (`v7.4.6`) with an uncompromising focus on **speed, low RAM footprint, zero telemetry, and operational security**, while keeping a clean isolated fork architecture (`Telegram/SourceFiles/telejet/`) for effortless upstream updates.

### Key Capabilities (Phase 1 — Foundation & Performance Core)

- **Performance Profiles (`Ultra` / `Turbo` / `Native`)** — instant one-click presets in **Settings → TeleJet**:
  - **Turbo (Default):** eliminates heavy GPU/CPU drains (chat effects, sticker/emoji autoplay, spoiler particle masks, animated chat backgrounds), caps off-screen preload pages, and enables background RAM trimming + LRU history unloading.
  - **Ultra (Max Speed):** maximum responsiveness and minimal RAM/CPU footprint (`0` off-screen preload pages, 15s background trim, tight LRU history cap).
  - **Native:** full Telegram animations while keeping fast deferred startup and OS memory trimming.
- **Cross-Platform OS Memory Trimming Engine:**
  - Automatically unloads off-screen heavy media views, clears `QPixmapCache`, and returns freed heap pages to the OS when minimized/inactive (`SetProcessWorkingSetSize` + `_heapmin` on Windows, `malloc_zone_pressure_relief` on macOS, `malloc_trim` on Linux).
  - Live RAM usage, cold startup latency (ms), loaded chats/heavy views telemetry, and one-click **"Optimize & trim RAM now"** inside Settings.
- **Safe LRU Inactive Chat Unloading:**
  - Automatically unloads view blocks of inactive chat histories from RAM (protecting all open windows, migrated chats, pending outgoing messages, and active network requests).
- **Fast Deferred Startup:**
  - Moves stale temporary/archive/webview disk cleanup and MIME database warmup off the cold-startup critical path.
- **Clean & Private by Default:**
  - Runs completely side-by-side with official Telegram Desktop (unique AppId & profile directory).
  - Crash report uploads and upstream auto-updater disabled at build time (`DESKTOP_APP_DISABLE_CRASH_REPORTS=ON`, `DESKTOP_APP_DISABLE_AUTOUPDATE=ON`).
  - Sponsored messages skipped cleanly at the request layer (toggleable).
  - **Ghost Mode:** granular control over outgoing read receipts (preserving explicit *Mark as read*), typing/recording indicators, and online status.
  - **Enterprise Policy Support:** IT admins can deploy `tdata/telejet_policy.json` to enforce performance and security defaults.

---

## Roadmap

- **Phase 1 (Current):** Performance Engine, OS Memory Trimmer, LRU History Unloader, Deferred Startup, Ghost Mode, Rebranding & Cross-Platform CI (Win/macOS/Linux).
- **Phase 2 (Security & Local Archive):** Encrypted local deleted/edited message history store, enhanced auto-lock & panic hotkey, phishing/attachment safety guardrails, hardware-enforced session hygiene.
- **Phase 3 (Business & IT Productivity):** Command Palette (`Ctrl+K`), workspace profiles, compact density themes, MDM/Enterprise policy schema.
- **Phase 4 (AI & Automation — BYOK):** Local/BYOK AI assistant (OpenAI / Anthropic / Gemini / Ollama) for thread summaries, translation, and draft replies with zero third-party middleware.

---

## Building Locally (Windows x64)

### Prerequisites
- Visual Studio 2022 / 2026 Build Tools with MSVC `14.44` (`-vcvars_ver=14.44`) & Windows SDK `10.0.26100.0`
- Git, CMake, Python 3.10+

### Build Steps
```bat
REM 1. Prepare ThirdParty & Libraries (one-time, cached in ..\ThirdParty and ..\Libraries\win64)
set SKIP_DUMPSYMS=1
Telegram\build\prepare\win.bat silent

REM 2. Configure & build Release binary (outputs out\Release\TeleJet.exe)
tools\build_win64.cmd Release
```

For production builds, set `TDESKTOP_API_ID` and `TDESKTOP_API_HASH` (from [my.telegram.org](https://my.telegram.org)) in your environment or GitHub repository secrets (`TELEJET_API_ID`, `TELEJET_API_HASH`).

---

## Cross-Platform CI/CD

GitHub Actions (`.github/workflows/telejet-build.yml`) automatically builds native binaries for:
- **Windows x64** (`TeleJet-Windows-x64.zip`)
- **macOS** (`TeleJet-macOS.zip`)
- **Linux x64** (`TeleJet-Linux-x64.tar.gz`)

Pushing a tag `v*` publishes a GitHub Release with all platform packages and `SHA256SUMS.txt`.

---

## License

TeleJet is free open-source software licensed under the **GNU General Public License v3.0 (with OpenSSL exception)**, inherited from [Telegram Desktop](https://github.com/telegramdesktop/tdesktop). See [LICENSE](LICENSE) and [LEGAL](LEGAL).
