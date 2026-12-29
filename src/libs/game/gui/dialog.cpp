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

#include "reone/game/gui/dialog.h"

#include <algorithm>
#include <cmath>

#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/animations.h"
#include "reone/game/animationutil.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/control/panel.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/models.h"
#include "reone/scene/types.h"
#include "reone/script/virtualmachine.h"
#include "reone/system/logutil.h"

using namespace reone::audio;

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

namespace game {

static const char kControlTagTopFrame[] = "TOP";
static const char kControlTagBottomFrame[] = "BOTTOM";
static const char kControlTagTopMessage[] = "TOPMESSAGE";
/** How far a participant of a conversation looks at the other of its pair. */
static constexpr float kDialogLookDistance = 10.0f;
/** A participant turning its body brings the other a degree inside its head arc. */
static constexpr float kHeadArcMarginDegrees = 1.0f;

// DLG participant animation ordinals occupy three namespaces, whatever the
// conversation's AnimatedCut and whether a stunt model drives the participant.
//
// Ordinals from kDialogAnimationBase index dialoganimations.2da and name a
// semantic dialogue animation. Ordinals in the cut bands name a cutscene clip
// on the target model: the band selects the clip name suffix and whether the
// clip loops, while the offset within the band selects the clip number. Any
// other ordinal is an animations.2da row. Only a looping or fire-and-forget
// dialog animation is played.
static constexpr int kDialogAnimationBase = 10000;
static constexpr int kPauseAnimationId = 10000;
// The speaker pair's poses: the listener listens and the speaker talks;
// injured, each its injured pose.
static constexpr int kListenAnimationId = 10030;
static constexpr int kTalkAnimationId = 10038;
static constexpr int kTalkInjuredAnimationId = 10154;
static constexpr int kListenInjuredAnimationId = 10155;

// The letterbox frames a picture this many times as wide as it is high,
// as wide as the screen.
static constexpr float kLetterboxAspect = 2.333333f;
// The conversation's text runs no wider than on a screen this many times as
// wide as it is high, of the same height.
static constexpr float kTextColumnAspect = 16.0f / 9.0f;
// The replies' panel is this many pixels high for text drawn at its
// authored size; it and its list grow as the text does.
static constexpr int kReplyPanelHeight = 100;
// The top panel ends this far above the top bar's bottom.
static constexpr int kTopPanelGap = 5;
// A letterbox bar slides into place over half a second, a step at most half
// a second's worth.
static constexpr float kLetterboxSlideRate = 2.0f;
static constexpr float kMaxLetterboxStep = 0.5f;
// Cut ordinals 1000-1327 play once and 1400-1727 loop. Each band names up to
// 128 clips; an ordinal in those ranges that names no clip plays the model's
// pause.
static constexpr int kFirstLoopingCutOrdinal = 1400;

/** The clip a cut ordinal plays on a creature: the clip it names, else the clip of the creature's pause row. */
static std::string getCutClipName(const std::string &name, const Creature &creature) {
    return name.empty() ? creature.getScriptAnimation(kPauseAnimationId).clip : name;
}

void DialogGUI::preload(IGUI &gui) {
    GameGUI::preload(gui);
    // Conversation bands and reply boxes are viewport-relative rather than
    // authored plate art. Their dialog-specific font scale follows the
    // uniform limiting axis without inheriting the global text multiplier.
    gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
    gui.setTextScale(_game.options().graphics.guiDialogTextScale);
}

void DialogGUI::onGUILoaded() {
    bindControls();
    _gui->setHilightFollowsKeyboard(true);
    configureMessage();
    configureReplies();
    loadFrames();
    loadTopMessage();
    // The message and the replies are placed for the screen's size, again
    // whenever the GUI is laid out again.
    _controls.LBL_MESSAGE->setOnLayoutRefreshed([this]() {
        configureMessage();
        configureReplies();
        configureTopMessage();
        // The top panel starts afresh for the new screen, showing its text
        // again while it is up, and the listed replies are fitted to their
        // list again. The letterbox's bars keep their places and sizes until
        // next set.
        resetTopPanel();
        repositionMessage();
        fitReplyList();
        if (_topPanelShown) {
            showTopPanel();
        }
        placeFrames();
    });

    _controls.LB_REPLIES->setOnItemClick([this](const std::string &item) {
        int replyIdx = stoi(item);
        pickReply(replyIdx);
    });
}

void DialogGUI::selectReplyForCapture(int index) {
    _controls.LB_REPLIES->setSelectedItemIndex(index);
}

// On a screen too wide for the picture to leave a bar, as at 21:9 and
// wider, there is none.
int DialogGUI::bandHeight() const {
    const auto &graphics = _game.options().graphics;
    return std::max(static_cast<int>(static_cast<float>(graphics.height - letterboxPictureHeight()) * 0.5f), 0);
}

int DialogGUI::letterboxPictureHeight() const {
    return static_cast<int>(static_cast<float>(_game.options().graphics.width) / kLetterboxAspect);
}

// The panel and its list are scaled as the conversation's text is, so they
// hold as many lines at any screen size as at the text's authored size.
float DialogGUI::panelScale() const {
    return std::max(replyColumnScale(), 1.0f);
}

int DialogGUI::replyPanelHeight() const {
    return static_cast<int>(static_cast<float>(kReplyPanelHeight) * panelScale());
}

int DialogGUI::messageLabelHeight() const {
    return _controls.LBL_MESSAGE->authoredExtent().height + replyPanelHeight() - kReplyPanelHeight;
}

// The text runs across the screen inside the safe margins, but on a screen
// wider than 16:9 only as wide as on a 16:9 screen as high, centred.
std::pair<int, int> DialogGUI::textColumn() const {
    const auto &graphics = _game.options().graphics;
    const int widest {static_cast<int>(static_cast<float>(graphics.height) * kTextColumnAspect)};
    const int width {std::max(std::min(graphics.width, widest) - 2 * kSafeMarginX, 0)};
    return {(graphics.width - width) / 2, width};
}

// The panel starts where the picture ends, a bar's height above the screen's
// bottom, unless the bar is lower than the panel: then the bottom bar is
// lifted to the panel's height over the picture's bottom, and the top bar
// stays where the picture puts it.
int DialogGUI::replyPanelTop() const {
    const int screenHeight {_game.options().graphics.height};
    return std::min(screenHeight - bandHeight(), screenHeight - replyPanelHeight());
}

// A long message grows the panel upward.
Control::Extent DialogGUI::replyPanel() const {
    const auto [left, width] = textColumn();
    return {left, replyPanelTop() - _panelGrowth, width, replyPanelHeight() + _panelGrowth};
}

Control::Extent DialogGUI::topPanel() const {
    const auto [left, width] = textColumn();
    return {left, kSafeMarginY, width, _topPanelHeight};
}

void DialogGUI::loadFrames() {
    addFrame(kControlTagTopFrame);
    addFrame(kControlTagBottomFrame);
    placeFrames();
}

void DialogGUI::addFrame(std::string tag) {
    auto frame = _gui->newControl(ControlType::Panel, tag);
    frame->setBorderFill("blackfill");

    _gui->addControlToFront(std::move(frame), IGUI::ControlCoordinates::Screen);
}

void DialogGUI::placeFrames() {
    // The top bar hangs from the screen's top; the bottom bar reaches from
    // its top to its bottom.
    _gui->findControl(kControlTagTopFrame)->setExtent({0, 0, _topBar.width, _topBar.position});
    _gui->findControl(kControlTagBottomFrame)->setExtent({0, _bottomBar.position, _bottomBar.width, _bottomBar.bottom - _bottomBar.position});
}

void DialogGUI::loadTopMessage() {
    _topMessage = std::shared_ptr<Control>(_gui->newControl(ControlType::Label, kControlTagTopMessage));
    _topMessage->setVisible(false);
    configureTopMessage();
    resetTopPanel();
    _gui->addControlToBack(_topMessage, IGUI::ControlCoordinates::Screen);
}

int DialogGUI::restingTopPanelHeight() const {
    return std::max(bandHeight() - kTopPanelGap - kSafeMarginY, 0);
}

void DialogGUI::resetTopPanel() {
    _topPanelHeight = restingTopPanelHeight();
    // A panel not yet loaded has no message to clear.
    if (_topMessage) {
        _topMessage->setTextMessage("");
    }
}

void DialogGUI::configureTopMessage() {
    Control::Text text(_controls.LBL_MESSAGE->text());
    text.text = _topMessage->text().text;
    text.align = Control::TextAlign::CenterBottom;
    _topMessage->setText(std::move(text));
    _topMessage->setScale(_controls.LBL_MESSAGE->scale());
}

void DialogGUI::startLetterbox() {
    const auto &graphics = _game.options().graphics;
    _topBar = {0, bandHeight(), 0, false, graphics.width};
    _bottomBar = {graphics.height, replyPanelTop(), graphics.height, false, graphics.width, graphics.height};
    placeFrames();
}

void DialogGUI::slideLetterbox(float dt) {
    const float step {std::min(dt, kMaxLetterboxStep)};
    // The part of a pixel left over is carried to the next update, so the
    // bars slide at the same pace at any frame rate.
    auto slide = [step](LetterboxBar &bar) {
        const float move = static_cast<float>(bar.target - bar.from) * kLetterboxSlideRate * step + bar.carry;
        const int pixels = static_cast<int>(move);
        bar.carry = move - static_cast<float>(pixels);
        bar.position += pixels;
    };
    // A bar stops at its place, however long the step.
    if (!_topBar.done) {
        if (_topBar.position < _topBar.target) {
            slide(_topBar);
            _topBar.position = std::min(_topBar.position, _topBar.target);
        } else {
            _topBar.position = _topBar.target;
            _topBar.done = true;
            // Replies listed while the bar slid bring the top panel up now.
            if (_topPanelShown) {
                showTopPanel();
            }
        }
    }
    if (!_bottomBar.done) {
        // The sliding bottom bar reaches down to the screen's bottom.
        _bottomBar.bottom = _game.options().graphics.height;
        if (_bottomBar.position > _bottomBar.target) {
            slide(_bottomBar);
            _bottomBar.position = std::max(_bottomBar.position, _bottomBar.target);
        } else {
            _bottomBar.position = _bottomBar.target;
            _bottomBar.done = true;
            showMessage(_message);
        }
    }
    placeFrames();
}

void DialogGUI::resetPanel() {
    const auto &graphics = _game.options().graphics;
    _panelGrowth = 0;
    _bottomBar.position = replyPanel().top;
    _bottomBar.width = graphics.width;
    _bottomBar.bottom = graphics.height;
    _controls.LBL_MESSAGE->setTextMessage("");
    repositionMessage();
}

void DialogGUI::showMessage(const std::string &message) {
    // The label, as wide as the panel, is as high as authored until the
    // message grows it.
    _controls.LBL_MESSAGE->setTextMessage(message);
    const int excess {_controls.LBL_MESSAGE->textBlockHeight(static_cast<int>(_controls.LBL_MESSAGE->textLines().size())) - messageLabelHeight()};
    if (excess > 0) {
        _panelGrowth = excess;
    }
    repositionMessage();
    // The bottom bar reaches up to the panel: at once when in place, else at
    // the end of its slide.
    const int panelTop {replyPanel().top};
    if (_bottomBar.done) {
        const auto &graphics = _game.options().graphics;
        _bottomBar.position = panelTop;
        _bottomBar.target = panelTop;
        _bottomBar.width = graphics.width;
        _bottomBar.bottom = graphics.height;
    } else if (panelTop < _bottomBar.target) {
        _bottomBar.target = panelTop;
    }
}

void DialogGUI::setTopPanelText(const std::string &text) {
    if (!_topBar.done) {
        return;
    }
    _topMessage->setTextMessage(text);
    const int textHeight {_topMessage->textBlockHeight(static_cast<int>(_topMessage->textLines().size()))};
    _topPanelHeight = std::max(textHeight, restingTopPanelHeight());
    // The top bar reaches the gap below the panel holding text, and never
    // ends above where the picture puts it.
    const int panelBar {textHeight > 0 ? kSafeMarginY + _topPanelHeight + kTopPanelGap : 0};
    _topBar.position = std::max(panelBar, bandHeight());
    _topBar.target = _topBar.position;
    _topBar.width = _game.options().graphics.width;
    repositionMessage();
}

void DialogGUI::configureMessage() {
    // The message is placed for the screen, not laid out: its frame keeps
    // its own size while its text follows the layout.
    _controls.LBL_MESSAGE->setPresentationScale(1.0f, _gui->scale());
    _controls.LBL_MESSAGE->setTextColor(replyColor());
}

void DialogGUI::configureReplies() {
    // The list is as high as authored, scaled as the panel is.
    _replyListHeight = static_cast<int>(static_cast<float>(_controls.LB_REPLIES->authoredExtent().height) * panelScale());
    // The list is placed for the screen, as the message is.
    _controls.LB_REPLIES->setPresentationScale(1.0f, _gui->scale());
    _controls.LB_REPLIES->setProtoMatchContent(true);
    _controls.LB_REPLIES->protoItem().setTextFont(_controls.LBL_MESSAGE->text().baseFont);
    _controls.LB_REPLIES->protoItem().setScale(_controls.LBL_MESSAGE->scale());
    _controls.LB_REPLIES->protoItem().setTextAlignment(Control::TextAlign::LeftCenter);
    _controls.LB_REPLIES->protoItem().setHilightColor(replyHilightColor());
    _controls.LB_REPLIES->protoItem().setTextColor(replyColor());
}

void DialogGUI::render() {
    const EntryFade &fade = entryFade();
    if (fade.alpha > 0.0f) {
        _game.renderScreenFill(fade.color, fade.alpha);
    }
    Conversation::render();
}

void DialogGUI::onStart() {
    // The letterbox shows with the conversation, without a fade, and slides
    // in again with the first entry, whose message waits for it; the panel
    // takes its place. The top panel is down and holds no text, and keeps
    // the height it last had in this module.
    resetEntryFade();
    const auto &graphics = _game.options().graphics;
    _letterboxShown = false;
    _message.clear();
    _topText.clear();
    _panelGrowth = 0;
    _topPanelShown = false;
    _topMessage->setVisible(false);
    _topBar = {0, 0, 0, true, graphics.width};
    _bottomBar = {0, 0, graphics.height, true, graphics.width, graphics.height};
    repositionMessage();
    placeFrames();

    _currentSpeaker = owner();
    endSpeakerPair();
    _previousAnimations.clear();
    _lastButOneAnimations.clear();
    _waitedParticipants.clear();
    loadStuntParticipants();

    _dialogCameraStale = true;
    auto camera = _game.module()->area()->getCamera<AnimatedCamera>(CameraType::Animated);
    camera->setModel(_cameraModel);
}

void DialogGUI::loadStuntParticipants() {
    if (!hasStuntPresentation()) {
        return;
    }

    _participantByTag.clear();

    for (auto &stunt : _dialog->stunts) {
        auto object = resolveParticipantObject(stunt.participant, ParticipantSite::Stunt);
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature && !std::dynamic_pointer_cast<Placeable>(object)) {
            warn("Dialog: participant creature or placeable not found by tag: " + stunt.participant, LogChannel::GameConversation);
            continue;
        }
        Participant participant;
        participant.object = object;

        std::shared_ptr<Model> model(_services.resource.models.get(stunt.stuntModel));
        if (!model) {
            warn("Dialog: stunt model not found: " + stunt.stuntModel, LogChannel::Resources);
            continue;
        }
        participant.model = model;

        // A participant of an animated cutscene stands where it is; each of
        // its clips authored in world space puts it at the world origin.
        if (creature && _dialog->isAnimatedCutscene()) {
            creature->setIsInConversation(true);
        }

        _participantByTag.insert(std::make_pair(stunt.participant, std::move(participant)));
    }
}

bool DialogGUI::hasStuntPresentation() const {
    return _dialog->isAnimatedCutscene() || !_dialog->stunts.empty();
}

std::shared_ptr<Creature> DialogGUI::resolveParticipantCreature(const std::string &participant) const {
    return std::dynamic_pointer_cast<Creature>(resolveParticipantObject(participant, ParticipantSite::Animation));
}

// Each entry and each list of replies first frees the pair before it from
// the objects their orientations are locked on.
void DialogGUI::dropPairOrientationLocks() {
    for (auto &reference : {_pairSpeaker, _pairListener}) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(reference.resolve())) {
            creature->dropOrientationLock();
        }
    }
}

void DialogGUI::onLoadEntry() {
    dropPairOrientationLocks();
    loadCurrentSpeaker();
    updateParticipantAnimations(*_currentEntry);
    // An animated camera shot leaves everyone as they are.
    if (!isAnimatedCameraShot()) {
        orientSpeakerPair(*_currentEntry);
    }
    updateCamera();
    repositionMessage();
    if (!_letterboxShown) {
        _letterboxShown = true;
        startLetterbox();
    }

    _controls.LB_REPLIES->setVisible(false);
}

void DialogGUI::loadCurrentSpeaker() {
    std::shared_ptr<Object> speaker = currentEntrySpeaker();

    // Make previous speaker stop talking, if any
    auto previousSpeaker = _currentSpeaker.resolve();
    if (previousSpeaker && previousSpeaker != speaker) {
        auto speakerCreature =
            std::dynamic_pointer_cast<Creature>(previousSpeaker);
        if (speakerCreature) {
            speakerCreature->stopTalking();
        }
    }
    _currentSpeaker = speaker;
    updateSpeakerPair(speaker);

    if (auto speakerCreature = std::dynamic_pointer_cast<Creature>(speaker)) {
        speakerCreature->startTalking(_lipAnimation);
    }
}

// The entry's listener: none, or the participant its tag names.
std::shared_ptr<Object> DialogGUI::resolveEntryListener() const {
    const std::string &listener = _currentEntry->listener;
    if (listener.empty()) {
        return nullptr;
    }
    return resolveParticipantObject(listener, ParticipantSite::Listener);
}

// The first entry's listener defaults to whoever started the conversation, or
// else the player. Later entries without a listener answer the previous speaker when the
// speaker changed, and otherwise that same partner.
void DialogGUI::updateSpeakerPair(const std::shared_ptr<Object> &speaker) {
    std::shared_ptr<Object> partner = _partner.resolve();
    if (!partner) {
        partner = _game.party().player();
    }
    auto listener = resolveEntryListener();
    auto previousSpeaker = _pairSpeaker.resolve();
    _previousPairListener = _pairListener;
    if (!_pairStarted) {
        _pairStarted = true;
        _pairListener = listener ? listener : partner;
    } else if (!listener) {
        _pairListener = previousSpeaker != speaker ? previousSpeaker : partner;
    } else {
        _pairListener = listener;
    }
    _previousPairSpeaker = _pairSpeaker;
    _pairSpeaker = speaker;
}

// The previous pair stop looking; then the listener turns to the speaker and
// the speaker to the listener. Camera angle 5 keeps the previous pair.
void DialogGUI::orientSpeakerPair(const Dialog::EntryReply &shot) {
    for (auto &reference : {_previousPairSpeaker, _previousPairListener}) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(reference.resolve())) {
            creature->lookAt(nullptr, 0.0f);
        }
    }
    if (keepsPreviousSpeakerPair(shot) && _previousPairSpeaker.resolve()) {
        _pairSpeaker = _previousPairSpeaker;
        _pairListener = _previousPairListener;
    }
    if (_dialog->isAnimatedCutscene()) {
        return;
    }
    auto speaker = _pairSpeaker.resolve();
    auto listener = _pairListener.resolve();
    if (!speaker || !listener) {
        return;
    }
    turnToward(*listener, speaker);
    turnToward(*speaker, listener);
}

// Within the head arc only the head turns; beyond it the body turns until
// the other is a degree past the arc, and the head does the rest. A creature
// whose head-follow is locked, or whose head cannot look, faces the other.
void DialogGUI::turnToward(Object &turner, const std::shared_ptr<Object> &other) {
    auto *creature = dyn_cast<Creature>(&turner);
    if (!creature || _game.isDialogOrientationLocked(turner.id()) || creature->walkSpeed() <= 0.0f) {
        return;
    }
    // A participant turned by the conversation drops its orientation lock
    // without turning toward the object it was locked on.
    creature->dropOrientationLock();
    bool head = false;
    float facing = turner.getFacing();
    if (!_game.isDialogHeadFollowLocked(turner.id())) {
        const glm::vec3 offset {other->position() - turner.position()};
        const glm::vec3 forward {-std::sin(facing), std::cos(facing), 0.0f};
        float angle = 0.0f;
        if (glm::length(offset) > 0.0f) {
            const float cosine = glm::clamp(glm::dot(glm::normalize(offset), forward), -1.0f, 1.0f);
            angle = glm::degrees(std::acos(cosine));
        }
        const float arc = creature->headTurnHorizontal();
        head = true;
        if (angle > arc) {
            float delta = glm::radians(angle - (arc + kHeadArcMarginDegrees));
            if (offset.x * forward.y - offset.y * forward.x > 0.0f) {
                delta = -delta;
            }
            facing += delta;
        }
    }
    if (head && creature->lookAt(other, kDialogLookDistance)) {
        turner.setFacing(facing);
    } else {
        turner.face(*other);
    }
}

// While the replies are listed the one who answers is the speaker and the
// entry's speaker the listener; nothing is posed until a reply is chosen. The
// first reply's shot takes the camera and sets the video effect. A sole reply
// taken when the entry ends, or an entry without replies, changes nothing.
void DialogGUI::passTurnToReplySpeaker() {
    dropPairOrientationLocks();
    _previousPairListener = _pairListener;
    _pairListener = _pairSpeaker;
    _previousPairSpeaker = _pairSpeaker;
    _pairSpeaker = replySpeaker();
    if (auto first = firstReply()) {
        orientSpeakerPair(first->get());
        takeCameraShot(first->get(), firstReplyCameraAngle());
        frameShot(first->get(), firstReplyCameraAngle());
        applyCinematicShotVideoEffect(first->get());
    }
}

// The player character answers while it is in the party, unless a script
// asked for the leader; otherwise the leader answers, or the player character
// when the party has none.
std::shared_ptr<Object> DialogGUI::replySpeaker() const {
    auto &party = _game.party();
    auto player = party.player();
    if (player && party.isMember(*player) && !_game.leaderAnswersInDialog()) {
        return player;
    }
    if (auto leader = party.getLeader()) {
        return leader;
    }
    return player;
}

bool DialogGUI::isSpeakerOrListener(const Object &object) const {
    return _pairSpeaker.resolve().get() == &object || _pairListener.resolve().get() == &object;
}

void DialogGUI::endSpeakerPair() {
    for (auto &reference : {_pairSpeaker, _pairListener}) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(reference.resolve())) {
            creature->lookAt(nullptr, 0.0f);
        }
    }
    _pairSpeaker.reset();
    _pairListener.reset();
    _previousPairSpeaker.reset();
    _previousPairListener.reset();
    _pairStarted = false;
}

// Ordinals 1000-1727 play on the dialog's camera model; any other entry
// frames its shot.
void DialogGUI::updateCamera() {
    if (!isAnimatedCameraShot()) {
        frameShot(*_currentEntry, entryCameraAngle());
        return;
    }
    _dialogCameraStale = true;
    auto camera = _game.module()->area()->getCamera<AnimatedCamera>(CameraType::Animated);
    // A shot without a field of view of its own keeps the view's.
    if (_currentEntry->camFieldOfView > 0.0f) {
        camera->setFieldOfView(_currentEntry->camFieldOfView);
    } else if (const Camera *view = _game.getActiveCamera(); view != camera) {
        camera->setFieldOfView(view->viewAngle());
    }
    camera->playAnimation(_currentEntry->cameraAnimation);
}

bool DialogGUI::takePlacedCameraView(int cameraId) {
    auto area = _game.module()->area();
    area->setStaticCamera(cameraId);
    const Camera *placed = area->getCamera(CameraType::Static);
    if (!placed || placed->cameraId() != cameraId) {
        return false;
    }
    area->getCamera<DialogCamera>(CameraType::Dialog)->takePlacedShot(placed->position());
    return Conversation::takePlacedCameraView(cameraId);
}

// The dialog camera starts afresh at the conversation's first shot and after
// each animated shot. Angle 5 keeps the view as it is, and a placed camera
// (angle 6) shows itself; any other angle frames the speaker pair.
void DialogGUI::frameShot(const Dialog::EntryReply &shot, int angle) {
    static constexpr int kSamePairAngle = 5;
    static constexpr int kPlacedAngle = 6;
    auto area = _game.module()->area();
    auto camera = area->getCamera<DialogCamera>(CameraType::Dialog);
    if (_dialogCameraStale) {
        camera->startConversation(_dialog->oldHitCheck);
        _dialogCameraStale = false;
    }
    if (angle == kSamePairAngle) {
        return;
    }
    if (angle == kPlacedAngle) {
        // A placed camera shows the shot at its own field of view. In place
        // of a placed camera the area lacks, the dialog camera looks straight
        // down from the world origin.
        area->setStaticCamera(shot.cameraId);
        Camera *placed = area->getCamera(CameraType::Static);
        if (placed && placed->cameraId() == shot.cameraId) {
            placed->setViewAngle(placed->fieldOfView());
            camera->takePlacedShot(placed->position());
        } else {
            showShotOnDialogCamera();
            camera->takePlacedShot(glm::vec3(0.0f));
        }
        return;
    }
    float pullBack = 0.0f;
    if (angle == DialogCamera::kFaceAngle) {
        pullBack = faceShotPullBack();
    } else {
        _faceShotPullBack = 0.0f;
    }
    camera->setShot(_pairSpeaker.resolve(), _pairListener.resolve(), {angle, shot.camHeightOffset, shot.tarHeightOffset, pullBack});
}

// The speaker's animation in the list (talk when the list names none) sets
// the pull-back when it is a dialog animation: its dialoganimations.2da row's,
// and in TSL a quarter metre more for a Gran. A pull-back once set holds for
// the face shots that follow until a shot sets none or another shot comes.
float DialogGUI::faceShotPullBack() {
    static constexpr int kTalkAnimation = 10038;
    static constexpr int kDialogAnimationBase = 10000;
    static constexpr float kNoPullBack = 0.001f;
    static constexpr int kGranAppearance = 565;
    static constexpr float kGranPullBack = 0.25f;
    auto speaker = _pairSpeaker.resolve();
    int ordinal = kTalkAnimation;
    for (const auto &[participant, animation] : _previousAnimations) {
        if (speaker && participantObject(participant) == speaker) {
            ordinal = animation;
            break;
        }
    }
    float pullBack = 0.0f;
    auto &animations = _services.game.animations;
    if (animations.isDialogAnimation(ordinal)) {
        if (auto row = animations.findDialogAnimation(ordinal - kDialogAnimationBase)) {
            pullBack = row->get().pullBack;
        }
        if (std::abs(pullBack) < kNoPullBack) {
            pullBack = 0.0f;
        }
        auto creature = std::dynamic_pointer_cast<Creature>(speaker);
        if (_game.isTSL() && creature && creature->appearance() == kGranAppearance) {
            pullBack += kGranPullBack;
        }
        if (pullBack == 0.0f) {
            _faceShotPullBack = 0.0f;
        }
    }
    if (_faceShotPullBack > 0.0f) {
        return _faceShotPullBack;
    }
    _faceShotPullBack = pullBack;
    return pullBack;
}

void DialogGUI::updateParticipantAnimations(const Dialog::EntryReply &node) {
    // Each authored animation is resolved on its own. The ordinal decides which
    // animation is meant, the participant decides which model plays it, and a
    // single list may drive stunt-bound participants, ordinary area creatures
    // and placeables side by side.
    //
    // Participants of the previous list that this one leaves out are released
    // first, and the previous speaker pair returns to its pause. A participant
    // keeping the previous list's animation, one that cannot play dialog
    // animations, or one given an ordinal that is no dialog animation is left
    // as it is. One given a new dialog pose stops looking and may look again;
    // a world-space cut clip it then plays suspends its head look. Last, the
    // listener and the speaker take their poses unless the list names them.
    std::map<std::string, int> animations;
    std::vector<std::shared_ptr<Object>> listed;
    _waitedParticipants.clear();
    for (auto &anim : node.animations) {
        _waitedParticipants.push_back(anim.participant);
        animations[anim.participant] = anim.animation;
        if (auto object = participantObject(anim.participant)) {
            listed.push_back(std::move(object));
        }
    }
    const auto named = participantObjects(_previousAnimations);
    std::vector<std::shared_ptr<Object>> dropped;
    for (const auto &object : named) {
        if (std::find(listed.begin(), listed.end(), object) == listed.end()) {
            dropped.push_back(object);
        }
    }
    releaseParticipants(dropped);
    returnPreviousPairToPause(named);
    for (auto &anim : node.animations) {
        auto previous = _previousAnimations.find(anim.participant);
        if (previous != _previousAnimations.end() && previous->second == anim.animation) {
            continue;
        }
        auto object = participantObject(anim.participant);
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (creature && !canPlayDialogAnimations(*creature)) {
            continue;
        }
        auto cut = decodeCutAnimation(anim.animation);
        if (!cut && !_services.game.animations.isDialogAnimation(anim.animation)) {
            continue;
        }
        // A new animation from the list releases a world-space one.
        if (object) {
            object->releaseCutsceneAnimation();
        }
        if (auto placeable = std::dynamic_pointer_cast<Placeable>(object)) {
            applyPlaceableAnimation(anim.participant, *placeable, anim.animation, cut);
            continue;
        }
        if (creature) {
            creature->setHeadLookSuspended(false);
            creature->lookAt(nullptr, 0.0f);
        }
        if (!cut) {
            applyDialogAnimation(anim.participant, anim.animation);
            continue;
        }
        // A world-space clip suspends the head look: a looping one once it
        // plays, a one-shot whether or not the model has it.
        const bool played = applyCutAnimation(anim.participant, *cut);
        if (cut->worldSpace && creature && (played || !cut->looping)) {
            creature->setHeadLookSuspended(true);
        }
    }
    poseSpeakerPair(listed);
    _lastButOneAnimations = std::move(_previousAnimations);
    _previousAnimations = std::move(animations);
}

std::vector<std::shared_ptr<Object>> DialogGUI::participantObjects(const std::map<std::string, int> &animations) const {
    std::vector<std::shared_ptr<Object>> objects;
    for (const auto &[participant, ordinal] : animations) {
        if (auto object = participantObject(participant)) {
            objects.push_back(std::move(object));
        }
    }
    return objects;
}

// The creature shows its pause at once: the one-shot it plays ends, and a
// model placed at the world origin goes back to where the creature stands.
static void showPauseAtOnce(Creature &creature) {
    if (creature.currentAnimationId() != kPauseAnimationId) {
        creature.abortFireForgetAnimation();
        creature.showDialogPause();
    }
}

// A released creature may look again and returns to its pause, unless it
// cannot play dialog animations; a released placeable shows its own state
// again.
void DialogGUI::releaseParticipants(const std::vector<std::shared_ptr<Object>> &participants) {
    for (const auto &object : participants) {
        if (auto placeable = std::dynamic_pointer_cast<Placeable>(object)) {
            placeable->releaseCutsceneAnimation();
            placeable->showStateAnimation();
            continue;
        }
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature || !canPlayDialogAnimations(*creature)) {
            continue;
        }
        creature->releaseCutsceneAnimation();
        creature->setHeadLookSuspended(false);
        creature->showDialogPause();
    }
}

// The previous listener, then the previous speaker, return to their pause,
// unless the previous list named them, whether or not the current one keeps
// them.
void DialogGUI::returnPreviousPairToPause(const std::vector<std::shared_ptr<Object>> &named) {
    for (auto &reference : {_previousPairListener, _previousPairSpeaker}) {
        auto object = reference.resolve();
        if (object && std::find(named.begin(), named.end(), object) == named.end()) {
            returnToPause(*object);
        }
    }
}

// A creature that can play dialog animations shows its pause; a placeable
// shows its default pose.
void DialogGUI::returnToPause(Object &object) const {
    if (auto *placeable = dyn_cast<Placeable>(&object)) {
        placeable->playDialogAnimation(kPauseAnimationId, true);
        return;
    }
    auto *creature = dyn_cast<Creature>(&object);
    if (creature && canPlayDialogAnimations(*creature)) {
        creature->showDialogPause();
    }
}

// A pair creature that can play dialog animations first ends its one-shot and
// shows its pause, unless it shows its pause already, then loops its pose
// over it.
void DialogGUI::poseSpeakerPair(const std::vector<std::shared_ptr<Object>> &listed) {
    const auto pose = [&listed, this](const std::shared_ptr<Object> &object, int id, int injuredId) {
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature || std::find(listed.begin(), listed.end(), object) != listed.end() ||
            !canPlayDialogAnimations(*creature)) {
            return;
        }
        if (creature->currentAnimationId() != kPauseAnimationId) {
            creature->abortFireForgetAnimation();
            creature->showDialogPause();
        }
        // A pose the conversation gives counts as a dialog animation.
        auto animation = creature->getScriptAnimation(creature->isInjured() ? injuredId : id);
        animation.source.dialog = true;
        creature->playScriptAnimation(animation, 1.0f);
    };
    pose(_pairListener.resolve(), kListenAnimationId, kListenInjuredAnimationId);
    pose(_pairSpeaker.resolve(), kTalkAnimationId, kTalkInjuredAnimationId);
}

// A placeable plays a cut clip as its band has it, and a dialog animation as
// its row has it: a loop, once, or a loop and then once.
void DialogGUI::applyPlaceableAnimation(const std::string &participant, Placeable &placeable, int ordinal, const std::optional<CutAnimation> &cut) {
    if (cut) {
        auto stunt = _participantByTag.find(participant);
        if (stunt != _participantByTag.end() && !cut->name.empty()) {
            const auto &model = *stunt->second.model;
            auto animation = model.getAnimation(cut->name);
            if (!animation) {
                warn("Dialog: stunt model has no animation: " + cut->name, LogChannel::GameConversation);
                return;
            }
            // The clip is the stunt model's own: its chain has a scale for it.
            const auto scale = model.animationScaleFor(*animation);
            placeable.playStuntAnimation(std::move(animation), scale, cut->id, cut->looping);
            return;
        }
        placeable.playDialogAnimation(ordinal, cut->looping);
        return;
    }
    bool looping = false;
    bool fireForget = false;
    if (ordinal < kDialogAnimationBase) {
        const auto row = static_cast<uint32_t>(ordinal);
        looping = _services.game.animations.isLoopingById(row);
        fireForget = _services.game.animations.isFireForgetById(row);
    } else if (auto row = _services.game.animations.findDialogAnimation(ordinal - kDialogAnimationBase)) {
        looping = row->get().looping;
        fireForget = row->get().fireForget;
    }
    if (looping) {
        placeable.playDialogAnimation(ordinal, true);
    }
    if (fireForget) {
        placeable.playDialogAnimation(ordinal, false);
    }
}

std::shared_ptr<Object> DialogGUI::participantObject(const std::string &participant) const {
    auto stunt = _participantByTag.find(participant);
    if (stunt != _participantByTag.end()) {
        return stunt->second.object.resolve();
    }
    return resolveParticipantObject(participant, ParticipantSite::Animation);
}

std::shared_ptr<Creature> DialogGUI::participantCreature(const std::string &participant) const {
    return std::dynamic_pointer_cast<Creature>(participantObject(participant));
}

bool DialogGUI::canPlayDialogAnimations(const Creature &creature) const {
    if (creature.isDebilitated() || creature.isDead()) {
        return false;
    }
    return !_game.party().isMember(creature) || creature.currentHitPoints() > 0;
}

bool DialogGUI::applyCutAnimation(const std::string &participant, const CutAnimation &cut) {
    auto maybeParticipant = _participantByTag.find(participant);
    if (maybeParticipant != _participantByTag.end()) {
        Participant &stunt = maybeParticipant->second;
        auto stuntCreature = std::dynamic_pointer_cast<Creature>(stunt.object.resolve());
        if (!stuntCreature) {
            return false;
        }
        const std::string name = getCutClipName(cut.name, *stuntCreature);
        auto animation = stunt.model->getAnimation(name);
        if (!animation) {
            warn("Dialog: stunt model has no animation: " + name, LogChannel::GameConversation);
            return false;
        }
        // The clip plays where the participant stands, or at the world origin
        // when its ID says so, whatever the conversation, and at the scale
        // the stunt model's own chain gives it.
        AnimationProperties properties;
        properties.flags = AnimationFlags::propagate | (cut.looping ? AnimationFlags::loop : 0);
        properties.scale = stunt.model->animationScaleFor(*animation);
        return stuntCreature->playExternalAnimation(animation, std::move(properties), AnimationSource {cut.id, true});
    }

    auto creature = resolveParticipantCreature(participant);
    if (!creature) {
        warn("Dialog: participant creature not found by tag: " + participant, LogChannel::GameConversation);
        return false;
    }
    auto node = creature->sceneNode();
    if (!node || node->type() != SceneNodeType::Model) {
        return false;
    }
    const std::string name = getCutClipName(cut.name, *creature);
    auto animation = std::static_pointer_cast<ModelSceneNode>(node)->model().getAnimation(name);
    if (!animation) {
        // A one-shot the model lacks still goes through the queue, for the
        // shortest time and showing nothing, and is placed by its ID.
        if (!cut.looping) {
            creature->showDialogPause();
            creature->abortFireForgetAnimation();
            creature->flushFireForgetQueue();
            creature->addFireForgetAnimation(name, false, AnimationSource {cut.id, true});
        }
        return false;
    }
    AnimationProperties properties;
    if (cut.looping) {
        properties.flags |= AnimationFlags::loop;
    }
    // A one-shot clip returns the creature to its pause when it ends; a
    // looping clip stays until another animation replaces it or the creature
    // is released from the conversation. A world-space clip
    // plays with the model at the world origin.
    if (!creature->playExternalAnimation(animation, std::move(properties), AnimationSource {cut.id, true})) {
        return false;
    }
    return true;
}

// A dialoganimations.2da ordinal plays the clip its ID names for the
// creature, as a script animation of that ID would; a lower one plays its
// animations.2da row. Either loops or plays once as its row says; a row that
// does both loops and then plays once over the loop.
void DialogGUI::applyDialogAnimation(const std::string &participant, int ordinal) {
    auto creature = resolveParticipantCreature(participant);
    if (!creature) {
        warn("Dialog: participant creature not found by tag: " + participant, LogChannel::GameConversation);
        return;
    }
    const AnimationSource source {ordinal, true};
    if (ordinal < kDialogAnimationBase) {
        const auto row = static_cast<uint32_t>(ordinal);
        const std::string clip = _services.game.animations.getNameById(row);
        if (_services.game.animations.isLoopingById(row)) {
            creature->playDialogAnimation(clip, true, source);
        }
        if (_services.game.animations.isFireForgetById(row)) {
            creature->playDialogAnimation(clip, false, source);
        }
        return;
    }
    const auto row = _services.game.animations.findDialogAnimation(ordinal - kDialogAnimationBase);
    if (!row) {
        return;
    }
    const std::string clip = creature->getScriptAnimation(ordinal).clip;
    if (row->get().looping) {
        // A looping dialog pose first shows the pause, and an overlay one
        // ends the one-shot the creature is playing, unless it shows its
        // pause.
        if (creature->currentAnimationId() != kPauseAnimationId) {
            if (row->get().overlay && row->get().dialog) {
                creature->abortFireForgetAnimation();
            }
            creature->showDialogPause();
        }
        creature->playDialogAnimation(clip, true, source);
    }
    if (row->get().fireForget) {
        creature->playDialogAnimation(clip, false, source);
    }
}

std::optional<DialogGUI::CutAnimation> DialogGUI::decodeCutAnimation(int ordinal) {
    if (!isDialogCutClip(ordinal)) {
        return std::nullopt;
    }
    CutAnimation cut;
    cut.id = ordinal;
    cut.name = cutClipName(ordinal);
    cut.looping = ordinal >= kFirstLoopingCutOrdinal;
    cut.worldSpace = isWorldSpaceCutClip(ordinal);
    return cut;
}

// The panel's controls keep their authored places in it, as wide as the
// panel. The replies' scroll bar runs down the list's authored side.
void DialogGUI::repositionMessage() {
    const auto panel = replyPanel();
    const auto &list = _controls.LB_REPLIES->authoredExtent();
    _controls.LB_REPLIES->setExtent({panel.left + list.left, panel.top + list.top, panel.width, _replyListHeight});
    if (auto scrollBar = _controls.LB_REPLIES->scrollBarOrNull()) {
        _controls.LB_REPLIES->placeScrollBar(static_cast<int>(std::lround(scrollBar->authoredExtent().width * replyColumnScale())));
    }

    const auto &label = _controls.LBL_MESSAGE->authoredExtent();
    _controls.LBL_MESSAGE->setTextAlignment(Control::TextAlign::CenterTop);
    _controls.LBL_MESSAGE->setExtent({panel.left + label.left, panel.top + label.top, panel.width, messageLabelHeight() + _panelGrowth});
    _topMessage->setExtent(topPanel());
}

void DialogGUI::onFinish() {
    // The last speaker and listener stop looking. The participants of the
    // list before the last one are released; those the last list animated
    // keep their animations and looks. Then the last pair returns to its
    // pause, the speaker first.
    auto speaker = _pairSpeaker.resolve();
    auto listener = _pairListener.resolve();
    endSpeakerPair();
    releaseParticipants(participantObjects(_lastButOneAnimations));
    for (const auto &object : {speaker, listener}) {
        if (object) {
            returnToPause(*object);
        }
    }
    _previousAnimations.clear();
    _lastButOneAnimations.clear();
    _waitedParticipants.clear();

    if (hasStuntPresentation()) {
        releaseStuntParticipants();
    }

    // Make current speaker stop talking, if any
    auto speakerCreature =
        std::dynamic_pointer_cast<Creature>(_currentSpeaker.resolve());
    if (speakerCreature) {
        speakerCreature->stopTalking();
    }
}

void DialogGUI::releaseStuntParticipants() {
    // The animated cutscene is over, and holds no one. Elsewhere each living
    // stunt creature shows its pause at once, whatever the last list left it
    // playing. A stunt placeable shows its own state again.
    for (auto &participant : _participantByTag) {
        auto object = participant.second.object.resolve();
        if (auto placeable = std::dynamic_pointer_cast<Placeable>(object)) {
            placeable->releaseCutsceneAnimation();
            placeable->showStateAnimation();
            continue;
        }
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature) continue;
        creature->releaseCutsceneAnimation();
        if (_dialog->isAnimatedCutscene()) {
            creature->resumeStateDrivenAnimation();
            creature->setIsInConversation(false);
        } else if (!creature->isDead()) {
            showPauseAtOnce(*creature);
        }
    }
    _participantByTag.clear();
}

void DialogGUI::onEntryEnded() {
    _controls.LB_REPLIES->setVisible(true);
    // An entry without replies ends as one whose sole reply is taken at once.
    const bool takenAtOnce {autoPicksFirstReply() || !firstReply()};
    if (!takenAtOnce) {
        // Replies the player chooses from hold the keyboard, the first
        // selected as they are listed.
        _gui->setActiveControl(*_controls.LB_REPLIES);
        passTurnToReplySpeaker();
    }
    // The listing of the replies resets the panel and empties the message,
    // so the bottom bar coming into place later shows none. A reply taken
    // at once leaves the top panel as it is. Listed replies bring the top
    // panel up over them with the entry's text, once the top bar is in
    // place.
    resetPanel();
    std::string text {std::move(_message)};
    _message.clear();
    if (takenAtOnce) {
        showMessage(_message);
        return;
    }
    _topText = std::move(text);
    _topPanelShown = true;
    showTopPanel();
}

void DialogGUI::showTopPanel() {
    if (!_topBar.done) {
        return;
    }
    setTopPanelText(_topText);
    _topMessage->setVisible(true);
}

// A chosen reply takes the top panel down, emptied and at its own height
// again. Outside an animated cutscene it animates its participants and poses
// the answering pair; in one it leaves the entry's participants animated and
// waited for.
void DialogGUI::onReplyPicked(const Dialog::EntryReply &reply) {
    if (_topPanelShown) {
        _topText.clear();
        setTopPanelText("");
        _topPanelShown = false;
        _topMessage->setVisible(false);
    }
    if (_dialog->isAnimatedCutscene()) {
        return;
    }
    updateParticipantAnimations(reply);
}

// A reply taken without a choice puts its participants and their animations
// in the first places of the list, as far as the list goes, without playing
// them: the next list is compared with these, and they are waited for.
void DialogGUI::onReplyTaken(const Dialog::EntryReply &reply) {
    const size_t count = std::min(reply.animations.size(), _waitedParticipants.size());
    std::map<std::string, int> animations;
    for (size_t i = 0; i < _waitedParticipants.size(); ++i) {
        if (i < count) {
            _waitedParticipants[i] = reply.animations[i].participant;
            animations[_waitedParticipants[i]] = reply.animations[i].animation;
        } else if (auto previous = _previousAnimations.find(_waitedParticipants[i]); previous != _previousAnimations.end()) {
            animations[_waitedParticipants[i]] = previous->second;
        }
    }
    _previousAnimations = std::move(animations);
}

// Only the creatures of the list count. KotOR waits while any of them plays a
// dialog animation. TSL waits until one of them has stopped, so a list that
// names no creature keeps it waiting.
bool DialogGUI::isDialogAnimationPlaying() const {
    const bool tsl = _game.isTSL();
    for (const auto &participant : _waitedParticipants) {
        auto creature = std::dynamic_pointer_cast<Creature>(participantObject(participant));
        if (!creature) {
            continue;
        }
        const bool animating = _services.game.animations.isDialogAnimation(creature->currentAnimationId());
        if (tsl && !animating) {
            return false;
        }
        if (!tsl && animating) {
            return true;
        }
    }
    return tsl;
}

// With subtitles off, the text shows only when no voice-over speaks the entry
// alone, and never in an animated cutscene. The replies of the entry are
// listed when it ends; those of the entry before are gone.
void DialogGUI::setMessage(std::string message) {
    if (_letterboxShown) {
        resetPanel();
    }
    const bool shown = _game.feedbackOptions().subtitles || (!_dialog->isAnimatedCutscene() && !_currentEntry->voiceOverOnly);
    if (!shown) {
        message.clear();
    }
    _controls.LB_REPLIES->clearItems();
    // The conversation's first message waits for the letterbox to slide in;
    // a later one shows at once.
    _message = std::move(message);
    if (!_letterboxShown) {
        _controls.LBL_MESSAGE->setTextMessage("");
        return;
    }
    showMessage(_message);
}

void DialogGUI::setReplyLines(std::vector<std::string> lines) {
    _controls.LB_REPLIES->clearItems();

    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].empty()) {
            continue;
        }
        ListBox::Item item;
        item.tag = std::to_string(i);
        item.text = lines[i];
        _controls.LB_REPLIES->addItem(std::move(item));
    }
    // The first reply is selected as the replies are listed.
    _controls.LB_REPLIES->setSelectedItemIndex(0);
    fitReplyList();
}

// The rows' room inside the list's frame is cut to whole one-line rows, a
// line and the padding each, unless the row font has no line height or the
// room holds less than one; the scroll bar is then drawn only while the
// replies need more room than the cut list has.
void DialogGUI::fitReplyList() {
    auto &list = *_controls.LB_REPLIES;
    const int unit {list.protoItem().textLineUnit()};
    const float pitch {static_cast<float>(unit) + static_cast<float>(list.padding()) * list.layoutScale()};
    if (unit > 0 && pitch > 0.0f) {
        const int frame {list.extent().height - list.getRowsArea().height};
        const int rows {_replyListHeight - frame};
        // Rounded up, the kept room is never less than the rows' added-up
        // pitches round to, nor more than the room.
        const float whole {std::floor(static_cast<float>(rows) / pitch) * pitch};
        const int kept {std::min(static_cast<int>(std::ceil(whole)), rows)};
        if (kept > 0) {
            _replyListHeight -= rows - kept;
        }
    }
    repositionMessage();
    list.setScrollBarDrawn(list.isOverflowing());
}

// The entry's text and the replies are KotOR's blue, the reply the pointer
// or the keys are on its yellow; in TSL, its text green and its highlight.
glm::vec3 DialogGUI::replyColor() const {
    return _game.isTSL() ? kTSLColorNewText : kK1ColorBlue;
}

glm::vec3 DialogGUI::replyHilightColor() const {
    return _game.isTSL() ? kTSLColorNewHighlight : kGUIColorHilight;
}

float DialogGUI::replyColumnScale() const {
    return _controls.LBL_MESSAGE->scale();
}

std::shared_ptr<ListBox> DialogGUI::replyList() const {
    return _controls.LB_REPLIES;
}

// The letterbox is drawn with the conversation, so its fade runs with it. The
// fade of a line that comes up in this update moves on before it is drawn, so
// one without a length is over at once.
void DialogGUI::update(float dt) {
    Conversation::update(dt);
    advanceEntryFade(dt);
    slideLetterbox(dt);

    // The dialog camera follows the pair of its shot once the first line is
    // spoken.
    if (!isWaitingToSpeak() && _game.cameraType() == CameraType::Dialog) {
        _game.module()->area()->getCamera<DialogCamera>(CameraType::Dialog)->followShot();
    }
}

} // namespace game

} // namespace reone
