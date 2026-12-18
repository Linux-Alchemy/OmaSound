# ADR 0003: Native Omarchy C++/Qt Quick App, Floating Window, Output-Only v1 & Spectrum Visualizer

- **Status:** Accepted by Matt on 2026-12-17
- **Date:** 2026-12-17
- **Supersedes:** [ADR 0001](0001-host-boundary.md); partially supersedes [ADR 0002](0002-profile-model.md) (retains 10-band schema and EQ-only/reversible profile invariants; narrows v1 to output-only and replaces the QML/Python plugin runtime with C++/Qt Quick)

## Context

Hands-on review of the Phase 1–2 Quickshell plugin fixture on 2026-12-17 showed two clear problems:

1. **Omarchy fit (*venustas*):** A persistent 1200 × 800 workbench hosted inside `omarchy-shell` fought the shell's popup/panel design and looked over-complex compared to Omarchy's native desktop apps (`Omacut`, `Monologue`, `Folio`, `Plain`, `Omawrite`, `Omacalc`), which follow the `omarchy-make-app` standard.
2. **Scope weight:** Carrying simultaneous input + output EQ and per-app stream sliders from day one crowded the surface before live output EQ was even proven.

A bounded spike (`spike/omarchy-app-ui`) tested the native `omarchy-make-app` pattern on Shadowvault (C++/Qt Quick, Material style, live `colors.toml` theme + Hyprland rounding, output-only controls, floating `1200 × 800` window, and a 30-band segmented LED spectrum bay with peak-hold caps). Matt confirmed the native Omarchy direction immediately and directed locking it onto `master`.

## Decision

1. **Architecture — Native Omarchy App (`omarchy-make-app`):**
   - Build OmaSound as a single C++/Qt Quick binary (`CMake`, `QGuiApplication`, `QtQuick.Controls.Material`), matching Omarchy's own desktop apps (`CMakeLists.txt`, `bin/build`, `bin/test`, `src/`, `tests/`, `share/`).
   - Follow Omarchy live via `Theme` (`~/.local/state/omarchy/current/theme/colors.toml` light/dark palette + Hyprland `decoration:rounding` via `.socket2.sock` `configreloaded` events, zero polling) and `Translator` (`~/.config/omarchy/language` + compiled `src/i18n/*.json` catalogs).
   - Keep C++ (`Backend`, and later `AudioEngine` / `SpectrumTap` / `StateStore`) responsible for all logic, validation, files, and audio processes; keep QML (`src/Main.qml`) focused on layout, bindings, and keyboard interaction.
   - Retire the Quickshell plugin scaffold (`manifest.json`, `BarWidget.qml`, `Panel.qml`, `Service.qml`, `models/*.js`, `helpers/*.py`, `tools/preview`) from the active tree (preserved in Git history at `95c0d98`).

2. **Window & Desktop Integration (Separate & Hidden for Now):**
   - Float at a fixed **`1200 × 800`** window size (`minimumWidth/Height == maximumWidth/Height`) so Hyprland floats it cleanly without modifying `~/.config/hypr/`.
   - Keep OmaSound **separate from the stock top-bar audio panel** and **hidden from `Super + Space`** (`NoDisplay=true` in `share/omasound.desktop`; launched on demand while building). Deciding whether to keep it separate, bind a hotkey/bar button, or replace the stock audio panel is deferred until OmaSound is rock solid.

3. **v1 Feature Scope — Output-Only + Live Spectrum Visualizer:**
   - v1 focuses strictly on **output audio**: output device selector, output volume/mute, 10-band output EQ, EQ bypass, Flat, and output profiles (immutable built-in `Music`, `Movies`, `Gaming`, `Podcast` + named custom profiles).
   - **Input/microphone EQ** and **per-app volume controls** move to the Later Pile.
   - Add an **80s hi-fi / `cliamp`-style 30-band segmented LED output spectrum analyzer** with falling peak-hold caps directly above the 10-band EQ deck. It stays dormant with zero timers/CPU when silent or hidden, and will read the live PipeWire output monitor stream via FFT once live audio is connected.

4. **Carried-Forward ADR 0002 Invariants:**
   - Ten fixed output bands (`31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz`), `±12 dB` range, `0.5 dB` UI step, neutral/bypassed first run.
   - **Profiles contain EQ only:** selecting, saving, reverting, flattening, or toggling EQ never alters device selection, volume, or mute; changing the output device carries the active EQ over.
   - **Reversible editing:** value-based `dirty` comparison against the committed baseline, `Revert` restores pre-edit EQ only, dirty profile switches or close requests prompt **Save / Discard / Keep editing**.
   - **Atomic persistence (next phase):** use Qt's `QSaveFile` with `setDirectWriteFallback(false)` under plugin/app-owned XDG state storage, refusing corrupt state rather than silently resetting it.

## Consequences

- The repository root adopts the standard Omarchy app layout (`./bin/build`, `./bin/test`, `./build/omasound`), tested offscreen on every change with `ctest` and visually verified with `omarchy agent look app`.
- Proving live output EQ (next engine spike) is significantly simpler without simultaneous microphone DSP routing, and C++ talks directly to PipeWire / the chosen DSP engine without a Python JSON bridge.
- Distribution shifts from the Omarchy Plugin Marketplace to local installation (`cmake --install`) and, if later desired, an `omarchy-pkgs` recipe.

## Rejected Alternatives

- **Continue restyling the Quickshell plugin (`Panel.qml`):** kept fighting shell-panel constraints, Python subprocess plumbing, and visual divergence from Omarchy's native apps.
- **Let Hyprland tile the window full-screen:** stretched the 10-band EQ faders into overly tall, imposing bars on large monitors.
- **Keep input EQ and per-app streams in v1:** cluttered the window and doubled backend risk before output EQ was even proven.
