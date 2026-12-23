# Profiling

The engine can be built with the client of the [Tracy profiler](https://github.com/wolfpld/tracy), which shows each frame on a timeline, thread by thread, broken down into named zones.

## Building

Configure with `-DENABLE_TRACY=ON`, in a RelWithDebInfo build so the timings are close to a release's. Without the option, the zones compile to nothing.

The client is Tracy v0.15.0, in `extern/tracy`. A client only talks to a profiler of the same release, so download the profiler for your system from Tracy's [v0.15.0 release](https://github.com/wolfpld/tracy/releases/tag/v0.15.0), which also has the manual.

## Capturing

Start the engine, then the profiler, and connect to `127.0.0.1`. The engine records nothing until a profiler connects, and it takes connections from the same machine only. To profile the engine on another machine, forward the port over SSH and connect to `127.0.0.1` as before:

```
ssh -L 8086:127.0.0.1:8086 <host>
```

The engine listens on port 8086, or on the next free one when another program holds it. Setting the `TRACY_PORT` environment variable picks the port instead.

To record startup, start the profiler first and leave it waiting for `127.0.0.1`: it connects within a moment of the engine's launch. Startup is the long frame before the main loop's first.

The engine pauses while its window isn't focused, as when you click on the profiler. The pause shows up as one long frame with no zones in it.

Tracy also samples the call stacks of the running threads, which shows where time goes in code nobody has marked. On Windows that needs the engine to run as administrator. On Linux it needs `kernel.perf_event_paranoid` at 2 or lower, and some distributions set it higher. Tracy can't sample on macOS.

On Linux, sampling runs from the engine's launch and slows it down even before a profiler connects. Setting the `TRACY_NO_SYS_TRACE` environment variable to 1 turns it off.

For timings worth comparing, close other programs, run the engine without a debugger and turn `vsync` off. With it on, the graphics step includes the wait for the display.

Disconnect the profiler before you quit the engine. While one is connected, the engine stays open until Tracy has sent every function name the profiler asked for, which can take minutes.

A trace holds your account name, your full name, the computer's name and the engine's log lines, which can name folders and savegames. Keep that in mind before posting one in public.

## Zones

A frame on the timeline ends right after the window shows it, and so does each frame the loading screen draws. The main loop times its input, update, graphics and audio steps as zones of those names. They are the same four steps as the frame time graph that Ctrl+F5 shows.

Inside the update step, zones named after their functions cover what takes a measurable part of it: creatures, perception, models, walkmesh tests and the like. Each script run is a "script" zone, and each background job a "job" zone on its worker's row, both shown under the script's or the job's name. `JobService::wait` is the game waiting for a job to finish. A model, texture, sound, script or dialogue read from the game's files is a zone as well, shown under the file's name, so a read that holds up play stands out.

Inside the graphics step, each scene drawn is a zone shown under the scene's name, `main` for the game's world. In it are zones for the shadows, the opaque meshes (the grass has a zone inside), the depth of blended meshes, the transparent meshes and particles (the particles have a zone inside), the lens flares, and setting up a render pipeline when the scene needs a new one. The GUI has its own zone, with a scene inside it wherever a screen shows a 3D model, and so has `Window::present`, which swaps the buffers. Most frames a load draws itself show only `Window::present`, since drawing the loading picture has no zone.

These zones time the CPU only: preparing what to draw and handing it to the driver. The full-screen effects have no zones, and neither do the PBR renderer's lighting, SSAO and SSR, since they take the GPU's time and little of the CPU's.

A module load can span frames, so it is also a section: a stretch marked across the timeline, from the start of leaving the old module until the new one has loaded. A door's load first waits for its files to be prepared, which shows as a job before the section. Loading a savegame does its own work before the section starts, and `Game::loadGame` times the whole of it.

The lines the engine logs while a profiler is connected are on the timeline too, as messages, without their backtraces. What gets logged follows [logsev](logging.md#log-levels). The plots count draw calls, particles drawn and the area's creatures, in each frame of the main loop. The frames a load draws on its own aren't counted.

To time more of the engine, include `reone/system/profilezone.h` and put `R_PROFILE_ZONE("name")` at the start of a scope. It times the rest of that scope, which can hold one zone, and the name must be a string literal.

`R_PROFILE_ZONE_NAME(name)` after it shows that one run of the zone under another name, built at run time. The statistics still count it under the zone's own name.

`R_PROFILE_PLOT("name", value)` adds a point to a plot. A `ProfileSection` marks a stretch that spans frames, for as long as the object lives.

A zone costs a few nanoseconds while Tracy records. Put one on work that takes a microsecond or more, and leave out functions called thousands of times a frame.

## Updating Tracy

`extern/tracy` is a squashed git subtree of `public/` and `LICENSE` from Tracy's repository. An update needs a commit that holds just those two, made in a full clone of Tracy. The identity and date are fixed so that the same tag always gives the same commit:

```
make_import() {
    tree=$({ git ls-tree "$1:public"; git ls-tree "$1" LICENSE; } | git mktree)
    date=$(git log -1 --format=%cI "$1^{commit}")
    git branch -f "import-$1" "$(
        GIT_AUTHOR_NAME=tracy GIT_AUTHOR_EMAIL=tracy GIT_AUTHOR_DATE=$date \
        GIT_COMMITTER_NAME=tracy GIT_COMMITTER_EMAIL=tracy GIT_COMMITTER_DATE=$date \
        git commit-tree "$tree" -m "Tracy $1: public/ and LICENSE")"
}
make_import v0.15.0     # the release in extern/tracy, which the pull compares with
make_import <new tag>
```

Then, in reone:

```
git subtree pull --squash --prefix=extern/tracy <path to the Tracy clone> import-<new tag>
```

Update the release named under [Building](#building) as well.
