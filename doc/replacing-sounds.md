# Replacing Sounds

A sound, a line of speech or a music track is replaced by a file of the same name in a place the engine looks in first. This page says which files it plays, where to put them and which of several it takes.

## Formats

| File | What it may hold |
|---|---|
| `.wav` | PCM of 8, 16, 24 or 32 bits, 32-bit floating point or IMA ADPCM |
| `.mp3` | MP3 |
| `.flac` | FLAC of 4 to 32 bits |
| `.ogg` | Vorbis |

A sound has one or two channels. What a file holds is told from its contents, so a FLAC named `.wav` plays as well.

## Where to Put a File

Put it in the folder that holds the sound it replaces:

| Game | Music | Speech | Sounds kept loose |
|---|---|---|---|
| KotOR | `streammusic` | `streamwaves` | `streamsounds` |
| TSL | `StreamMusic` | `StreamVoice` | `StreamSounds` |

The engine looks in these folders first, then in `Override`, then in the game's archives. `Override` is the place for a sound that the game keeps in its archives. A `.wav`, a `.flac` or an `.ogg` there does not replace a sound that is in one of the folders above.

## Which File Plays

Of files of one format, the one that plays is from the place looked in first. Of several formats:

1. An `.mp3` plays before a `.wav`, wherever the two are.
2. A `.flac` or an `.ogg` plays before both, unless the one of them that would play is from a place looked in before its own. So a `.flac` beside a sound plays in its place, and a `.wav` or an `.mp3` put above both still plays.
3. Of a `.flac` and an `.ogg`, the one from the place looked in first plays, and the `.flac` where both are in one place.

A file that cannot be decoded is reported in the log, and the next format is tried. Where it came from one of the folders above that is kept apart from the game's other files, which is `streamsounds` in KotOR and all three in TSL, the next is looked for only there.

A loading screen plays the music of the module it opens only from an `.mp3`.

## Silencing a Sound

A `.wav` with no samples in it is silence. It plays in place of the sound it replaces, and nothing is looked for after it. A file of any other kind with nothing in it is not: it is passed over.
