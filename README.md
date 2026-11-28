# A³ Tunes

Track preparation for the A³ system, the counterpart to Pioneer's rekordbox: it makes
the files StemDeck plays. It runs on the laptop; the rig only plays what it prepared.

Planned: stem separation, audio analysis (tempo, key, grid, phrases), editing of cues and
A³ Motion events, rekordbox library import, streaming-service downloads, and
ambisonic (all-round) and binaural encoding and decoding.

Its file is the **`.a3mkv`**: a Matroska file holding the original stereo track, four
stems and all metadata of a track. The file format lives in its own repository,
[a3-mkv-format](https://github.com/a3-audio/a3-mkv-format), which a3-tunes and StemDeck both link.

## Commands

`a3tunes` is a command-line orchestrator (a GUI follows later):

```sh
a3tunes prepare <audio> --out <dir> [--models <set>] [--dry-run] [--force] [--tools-dir <dir>]
a3tunes setup --separator <a3-stem-separator checkout> [--venv <dir>] [--tools-dir <dir>]
a3tunes token set  # store the Modal token id and secret, typed without echo
a3tunes token check
a3tunes --help
```

Exit codes: 0 ok, 2 failure or usage error. `--models` defaults to `space4`.

`prepare` prints the cost estimate first, e.g. `4.0 min of audio, set space4, about 216 GPU s,
about $0.07, estimate` (the separator's own rough figure: 0.3 GPU seconds per second of audio and
checkpoint run, at Modal's A10 price). `--dry-run` stops there: it uploads nothing, starts no tool
and needs no token. Separation and writing the `.a3mkv` follow.

`setup` installs the stem separator into a venv (default `~/.local/share/a3-tunes/separator`)
with `tools/setup-separator-venv.sh` (Python 3.12 or newer; the script reads no credentials), then
runs `modal deploy modal_app.py` from the checkout into your Modal account.

The Modal token is read from `MODAL_TOKEN_ID`/`MODAL_TOKEN_SECRET`, then
`~/.config/a3-tunes/modal.token` (mode 0600; refused if others can read it), then `~/.modal.toml`
(the profile named by `MODAL_PROFILE`, else the one marked `active = true`, else `[default]`). It never appears on a command line, in output or in an error message.

## Build and test

Needs JUCE 9 at `~/local/juce` (or `CMAKE_PREFIX_PATH`), the FFmpeg development libraries
(libavformat, libavcodec, libavutil, libswresample), GoogleTest and the submodules.

```sh
git submodule update --init third_party/a3-mkv-format third_party/a3-analysis   # not --recursive
git -C third_party/a3-analysis submodule update --init third_party/a3-library    # its gain laws
JOBS=2 ./test.sh        # builds the tests in build/, then runs them
```

## Submodules

| Path | What |
|---|---|
| `third_party/a3-mkv-format` | the `.a3mkv` reader and writer (`a3t-read`, `a3t`) |
| `third_party/a3-analysis` | tempo, bar phase, sections, waveform and the events file, shared with StemDeck |

Initialise them one by one, never `--recursive`: a3-analysis carries a3-mkv-format and a3-library
itself, but a3-tunes adds a3-mkv-format first and so shares one copy. a3-analysis still needs its
own `third_party/a3-library` checked out for the gain laws; a3-library's IEM submodule is not needed.
Both are pinned at the commits recorded in this repo.

## Status

Skeleton: the build, the option parser and the submodules. Separation, analysis and writing follow.
