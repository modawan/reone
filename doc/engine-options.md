# Engine Options

Name | Description | Default
--- | --- | ---
game | path to game directory | current working directory
commands-file | execute console commands from a file at startup | empty
dev | enable developer mode | 0
width | render width | 1024
height | render height | 768
winscale | window scale in percents | 100
fullscreen | enable fullscreen | 0
headless | hide the window for scripted batch runs | 0
vsync | enable V-Sync | 1
fullresworld | draw the world at full resolution, see below | 0
stretch | stretch the screen to the window's shape, see below | 0
syscursor | show the cursor as the system's own cursor, see below | 0
wheelzoom | zoom the follow camera with the mouse wheel | 0
grass | enable grass | 1
shadows | enable shadows | 1
particles | enable emitter particles | 1
pbr | enable physically-based rendering | 0
ssao | enable screen-space ambient occlusion | 0
ssr | enable screen-space reflections | 0
fxaa | enable FXAA | 1
sharpen | enable image sharpening | 1
texquality | texture quality | 0
shadowres | shadow map resolution, 2^(10+N) | 1
anisofilter | anisotropic filtering | 2
drawdist | object draw distance in meters | 64
guiscale | GUI layout scale | 1.0
guitextscale | GUI text scale | 0.5
guidialogtextscale | dialog text scale | 0.6
guiborderscale | GUI border scale | 1.0
guilistscale | GUI list row scale | 0.5
cursorscale | pointer scale, above 0 and at most 8 | 0.5
musicvol | music volume in percents | 85
voicevol | voice volume in percents | 85
soundvol | sound volume in percents | 85
movievol | movie volume in percents | 85
voices2d | number of 2D voices, half for streams | 24
voices3d | number of 3D voices | 16
logsev | log levels, see below | info
logbacktraces | least severe log level whose lines carry a backtrace, see below | error

Options can be passed on the command line, e.g. `engine --game GAME_DIR --dev 1`, or set as `name=value` in `reone.cfg` in the current working directory. Command-line values take precedence. GUI scale values must be finite and greater than zero.

### Developer Mode

Developer mode facilitates debugging of the engine. Enabling developer mode has the following consequences:

- Warp button is enabled in the main menu
- First person camera can be toggled using the V key
- Game speed can be changed using "+" and "-" keys
- OpenGL errors and warnings from the driver are logged, where it supports `KHR_debug`

### Full-Resolution World

On a high-density display, or in fullscreen on a desktop larger than the render size, the window has more pixels than the render width and height. The GUI always uses all of them, or those between the black bars (see Stretch). The world is drawn at the render size and stretched to fit, unless `fullresworld` is on: then it is drawn at those pixels, sharper but slower (on a display of double density, four times the pixels).

### Stretch

In fullscreen the window takes the desktop's size, or with a refresh rate the nearest display mode, whose shape can differ from the render width and height (a 4:3 resolution on a 16:9 display). By default the screen keeps its shape: it is drawn as large as fits, centred, with black bars beside it or above and below. With `stretch` on it fills the window instead, stretched out of shape.

### System Cursor

By default the game draws the cursor at the end of each frame, so it moves only as often as frames are drawn. With `syscursor` on, the game's cursor is shown as the system's own cursor instead: the system moves it with the mouse at the display's rate, however long a frame takes to draw, and it changes image when a button is pressed or released, without waiting for the frame to be drawn. The system cursor is not darkened or lightened by the gamma setting, and frame captures do not show it. A pointer that would be larger than 256 pixels a side on the screen, from a large `cursorscale` or a high-density display, is drawn by the game as with the option off.

### Texture Quality

- 0 - High
- 1 - Medium
- 2 - Low

### Anisotropic Filtering

- 0 - Off
- 1 - 2x
- 2 - 4x
- 3 - 8x
- 4 - 16x

### Log Levels

`logsev` sets how much each log channel writes, as entries separated by commas:

- A level on its own is the default for every channel, as in `logsev=debug`.
- `channel=level` gives one channel a level of its own, as in `logsev=info,script=trace`.
- A channel's level decides everything it writes, warnings and errors included, so `graphics=error` hides graphics warnings and `script=off` silences scripts.
- A channel on its own logs from trace. A later entry for the same channel wins, and names match whatever their case.
- A child channel, such as `script.actions`, follows its parent's level unless it has its own, which wins wherever it appears in the spec. So `logsev=info,script=debug,script.actions=info` shows script runs without the engine actions they call.

Levels, from the most written to the least: `trace`, `debug`, `info`, `warn`, `error` and `off`. Without a level on its own, the default is `info`.

Channels: `global`, `resources`, `loading`, `graphics`, `audio`, `gui`, `scene`, `game`, `script` and `tools`, with `resources.lookups` under `resources`, `game.perception`, `game.conversation` and `game.combat` under `game`, and `script.actions` under `script`. `resources.lookups` logs, at debug, each resource looked up to load the textures, models, scripts and other game files the engine caches, and which source answered it, if any. The script channel logs script runs at debug and every instruction at trace, and `script.actions` logs the engine actions scripts call at debug, with their warnings and errors.

An entry the engine can't read is skipped, with a warning on the error stream and in the log saying why. That includes the numbers older configurations used for `logsev`. The `logch` channel mask is gone: a `logch` line in `reone.cfg` is ignored, and `--logch` on the command line is an unknown option.

`logsev` can be given only once in `reone.cfg`, so list every channel in that one value. A `--logsev` on the command line replaces the one in `reone.cfg`; the two aren't merged. On the command line, quote a spec that has spaces in it, as in `--logsev "warn, script=debug"`, or the part after the space is lost.

The console's `logsev` command takes a spec the same way, without quotes, and replaces every level with it until the game closes, without changing `reone.cfg`. A spec with an entry it can't read changes nothing, and the console says why. Each change is logged at info on `global`, with the levels before and after. On its own, `logsev` prints the levels in use.

### Backtraces

Error lines carry a backtrace after their message. An error logged while the engine handles an exception gives where it was thrown, where the build records that, and any other line gives the stack it was logged from. `logbacktraces` sets the least severe level whose lines carry one: `logbacktraces=warn` adds them to warnings, and `logbacktraces=off` leaves them out. A value that isn't a level is skipped with a warning, and errors keep theirs.
