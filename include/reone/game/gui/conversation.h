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

#include <array>
#include <deque>
#include <functional>
#include <map>

#include "reone/audio/source.h"
#include "reone/graphics/lipanimation.h"
#include "reone/graphics/model.h"
#include "reone/resource/dialog.h"
#include "reone/system/timer.h"

#include "../globalfade.h"
#include "../gui.h"
#include "../object.h"
#include "../runtimeref.h"
#include "../types.h"
#include "conversationautoskip.h"

namespace reone {

namespace gui {

class ListBox;

}

namespace game {

/**
 * \p speaker voices the first start entry of dialog \p resRef that names no
 * speaker, whose condition holds with the speaker as caller and that has no
 * replies, showing no text, then runs the entry's first script as the
 * speaker. False when no entry qualifies.
 */
bool speakOneLiner(Game &game, ServicesView &services, Object &speaker, const std::string &resRef);

class Conversation : public GameGUI {
    friend class TestConversation;

public:
    Conversation(Game &game, ServicesView &services) :
        GameGUI(game, services) {
    }

    /** Input waits until the first line is spoken. */
    bool handle(const input::Event &event) override;
    /**
     * The first line is spoken once conversations may speak; until then
     * nothing else goes on. The line a reply leads to waits while the game
     * is paused.
     */
    void update(float dt) override;
    /** Nothing is drawn until the first line is spoken. */
    void render() override;

    /**
     * Start \p dialog owned by \p owner. \p listener is the object that
     * started the conversation with the owner, when there is one. A
     * conversation that opens calls \p opening before its first entry shows,
     * and its first line waits until conversations may speak
     * (Game::passDialogGate); one that starts on a one-liner barks it without
     * opening, and one with no active start entry ends without opening.
     */
    void start(const std::shared_ptr<resource::Dialog> &dialog, const std::shared_ptr<Object> &owner,
               GlobalFade::DialogTicket admission = {},
               const std::shared_ptr<Object> &listener = nullptr,
               const std::function<void()> &opening = {});
    void cleanupForModuleTransition();

    /** True from start() until the conversation has finished or been cleaned up. */
    bool isRunning() const { return _dialog && _fadeDialog; }

    /**
     * Whether the conversation has started and waits to speak its first line
     * (Game::passDialogGate). Until it does, play keeps its view, its HUD and
     * its keys.
     */
    bool isWaitingToSpeak() const { return _unspokenStartEntry.has_value(); }
    /** Whether one of the conversation's controls is under the pointer. */
    bool pointsAtControl() const { return _gui && _gui->hoveredControl().has_value(); }
    /**
     * Whether the conversation's camera has taken the view: with its first
     * line, or, for a computer conversation, with its first placed camera.
     * It keeps it, even when free look takes the view away, until the
     * conversation ends.
     */
    bool hasTakenView() const { return _viewTaken; }
    /** Whether the conversation's camera shows the scene: it has taken the view and free look has not taken it away. */
    bool showsOwnView() const { return _viewTaken && !_viewLost; }
    /**
     * Free look takes the view from the conversation's camera. Later shots
     * show nothing and set no video effect, until an animated shot takes the
     * view back.
     */
    void loseViewToFreeLook() { _viewLost = true; }
    /**
     * The mic range of the placed camera the shot of the line being spoken,
     * or of the replies listed, takes as its own, when the area has that
     * camera: the conversation is heard that far ahead of the view, free
     * look's too. None otherwise.
     */
    std::optional<float> placedCameraMicRange() const;

    CameraType getCamera(int &cameraId) const;

    /**
     * A script shows placed camera \p cameraId until the next entry or reply
     * takes its own shot; the entry under way keeps it over its own shot. A
     * computer conversation shows the camera's feed in the security-camera
     * look, and a cinematic one only a camera its area places.
     */
    void showPlacedCamera(int cameraId);

    void pause();

    void resume();

    /** The owner breaking off ends the conversation; any other participant leaves it. */
    void stopParticipant(const Object &object);

    void setAutoSkip(ConversationAutoSkip *skip) { _autoSkip = skip; }

    /** The conversation's dialog is an animated cutscene. */
    bool isAnimatedCutscene() const { return _dialog && _dialog->isAnimatedCutscene(); }

    /**
     * The time a line of \p text takes to speak, in seconds: a second, and a
     * little more for each character.
     */
    static float spokenLineSeconds(const std::string &text);

protected:
    /** The video effect values a shot can carry besides a videoeffects.2da row. */
    static constexpr int kNoShotVideoEffect = -1;
    static constexpr int kKeepShotVideoEffect = -2;

    std::shared_ptr<Object> owner() const { return _owner.resolve(); }
    /** Where a participant's name is read, which decides the names that stand for someone. */
    enum class ParticipantSite {
        /** An entry's speaker: OWNER, and in KotOR PLAYER, whatever their case. */
        Speaker,
        /** An entry's or a reply's listener: OWNER and PLAYER, whatever their case, in both games. */
        Listener,
        /** An animation's participant: PLAYER, OWNER, NPC1 and NPC2, as written. */
        Animation,
        /** A stunt's participant: PLAYER, and OWNER or nothing, as written. */
        Stunt
    };
    /**
     * The object a participant name names at \p site: one the site's names
     * stand for (the owner, the player, the party's second or third member),
     * or else the object with the tag nearest the owner, the owner itself
     * first, dead or alive. Tags match whatever their case.
     */
    std::shared_ptr<Object> resolveParticipantObject(const std::string &participant, ParticipantSite site) const;
    /** The current entry's speaker: the participant its speaker tag names, or else the owner. */
    std::shared_ptr<Object> currentEntrySpeaker() const;
    std::shared_ptr<resource::Dialog> _dialog;
    RuntimeObjectRef<Object> _owner;
    /** The object that started the conversation with the owner. */
    RuntimeObjectRef<Object> _partner;
    std::shared_ptr<graphics::Model> _cameraModel;
    std::shared_ptr<graphics::LipAnimation> _lipAnimation;
    const resource::Dialog::EntryReply *_currentEntry {nullptr};
    bool _entryEnded {false};
    bool _paused {false};

    virtual void loadEntry(int index, bool start = false);

    /** The current entry's shot is an animation of the conversation's camera model; a computer conversation has none. */
    bool isAnimatedCameraShot() const;
    /** The current entry's shot is a placed camera's. */
    bool isPlacedCameraShot() const;
    /** The camera angle of the current entry's shot: its own, or the one the conversation gave it. */
    int entryCameraAngle() const { return _entryCameraAngle; }
    /** The camera angle of the first listed reply's shot: its own, or the one the conversation gave it. */
    int firstReplyCameraAngle() const { return _firstReplyCameraAngle; }
    /**
     * The view takes the camera of \p shot at \p angle: a placed camera
     * (angle 6) shows the shot's camera, angle 5 keeps the view of a cinematic
     * conversation as it is, and any other angle is a dialog camera shot.
     * After an animated shot the dialog camera takes the view first. A
     * computer conversation takes only placed cameras, and its first one
     * takes the view.
     */
    void takeCameraShot(const resource::Dialog::EntryReply &shot, int angle);
    /** The dialog camera shows the shot, as for a placed camera the area lacks. */
    void showShotOnDialogCamera() { _shotCamera = CameraType::Dialog; }
    /**
     * The view takes placed camera \p cameraId at a script's request.
     *
     * @return false when there is no such camera to show
     */
    virtual bool takePlacedCameraView(int cameraId);
    /** The camera shot of \p shot, an entry or a reply, keeps the previous speaker pair. */
    static bool keepsPreviousSpeakerPair(const resource::Dialog::EntryReply &shot);
    /** Set or clear the video effect for the cinematic camera shot of \p shot, an entry or a reply. */
    void applyCinematicShotVideoEffect(const resource::Dialog::EntryReply &shot);

    /** The current entry's sole reply is taken when the entry ends, rather than its replies listed. */
    bool autoPicksFirstReply() const { return _autoPickFirstReply; }
    /** The first of the current entry's replies, if it has any. */
    std::optional<std::reference_wrapper<const resource::Dialog::EntryReply>> firstReply() const;

    void pickReply(int index);

    // Complete the active entry's presentation using the same path as expiry.
    void endCurrentEntry();
    /**
     * Asks to skip the shown entry, paused or not. The next update that runs
     * the conversation honours it, if the entry can be skipped then.
     */
    void requestSkip();
    /**
     * Whether a press asks for a skip: while the entry shows, and while a
     * reply taken without a choice holds the next entry back.
     */
    bool acceptsSkip() const;
    /** Whether what is shown, a line or the replies listed, came up too recently for a press meant for it. */
    bool isTooSoon() const;
    /** As the replies are listed, selects the row under the pointer, if any. */
    void selectReplyUnderPointer();

    /**
     * The conversation's own input: a left button press or Return or keypad
     * Enter asks to skip the shown entry. With the replies listed, Return or
     * keypad Enter chooses the selected reply, a number key the reply of its
     * number, and the up and down arrows move the selection. A left press
     * does nothing for a moment after a line comes up or replies are listed,
     * nor does Return or keypad Enter after replies are listed.
     * A left press and the reply keys do nothing once play has the keys back.
     *
     * @return whether \p event was used up
     */
    bool handleConversationInput(const input::Event &event);
    /** The list the replies are listed in; none in a presentation without one. */
    virtual std::shared_ptr<gui::ListBox> replyList() const;

    /** One line per reply, in reply order; an empty line stands for a reply that is not listed. */
    virtual void setReplyLines(std::vector<std::string> lines) = 0;

    /**
     * How a one-liner presents its entry, alongside setMessage/setReplyLines:
     * barked by \p speaker, or with no speaker, near it unless \p ignoresDistance.
     */
    virtual void setBarkText(std::string text, float duration, uint32_t speaker, bool ignoresDistance);

    virtual void onStart();
    virtual void onFinish();
    virtual void onLoadEntry();
    virtual void onEntryEnded();
    /** The player chose \p reply from the listed replies; called before the reply's scripts run. */
    virtual void onReplyPicked(const resource::Dialog::EntryReply &reply);
    /** A reply was taken without a choice, as the entry ended; called before the reply's scripts run. */
    virtual void onReplyTaken(const resource::Dialog::EntryReply &reply);
    /** Whether a participant of the list waited for still shows a dialog animation. */
    virtual bool isDialogAnimationPlaying() const;

    /**
     * The dialogue letterbox's fade: a colour over the whole screen, which an
     * entry sets and the arrival of its replies clears. It runs only while
     * the letterbox is drawn.
     */
    struct EntryFade {
        glm::vec3 color {0.0f};
        float alpha {0.0f};
        float delay {0.0f};
        float length {0.0f};
        /** Seconds since the fade was set, counted from a tenth of a second; 0 without a fade. */
        float clock {0.0f};
        /** The fade goes from the colour to clear, rather than from clear to the colour. */
        bool fromColor {false};
    };

    const EntryFade &entryFade() const { return _entryFade; }
    /** Runs the letterbox fade on by \p dt seconds, as the letterbox is drawn. */
    void advanceEntryFade(float dt);
    /** Clears the letterbox fade. */
    void resetEntryFade();

private:
    std::shared_ptr<audio::AudioSource> _currentVoice;
    Timer _endEntryTimer;
    /** What the current entry, or the reply taken without a choice, waits for past its delay. */
    int _waitFlags {0};
    /** The entry that follows a reply taken without a choice, once the reply's delay and waits are over. */
    std::optional<int> _pendingEntry;
    /** The start entry waiting until conversations may speak (Game::passDialogGate). */
    std::optional<int> _unspokenStartEntry;
    /** A skip of the shown entry has been asked for and not yet honoured. */
    bool _entrySkipped {false};
    /** When the shown entry, or the replies listed to choose from, came up, in real microseconds. */
    uint64_t _shownMicros {0};
    EntryFade _entryFade;
    std::vector<const resource::Dialog::EntryReply *> _replies;
    /** The parts of a line cut at "##" that the next entries show in place of their own text, one each. */
    std::deque<std::string> _subtitleParts;
    bool _autoPickFirstReply {false};
    /** Whether the conversation has listed the replies of the entry it ends on. */
    bool _endReached {false};
    ConversationAutoSkip *_autoSkip {nullptr};
    GlobalFade::DialogTicket _fadeDialog;
    uint64_t _generation {0};
    /** Steps whose scripts run, or wait at a movie, before the rest of the step goes on (see runScripts). */
    int _heldSteps {0};
    /** The objects this conversation has made its participants. */
    std::vector<RuntimeObjectRef<Object>> _dialogParticipants;
    /** The creatures this conversation has put items away for. */
    std::vector<RuntimeObjectRef<Creature>> _unequippedCreatures;

    /**
     * A walk through a cycle of values, which starts where the dialog's name
     * puts it and moves by a step in one direction.
     */
    struct DrawCycle {
        static constexpr int kLength = 19;
        using Values = std::array<int, kLength>;

        int place {0};
        int step {1};
        bool forward {false};

        /** Starts the walk where \p seed puts it. */
        void seed(uint32_t seed);
        /** The value at the walk's place in \p values; the walk then moves on. */
        int draw(const Values &values);
    };

    // Camera shots

    /** The walk through the cycle of camera angles. */
    DrawCycle _angleCycle;
    /** No entry, or no list of replies, has been given a camera angle yet. */
    bool _firstEntryShot {true};
    bool _firstReplyShot {true};
    /** The camera angles of the entries and replies by index, once shown, as given. */
    std::map<int, int> _entryCameraAngles;
    std::map<int, int> _replyCameraAngles;
    /** The resolved camera angle of the current entry. */
    int _entryCameraAngle {0};
    /** The resolved camera angle of the first listed reply. */
    int _firstReplyCameraAngle {0};
    /** The camera the last shot took, and the placed camera's id. */
    CameraType _shotCamera {CameraType::Dialog};
    int _shotCameraId {0};
    /** The view is an animated shot, until another shot is taken. */
    bool _animatedView {false};
    /** The conversation has opened, rather than been barked or found nothing to say, and has not ended. */
    bool _opened {false};
    /** See hasTakenView. */
    bool _viewTaken {false};
    /** See loseViewToFreeLook. */
    bool _viewLost {false};
    /** See placedCameraMicRange. */
    bool _nodeShotPlaced {false};

    /** The conversation's camera takes the view, ending free look without giving the HUD back. */
    void takeView();
    /** The shot is placed camera \p cameraId's, as the line's or the listed replies' own. */
    void takePlacedShot(int cameraId);
    /** The start entry's line is spoken: the conversation takes the keys, and the view unless it is a computer's. */
    void presentStartEntry(int index);
    /** Starts the cycles of camera angles and sound variations where the dialog's name puts them. */
    void seedCameraAngles();
    /** The next angle of the cycle, for an entry or reply without one. */
    int drawCameraAngle();

    // END Camera shots

    /** The walk through the cycle of sound variation numbers. */
    DrawCycle _soundVariationCycle;
    /** The sounds of the entries by index that took a variation number, once shown. */
    std::map<int, std::string> _entrySounds;

    /** Make \p object a participant of this conversation, unless another conversation still holds it. */
    void attachDialogParticipant(const std::shared_ptr<Object> &object);
    /**
     * The listener of a line joins the conversation. The name PLAYER brings
     * no one in: a line said to the player doesn't draw the player into a
     * conversation that a companion or others hold.
     */
    void attachListener(const std::string &listener);
    /**
     * Release the participants that \p owner's conversation still holds, and
     * give back the items it put away. In TSL the owner returns to the AI
     * level it kept before a conversation lifted it.
     */
    void releaseDialogParticipants(const std::shared_ptr<Object> &owner);
    /**
     * A dialog that unequips puts away the items of the creatures a node
     * shows: an entry's speaker and listener, the player character, and the
     * creatures it animates; a reply's listener and the creatures it animates.
     */
    void unequipEntryParticipants();
    void unequipReplyParticipants();
    void unequipNodeParticipant(const std::shared_ptr<Object> &object);
    void unequipNodeAnimationParticipants(const resource::Dialog::EntryReply &node);
    /** Run the end-dialogue scripts of the creatures and placeables in \p owner's area. */
    void runAreaEndDialogScripts(const Object &owner);

    bool isCurrent(uint64_t generation) const;

    void loadCameraModel();
    void loadStartEntry(const std::function<void()> &opening);
    /**
     * Whether the conversation, starting on \p entry, is a one-liner: an
     * entry with no replies, or with one reply that leads to no entry.
     */
    bool isOneLiner(const resource::Dialog::EntryReply &entry) const;
    /** Plays the current entry's voice: \p sound, or else its voice-over. */
    void loadVoiceOver(const std::string &sound);
    void scheduleEndOfEntry();
    /** Holds the next entry back after \p reply, taken without a choice. */
    void scheduleTakenReply(const resource::Dialog::EntryReply &reply);
    /** Whether something the current entry or the taken reply waits for still goes on. */
    bool isWaiting() const;
    /** Stops the conversation's voice. */
    void stopVoice();
    /** Sets the letterbox fade of \p entry, if it has one. */
    void startEntryFade(const resource::Dialog::EntryReply &entry);
    /** Whether the letterbox fade is over, or none is set. */
    bool isEntryFadeDone() const;
    /** Whether the conversation's animated camera still plays its clip. */
    bool isCameraAnimationPlaying() const;
    void loadReplies();

    bool isSkippableEntry() const;
    /** Add the shown entry's \p text to the dialogue log under its speaker's name. */
    void logEntryLine(const std::string &text);

    /** How many of the replies are listed, and so can be taken. */
    size_t listedReplyCount() const;
    void refreshReplies();

    /**
     * Ends the conversation.
     *
     * @param runsEndScript whether the conversation's end script runs now; a
     *        one-liner has already run it, or runs none
     * @param aborted whether the conversation was cut off before the entry it
     *        ends on: its abort script then runs in place of the end script
     *        and the end-dialogue scripts
     */
    void finish(bool runsEndScript = true, bool aborted = false);

    /**
     * Runs the conversation's end script, with the owner as the caller.
     */
    void runEndScript(const resource::Dialog &dialog, const Object &owner);

    int indexOfFirstActive(const std::vector<resource::Dialog::EntryReplyLink> &links);
    bool isEntrySpeakerPresent(int entryIndex) const;

    bool isLinkActive(const resource::Dialog::EntryReplyLink &link);
    bool evaluateCondition(const std::string &scriptResRef, const resource::Dialog::EntryReplyLink::ConditionParams &params);
    void runScript(const std::string &scriptResRef, const resource::Dialog::EntryReply::ActionParams &params);
    /**
     * Runs the node's first and second scripts, then \p rest, while the
     * conversation stays current. What follows a script that stops to wait at
     * a movie goes on once no runs wait, as though the movie played inside
     * the call.
     */
    void runScripts(const resource::Dialog::EntryReply &node, std::function<void()> rest = nullptr);
    void applyStatusSummaryEntries(const resource::Dialog::EntryReply &node, bool oneLiner = false);
    /** Set or clear the video effect for the current entry's camera shot. */
    void applyShotVideoEffect();

    virtual void setMessage(std::string message) = 0;

    // Event handlers

    /**
     * A left click skips the entry being spoken, when it can be skipped, only
     * while the conversation has the keys.
     *
     * @return whether the click was taken
     */
    bool handleMouseButtonDown(const input::MouseButtonEvent &event);
    /** Return, keypad Enter, the arrows and the number keys, on their press. */
    bool handleKeyDown(const input::KeyEvent &event);
    /** Chooses the reply at \p index, as a reply key does. */
    void pickReplyByKey(int index);
    /** Chooses the reply the reply list has selected, if it has one. */
    void pickSelectedReply();
    /** Moves the reply list's selection by \p step rows. */
    void moveReplySelection(int step);

    // END Event handlers
};

} // namespace game

} // namespace reone
