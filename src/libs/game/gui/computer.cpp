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

#include "reone/game/gui/computer.h"

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/d20/skills.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/camera.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr char kHumResRef[] = "computer_lp_04";
static constexpr float kHumGain = 30.0f / 127.0f;
static constexpr char kComputerSpikeTag[] = "k_computer_spike";
static constexpr char kRepairPartTag[] = "k_repair_part";
static constexpr float kStaticBandAlpha = 0.4f;
static constexpr char kComputerTypesResRef[] = "comptypes";
// The videoeffects.2da row of the security camera look without its label.
static constexpr int kUnlabelledSecurityCameraVideoEffect = 10;

void ComputerGUI::init() {
    Conversation::init();
    _cameraGUI.init();
}

// A camera shot takes the conversation's own input, its skip, as the panel
// does; the camera overlay sees the input first.
bool ComputerGUI::handle(const input::Event &event) {
    if (_presentation == Presentation::Camera) {
        return _cameraGUI.handle(event) || handleConversationInput(event);
    }
    return Conversation::handle(event);
}

void ComputerGUI::update(float dt) {
    Conversation::update(dt);
    if (_presentation == Presentation::Camera) {
        _cameraGUI.update(dt);
    }
}

void ComputerGUI::render() {
    if (_presentation == Presentation::Camera) {
        _cameraGUI.render();
    } else {
        Conversation::render();
    }
}

bool ComputerGUI::coversScreen() const {
    // The terminal keeps its background while the camera overlay shows the world.
    return _presentation == Presentation::Camera ? _cameraGUI.coversScreen() : Conversation::coversScreen();
}

void ComputerGUI::onStart() {
    applyPanelFrame();
    loadBackground(BackgroundType::Computer, _computerType);
    _presentation = Presentation::Hidden;
}

void ComputerGUI::onFinish() {
    _presentation = Presentation::Hidden;
    stopHum();
}

// An entry shot from a placed camera shows the camera's feed; any other shows
// the terminal, whatever camera an earlier entry left in place.
void ComputerGUI::onLoadEntry() {
    setPresentation(isPlacedCameraShot() ? Presentation::Camera : Presentation::Normal);
    if (_presentation == Presentation::Camera) {
        if (placesCameras()) {
            int cameraId = 0;
            getCamera(cameraId);
            aimPlacedCamera(cameraId);
        }
        _cameraGUI.clearSelection();
        const int effect = _currentEntry->camVidEffect;
        // TSL: a shot carrying -2, which shows no effect there, or the
        // security camera look without its label hides the return label.
        const bool returnless = effect == kKeepShotVideoEffect || effect == kUnlabelledSecurityCameraVideoEffect;
        _cameraGUI.setReturnLabelVisible(!(_game.isTSL() && returnless));
    }
}

bool ComputerGUI::placesCameras() const {
    auto module = _game.module();
    return module && !module->area()->getObjectsByType(ObjectType::Camera).empty();
}

// In place of a camera the area doesn't place, the dialog camera shows its
// unturned view from the world origin.
void ComputerGUI::aimPlacedCamera(int cameraId) {
    auto area = _game.module()->area();
    area->setStaticCamera(cameraId);
    const Camera *placed = area->getCamera(CameraType::Static);
    if (!placed || placed->cameraId() != cameraId) {
        showShotOnDialogCamera();
        area->getCamera<DialogCamera>(CameraType::Dialog)->takePlacedShot(glm::vec3(0.0f));
    }
}

// An area that places no camera leaves the view as it is.
bool ComputerGUI::takePlacedCameraView(int cameraId) {
    if (!placesCameras()) {
        return false;
    }
    Conversation::takePlacedCameraView(cameraId);
    aimPlacedCamera(cameraId);
    setPresentation(Presentation::Camera);
    _cameraGUI.clearSelection();
    _cameraGUI.setReturnLabelVisible(true);
    return true;
}

void ComputerGUI::onEntryEnded() {
    setPresentation(Presentation::Normal);
}

void ComputerGUI::setPresentation(Presentation presentation) {
    if (presentation == _presentation) {
        return;
    }
    _presentation = presentation;
    if (_presentation == Presentation::Camera) {
        stopHum();
    } else if (_presentation == Presentation::Normal) {
        playHum();
    }
}

void ComputerGUI::playHum() {
    stopHum();
    // The hum stays in the default group, 23, which no sound mode keeps.
    _hum = _services.audio.mixer.play(_humClip, AudioType::Sound, kDefaultSoundGroup, kHumGain, true);
}

void ComputerGUI::stopHum() {
    if (!_hum) {
        return;
    }
    _hum->stop();
    _hum.reset();
}

void ComputerGUI::preload(IGUI &gui) {
    GameGUI::preload(gui);
}

void ComputerGUI::onGUILoaded() {
    bindControls();
    _gui->setHilightFollowsKeyboard(true);
    configureMessage();
    configureReplies();
    configureSkillLabels();
    configureBands();
    _humClip = _services.resource.audioClips.get(kHumResRef);
}

// The message and the replies keep their layout's text colour: KotOR's
// lavender, TSL's pale olive.
void ComputerGUI::configureMessage() {
    // The message is a label: the pointer neither selects it nor gives the
    // list the keys.
    _controls.LB_MESSAGE->setItemsInteractive(false);
    _controls.LB_MESSAGE->setProtoMatchContent(true);
}

// The reply under the pointer or the keys lights up in KotOR's yellow, or in
// TSL in white.
void ComputerGUI::configureReplies() {
    _controls.LB_REPLIES->setProtoMatchContent(true);
    _controls.LB_REPLIES->protoItem().setHilightColor(isTSL() ? kColorWhite : _hilightColor);
    _controls.LB_REPLIES->setOnItemClick([this](auto &item) {
        int replyIdx = stoi(item);
        pickReply(replyIdx);
    });
}

void ComputerGUI::configureSkillLabels() {
    const auto &computerUse = *_services.game.skills.get(SkillType::ComputerUse);
    const auto &repair = *_services.game.skills.get(SkillType::Repair);
    _controls.LBL_COMP_SKILL->setTextMessage(computerUse.name);
    _controls.LBL_REP_SKILL->setTextMessage(repair.name);
    if (isTSL()) {
        return;
    }
    _controls.LBL_COMP_SKILL_ICON->setBorderFill(computerUse.icon);
    _controls.LBL_REP_SKILL_ICON->setBorderFill(repair.icon);
}

void ComputerGUI::configureBands() {
    if (isTSL()) {
        return;
    }
    for (const auto &band : {_controls.LBL_STATIC1, _controls.LBL_STATIC2, _controls.LBL_STATIC3, _controls.LBL_STATIC4}) {
        band->setBorderAlpha(kStaticBandAlpha);
    }
}

void ComputerGUI::applyPanelFrame() {
    if (isTSL()) {
        return;
    }
    // Without the table, or with no rows in it, the panel keeps its frame
    // and its type. A computer type without a row takes the first row.
    const auto types = _services.resource.twoDas.get(kComputerTypesResRef);
    if (!types || types->getRowCount() == 0) {
        return;
    }
    const int type = static_cast<int>(_dialog->computerType);
    _computerType = type < types->getRowCount() ? type : 0;
    _gui->rootControl().setBorderFill(types->getString(_computerType, "computerbackground"));
}

void ComputerGUI::refreshSkills() {
    const auto leader = _game.party().getLeader();
    int spikes = 0;
    int parts = 0;
    for (const auto &item : _game.party().sharedInventoryReceiver(leader)->items()) {
        if (item->tag() == kComputerSpikeTag) {
            spikes += item->stackSize();
        } else if (item->tag() == kRepairPartTag) {
            parts += item->stackSize();
        }
    }
    _controls.LBL_COMP_SKILL_VAL->setTextMessage(std::to_string(leader->getUnopposedSkillRank(SkillType::ComputerUse)));
    _controls.LBL_REP_SKILL_VAL->setTextMessage(std::to_string(leader->getUnopposedSkillRank(SkillType::Repair)));
    _controls.LBL_COMP_SPIKES_VAL->setTextMessage(std::to_string(spikes));
    _controls.LBL_REP_UNITS_VAL->setTextMessage(std::to_string(parts));
}

void ComputerGUI::setMessage(std::string message) {
    refreshSkills();

    // The message is one block of text, scrolled a line at a time.
    _controls.LB_MESSAGE->clearItems();
    _controls.LB_MESSAGE->addTextLinesAsItems(message);
    // The replies of the entry are listed when it ends.
    _controls.LB_REPLIES->clearItems();
    _controls.LB_REPLIES->setScrollBarDrawn(false);
}

void ComputerGUI::setReplyLines(std::vector<std::string> lines) {
    _controls.LB_REPLIES->clearItems();

    bool listed {false};
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].empty()) {
            continue;
        }
        ListBox::Item item;
        item.tag = std::to_string(i);
        item.text = lines[i];
        _controls.LB_REPLIES->addItem(std::move(item));
        listed = true;
    }
    // The bar is drawn only while replies are listed and overflow the list.
    _controls.LB_REPLIES->setScrollBarDrawn(listed && _controls.LB_REPLIES->isOverflowing());
    // The first reply is selected as the replies are listed, and replies the
    // player chooses from hold the keyboard.
    _controls.LB_REPLIES->setSelectedItemIndex(0);
    if (!autoPicksFirstReply()) {
        _gui->setActiveControl(*_controls.LB_REPLIES);
    }
    // The numbers are written when an entry's message is set and again when
    // its replies are listed, as the entry ends.
    refreshSkills();
}

std::shared_ptr<ListBox> ComputerGUI::replyList() const {
    return _controls.LB_REPLIES;
}

} // namespace game

} // namespace reone
