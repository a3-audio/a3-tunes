# A³ Tunes

Track preparation for the A³ system, the counterpart to Pioneer's rekordbox: it makes
the files StemDeck plays. It runs on the laptop; the rig only plays what it prepared.

Planned: stem separation, audio analysis (tempo, key, grid, phrases), editing of cues and
A³ Motion events, rekordbox library import, streaming-service downloads, and
ambisonic (all-round) and binaural encoding and decoding.

Its file is the **`.a3mkv`**: a Matroska file holding the original stereo track, four
stems and all metadata of a track. The file format lives in its own repository,
[a3-mkv-format](https://github.com/a3-audio/a3-mkv-format), which a3-tunes and StemDeck both link.

## Install from the A³ apt archive

The package `a3tunes` installs the `a3tunes` command and the GUI `a3tunes-gui` (start it from the menu); it is a laptop tool. Add the signed archive once (suite `forky`, Debian testing, amd64; there is no `trixie` build of this package), then install:

```sh
wget -qO- https://a3-audio.github.io/a3-system/KEY.gpg | sudo gpg --dearmor -o /usr/share/keyrings/a3-audio.gpg
sudo tee /etc/apt/sources.list.d/a3-audio.sources >/dev/null <<EOF
Types: deb
URIs: https://a3-audio.github.io/a3-system
Suites: forky
Components: main
Signed-By: /usr/share/keyrings/a3-audio.gpg
EOF
sudo apt update && sudo apt install a3tunes
```

More: [installing A³](https://a3-audio.github.io/a3-doc/configuration/install.html).

## Commands

`a3tunes` is a command-line orchestrator (the GUI, `a3tunes-gui`, is described below):

```sh
a3tunes prepare <audio> --out <dir> [--models <set>] [--dry-run] [--force] [--no-analyze] [--no-enrich] [--tools-dir <dir>]
a3tunes add-waveform <file-or-dir> [--dry-run] [--columns-per-second N]
a3tunes events <library> [--replace] [--dry-run] [--rules v1|v2|v3|v4] [--only <set>] [--cache <analysis.xml>]
a3tunes analyze <file-or-dir> [--force]
a3tunes setup --separator <a3-stem-separator checkout> [--venv <dir>] [--tools-dir <dir>]
a3tunes token set  # store the Modal token id and secret, typed without echo
a3tunes token check
a3tunes --help
```

Exit codes: 0 ok, 2 failure or usage error; `prepare` also 3: the set was written but not analysed. `--models` defaults to `space4`.

`prepare` turns one track (WAV, AIFF or FLAC at 44.1 kHz, mono or stereo, at most 20 minutes;
anything else is refused before the upload, so convert other rates first) into
`<dir>/<name>.a3mkv`: the original as track 0 (FLAC 44.1 kHz / 24 bit), four stems
separated on your Modal account, the beat grid and section features (a3-analysis, in process),
the waveform. The file is verified before it takes its name. Then, unless `--no-analyze`, the
written set goes through ANALYZE, the same code as `a3tunes analyze` and the GUI's ANALYZE: the
server's analysis stored in the file, 3D events by rules v5 and hot cues on the free pads (in the
file), then its metadata (see below; `--no-enrich` skips that last step). There is no separate
events step with the older rules any more. When that chain fails the
set stays as written and prepare exits 3; `a3tunes analyze <set>` finishes it later. An existing file is only replaced with `--force`. A failure exits 2; Ctrl-C (or SIGTERM)
does the same at any point before the final write, and once that write has started it is
finished, and prepare exits 0 with the file in place.

The input's tags are carried into the file's track block in two ways. The common fields get
their own entries: title (the file name stays the title when there is no title tag), artist,
album, album artist, genre, label, composer, lyricist, remixer, comment, ISRC, year, track and
disc number (the part before a `/`) and rating (1 to 5). Names are matched without regard to
case, Vorbis-comment and MP4/ID3 spellings alike (`album_artist`, `albumartist`, `album artist`,
...); the first non-empty value wins (for year, track, disc and rating the first one that
parses). These values are cleaned: valid UTF-8; control, invisible and text-direction characters
removed; a NUL ends the value; trimmed; at most 512 bytes. In addition, **every** tag of the
file is kept verbatim in `track.tags` (format v1.3; `a3t info` shows it in the track's JSON),
with its case: copyright, URL, UPC, ReplayGain and anything else too, with
`track.title` and the fields above also appearing there. In those values a control, invisible or
direction character (a line break too) becomes one space, a NUL ends the value, and a value is
cut at 4096 bytes; at most 256 tags are read. A tag the format would refuse (an empty or
over-long name, a name with `=` or a control character, invalid UTF-8) is left out, and prepare
says `N tags skipped` on stderr; it never fails because of a tag. The container's own entries
(`major_brand`, `minor_version`, `compatible_brands`, `encoder`) are not tags. ReplayGain is
only kept as a tag; what it means for the track's gain is a decision still to be made. A format
whose tags the reader cannot give, or a file without tags, just gets none and no `tags` key.
Order, duplicates and case are kept exactly only where the container has no repeated name. For
Vorbis comments (FLAC, Ogg) the reader library joins a repeated name, whatever its case, into one
entry with `;` between the values and moves that entry to the end, before a3tunes sees it; a `;`
in a value cannot be told from such a join. Tags beyond the 256th are ignored without a note. Only the new file is written this way:
existing `.a3mkv` files are not changed, and a rerun needs `--force` to replace one.

`add-waveform` gives existing `.a3mkv` files the `waveform.bin` that `prepare` would have written,
so a player does not compute it on every first load. `<file-or-dir>` is one file, or a folder
scanned recursively for `*.a3mkv` (symbolic links are not followed; more than 20000 files is
refused). Per file it decodes each audio track once, in pieces of 64 Ki frames (never more than
one piece in memory; at most six hours a track), stores min and max of all channels per column
(`--columns-per-second`, default 150, 1 to 1000), checks the result with the library's
`checkWaveform`, stores it with `a3t::addAttachments`, and verifies the file again with the
library's verify. A file that already has a valid waveform is skipped. A file that is damaged,
written by a newer format, has no audio, is longer than six hours or cannot be decoded is refused
and left alone. One line per file (`ok`, `would add`, `skipped`, `refused`, `failed`), then a count
line. Exit 0 when every file was added or skipped, 2 when any was refused or failed, or the run was
interrupted (Ctrl-C or SIGTERM stops between files, or between pieces of audio, and never leaves a
half-written file).

**It rewrites the file.** The audio and every other attachment are copied bit for bit and `a3t.json`
only gains the pointer to the new attachment, but the file is replaced, through a temporary file
beside it and an atomic rename. Make a copy of the library before the first run, and try
`--dry-run` first: it does the whole computation and the checks, and writes nothing.

`events` prepares the A³ Motion events of every set in a StemDeck library, one set at a time, in
process (a3-analysis' rules, the C++ port of StemDeck's `stemdeck-prepare-events`; no Python, no
ffmpeg). The library is scanned as StemDeck scans it (loose stems and `.a3mkv`; an `originals` folder is
no set). Each set needs a grid: an `.a3mkv` carries its own, a loose set takes it
from StemDeck's analysis cache (`--cache`, default `~/.config/StemDeck/analysis.xml`); without one
it is skipped. The rules (`--rules`, default `v3`) read the stems' levels from the set's cache, or
measure them and store them there: a loose set's lie in the cache folder (see *Nothing beside a set*); an
`.a3mkv` keeps them **inside the file** (its `levels.json` attachment), keyed by the file's own audio, so
a rewrite of its metadata does not make them stale and no file lies beside it. When the events go
into the file, the levels go in the same rewrite; otherwise they go in after the events' write (the
set's lock, a check that it still holds the audio measured, a hard link as the way back, a whole
rewrite, a read-back), its `a3t.json` otherwise unchanged. A set open in Tunes or on a deck gets none
(no whole-file rewrite under an open set).
- A loose set's events go into the `<first stem>.a3events.json` the rig keeps beside it; a loose set
  without one is skipped (`no events file`): Tunes makes no file in the library. An `.a3mkv`'s go
  **into the `.a3mkv` itself**, so a copied set carries them, and no sidecar is made. The write takes the set's lock,
  refuses a file that changed since it was read, keeps a link to the old version, rewrites, reads the
  file back and compares it, and puts the old version back on any failure. Only when the rig keeps a
  sidecar `<name>.a3events.json` beside it do they go into that sidecar (only its events section
  changes; its other sections stay; `a3tunes fold` carries it into the file later). A set open in
  Tunes or on a deck without a rig sidecar is skipped (`in use`, "open on a deck, left for later"):
  no sidecar is made in the library for it.
- A set that has events is kept as it is; `--replace` redoes the prepared events and keeps every
  hand event (and an `.a3mkv`'s positions and widths); no prepared event lands within two beats of
  a hand event on its stem, and a set holds at most 512 events. A replace that leaves no event
  removes the events file (an `.a3mkv` without a sidecar then holds no events; its sidecar hides the
  file's own prepared events, or goes when it has nothing else to say).
- A damaged or newer events file, `.a3mkv` or sidecar, a sidecar of another track, and a v1 events
  file under an `.a3mkv`'s sidecar name are left alone and reported.
- `--dry-run` writes nothing at all, not even the levels.

One line per set (StemDeck's wording), then `done N (...), skipped N (...), failed N (...)`.
Failed means a set that should have been prepared and was not: stems that cannot be measured, no
length, a refused write, an interrupt. Exit 0 when none failed, 2 otherwise (and for a library that
is no folder, or `--only` naming no set). Ctrl-C or SIGTERM stops the run: every file is written
whole through a temporary and a rename or not at all, and the sets not visited are counted. Try
`--dry-run` on a library first.

`analyze` has the separation server (`a3tunes server set`) find the beats, downbeats, tempo and
events (build-up, roll, drop, breakdown) of `.a3mkv` files, and stores the answer in each file
without rewriting its audio. A five-track file goes up as one 8-channel FLAC, a stereo pair per stem
in bus order, and the job names the pairs with the server's stem names (api-v1.md 3.10): the stem
labels where they are such names (`low`/`bass`, `tops`/`drums`, `music`/`other`, `vocals`, one per
role), else the names of the model set the file was separated with, else `drums, bass, other,
vocals`. A file of the original alone goes up as its stereo original, without stem names; any other
layout is refused. Files already analysed are skipped unless `--force`. A set built from its stems
alone (`a3t build --no-original`, its track 0 silent) is an ordinary five-track file here: its stems
go up like any other's. In the GUI, ANALYZE at the right of the library's strip runs the same for
the selected tracks (already analysed ones are skipped; SHIFT and ANALYZE analyses them again, as
`--force`); the status line follows it, a failure shows as the window's problem. The GUI then
finishes each set it analysed, in the file (in its sidecar when the rig keeps one beside it; a set loaded
on a deck without one is left for later, so the window's own save never writes over them and no sidecar is
made in the library): its 3D events are made again by rules v5 (what
`a3tunes events --rules v5 --replace --only <set>` does: hand events stay, prepared shots are
redone), and the analysis' cue points go onto the hot cue pads the set leaves free. Those are the
server's `cues` when it sends any, else the first downbeat (INTRO) and the start of each drop
(DROP), breakdown (BREAK) and build-up (BUILD), each on the set's nearest bar line; a pad that holds
a cue is never touched, nothing lands within 4 bars of a cue the set holds, suggestions keep 8 bars
apart, and when pads run short drops go first, then phrase starts, then breakdowns, then build-ups.

The last step of that chain (the GUI's ANALYZE, `prepare` and the drop queue) looks the set up as LOOK
UP does, MusicBrainz (one request a second) and Discogs (the token `a3tunes enrich` and Settings use,
never settings.json), and fills the fields the set leaves empty (genre with the Discogs styles, label,
album, year, ISRC) into the file; a value already there is never replaced. Discogs styles that are
tags of the TAGS vocabulary (any group) are set as the set's MY TAGS, in the vocabulary's spelling; a
tag the set has stays, none is cleared. A style the vocabulary lacks is not set and the vocabulary is
not changed: it stays in the genre field, where the TAGS page offers it as a suggestion. This step
never fails the chain. Without a Discogs token set at all it is skipped, and the run says `no Discogs
token: metadata not looked up` once (prepare's output, the ANALYZE status line, the drop queue's
summary), never per set. With a token, no match, a refused token or a network error leave the set
with the rest and its line says `not enriched: <reason>` (the status line, prepare's output, the drop
queue's end report). `a3tunes analyze` itself does not run it.

What a `prepare` failure leaves depends on whether the stems were already paid for:
- before the separator was started (bad input or `--out`, missing tool, no token): nothing;
- inside the separation step: no `.a3mkv` and no kept stems. This includes failures after Modal
  has run and billed, such as `the separator wrote no single file for stem N` or
  `cannot move stem N`; that work is lost, and the keep rule below does not cover it;
- after the separation returned its four stems (analysis found no beat grid, the write was refused,
  an unexpected error, Ctrl-C): no `.a3mkv`, but the four stems are
  **kept** in `~/.local/share/a3-tunes/kept/<date>-<time>-<name>-XXXXXX/` (mode 0700; the name cut
  to 80 bytes) as `<name> - N - <label>.flac`, with `kept.txt` naming the input, the model set,
  the separator version and the stage that failed. Without an absolute `$HOME` the folder is
  `$TMPDIR/a3tunes-kept-XXXXXX` instead, which on a tmpfs `/tmp` is gone at the next reboot:
  move it out. The error prints the folder. A rerun of `prepare`
  separates again (and is billed again); to use the kept stems without that, copy the folder into
  a StemDeck library, where they play as one set. a3tunes never deletes kept folders: remove them
  by hand.
- if a stem cannot be moved there, or no kept folder can be made (full disk, bad `$HOME`), the
  message and `kept.txt` start with `INCOMPLETE:` and name the work folder, which is then left in
  place with the remaining stems. Move them out by hand; on a tmpfs `/tmp` they are gone at the
  next reboot.

The work folder (`a3tunes-XXXXXX`, mode 0700) is made in `$TMPDIR`, else `/tmp`, never in `<dir>`.
It holds the four stems as FLAC (a 20-minute track needs roughly 1 GB): where `/tmp` is a small
tmpfs, point `TMPDIR` at a disk folder.

Stopping a run while the separator works ends the local `stemseparator` process; the job it
started on Modal may keep running, and billing, until it finishes. Check the Modal dashboard if
you stopped a long track.

It prints the cost estimate first, e.g. `4.0 min of audio, set space4, about 216 GPU s,
about $0.07, estimate` (the separator's own rough figure: 0.3 GPU seconds per second of audio and
checkpoint run, at Modal's A10 price). `--dry-run` stops there: it uploads nothing, starts no tool
and needs no token.

A real run needs, all checked before anything is uploaded:
- the separator, installed by `a3tunes setup` (or `stemseparator` on PATH / in `--tools-dir`);
- a Modal token (see below).

The 3D events are made in-process by rules v5 (a3-analysis' rules on the server's analysis): no Python
and no `ffmpeg` on PATH are needed for them.

`setup` installs the stem separator into a venv (default `~/.local/share/a3-tunes/separator`)
with `tools/setup-separator-venv.sh` (Python 3.12 or newer; the script reads no credentials), then
runs `modal deploy modal_app.py` from the checkout into your Modal account.

The Modal token is read from `MODAL_TOKEN_ID`/`MODAL_TOKEN_SECRET`, then
`~/.config/a3-tunes/modal.token` (mode 0600; refused if others can read it), then `~/.modal.toml`
(the profile named by `MODAL_PROFILE`, else the one marked `active = true`, else `[default]`). It never appears on a command line, in output or in an error message.

### Nothing beside a set

The library holds the music files and nothing else: no lock, no cache, no set-aside file. What Tunes keeps
about a set lies in the cache folder defined by a3-mkv-format (`a3t/Cache.h`): `$A3_CACHE_DIR`, else
`$XDG_CACHE_HOME/a3`, else `~/.cache/a3`. Every write into a set flocks `locks/<key>.lock` there (key: the
SHA-256 of the set's canonical path), the lock a3t's addStems takes too; when that folder cannot be made
the write is refused. A loose set's levels lie in `levels/`. `a3tunes fold` and the FOLD button move the
sidecar or levels file they took into a set to `folded/<key>-<name>.folded-<date>-<time>` (a rename, or a
copy read back byte for byte before the original goes); the hard link a write keeps as its way back beside
the set is gone again once the file reads back, or renamed over the file when it is put back. A lock,
`.a3analysis.json` or `.folded-` file an older version left in a library is not touched: remove it by hand.

## GUI

`a3tunes-gui` is the editor's window, first version: the library, a track's waveform strip and
playback. It is built with the CLI unless CMake gets `-DA3TUNES_GUI=OFF` (then only `a3tunes` and its
tests are built, without JUCE's GUI and audio-device modules).

```sh
a3tunes-gui [--library <dir>] [--index <library.json>] [--open <file.a3mkv>] [--screenshot <out.png>] [--smoke]
```

- `--library <dir>` adds a folder to the library (it is remembered; later starts rescan it).
- `--index <file>` is the library index; default `~/.local/share/a3-tunes/library.json`. Playlists are kept
  as `playlists/<name>.m3u8` next to it. Tests and trial runs point it elsewhere so the real one is untouched.
- `--open <file>` opens a track at start.
- `--screenshot <out.png>` waits until the scan and the open are done, writes the window as PNG and quits;
  `--smoke` paints once and quits. Neither opens the audio device. Exit 0 when it painted, 2 otherwise.

The status line is also printed on stdout.

**Library.** As rekordbox and Traktor keep a collection: a JSON index that caches what the files say,
keyed by each track's uuid, so a moved file is found again. A file that is gone, or whose whole folder is
not there (a stick unplugged), leaves the list at the next rescan; a playlist keeps its entry, hidden until
the file is back.
A rescan reads only files whose path, size or modification time changed; it follows no symbolic links and
stops at 20000 files. Playlists are standard extended M3U8 (any player reads them); A3 Tunes adds a
`#A3UUID:` comment before each entry, and an M3U8 from another program loads by path. On the left: All
tracks, the folders, the playlists; above the table a search over title, artist and tags; the columns sort;
dragging rows onto a playlist adds them. A corrupt index is not overwritten: the run starts empty and says so.

**Dropping originals.** Drop original tracks (WAV, AIFF, FLAC at 44.1 kHz), or whole folders of them,
on the window: folders are searched through, and each track's set goes into the first library folder
under the path it had below the folder dropped (dropping `Techno` puts its sets into
`<library>/Techno/...`). A set of the same name anywhere in the library is not made again; one without
an analysis is only analysed. One question names what runs, what is skipped and the summed cost
estimate; then every track runs unattended, one after another: separation on the server, then ANALYZE
on the set in the library (the server's analysis, 3D events by rules v5, hot cues), the bar saying
which track of how many and its stage. A failed track never stops the run. A set whose analysis failed
stays in the library and is listed as not analysed; the failures are listed once at the end, and
dropping the same folder again does only what is missing.

**NEW a3mkv.** Loose stem files are not a set; the STEM page's NEW a3mkv key (in its SET section, there with
no track loaded too) makes one from four finished stems. The dialog has a row a stem with a file chooser
and a label field (the stem file's name until you type another: what the four stems are is yours to say;
RENAME changes it later), FOLDER to fill the rows from a folder holding exactly four audio files (path
order), the mix as an optional ORIGINAL (without one the set gets a silent original; the mix's tags fill
the fields still empty and are kept as the set's original tags), the STEM page's TRACK fields, and the library
folder (the first one, or another). The file is `<Artist> - <Title>.a3mkv` (characters a USB stick's
file system refuses become `_`). CREATE, live once the four stems are chosen, checks every file first:
WAV, AIFF or FLAC, 44.1 kHz, all exactly as long (frames), and a name not taken; a refusal names the file
and the numbers, and nothing is resampled, cut or padded. Then a3t's writer (`writeTrack`, the one `a3t
build` uses) writes FLAC 44.1 kHz / 24 bit to a hidden temporary name in the library folder, which takes
the set's name only when it is complete, never over an existing file; a refusal, a failure or CANCEL
leaves nothing in the folder. The write runs off the window's thread, its steps on the status line. The
new set is selected in the library, not loaded; it has no grid, key, cues or 3D events until ANALYZE.

**Pages.** A row of tabs over the window, the deck's keys: SOURCE, BROWSE, TAGS, PLAYLIST, SEARCH, MENU,
then PLAY and EDIT (with STEM, 3D, GRID beside it on the PLAY page). SOURCE and BROWSE show the library
(above); PLAY and EDIT > 3D are one page: the transport, the shot keys, the sphere left of the strip and the
event panel under both. MENU opens the Settings window. TAGS, PLAYLIST, SEARCH, STEM and GRID have no page
yet: their keys are dimmed and do nothing. The window starts on BROWSE; a track that opens brings PLAY up.

**Decks.** A3 Tunes plays through two fixed decks, A and B: StemDeck's own player (the deck engine
`a3-deck`: its stems decoded into memory, key lock, loops, the one-shots and the spatial ports), two of
them in one window. Two headers across the top of PLAY show each deck's title, time, PLAY, CUE and tempo
(the grid's BPM at the deck's speed); the selected deck is outlined, a click on a header selects it.
The strip, the event panel, the sphere, the shot keys, Space and the transport work on the selected
deck; a header's PLAY and CUE only on its own deck. CUE works as on a CDJ: standing, it sets the cue at the
playhead (on the beat with QUANTIZE); on the cue, it plays for as long as it is held and goes back; playing, it
goes back there and stands. X is the selected deck's CUE. The keys − and + beside
the tempo knob bend the pitch: while one is held its deck plays 4 % slower or faster (2 or 8 % on Settings > PLAY >
Decks), then exactly its tempo as before; comma and full stop do it for the selected deck. The knob and the BPM do not
move. A deck that follows by SYNC cannot bend, and SYNC switched on during a bend ends it; a bend of the leading deck
takes its follower along. BEAT JUMP, the keys under the hot cue pads, moves the playhead by 1 to 32 beats back or
forward: always whole beats from where it is, so the beat and SYNC hold; a tap on the number changes the size (16 at
first, one size for both decks, also on Settings > PLAY > Decks), Alt+Left and Alt+Right do it for the selected deck. A
running loop goes along; a jump that would leave the track does nothing, and without a beat grid the keys are greyed.
Loops: IN and OUT set one, LOOP ends it and starts the last one again. SHIFT is the three keys' second layer: LOOP is
BEATS, a loop of as many beats as the number beside it says (1 to 16, a tap steps it, 4 at first, one size for both
decks), from the playhead (from the nearest beat with QUANTIZE) without a jump. While a loop runs it gets that length;
it has it already: it ends. IN is ÷2 and OUT is ×2 of the running loop, from its start, down to a quarter beat. A loop
saved on a pad stays on the pad as it was. SYNC holds through a loop of a half or a quarter beat: only the place in the
half or quarter counts then. The selected deck's on the keyboard: L, Alt and -, Alt and +.
PLAY is green and blinks while the deck stands; CUE is
orange, steady on the cue, blinking away from it, dark while playing. They blink on the beat: the other deck's
while it plays, else the track's own tempo. Each deck keeps its own events document while the
other is shown, so selecting a deck changes nothing that plays. Opening a track (double click, Return,
a drop) loads the selected deck; LOAD A and LOAD B on the library page load the highlighted track into
that deck, and a finished load shows its deck. The two decks are summed at unity: there is no desk yet
(faders, EQ, crossfader come later). A deck decodes its set in the background after it loads; until then
it stands silent, and PLAY pressed meanwhile starts it when the set is in.

**Track.** Double click or Return opens it. The strip shows one row per stem with its events, or the
original alone (the Stems/Original buttons). Rows are named "Stem 1" to "Stem 4" and "Original", the titles
the writer gives the file's tracks; stems have no fixed function, so the stem labels in `a3t.json` (which the
conversion filled with names such as `low` or `vocals`) are not shown. Colours go by the stem's number.
Events look as on StemDeck's deck (both draw from a3-analysis' shared marker model): a block in the stem's
colour with a letter (`>` `<` orbit, `C` cross, `R` rise, `S` scat, `P`/`P-` pos set/reset, `W`/`W-` width
set/reset), a pos marker on its lane's top edge and a width marker on its bottom edge, an inactive event dim,
the selected one outlined in white; under them each event's run is a translucent band, a path's part
brighter. With more than 64 markers in view only the selected one keeps its letter. A file without a stored waveform gets one computed in memory
when it opens (the code of `add-waveform`); the GUI writes to an `.a3mkv` only when you save its events (below). Space plays and pauses, a
click in the strip seeks, the mouse wheel zooms.

**Events (editor, first part).** Under the strip and the sphere, the event panel edits the selected event
(click its marker): stem, beat (typed, or nudged by a bar or a beat), ACTIVE, and per type a shot's shape
(ORBIT, CROSS, RISE, SCAT; CROSS is stored as `ping`), length (1/4 to 8 bars), speed (a note value, 1/32T to 8 bars: an ORBIT laps, a CROSS or SCAT hops, once per value,
whatever the shot's length),
direction and seed, a Pos set's azimuth and elevation, a Width set's width, and the path (Delete path
removes all of it). "+ Shot", "+ Pos set", "+ Pos reset", "+ Width set", "+ Width reset" add an event on
the playhead's nearest beat; Delete event, Undo and Redo (500 steps). The values and steps are StemDeck's,
and an edit makes a prepared event a hand one, as StemDeck does. A file without a beat grid cannot be
edited (events are in beats), and the panel says so. On a wide window the panel groups its keys into
captioned tiles (SELECTED, TIME, the type's tiles, ADD AT PLAYHEAD, RECORD, EDIT, LISTEN), every key
with a tooltip. LISTEN holds STEMS, ORIGINAL, 3D and its mode (FULL | DECK). The editor's stem is chosen
in the strip: a click on a stem's lane (its name, or its wave beside the markers) chooses it and lights
its name; selecting an event chooses its stem, and the keys 1-4 do too. Left of the strip, the sphere shows every stem at the
playhead, from the top, the side or tilted; the selected stem is ringed, its path a dashed trail.
**Saving.** Ctrl+S writes the events into the file; Ctrl+Z undoes, Ctrl+Shift+Z (or Ctrl+Y) redoes.
**It rewrites the file**, as `a3t merge` and `add-waveform` do (`a3t::rewriteMetadata`): `a3t.json` is read
again from the file, only its events change and its revision goes up by one; the audio tracks and every
other attachment are copied packet for packet into a temporary file beside it, which is verified and renamed
over the original. A failure leaves the file untouched and no temporary behind. A save is refused, and the
edits stay, when the file changed on disk since it was opened (size or modification time; open it again),
when the rig's sidecar was shown with the events (merge it with `a3t merge` first), or when the file holds
more than the reader keeps (it would be cut). Opening another track or closing the window with unsaved edits
asks first: Save, Discard or Cancel. Make a copy of the library before the first save.

**3D REC.** The red "3D REC" key in the panel (or Ctrl+R) arms it. Then a press and drag in the
sphere is the blob:
- while the track plays, the blob's direction is recorded into the selected Pos set as its path, at the
  playhead's beat (relative to the event); a held blob keeps its place in the path;
- while the track stands, the blob sets the selected Pos set's start direction;
- with no Pos set selected, a new one is put on the stem (the selected event's, else the one in the Stem
  box) on the playhead's beat, starting where the blob is, and selected.

A new recording replaces the event's path from where it began: the old rest of the path is removed, never
mixed with the new one. Nothing records a width: a shot's own width is EDIT's WIDTH tile, until the shot ends. Points
are kept free, thinned to one per 1/16 beat and degree of change, unless **Snap** is on: then they sit on
the chosen grid (1/4 = a beat, 1/8, 1/16), the newest value of a step wins. Snap is off by default.
Recording stops, with a message, at the format's limits (256 points, 4096 beats, 16384 points a file).
One press-to-release is one undo step. The top view places the blob on the upper half; the side and tilt
views keep it on the half the stem is on. Without REC the sphere only shows.

**Shots.** The row under the transport holds StemDeck's one-shot keys for the editor's stem (the
panel's stem keys, or 1 to 4): ORBIT, CROSS, RISE, SCAT (the keys O, C, R, S; with Shift a shot starts
now instead of at the next bar), the length (`-` and `+`), the tempo (Up faster, Down slower), the
direction (Left reversed, Right forward) and QUANTIZE (on by default). A press plays the shot through the
3D preview as the deck plays it. With 3D REC armed it is also recorded, as the deck records: while the
track plays, at the next bar (Shift: the beat now, on the nearest beat with QUANTIZE); while it stands,
only placed at the playhead and not played. One press is one undo step. A taken slot (one shot per stem
and beat), a full list (512 events) or a file without a grid is refused, and the row says SLOT TAKEN,
LIST FULL or NO GRID. The keys do nothing while a text field is being typed in. The preview's mode key
beside 3D chooses FULL (every stem fully 3D where its events place it; a shot moves it and hands it back)
or DECK (as the deck plays it: a stem rests in the steady bed and only a shot lifts it).

**Sound.** Each deck's stems are summed to stereo (or its original plays alone), the two decks are added,
and the sum goes out through JACK, i.e. pipewire-jack, at 44.1 kHz. Without a JACK server the window works,
silent, and the status line says why. With 3D on, each deck's stems play through its own spatial engine
(the deck's, as on StemDeck), by default binaurally on the phones (two channels): each deck's binaural mix,
added. Original and Stems is a reload of the deck at the same position: it is silent while the other set
decodes (1.4 s for a 12-minute set on a3coreV01).
Settings, OUTPUT switches the preview to **speakers** instead: one speaker layout's main zone, decoded
as A3 Core decodes it (IEM's AllRAD decoder via a3-library). The speakers get JACK ports of their own,
client `A3 Tunes`, named as A3 Core names a zone's (`main_sub`, `main_top_1`, ...), and Settings shows a
row per output with the playback port it is linked to: by default output n on the graph's playback port
n (1:1 onto the card), or any port chosen there. The links are kept: a card unplugged and plugged in
again, or a restarted PipeWire, gets them back. Where that client cannot open, the speakers play on the
first channels of the audio device instead, one output per channel, sub first, and Settings says why.
The layouts are A3 Core's (`/usr/share/a3-engine/spatial` and the
ones saved on its SPEAKERS page, `~/.config/a3/engine/spatial/<name>/`) and A3 Tunes' own in
`~/.config/a3-tunes/layouts/<name>/`, in the same files (`main.decoder.json`, `main.parameters.json`,
optionally `variant.json` with a `name`). On speakers the decks' B-format is added and decoded once; the original, the 3D-off sum and what no event
moves play by Settings' Static Pan (sides, mono or front), through the same decoder. Phones or speakers, not both at once. A layout plays on all its
outputs or not at all: a device with fewer channels, a layout that cannot be read or a machine without
layouts is said in plain words in Settings and the phones play on. The transport shows PHONES or
SPEAKERS.

**Layout editor.** Settings, OUTPUT has New layout..., Edit layout... and Delete layout...: a machine
without A3 Core designs its own layouts there. The editor is IEM's own AllRADecoder editor (its table, 3D
view and energy map, as on A3 Core's SPEAKERS page) in a window of its own, with the layout's name, the
sub's channel and the crossover above it. Save makes the decoder with IEM and writes the layout to
`~/.config/a3-tunes/layouts/<name>/` in A3 Core's files: staged first and read back as the speakers
would read it, so a layout that would not load is never left behind and the reason is shown. A name with
a slash, a leading dot or two dots in a row, or one that is taken, is refused ("Club 5.1" is fine).
A3 Core's layouts are only ever a start: Edit layout... on one saves a copy among Tunes' own, never into A3 Core's folders. Saving one of Tunes' own under its own
name replaces it (and, when it plays, the new one plays at once); another name keeps both. Delete
layout... takes only Tunes' own, never the one playing, and always asks first, naming the folder. IEM's
noise buttons play nothing here: test noise is A3 Core's.

Known limits of this version:
- The Stem/Original switch reloads the deck: a short silence while the other set decodes. Opening a
  track into one deck while the other deck's open is still being read cancels that one.
- The same file in both decks has two event documents: the second save is refused (the file changed on
  disk since it was opened), as for any file saved elsewhere.
- Memory and CPU (measured on a3coreV01, 4 cores, 8 GB): a deck holds its set decoded as float, 4 bytes
  per sample, so two 12-minute sets of four stereo stems hold about 1.8 GB; the process peaked at 2.2 GB
  with the two largest sets of the library loaded. Both decks playing with key lock, a loop and live
  shots take on average 0.76 ms of a 1.45 ms block at 64 frames (worst block 1.9 ms: over the budget)
  and 1.09 ms of 2.90 ms at 128 frames (worst 2.0 ms). A deck measures the sections of every set it
  loads (and its tempo when the file has no grid), about 4.5 s of CPU for a 12-minute set, once: the
  results are kept in `~/.config/a3-tunes/deck-analysis-cache.xml` and the `sections` folder beside it.
- No tag editing. The speakers' port list offers the graph's playback ports (a sound card's), not other
  programs' inputs. The layout editor writes the main zone only, and its noise buttons play nothing.
- A track whose larger set would need more than 1.5 GiB (`previewBudgetBytes` in `src/ui/LoadedTrack.h`;
  about 19 minutes of four stereo stems) is refused as "too long for the preview in this version".
- The decks swap their speaker decoder with `std::atomic_load`/`std::atomic_store` on a `shared_ptr`, which
  libstdc++ implements with a small spin-lock pool: short, but not wait-free on the audio thread. A deck's
  player takes its set lock in every block (held elsewhere only for a pointer swap).
- JACK is needed for sound; there is no device selection yet.
- The first scan of a large library reads every file once (seconds per hundred files on a quiet disk, much
  longer on a busy one); a file's waveform is computed again each time it is opened until
  `a3tunes add-waveform` stores it.

## Build and test

Needs JUCE 9 at `~/local/juce` (or `CMAKE_PREFIX_PATH`), the FFmpeg development libraries
(libavformat, libavcodec, libavutil, libswresample), GoogleTest and the submodules. The GUI also needs
Rubber Band (`librubberband-dev`, pkg-config `rubberband`: the decks' key lock), the deck engine
[a3-deck](https://github.com/a3-audio/a3-deck) (the submodule `third_party/a3-deck`) and a3-library's
IEM submodule (the 3D preview).

```sh
git submodule update --init third_party/a3-mkv-format third_party/a3-analysis third_party/a3-deck   # not --recursive
git -C third_party/a3-analysis submodule update --init third_party/a3-library    # its gain laws
git -C third_party/a3-analysis/third_party/a3-library submodule update --init third_party/IEMPluginSuite   # the GUI
JOBS=2 ./test.sh   # builds the tests in build/, then runs them
```

Both runners point `A3_CACHE_DIR` at a folder of their own run before the first test (a3t's
`tests/TestCacheDir.cpp`), so no test takes a lock or leaves a file in `~/.cache/a3`.

`A3TUNES_DECK_DIR` names another checkout of a3-deck than the submodule (for work on the engine);
`test.sh` passes it to CMake when it is set, and a configured build keeps it. Some GUI tests
run only when asked: `A3TUNES_TEST_PICTURES=<folder>` writes pictures of the pages, and with
`A3TUNES_TEST_SET_A`/`_B` (copies of real sets) also prints the memory with two decks loaded and the
CPU of a deck's analysis; `A3TUNES_TEST_SAVE_SET` (a copy, which the test rewrites) saves a real set
while its deck decodes it.

The GUI runner (`a3tunes-gui-tests`) needs an X display; `test.sh` uses `DISPLAY` or else `:2` (the
Xvfb of the build host). Its windows stay off the desktop: they paint into images.

### End-to-end test

`tests/EndToEndTest.cpp` runs `prepare` on a 10 s clip with the real analysis and the real event
rules, with a PATH that holds no Python and no `ffmpeg`; only the separator is the fake from
`tests/fake-tools`. It checks that the
file verifies and that StemDeck's own reader (`A3mkvInfo`, `A3mkvStemReader` from a3-analysis) accepts it.
It is skipped, and reported as skipped, unless `A3TUNES_E2E=1`:

```sh
A3TUNES_E2E=1 ./build/a3tunes-tests --gtest_filter='EndToEnd*'
```

The test writes its input's tags with `ffmpeg` and skips with a reason without it. The first run against the real
separator is a manual one: `smoke-test/a3tunes-prepare.md` in the workspace (not in this repo).

A package build passes `-DA3TUNES_SOURCE_TOOLS=OFF`, so the installed program never falls back to
this source tree's `tools/`.

## Submodules

| Path | What |
|---|---|
| `third_party/a3-mkv-format` | the `.a3mkv` reader and writer (`a3t-read`, `a3t`) |
| `third_party/a3-analysis` | tempo, bar phase, sections, waveform and the events file, shared with StemDeck; the event editing core and the editor's panel (`a3-analysis-ui`); through it a3-library's sphere view (`SphereView`), which Tunes colours from its palette (`src/ui/EditorStyleFromPalette.h`) |

Initialise them one by one, never `--recursive`: a3-analysis carries a3-mkv-format and a3-library
itself, but a3-tunes adds a3-mkv-format first and so shares one copy. a3-analysis still needs its
own `third_party/a3-library` checked out for the gain laws; a3-library's IEM submodule is not needed.
Both are pinned at the commits recorded in this repo.

## Status

`prepare`, `add-waveform`, `events`, `setup` and `token` work; `a3tunes-gui` lists, opens and plays (see GUI).
`prepare` has not yet been tried against a real Modal deployment (no network in the tests: the
separator and the event tool are faked there).
