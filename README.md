# OmaSound

A native Omarchy desktop audio window for output device control, 10-band equalizer profiles, and a live 80s hi-fi spectrum analyzer.

**Current state:** Native C++/Qt Quick fixture build ([ADR 0003](docs/decisions/0003-native-omarchy-app.md)). Floating `1200 × 800` window following the active Omarchy theme, Hyprland window rounding, and language live. Output controls, profiles, and the demo spectrum signal are synthetic fixtures — live audio is untouched. Atomic disk persistence and live PipeWire output EQ / FFT spectrum capture are next.

## Build, test, and run

Requires `base-devel`, `cmake`, `qt6-base`, `qt6-declarative`, `qt6-svg`, and `qt6-wayland` (all standard on Omarchy).

```sh
./bin/build
./bin/test -V
./build/omasound
```

OmaSound is kept separate from the stock top-bar audio panel and hidden from `Super + Space` (`NoDisplay=true`) while in development. Do not run `cmake --install` unless you explicitly want a local binary installed.

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Space` | Toggle equalizer on/off |
| `P` | Toggle fixture demo spectrum signal |
| `M` | Mute or unmute output |
| `F` | Flatten all 10 bands |
| `Up` / `Down` | Switch output profile |
| `N` | Create a new custom profile |
| `S` | Save changes (or Save as copy for built-in presets) |
| `Esc` | Revert unsaved EQ changes / close dialogs |
| `?` | Show or hide the shortcuts overlay |
| `Q` | Quit (prompts if there are unsaved EQ changes) |

## Verification & docs

- Lint QML: `/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml`
- Visual offscreen check: `omarchy agent look app --size 1200x800 --keys "Down P" -- ./build/omasound`
- See [OUTLINE.md](OUTLINE.md), [ADR 0003](docs/decisions/0003-native-omarchy-app.md), [contracts](docs/contracts.md), [development baseline](docs/development-baseline.md), [manual checks](docs/manual-checks.md), and [CONTRIBUTING.md](CONTRIBUTING.md).

Omarchy app scaffolding (`Theme`, `Translator`, build/test scripts, and QML conventions) follows Omarchy's MIT-licensed desktop apps; see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
