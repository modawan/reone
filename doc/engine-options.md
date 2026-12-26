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
rumble | how strongly controllers rumble, from 0 for not at all to 100 | 100
controllerscreens | when the screens made for a controller show, see Controller Screens | 1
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
voices3d | how many sounds with a place in the world play at once, from 16 to 64. With 16, hits and shots go unheard in a noisy fight | 64
workers | worker threads for background jobs, at most 64; 0 picks a number from the hardware | 0
resourcewindow | completed loads a model or texture nothing uses is kept through without being asked for; 0 keeps everything | 4
logsev | log levels, see [Logging](logging.md#log-levels) | info
logbacktraces | least severe log level whose lines carry a backtrace, see [Logging](logging.md#backtraces) | error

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

### Controller Screens

- 0 - Never
- 1 - While a controller is used
- 2 - Always

With 1 the screens change to those made for a controller as its buttons, sticks or triggers are used, and back as the mouse or the keyboard is. What is open keeps its screen until play, or the title screen, is back. They change once a second at most. Software that turns a controller's moves into the mouse's or the keyboard's as well can make them change back and forth: 0 or 2 keeps them as they are. A controller works with any of the three, but only its own screens show which button does what, and the keys TSL's has to type a name with. The mouse works with any of them too, but not on the slots of the play interface made for a controller, so 2 is for playing without it.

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
