# Contributing to Tempo Drift

Thanks for helping out! This document covers the two most common
contributions — **levels** and **code** — and the rules that keep the repo
clean and legally unencumbered.

## The one hard rule: original work only

Tempo Drift is its own game. Do not submit anything you did not make yourself:

- **No Geometry Dash content** — no assets, art, music, level recreations,
  level names, or anything derived from it. Same for any other commercial
  game. If your level is "inspired by" a specific other game's level, it does
  not belong here.
- **No copyrighted assets of any kind.** Music you contribute must be your
  own (CC0/CC-BY, credited) or generated with `tools/make_tracks.py`.
- Levels must not embed audio. They reference a track by title, artist,
  duration and SHA-256 hash (see docs/LEVEL_FORMAT.md).

## Submitting a community level by pull request

1. Build your level in the in-game editor and save it as JSON.
2. Validate and playtest it:
   - it loads in-game without errors (the loader validates everything),
   - it can be completed — the auto-jump bot must be able to beat it (see below).
3. Copy the file to `levels/community/your_level_name.json`
   (kebab-case, please, e.g. `midnight_sprint.json`).
4. If your level references a track:
   - either point it at one of the bundled tracks (see `assets/music/`), or
   - include your own CC0/CC-BY track in the same PR under `assets/music/`
     and add it to CREDITS.md.
5. Open the PR against `main`. CI and reviewers run:

   ```sh
   make test    # includes the auto-jump bot beating every campaign + community level
   ```

   A level the bot cannot beat is a level most players cannot beat — unless
   you *intend* an expert level, in which case mention it in the PR and we
   can exempt it with a note in the level's description.

### Level checklist

- [ ] `meta.name`, `meta.author`, `meta.difficulty` filled in
- [ ] exactly one `finish` object
- [ ] a few checkpoints on longer levels
- [ ] loads with no validation errors (`make test`)
- [ ] the auto-jump bot completes it
- [ ] all content is original

## Code contributions

- C11, raylib (+ raygui in the editor) only. No other engines or frameworks.
- Keep game logic (physics, levels, procedural decisions) out of the render
  and UI layers; the pure modules must keep building without raylib
  (`make test` links only `src/core`, `src/levels`, `src/game` simulation
  and `src/audio/analysis`).
- Run `make test` and `make` before pushing; fix all warnings you introduce
  (`-Wall -Wextra -Wpedantic`).
- New level-format fields need a validator range and a test in
  `tests/test_levels.c`. The loader must reject anything invalid with a
  clear message; a malicious or corrupt level file must never crash the game.
- Match the existing style: `td_` prefixes, fixed-size buffers in structs,
  snake_case, no globals in game logic.

## Reporting bugs

Open an issue with: what you did, what happened, what you expected, your OS
and how you built (`make` output is fine), and the level file if one is
involved.
