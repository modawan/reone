# Frame comparison

A change to how the engine draws, or to what it does before drawing, can be
checked by comparing the frames two builds draw of the same scenes. With the
same seed the engine draws the same frames on every run, so a build that
should draw as before must match the old one pixel for pixel.

A picture shows only what the camera sees, in one frame. So the builds are
also compared by where everything stands in every frame: the area's objects,
sounds included, and the models that are no object's, such as rooms,
projectiles and effects. That shows a change to how things move, turn, animate
or are placed.

`scripts/compare-frames.py` runs both builds headlessly and counts the pixels
and the positions that differ. It needs Python 3.8 or later and nothing else.

```
python3 scripts/compare-frames.py <baseline engine> <changed engine> \
    --game "<kotor install>" --scene menu --scene tar_m03ae --scene tar_m04aa
```

For each scene it seeds the random generator, warps to the module, draws 600
more frames and captures the next, writing down the positions on the way. It
prints one line per scene, with the first object that differs:

```
menu: identical (frame only, the scene has no area)
tat_m18ac: identical (frame and 191118 positions)
tat_m18ac: 2697 pixels differ, by up to 189 of 255 in a channel; 2400 of 191118 positions differ, first tat18_dewback at frame 1, turned
```

It exits with 0 when every scene is identical, 1 when one differs or is not
reproducible, and 2 when a scene could not be captured, such as a module that
does not load.

The output folder, `frame-comparison/` or `--out`, keeps
`<scene>-baseline.tga`, `<scene>-repeat.tga` and `<scene>-changed.tga` to
look at, and a `run-*` folder for each run with its `engine.log` and the
commands it ran. Where positions differ, it also keeps them, as `.txt` files of
up to tens of megabytes. The first line is `format` and its number. Each line
after it holds the frame, the object's id or `-`, whether it is shown, its
transform, a checksum of its parts and all that hangs from them, where they are
and whether they are shown, and the object's tag or the model's name.

## How it keeps the runs alike

- Each engine runs in a fresh folder holding a copy of the `shaderpack.erf`
  beside that engine and no `reone.cfg`, so both run with the engine's default
  options at 800x600. Keep the two builds in separate folders: engines in one
  folder share its shader pack, and a change to the shaders will not show.
- Build each engine's shader pack along with it: build everything, or the
  `engine` and `create_shaderpack` targets. Building `engine` alone leaves the
  `shaderpack.erf` beside it as it was: a change to the shaders will not show,
  and an engine reading an older shader pack can draw differently.
- `--config <file>` gives both the same `reone.cfg`, and the frame is then the
  size that file sets unless `--size` is given.
- `--size`, `--engine-arg` and `--command` apply to both builds. For example,
  `--engine-arg=--pbr=1` compares the PBR renderer. A command runs right after
  the warp, before the module's first frame. The console does not report a
  command it does not know, so check its spelling.
- The baseline is captured twice. A scene whose two baseline captures differ
  is reported as not reproducible, and says nothing about the change. A scene
  that waits on real time does this. So does a conversation, if the baseline is
  from before sounds kept the game's time in a headless run, or if a build uses
  an OpenAL other than OpenAL Soft.

## What the positions leave out

- A model the camera doesn't see is not posed, so how its parts move is
  compared only while it is in view. Aim the camera with the commands `camera
  free`, `campos` and `camlook`.
- An object a cutscene plays at the origin is compared there, and not where it
  stands otherwise.
- The camera, and the walkmeshes that decide where things can walk.
- Grass, and what is not a place, such as a colour or how see-through a thing
  is. The frame shows those.
- The engine writes the positions through the console command
  `capturepositions <file>`. With a baseline older than that command, or one
  that writes the positions in another format, only the frames are compared, and
  the line says so.

## Choosing scenes

Pick scenes that draw what the change touches: a module with grass for grass,
one with particles for emitters. The main menu settles after about 600
frames, which is why that is the default; `--frames` changes it.

For how things move, pick scenes where they do, and use `--command` to make
something happen, such as `--command "selectobjectbytag tat18_dewback"
--command kill`. To see that a scene exercises what you changed, break the
change on purpose once: the comparison should then fail.
