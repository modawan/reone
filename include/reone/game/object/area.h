/*
 * Copyright (c) 2020-2023 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <algorithm>
#include <deque>
#include <functional>
#include <optional>
#include <set>

#include "reone/game/areamapstate.h"
#include "reone/game/minigame.h"
#include "reone/game/transitioncandidate.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/types.h"
#include "reone/input/event.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/resource/parser/gff/git.h"
#include "reone/resource/types.h"
#include "reone/scene/grassproperties.h"
#include "reone/scene/hook.h"
#include "reone/scene/shownmodel.h"
#include "reone/system/timer.h"

#include "../object.h"
#include "../object/camera/animated.h"
#include "../object/camera/dialog.h"
#include "../object/camera/firstperson.h"
#include "../object/camera/static.h"
#include "../object/camera/thirdperson.h"
#include "../pathfinder.h"
#include "../types.h"

namespace reone {

namespace audio {

class AudioSource;

}

namespace graphics {

class AABB;
class SurfaceSet;

}

namespace scene {

class IAnimationEventListener;
class ModelSceneNode;

} // namespace scene

namespace script {

struct ExecutionContext;

}

namespace game {

const float kHeartbeatInterval = 6.0f;

class AreaOfEffect;
class Creature;
class Door;
class Location;
class Object;
class Room;
class Trigger;
class ModuleSnapshotBuilder;

using RoomMap = std::unordered_map<std::string, std::shared_ptr<Room>>;
using ObjectList = std::vector<std::shared_ptr<Object>>;

class Area : public Object {
public:
    /** How far talk carries: the farthest any talk volume reaches. */
    static constexpr float kTalkRange = 1000.0f;

    /**
     * Background music, battle music and ambient sound of the area: the
     * tracks, delay and volumes the area file and scripts set, and whether
     * each is playing.
     */
    struct AmbientAudio {
        bool musicPlaying {true};
        int musicDelay {5000};
        int musicDay {2};
        int musicNight {3};
        bool battleMusicPlaying {false};
        int musicBattle {1};
        bool ambientSoundPlaying {true};
        int ambientSoundDay {1};
        int ambientSoundNight {2};
        /** From 0 to 100. */
        int ambientSoundDayVolume {0};
        /** From 0 to 100. */
        int ambientSoundNightVolume {0};
    };

    enum class DirectLine {
        Clear,
        Blocked,
        CreatureBlocked,
        /** The walk starts off the rooms, or runs out of them before anything stands in its way. */
        LeavesRooms
    };

    /** The outcome of a straight walk. */
    struct DirectLineTest {
        DirectLine result {DirectLine::Clear};
        /** The creature in the way, when only a creature stands there. */
        std::optional<std::reference_wrapper<const Creature>> blocker;
        /** Where the walk is stopped, by a wall or by that creature. */
        glm::vec3 stopPoint {0.0f};
        /** The door whose wall stops the walk, when a door's wall does. */
        std::optional<std::reference_wrapper<const Door>> door;
        /** The normal where the walk is stopped: the wall's, or for a creature the way out from its centre. */
        glm::vec3 normal {0.0f};
        /** How the walker meets the wall that stops it, when a swept wall test found it. */
        std::optional<graphics::Walkmesh::ContactKind> contact;
    };

    using SearchCriteriaList = std::vector<std::pair<CreatureType, int>>;

    Area(
        uint32_t id,
        std::string sceneName,
        Game &game,
        ServicesView &services);

    ~Area() override;

    static bool classof(const Object *from) {
        return from->type() == ObjectType::Area;
    }

    void load(
        std::string name,
        const resource::Gff &are,
        const resource::Gff &git,
        const SerializedIdentityContext &identityContext);
    void activate();

    bool handle(const input::Event &event);
    void update(float dt) override;
    /**
     * The frame while the world is held: creatures new here run their creation
     * script, then every object runs its actions with the clock stopped.
     */
    void runObjectActions();
    /** Run the area's heartbeat script when one is due. */
    void updateHeartbeat();

    void destroyObject(const Object &object);
    /**
     * Keep a released effect model in the scene until its OmenEmitter01
     * emitter has no live particles.
     */
    void releaseEffectModel(scene::ShownModel model);
    /**
     * Shows a visual effect once at a point, as presentation only: its
     * location model plays its impact animation there and goes a while after
     * that ends, and its impact sound plays at the point. Nothing of it is
     * saved.
     */
    void presentVisualAt(int visualEffectId, const glm::vec3 &position);
    /** Shows a model once, as presentation only: it plays its impact animation and goes a while after that ends. */
    void presentModelAt(std::shared_ptr<graphics::Model> model, const glm::mat4 &transform);
    /**
     * Shows a hit spark, as presentation only: the impact model of a visual
     * effect at \p hook of \p target's body, turned by \p direction, the
     * direction of the blow, against the target's facing. The spark follows
     * the node's position but not its rotation, plays its impact animation
     * once and goes a while after that ends. At most twelve play on a creature
     * at once.
     */
    void presentHitSpark(const Creature &target, int visualEffectId, const glm::vec3 &direction,
                         const std::string &hook);
    /** Place a new mine trigger in this area; see Trigger::initMine. */
    std::shared_ptr<Trigger> spawnMine(
        int trapType,
        const glm::vec3 &position,
        const std::shared_ptr<Object> &creator,
        Faction faction,
        int detectDC,
        int disarmDC,
        int ownerDemolitionsSkill);
    /**
     * Place a new area of effect built from an area-of-effect effect: the
     * vfx_persistent row in integer 0, the scripts in strings 0 to 2 replacing
     * the row's, and, at a point, the effect's duration. A carried one stands
     * on its carrier.
     */
    std::shared_ptr<AreaOfEffect> spawnAreaOfEffect(
        const EffectInstance &effect,
        const glm::vec3 &position,
        float facing,
        const std::shared_ptr<Creature> &carrier);
    /**
     * An effect applied at a point: an area of effect is placed there, a
     * visual plays there, and each member of a link is applied there in turn.
     * Other effects do nothing at a point.
     */
    void applyEffectAtLocation(EffectInstance effect, const Location &location);
    /** The creature jumped: every area of effect it carries jumps with it. */
    void jumpCarriedAreaEffects(const Creature &carrier);
    /** The one walk of the area's objects that every script shares, the next one last. */
    std::vector<uint32_t> &scriptObjectWalk() { return _scriptObjectWalk; }
    /** Visit the objects whose world X lies in the range, in X order. */
    template <class Visit>
    void forEachObjectInXRange(float minX, float maxX, Visit &&visit) const {
        auto it = std::lower_bound(
            _objectsByX.begin(), _objectsByX.end(), minX,
            [](const Object *entry, float x) { return entry->position().x < x; });
        for (; it != _objectsByX.end() && (*it)->position().x <= maxX; ++it) {
            visit(static_cast<const Object &>(**it));
        }
    }
    /**
     * The first or next object of one type (or of all types) standing inside
     * a persistent object: an area of effect, a trigger or an encounter. Each
     * persistent object keeps its own place in the X-ordered object list. An
     * area of effect or trigger passes over the dead and party members at no
     * vitality; an encounter answers only the first object of the type, when
     * it stands in its area, and resumes one object further on. Only the
     * active zone holds anything.
     */
    std::optional<std::reference_wrapper<Object>> getObjectInPersistentObject(
        const Object &persistent, bool first, int objectFilter, PersistentZone zone);
    /** Player-party mines in this area. */
    int playerPartyMineCount() const;
    /** Fewer than fifteen player-party mines are set here; the limit holds for every setter. */
    bool playerCanSetMines() const;
    /**
     * The first spot near position where the creature fits. The position
     * itself, dropped onto the ground, is tried first; then, when radius
     * exceeds a metre, square rings around it from one metre out, stepped by
     * the creature's personal space, rows before columns. With clearLine, and
     * the position walkable and clear of any door wall, a row spot must also
     * be reachable in a straight line to the position, but for other
     * creatures, a column spot's line to it must stay within the rooms, and
     * no door wall may come within the creature's personal space of either
     * line. Empty when nothing fits.
     */
    std::optional<glm::vec3> computeSafeLocation(
        const glm::vec3 &position, float radius, const Creature &creature, bool clearLine) const;
    /**
     * The first spot in a direction from base where the creature fits. The
     * spot one direction's length along is tried first. Then come rows one,
     * two and more metres along, as many as whole personal spaces fit under
     * radius, row n holding 2n+1 spots a metre apart across the direction,
     * from its left. Last, computeSafeLocation round base. With clearLine, no
     * door wall may come within the creature's personal space of the level
     * line from base to a row spot, from a tenth of a metre below the lower
     * of their heights to the creature's height above it; other walls do not
     * count. clearLine lapses when the first spot is off walkable ground or
     * by a door wall.
     */
    std::optional<glm::vec3> computeSafeLocationInDirection(
        const glm::vec3 &base, const glm::vec3 &direction, float radius, const Creature &creature, bool clearLine) const;
    /**
     * Whether the creature fits at a point on the ground: over a room (looked
     * for a hundredth of a metre back along x and y and a tenth of a metre
     * below the point), no blocking walkmesh face within its personal space
     * across its height, and no other creature within their combined creature
     * personal space (where floors lie over others, one across its height),
     * other than the dead and party members down at no vitality.
     */
    bool isSafeLocationPoint(const glm::vec3 &point, const Creature &creature) const;
    /**
     * Whether a wall of a door as it stands comes within the creature's
     * personal space of the level line between two points, between two
     * heights.
     */
    bool hasDoorWallAlong(const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const;
    /** What a creature's walk passes through: the creature itself, and the object it ignores. */
    std::vector<const scene::IUser *> walkExcluded(const Creature &creature) const;
    /**
     * The door or placeable with a wall, as it stands, within the creature's
     * personal space of the level line between two points, between two
     * heights.
     */
    std::optional<std::reference_wrapper<const Object>> findStaticWallAlong(
        const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const;
    /** Which face of the room under a point gives the ground height there. */
    enum class GroundFace {
        Locating, /**< the walk-check face by which the room is found, within a thousand units of the point's height */
        Top       /**< the topmost face of any material in the room, unless the room lays floors over floors and that is one over the point's own */
    };
    /**
     * The ground height at a point: the height of a face of the room found
     * under the point (see ISceneGraph::findRoomWalkmesh), 0 when no room lies
     * there, and -9 when the room has no face for the top probe.
     *
     * @param face which face of the room gives the height
     */
    float groundHeight(const glm::vec3 &position, GroundFace face) const;
    /**
     * The upward normal of the ground at a point: that of the face by which
     * the room under the point is found, or straight up over no room.
     */
    glm::vec3 groundNormal(const glm::vec3 &position) const;
    /** Whether a room lies under a point (see ISceneGraph::findRoomWalkmesh). */
    bool hasRoomAt(const glm::vec3 &position) const;
    /**
     * Whether the area lays floors over floors (see
     * scene::ISceneGraph::hasStackedFloors). Where it does, creatures,
     * triggers, encounters and door outlines, and door and placeable walls,
     * count only at the level of what meets them.
     */
    bool hasStackedFloors() const;
    /**
     * Whether a point stands at the level of something placed at a height,
     * as the outline of a trigger, encounter or door is: always, unless
     * floors lie over others; then whether the floor found under the point
     * from that height (see scene::ISceneGraph::findRoomWalkmesh and
     * scene::RoomFaceProbe::Locating), or the height itself over no room,
     * lies within graphics::Walkmesh::kFloorHeadroom of the point.
     */
    bool isAtLevelOf(const glm::vec3 &point, float height) const;
    /**
     * The height the room under a point at \p height is looked for from when
     * the point's own height is not settled, as for a random destination, a
     * driven step or a mine's corner: \p height where floors lie over
     * others, so the point keeps to its floor; otherwise 0.
     */
    float roomLookupHeight(float height) const;
    /**
     * The heights between which door and placeable walls stop a walker whose
     * walk spans the heights from \p low to \p high: whatever their height,
     * a thousand units further out; where floors lie over others, from
     * graphics::Walkmesh::kFloorHeadroom below \p low to the walker's height
     * and a tenth over \p high.
     */
    graphics::Walkmesh::HeightBand staticWallBand(const Creature &walker, float low, float high) const;
    /**
     * Whether a point stands on walkable ground for placing a creature or
     * choosing a use point. Only the room found under the point counts (see
     * ISceneGraph::findRoomWalkmesh), and a point over no room is not walkable.
     * The surface is that of the room's walk-check face on the point's
     * vertical (see ISceneGraph::findRoomFace), or the first
     * surface when there is no such face; its walk cell must not be zero.
     */
    bool isPositionWalkable(const glm::vec3 &position) const;
    /**
     * Where a creature appearing near center goes: center itself when the
     * creature fits there, otherwise the first ring spot within twenty metres
     * where it fits, no more than thirty metres from center, and in plain
     * sight of center.
     */
    std::optional<glm::vec3> findOpenSpotInSight(const glm::vec3 &center, const Creature &creature) const;
    /**
     * Moves the creatures that no longer fit where they stand once an object
     * with this collision box comes to rest at center: a corpse bag landing,
     * or a door arriving open or shut. Each goes to the first spot within ten
     * metres where it fits, searched from a metre straight away from center,
     * or, round a door that has shut, from the door's nearest use point.
     */
    void budgeCreatures(const glm::vec3 &center, const graphics::AABB &bounds,
                        std::optional<std::reference_wrapper<const Door>> shutDoor = std::nullopt);
    /**
     * Note a creature's new position in every encounter, area of effect and
     * door outline, signalling entries and exits when announce is set: the
     * leader's entry into a door's outline clicks the door. A step from
     * \p from that passes through an encounter or area of effect signals an
     * entry and an exit there; a door outline counts only where the step
     * ends.
     */
    void updateSubAreaOccupancy(const std::shared_ptr<Creature> &creature, bool announce = true,
                                std::optional<glm::vec3> from = std::nullopt);
    /**
     * Note a creature put where it stands other than by its own steps: as
     * updateSubAreaOccupancy, and signalled to the triggers it is in, but not
     * to area transitions, which only a step sets off.
     */
    void noteArrival(const std::shared_ptr<Creature> &creature);

    /**
     * The first creature the mover walks into on a step between two points,
     * other than the dead and party members down at no vitality.
     */
    std::optional<std::reference_wrapper<const Creature>> findBlockingCreature(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to) const;
    /**
     * Whether the creature can walk straight from one point to another. The
     * walk is followed over the rooms it passes (see ISceneGraph::walkRooms),
     * and settled in each room before the next, with the creature's personal
     * space swept along it. In a room it is stopped first by the nearer of
     * the room's walls, between the heights the walk spans there less a
     * tenth and those plus the creature's height and a tenth, and the nearest
     * wall of a door or placeable, between the heights staticWallBand gives,
     * the door or placeable on a tie; then by another creature, where floors
     * lie over others one across the heights the walk spans. A walk from no room leaves the rooms at once, and one
     * entering a room where no walkable face lies, or whose faces it cannot
     * be followed across (see graphics::Walkmesh::walkFaces), is stopped
     * there. A walk that runs out of the rooms with nothing in its way leaves
     * them where it does. When only another creature stands in the way, that
     * creature is reported. The point where the walk is stopped, short of a
     * wall, by that creature or by leaving the rooms, is reported too, and the
     * door, when a door's wall stops it. The normal there is the wall's or the
     * room edge's, or for a creature the way out from its centre through that
     * point. The ignored creature never stands in the way.
     */
    DirectLineTest testDirectLine(
        const Creature &mover,
        const glm::vec3 &from,
        const glm::vec3 &to,
        std::optional<std::reference_wrapper<const Creature>> ignored = std::nullopt) const;
    /**
     * Whether a walking creature can take a step from one point to another,
     * or a driven leader that starts with a wall within its personal space.
     * Walls are found by a thin level line just above the ground. A walk from
     * no room leaves the rooms at once; otherwise only what stands before the
     * point where the walk runs out of the rooms counts, a door or placeable
     * wall within the creature's personal space of that point included, and
     * with nothing there it leaves them at that point. The walk is settled
     * room by room: a creature in an earlier room stops it before a wall in a
     * later one. What is reported is as for testDirectLine.
     */
    DirectLineTest testWalkStep(
        const Creature &mover,
        const glm::vec3 &from,
        const glm::vec3 &to,
        std::optional<std::reference_wrapper<const Creature>> ignored = std::nullopt) const;
    /**
     * Whether a wall stands anywhere along the creature's straight walk from
     * one point to another, tested just above the ground. Creatures and room
     * bounds do not count.
     */
    bool isWalkLineBlocked(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to) const;
    /**
     * Whether nothing but the observer or the target, when there is one,
     * stands between two eye points, or stands only beyond the far one. A line
     * allowed past a see-through door sees through the first such door it
     * meets.
     */
    bool isEyeLineClear(const glm::vec3 &from, const glm::vec3 &to,
                        std::optional<std::reference_wrapper<const Object>> observer,
                        std::optional<std::reference_wrapper<const Object>> target,
                        bool pastSeeThroughDoor = false) const;
    /** Whether a closed door's wall crosses the level line between two points of the same height, at that height. */
    bool isClosedDoorBetween(const glm::vec3 &from, const glm::vec3 &to) const;
    /**
     * The point a creature makes for to get a distance away from a threat. Of
     * the eight directions around it, the one leading farthest from the threat
     * wins, weighted toward running straight away; a direction whose way is
     * blocked is shortened until it is clear, but a shortened one must not end
     * nearer the threat than the creature stands. With no clear direction the
     * creature stays where it is.
     */
    glm::vec3 computeAwayPoint(const Creature &mover, const glm::vec3 &threat, float distance) const;
    /**
     * A random point within range of a creature that it can walk straight to,
     * on the ground found from roomLookupHeight of the creature's height. A
     * blocked point is brought in by a quarter, or once that would leave it
     * nearer than two and a half metres, tried again at full distance in a
     * new direction. After 22 tries, or once the distance falls under a metre,
     * the creature's own position is the answer.
     */
    glm::vec3 randomDestination(const Creature &mover, int range) const;
    /**
     * A random point for a random walk: up to seven whole metres either way
     * on each axis from its home, on the ground found from roomLookupHeight
     * of the home's height, which the walker can walk straight to from where
     * it stands. A blocked point is brought in by a
     * quarter while it stays at least three tenths of the full distance away,
     * and then tried again at full distance in a new direction, as a random
     * destination is. After 22 tries, or once the distance falls under a
     * metre, there is none.
     */
    std::optional<glm::vec3> randomWalkPoint(const Creature &walker, const glm::vec3 &home) const;
    void initCameras(const glm::vec3 &entryPosition, float entryFacing);

    void onPartyLeaderMoved(bool roomChanged = false);
    /**
     * Picks the rooms and objects drawn. With the area's visibility loaded,
     * the room shown around is the room found under the leader (see
     * ISceneGraph::findRoomWalkmesh), under the player of a minigame while one
     * runs, or, while a conversation under way uses a camera of its own, under
     * that camera; where none is found the last one stays, the first room of
     * the layout at first. That room and those its visibility lists are shown,
     * and an object is drawn when it is in a shown room (see
     * isModelInShownRoom). Without the area's visibility, or before any room,
     * everything is drawn.
     */
    void updateRoomVisibility();
    /** Reveals the map around each party member where it stands. */
    void updateMapData();
    /**
     * Whether a model is in a shown room. A model is in each room whose box
     * holds its centre seen from above: the origin of a character model, the
     * centre of the box of its meshes except saber blades for any other. A
     * model no box holds, one whose subclassification marks it so, or an
     * object's model placed at the world origin, is in every room.
     */
    bool isModelInShownRoom(const scene::ModelSceneNode &model) const;
    /**
     * Whether a point is in a shown room: in each room whose box holds it
     * seen from above, or in every room when none does.
     */
    bool isPointInShownRoom(const glm::vec3 &point) const;
    /**
     * Where the room shown around is looked for: the leader's position, that
     * of a minigame's player while one runs, or, once a conversation's camera
     * has taken the view, the camera that shows the scene; none without a
     * leader.
     */
    std::optional<glm::vec3> roomViewPosition() const;

    void startDialog(const std::shared_ptr<Object> &object, const std::string &resRef);
    void update3rdPersonCameraFacing();
    void update3rdPersonCameraTarget();
    /**
     * Puts an object on the ground where it stands: at the height of the face
     * by which the room under it is found, or at height 0 over no room.
     */
    void landObject(Object &object);
    /**
     * Keeps a creature on the ground, as each of its updates does after its
     * actions: at the height of the face by which the room under it is found,
     * or at height 0 over no room. In TSL the room it was last found in is
     * tried first. A party member other than the leader that stands over no
     * room, while no conversation is under way (see Game::isDialogUnderWay),
     * goes back to its follow point: to the
     * first spot within five metres of it where it fits, reachable from it,
     * at the height found where it stood; or, when there is none, to the
     * follow point itself.
     */
    void groundCreature(Creature &creature);
    /**
     * Where a party member or puppet spawned at a location goes: over a room,
     * the first spot within twenty metres where it fits, reachable from the
     * location, or the location itself when there is none; over no room, the
     * area's origin.
     */
    glm::vec3 partySpawnPosition(const glm::vec3 &location, const Creature &creature) const;
    void add(const std::shared_ptr<Object> &object);

    /** Keep a moved object in X order; it passes only objects strictly before or after it. */
    void updateObjectSpatialIndex(Object &object);
    /** What a script looks for in a shape. */
    struct ShapeQuery {
        int shape {0};
        float size {0.0f};
        glm::vec3 target {0.0f};
        glm::vec3 origin {0.0f};
        int objectFilter {0};
        /**
         * Whether what stands behind a wall is left out. A search keeps to
         * what it was begun with, whatever its later objects are asked for by.
         */
        bool lineOfSight {false};

        bool operator==(const ShapeQuery &other) const {
            return shape == other.shape && size == other.size && target == other.target &&
                   origin == other.origin && objectFilter == other.objectFilter;
        }
    };
    /**
     * The first or next object in X order, from minX to maxX, that matches
     * what the script run looks for. The test is told whether what stands
     * behind a wall is left out. Each search keeps its own place, so one made
     * within another leaves the other where it was.
     */
    std::optional<std::reference_wrapper<Object>> getObjectInShape(const script::ExecutionContext &run, const ShapeQuery &query,
                                                                   bool first, float minX, float maxX,
                                                                   const std::function<bool(const Object &, bool lineOfSight)> &matches);

    /** How moving turns a creature. */
    enum class MoveFacing {
        Turn, /**< along the step taken, the model following */
        Keep  /**< not at all */
    };

    /**
     * Move a creature a distance along a direction over walkable ground,
     * sliding along other creatures, and turn it as facing asks. Returns
     * whether it moved.
     */
    bool moveCreatureByDistance(const std::shared_ptr<Creature> &creature,
                                const glm::vec2 &direction, float distance,
                                MoveFacing facing = MoveFacing::Turn);
    /**
     * Step a creature to a point it has been found free to walk straight to:
     * onto the ground there, at the height of the face by which the room
     * under the point is found, noting that room, the leader's trail,
     * triggers and subareas. False, and no step, when no room lies under the
     * point.
     *
     * @param point where the creature steps; its height is where the room is
     *        looked for from
     */
    bool stepCreatureTo(const std::shared_ptr<Creature> &creature, const glm::vec3 &point,
                        MoveFacing facing = MoveFacing::Turn);

    bool moveCreature(const std::shared_ptr<Creature> &creature, const glm::vec2 &dir, bool run, float dt,
                      float maxDistance = FLT_MAX, MoveFacing facing = MoveFacing::Turn);
    /** Puts an object in the room found under it (see ISceneGraph::findRoomWalkmesh), or in none. */
    void determineObjectRoom(Object &object);
    /**
     * The TSL Force rating of the first room whose WalkCheck walkmesh lies
     * under a position; 0 in KotOR, over no room, or for a room without an
     * ARE entry.
     */
    int getRoomForceRating(const glm::vec3 &position) const;
    /** The first room whose WalkCheck walkmesh lies under a position, or none. */
    const Room *roomUnder(const glm::vec3 &position) const;
    /** What an ARE room says of its sound. */
    struct RoomAudio {
        int envAudio {0};
        float ambientScale {1.0f};
    };
    /** The room's ARE sound, or the defaults for a room without an ARE entry. */
    RoomAudio roomAudio(const Room &room) const;
    /**
     * Plays a room's numbered script loop, "scriptloopNN", looping on the
     * room's model: over the room's own loops in KotOR, in place of them in
     * TSL. A room the area does not have plays nothing.
     */
    void playRoomAnimation(const std::string &roomName, int animation);
    /**
     * How much of a sound at \p source the walls, placeables and doors
     * between it and \p listener block, from 0 to 1.
     */
    float soundObstruction(const glm::vec3 &source, const glm::vec3 &listener) const;
    /** soundObstruction, through \p sceneGraph's line of sight. */
    static float soundObstruction(const scene::ISceneGraph &sceneGraph, const glm::vec3 &source, const glm::vec3 &listener);
    /**
     * The surface material under a point: that of the room's face of any
     * material on the point's vertical (see ISceneGraph::findRoomFace),
     * in the room found under the point (see ISceneGraph::findRoomWalkmesh);
     * 0 when no room lies under the point or the room has no face there.
     */
    int getSurfaceMaterial(const glm::vec3 &position) const;
    /**
     * The topmost room face of any material but Trigger met going down from
     * z 1000 to z -1000 at a point, in whichever room it lies; false when
     * there is none. Placeables, doors and creatures are not met.
     */
    bool testRoomSurface(const glm::vec2 &point, scene::Collision &outCollision) const;

    bool isUnescapable() const { return _unescapable != 0; }
    /** The value a script last set, or the area file's, as it was given. */
    int unescapable() const { return _unescapable; }

    bool hasMinigame() const { return _miniGameSpec.has_value(); }
    const MinigameSpec &miniGame() const { return *_miniGameSpec; }

    /**
     * The object whose model is under a screen point, as the party leader
     * sees it; a kept corpse is answered by its body bag. A point on no
     * object's model answers the nearby object whose reticle point it is
     * nearest, within reach (Game::nearestObjectToPointer). Empty without a
     * leader or with no object there or near.
     */
    std::optional<std::reference_wrapper<Object>> getObjectAt(int x, int y) const;

    // Presentation-active module transitions, for the destination banner.
    // Read-only: no tenants, scripts or transitions are touched.
    std::vector<TransitionPortal> transitionPresentationPortals() const;
    glm::vec3 getSelectableScreenCoords(const std::shared_ptr<Object> &object, const glm::mat4 &projection, const glm::mat4 &view) const;

    const CameraStyle &camStyleDefault() const { return _camStyleDefault; }
    bool transitionPending() const { return _transitionPending; }
    /** The number the pending transition's click carries. */
    int transitionPendingId() const { return _transitionPendingCurrentId; }
    /**
     * Sets the area's transition pending under \p id, or clears it. Setting it
     * lets go of the movement keys held. The player's input is held while it
     * is pending, in a game restored so as well.
     */
    void setTransitionPending(bool pending, int id);
    /**
     * A transition to \p module, at \p waypoint, that \p traveller sets off
     * through a linked door or an area transition, or that a pending one's
     * number \p transition brings back to it. With no conversation under way,
     * the player character or the leader sets it off while the party is ready
     * to travel: \p sendAgain has the door or trigger signal itself again
     * after a delay with a new number, over which the screen fades out while
     * play goes on, the player's input is held and the pause lifted; on that
     * signal the party travels, unless the traveller has died or gone down,
     * which stops the fade. No creature, or a conversation under way, calls a
     * pending transition off.
     */
    void passTransition(const std::shared_ptr<Object> &traveller, std::optional<int> transition,
                        const std::string &module, const std::string &waypoint,
                        const std::function<void(const Creature &traveller, int transition, uint32_t delayMilliseconds)> &sendAgain);
    /** The next transition's number: one more than the last, wrapping round and never 0. */
    int nextTransitionPendingId() {
        if (++_transitionPendingNextId == 0) {
            ++_transitionPendingNextId;
        }
        return _transitionPendingNextId;
    }
    /** The restrict mode as set, 0 for off; any other value restricts. */
    int playerRestrictMode() const { return _playerRestrictMode; }
    /** Setting restrict mode on, or to another value, ends the party's stealth. */
    void setPlayerRestrictMode(int value);
    /**
     * Takes the restrict mode and TSL's disabled transit from the area's saved
     * state, leaving the party's stealth as it is. Only for a save loaded where
     * it was made: an area entered again starts with its area file's settings,
     * as scripts can set them just before they send the party elsewhere.
     */
    void restoreRestrictions(const resource::Gff &git);
    const ObjectList &objects() const { return _objects; }
    const std::string &localizedName() const { return _localizedName; }
    /** The area's map: where world points sit on it, and what the party has explored. */
    AreaMapState &mapState() { return _mapState; }
    const AreaMapState &mapState() const { return _mapState; }
    const RoomMap &rooms() const { return _rooms; }
    const scene::GrassProperties &grass() const { return _grass; }
    const glm::vec3 &ambientColor() const { return _ambientColor; }
    /**
     * The reflection a creature takes when its appearance asks for the
     * default one, in lower case. Empty when the area has none.
     */
    const std::string &defaultEnvironmentMap() const { return _defaultEnvironmentMap; }

    Pathfinder &pathfinder() { return _pathfinder; }

    void setUnescapable(int value);
    /** Whether the map's transit button is disabled; the area saves it. */
    bool isTransitDisabled() const { return _transitDisabled; }
    void setTransitDisabled(bool disabled) { _transitDisabled = disabled; }
    /** TSL: starts or stops rain at once, until a roll changes the area's own weather. The area saves both. */
    void enableRain(bool enabled) { _weatherOn = enabled; }

    // Music and ambient sound
    //
    // The area owns these settings and tells the area music player of each
    // change; the player follows them while it plays this area.

    const AmbientAudio &ambientAudio() const { return _ambientAudio; }
    void playMusic(bool play);
    void setMusicDelay(int delay);
    /** Set the day track; \p playsThroughMovies lets the music play on through a movie that allows it. */
    void setMusicDayTrack(int track, bool playsThroughMovies);
    /** Set the night track; \p playsThroughMovies lets the music play on through a movie that allows it. An unchanged track changes nothing. */
    void setMusicNightTrack(int track, bool playsThroughMovies);
    void playBattleMusic(bool play);
    void setBattleMusicTrack(int track);
    void playAmbientSound(bool play);
    void setAmbientSoundDayTrack(int track);
    void setAmbientSoundNightTrack(int track);
    void setAmbientSoundDayVolume(int volume);
    void setAmbientSoundNightVolume(int volume);

    // END Music and ambient sound

    // Objects

    /**
     * @param appear whether a created creature appears, holding its actions for a while
     */
    std::shared_ptr<Object> createObject(ObjectType type, const std::string &blueprintResRef, const std::shared_ptr<Location> &location, bool appear = false);

    /**
     * End this Area's ownership of an exact still-live runtime Object.
     *
     * This removes Area indexes, Room/Trigger tenancy and presentation
     * attachment without firing authored exit behavior or ending semantic
     * object lifetime. It is the transfer seam for a world object moving into
     * another owning graph. A creature's combat round ends with it.
     */
    bool releaseObject(const std::shared_ptr<Object> &object);

    /** Whether this exact Object is currently owned by this Area. */
    bool isObjectResident(const Object &object) const;

    /** Whether this exact runtime Object is queued for semantic destruction. */
    bool isObjectPendingDestruction(const Object &object) const;

    /** Whether a corpse the area keeps passes picks to this body bag. */
    bool hasCorpseWithBodyBag(uint32_t bagId) const;
    /** The body a corpse bag takes over, out of the scene until the bag is added. */
    std::shared_ptr<scene::ModelSceneNode> takeCorpseBagBody(uint32_t bagId);

    bool isObjectSeen(const Creature &subject, const Object &object) const;
    void refreshPerceptionFor(Creature &creature);
    /** Listen penalty for what lies between two creatures' eyes; sound always gets through. */
    int soundOcclusion(const Creature &listener, const Creature &source, const glm::vec3 &listenerEye,
                       const glm::vec3 &sourceEye) const;
    int modListenCheck() const { return _modListenCheck; }
    /** Have a creature look around at once, as when it stops leading the party. */
    void perceiveNow(const std::shared_ptr<Creature> &observer);
    /**
     * Mark the objects that exist for the player: the creatures the controlled
     * creature perceives, the party and those always updated, and the doors,
     * placeables, items, areas of effect and triggers within its perception
     * range; every creature while a minigame has taken the leader.
     */
    void updatePresence();

    ObjectList &getObjectsByType(ObjectType type);
    /**
     * The nth object whose tag is exactly \p tag among all the module knows
     * by tag: the objects in the area, the items they hold and the party's
     * items, wherever they are held. They come in the order they came into
     * the module: first those the area's instance list placed, then the area
     * itself, then those that came in from before the area was made, as the
     * party does, and then those made since; each in the order it was made.
     */
    std::shared_ptr<Object> getTaggedObject(const std::string &tag, int nth = 0) const;

    /**
     * Step through the creatures of a faction whose player-character flag (0
     * or 1) equals pc. Each faction keeps one cursor, shared by every caller; a
     * step that finds no member leaves it where it was.
     */
    std::shared_ptr<Creature> getFirstFactionMember(Faction faction, int pc);
    std::shared_ptr<Creature> getNextFactionMember(Faction faction, int pc);
    /** The faction's creatures in the order they joined it. */
    std::vector<std::shared_ptr<Creature>> getFactionMembers(Faction faction);

    // END Objects

    // Object Search

    /**
     * Find the nth nearest object around a target standing in the area. The
     * target itself is never a result.
     *
     * @param nth a 0-based object index
     */
    std::optional<std::reference_wrapper<const Object>> getNearestObject(const Object &target, int nth, const std::function<bool(const Object &)> &matches) const;

    /**
     * Find the nth nearest object to a position.
     *
     * @param nth a 0-based object index
     */
    std::optional<std::reference_wrapper<const Object>> getNearestObjectToLocation(const glm::vec3 &position, int nth, const std::function<bool(const Object &)> &matches) const;

    /**
     * @param nth 0-based index of the creature
     * @return nth nearest creature to the target object, that matches the specified criterias
     */
    std::shared_ptr<Creature> getNearestCreature(const std::shared_ptr<Object> &target, const SearchCriteriaList &criterias, int nth = 0);

    /**
     * @param nth 0-based index of the creature
     * @return nth nearest creature to the location, that matches the specified criterias
     */
    std::shared_ptr<Creature> getNearestCreatureToLocation(const Location &location, const SearchCriteriaList &criterias, int nth = 0);

    // END Object Search

    // Cameras

    Camera *getCamera(CameraType type);

    void setStaticCamera(int cameraId);
    /** Switch the third-person camera between the area style and the combat style and behavior. */
    void setThirdPersonCombat(bool combat);

    template <class T>
    T *getCamera(CameraType type) {
        return static_cast<T *>(getCamera(type));
    };

    // END Cameras

    // Party

    /** End one retained creature's current Area lifetime. */
    void retireCreatureAreaRuntime(const std::shared_ptr<Creature> &creature);
    /**
     * A roster creature leaves the area while the module plays on: its Area
     * lifetime ends, and a live one that stood here signals its exit.
     */
    void retirePartyMemberAreaRuntime(const std::shared_ptr<Creature> &member);
    void loadParty(
        const glm::vec3 &position,
        float facing,
        bool preserveSavedPlacement = false);
    /**
     * Each creature of the area outside the party whose appearance has the
     * normal head of the leader's appearance wears its backup head. A blank
     * normal head reads as row 0.
     */
    void wearBackupHeadsApartFrom(const Creature &leader);
    /** End every session-owned creature's residency in this Area. */
    void retirePartyAreaRuntime();
    /** Bring an actor taking control into this Area at the given spot and announce it. */
    void placeControlledCreature(
        const std::shared_ptr<Creature> &creature,
        const glm::vec3 &position,
        float facing);
    /** Reconcile/position the selected party without ending this Area lifetime. */
    void repositionParty(const glm::vec3 &position, float facing);
    void repositionParty();

    // END Party

    // Perception

    void updatePerception(float dt);

    // END Perception

    // Object Selection

    void hilightObject(std::shared_ptr<Object> object);
    void selectObject(std::shared_ptr<Object> object, bool force = false);

    std::shared_ptr<Object> hilightedObject() const { return _hilightedObject; }
    std::shared_ptr<Object> selectedObject() const { return _selectedObject; }
    bool isSelectionForced() const { return _forceSelection; }

    // END Object Selection

    // Stealth

    /** Whether the area pays stealth experience: any value but 0. */
    bool isStealthXPEnabled() const { return _stealthXPEnabled != 0; }
    /** Whether the area pays stealth experience, as the value a script gave. */
    int stealthXPEnabled() const { return _stealthXPEnabled; }

    /**
     * The area's stealth experience: the most the pool holds, the pool, and
     * what a sighting takes from it. The amounts are unsigned: a negative
     * amount a script gives reads as a very large one.
     */
    uint32_t maxStealthXP() const { return _maxStealthXP; }
    uint32_t currentStealthXP() const { return _currentStealthXP; }
    uint32_t stealthXPDecrement() const { return _stealthXPDecrement; }

    void setStealthXPEnabled(int value);
    /** A lower maximum lowers the pool to it. */
    void setMaxStealthXP(uint32_t value);
    /** The pool holds at most the maximum. */
    void setCurrentStealthXP(uint32_t value);
    void setStealthXPDecrement(uint32_t value);
    /** A sighting of the player's creature takes the decrement from the pool, down to nothing. */
    void loseStealthXP();
    /**
     * Pays out the pool once, when the area pays stealth experience and the
     * pool is not empty: the party gains it as experience, the status summary
     * shows the pool even when too large to pay, and the area then has no
     * pool and pays no stealth experience.
     */
    void awardStealthXP();

    // END Stealth

    // Fog

    bool fogEnabled() const { return _fogEnabled; }
    float fogNear() const { return _fogNear; }
    float fogFar() const { return _fogFar; }
    /** The fog colour, red, green and blue from 0 to 1. */
    glm::vec3 fogColor() const { return resource::Gff::colorFromUint32(_sunFogColor); }
    /**
     * The fog is drawn in the colour given; the area keeps and saves it as a
     * byte a channel, each channel's value times 255, cut to a whole number.
     */
    void setFogColor(const glm::vec3 &color);

    // END Fog

    // Scripts

    /** Runs the creation script of every creature here that has not run it yet. */
    void runSpawnScripts();
    void runOnExitScript();
    /**
     * Announce a creature that came into the area: the area's OnEnter runs
     * for it when the event is due.
     */
    void signalEntered(Creature &creature);
    /**
     * Run OnEnter for the entering creature. While it runs, the load-from-save
     * answer is the one the event captured; the live answer is restored after.
     */
    void receiveEnteredSignal(const std::shared_ptr<Object> &entering, bool loadFromSaveGame);
    /**
     * Announce a live creature that left the area: the area's OnExit runs
     * for it when the event is due.
     */
    void signalExited(Creature &creature);
    /** Record the exiting object, which is none once it is gone, and run OnExit. */
    void receiveExitedSignal(const std::shared_ptr<Object> &exiting);
    /** The object the area's last enter event was for, kept until the next one. */
    uint32_t lastEnteredId() const { return _lastEnteredId; }
    /** The object the area's last exit event was for, kept until the next one. */
    uint32_t lastLeftId() const { return _lastLeftId; }

    // END Scripts

    // Listeners

    /**
     * The speaker's words reach every object in the area, the speaker aside,
     * that listens, is within the volume's range, perceives the speaker as the
     * volume needs and has a pattern that matches. Each such object is sent
     * one conversation event with its first matching pattern.
     */
    void broadcastDialog(Object &speaker, const std::string &message, int talkVolume);

    // END Listeners

    // Scene

    scene::ISceneGraph &graph();

    // END Scene

private:
    friend class ModuleSnapshotBuilder;
    friend class TestGameModule;
    std::string _sceneName;

    Pathfinder _pathfinder;
    std::string _localizedName;
    std::string _defaultEnvironmentMap;
    AreaMapState _mapState;
    RoomMap _rooms;

    /**
     * A sound a room loops where a part of its model is: at once, or from the
     * first time the room's model signals its omen event.
     */
    struct PartSound {
        std::string roomName;
        std::string part;
        std::string omenEvent;
        std::string resRef;
        std::shared_ptr<scene::ModelSceneNode> roomModel;
        /** The part of the room model the sound plays at. */
        scene::Hook hook;
        std::shared_ptr<audio::AudioSource> source;
    };
    /** The rooms' part sounds, from the area file's room list. */
    std::vector<PartSound> _partSounds;
    /** The room models' listeners for the omen events of their part sounds. */
    std::vector<std::unique_ptr<scene::IAnimationEventListener>> _partSoundListeners;

    // TSL weather, as far as its thunder goes

    /** The chances, out of 100, of rain, snow and lightning; none in an interior. */
    int _chanceRain {0};
    int _chanceSnow {0};
    int _chanceLightning {0};
    /** The rooms where weather is off, by name. */
    std::set<std::string> _weatherlessRooms;
    /** The last roll brought rain or snow. */
    bool _weatherRolled {false};
    /** Rain or snow falls, by the rolls or a script. */
    bool _weatherOn {false};
    /** Seconds of play until the weather is rolled again. */
    float _weatherTimer {0.0f};
    /** Seconds until lightning may strike again. */
    float _lightningDelay {0.0f};

    // END TSL weather
    /**
     * Room lookup is first walkable hit in LYT order, not nearest
     * visible room. Keep that order separately from the name index.
     */
    std::vector<Room *> _roomOrder;
    /** The rooms' walkmeshes by their place in the layout; empty for a room loaded without one. */
    std::vector<std::shared_ptr<scene::WalkmeshSceneNode>> _layoutWalkmeshes;
    std::unordered_map<std::string, int> _roomForceRatings;
    /** Each ARE room's RoomAudio by lower-case room name. */
    std::unordered_map<std::string, RoomAudio> _roomAudio;
    resource::Visibility _visibility;
    /** Whether the area's visibility was loaded, so rooms and objects are culled by it. */
    bool _visibilityGraph {false};
    /** The room shown around (see updateRoomVisibility); none before any. */
    Room *_shownRoom {nullptr};
    /** Whether only some rooms are shown this frame. */
    bool _cullingRooms {false};
    /** The test the scene graph culls models by while this area lasts (see ISceneGraph::setRoomTest). */
    std::shared_ptr<const scene::RoomTest> _roomTest {std::make_shared<const scene::RoomTest>(scene::RoomTest {
        [this](const scene::ModelSceneNode &model) { return isModelInShownRoom(model); },
        [this](const glm::vec3 &point) { return isPointInShownRoom(point); }})};
    CameraStyle _camStyleDefault;
    CameraStyle _camStyleCombat;
    AmbientAudio _ambientAudio;
    int _playerRestrictMode {0};
    uint32_t _lastEnteredId {script::kObjectInvalid};
    uint32_t _lastLeftId {script::kObjectInvalid};
    bool _transitionPending {false};
    /** The ids of the pending transition's next and current steps. */
    uint8_t _transitionPendingNextId {0};
    uint8_t _transitionPendingCurrentId {0};
    int _unescapable {0};
    /** TSL: whether transit out of the area is disabled, as the area file or a script says. */
    bool _transitDisabled {false};
    scene::GrassProperties _grass;
    /** The rooms' grass has been made: grass has been shown in the area. */
    bool _grassBuilt {false};
    std::optional<MinigameSpec> _miniGameSpec;
    glm::vec3 _ambientColor {0.0f};
    /** Sound finds its way around the walls of an interior or underground area. */
    bool _interior {false};
    bool _underground {false};
    int _modListenCheck {0};
    struct PerceptionNotice {
        std::shared_ptr<Creature> observer;
        std::shared_ptr<Object> target;
        PerceptionEvent event;
    };
    std::vector<PerceptionNotice> _perceptionNotices;
    bool _perceptionPassActive {false};
    /** The IDs an observer already perceives, kept between perception passes to reuse its storage. */
    std::vector<uint32_t> _perceivedIds;
    std::shared_ptr<Object> _hilightedObject;
    std::shared_ptr<Object> _selectedObject;
    bool _forceSelection {false};

    // Scripts

    std::string _onEnter;
    std::string _onExit;

    // END Scripts

    // Cameras

    std::shared_ptr<FirstPersonCamera> _firstPersonCamera;
    std::shared_ptr<ThirdPersonCamera> _thirdPersonCamera;
    std::shared_ptr<DialogCamera> _dialogCamera;
    std::shared_ptr<AnimatedCamera> _animatedCamera;
    StaticCamera *_staticCamera {nullptr};

    // END Cameras

    // Objects

    ObjectList _objects;
    /** The place in the list of the object an update comes to next. */
    size_t _nextObject {0};
    /** Every object in the area, in X order. */
    std::vector<Object *> _objectsByX;
    /** The objects GetFirstObjectInArea and GetNextObjectInArea have still to walk, the next one last. */
    std::vector<uint32_t> _scriptObjectWalk;
    /** A script run's search of a shape, and the place in X order it goes on from. */
    struct ShapeSearch {
        const script::ExecutionContext *run {nullptr};
        /** The run's instruction count, which lives as long as the run. */
        std::weak_ptr<int> runCount;
        ShapeQuery query;
        size_t next {0};
    };
    /** The searches under way, the one last begun or gone on with at the end. */
    std::vector<ShapeSearch> _shapeSearches;
    /** Where each persistent object's resident query resumes, by object id. */
    std::map<uint32_t, size_t> _persistentQueryIndex;

    /** Where the next faction member step resumes in the faction's members. */
    std::unordered_map<Faction, size_t> _factionMemberCursors;

    /**
     * The first creature with the player-character flag from a place on in
     * the faction's members, which are in the order they joined.
     */
    std::shared_ptr<Creature> findFactionMember(Faction faction, int pc, size_t from);

    /** Place an object in X order, before those at the same X, and make this its area. */
    void addToSpatialIndex(Object &object);
    void removeFromSpatialIndex(Object &object);

    std::unordered_map<ObjectType, ObjectList> _objectsByType;
    /**
     * The incarnation of the first object made after the area's instance
     * list: those made after the area and before it came with the list, and
     * come before the area in the module's tag order.
     */
    uint64_t _instanceListEnd {0};
    /** One object known by tag, with its place in the module's tag order. */
    struct TaggedObject {
        std::pair<int, uint64_t> order;
        RuntimeObjectRef<Object> object;
    };
    /**
     * The objects known by tag, each tag's in tag order, as they stood when
     * getTaggedObject last gathered them.
     */
    mutable std::unordered_map<std::string, std::vector<TaggedObject>> _taggedObjects;
    /** The next incarnation and the area's object changes when the objects were gathered. */
    mutable std::pair<uint64_t, uint64_t> _taggedObjectsStamp {0, 0};
    /** Counts each object the area takes in or lets go. */
    uint64_t _objectsRevision {0};
    void gatherTaggedObjects() const;
    std::set<uint32_t> _objectsToDestroy;

    /**
     * The bodies of destroyed objects stay in the scene after the objects are
     * gone: a body waits and then fades over two seconds, and the area keeps
     * the last three corpses, fading the oldest when a fourth arrives. A kept
     * corpse with a body bag passes picks to it, and the bag shows when the
     * corpse fades. A corpse bag instead takes over its creature's body.
     */
    struct ReleasedBody {
        std::shared_ptr<Object> owner;
        std::shared_ptr<scene::ModelSceneNode> model;
        float delay {0.0f};
        float hold {0.0f};
        float elapsed {0.0f};
        uint32_t bodyBagId {script::kObjectInvalid};
    };
    std::vector<ReleasedBody> _fadingBodies;
    std::deque<ReleasedBody> _corpses;
    std::vector<ReleasedBody> _corpseBagBodies;
    std::vector<scene::ShownModel> _releasedEffectModels;
    struct HitSpark {
        std::weak_ptr<scene::ModelSceneNode> body;
        std::string hook;
        glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
        scene::ShownModel model;
        /** Seconds until the spark goes. */
        float remaining {0.0f};
    };
    std::vector<HitSpark> _hitSparks;
    /** A model shown for a time where it is. */
    struct PresentedModel {
        scene::ShownModel model;
        /** Seconds until the model goes. */
        float remaining {0.0f};
    };
    /** Visual effects shown once, and removed mines still shown leaving. */
    std::vector<PresentedModel> _presentedModels;

    /**
     * End the visual effects of a destroyed object and, unless it goes at once,
     * keep its body in the scene, as a fading body, a kept corpse or a corpse
     * bag's body.
     */
    void releaseDestroyedBody(const std::shared_ptr<Object> &object);
    /**
     * A mine removed with its explosion plays its explosion sound where its
     * model is drawn, in the one-shot positional sound group, and its
     * activate clip; a disarmed one plays its deactivate clip. Its model
     * stays, unpickable, for the clip and half a second more. A mine removed
     * any other way, or without a model because it is beyond the controlled
     * creature's perception range, leaves at once.
     */
    void presentMineRemoval(Trigger &mine);
    /** Fade and remove released bodies and effect models, and show kept ones. */
    void updateReleasedPresentation(float dt);

    // END Objects

    // Stealth

    /** Whether stealth experience is paid, as the value a script gave. */
    int _stealthXPEnabled {0};
    uint32_t _maxStealthXP {0};
    uint32_t _currentStealthXP {0};
    uint32_t _stealthXPDecrement {0};

    // END Stealth

    // Fog

    bool _fogEnabled {false};
    float _fogNear {0.0f};
    float _fogFar {0.0f};
    /** The fog colour as area files record it: red, green and blue bytes from the lowest. */
    uint32_t _sunFogColor {0};

    // END Fog

    /** The wind's strength: none, light or strong. */
    int _windPower {0};
    /** The sun's lights, in an area that gives them a colour. */
    std::shared_ptr<scene::ModelSceneNode> _sun;

    void init();

    void loadLYT();
    /**
     * Give the rooms their grass, the first time the area shows grass: as it
     * loads with grass on, or once grass is turned on. Turning grass off
     * again only stops it being drawn.
     */
    void buildGrass();
    /** Reads the rooms' part sounds from the area file's room list. */
    void loadPartSounds(const resource::Gff &are);
    /** Gives each part sound its room's model, and starts those without an omen event. */
    void attachPartSounds();
    /** Starts the part sounds of \p roomModel waiting for \p event that are not playing. */
    void playPartSounds(const scene::ModelSceneNode &roomModel, const std::string &event);
    /** Keeps each part sound where its part is. */
    void updatePartSounds();
    /**
     * TSL: every five minutes of play the weather is rolled again; while rain
     * or snow falls with a chance of lightning, lightning may strike every
     * five to ten seconds, and the thunder of a strike is heard, close or
     * distant, unless the controlled creature's room has weather off.
     */
    void updateWeather(float dt);
    void loadVIS();
    void applySceneProperties();
    void attachRoomToSceneGraph(Room &room);
    void attachObjectToSceneGraph(const std::shared_ptr<Object> &object);
    void detachObjectRuntime(const std::shared_ptr<Object> &object);

    void doDestroyObject(uint32_t objectId, bool destroyRuntimeObject = true);
    void doDestroyObjects();

    void loadPartyMember(
        const std::shared_ptr<Creature> &member,
        int index,
        bool preserveSavedPlacement);
    void repositionPartyMember(
        const std::shared_ptr<Creature> &member,
        int index);

    struct CreatureCollision {
        std::optional<std::reference_wrapper<const Creature>> creature;
        float time {0.0f};
        glm::vec2 normal {0.0f};
    };

    /**
     * Finds the first wall along the creature's straight walk from one point
     * to another, tested just above the ground.
     *
     * @param outCollision the wall met, its intersection at ground level
     * @return whether a wall stands along the walk
     */
    bool findWalkLineWall(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to, scene::Collision &outCollision) const;

    /** A door or placeable wall a swept walker meets (see findStaticWallContact). */
    struct StaticWallContact {
        std::reference_wrapper<const Object> object;
        graphics::Walkmesh::Contact contact;
    };

    /**
     * The nearest wall, as it stands, of a door or placeable that the
     * creature's personal space, swept along the level line between two
     * points, meets between two heights. The contact's normal is in world
     * coordinates.
     */
    std::optional<StaticWallContact> findStaticWallContact(
        const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const;

    bool findCreatureCollision(
        const Creature &creature,
        const glm::vec3 &origin,
        const glm::vec3 &destination,
        CreatureCollision &outCollision,
        std::optional<std::reference_wrapper<const Creature>> ignoredCreature = std::nullopt) const;

    /**
     * Visit ground spots on square rings around center, starting halfWidth
     * out and widening by step while continues(halfWidth) holds: along the
     * bottom and top rows, then up the left and right columns. Each spot
     * stands at the top ground height (GroundFace::Top), the room under it
     * looked for around the height of the spot before, the first around
     * height. The first spot accept returns wins.
     */
    std::optional<glm::vec3> searchSquareRings(
        const glm::vec3 &center,
        float height,
        float halfWidth,
        float step,
        const std::function<bool(float)> &continues,
        const std::function<std::optional<glm::vec3>(const glm::vec3 &, bool)> &accept) const;
    /**
     * Whether ways out from a spot are tested when a safe spot is searched
     * from it: the spot stands on walkable ground, and no door wall comes
     * within the creature's personal space of a diagonal reaching a
     * hundredth of a metre either way in x and y, across the creature's
     * height above the spot.
     */
    bool testsWaysFrom(const glm::vec3 &spot, const Creature &creature) const;
    /**
     * Whether another creature stands within reach of the creature at a
     * point: their two creature personal spaces added. The dead and party
     * members down at no vitality do not count. Where floors stack, only
     * creatures within the creature's height of the point count.
     */
    bool hasCreatureWithin(const glm::vec3 &point, const Creature &creature) const;
    /**
     * Whether a face of one of the \p blocking surfaces in an enabled door or
     * placeable walkmesh lies within radius of a point, between two heights.
     */
    bool hasObjectWallWithin(
        graphics::SurfaceSet blocking, const glm::vec3 &point, float radius, float minZ, float maxZ) const;
    /**
     * Where a creature placed by the area file or a script stands. It keeps
     * its position, set on the ground, when that is walkable, outside every
     * door and placeable, and clear of other creatures. Otherwise it takes
     * the first safe spot round it, or keeps the position when none fits.
     */
    glm::vec3 placedCreaturePosition(const glm::vec3 &position, const Creature &creature) const;

    /** Each creature's perception pass that is due, or every creature's with all. */
    void updatePerceptionPasses(float dt, bool all);
    /**
     * One creature looks at the party members, with partyTargets, and on a
     * full pass at those it perceives and the others in range.
     */
    void updatePerceptionPass(const std::shared_ptr<Creature> &observer, bool partyTargets, bool fullPass);
    void updatePerceptionPair(
        const std::shared_ptr<Creature> &observer,
        const std::shared_ptr<Creature> &target);
    /** Post a perception notice for the observer, to run after the pass. */
    void notifyPerception(const std::shared_ptr<Creature> &observer, const std::shared_ptr<Object> &target,
                          PerceptionEvent event);
    /** Run the notices of the pass that found them. */
    void dispatchPerceptionNotices();
    void updateObjectSelection();
    /** Whether the object under the pointer counts as hostile for its target range. */
    bool isHostileUnderPointer(const Object &object, const Creature &leader) const;

    /**
     * The nth nearest creature to origin that matches the criteria, the
     * searching object never among them. Reputation and perception criteria
     * are judged by the searching object.
     */
    std::shared_ptr<Creature> findNearestCreature(const glm::vec3 &origin,
                                                  std::optional<std::reference_wrapper<const Object>> searching,
                                                  const SearchCriteriaList &criterias, int nth);
    /**
     * The nth nearest object to origin that matches, the searching object
     * never among them. Of objects equally near, the one fewer places from
     * origin among the x-ordered objects comes first.
     */
    std::optional<std::reference_wrapper<const Object>> findNearestObject(const glm::vec3 &origin,
                                                                          std::optional<std::reference_wrapper<const Object>> searching, int nth, const std::function<bool(const Object &)> &matches) const;
    bool matchesCriterias(const Creature &creature, const SearchCriteriaList &criterias,
                          std::optional<std::reference_wrapper<const Object>> searching) const;

    /**
     * Make room visibility symmetric when a VIS file supplies only one direction of a room
     * relationship.
     */
    resource::Visibility fixVisibility(const resource::Visibility &visiblity);

    /**
     * The triggers \p triggerrer has come into, entered. A step from \p from
     * that crosses a trigger's edge and ends on the side it began on passes
     * through it: one outside enters and leaves it, one inside leaves it and
     * enters it again.
     */
    void checkTriggersIntersection(const std::shared_ptr<Object> &triggerrer, bool fireTransitions = true,
                                   std::optional<glm::vec3> from = std::nullopt);

    // Fire OnEnter for non-transition triggers the party leader currently
    // occupies (so triggers fire when the leader is placed/spawned inside them,
    // not only when moving across the boundary). Module-transition triggers are
    // left to movement-based firing to avoid spawn bounce.
    void updateLeaderTriggerOccupancy();

    // Loading ARE

    void loadARE(const resource::generated::ARE &are);

    void loadCameraStyle(const resource::generated::ARE &are);
    void loadAmbientColor(const resource::generated::ARE &are);
    void loadScripts(const resource::generated::ARE &are);
    void loadMap(const resource::Gff &are);
    /**
     * Stealth experience as the area file or the saved area properties give
     * it: the maximum, then the pool, which starts full unless given and
     * holds at most the maximum, the decrement and whether it is paid. A
     * field left out keeps its value.
     */
    void loadStealthXP(std::optional<uint32_t> max, std::optional<uint32_t> current,
                       std::optional<uint32_t> decrement, std::optional<uint32_t> enabled);
    void loadHearing(const resource::generated::ARE &are);
    void loadGrass(const resource::generated::ARE &are);
    void loadFog(const resource::generated::ARE &are);
    void loadWind(const resource::generated::ARE &are);
    void loadSun(const resource::generated::ARE &are);
    void loadMiniGame(const resource::generated::ARE &are);

    // END Loading ARE

    // Loading GIT

    void loadGIT(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);

    /**
     * Take the GIT's area properties (stealth experience, pending
     * transition, fog colour, music and ambient sound) over the area file's;
     * a field left out keeps its value.
     */
    void loadProperties(const resource::Gff &git);
    void loadCreatures(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadDoors(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadPlaceables(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadWaypoints(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadTriggers(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadSounds(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadCameras(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadEncounters(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadStores(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadItems(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    void loadAreaEffects(const resource::Gff &gff, const SerializedIdentityContext &identityContext);

    // END Loading GIT

    // User input

    bool handleGamepadButtonDown(const input::GamepadButtonEvent &event);
    bool handleGamepadButtonUp(const input::GamepadButtonEvent &event);
    bool handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event);
    bool handleKeyDown(const input::KeyEvent &event);

    // END User input
};

} // namespace game

} // namespace reone
