# Frame comparison

A change to how the engine draws, or to what it does before drawing, can be
checked by comparing the frames two builds draw of the same scenes. With the
same seed the engine draws the same frames on every run, so a build that
should draw as before must match the old one pixel for pixel.

`scripts/compare-frames.py` runs both builds headlessly and counts the pixels
that differ. It needs Python 3.8 or later and nothing else.

```
python3 scripts/compare-frames.py <baseline engine> <changed engine> \
    --game "<kotor install>" --scene menu --scene tar_m03ae --scene tar_m04aa
```

For each scene it seeds the random generator, warps to the module, draws 600
more frames and captures the next. It prints one line per scene:

```
menu: identical
tar_m03ae: 1532 pixels differ, by up to 12 of 255 in a channel
```

It exits with 0 when every scene is identical, 1 when one differs or is not
reproducible, and 2 when a scene could not be captured, such as a module that
does not load.

The output folder, `frame-comparison/` or `--out`, keeps
`<scene>-baseline.tga`, `<scene>-repeat.tga` and `<scene>-changed.tga` to
look at, and a `run-*` folder for each run with its `engine.log` and the
commands it ran.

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
  that waits on real time does this, as a conversation does while a voice line
  plays.

## Choosing scenes

Pick scenes that draw what the change touches: a module with grass for grass,
one with particles for emitters. The main menu settles after about 600
frames, which is why that is the default; `--frames` changes it.
