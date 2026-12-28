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

#include <optional>
#include <string>
#include <utility>

#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../object/camera/dialog.h"
#include "../object/creature.h"

#include "conversation.h"

namespace reone {

namespace game {

struct DialogAnimation;
class Placeable;

class DialogGUI : public Conversation {
    friend class MixedStuntTestAccess;

public:
    DialogGUI(Game &game, ServicesView &services) :
        Conversation(game, services) {
        _resRef = guiResRef("dialog");
    }

    void update(float dt) override;
    /** Draws the letterbox fade under the conversation's panel. */
    void render() override;

    /** Selects, but does not activate, a reply for a scripted visual capture. */
    void selectReplyForCapture(int index);

    /** The object is the current entry's speaker or listener. */
    bool isSpeakerOrListener(const Object &object) const;

    /**
     * The top panel starts afresh, at its own height for the screen and with
     * no text, as when the screen is laid out again or a module loads.
     */
    void resetTopPanel();

private:
    /** A stunt participant: a creature, or a placeable such as a prop. */
    struct Participant {
        std::shared_ptr<graphics::Model> model;
        RuntimeObjectRef<Object> object;
    };

    /**
     * A cutscene clip named directly by a DLG animation ordinal, together with
     * whether the clip loops rather than playing once. An empty name stands
     * for the participant's pause.
     */
    struct CutAnimation {
        /** The ordinal, the clip's animation ID. */
        int id {0};
        std::string name;
        bool looping {false};
        /** The clip is authored in world space, and suspends the participant's head look. */
        bool worldSpace {false};
    };

    struct Controls {
        std::shared_ptr<gui::Label> LBL_MESSAGE;
        std::shared_ptr<gui::ListBox> LB_REPLIES;
    };

    /**
     * A bar of the letterbox, sliding into place: the top bar grows down
     * from the screen's top, the bottom bar rises from the screen's bottom.
     */
    struct LetterboxBar {
        /** Where the slide starts: the top bar's height, the bottom bar's top. */
        int from {0};
        /** Where the slide stops. */
        int target {0};
        /** Where the bar is now. */
        int position {0};
        /** The bar is in place. */
        bool done {true};
        /** How wide the bar is: the screen's width when the bar was last set. */
        int width {0};
        /** Where the bottom bar ends: the screen's bottom when the bar was last set or moved. */
        int bottom {0};
        /** The part of a pixel the slide has moved past position, carried to the next update. */
        float carry {0.0f};
    };

    Controls _controls;

    LetterboxBar _topBar;
    LetterboxBar _bottomBar;
    /** The letterbox has started sliding in for this conversation. */
    bool _letterboxShown {false};
    /**
     * The current entry's message. The conversation's first waits for the
     * bottom bar to be in place, which shows the current one again. Listing
     * the replies hands it to the top panel and empties it.
     */
    std::string _message;
    /** The text the top panel shows while it is up: that of the entry the replies answer. */
    std::string _topText;
    /** How far the panel has grown upward for the current entry's message. */
    int _panelGrowth {0};
    /** The replies' list's height: as authored and scaled (panelScale), and cut to whole line units once filled. */
    int _replyListHeight {0};
    /** The height of the top panel, which shows the entry's text over the replies. */
    int _topPanelHeight {0};
    /** The top panel's label, drawn over the top bar. */
    std::shared_ptr<gui::Control> _topMessage;
    /** The top panel is up: from the listing of the replies to the pick of one. */
    bool _topPanelShown {false};

    RuntimeObjectRef<Object> _currentSpeaker;
    /** Orders participant names whatever their case, as the stunts and animations name them. */
    struct ParticipantNameLess {
        bool operator()(const std::string &lhs, const std::string &rhs) const {
            return boost::algorithm::ilexicographical_compare(lhs, rhs);
        }
    };
    std::map<std::string, Participant, ParticipantNameLess> _participantByTag;

    /**
     * The pair that turns to each other on each entry, and the pair before it.
     * While the replies are listed, the one who answers speaks to the
     * entry's speaker.
     */
    RuntimeObjectRef<Object> _pairSpeaker;
    RuntimeObjectRef<Object> _pairListener;
    RuntimeObjectRef<Object> _previousPairSpeaker;
    RuntimeObjectRef<Object> _previousPairListener;
    bool _pairStarted {false};

    /** The previous list's animation per participant, so unchanged ones are left alone. */
    std::map<std::string, int> _previousAnimations;
    /** The participants whose dialog animations the current node waits for, in list order. */
    std::vector<std::string> _waitedParticipants;
    /** The animations of the list before the previous one, whose participants the end of the conversation releases. */
    std::map<std::string, int> _lastButOneAnimations;
    /** The pull-back of the face shots in a row, while one is set. */
    float _faceShotPullBack {0.0f};
    /** The dialog camera starts afresh at its next shot: the conversation has just started, or shown an animated shot. */
    bool _dialogCameraStale {true};

    void preload(gui::IGUI &gui) override;
    void onGUILoaded() override;

    void bindControls() {
        _controls.LBL_MESSAGE = findControl<gui::Label>("LBL_MESSAGE");
        _controls.LB_REPLIES = findControl<gui::ListBox>("LB_REPLIES");
    }

    void addFrame(std::string tag);
    /** Places the letterbox's bars where they are now. */
    void placeFrames();
    void configureMessage();
    void configureReplies();
    /**
     * Adds the top panel's label, taken down and empty, at the top panel's own
     * height. Within a module the height and the text carry from one
     * conversation to the next until a later text or the screen changes them.
     */
    void loadTopMessage();
    /** The top panel's label shows its text as the message's label does, on its bottom. */
    void configureTopMessage();
    /**
     * Places the replies' list, its scroll bar and the message's label in
     * the panel, and the top panel's label in the top panel.
     */
    void repositionMessage();
    /** The letterbox's bars start sliding in, each over half a second. */
    void startLetterbox();
    /**
     * The bars slide on by \p dt seconds, at most half a second's worth; the
     * bottom bar in place shows the current message again.
     */
    void slideLetterbox(float dt);
    /**
     * An entry after the conversation's first, and the listing of the
     * replies, reset the panel: its place without growth, the bottom bar
     * from its top, the message's label emptied.
     */
    void resetPanel();
    /**
     * Shows \p message in the panel's label. A message taller than the
     * label grows the panel and the label upward by the excess, until the
     * next entry, and the bottom bar reaches up to the panel.
     */
    void showMessage(const std::string &message);
    /**
     * Once the top bar is in place, shows \p text in the top panel and fits
     * the panel to it: the text's height when it is higher than the panel's
     * own (restingTopPanelHeight), else its own; the top bar reaches the gap
     * below a panel holding text, and never ends above where the picture
     * puts it. While the top bar slides, nothing changes.
     */
    void setTopPanelText(const std::string &text);
    /**
     * Shows the top panel with the text it holds (_topText) once the top bar
     * is in place; until then it stays hidden.
     */
    void showTopPanel();
    /**
     * Cuts the rows' room inside the list's frame to whole one-line rows,
     * places the panel's controls again, and then draws the replies' scroll
     * bar only while the replies overflow the cut list.
     */
    void fitReplyList();
    /** The top panel: inside the safe margins, above the top bar's bottom. */
    gui::Control::Extent topPanel() const;

    void updateCamera();
    /** A cinematic conversation shows only a camera its area places; the dialog camera takes its place too. */
    bool takePlacedCameraView(int cameraId) override;
    /** Frames the camera shot of \p shot, an entry or a reply, at \p angle. */
    void frameShot(const resource::Dialog::EntryReply &shot, int angle);
    /** How far the face shot of the speaker pair pulls back. */
    float faceShotPullBack();
    /** Make \p speaker and the current entry's listener the pair that turns to each other. */
    void updateSpeakerPair(const std::shared_ptr<Object> &speaker);
    /** The object the current entry's listener tag names, if any. */
    std::shared_ptr<Object> resolveEntryListener() const;
    /**
     * The one who answers speaks to the entry's speaker, who listens, and the
     * pair turns to each other as the first reply's camera shot has it.
     */
    void passTurnToReplySpeaker();
    /** The creature who answers in the conversation: the player character, or the party leader. */
    std::shared_ptr<Object> replySpeaker() const;
    /**
     * Release the previous pair's looks and turn the speaker and the listener
     * to each other; a camera shot of \p shot that keeps the previous pair
     * makes it the pair again. In an animated cutscene nobody turns.
     */
    void orientSpeakerPair(const resource::Dialog::EntryReply &shot);
    /** Turn \p turner's head, and its body when needed, toward \p other. */
    void turnToward(Object &turner, const std::shared_ptr<Object> &other);
    /** Release the pair's looks and forget the pair. */
    void endSpeakerPair();
    /** The speaker and the listener of the pair drop their orientation locks, without turning. */
    void dropPairOrientationLocks();
    /** The object a participant tag names: a stunt participant's creature, or an object in the area. */
    std::shared_ptr<Object> participantObject(const std::string &participant) const;
    /** The creature a participant tag names: a stunt participant's, or one in the area. */
    std::shared_ptr<Creature> participantCreature(const std::string &participant) const;
    /** A creature that is debilitated, dead, or a party member at no vitality plays no dialog animation. */
    bool canPlayDialogAnimations(const Creature &creature) const;
    /**
     * Applies the animation list of \p node, an entry or a chosen reply, and
     * poses the speaker pair.
     */
    void updateParticipantAnimations(const resource::Dialog::EntryReply &node);
    /** The objects the participants of \p animations name. */
    std::vector<std::shared_ptr<Object>> participantObjects(const std::map<std::string, int> &animations) const;
    /**
     * Releases \p participants: a creature may look again and returns to its
     * pause, and a placeable shows its own state again.
     */
    void releaseParticipants(const std::vector<std::shared_ptr<Object>> &participants);
    /** The previous speaker pair returns to its pause, unless the previous list named it among \p named. */
    void returnPreviousPairToPause(const std::vector<std::shared_ptr<Object>> &named);
    /** A speaker or listener returns to its pause: a creature that can play dialog animations, or a placeable. */
    void returnToPause(Object &object) const;
    /**
     * The listener listens and the speaker talks, unless \p listed, the
     * objects the list animates, names them: injured, each its injured pose.
     */
    void poseSpeakerPair(const std::vector<std::shared_ptr<Object>> &listed);
    /**
     * Plays dialog animation \p ordinal, a cut clip when \p cut, on placeable
     * participant \p participant. A stunt participant's cut clip comes from
     * its stunt model.
     */
    void applyPlaceableAnimation(const std::string &participant, Placeable &placeable, int ordinal, const std::optional<CutAnimation> &cut);
    /**
     * Plays a cut clip on a participant.
     *
     * @return whether the participant's model had the clip and it played
     */
    bool applyCutAnimation(const std::string &participant, const CutAnimation &cut);
    /** Plays a dialog animation that is not a cut clip on a participant. */
    void applyDialogAnimation(const std::string &participant, int ordinal);

    static std::optional<CutAnimation> decodeCutAnimation(int ordinal);
    std::shared_ptr<Creature> resolveParticipantCreature(const std::string &participant) const;
    bool hasStuntPresentation() const;

    void setMessage(std::string message) override;
    void setReplyLines(std::vector<std::string> lines) override;
    std::shared_ptr<gui::ListBox> replyList() const override;

    void onStart() override;
    void onFinish() override;
    void onLoadEntry() override;
    void onEntryEnded() override;
    void onReplyPicked(const resource::Dialog::EntryReply &reply) override;
    void onReplyTaken(const resource::Dialog::EntryReply &reply) override;
    /** A creature named by the last list of animations still shows a dialog animation. */
    bool isDialogAnimationPlaying() const override;

    // Loading

    /** The letterbox's bar height: half the screen's height less the picture's, and none below 0. */
    int bandHeight() const;
    /** The height of the letterbox's picture, in whole pixels: 2.3333 times less than the screen's width. */
    int letterboxPictureHeight() const;
    /** The top panel's own height, holding no text: down to the gap above the top bar's bottom, and none below 0. */
    int restingTopPanelHeight() const;
    /**
     * How much the panel and the replies' list are scaled: as the
     * conversation's text is, and at least 1.
     */
    float panelScale() const;
    /** The replies' panel's height before a long message grows it: 100 pixels, scaled (panelScale). */
    int replyPanelHeight() const;
    /** The message's label's height before a long message grows it: as authored, and as much more as the panel is. */
    int messageLabelHeight() const;
    /**
     * Where the conversation's text runs across the screen, as its left edge
     * and width: inside the safe margins, and on a screen wider than 16:9
     * only as wide as on a 16:9 screen of the same height, centred.
     */
    std::pair<int, int> textColumn() const;
    /**
     * The top of the replies' panel before a long message grows it: a bar's
     * height above the screen's bottom, where the picture ends, and at least
     * the panel's height above it; the bottom bar starts there.
     */
    int replyPanelTop() const;
    /**
     * The replies' panel, across the text's column (textColumn),
     * replyPanelHeight high, grown upward by a long message, from its top
     * (replyPanelTop).
     */
    gui::Control::Extent replyPanel() const;
    /** The conversation's text scale, which the panel (panelScale) and the replies' scroll bar's width take. */
    float replyColumnScale() const;
    /** The colour of the entry's text and of the replies. */
    glm::vec3 replyColor() const;
    /** The colour of the reply the pointer or the keys are on. */
    glm::vec3 replyHilightColor() const;
    void loadFrames();
    void loadCurrentSpeaker();

    // END Loading

    // Participants

    void loadStuntParticipants();
    void releaseStuntParticipants();

    // END Participants
};

} // namespace game

} // namespace reone
