# Credits

Tempo Drift is MIT-licensed (see LICENSE). Everything below ships with the
game; every entry lists what it is, who made it, and under which license.

## Libraries

| Library | Author | License | Used for |
| --- | --- | --- | --- |
| [raylib](https://www.raylib.org/) 5.5 | Ramon Santamaria and raylib contributors | zlib | windowing, input, drawing, audio playback |
| [raygui](https://github.com/raysan5/raygui) 5.0 | Ramon Santamaria and raygui contributors | zlib | editor side-panel controls |
| [dr_wav.h](https://github.com/mackron/dr_libs) | David Reid | MIT-0 / Unlicense (public domain dual-license) | WAV decoding (analysis) |
| [dr_mp3.h](https://github.com/mackron/dr_libs) | David Reid | MIT-0 / Unlicense (public domain dual-license) | MP3 decoding (analysis) |
| [dr_flac.h](https://github.com/mackron/dr_libs) | David Reid | MIT-0 / Unlicense (public domain dual-license) | FLAC decoding (analysis; playback via the vendored raylib) |
| [stb_vorbis.c](https://github.com/nothings/stb) v1.25 | Sean Barrett | public domain (Unlicense) | OGG decoding (analysis) |

The decode-only headers are downloaded by `tools/vendor-deps.sh`, pinned by
SHA-256. Note: raylib embeds its own copies of dr_wav/dr_mp3/stb_vorbis; the
game links against those implementations and only uses the headers for
declarations. FLAC playback is enabled in the vendored raylib build; when
building against a system raylib without it, the Makefile compiles our own
dr_flac copy.

## Bundled music

All three bundled tracks are original works composed in code for this project
by the Tempo Drift contributors (the synthesizer is `tools/make_tracks.py`,
pure Python standard library, deterministic):

- `assets/music/first_pulse.wav` — "First Pulse"
- `assets/music/neon_cascade.wav` — "Neon Cascade"
- `assets/music/drift_theory.wav` — "Drift Theory"

License: [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) — you
may use, remix and redistribute them for any purpose.

## Bundled sound effects

All sound effects are synthesized at runtime in C (`src/audio/audio.c`); there
are no SFX files. MIT, like the rest of the code.

## Art

All visuals are drawn procedurally with raylib shapes in
`src/render/` — there are no image assets. The default font is raylib's
embedded bitmap font (part of raylib, zlib).

## Bundled levels

The four campaign levels (`levels/campaign/`) are generated from
`tools/make_levels.py`, original designs built for the bundled tracks above.
MIT, like the rest of the code.

## Player music

Players load their own audio files from disk; the game hashes and analyzes
them locally and never uploads, embeds or downloads audio.
