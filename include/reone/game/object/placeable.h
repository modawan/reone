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

#include <functional>
#include <optional>

#include "reone/resource/format/gffreader.h"
#include "reone/scene/node/walkmesh.h"

#include "../object.h"

#include "lock.h"
#include "trap.h"

namespace reone {

namespace game {

struct AttackEventFields;
class Creature;
class Trigger;

class Placeable : public Object {
public:
    /** A portrait ID naming no portrait row: the portrait resref is used. */
    static constexpr uint16_t kNoPortraitId = 0xffff;

    Placeable(
        uint32_t id,
        std::string sceneName,
        Game &game,
        ServicesView &services) :
        Object(
            id,
            ObjectType::Placeable,
            std::move(sceneName),
            game,
            services) {
    }

    static bool classof(const Object *from) {
        return from->type() == ObjectType::Placeable;
    }

    std::string getOnSpellCastAt() const override { return _onSpellCastAt; }

    bool isPartyInteract() const { return _partyInteract; }

    void loadFromBlueprint(const std::string &resRef);
    void deserialize(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);

    void damage(
        int amount,
        const std::shared_ptr<Object> &damager) override;

    bool hasInventory() const { return _hasInventory; }
    void setHasInventory(bool hasInventory) { _hasInventory = hasInventory; }
    /** Whether the placeable is destroyed once its inventory is empty. */
    bool dieWhenEmpty() const { return _dieWhenEmpty; }
    /** Whether the placeable's look is searched for its contents (placeables.2da UseSearch). */
    bool useSearch() const { return _useSearch; }
    bool isSelectable() const override { return _usable != 0; }
    glm::vec3 getSelectablePosition() const override;
    /** Looks at the placeable aim at its appearance's height (placeables.2da CanSeeHeight). */
    float canSeeHeight() const override { return _canSeeHeight; }
    /** Whether the placeable can be used: its Useable byte is not 0. */
    bool isUsable() const { return _usable != 0; }
    void setUsable(bool usable) { _usable = usable ? 1 : 0; }
    void setOnUsedScript(std::string script) { _onUsed = std::move(script); }
    /** Appearances marked hostile in placeables.2da read as hostile objects. */
    bool isHostileAppearance() const { return _hostileAppearance; }
    void setHostileAppearance(bool hostile) { _hostileAppearance = hostile; }
    /** Destruction animation and pending deletion do not change the HP predicate. */
    bool isDead() const override { return !_plot && currentHitPoints() <= 0; }
    bool isLocked() const { return _lock.isLocked(); }
    /** Whether nothing can be done with the placeable by a script's object action: its Static byte is not 0. */
    bool isStatic() const { return _static != 0; }
    /** Whether the placeable shows its closed state. */
    bool isClosed() const;
    bool isNotBlastable() const { return _notBlastable; }

    /** The placeable's lock; its locked sound plays where the placeable stands. */
    Lock &lock() { return _lock; }
    const Lock &lock() const { return _lock; }
    std::optional<std::reference_wrapper<Lock>> findLock() override { return std::ref(_lock); }
    std::optional<std::reference_wrapper<const Lock>> findLock() const override { return std::cref(_lock); }

    /**
     * Shows animation \p id for a conversation: as a loop, or once and then
     * the default pose. A loop whose clip the model lacks shows the default
     * pose. A world-space cut clip plays with the model at the world origin.
     */
    void playDialogAnimation(int id, bool looping);
    /**
     * Shows \p animation, a clip of the stunt model a conversation gives the
     * placeable, for animation \p id at the stunt model's \p scale: as a loop,
     * or once and then the default pose. A world-space cut clip plays with
     * the model at the world origin. The placeable keeps the clip until
     * showStateAnimation drops it.
     */
    void playStuntAnimation(std::shared_ptr<graphics::Animation> animation, float scale, int id, bool looping);
    /**
     * The placeable takes animation \p animation as its state. When the model
     * has the state's loop and does not show it already, the swing from the
     * loop shown to it plays first (opening, closing, switching on or off,
     * dying; none into an animation loop), then the loop. A corpse bag keeps
     * its body's dead pose.
     */
    void setStateAnimation(int animation);
    /**
     * The length in seconds, at natural speed, of the clip animation \p id
     * shows on the placeable; 0 when the model lacks it.
     */
    float animationLength(int id) const;
    /** Animation \p id plays once on the placeable: a one-shot cut clip or row. */
    bool playsAnimationOnce(int id) const;
    /**
     * Shows the loop of the placeable's own animation state again, as a
     * conversation lets it go. A stunt clip it was given stops, and the model
     * returns to where the placeable stands, even when it lacks the loop.
     */
    void showStateAnimation();

    // Traps

    bool isTrapped() const { return _trap.isArmed(); }
    /** Whether the object counts among the area's traps; see Trap::countsAsAreaTrap(). */
    bool countsAsAreaTrap() const { return _trap.countsAsAreaTrap(); }
    /** The trap flag as it is kept; see Trap::trapFlag. */
    uint8_t trapFlag() const { return _trap.trapFlag(); }
    bool trapDisarmable() const { return _trap.isDisarmable(); }
    bool trapDetectable() const { return _trap.isDetectable(); }
    int ownerDemolitionsSkill() const { return _trap.ownerDemolitionsSkill(); }
    bool trapOneShot() const { return _trap.isOneShot(); }
    int trapBaseType() const { return _trap.type(); }
    const std::string &trapKeyTag() const { return _lock.keyName(); }
    int trapDetectDC() const { return _trap.detectDC(_game); }
    int trapDisarmDC() const { return _trap.disarmDC(_game); }
    const Trap &trap() const { return _trap; }
    std::optional<std::reference_wrapper<Trap>> findTrap() override { return std::ref(_trap); }
    std::optional<std::reference_wrapper<const Trap>> findTrap() const override { return std::cref(_trap); }
    TrapDetection &trapDetection() { return _trap.detection(); }
    const TrapDetection &trapDetection() const { return _trap.detection(); }
    /** Hostile when neither faction nor standing is shared with the creature. */
    bool isTrapHostileTo(const Creature &creature) const { return Trap::isHostileTo(*this, _faction, creature); }
    /** An armed trap goes off on the caller; forced firing skips the standing test. */
    void triggerTrap(const std::shared_ptr<Creature> &caller, bool force);
    /** Arm a set mine; the linked mine trigger marks the trap in the world (TSL). */
    void armMine(int trapType, int detectDC, int disarmDC, int ownerDemolitionsSkill,
                 const std::shared_ptr<Trigger> &linkedMine,
                 const std::shared_ptr<Creature> &setter, int blastBonus, bool blast);

    // END Traps

    int appearance() const { return _appearance; }
    /** The name of the placeable's appearance, shown for a placeable that has none of its own. */
    int appearanceNameStrRef() const { return _appearanceNameStrRef; }
    /**
     * Whether the placeable's light is on, 0 for one whose appearance has no
     * light colour in placeables.2da.
     */
    int lightState() const;
    /** Turns the light on or off, and shows it so; one whose appearance has no light is left as it is. */
    void setLightState(int state);
    Faction faction() const { return _faction; }
    void setFaction(Faction faction) { _faction = faction; }
    /** The placeable's own saving throw from its template; effects never change it. */
    int savingThrow(SavingThrow save) const;
    std::shared_ptr<scene::WalkmeshSceneNode> walkmesh() const { return _walkmesh; }
    /** Whether a creature steps right up to the placeable's use point to use it. */
    bool isPreciseUse() const { return _preciseUse; }
    /** The armour type, in lower case, the placeable's look sounds as when struck (placeableobjsnds.2da). */
    const std::string &soundArmorType() const { return _soundArmorType; }
    /**
     * The point a creature at from goes to in order to use the placeable: the
     * nearer of its walkmesh's two use points, the second one on a tie; the
     * placeable's own position when it has no walkmesh. A point at the world
     * origin is no point: the first gives way to the position, the second to
     * the first.
     */
    glm::vec3 nearestActionPoint(const glm::vec3 &from) const;
    /** The box around the walkmesh where it stands; empty at the origin without one. */
    graphics::AABB collisionBounds() const;

    /** The placeable takes its destroyed pose. */
    void enterDestroyedState();
    /** The sound of the placeable's destruction, as its death swing plays it. */
    void playDestroyedSound();
    /** A damaged signal reached the placeable: the damager is recorded and the damaged script runs. */
    void receiveDamagedSignal(const std::shared_ptr<Object> &damager);
    /** A death signal reached the placeable: the killer is recorded and the death script runs. */
    void receiveDeathSignal(uint32_t killerId);
    /**
     * An attack reached the placeable: it is recorded, the melee-attacked
     * script runs, and an armed trap goes off on an attacker close by.
     */
    void receiveAttackEvent(uint32_t attackerId, std::optional<std::reference_wrapper<const AttackEventFields>> fields);
    /** The conversation with the placeable ended: its script runs. */
    void runEndDialogScript();
    void update(float dt) override;

    void setLocked(bool locked) { _lock.setLocked(locked); }

    // Body bags

    int bodyBagRow() const { return _bodyBagId; }
    bool isBodyBag() const { return _isBodyBag; }
    bool isCorpse() const { return _isCorpse; }
    void setBodyBagVisible(bool visible) { _isBodyBagVisible = visible; }
    /** A bag not yet shown stays hidden while the area keeps a corpse that passes picks to it. */
    bool isBodyBagHidden() const;
    /** The fixed body bag fields for a placeables.2da appearance. */
    void loadBodyBag(int appearance);
    /**
     * The bag takes the items of its source and faces as it does. A corpse bag
     * neither dies when empty nor is plot; an empty one has no inventory.
     */
    void fillBodyBag(Object &source, bool corpse, std::optional<int> nameStrRef);
    /** A corpse bag takes over its creature's body and dead pose. */
    void adoptCorpseModel(std::shared_ptr<scene::ModelSceneNode> model);

    // END Body bags

    // Inventory

    /** A use has started opening the inventory and waits for it to swing open. */
    bool isInventoryOpenPending() const { return _inventoryOpenPending; }
    /**
     * A use starts opening the inventory: the placeable swings open and plays
     * its opened sound. Returns how long the use waits before the inventory
     * opens.
     */
    float beginOpeningInventory();
    /** The use that started the opening opens the inventory for the opener. */
    void completeOpeningInventory(Object &opener);
    /**
     * A use by a creature the player does not control opens nothing: the
     * opened sound plays and the pending opening is dropped.
     */
    void playOpenedSound();
    /**
     * The inventory of a closed placeable that has one opens on the
     * controlled creature's container screen, and its open script is
     * signalled with the opener. Anyone else, or anyone during a
     * conversation, is refused, and the placeable takes its close pose.
     */
    void openInventory(Object &opener);
    /**
     * An open inventory closes. Taking all moves every item to a closer the
     * player controls, the last first, each announced acquired by the one
     * then possessing it and passed to the closer, unless the closer
     * possesses it already: a counted item not at all, a stack it joined as
     * kept by the stack's possessor. In TSL each datapad taken is marked
     * shown, or, taken from the container that shows them and not shown
     * before, has its text shown, one after another. The closed script is
     * signalled with the closer and the placeable takes its close pose;
     * closing it empty destroys a placeable that dies when empty.
     */
    void closeInventory(Object &closer, bool takeAll);
    /**
     * The placeable receives an item: the item moves to it, or the part split
     * off it joins it in its place. An item that leaves its holder is
     * announced lost. Once received, it is announced acquired from the item's
     * possessor before the move when the placeable holds it as given; when it
     * joined a stack of the placeable's, that stack is announced kept.
     *
     * @param item the item given
     * @param split the part split off the item that the placeable receives instead, or none
     * @param lossFeedback whether the loss is told
     * @return the stack that holds what was received; none when nothing moved
     */
    std::shared_ptr<Item> receiveItem(const std::shared_ptr<Item> &item, const std::shared_ptr<Item> &split = nullptr, bool lossFeedback = true);

    // END Inventory

    // Scripts

    void onOpen(uint32_t triggererId);
    /** The placeable failed to open for the opener: its script for that runs. */
    void onFailToOpen(uint32_t openerId);
    /**
     * The object the placeable last saw come at it: one it failed to open
     * for, one that tried its lock or one that set off its trap. Kept until
     * the next such event.
     */
    uint32_t lastEnteredId() const { return _lastEnteredId; }
    /** Keep \p objectId as the object that last came at this one. */
    void setLastEnteredId(uint32_t objectId) { _lastEnteredId = objectId; }
    void onClosed(uint32_t closerId);
    void runOnUsed(std::shared_ptr<Object> usedBy);
    /**
     * The object that last used this placeable, which GetLastUsedBy reports
     * outside the OnUsed script too; kObjectInvalid before any use.
     */
    uint32_t lastUsedBy() const { return _lastUsedBy; }
    /**
     * The object that last added an item to or removed one from this
     * placeable's inventory, which GetLastDisturbed reports outside the
     * OnInvDisturbed script too; kObjectInvalid before any disturbance.
     */
    uint32_t lastDisturbed() const { return _lastDisturbed; }
    /**
     * The item and the kind of this placeable's last inventory disturbance,
     * which GetInventoryDisturbItem and GetInventoryDisturbType report outside
     * OnInvDisturbed too: the K1 Community Patch reads them from the Therangen
     * obelisk's OnClosed (k_pkor_therangen, korr_m37aa). kObjectInvalid and
     * Added (0) before any disturbance.
     */
    uint32_t lastDisturbItem() const { return _lastDisturbItem; }
    InventoryDisturbType lastDisturbType() const { return _lastDisturbType; }
    void runOnInvDisturbed(uint32_t triggerrer, InventoryDisturbType type, uint32_t item);
    void setOnInvDisturbed(std::string onInvDisturbed) { _onInvDisturbed = std::move(onInvDisturbed); }
    void setOnClosed(std::string onClosed) { _onClosed = std::move(onClosed); }
    void setOnDialog(std::string onDialog) { _onDialog = std::move(onDialog); }

    // END Scripts

    void applyDamageEffect(
        int amount,
        int dealt,
        const std::shared_ptr<Object> &damager,
        std::optional<DamageReaction> reaction) override;

private:
    friend class ModuleSnapshotBuilder;

    /** Count down to a set mine's blast at the lock. */
    void updateMineBlast(float dt);
    void updateHeartbeat();
    void acquireItemsFrom(Object &source);
    void updateBodyBagPresentation();
    void showLight();
    void updateOpenStateAnimation();
    /** The sound a swing of animations.2da row \p swingRow plays, if its row has one. */
    void playSwingSound(int swingRow);
    /**
     * Shows animation \p id as a loop. A corpse keeps its pose.
     *
     * @return whether the model has the clip and shows it
     */
    bool showAnimationLoop(int id);

    // Serializable
    resource::LocString _locName;
    Faction _faction {Faction::Invalid};
    Trap _trap {Trap::Carrier::Placeable};
    Lock _lock {LockDifficulty::None};
    /** The Useable byte as read; any value but 0 makes the placeable usable. */
    uint8_t _usable {0};
    bool _hostileAppearance {false};
    bool _preciseUse {false};
    /** The armour type of the appearance's sound type; a blank sound type sounds as the first. */
    std::string _soundArmorType;
    /** The sound the placeable plays when it opens; none for a blank sound type. */
    std::string _openedSound;
    /** The placeableobjsnds.2da row whose sounds the placeable's swings play; none for a blank sound type. */
    std::optional<int> _soundType;
    /** The Static byte as read; any value but 0 makes the placeable static, and only 1 makes it plot. */
    uint8_t _static {0};
    bool _notBlastable {false};
    bool _groundPile {false};
    uint32_t _appearance {0};
    /** Whether the placeable is drawn in its tint colour. */
    uint8_t _useTweakColor {0};
    /** The placeable's tint colour, a 0xBBGGRR value. */
    uint32_t _tweakColor {0};
    int _appearanceNameStrRef {-1};
    float _canSeeHeight {kEyeHeight};
    uint8_t _hardness {0};
    uint8_t _fort {0};
    uint8_t _will {0};
    uint8_t _ref {0};
    uint32_t _lastEnteredId {script::kObjectInvalid};
    uint32_t _lastUsedBy {script::kObjectInvalid};
    uint32_t _lastDisturbed {script::kObjectInvalid};
    uint32_t _lastDisturbItem {script::kObjectInvalid};
    InventoryDisturbType _lastDisturbType {InventoryDisturbType::Added};
    bool _hasInventory {false};
    bool _useSearch {false};
    bool _partyInteract {false};
    uint16_t _portraitId {kNoPortraitId};
    std::string _portrait;
    uint8_t _bodyBagId {0xFF};
    bool _dieWhenEmpty {false};
    uint8_t _lightState {1};
    resource::LocString _description;

    std::string _onClosed;
    std::string _onDamaged;
    std::string _onDeath;
    std::string _onInvDisturbed;
    std::string _onFailToOpen;
    std::string _onMeleeAttacked;
    std::string _onOpen;
    std::string _onSpellCastAt;
    std::string _onUsed;
    std::string _onDialog;
    std::string _onEndDialogue;

    /** The placeable's state clip (animations.2da), 10000 showing none. */
    int _animation {10000};
    bool _isBodyBag {false};
    bool _isBodyBagVisible {true};
    bool _isCorpse {false};

    // END Serializable

    int _animationState {0};
    bool _inventoryOpenPending {false};
    /** The loop that follows the one-shot running now. */
    std::string _openStateLoop;
    /** The animation whose loop the model shows; -1 while it shows none of its own. */
    int _shownAnimation {-1};
    /** The stunt model's clip a conversation gave the placeable, held while the model may play it. */
    std::shared_ptr<graphics::Animation> _stuntAnimation;
    std::shared_ptr<scene::WalkmeshSceneNode> _walkmesh;
    /** The placeable light its appearance carries, if any. */
    std::shared_ptr<scene::SceneNode> _light;

    // Scripts

    void runConversationScript() override;

    // END Scripts

    void runDamagedScript();

    /**
     * Reads a record: a save's, a template, or an area's entry with the
     * template it names read first.
     *
     * @param placedTemplate whether a template the record names is that of a placeable an area places
     */
    void deserializeRecord(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext,
        bool placedTemplate);
    /**
     * @param placedTemplate whether the record is the template of a placeable
     *        an area places, whose items are their templates alone
     */
    void deserializeAll(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext,
        bool placedTemplate);
    void loadAppearance();

    void updateTransform() override;
};

} // namespace game

} // namespace reone
