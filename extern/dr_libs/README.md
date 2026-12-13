# dr_libs

Single-file audio decoders from https://github.com/mackron/dr_libs, unmodified.

| File | Release tag | SHA-256 |
|---|---|---|
| dr_flac.h | flac-0.13.4 | b8078eeb5d523502eb7964508cd7ec8450bc79d383bec90aa17fd9e2fefd9c24 |
| dr_mp3.h | mp3-0.7.4 | f5c8020eeebb79877184432efdd2651f24869f5bb8f379d45450fd0aed1ee915 |
| dr_wav.h | wav-0.14.6 | fad60f1e360d6de726efc1b9a7985610c89c551719e3f110e8b992f0e1f308cd |

Licence: public domain (Unlicense) or MIT No Attribution, at your choice. See LICENSE.

The implementations are compiled once by `src/libs/audio/format/codecs.c`.
To update, fetch the file at a newer release tag from
`https://raw.githubusercontent.com/mackron/dr_libs/<tag>/<file>` and update this table.
