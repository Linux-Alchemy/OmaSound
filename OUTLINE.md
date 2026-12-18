# OmaSound — Outline

> **Status:** revised agreed scope (ADR 0003, 2026-12-17) · **Next:** Phase 4 (atomic persistence) & Phase 5 (live PipeWire output EQ + FFT spectrum)
> **Build mode:** `orchestrated` — Matt designs and judges behaviour; agents implement under `vitruvius`.
> **Working notes:** `PLAN.md` and `local/` (private, Git-ignored). OmaSound is a working name.

## In one sentence

A native Omarchy desktop audio window for shaping output sound through saved 10-band equalizer profiles, paired with a live retro hi-fi spectrum bar.

## The itch and first user

Omarchy's built-in top-bar audio panel handles quick device switching and volume, but lacks the output sound shaping and classic hi-fi visual feedback Matt wants. Build for Matt's machines first as a clean, separate, on-demand tool; decide later whether to bind it to the bar/shortcut or package it for wider Omarchy release.

## Shape

**Native Omarchy C++/Qt Quick desktop app** (`omarchy-make-app` architecture: single binary via CMake, `QGuiApplication`, Material style, live `colors.toml` theme + Hyprland rounding, live Omarchy translations). Opens as a **floating `1200 × 800` window**, kept **separate from the stock top-bar audio panel** and **hidden from `Super + Space`** (`NoDisplay=true`) until Matt chooses how (or whether) to integrate it.

## Smallest useful version (v1)

- **Output-only audio controls:** manual output device selection, master volume, and mute.
- **Live 10-band output EQ** (`31.25 Hz`–`16 kHz`, `±12 dB`, `0.5 dB` UI steps) with immutable built-in **Music**, **Movies**, **Gaming**, and **Podcast** presets plus named custom profiles.
- **Profiles contain EQ settings only:** device selection, volume, and mute stay outside profiles. Switching devices manually carries the active EQ over; applying or reverting a profile never alters device, volume, or mute.
- **Live reversible editing:** slider changes are audible immediately once live audio is connected; Save commits (in place for custom profiles, or Save As copy for immutable factory presets); Revert (`Esc`) restores pre-edit EQ; switching profiles or closing with unsaved edits offers **Save / Discard / Keep editing**.
- **Per-side EQ on/off and Flat:** Bypass preserves the stored curve without erasing it; Flat zeroes all 10 gains without changing EQ on/off, volume, or mute.
- **80s hi-fi / `cliamp`-style live output spectrum bar:** 30-band segmented LED analyzer with falling peak-hold caps directly above the EQ deck, active only when sound is playing and the window is open (zero idle polling).
- **Persistent state:** saved custom profiles and effective output EQ survive restarts; first run starts neutral (flat and bypassed); corrupt storage fails visibly rather than silently resetting.

## Explicitly not doing (v1)

- Effects beyond EQ (noise suppression, compression, limiter, reverb).
- Automatic activity/app detection or profile switching.
- Per-app EQ or custom PipeWire routing UI.
- Taking over the stock top-bar audio panel or `Super + Ctrl + A` before OmaSound is proven daily-ready.

## Later pile

- Input / microphone EQ and dual-side profiles.
- Per-app playback volume rows.
- Optional top-bar integration, hotkey takeover, or replacing the stock audio panel.
- Optional CLI control (`src/cli.cpp` pattern) and `omarchy-pkgs` publication after personal acceptance.

## Riskiest assumption

An established PipeWire-based processing path (PipeWire `module-filter-chain` or EasyEffects) can deliver live, smooth 10-band output EQ and a live monitor FFT feed while preserving reliable manual device switching, curve carry-over, volume, mute, and clean recovery. Validate through a bounded trial on Matt's machine before committing to the backend.

## Product principles

1. **User choice persists:** no surprise device changes, profile changes, or startup resets.
2. **Editing is audible and reversible:** live preview honours Save, Revert, and dirty-navigation prompts without touching volume, mute, or device choice.
3. **Feels natively Omarchy:** restrained two-pane layout, live theme and Hyprland corner matching, keyboard-first shortcuts (`?`), quiet when healthy, zero idle polling.
4. **Matt judges by running it:** green tests are the floor; *venustas* and sound quality are accepted by hand.

## Decisions tracked as ADRs

- **[ADR 0001](docs/decisions/0001-host-boundary.md):** Historical Phase 1 Quickshell host boundary (superseded by ADR 0003).
- **[ADR 0002](docs/decisions/0002-profile-model.md):** Accepted 10-band schema and EQ-only/reversible profile invariants (partially superseded by ADR 0003).
- **[ADR 0003](docs/decisions/0003-native-omarchy-app.md):** Native Omarchy C++/Qt Quick app pivot, floating `1200 × 800` window, output-only v1, separate/hidden lifecycle, and live spectrum visualizer.
- **ADR 0004 (upcoming):** Output EQ engine, PipeWire integration, headroom policy, and live FFT spectrum tap.
- **ADR 0005 (upcoming):** Tuned output factory presets (`Music`, `Movies`, `Gaming`, `Podcast`).
