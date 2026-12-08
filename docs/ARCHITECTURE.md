# Tempo Drift architecture

How the pieces fit together, and the reasons behind the main decisions.

## Layers

```
            ┌────────────────────────────────────────────┐
            │ src/ui + src/main.c  (app state machine)   │  raylib input + windows
            ├────────────────────────────────────────────┤
            │ src/render + src/editor                    │  raylib drawing (swappable)
            ├────────────────────────────────────────────┤
            │ src/game (play, nonstop, settings)         │  run orchestration, raylib audio
            ├────────────────────────────────────────────┤
            │ src/game (player, world)  src/levels       │  pure simulation — NO raylib
            │ src/core (json, sha256, log)               │  (make test links only these)
            └────────────────────────────────────────────┘
```

The hard rule: **game logic never includes raylib.h**. `player.c`, `world.c`,
`level.c`, `analysis.c`, `json.c`, `sha256.c`, `log.c` are pure C. The test
suite links exactly those files, so a rendering rewrite later touches nothing
below the orchestration layer.

## Fixed timestep and the audio clock

The simulation runs at a fixed 240 Hz (`TD_DT` in `src/core/td.h`). The frame
loop does not step the world directly:

1. Every frame, read the current **clock target**:
   `GetMusicTimePlayed()` when a track is playing, otherwise a wall-clock
   accumulator (`src/game/play.c`).
2. Catch up the world to the target in fixed 1/240 s steps
   (`td_world_step`). If the target jumped forward beyond 250 ms (a stall),
   snap the sim to `target - 250 ms`; if it jumped backwards (a seek we did
   not cause), follow it back.
3. Level position is therefore a function of audio playback time, not frame
   counting — frame rate dips cannot desync the level from the music.

Speed portals make horizontal speed a pure function of x (piecewise-constant
zones), which gives two closed-form helpers used for music seeking and the
editor: `td_world_time_at_x()` and its inverse `td_world_x_at_time()`.

Death restarts respawn at the last checkpoint by seeking the music back to
the checkpoint's stored world time, so the next attempt starts in sync.

## World simulation (src/game/world.c)

- Objects live in a tile-indexed spatial structure (`bucket_start` /
  `bucket_items`): each object is registered in every tile it covers, so a
  query looks at 3 buckets regardless of level size.
- Collision resolution classifies each block overlap using the previous
  frame's feet/head positions: land on top, bump head from below, or die on
  the wall. The infinite floor is the same rule plus "was above the floor"
  so players inside a pit are not teleported onto it.
- Input: hold = auto-rejump on landing, tap = 90 ms buffered jump, plus
  60 ms coyote time after leaving ground.

## Non-Stop generator (src/game/nonstop.c)

- The speed ramp (1.0 → 2.0 over 90 s) is emitted as speed-portal objects, so
  the run stays deterministic and the x/time mapping stays closed-form.
- Patterns are drawn from a library, gated by difficulty (time ramp). Every
  hazard is followed by at least `2.2 × mult` tiles of floor, pits stay under
  `3 × mult` tiles (a jump covers `4.19 × mult`).
- With a track loaded, the next pattern waits for the next detected beat
  (when it is within the comfortable window), and gap sizes breathe with the
  local energy: louder sections get denser patterns.

## Audio (src/audio/)

- `decode.c` decodes MP3/OGG/WAV/FLAC to mono PCM for analysis only —
  playback uses raylib music streams. The vendored raylib is built with
  `-DSUPPORT_FILEFORMAT_FLAC`; against a system raylib without it, the
  Makefile link-probes for drflac symbols and compiles our own dr_flac.
- `analysis.c` — the simple beat/energy method, deliberately not a tempo
  estimator: 50%-overlapping 2048-sample windows (scaled by rate), mean
  square energy per window, positive flux between neighbours; a window is an
  onset when its flux is a local maximum (±2) above `1.5 × local mean flux
  + 0.02`; onsets closer than 120 ms merge. Reported beat time is the window
  center. Waveform: min/max peak pairs per 10 ms bucket; energy: RMS per
  bucket normalized to the loudest.
- `audio.c` hashes files with SHA-256 (streaming), and synthesizes all SFX at
  runtime into raylib Sounds — no audio files ship in the repo except music.

## Level loading (src/levels/level.c)

Levels are validated JSON (`docs/LEVEL_FORMAT.md`): known types only, ranges
on every property, size limits, at most one finish, 8 MiB file cap, and a
hardened parser (depth/count/length limits, finite numbers, strict UTF-8
escapes). Validation failures produce human-readable messages; the editor
round-trips through the validator before saving.

## Auto-jump bot (tests/test_levels.c)

The campaign gate: whenever the bot is on the ground it simulates two short
futures — "do nothing" (0.55 s) and "jump now" (0.80 s) — using full
save/restore of the world state, and jumps only when standing still dies and
the jump survives. Every shipped campaign level must be beaten by this bot,
which is what guarantees shipped levels are completable.

## Settings and persistence (src/game/settings.c)

Small JSON file in the user config dir (`$XDG_CONFIG_HOME/tempo-drift`,
`%APPDATA%/TempoDrift`, fallback `.`): volumes, fullscreen, per-level best
percentages, the Non-Stop high score, and recent music paths.

## Editor (src/editor/editor.c)

Objects are kept in **insertion order** (stable indices for undo/redo
commands); the world sorts its own copy at play time. Undo/redo is a pair of
command stacks (place/delete/move/modify). Playtesting serializes the level
through the validator (`td_level_to_json` → `td_level_parse`) and starts a
run at the camera position, seeking the attached track analytically.
