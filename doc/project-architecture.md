# Project Architecture

## Modules

```mermaid
flowchart TD
    engine([engine])
    toolkit([toolkit])
    launcher([launcher])

    subgraph toolslib[" "]
        direction TB
        tools([tools])
    end

    subgraph enginelibs[" "]
        direction TB
        game([game])
        gui([gui])
        scene([scene])
        resource([resource])
        movie([movie])
        input([input])
        json([json])

        subgraph services[" "]
            direction TB
            graphics([graphics])
            audio([audio])
            script([script])
        end
    end

    subgraph systemlib[" "]
        direction TB
        system([system])
    end

    engine --> game
    toolkit --> tools
    launcher --> system

    tools --> game
    game --> gui
    gui --> scene
    gui --> input
    scene --> resource
    json --> resource
    resource --> movie
    movie --> graphics

    movie --> audio
    resource --> script

    system
    graphics --> system
    audio --> system
    script --> system
```

Source code is organized into modules, each module containing a different engine subsystem. Dependency must be from higher- to lower-level modules (top to bottom in the diagram). Circular dependencies must be avoided.

### Applications

- _engine_ is the engine executable
- _launcher_ is a GUI application to configure and launch the engine
- _toolkit_ is a GUI application to inspect game resources and invoke [tools](tooling.md)
- _dataminer_ extracts information from game resources
- _gff2json_ converts GFF resources to JSON
- _unerf_ extracts ERF archives
- _ncsrun_ executes NCS programs without a game context
- _shaderpack_ packs GLSL shaders into an ERF archive during the build

### Libraries

- _tools_ contains tools implementations and supporting code
- _game_ contains the game logic
- _gui_ contains the GUI subsystem
- _scene_ contains the scene management subsystem
- _resource_ contains the resource management subsystem
- _json_ contains JSON serialization of game resources
- _movie_ contains the movie playback subsystem
- _script_ contains the scripting subsystem
- _graphics_ contains the graphics subsystem
- _audio_ contains the audio subsystem
- _input_ contains the input event types and key codes
- _system_ contains common utility classes and functions

## Object Hierarchies

```mermaid
classDiagram
    direction TB

    class Game
    class Object
    class Module
    class Area
    class SceneGraph
    class SceneNode
    class GUI
    class Control

    Game *-- Object
    Game *-- SceneGraph
    Game *-- GUI

    Object *-- Module
    Object o-- SceneGraph
    Object o-- SceneNode

    Module <|-- Object : Extends
    Module o-- Area
    Area o-- Object

    SceneGraph *-- SceneNode
    SceneNode *-- SceneNode

    GUI *-- Control
    Control *-- Control
```

## File and Class Names

_types.h_ files contain enums, constants and aliases that do not belong to a particular class.

_*util.(h|cpp)_ files contain utility functions.

File format handling is encapsulated in `*Reader` and `*Writer` classes. These classes are grouped into _format_ folders.

Plurals denote classes that provide a certain type of objects, e.g. `Resources` and `Models`.

## Dependency Injection

Services are abstracted pieces of logic. Each module initializes it's own services in a `*Module` class. `*Module` class provides `*Services` structure with service references that can be injected into higher-level modules.

## Memory Model

Prefer allocating memory on initialization or on demand to allocating it every frame.

Prefer stack allocation to dynamic allocation, unless the object is large or variable is late-initialized. Use smart pointers for dynamic allocation.

## Threads

Engine is predominantly single-threaded at the moment. Desired state however is the following:

- Rendering and audio playback should happen on the main thread, with one exception: a sound decoded as it plays is kept in sound by the audio mixer's own thread (`IncrementalFeed`), which hands the device what the job service decoded and asks the job service for more. That thread decodes nothing and decides nothing: the main thread still starts, pauses, stops and changes every source, and learns at its own render that such a sound has ended
- Game updates should happen on a dedicated thread
- IO and arbitrary computations should be executed by the job service (`JobService`): one pool of named workers, where a job carries a priority and the world it belongs to, may follow other jobs, and hands its value or exception back to whoever asked
