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

#include "reone/game/gui/galaxymap.h"

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/party.h"
#include "reone/game/script/runner.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/model.h"
#include "reone/script/types.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

static constexpr char kSceneGalaxy[] = "galaxymap.galaxy";
static constexpr char kScenePlanet[] = "galaxymap.planet";

static constexpr char kGalaxyModelResRef[] = "galaxy";
/** The galaxy model loops this animation. */
static constexpr char kGalaxyAnimation[] = "default";
static constexpr char kCameraHookNodeName[] = "camerahook";

/**
 * One-shot intro the preview model plays whenever it becomes the destination,
 * and the loop it turns in once the intro is over.
 */
static constexpr char kPreviewAnimation[] = "zoomin";
static constexpr char kPreviewTurnAnimation[] = "rotate";

static constexpr char kTravelScript[] = "k_sup_galaxymap";

/** "You are already at that location." */
static constexpr int kAlreadyAtLocationStrRef = 125629;

namespace {

/** Holds a flag raised for as long as the call it scopes is on the stack. */
class ScopedFlag : boost::noncopyable {
public:
    ScopedFlag(bool &flag) :
        _flag(flag) {
        _flag = true;
    }

    ~ScopedFlag() {
        _flag = false;
    }

private:
    bool &_flag;
};

} // namespace

GalaxyMap::GalaxyMap(Game &game, ServicesView &services) :
    GameGUI(game, services) {

    // The two titles author separate panels; K2 has no galaxymap.
    _resRef = game.isTSL() ? "galaxymap_p" : "galaxymap";
}

void GalaxyMap::onGUILoaded() {
    loadBackground(BackgroundType::GalaxyMap);
    _accept = findControl<gui::Button>("BTN_ACCEPT");
    _back = findControl<gui::Button>("BTN_BACK");
    _name = findControl<gui::Label>("LBL_PLANETNAME");
    _description = findControl<gui::Label>("LBL_DESC");
    _galaxyDisplay = findControl<gui::Label>("3D_PlanetDisplay");
    _planetDisplay = findControl<gui::Label>("3D_PlanetModel");
    // The displays author placeholder text that their views replace.
    if (_galaxyDisplay) {
        _galaxyDisplay->setTextMessage("");
    }

    if (_accept) {
        _accept->setOnClick([this]() { accept(); });
    }
    if (_back) {
        _back->setOnClick([this]() { close(); });
    }
    if (_planetDisplay) {
        _planetDisplay->setTextMessage("");
        _services.scene.graphs.reserve(kScenePlanet);
    }

    _planetary = _services.resource.twoDas.get("planetary");
    // Both displays stand in the GUI room. The planet preview keeps one room
    // for every planet it shows.
    if (_planetDisplay) {
        _planetRoom = gui::newGUIRoom(_services.scene.graphs.get(kScenePlanet), _services.resource.models);
    }
    // Neither the buttons nor the planets take the keyboard.
    followKeyboard(*_gui, {"BTN_BACK", "BTN_ACCEPT"});
    bindPlanetControls();
    setupGalaxyDisplay();
}

void GalaxyMap::bindPlanetControls() {
    if (!_planetary) {
        return;
    }
    // A planetary row that names no control, or names one this panel does not
    // author, simply has no destination on the map.
    for (int row = 0; row < _planetary->getRowCount(); ++row) {
        auto tag = _planetary->getString(row, "guitag");
        if (tag.empty()) {
            continue;
        }
        auto control = std::dynamic_pointer_cast<gui::Button>(_gui->findControl(tag));
        if (!control) {
            continue;
        }
        _planetControls.emplace(row, control);
        control->setTakesKeyboardOnHover(false);
        control->setOnClick([this, row]() { select(row); });
    }
}

void GalaxyMap::setupGalaxyDisplay() {
    if (!_galaxyDisplay) {
        return;
    }
    _services.scene.graphs.reserve(kSceneGalaxy);
    auto &sceneGraph = _services.scene.graphs.get(kSceneGalaxy);
    const auto &extent = _galaxyDisplay->extent();
    float aspect = extent.width / static_cast<float>(extent.height);
    // The panel's two displays are perspective views through the camerahook
    // of their own model, seeing as the other GUI views do.
    gui::SceneInitializer(sceneGraph)
        .aspect(aspect)
        .depth(gui::kGUIViewClipNear, gui::kGUIViewClipFar)
        .perspective(glm::radians(gui::kGUIViewAngle))
        // The galaxy is a continuous field the player is dropped straight into,
        // so it opens already populated rather than filling in over its
        // particles' lifetimes.
        .prewarmEmitters()
        .modelSupplier(std::bind(&GalaxyMap::getGalaxyModel, this, std::placeholders::_1))
        .cameraFromModelNode(kCameraHookNodeName)
        .room(gui::newGUIRoom(sceneGraph, _services.resource.models))
        .invoke();
    if (_galaxyModelNode) {
        _galaxyDisplay->setSceneName(kSceneGalaxy);
    }
}

std::shared_ptr<scene::ModelSceneNode> GalaxyMap::getGalaxyModel(scene::ISceneGraph &sceneGraph) {
    auto model = _services.resource.models.get(kGalaxyModelResRef);
    if (!model) {
        return nullptr;
    }
    _galaxyModelNode = sceneGraph.newModel(model, scene::ModelUsage::GUI);
    if (_galaxyModelNode) {
        _galaxyModelNode->playAnimation(kGalaxyAnimation, nullptr, scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop));
    }
    return _galaxyModelNode;
}

void GalaxyMap::prepare(int initialPlanet) {
    _accepting = false;
    _hoveredPlanet = -1;
    if (_popup) {
        _popup->hide();
    }
    if (_game.isTSL()) {
        // Only K2 checks the party against where it already is, so only K2
        // needs to remember that. The soft-selection itself works the same
        // either way.
        applyOpeningSelection(initialPlanet);
    } else {
        _game.party().galaxyMap().trySelectPlanet(initialPlanet);
    }
    selectFirstOpenPlanetIfNone();
    for (auto &[row, control] : _planetControls) {
        control->setVisible(_game.party().galaxyMap().available(row));
        control->setDisabled(!isSelectableOnMap(row));
    }
    refreshPresentation();
}

std::string GalaxyMap::planetModelResRef(int row) const {
    if (!_planetary || row < 0 || row >= _planetary->getRowCount()) {
        return "";
    }
    return _planetary->getString(row, "model");
}

void GalaxyMap::showPlanetPreview(scene::ModelSceneNode &node) {
    // The intro is a one-shot animation, so a preview that is already carrying
    // it has to be told to start over rather than merely asked to play again.
    // A preview without the intro turns at once.
    if (node.restartAnimation(kPreviewAnimation)) {
        _previewIntroPlaying = true;
        return;
    }
    if (node.model().getAnimation(kPreviewAnimation)) {
        node.playAnimation(kPreviewAnimation);
        _previewIntroPlaying = true;
    } else {
        _previewIntroPlaying = false;
        playPreviewTurn(node);
    }
}

void GalaxyMap::playPreviewTurn(scene::ModelSceneNode &node) {
    node.playAnimation(kPreviewTurnAnimation, nullptr, scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop));
}

void GalaxyMap::refreshPlanetModel(int row) {
    if (!_planetDisplay) {
        return;
    }

    auto resRef = planetModelResRef(row);
    if (_planetModelNode && resRef == _planetModelResRef) {
        showPlanetPreview(*_planetModelNode);
        return;
    }

    _planetModelNode.reset();
    _planetModelResRef.clear();
    _previewIntroPlaying = false;
    _planetDisplay->setSceneName("");
    if (resRef.empty()) {
        return;
    }

    auto &sceneGraph = _services.scene.graphs.get(kScenePlanet);
    auto cached = _planetModelNodes.find(resRef);
    if (cached != _planetModelNodes.end()) {
        _planetModelNode = cached->second;
    } else {
        auto model = _services.resource.models.get(resRef);
        if (!model) {
            return;
        }
        _planetModelNode = sceneGraph.newModel(model, scene::ModelUsage::GUI);
        _planetModelNodes.emplace(resRef, _planetModelNode);
    }
    _planetModelResRef = resRef;

    detachCameras(*_planetModelNode);

    const auto &extent = _planetDisplay->extent();
    float aspect = extent.width / static_cast<float>(extent.height);
    auto modelNode = _planetModelNode;
    gui::SceneInitializer(sceneGraph)
        .aspect(aspect)
        .depth(gui::kGUIViewClipNear, gui::kGUIViewClipFar)
        .perspective(glm::radians(gui::kGUIViewAngle))
        .modelSupplier([modelNode](scene::ISceneGraph &) { return modelNode; })
        .cameraFromModelNode(kCameraHookNodeName)
        .room(_planetRoom)
        .invoke();

    showPlanetPreview(*_planetModelNode);
    _planetDisplay->setSceneName(kScenePlanet);
}

void GalaxyMap::detachCameras(scene::ModelSceneNode &model) {
    // Initializing a scene parents its camera to the model's hook, so a preview
    // taken from the cache is still carrying the camera from the last time it
    // was shown. Left in place, revisiting a planet would hang another camera
    // off the same hook every time.
    auto hook = model.getNodeByName(kCameraHookNodeName);
    if (!hook) {
        return;
    }
    std::vector<scene::SceneNode *> cameras;
    for (auto *child : hook->children()) {
        if (child->type() == scene::SceneNodeType::Camera) {
            cameras.push_back(child);
        }
    }
    for (auto *camera : cameras) {
        hook->removeChild(*camera);
    }
}

void GalaxyMap::applyOpeningSelection(int initialPlanet) {
    auto &galaxyMap = _game.party().galaxyMap();
    // initialPlanet is the current physical planet for this opening, and that
    // is what the panel soft-selects every time. The persisted destination in
    // GlxyMapSelPnt is a separate thing: it survives cancelling and may name
    // somewhere the party has never been, so it does not decide what the map
    // highlights on opening.
    _locationAtOpen = initialPlanet;
    // Selecting is availability-only, and a row it rejects changes nothing:
    // the persisted destination stays selected. Content relies on that. K2
    // reaches Onderon before Dxun is on the map yet still names Dxun as the
    // current location, and the map is expected to keep showing Onderon
    // rather than go hunting for some other planet to highlight.
    galaxyMap.trySelectPlanet(initialPlanet);
}

// With nothing chosen, the map opens on the first planet on it that travel
// is open to, so Accept and the arrow keys have somewhere to start.
void GalaxyMap::selectFirstOpenPlanetIfNone() {
    auto &galaxyMap = _game.party().galaxyMap();
    if (galaxyMap.selectedPlanet() >= 0) {
        return;
    }
    for (int row = 0; row < galaxyMap.rowCount(); ++row) {
        if (galaxyMap.available(row) && galaxyMap.selectable(row) && galaxyMap.trySelectPlanet(row)) {
            return;
        }
    }
}

int GalaxyMap::adjacentDestination(int from, int step) const {
    const auto &galaxyMap = _game.party().galaxyMap();
    int rowCount = galaxyMap.rowCount();
    // With nothing chosen there is nowhere to step from.
    if (rowCount <= 0 || from < 0) {
        return from;
    }
    // The stops are the planets that can be picked on the map: on K2 every
    // planet on it, the ones travel is locked out of included; on K1 only
    // those travel is open to. The walk wraps around the ends.
    for (int offset = 1; offset <= rowCount; ++offset) {
        int row = ((from + step * offset) % rowCount + rowCount) % rowCount;
        if (isSelectableOnMap(row)) {
            return row;
        }
    }
    return from;
}

void GalaxyMap::selectAdjacentDestination(int step) {
    auto &galaxyMap = _game.party().galaxyMap();
    int row = adjacentDestination(galaxyMap.selectedPlanet(), step);
    if (row == galaxyMap.selectedPlanet() || !galaxyMap.trySelectPlanet(row)) {
        return;
    }
    refreshPresentation();
}

bool GalaxyMap::isSelectableOnMap(int row) const {
    const auto &galaxyMap = _game.party().galaxyMap();
    if (!galaxyMap.available(row)) {
        return false;
    }
    // Every planet on the K2 map can be picked, including the ones travel is
    // locked out of: picking one is how the player is told why. K1 authors no
    // reason to give, so there a planet it cannot travel to stays inert.
    return _game.isTSL() || galaxyMap.selectable(row);
}

void GalaxyMap::select(int row) {
    // A click on the chosen planet changes nothing, its preview included.
    auto &galaxyMap = _game.party().galaxyMap();
    if (row == galaxyMap.selectedPlanet() || !isSelectableOnMap(row) || !galaxyMap.trySelectPlanet(row)) {
        return;
    }
    refreshPresentation();
}

void GalaxyMap::refreshPresentation() {
    int row = _game.party().galaxyMap().selectedPlanet();

    if (_accept) {
        // Accept is live whenever pressing it has something to say. On K2 that
        // takes in a locked out planet and the party's own location, since the
        // message each of those gives is the whole point of pressing it.
        _accept->setDisabled(decideAccept().outcome == AcceptOutcome::Nothing);
    }
    updatePlanetControlPresentation();
    refreshPlanetModel(row);

    if (!_planetary || row < 0 || row >= _planetary->getRowCount()) {
        if (_name) {
            _name->setTextMessage("");
        }
        if (_description) {
            _description->setTextMessage("");
        }
        return;
    }
    int nameRef = _planetary->getInt(row, "name", -1);
    int descriptionRef = _planetary->getInt(row, "description", -1);
    if (_name) {
        _name->setTextMessage(nameRef >= 0 ? _services.resource.strings.getText(nameRef) : "");
    }
    if (_description) {
        _description->setTextMessage(descriptionRef >= 0 ? _services.resource.strings.getText(descriptionRef) : "");
    }
}

bool GalaxyMap::isTravelDestination(int row) const {
    const auto &galaxyMap = _game.party().galaxyMap();
    return _planetControls.count(row) > 0 && galaxyMap.available(row) && galaxyMap.selectable(row);
}

int GalaxyMap::lockedOutReason(int row) const {
    // K1 planetary.2da has no locked out column, so a row never carries one.
    if (!_planetary || row < 0 || row >= _planetary->getRowCount()) {
        return -1;
    }
    return _planetary->getInt(row, "lockedoutreason", -1);
}

void GalaxyMap::showMessage(int strRef) {
    if (strRef < 0) {
        return;
    }
    auto text = _services.resource.strings.getText(strRef);
    if (text.empty()) {
        return;
    }
    if (!_popup) {
        auto popup = std::make_unique<ConfirmPopup>(_game, _services);
        try {
            popup->init();
        } catch (const std::exception &e) {
            error("Galaxy map: unable to load the message popup: " + std::string(e.what()));
            return;
        }
        _popup = std::move(popup);
    }
    _popup->show(text);
}

void GalaxyMap::updatePlanetControlPresentation() {
    int selectedPlanet = _game.party().galaxyMap().selectedPlanet();
    // The chosen destination keeps the authored HILIGHT state the panel gives a
    // control under the cursor, so it stays visibly picked while the cursor
    // wanders over the other planets.
    for (auto &[row, control] : _planetControls) {
        control->setSelected(row == selectedPlanet || row == _hoveredPlanet);
    }
}

void GalaxyMap::onSelectionChanged(const std::string &control, bool selected) {
    GameGUI::onSelectionChanged(control, selected);

    auto hovered = std::find_if(_planetControls.begin(), _planetControls.end(), [&control](const auto &entry) {
        return entry.second->tag() == control;
    });
    if (hovered == _planetControls.end()) {
        return;
    }
    if (selected) {
        _hoveredPlanet = hovered->first;
    } else if (_hoveredPlanet == hovered->first) {
        _hoveredPlanet = -1;
    }
    updatePlanetControlPresentation();
}

bool GalaxyMap::handle(const input::Event &event) {
    if (_popup && _popup->isVisible()) {
        // The message sits over the map and takes every event until dismissed.
        if (event.type == input::EventType::KeyDown &&
            !event.key.repeat &&
            event.key.code == input::KeyCode::Escape) {
            _popup->hide();
            return true;
        }
        _popup->handle(event);
        return true;
    }
    if (event.type == input::EventType::KeyDown) {
        switch (event.key.code) {
        case input::KeyCode::Escape:
            if (!event.key.repeat) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
                close();
            }
            return true;
        // The arrows step through the planets, Left and Up back and Right and
        // Down on, each step sounding; a held arrow steps once.
        case input::KeyCode::Left:
        case input::KeyCode::Up:
            if (!event.key.repeat) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
                selectPreviousDestination();
            }
            return true;
        case input::KeyCode::Right:
        case input::KeyCode::Down:
            if (!event.key.repeat) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnEnter());
                selectNextDestination();
            }
            return true;
        // Return accepts the planet chosen, as Accept does.
        case input::KeyCode::Return:
        case input::KeyCode::KeypadEnter:
            if (!event.key.repeat) {
                _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
                accept();
            }
            return true;
        default:
            break;
        }
    }
    return GameGUI::handle(event);
}

void GalaxyMap::update(float dt) {
    GameGUI::update(dt);
    // Once the preview's intro is over, it turns.
    if (_previewIntroPlaying && _planetModelNode && _planetModelNode->isAnimationFinished()) {
        _previewIntroPlaying = false;
        playPreviewTurn(*_planetModelNode);
    }
    if (_popup && _popup->isVisible()) {
        _popup->update(dt);
    }
}

void GalaxyMap::render() {
    GameGUI::render();
    if (_popup && _popup->isVisible()) {
        _popup->render();
    }
}

void GalaxyMap::close() {
    // Leaving the map keeps whatever destination was picked: the selection is
    // party state, not something this panel owns until it is accepted.
    _game.openInGame();
    // The map goes with the sound of a panel going, however it is left.
    _services.game.guiSounds.play(_services.game.guiSounds.getPanelRemoved());
}

uint32_t GalaxyMap::travelScriptCaller() const {
    // K2 runs the travel script with an invalid caller; K1 runs it with none.
    return _game.isTSL() ? script::kObjectInvalid : 0;
}

void GalaxyMap::runTravelScript() {
    ScopedFlag running(_runningTravelScript);
    try {
        // K2 hands the travel script no caller of its own.
        _game.scriptRunner().run(kTravelScript, travelScriptCaller());
    } catch (const std::exception &e) {
        error(str(boost::format("Galaxy map: %s failed: %s") % kTravelScript % std::string(e.what())), LogChannel::Resources);
    }
}

GalaxyMap::AcceptDecision GalaxyMap::decideAccept() const {
    const auto &galaxyMap = _game.party().galaxyMap();
    int row = galaxyMap.selectedPlanet();

    if (!_game.isTSL()) {
        return {isTravelDestination(row) ? AcceptOutcome::Travel : AcceptOutcome::Nothing, -1};
    }
    if (row >= 0 && row == _locationAtOpen) {
        // The party is already there, so say so rather than travel.
        return {AcceptOutcome::Message, kAlreadyAtLocationStrRef};
    }
    if (!galaxyMap.available(row)) {
        return {AcceptOutcome::Nothing, -1};
    }
    if (!galaxyMap.selectable(row)) {
        // On the map, but travel there is locked out for a reason content gives.
        return {AcceptOutcome::Message, lockedOutReason(row)};
    }
    return {AcceptOutcome::Travel, -1};
}

void GalaxyMap::accept() {
    if (_accepting || _runningTravelScript) {
        return;
    }
    auto decision = decideAccept();
    if (decision.outcome == AcceptOutcome::Nothing) {
        return;
    }
    if (decision.outcome == AcceptOutcome::Message) {
        showMessage(decision.strRef);
        return;
    }

    _accepting = true;
    if (_game.isTSL()) {
        // K2 keeps the panel up until the travel script has been handed over.
        runTravelScript();
        close();
    } else {
        close();
        runTravelScript();
    }
}

} // namespace game

} // namespace reone
