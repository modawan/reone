# reone

[![Build Status](https://github.com/modawan/reone/actions/workflows/build-test-linux.yml/badge.svg)](https://github.com/modawan/reone/actions/workflows/build-test-linux.yml)

reone is a free and open source game engine, capable of running Star Wars: Knights of the Old Republic and its sequel, The Sith Lords. We aim to provide an engine that can be used to:

- Play KotOR and TSL from beginning to end
- Create mods that drastically change the gameplay or improve the visuals

The project is at a mid-stage of development: most engine subsystems have already been implemented, while game mechanics are actively being worked on. See [open issues](https://github.com/modawan/reone/issues) to get a sense of the remaining work.

## Legal

reone adheres to clean-room design principles. We do not condone the use of decompilation - instead, we rely on publicly available information (e.g., file format specification provided by BioWare) and our own observations of the game and its resources.

We do not distribute copyrighted materials - instead, we require our users and developers to obtain a legal copy of the game.

Lastly, reone is explicitly a non-commercial project: we do not seek to gain profit, neither through donations nor other means.

## Installation

To install reone, either download a prebuilt executable from the [releases](https://github.com/modawan/reone/releases) page, or build it from source. Building it requires a modern C++ compiler and a set of free and open source libraries. See detailed instructions for your operating system [here](doc/installation.md).

reone is being developed and tested against unmodded Steam versions of both KotOR and TSL. Compatibility with any other version is not guaranteed, although GOG and retail versions should work with no or minor modification.

Install [Visual C++ Redistributable](https://aka.ms/vs/16/release/vc_redist.x64.exe) to run prebuilt Windows executables.

## Usage

Use launcher application to choose a game directory and launch reone. Alternatively, reone can be started from the command line: `engine --game GAME_DIR` (`engine.exe` on Windows).

## Configuration

reone can be configured via the launcher, the configuration file or the command line.

The optional configuration file, named "reone.cfg", is read from the current working directory. See complete list of engine options [here](doc/engine-options.md).

## Mods

Music, speech and other sounds can be replaced with WAV, MP3 and FLAC files. See which files are played and where they go [here](doc/replacing-sounds.md).

## Contributing

reone is open to contributors. Get in touch with our development team on [Discord](https://discord.gg/6sqSyfn8Jp) if you'd like to work on any of the [open issues](https://github.com/modawan/reone/issues).

Developer resources:

- [Project Architecture](doc/project-architecture.md)
- [Code Style](doc/code-style.md)
- [Testing](doc/testing.md)
- [Logging](doc/logging.md)
- [Profiling](doc/profiling.md)
- [ControllerImage](doc/controllerimage.md)
- [Tooling](doc/tooling.md)
- [Learning Resources](doc/learning-resources.md)

## Similar Projects

reone is not the only project aiming to reimplement the Odyssey engine - there are at least four alternatives:

- [xoreos](https://github.com/xoreos/xoreos) - a reimplementation of BioWare's Aurora engine and its derivatives
- [KotOR.js](https://github.com/KobaltBlu/KotOR.js) - a remake of the Odyssey engine written in JavaScript
- [The Northern Lights](https://github.com/lachjames/NorthernLights) - a Unity-based reimplementation and a level editor
- [KotOR-Unity](https://github.com/rwc4301/KotOR-Unity) - another Unity-based reimplementation

In contrast, this is what reone offers:

- KotOR and TSL only, unlike xoreos, which aims to reimplement all of Aurora engine games - codebase is lighter and development is more focused
- Written in C++ - industry standard language, faster than the JavaScript implementation
- Custom game engine based on SDL 3 and OpenGL 4.0 - does not depend on Unity, which is a proprietary software with a learning curve of itself
