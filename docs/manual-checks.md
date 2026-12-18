# Manual acceptance checks

## Phase 3 — Native Omarchy App Fixture Baseline (Accepted 2026-12-17)

Build and launch on demand:

```sh
./bin/test -V
./build/omasound
```

1. **Floating window & Omarchy look:** Opens as a floating `1200 × 800` window matching the active Omarchy theme and Hyprland corner rounding. Stock top-bar audio panel and `Super + Space` launcher remain untouched.
2. **Neutral first run:** Opens with `Output EQ`, EQ switched off, all 10 bands at `0.0`, and the spectrum bar dormant (silent unlit grid).
3. **Output independence:** Change output device, move volume, toggle Mute (`M`). Select `Music` (`Down`): EQ switches on with the Music curve while device, volume, and mute stay exactly as set.
4. **Live spectrum demo:** Press `P` (or click `Demo signal`). Watch the 30 segmented bars and falling peak-hold caps dance; boost/cut EQ bands, flip `EQ` (`Space`), and toggle `Mute` (`M`) to confirm the meter responds cleanly. Press `P` again to stop.
5. **Reversible editing & factory immutability:** Move a slider on `Music` (`Modified` appears, `Revert` and `Save as…` appear). Change device/volume, then press `Esc` (`Revert`): EQ restores to `Music`, device/volume stay untouched. Move a slider again and press `S`: Save dialog opens with `Music copy`, rejects blank/duplicate names, saves a new custom profile without altering `Music`.
6. **Dirty navigation & close:** Modify a band, then click another profile or press `Q`: modal **Unsaved changes** dialog offers **Save / Discard / Keep editing**.
7. **Shortcuts overlay:** Press `?` to open, `Esc` to dismiss.

*(All controls are synthetic fixtures in this slice; real audio is untouched. Persistence and live PipeWire audio checks will be added in Phases 4 and 5.)*
