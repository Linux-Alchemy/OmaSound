# Development baseline

Updated 2026-12-17 on Shadowvault following [ADR 0003](decisions/0003-native-omarchy-app.md) (pivot to native C++/Qt Quick Omarchy desktop app).

| Component | Installed package (Shadowvault) |
| --- | --- |
| Omarchy | 4.6.1-1 |
| base-devel | 1-2 |
| CMake | 4.5.1-1 |
| Qt 6 Base | 6.12.1-1 |
| Qt 6 Declarative | 6.12.1-1 |
| Qt 6 SVG | 6.12.1-1 |
| Qt 6 Wayland | 6.12.1-1 |
| PipeWire CLI (`pw-cli`, `wpctl`) | installed (not yet wired in fixture build) |

These record the tested machine baseline, not a supported-version range. No packages were installed or upgraded for OmaSound.

## Build, lint, test, and visual verification

```sh
/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml
./bin/build
./bin/test -V
omarchy agent look app --size 1200x800 --keys "Down P" -- ./build/omasound
omarchy agent look app --size 1200x800 --theme catppuccin-latte --keys "Down P" -- ./build/omasound
```

- `bin/build` configures and builds `omasound_core` (`-Wall -Wextra`), `omasound`, and `omasound_tests` into Git-ignored `build/`.
- `bin/test` runs `ctest` offscreen (`QT_QPA_PLATFORM=offscreen`) covering:
  - Backend output-only invariants (neutral first run, device/volume/mute independence, value-based dirty tracking, Revert preserving manual device choices, Flat preserving EQ on/off, immutable factory presets, name validation, dirty switch resolution, dormant-when-idle spectrum signal).
  - Live `Theme` palette fallback, `colors.toml` parsing, and Hyprland event-socket rounding reload.
  - Live `Translator` fallback and strict `src/i18n/en.json` parity against every `qsTr()` / `tr()` call in `src/`.
  - Real `qrc:/Main.qml` window keyboard driving via `QTest` with zero QML warnings.
- `qmllint` must report zero warnings except the documented starter notice `Member "layoutDirection" not found on type "QQmlApplication"` (which works at runtime).
- `omarchy agent look app` captures offscreen PNGs across dark/light themes and dialog states so layout, contrast, and truncation defects are caught visually before hands-on review.

## Historical note

Earlier Phase 1–2 Quickshell plugin baseline records (`omarchy 4.5.0-3`, QML/Node/Python checks) remain preserved in Git history through commit `95c0d9858bc28f6588507ebb88ea29e79a7fac0b`.
