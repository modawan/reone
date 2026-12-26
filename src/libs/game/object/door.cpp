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

#include "reone/game/object/door.h"

#include <algorithm>
#include <limits>

#include "reone/audio/clip.h"
#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/animations.h"
#include "reone/game/animationutil.h"
#include "reone/game/attack.h"
#include "reone/game/di/services.h"
#include "reone/game/event.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/script/runner.h"
#include "reone/game/twodautil.h"
#include "reone/graphics/di/services.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/scripts.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/model.h"
#include "reone/scene/types.h"

using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

namespace game {

static constexpr int kDamagedEvent = static_cast<int>(SavedSignalEventType::Damaged);
// The animations.2da row of a destroyed door's pose.
static constexpr int kDestroyedAnimation = 330;
// The animations.2da rows of the death swing and the second opening swing,
// which ends the opening ones.
static constexpr int kDieSwingRow = 329;
static constexpr int kOpening2SwingRow = 335;
static constexpr float kSwingSoundHeight = 1.5f;
// LinkedToFlags of a door linked to another door and to a waypoint.
static constexpr int kLinkedToDoor = 1;
static constexpr int kLinkedToWaypoint = 2;

// The fields a door placed from its template takes from its area entry.
static const std::vector<std::string> kEntryFields {
    "TransitionDestin", "LinkedTo", "LinkedToFlags", "LinkedToModule", "Bearing", "X", "Y", "Z",
    "UseTweakColor", "TweakColor"};
// The fields a TSL door also takes from its entry.
static const std::vector<std::string> kEntryFieldsTSL {"Tag"};

// A door placed from its template takes everything from the template but
// what its entry gives: in TSL its tag when the entry has one, its transition's
// destination name when the entry has one, its link, link flags and linked
// module, its bearing and its position; a missing link or module reads as
// none, and missing flags, bearing or position as 0. It takes the entry's tint
// colour, none when the entry has none, and its save keeps it. A saved door
// takes everything from its record.
void Door::deserialize(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    std::string templateRes;
    std::shared_ptr<Gff> utd;
    if (!identityContext.isSerializedState() &&
        gff.readResRef(templateRes, "TemplateResRef")) {
        utd = _services.resource.gffs.get(templateRes, ResType::Utd);
    }
    if (utd) {
        deserializeAll(*utd, SerializedIdentityContext::templateResource(templateRes));
        // A door made from its template holds no more vitality than its
        // maximum, whatever current vitality the template records.
        _currentHitPoints = std::min(_currentHitPoints, _hitPoints);
        std::vector<std::string> entryFields {kEntryFields};
        if (_game.isTSL()) {
            entryFields.insert(entryFields.end(), kEntryFieldsTSL.begin(), kEntryFieldsTSL.end());
        }
        captureAuthoredRecord(*utd, gff, entryFields);
        gff.readLocString(_transitionDestin, "TransitionDestin", _services.resource.strings);
        _linkedTo = gff.getString("LinkedTo");
        _linkedToFlags = static_cast<uint8_t>(gff.getUint("LinkedToFlags", 0));
        _linkedToModule.clear();
        gff.readString(_linkedToModule, "LinkedToModule");
        if (_game.isTSL() && gff.readString(_tag, "Tag")) {
            boost::to_lower(_tag);
        }
        _useTweakColor = static_cast<uint8_t>(gff.getUint("UseTweakColor", 0));
        _tweakColor = gff.getUint("TweakColor", 0);
        placeAtEntryPoint(gff);
    } else {
        deserializeAll(gff, identityContext);
    }
    applyHardness(_hardness);
    loadAppearance();
    applyRestingState();
    if (_static) {
        showStaticAnimation();
    }
    updateTransform();
}

void Door::deserializeAll(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    deserializeRuntimeState(gff, identityContext);
    if (gff.readString(_tag, "Tag")) {
        boost::to_lower(_tag);
    }
    if (gff.readLocString(_locName, "LocName", _services.resource.strings)) {
        _name = _locName.str();
    }

    // Only the low byte of the appearance names the door's look.
    uint32_t appearance = _appearance;
    if (gff.readDword(appearance, "Appearance")) {
        _appearance = static_cast<uint8_t>(appearance);
    }
    gff.readByte(_genericType, "GenericType");
    {
        // OpenState names the resting state the door was authored in. Every K1
        // and K2 blueprint that sets it sets AnimationState to the same value,
        // so OpenState on its own is authoritative.
        uint8_t openState;
        if (gff.readByte(openState, "OpenState")) {
            switch (openState) {
            case 0:
                _state = DoorState::Closed;
                break;
            case 1:
                _state = DoorState::Opened1;
                break;
            case 3:
                _state = DoorState::Destroyed;
                break;
            case 2:
                _state = DoorState::Opened2;
                break;
            default:
                warn(str(boost::format("Door: unsupported OpenState %d, treating as closed") % static_cast<int>(openState)), LogChannel::Game);
                _state = DoorState::Closed;
                break;
            }
        }
    }
    {
        float bearing;
        if (gff.readFloat(bearing, "Bearing")) {
            _orientation = glm::quat(glm::vec3(0.0f, 0.0f, bearing));
        }
    }
    gff.readFloat(_position[0], "X");
    gff.readFloat(_position[1], "Y");
    gff.readFloat(_position[2], "Z");
    gff.readEnum(_faction, "Faction");
    gff.readByte(_fort, "Fort");
    gff.readByte(_will, "Will");
    gff.readByte(_ref, "Ref");
    if (gff.readShort(_hitPoints, "HP")) {
        _maxHitPoints = _hitPoints;
    }
    gff.readShort(_currentHitPoints, "CurrentHP");
    deserializePlot(gff, true);
    gff.readBool(_minOneHP, "Min1HP");
    _lock.deserialize(gff, _game.isTSL(), false);
    gff.readByte(_secretDoorDC, "SecretDoorDC");
    gff.readResRef(_conversation, "Conversation");
    gff.readWord(_portraitId, "PortraitId");
    gff.readByte(_hardness, "Hardness");
    gff.readResRef(_onClosed, "OnClosed");
    gff.readResRef(_onDamaged, "OnDamaged");
    gff.readResRef(_onDeath, "OnDeath");
    gff.readResRef(_onHeartbeat, "OnHeartbeat");
    gff.readResRef(_onMeleeAttacked, "OnMeleeAttacked");
    gff.readResRef(_onOpen, "OnOpen");
    gff.readResRef(_onSpellCastAt, "OnSpellCastAt");
    gff.readResRef(_onUserDefined, "OnUserDefined");
    gff.readResRef(_onClick, "OnClick");
    gff.readResRef(_onFailToOpen, "OnFailToOpen");
    gff.readResRef(_onDialog, "OnDialog");
    _trap.deserialize(gff);
    _trap.resolveTriggeredScript(_game);
    _trap.deserializeArming(gff, identityContext);
    gff.readByte(_linkedToFlags, "LinkedToFlags");
    gff.readString(_linkedTo, "LinkedTo");
    gff.readString(_linkedToModule, "LinkedToModule");
    gff.readWord(_loadScreenId, "LoadScreenID");
    gff.readLocString(_description, "Description", _services.resource.strings);
    gff.readBool(_static, "Static");
    if (_static) {
        _plot = true;
    }
    gff.readBool(_notBlastable, "NotBlastable");
    gff.readLocString(_transitionDestin, "TransitionDestin", _services.resource.strings);
    gff.readByte(_useTweakColor, "UseTweakColor");
    gff.readDword(_tweakColor, "TweakColor");

    // FIXME: deserialize EffectList, ActionList
}

// The appearance picks the door's look. A door with one takes
// its model from doortypes and is never used precisely; one without takes both
// from its generic type in genericdoors. The walkmeshes follow the model.
void Door::loadAppearance() {
    std::string modelName;
    int soundType;
    if (_appearance != 0) {
        std::shared_ptr<TwoDA> types(_services.resource.twoDas.get("doortypes"));
        modelName = boost::to_lower_copy(types->getString(_appearance, "model"));
        _preciseUse = false;
        _blocksSight = types->getInt(_appearance, "blocksight", 1) != 0;
        soundType = types->getInt(_appearance, "soundapptype");
        // A door type without a visible model rests destroyed and is plot,
        // whatever state the door was loaded in.
        _visibleModel = types->getInt(_appearance, "visiblemodel", 1) != 0;
        if (!_visibleModel) {
            _state = DoorState::Destroyed;
            _plot = true;
        }
    } else {
        std::shared_ptr<TwoDA> doors(_services.resource.twoDas.get("genericdoors"));
        modelName = boost::to_lower_copy(doors->getString(_genericType, "modelname"));
        _preciseUse = doors->getInt(_genericType, "preciseuse", 0) != 0;
        _blocksSight = doors->getInt(_genericType, "blocksight", 1) != 0;
        soundType = doors->getInt(_genericType, "soundapptype");
    }
    auto sounds = getRequiredTwoDA(_services.resource.twoDas, "placeableobjsnds");
    _soundArmorType = boost::to_lower_copy(sounds->getString(soundType, "armortype"));
    _lock.setLockedSound(sounds->getString(soundType, "locked"));
    _openedSound = boost::to_lower_copy(sounds->getString(soundType, "opened"));
    _closedSound = boost::to_lower_copy(sounds->getString(soundType, "closed"));
    _destroyedSound = boost::to_lower_copy(sounds->getString(soundType, "destroyed"));

    _outline.clear();
    auto walkmeshClosed = _services.resource.walkmeshes.get(modelName + "0", ResType::Dwk);
    if (walkmeshClosed) {
        loadOutline(*walkmeshClosed);
    }

    auto model = _services.resource.models.get(modelName);
    if (!model) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);

    auto modelSceneNode = sceneGraph.newModel(model, ModelUsage::Door);
    modelSceneNode->setUser(*this);
    if (_useTweakColor != 0) {
        modelSceneNode->setIllumination(resource::Gff::colorFromUint32(_tweakColor));
    }
    modelSceneNode->setAnimationEventListener(*this);
    // Under Force Sight a door is drawn see-through.
    modelSceneNode->setForceSightStyle(scene::ModelSceneNode::ForceSightStyle::Translucent);
    // modelSceneNode->setDrawDistance(_game.options().graphics.drawDistance);
    _sceneNode = std::move(modelSceneNode);

    if (walkmeshClosed) {
        _walkmeshClosed = sceneGraph.newWalkmesh(walkmeshClosed);
        _walkmeshClosed->setUser(*this);
    }

    auto walkmeshOpen1 = _services.resource.walkmeshes.get(modelName + "1", ResType::Dwk);
    if (walkmeshOpen1) {
        _walkmeshOpen1 = sceneGraph.newWalkmesh(walkmeshOpen1);
        _walkmeshOpen1->setUser(*this);
        _walkmeshOpen1->setEnabled(false);
    }

    auto walkmeshOpen2 = _services.resource.walkmeshes.get(modelName + "2", ResType::Dwk);
    if (walkmeshOpen2) {
        _walkmeshOpen2 = sceneGraph.newWalkmesh(walkmeshOpen2);
        _walkmeshOpen2->setUser(*this);
        _walkmeshOpen2->setEnabled(false);
    }

    // A door authored open must load directly into its opened pose, with the
    // matching walkmesh, rather than resting shut and playing an opening
    // transition it already finished before the module was entered.
    applyRestingState();
}

void Door::applyRestingState() {
    _transition = DoorTransition::None;
    _transitionSwing.clear();
    _queuedTransition.reset();
    _queuedSwingRow.reset();
    clearStateAnimation();
    _lastAnimation = stateAnimation(_state);
    _open = _state != DoorState::Closed;
    enableStateWalkmeshes();
    updateCameraPassage();
    applyRestingPose();
}

// Unlike the walkmeshes, which change at the swing's door event, a camera
// takes the state a swing leads to from its start: it passes through a door
// swinging open at once, and is stopped by one swinging shut at once. It
// passes through a door whose type shows no model in any state.
void Door::updateCameraPassage() {
    if (auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode)) {
        model->setCameraPassesThrough(actionState() != DoorState::Closed || !typeShowsModel());
    }
}

// A static door of a type that is "busted" stands broken until its open state
// changes, and still blocks the way as its open state does. One whose model
// has no such clip rests in the pose of its state.
void Door::showStaticAnimation() {
    static constexpr int kBustedAnimation = 10153;
    auto types = getRequiredTwoDA(_services.resource.twoDas, "genericdoors");
    if (!boost::iequals(types->getString(_genericType, "staticanim"), "busted")) {
        return;
    }
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    const auto clip = _services.game.animations.getNameById(static_cast<uint32_t>(doorAnimationRow(kBustedAnimation)));
    if (!model || !model->model().getAnimation(clip)) {
        return;
    }
    _stateLoop = clip;
    _stateLoopAnimation = kBustedAnimation;
    _lastAnimation = kBustedAnimation;
    model->playAnimation(clip, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

void Door::enableStateWalkmeshes() {
    if (_walkmeshClosed) {
        _walkmeshClosed->setEnabled(_state == DoorState::Closed);
    }
    if (_walkmeshOpen1) {
        _walkmeshOpen1->setEnabled(_state == DoorState::Opened1);
    }
    if (_walkmeshOpen2) {
        _walkmeshOpen2->setEnabled(_state == DoorState::Opened2);
    }
}

void Door::applyRestingPose() {
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    if (!model) {
        return;
    }
    // Every K1 and K2 door model carries these as zero-length pose animations.
    // They finish on the update they are played, and a finished non-fire-forget
    // channel is retained, so the pose holds.
    switch (_state) {
    case DoorState::Opened1:
        model->playAnimation("opened1");
        break;
    case DoorState::Opened2:
        model->playAnimation("opened2");
        break;
    case DoorState::Destroyed:
        model->playAnimation(_services.game.animations.getNameById(kDestroyedAnimation));
        break;
    case DoorState::Closed:
    default:
        model->playAnimation("closed");
        break;
    }
}

void Door::loadOutline(const Walkmesh &walkmesh) {
    const AABB bounds {walkmesh.bounds()};
    if (bounds.isDegenerate() || bounds.min().x == bounds.max().x || bounds.min().y == bounds.max().y) {
        return;
    }

    float z = bounds.min().z;
    _outline = {
        glm::vec3(bounds.min().x, bounds.min().y, z),
        glm::vec3(bounds.min().x, bounds.max().y, z),
        glm::vec3(bounds.max().x, bounds.max().y, z),
        glm::vec3(bounds.max().x, bounds.min().y, z)};
}

bool Door::isInOutline(const glm::vec3 &point) const {
    if (_outline.empty()) {
        return false;
    }
    const glm::vec3 local {glm::inverse(transform()) * glm::vec4(point, 1.0f)};
    const glm::vec3 &low = _outline[0];
    const glm::vec3 &high = _outline[2];
    if (local.x < low.x || local.x > high.x || local.y < low.y || local.y > high.y) {
        return false;
    }
    const auto area = spatialArea();
    return !area || area->get().isAtLevelOf(point, _position.z);
}

// Whether the door is open makes no difference. A creature outside the party
// is counted in the outline and clicks nothing.
void Door::updateOutlineOccupancy(const Creature &creature, bool announce) {
    if (!isInOutline(creature.position())) {
        _outlineOccupants.erase(creature.id());
        return;
    }
    if (_outlineOccupants.count(creature.id()) != 0) {
        return;
    }
    if (announce) {
        Party &party = _game.party();
        const bool leads = party.getLeader().get() == &creature;
        if (party.isMember(creature) && !leads) {
            return;
        }
        if (leads) {
            _game.queueClick(*this, creature, creature);
        }
    }
    _outlineOccupants.insert(creature.id());
}

bool Door::isSelectable() const {
    // A door already swinging open is on its way out of reach even though it is
    // not open yet, and offering it again would only re-run OnOpen.
    return !_static && !_open && !isOpening();
}

void Door::damage(
    int amount,
    const std::shared_ptr<Object> &damager) {
    if (isDead() || _plot) {
        return;
    }
    if (amount <= 0) {
        return;
    }

    setLastDamager(damager);
    uint32_t damagerId = getLastDamager();
    const int hitPointsBefore = currentHitPoints();
    if (amount == std::numeric_limits<int>::max()) {
        _currentHitPoints = isMinOneHP() ? 1 : 0;
    } else {
        int adjustedAmount = applyDamageToHitPoints(amount, hitPointsBefore);
        _game.floatingText().addDamage(
            *this, amount, adjustedAmount, damagerId);
    }

    _game.queueScriptEvent(*this, damager ? std::optional<std::reference_wrapper<const Object>>(*damager) : std::nullopt, Event(kDamagedEvent, {amount}, {}, {}, {}));

    if (!isDead()) {
        return;
    }

    // A door broken by damage becomes plot, which ends its being dead, and
    // opens unlocked.
    _plot = true;
    _lock.setLocked(false);
    if (damager) {
        open(*damager);
    } else {
        open();
    }
    onOpen(damagerId);
    // Breaking it ends whatever the attacking creature had queued.
    if (auto *attacker = damager ? dyn_cast<Creature>(damager.get()) : nullptr) {
        attacker->clearAllActions(true);
    }
}

void Door::open(std::optional<std::reference_wrapper<const Object>> opener) {
    // The front of a door is the side its local +Y axis points to.
    const glm::vec3 front {_orientation * glm::vec3(0.0f, 1.0f, 0.0f)};
    const bool inFront = opener && glm::dot(opener->get().position() - _position, front) > 0.0f;
    const DoorTransition opening = inFront ? DoorTransition::Opening1 : DoorTransition::Opening2;
    swingOpen(opening);
    if (auto linked = linkedDoor()) {
        linked->swingOpen(opening);
    }
}

void Door::close() {
    swingShut();
    if (auto linked = linkedDoor()) {
        linked->swingShut();
    }
}

void Door::shutAtOnce() {
    // A door whose type shows no model takes the destroyed state instead.
    if (!typeShowsModel()) {
        enterDestroyedState();
        return;
    }
    if (_state == DoorState::Closed && latestTransition() == DoorTransition::None) {
        return;
    }
    _state = DoorState::Closed;
    _open = false;
    enableStateWalkmeshes();
    if (!isClosing()) {
        beginTransition(DoorTransition::Closing);
    }
}

void Door::onClosed(uint32_t closerId) {
    _lastClosedBy = closerId;
    if (_onClosed.empty()) {
        return;
    }
    _game.scriptRunner().run(_onClosed, _id);
}

bool Door::isLinked() const {
    return _linkedToFlags == kLinkedToDoor || _linkedToFlags == kLinkedToWaypoint;
}

std::shared_ptr<Door> Door::linkedDoor() {
    if (!isLinked()) {
        return nullptr;
    }
    const auto module = _game.module();
    if (!_linkedToModule.empty() && !(module && boost::iequals(_linkedToModule, module->name()))) {
        return nullptr;
    }
    if (auto linked = _linkedDoor.resolve()) {
        return linked;
    }
    auto linked = std::dynamic_pointer_cast<Door>(
        spatialArea()->get().getTaggedObject(boost::to_lower_copy(_linkedTo)));
    _linkedDoor = linked;
    return linked;
}

void Door::swingOpen(DoorTransition opening) {
    if (!typeShowsModel()) {
        enterDestroyedState();
        return;
    }
    if (actionState() == transitionTarget(opening)) {
        // Already open, or swinging open, to that side. Restarting would
        // rewind the leaf and re-run whatever the caller does around the
        // transition. A door open to the other side swings over.
        return;
    }

    // A door that is swinging aside is still in the doorway: the closed
    // walkmesh stays enabled until the swing's "door" event, or its end.
    beginTransition(opening);
}

void Door::swingShut() {
    if (!typeShowsModel()) {
        enterDestroyedState();
        return;
    }
    // Already shut, or swinging or waiting to: closing again replays nothing.
    if (actionState() == DoorState::Closed) {
        return;
    }

    // The mirror image: a door that is swinging shut has not sealed the doorway
    // yet. Scripts routinely close a door behind somebody who is still walking
    // through it - K2 103PER closes TO102PER on the same beat that sends the
    // player through it, and DOR_PER03 takes 2.667 seconds to shut - so the
    // doorway stays passable until the swing's "door" event, or its end.
    beginTransition(DoorTransition::Closing);
}

// The swing comes from the loop shown and the last animation: a door opens
// with a swing only from its closed loop, and swings shut with closing1 only
// after opened1, so a door told to shut part way through a swing shuts with
// closing2.
//
// A swing given while another swing or a one-shot plays waits for it to end,
// in place of any swing waiting already; the door moves to where the latest
// swing leads at the door event or end of the one playing.
void Door::beginTransition(DoorTransition transition) {
    const int target = stateAnimation(transitionTarget(transition));
    const auto swingRow = stateLoopSwingRow(shownLoopAnimation(), _lastAnimation, target, true);
    if (_transition != DoorTransition::None || !_stateOneShot.empty()) {
        _queuedTransition = transition;
        _queuedSwingRow = swingRow;
        _stateLoop.clear();
        _stateLoopAnimation.reset();
        updateCameraPassage();
        return;
    }
    playSwing(transition, swingRow);
    updateCameraPassage();
}

void Door::playSwing(DoorTransition transition, std::optional<int> swingRow) {
    // _state is left alone. Everything that can obstruct or admit a creature
    // is read off it, so the door keeps the collision of the state it is
    // leaving until it moves to its target.
    _transition = transition;
    clearStateAnimation();
    _lastAnimation = swingRow ? *swingRow : stateAnimation(transitionTarget(transition));
    _transitionSwing = swingRow ? _services.game.animations.getNameById(static_cast<uint32_t>(*swingRow)) : std::string();

    if (swingRow) {
        playSwingSound(*swingRow);
    }
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    if (model && !_transitionSwing.empty()) {
        model->playAnimation(_transitionSwing);
    }
    if (isTransitionComplete()) {
        // No model, or no such animation on it: there is nothing to wait for,
        // so the door arrives immediately rather than being stranded in a
        // transition that can never complete.
        finishTransition();
    }
}

void Door::playQueuedSwing() {
    const DoorTransition queued = *_queuedTransition;
    const auto swingRow = _queuedSwingRow;
    _queuedTransition.reset();
    _queuedSwingRow.reset();
    playSwing(queued, swingRow);
}

void Door::moveToTransitionTarget() {
    const DoorState previous = _state;
    _state = actionState();
    _open = _state != DoorState::Closed;
    enableStateWalkmeshes();
    if (_state == previous) {
        return;
    }
    if (auto area = spatialArea()) {
        std::optional<std::reference_wrapper<const Door>> shutDoor;
        if (_state == DoorState::Closed) {
            shutDoor = *this;
        }
        area->get().budgeCreatures(_position, collisionBounds(), shutDoor);
    }
}

void Door::finishTransition() {
    moveToTransitionTarget();
    if (_queuedTransition) {
        playQueuedSwing();
        return;
    }
    applyRestingState();
}

void Door::onEventSignalled(const std::string &name) {
    if (_transition != DoorTransition::None && boost::iequals(name, "door")) {
        moveToTransitionTarget();
    }
}

void Door::update(float dt) {
    // A dead door runs no heartbeat.
    updateStampedHeartbeat(_onHeartbeat, !isDead());
    Object::update(dt);

    if (_transition != DoorTransition::None && isTransitionComplete()) {
        finishTransition();
    }
    updateStateAnimation();
}

void Door::setStateAnimation(int id) {
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    const int row = doorAnimationRow(id);
    if (!model || row < 0) {
        return;
    }
    auto &animations = _services.game.animations;
    const std::string clip = animations.getNameById(static_cast<uint32_t>(row));
    if (clip.empty() || !model->model().getAnimation(clip)) {
        return;
    }
    if (!animations.isLoopingById(static_cast<uint32_t>(row))) {
        if (_lastStateOneShot == id) {
            return;
        }
        _lastStateOneShot = id;
        _lastAnimation = id;
        _stateOneShot = clip;
        model->playAnimation(clip);
        return;
    }
    const int shown = shownLoopAnimation();
    if (id == shown) {
        return;
    }
    const int current = _lastAnimation;
    _lastAnimation = id;
    _lastStateOneShot.reset();
    _stateLoop = clip;
    _stateLoopAnimation = id;
    _stateOneShot.clear();
    if (auto swingRow = stateLoopSwingRow(shown, current, id, true)) {
        playSwingSound(*swingRow);
        const std::string swing = animations.getNameById(static_cast<uint32_t>(*swingRow));
        if (!swing.empty() && model->model().getAnimation(swing)) {
            _stateOneShot = swing;
            model->playAnimation(swing);
            return;
        }
    }
    model->playAnimation(clip, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

float Door::animationLength(int id) const {
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    const int row = doorAnimationRow(id);
    if (!model || row < 0) {
        return 0.0f;
    }
    auto clip = model->model().getAnimation(_services.game.animations.getNameById(static_cast<uint32_t>(row)));
    return clip ? clip->length() : 0.0f;
}

bool Door::playsAnimationOnce(int id) const {
    const int row = doorAnimationRow(id);
    return row >= 0 && _services.game.animations.isFireForgetById(static_cast<uint32_t>(row));
}

void Door::clearStateAnimation() {
    _stateLoop.clear();
    _stateLoopAnimation.reset();
    _stateOneShot.clear();
    _lastStateOneShot.reset();
}

int Door::stateAnimation(DoorState state) {
    static constexpr int kClosedAnimation = 10022;
    static constexpr int kOpened1Animation = 10050;
    static constexpr int kOpened2Animation = 10051;
    static constexpr int kDeadAnimation = 10072;
    switch (state) {
    case DoorState::Opened1:
        return kOpened1Animation;
    case DoorState::Opened2:
        return kOpened2Animation;
    case DoorState::Destroyed:
        return kDeadAnimation;
    case DoorState::Closed:
    default:
        return kClosedAnimation;
    }
}

// A swinging door already shows the loop it swings to.
int Door::shownLoopAnimation() const {
    return _stateLoopAnimation ? *_stateLoopAnimation : stateAnimation(actionState());
}

void Door::updateStateAnimation() {
    if (_stateOneShot.empty()) {
        return;
    }
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    const bool displaced = !model || model->activeAnimationName() != _stateOneShot;
    if (!displaced && !model->isAnimationFinished()) {
        return;
    }
    _stateOneShot.clear();
    // A swing waiting on the one-shot plays now.
    if (_queuedTransition) {
        playQueuedSwing();
        return;
    }
    if (displaced) {
        return;
    }
    // The finished clip no longer counts as the door's last animation: the
    // loop it returns to does.
    _lastAnimation = shownLoopAnimation();
    if (_stateLoop.empty()) {
        applyRestingPose();
        return;
    }
    model->playAnimation(_stateLoop, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

bool Door::isTransitionComplete() const {
    auto model = std::static_pointer_cast<ModelSceneNode>(_sceneNode);
    if (!model) {
        return true;
    }
    // Something other than this transition's swing owns the model - a
    // reversal, or a swing the door never had or does not play - so there is
    // nothing left to wait for.
    if (_transitionSwing.empty() || model->activeAnimationName() != _transitionSwing) {
        return true;
    }
    return model->isAnimationFinished();
}

DoorState Door::transitionTarget(DoorTransition transition) {
    switch (transition) {
    case DoorTransition::Opening1:
        return DoorState::Opened1;
    case DoorTransition::Opening2:
        return DoorState::Opened2;
    default:
        return DoorState::Closed;
    }
}

DoorState Door::actionState() const {
    const DoorTransition latest = latestTransition();
    return latest == DoorTransition::None ? _state : transitionTarget(latest);
}

std::optional<std::array<glm::vec3, 2>> Door::actionPoints(DoorState state) const {
    std::shared_ptr<WalkmeshSceneNode> node;
    switch (state) {
    case DoorState::Closed:
        node = _walkmeshClosed;
        break;
    case DoorState::Opened1:
        node = _walkmeshOpen1;
        break;
    case DoorState::Opened2:
        node = _walkmeshOpen2;
        break;
    default:
        return std::nullopt;
    }
    // Without a walkmesh the points lie at the door's own origin.
    std::array<glm::vec3, 2> points {_position, _position};
    if (!node) {
        return points;
    }
    const Walkmesh &walkmesh = node->walkmesh();
    for (size_t i = 0; i < points.size(); ++i) {
        // A point placed absolutely stands in for the relative one.
        const glm::vec3 &absolute = walkmesh.absoluteUsePositions[i];
        const glm::vec3 &local = absolute != glm::vec3(0.0f) ? absolute : walkmesh.relativeUsePositions[i];
        points[i] = glm::vec3(_transform * glm::vec4(local + walkmesh.position, 1.0f));
    }
    return points;
}

glm::vec3 Door::nearestActionPoint(const glm::vec3 &from, bool closed) const {
    const Area &area = spatialArea()->get();
    auto walkable = [&area](const glm::vec3 &point) {
        return area.isPositionWalkable(point);
    };
    auto distance2 = [&](const glm::vec3 &point) {
        const glm::vec3 offset {from - point};
        return glm::dot(offset, offset);
    };

    const DoorState state = closed ? DoorState::Closed : actionState();
    glm::vec3 best {_position};
    float bestDistance2 = std::numeric_limits<float>::max();
    if (auto points = actionPoints(state)) {
        const auto &[first, second] = *points;
        // The nearer point over walkable ground, else the other one; the
        // second point on a tie.
        const bool firstNearer = distance2(second) > distance2(first);
        const glm::vec3 &nearer = firstNearer ? first : second;
        const glm::vec3 &farther = firstNearer ? second : first;
        best = nearer;
        if (walkable(nearer)) {
            bestDistance2 = distance2(nearer);
        } else if (walkable(farther)) {
            best = farther;
            bestDistance2 = distance2(farther);
        }
    }
    if (state != DoorState::Closed) {
        const auto closedPoints = actionPoints(DoorState::Closed);
        for (const glm::vec3 &point : *closedPoints) {
            if (bestDistance2 > distance2(point) && walkable(point)) {
                return point;
            }
        }
    }
    return best;
}

void Door::onOpen(uint32_t triggererId) {
    _lastOpenedBy = triggererId;
    if (_onOpen.empty()) {
        return;
    }
    _game.scriptRunner().run(_onOpen, _id);
}

void Door::receiveClick(const std::shared_ptr<Object> &clicker, std::optional<int> transition) {
    _lastEnteredId = clicker ? clicker->id() : kObjectInvalid;
    if (isLinked()) {
        // A click on a linked door passes the party through it; the door
        // hears the click again with the transition's number.
        _game.module()->area()->passTransition(clicker, transition, _linkedToModule, _linkedTo,
                                               [this](const Creature &traveller, int id, uint32_t delay) {
                                                   _game.queueClick(*this, *this, traveller, id, delay);
                                               });
        return;
    }
    if (_onClick.empty()) {
        return;
    }
    _game.scriptRunner().run(
        _onClick,
        {{script::ArgKind::Caller, Variable::ofObject(_id)}});
}

void Door::onFailToOpen(uint32_t openerId, bool quiet) {
    _lastEnteredId = openerId;
    if (!_onFailToOpen.empty()) {
        _game.scriptRunner().run(
            _onFailToOpen,
            {{script::ArgKind::Caller, Variable::ofObject(_id)}});
    }
    if (!_lock.isLocked() || quiet) {
        return;
    }
    // A door with an order to open itself says nothing.
    for (const auto &action : actions()) {
        auto *opening = dyn_cast<OpenDoorAction>(action.get());
        if (opening && opening->door().get() == this) {
            return;
        }
    }
    // Otherwise the creature the player controls is told the door is locked.
    auto leader = _game.party().getLeader();
    if (leader && leader->id() == openerId) {
        presentLocked(_lock, kLockedSoundHeight);
    }
}

void Door::runConversationScript() {
    // Only a door whose conversation script is "default" takes the fallback
    // one, which stays its own; a door with none runs nothing.
    if (_onDialog == "default") {
        _onDialog = kFallbackConversationScript;
    }
    _game.scriptRunner().run(_onDialog, _id);
}

void Door::runDamagedScript() {
    if (_onDamaged.empty()) {
        return;
    }
    _game.scriptRunner().run(_onDamaged, _id);
}

void Door::enterDestroyedState() {
    _state = DoorState::Destroyed;
    applyRestingState();
}

void Door::playDestroyedSound() {
    playSwingSound(kDieSwingRow);
}

// Opening swings play the opened sound, closing swings the closed sound and
// the death swing the destroyed sound.
void Door::playSwingSound(int swingRow) {
    const std::string &resRef = swingRow == kDieSwingRow ? _destroyedSound : swingRow <= kOpening2SwingRow ? _openedSound : _closedSound;
    if (resRef.empty()) {
        return;
    }
    if (auto clip = _services.resource.audioClips.get(resRef)) {
        _services.audio.mixer.play(std::move(clip), audio::AudioType::Sound, kSingleShotPositionalSoundGroup, 1.0f, false,
                                   _position + glm::vec3 {0.0f, 0.0f, kSwingSoundHeight});
    }
}

void Door::receiveDamagedSignal(const std::shared_ptr<Object> &damager) {
    setLastDamager(damager);
    setLastHostileActor(damager ? damager->id() : script::kObjectInvalid);
    runDamagedScript();
}

void Door::receiveAttackEvent(uint32_t attackerId, std::optional<std::reference_wrapper<const AttackEventFields>> fields) {
    recordReceivedAttack(attackerId, fields ? fields->get().weaponAttackType : 0);
    if (!isRuntimeLive()) {
        return;
    }
    // The melee-attacked script runs whether or not the object is destroyed.
    _game.scriptRunner().run(_onMeleeAttacked, id());
    _trap.springOnStrike(*this, _faction, attackerId);
}

void Door::receiveDeathSignal(uint32_t killerId) {
    setLastKiller(killerId);
    _game.scriptRunner().run(_onDeath, {{script::ArgKind::Caller, Variable::ofObject(_id)}});
}

bool canBashDoor(const Door &door) {
    return door.isLocked() &&
           door.isSelectable() &&
           !door.isDead() &&
           !door.plotFlag();
}

graphics::AABB Door::collisionBounds() const {
    graphics::AABB bounds;
    for (const auto &node : {_walkmeshClosed, _walkmeshOpen1, _walkmeshOpen2}) {
        if (node) {
            node->growBounds(bounds);
        }
    }
    return bounds;
}

void Door::updateTransform() {
    Object::updateTransform();

    if (_walkmeshOpen1) {
        _walkmeshOpen1->setLocalTransform(_transform);
    }
    if (_walkmeshOpen2) {
        _walkmeshOpen2->setLocalTransform(_transform);
    }
    if (_walkmeshClosed) {
        _walkmeshClosed->setLocalTransform(_transform);
    }
}

void Door::applyDamageEffect(
    int amount,
    const std::shared_ptr<Object> &damager,
    std::optional<DamageReaction>) {
    if (amount == 0) {
        _game.floatingText().addDamage(*this, 0, 0, getLastDamager());
        _game.queueScriptEvent(*this, damager ? std::optional<std::reference_wrapper<const Object>>(*damager) : std::nullopt, Event(kDamagedEvent, {amount}, {}, {}, {}));
        return;
    }

    damage(amount, damager);
}

int Door::savingThrow(SavingThrow save) const {
    switch (save) {
    case SavingThrow::Fortitude:
        return _fort;
    case SavingThrow::Reflex:
        return _ref;
    case SavingThrow::Will:
        return _will;
    default:
        return 0;
    }
}

// Traps

// A door whose lock a mine blew swings open this long after the blast.
static constexpr uint32_t kMineOpenDelayMilliseconds = 1000;

void Door::triggerTrap(const std::shared_ptr<Creature> &caller, bool force) {
    if (caller) {
        _trap.spring(*this, _faction, *caller, force);
    }
}

void Door::armMine(int trapType, int detectDC, int disarmDC, int ownerDemolitionsSkill,
                   const std::shared_ptr<Trigger> &linkedMine,
                   const std::shared_ptr<Creature> &setter, int blastBonus, bool blast) {
    _trap.armMine(*this, trapType, detectDC, disarmDC, ownerDemolitionsSkill,
                  linkedMine, setter, blastBonus, blast);
}

// A blast that breaks the lock unlocks the door, which swings open a moment
// later. The blast's check is against the DC to open the lock. Either way the
// mine's setter becomes the door's latest entrant.
void Door::receiveMineSignal(const std::shared_ptr<Creature> &caller, const MineSignal &signal) {
    if (signal.opensDoor) {
        // The door counts as having opened itself.
        _lock.setLocked(false);
        open(*this);
        onOpen(id());
        return;
    }
    if (!signal.blast) {
        triggerTrap(caller, signal.force);
        return;
    }
    const auto blast = _trap.mineBlast(caller, signal.blastBonus, _lock.unlockDC(_game));
    if (!blast) {
        return;
    }
    if (blast->opens) {
        // The door opens a moment later; it is told at once that its setter unlocked it.
        MineSignal opening;
        opening.opensDoor = true;
        opening.queue(*this, *this, kMineOpenDelayMilliseconds);
        _lock.signalUnlocked(*this, blast->setter);
    }
    _trap.reportMineBlast(_game, *blast);
    if (blast->setter) {
        _lastEnteredId = blast->setter->id();
    }
}

// END Traps

} // namespace game

} // namespace reone
