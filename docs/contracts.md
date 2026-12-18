# OmaSound contracts

Status: Native Omarchy C++/Qt Quick fixture build accepted under [ADR 0003](decisions/0003-native-omarchy-app.md) on 2026-12-17. Persistence (`QSaveFile`) and live PipeWire output EQ / FFT spectrum seams are next.

## Window & Desktop Lifecycle

- Single `ApplicationWindow` (`src/Main.qml`) using `QGuiApplication`, `QtQuick.Controls.Material`, and `setDesktopFileName("omasound")`.
- Floating fixed size **`1200 × 800`** (`minimumWidth/Height == maximumWidth/Height`) so Hyprland floats the window cleanly without modifying `~/.config/hypr/`.
- Kept separate from the stock top-bar audio panel and hidden from `Super + Space` (`NoDisplay=true` in `share/omasound.desktop`) until integration is explicitly decided.
- Closing (`Q` or compositor close) when `backend.dirty` is `true` intercepts close and prompts **Save / Discard / Keep editing**; clean close exits immediately.
- Live Omarchy integration via `Theme` (`colors.toml` light/dark palette + Hyprland `configreloaded` rounding via `.socket2.sock`, zero polling) and `Translator` (`~/.config/omarchy/language` + `src/i18n/*.json`).

## Output Backend Seam (`src/backend.{h,cpp}`)

All state exposed to QML is a `Q_PROPERTY ... NOTIFY` (never a stale `Q_INVOKABLE` getter); all mutations go through `Q_INVOKABLE` methods.

### Output Device & Volume (Strictly Independent of Profiles)

- `devices: QStringList`, `deviceIndex: int`, `volume: int (0..100)`, `muted: bool`
- `selectDevice(index)`, `setVolume(value)`, `toggleMute()`
- **Invariant:** Applying a profile, editing EQ, saving, reverting, flattening, or toggling EQ never modifies `deviceIndex`, `volume`, or `muted`. Changing `deviceIndex` carries the active EQ curve and enabled flag over.

### 10-Band Output EQ & Profiles

- Accepted ADR 0002 schema: 10 fixed bands (`31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz`), gain clamped to `[-12.0, +12.0]` dB (`0.5 dB` UI step).
- First run is neutral: `activeProfileIndex == -1`, `eqEnabled == false`, all 10 gains `0.0`.
- `profiles: QVariantList` (`{ id, name, factory }`) with 4 immutable built-in factory presets (`Music`, `Movies`, `Gaming`, `Podcast`) plus user custom profiles.
- `dirty: bool` is computed by value comparison against the committed baseline (`m_baselineEnabled`, `m_baselineGains`), not by counting edits.
- `flattenEq()` zeroes all 10 gains without changing `eqEnabled`, `deviceIndex`, `volume`, or `muted`.
- `revertChanges()` restores pre-edit `eqEnabled` and `gains` only.
- `requestSave()` updates a custom profile in place; for immutable factory presets or unnamed edits it opens the Save Profile dialog with a validated unique copy suggestion.
- Profile names are NFC-normalized and trimmed, 1–64 Unicode code points, no control characters, unique case-insensitively across the library.
- Dirty profile switch, New Profile, or Quit sets `hasPendingAction` and pauses for `resolvePending("save" | "discard" | "keep")`.

### Output Spectrum Analyzer Seam

- `signalActive: bool`, `spectrum: QVariantList` (30 values in `[0.0, 1.0]`), `spectrumPeaks: QVariantList` (30 peak-hold positions in `[0.0, 1.0]`).
- When idle (`signalActive == false`), no timer runs and all 30 bars rest at `0.0`.
- Currently driven by a toggleable synthetic fixture signal (`P` / `Demo signal`) modulated by active EQ, bypass, volume, and mute. In Phase 5, this seam will connect to a real PipeWire output monitor FFT tap active only while audio plays and the window is visible.

## Verification Contract

- `/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml`
- `./bin/test -V` (offscreen `ctest`, zero compiler warnings, zero QML warnings)
- `omarchy agent look app --size 1200x800 --keys "Down P" -- ./build/omasound` (dark and `--theme catppuccin-latte` light themes)
