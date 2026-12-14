# Logging

The engine writes its log to `engine.log` in the current working directory. The other apps write theirs as below, and each app's crash report goes where its log does:

- The toolkit and the launcher write info and above to `toolkit.log` and `launcher.log` in the current working directory. An exception that wxWidgets catches in either is logged there as an error.
- The command-line tools write warnings and errors to standard error. `ncsrun --verbose` also writes the `script` channel from trace.

The first two sections are about choosing what the engine writes. The rest are about writing log lines in the code: which call to use, how severe a line is, and which channel it goes on.

## Log Levels

`logsev` sets how much each log channel writes, as entries separated by commas:

- A level on its own is the default for every channel, as in `logsev=debug`.
- `channel=level` gives one channel a level of its own, as in `logsev=info,script=trace`.
- A channel's level decides everything it writes, warnings and errors included, so `graphics=error` hides graphics warnings and `script=off` silences scripts.
- A channel on its own logs from trace. A later entry for the same channel wins, and names match whatever their case.
- A child channel, such as `script.actions`, follows its parent's level unless it has its own, which wins wherever it appears in the spec. So `logsev=info,script=debug,script.actions=info` shows script runs without the engine actions they call.

Levels, from the most written to the least: `trace`, `debug`, `info`, `warn`, `error` and `off`. Without a level on its own, the default is `info`.

The channels, and what goes on each, are listed under [Channels](#channels).

An entry the engine can't read is skipped, with a warning on the error stream and in the log saying why. That includes the numbers older configurations used for `logsev`. The `logch` channel mask is gone: a `logch` line in `reone.cfg` is ignored, and `--logch` on the command line is an unknown option.

`logsev` can be given only once in `reone.cfg`, so list every channel in that one value. A `--logsev` on the command line replaces the one in `reone.cfg`; the two aren't merged. On the command line, quote a spec that has spaces in it, as in `--logsev "warn, script=debug"`, or the part after the space is lost.

The console's `logsev` command takes a spec the same way, without quotes, and replaces every level with it until the game closes, without changing `reone.cfg`. A spec with an entry it can't read changes nothing, and the console says why. Each change is logged at info on `global`, with the levels before and after. On its own, `logsev` prints the levels in use.

## Backtraces

Error lines carry a backtrace after their message. An error logged while the engine handles an exception gives where it was thrown, where the build records that, and any other line gives the stack it was logged from. `logbacktraces` sets the least severe level whose lines carry one: `logbacktraces=warn` adds them to warnings, and `logbacktraces=off` leaves them out. A value that isn't a level is skipped with a warning, and errors keep theirs.

## Writing a Line

`reone/system/logutil.h` has a function for each severity. Each takes either a message and its channel:

```cpp
info("Loading module '" + name + "'", LogChannel::Loading);
```

or a channel, a format and its arguments:

```cpp
debug(LogChannel::GameCombat, "Append attack: %s -> %s", actor.tag(), target->tag());
```

The second form builds its message only when the line will be written, so use it for debug and trace lines on paths that run often. Its arguments are still evaluated, so anything costly to compute goes behind `Logger::instance.isEnabled(channel, severity)`. It formats with `boost::format`, which throws when the arguments don't match the format.

Give every new line its channel. The message form falls back to `global`, which is for lines that fit no other channel.

## Severities

At the default level, every info line, warning and error ends up in every player's log.

- `error`: something failed, and the player loses what it was for: an object isn't spawned, a module doesn't load, a game isn't saved.
- `warn`: something is wrong, usually in the game data or the configuration, and the engine works around it: an optional file is missing, a value is out of range and clamped, an option entry is skipped.
- `info`: the events a bug report needs to place a problem in time, such as startup and each module loaded. Keep them to events a player would notice, never per frame or per object.
- `debug`: detail for working on one subsystem, per object or per action: a script run, an attack queued, a resource looked up.
- `trace`: detail on every step, such as each script instruction, enough to slow the game down.

Info lines and above are written at once, with every line before them, so they survive a crash. Debug and trace lines wait in a small buffer, written out when it fills, when the program exits and, in the engine, every frame.

Log an exception once, in the catch block that handles it, so its [backtrace](#backtraces) gives where it was thrown. A catch block that falls back on purpose, such as a parse that returns nothing for bad input, needs no line.

## Channels

A line goes on the channel of what it is about, which isn't always where the code sits. A model that no resource provider has is a `resources` line, even though graphics asked for it.

The table says where lines go. Older lines are being moved to their channels an area at a time, as [#724](https://github.com/modawan/reone/issues/724) tracks, so some still sit on `global` or on another channel.

| Channel | What goes on it |
|---|---|
| `global` | Startup, shutdown, options, and lines that fit no other channel |
| `resources` | Finding, reading and decoding files: archives, 2DA, TLK and TXI files, models, textures and shaders |
| `resources.lookups` | Each resource looked up for the engine's caches, at debug, and the source that answered it, if any |
| `loading` | Loading modules, areas and saved games, phase by phase |
| `graphics` | The window, the GPU and drawing |
| `audio` | Audio devices, playback and environmental effects |
| `gui` | The GUI library, and the game's screens and HUD where the line is about the screen itself |
| `scene` | The scene graph: models placed in the world, walkmeshes, emitters and lights |
| `game` | Game rules and objects: creatures, items, actions, saving games and the save slots, and the minigames |
| `game.perception` | What creatures see and hear |
| `game.conversation` | Conversations and the nodes they pass through |
| `game.combat` | Attacks, combat rounds, spells and damage |
| `script` | Script runs at debug, each instruction at trace, scripts stopped by an error, and what scripts print |
| `script.actions` | The engine actions scripts call, at debug, with their warnings and errors |
| `tools` | The toolkit and the command-line tools, whatever they work on, the decompiler included. `logsev` doesn't reach it: the engine never writes it, and the other apps set their own levels |

To add a channel, add it to `REONE_LOG_CHANNELS` in `reone/system/types.h`, with an identifier that spells its name (`GameCombat` for `game.combat`). A child goes right after its parent and any children before it, and children are one level deep. `logsev`, the console and the launcher read that list, so a channel the engine writes needs nothing more than a line in the table above and in the list `test/system/lognames.cpp` expects.

## Threads

Start a thread with `startThread` from `reone/system/threadutil.h`. Its lines carry the name it is given, as the main thread's carry `main`:

```
1.211 DEBUG [main][resources.lookups] Read racialtypes.2da: RIM <game>/rims/global.rim (resource image, global)
```

The crash report covers a thread started this way, a stack overflow included.
