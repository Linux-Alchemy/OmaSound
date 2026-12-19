# OmaSound contracts

Status: Native Omarchy C++/Qt Quick fixture build with atomic C++ persistence (`StateStore`) under [ADR 0003](decisions/0003-native-omarchy-app.md). Live PipeWire output EQ and FFT spectrum seams are next (Phase 5R).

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

### Atomic Persistence Seam (`src/state_store.{h,cpp}`)

- Persists one version-1 JSON snapshot (`schemaVersion: 1`, `bandSchema: "10-band-v1"`) to `$XDG_STATE_HOME/omasound/state.json` (fallback `~/.local/state/omasound/state.json`).
- Contains only `nextCustomId`, `customProfiles` (max 256), and committed `effective` (`activeProfileId`, `eqEnabled`, 10 finite `gains` in `[-12.0, +12.0]`). Factory presets stay code-owned; device selection, volume, mute, and unsaved drafts are never persisted.
- Writes atomically via `QSaveFile` with `setDirectWriteFallback(false)`, owner-only permissions (`0700` dir, `0600` file), `fsync` before `commit()`, and parent-directory `fsync`.
- Refuses unknown keys, malformed/oversized (> 1 MiB) files, invalid gains/names, dangling `activeProfileId`, symlinks (leaf file or app directory), and non-regular files.
- First run (file absent) starts neutral/bypassed without creating a file. Corrupt/unreadable state enters a visible blocked state (`storageBlocked == true`, `storageError` non-empty) with `retryLoad()` and refuses all writes so existing disk data is never silently overwritten.
- Healthy storage shows no banner (`storageError == ""`). Transient write failures keep unsaved drafts and prior disk state intact and surface `storageError` visibly (`clearStorageError()` dismisses when not blocked).
- Dirty-navigation Save failures: on a factory/neutral profile, `saveDialog` stays open showing `saveError` and retains the pending action so retrying Save completes it once writable; on a custom profile, `resolvePending("save")` clears the modal pending state so the inline `storageBanner` is immediately visible without trapping the user behind a dialog, while keeping `dirty == true` and refusing to navigate or quit.

### Output Spectrum Analyzer Seam

- `signalActive: bool`, `spectrum: QVariantList` (30 values in `[0.0, 1.0]`), `spectrumPeaks: QVariantList` (30 peak-hold positions in `[0.0, 1.0]`).
- When idle (`signalActive == false`), no timer runs and all 30 bars rest at `0.0`.
- Currently driven by a toggleable synthetic fixture signal (`P` / `Demo signal`) modulated by active EQ, bypass, volume, and mute. In Phase 5, this seam will connect to a real PipeWire output monitor FFT tap active only while audio plays and the window is visible.

## Verification Contract

- `/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml`
- `./bin/test -V` (offscreen `ctest`, zero compiler warnings, zero QML warnings)
- `omarchy agent look app --size 1200x800 --keys "Down P" -- ./build/omasound` (dark and `--theme catppuccin-latte` light themes)
