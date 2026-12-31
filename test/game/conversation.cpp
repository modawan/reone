/*
 * Copyright (c) 2026 The reone project contributors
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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/audio.h"
#include "../fixtures/engine.h"
#include "../fixtures/movie.h"

#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/action/resumeconversation.h"
#include "reone/game/console.h"
#include "reone/game/game.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/object/creature.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/input/event.h"
#include "reone/resource/dialog.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

class StubConsole : public IConsole, boost::noncopyable {
public:
    void registerCommand(std::string name, std::string description, CommandHandler handler) override {}
    void printLine(const std::string &text) override {}
};

class TestConversation : public Conversation {
public:
    TestConversation(Game &game, ServicesView &services) :
        Conversation(game, services) {
    }

    const std::string &currentText() const {
        return _currentEntry->text;
    }

    int entryLoadCount() const {
        return _entryLoadCount;
    }

    int entryEndCount() const {
        return _entryEndCount;
    }

    bool isPaused() const {
        return _paused;
    }

    void pickReplyForTest(int index) {
        pickReply(index);
    }

    void setGUIForTest(std::shared_ptr<gui::IGUI> gui) {
        _gui = std::move(gui);
    }

    void pauseOnFirstEntryLoad() {
        _pauseOnFirstEntryLoad = true;
    }

    const std::string &barkText() const {
        return _barkText;
    }

    int barkCount() const {
        return _barkCount;
    }

    int finishCount() const {
        return _finishCount;
    }

    const std::vector<std::string> &entryMessages() const {
        return _entryMessages;
    }

protected:
    void setReplyLines(std::vector<std::string> lines) override {}

    void setMessage(std::string message) override {
        _message = std::move(message);
    }

    void setBarkText(std::string text, float duration, uint32_t speaker, bool ignoresDistance) override {
        _barkText = std::move(text);
        ++_barkCount;
    }

    void onLoadEntry() override {
        ++_entryLoadCount;
        _entryMessages.push_back(_message);
        if (_pauseOnFirstEntryLoad && _entryLoadCount == 1) {
            pause();
        }
    }

    void onEntryEnded() override {
        ++_entryEndCount;
    }

    void onFinish() override {
        ++_finishCount;
    }

private:
    int _entryLoadCount {0};
    int _entryEndCount {0};
    bool _pauseOnFirstEntryLoad {false};
    std::string _barkText;
    int _barkCount {0};
    int _finishCount {0};
    std::string _message;
    std::vector<std::string> _entryMessages;
};

std::shared_ptr<Dialog> makeDialog(int firstEntryDelay = 1, bool voiced = false) {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "pause_test";
    Dialog::EntryReplyLink startLink;
    startLink.index = 0;
    dialog->startEntries.push_back(startLink);
    dialog->entries.resize(2);
    dialog->replies.resize(2);

    auto &firstEntry = dialog->entries[0];
    firstEntry.text = "first";
    firstEntry.delay = firstEntryDelay;
    Dialog::EntryReplyLink automaticReplyLink;
    automaticReplyLink.index = 0;
    firstEntry.replies.push_back(automaticReplyLink);
    if (voiced) {
        firstEntry.sound = "test_voice";
        firstEntry.soundExists = true;
    }

    auto &automaticReply = dialog->replies[0];
    Dialog::EntryReplyLink secondEntryLink;
    secondEntryLink.index = 1;
    automaticReply.entries.push_back(secondEntryLink);

    auto &secondEntry = dialog->entries[1];
    secondEntry.text = "second";
    secondEntry.delay = 100;
    Dialog::EntryReplyLink visibleReplyLink;
    visibleReplyLink.index = 1;
    secondEntry.replies.push_back(visibleReplyLink);

    dialog->replies[1].text = "Continue";
    return dialog;
}

// A one-liner: a single start entry whose only eligible reply is empty and
// terminal. Both nodes carry an authored action.
std::shared_ptr<Dialog> makeOneLinerDialog(std::string entryScript, std::string replyScript) {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "one_liner_test";
    Dialog::EntryReplyLink startLink;
    startLink.index = 0;
    dialog->startEntries.push_back(startLink);
    dialog->entries.resize(1);
    dialog->replies.resize(1);

    auto &entry = dialog->entries[0];
    entry.text = "bark";
    entry.delay = 1;
    entry.script = std::move(entryScript);
    Dialog::EntryReplyLink terminalReplyLink;
    terminalReplyLink.index = 0;
    entry.replies.push_back(terminalReplyLink);

    // Empty text and no child entries -- this is what makes it a one-liner.
    dialog->replies[0].script = std::move(replyScript);
    return dialog;
}

// A run of entries, each leading to the next through a reply taken without a
// choice, and the last ending the conversation.
std::shared_ptr<Dialog> makeLineDialog(const std::vector<std::string> &texts) {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "line_test";
    Dialog::EntryReplyLink startLink;
    startLink.index = 0;
    dialog->startEntries.push_back(startLink);
    dialog->entries.resize(texts.size());
    dialog->replies.resize(texts.size() - 1);
    for (size_t i = 0; i < texts.size(); ++i) {
        auto &entry = dialog->entries[i];
        entry.text = texts[i];
        entry.delay = 1;
        if (i + 1 < texts.size()) {
            Dialog::EntryReplyLink toReply;
            toReply.index = static_cast<int>(i);
            entry.replies.push_back(toReply);
            Dialog::EntryReplyLink toEntry;
            toEntry.index = static_cast<int>(i + 1);
            dialog->replies[i].entries.push_back(toEntry);
        }
    }
    return dialog;
}

class ConversationTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        // Gives the game a real script runner over MockScripts, so dialogue
        // actions can be observed as requests for their script.
        _game->initLocalServices();
        TestGameModule::letConversationsSpeak(*_game);
        _conversation = std::make_unique<TestConversation>(*_game, _engine.services());
    }

    void startSilent(int delay = 1) {
        _conversation->start(makeDialog(delay), nullptr);
    }

    void startVoiced(bool markedVoiced = true) {
        auto clip = silentClip();
        auto source = std::make_shared<AudioSource>(clip);

        EXPECT_CALL(static_cast<resource::MockLips &>(_engine.services().resource.lips), get("test_voice"))
            .WillOnce(Return(nullptr));
        EXPECT_CALL(_engine.resourceModule().audioClips(), get("test_voice"))
            .WillOnce(Return(clip));
        EXPECT_CALL(static_cast<audio::MockAudioMixer &>(_engine.services().audio.mixer), play(_, AudioType::Voice, _, _, _, _, _, _))
            .WillOnce(Return(source));

        auto dialog = makeDialog(-1, true);
        dialog->entries[0].soundExists = markedVoiced;
        _conversation->start(dialog, nullptr);
    }

    // Plays a run of entries through and returns what every entry shown so
    // far has shown.
    const std::vector<std::string> &playLines(const std::vector<std::string> &texts,
                                              const std::shared_ptr<Object> &owner = nullptr) {
        _conversation->start(makeLineDialog(texts), owner);
        for (size_t i = 0; i < texts.size(); ++i) {
            _conversation->update(1.0f);
        }
        return _conversation->entryMessages();
    }

    void attachConversation(Game::Screen screen) {
        TestGameModule::setConversation(*_game, _conversation.get());
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(screen));
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::unique_ptr<TestConversation> _conversation;
};

TEST_F(ConversationTest, ordinary_static_dialogue_keeps_its_own_gui) {
    auto dialog = makeDialog();
    dialog->entries[0].cameraId = 1;
    dialog->entries[0].cameraAngle = 6;
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    _conversation->setGUIForTest(gui);
    EXPECT_CALL(_engine.guiModule().guis(), get(_, _)).Times(0);
    _conversation->start(dialog, nullptr);
    int cameraId = 0;
    EXPECT_EQ(_conversation->getCamera(cameraId), CameraType::Static);
    EXPECT_EQ(cameraId, 1);
    EXPECT_CALL(*gui, render()).Times(1);
    _conversation->render();
}

TEST_F(ConversationTest, the_camera_play_had_stays_until_the_first_line_is_spoken) {
    // given a conversation that starts while conversations may not yet speak
    TestGameModule::holdConversations(*_game);
    attachConversation(Game::Screen::Conversation);
    startSilent();
    ASSERT_TRUE(_conversation->isWaitingToSpeak());

    // when, then
    TestGameModule::takeConversationCamera(*_game);
    EXPECT_EQ(CameraType::ThirdPerson, _game->cameraType());

    // The first line is spoken in the conversation's update, and the camera
    // taken after it is the line's.
    TestGameModule::letConversationsSpeak(*_game);
    _conversation->update(0.0f);
    ASSERT_FALSE(_conversation->isWaitingToSpeak());
    TestGameModule::takeConversationCamera(*_game);
    EXPECT_EQ(CameraType::Dialog, _game->cameraType());
}

TEST_F(ConversationTest, animated_dialogue_keeps_its_own_gui) {
    auto dialog = makeDialog();
    dialog->cameraModel = "camera_model";
    dialog->entries[0].cameraAnimation = 1200;
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    _conversation->setGUIForTest(gui);
    EXPECT_CALL(_engine.guiModule().guis(), get(_, _)).Times(0);
    _conversation->start(dialog, nullptr);
    int cameraId = 0;
    EXPECT_EQ(_conversation->getCamera(cameraId), CameraType::Animated);
    EXPECT_CALL(*gui, render()).Times(1);
    _conversation->render();
}

TEST_F(ConversationTest, game_pause_is_harmless_without_a_conversation) {
    EXPECT_FALSE(_game->isConversationActive());

    _game->pauseConversation();
}

TEST_F(ConversationTest, game_resume_is_harmless_without_a_conversation) {
    EXPECT_FALSE(_game->isConversationActive());

    _game->resumeConversation();
}

TEST_F(ConversationTest, pause_by_caller_and_resume_action_complete_without_a_conversation) {
    auto actor = _game->newCreature();
    auto resume = _game->newAction<ResumeConversationAction>();

    _game->pauseConversationBy(*actor);
    resume->execute(resume, *actor, 0.0f);

    EXPECT_TRUE(resume->isCompleted());
}

TEST_F(ConversationTest, queued_resume_action_is_consumed_without_a_conversation) {
    auto actor = _game->newCreature();
    actor->addAction(_game->newAction<ResumeConversationAction>());

    actor->update(0.0f);
    actor->update(0.0f);

    EXPECT_TRUE(actor->actions().empty());
}

// A conversation that is open is active under any screen; one retained but not
// open is not.
TEST_F(ConversationTest, game_pause_and_resume_ignore_a_retained_inactive_conversation) {
    attachConversation(Game::Screen::InGame);

    ASSERT_FALSE(_conversation->isPaused());
    _game->pauseConversation();
    EXPECT_FALSE(_conversation->isPaused());

    _conversation->pause();
    ASSERT_TRUE(_conversation->isPaused());
    _game->resumeConversation();
    EXPECT_TRUE(_conversation->isPaused());
}

TEST_F(ConversationTest, game_pause_and_resume_control_an_active_conversation) {
    startSilent();
    attachConversation(Game::Screen::Conversation);

    ASSERT_FALSE(_conversation->isPaused());
    _game->pauseConversation();
    EXPECT_TRUE(_conversation->isPaused());

    _game->resumeConversation();
    EXPECT_FALSE(_conversation->isPaused());
}

TEST_F(ConversationTest, silent_entry_timer_expiry_does_not_advance_while_paused) {
    startSilent();
    _conversation->pause();

    _conversation->update(2.0f);

    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(0, _conversation->entryEndCount());
}

TEST_F(ConversationTest, voice_completion_does_not_advance_while_paused) {
    startVoiced();
    _conversation->pause();

    _conversation->update(0.1f);

    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(0, _conversation->entryEndCount());
}

TEST_F(ConversationTest, resume_after_expiry_advances_on_next_update_exactly_once) {
    startSilent();
    _conversation->pause();
    _conversation->update(2.0f);

    _conversation->resume();
    _conversation->update(0.0f);
    _conversation->update(0.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, resume_before_expiry_preserves_elapsed_timing) {
    startSilent();
    _conversation->pause();
    _conversation->update(0.4f);

    _conversation->resume();
    _conversation->update(0.5f);
    EXPECT_EQ("first", _conversation->currentText());

    _conversation->update(0.2f);
    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, unpaused_silent_entry_retains_automatic_progression) {
    startSilent();

    _conversation->update(1.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, unpaused_voiced_entry_retains_completion_progression) {
    startVoiced();

    _conversation->update(0.1f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, an_entry_not_marked_as_voiced_ends_with_the_voice_it_plays) {
    startVoiced(/*markedVoiced=*/false);

    _conversation->update(0.1f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, an_entry_whose_sound_is_missing_stays_for_the_time_its_text_takes) {
    EXPECT_CALL(static_cast<resource::MockLips &>(_engine.services().resource.lips), get("test_voice"))
        .WillOnce(Return(nullptr));
    EXPECT_CALL(_engine.resourceModule().audioClips(), get("test_voice"))
        .WillOnce(Return(nullptr));
    auto dialog = makeDialog(-1, true);
    dialog->entries[0].soundExists = false;
    _conversation->start(dialog, nullptr);

    _conversation->update(0.1f);
    EXPECT_EQ("first", _conversation->currentText());

    _conversation->update(1.0f);
    EXPECT_EQ("second", _conversation->currentText());
}

TEST_F(ConversationTest, repeated_updates_while_paused_do_not_advance_or_duplicate_events) {
    startSilent();
    _conversation->pause();

    for (int i = 0; i < 10; ++i) {
        _conversation->update(1.0f);
    }

    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(0, _conversation->entryEndCount());
}

TEST_F(ConversationTest, repeated_pause_and_resume_calls_are_safe_and_deterministic) {
    startSilent();
    _conversation->pause();
    _conversation->pause();
    _conversation->update(0.4f);

    _conversation->resume();
    _conversation->resume();
    _conversation->update(0.5f);
    EXPECT_EQ("first", _conversation->currentText());

    _conversation->update(0.2f);
    _conversation->pause();
    _conversation->pause();
    _conversation->resume();
    _conversation->resume();
    _conversation->update(0.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, automatic_skip_does_not_bypass_a_paused_entry) {
    ConversationAutoSkip autoSkip;
    autoSkip.enabled = true;
    autoSkip.entries.push(true);
    _conversation->setAutoSkip(&autoSkip);
    _conversation->pauseOnFirstEntryLoad();

    _conversation->start(makeDialog(), nullptr);

    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(0, _conversation->entryEndCount());
    EXPECT_TRUE(autoSkip.entries.empty());

    _conversation->resume();
    _conversation->update(1.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, unpaused_automatic_skip_retains_immediate_progression) {
    ConversationAutoSkip autoSkip;
    autoSkip.enabled = true;
    autoSkip.entries.push(true);
    _conversation->setAutoSkip(&autoSkip);
    auto dialog = makeDialog();
    dialog->skippable = true;

    _conversation->start(dialog, nullptr);
    _conversation->update(0.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
    EXPECT_TRUE(autoSkip.entries.empty());
}

TEST_F(ConversationTest, entry_pause_then_external_resume_advances_next_entry_once) {
    _conversation->pauseOnFirstEntryLoad();
    _conversation->start(makeDialog(), nullptr);

    _conversation->update(2.0f);
    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(0, _conversation->entryEndCount());

    _conversation->resume();
    _conversation->update(0.0f);
    _conversation->update(0.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, replacing_a_paused_conversation_starts_the_new_session_unpaused) {
    startSilent();
    _conversation->pause();

    _conversation->start(makeDialog(), nullptr);
    EXPECT_FALSE(_conversation->isPaused());

    _conversation->update(1.0f);
    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(3, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, finishing_a_paused_conversation_does_not_leak_pause_to_the_next_session) {
    startSilent();
    _conversation->update(1.0f);
    // The second entry's reply is listed when it ends.
    _conversation->update(100.0f);
    _conversation->pause();

    _conversation->pickReplyForTest(0);
    EXPECT_FALSE(_conversation->isPaused());

    startSilent();
    _conversation->update(1.0f);
    _conversation->update(0.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(4, _conversation->entryLoadCount());
    EXPECT_EQ(3, _conversation->entryEndCount());
}

TEST_F(ConversationTest, finishing_leaves_a_screen_opened_by_a_reply_script_alone) {
    // A reply script can hand the screen to something else before the
    // conversation ends -- PlayPazaak opens the pazaak board from a dialogue
    // action -- so finishing must not pull the screen back to the world.
    startSilent();
    _conversation->update(1.0f);
    // The second entry's reply is listed when it ends.
    _conversation->update(100.0f);

    _conversation->pickReplyForTest(0);

    EXPECT_EQ(Game::Screen::None, _game->currentScreen());
}

TEST_F(ConversationTest, module_transition_cleanup_clears_pause_before_the_next_session) {
    startSilent();
    _conversation->pause();

    _conversation->cleanupForModuleTransition();
    EXPECT_FALSE(_conversation->isPaused());

    startSilent();
    _conversation->update(1.0f);

    EXPECT_EQ("second", _conversation->currentText());
    EXPECT_EQ(3, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->entryEndCount());
}

TEST_F(ConversationTest, one_liner_runs_entry_then_terminal_reply_actions_exactly_once) {
    auto &scripts = _engine.resourceModule().scripts();
    InSequence seq;
    EXPECT_CALL(scripts, get("one_entry")).WillOnce(Return(nullptr));
    EXPECT_CALL(scripts, get("one_reply")).WillOnce(Return(nullptr));

    _conversation->start(makeOneLinerDialog("one_entry", "one_reply"), nullptr);
}

TEST_F(ConversationTest, one_liner_with_no_entry_action_still_runs_the_terminal_reply_action) {
    // The authored action commonly sits only on the terminal reply, so running
    // the entry action alone would still drop it.
    auto &scripts = _engine.resourceModule().scripts();
    EXPECT_CALL(scripts, get("one_reply")).WillOnce(Return(nullptr));

    _conversation->start(makeOneLinerDialog("", "one_reply"), nullptr);
}

TEST_F(ConversationTest, one_liner_presents_its_entry_and_completes_without_opening_the_gui) {
    auto &scripts = _engine.resourceModule().scripts();
    EXPECT_CALL(scripts, get(_)).WillRepeatedly(Return(nullptr));

    _conversation->start(makeOneLinerDialog("one_entry", "one_reply"), nullptr);

    // Barked, not presented through the conversation GUI, and already over.
    EXPECT_EQ("bark", _conversation->barkText());
    EXPECT_EQ(1, _conversation->barkCount());
    EXPECT_EQ("bark", _conversation->currentText());
    EXPECT_EQ(Game::Screen::None, _game->currentScreen());
    EXPECT_EQ(0, _conversation->entryLoadCount());
}

TEST_F(ConversationTest, one_liner_adds_the_journal_entries_of_its_entry_and_reply) {
    auto dialog = makeOneLinerDialog("", "");
    dialog->entries[0].quest = "entry_plot";
    dialog->entries[0].questEntry = 10;
    dialog->replies[0].quest = "reply_plot";
    dialog->replies[0].questEntry = 20;

    _conversation->start(dialog, nullptr);

    EXPECT_EQ(10, _game->journal().getEntryState("entry_plot"));
    EXPECT_EQ(20, _game->journal().getEntryState("reply_plot"));
}

TEST_F(ConversationTest, completed_one_liner_does_not_run_its_actions_a_second_time) {
    auto &scripts = _engine.resourceModule().scripts();
    EXPECT_CALL(scripts, get("one_entry")).WillOnce(Return(nullptr));
    EXPECT_CALL(scripts, get("one_reply")).WillOnce(Return(nullptr));

    _conversation->start(makeOneLinerDialog("one_entry", "one_reply"), nullptr);

    // The one-liner is already resolved; further ticks must not re-pick it.
    for (int i = 0; i < 5; ++i) {
        _conversation->update(1.0f);
    }
    EXPECT_EQ(1, _conversation->barkCount());
}

TEST_F(ConversationTest, one_liner_entry_action_starting_a_conversation_keeps_the_new_session) {
    auto &scripts = _engine.resourceModule().scripts();
    auto replacement = makeDialog();

    // Stand in for an action script that starts another conversation: the
    // replacement happens at exactly the point the real script would run.
    EXPECT_CALL(scripts, get("one_entry")).WillOnce(Invoke([&](const std::string &) {
        _conversation->start(replacement, nullptr);
        return nullptr;
    }));
    // The old reply belongs to a conversation that no longer exists.
    EXPECT_CALL(scripts, get("one_reply")).Times(0);

    _conversation->start(makeOneLinerDialog("one_entry", "one_reply"), nullptr);

    // The one-liner barked before its entry action ran. The new conversation
    // is live and presented by itself: the old one must not have gone on to
    // reload or otherwise drive it.
    EXPECT_EQ("first", _conversation->currentText());
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->barkCount());
    _conversation->update(1.0f);
    EXPECT_EQ("second", _conversation->currentText());
}

TEST_F(ConversationTest, one_liner_reply_action_starting_a_conversation_keeps_the_new_session) {
    auto &scripts = _engine.resourceModule().scripts();
    auto replacement = makeDialog();

    EXPECT_CALL(scripts, get("one_reply")).WillOnce(Invoke([&](const std::string &) {
        _conversation->start(replacement, nullptr);
        return nullptr;
    }));

    _conversation->start(makeOneLinerDialog("", "one_reply"), nullptr);

    // Only the replacement itself ended the one-liner. Had the old conversation
    // carried on to finish, it would have ended the new session instead.
    EXPECT_EQ(1, _conversation->finishCount());
    EXPECT_EQ("first", _conversation->currentText());
    _conversation->update(1.0f);
    EXPECT_EQ("second", _conversation->currentText());
}

TEST_F(ConversationTest, fade_hold_is_consumed_before_entry_action_and_not_after_it) {
    auto &fade = _game->globalFade();
    auto arrival = fade.beginArrival();
    auto dialog = makeDialog();
    dialog->entries[0].script = "authored_out";
    EXPECT_CALL(_engine.resourceModule().scripts(), get("authored_out"))
        .WillOnce(Invoke([&](const std::string &) {
            EXPECT_FALSE(fade.heldForDialog());
            EXPECT_LT(fade.opacity(), 1.0f); // in(0,1), including initial tenth
            fade.request(GlobalFade::Direction::Out);
            return nullptr;
        }));
    _conversation->start(dialog, nullptr);
    fade.settleArrival(arrival);
    fade.update(2);
    EXPECT_FLOAT_EQ(1, fade.opacity());
    EXPECT_EQ(1, _conversation->entryLoadCount());
}

TEST_F(ConversationTest, valid_empty_start_consumes_current_hold_without_a_timer) {
    auto &fade = _game->globalFade();
    fade.request(GlobalFade::Direction::Out);
    fade.holdForDialog();
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "empty_start";
    _conversation->start(dialog, nullptr);
    EXPECT_FALSE(fade.heldForDialog());
    EXPECT_FALSE(fade.dialogPending());
    fade.update(1);
    EXPECT_FLOAT_EQ(0, fade.opacity());
    EXPECT_EQ(1, _conversation->finishCount());
}

TEST_F(ConversationTest, same_resource_entry_replacement_does_not_execute_old_second_script) {
    auto &fade = _game->globalFade();
    auto dialog = makeDialog();
    dialog->entries[0].script = "replace_same";
    dialog->entries[0].script2 = "second_action";
    bool replaced = false;
    EXPECT_CALL(_engine.resourceModule().scripts(), get("replace_same"))
        .Times(2).WillRepeatedly(Invoke([&](const std::string &) {
            if (!replaced) {
                replaced = true;
                fade.holdForDialog();
                _conversation->start(dialog, nullptr);
                // A new hold belongs to the replacement, not the old stack.
                fade.holdForDialog();
                fade.request(GlobalFade::Direction::Out);
            }
            return nullptr;
        }));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("second_action")).Times(1).WillOnce(Return(nullptr));
    _conversation->start(dialog, nullptr);
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_TRUE(fade.heldForDialog());
    EXPECT_FLOAT_EQ(1, fade.opacity());
}

TEST_F(ConversationTest, same_resource_start_condition_replacement_cannot_finish_new_start) {
    auto &fade = _game->globalFade();
    auto dialog = makeDialog();
    dialog->startEntries[0].active = "replace_condition";
    EXPECT_CALL(_engine.resourceModule().scripts(), get("replace_condition"))
        .WillOnce(Invoke([&](const std::string &) {
            // Same object identity, different invocation. The old false
            // condition must not terminate the replacement's valid entry.
            dialog->startEntries[0].active.clear();
            _conversation->start(dialog, nullptr);
            fade.holdForDialog();
            fade.request(GlobalFade::Direction::Out);
            return nullptr;
        }));
    fade.holdForDialog();
    _conversation->start(dialog, nullptr);
    EXPECT_EQ(1, _conversation->entryLoadCount());
    EXPECT_EQ(1, _conversation->finishCount()); // replacing old startup only
    EXPECT_TRUE(fade.heldForDialog());
    EXPECT_TRUE(fade.dialogPending());
    EXPECT_FLOAT_EQ(1, fade.opacity());
}

TEST_F(ConversationTest, reply_condition_replacement_cannot_consume_replacement_hold) {
    auto dialog = makeDialog();
    dialog->entries[0].replies[0].active = "replace_reply_condition";
    auto &fade = _game->globalFade();
    EXPECT_CALL(_engine.resourceModule().scripts(), get("replace_reply_condition"))
        .WillOnce(Invoke([&](const std::string &) {
            dialog->entries[0].replies[0].active.clear();
            _conversation->start(dialog, nullptr);
            fade.holdForDialog();
            return nullptr;
        }));
    _conversation->start(dialog, nullptr);
    // The reply's condition is tested as the entry ends.
    _conversation->update(1.0f);
    EXPECT_EQ(2, _conversation->entryLoadCount());
    EXPECT_TRUE(fade.heldForDialog());
}

TEST_F(ConversationTest, ordinary_close_and_bark_do_not_release_intentional_black_without_hold) {
    auto &fade = _game->globalFade();
    fade.request(GlobalFade::Direction::Out);
    _conversation->start(makeOneLinerDialog("", ""), nullptr);
    EXPECT_EQ(1, _conversation->barkCount());
    EXPECT_FLOAT_EQ(1, fade.opacity());
    startSilent();
    _conversation->cleanupForModuleTransition();
    EXPECT_FLOAT_EQ(1, fade.opacity());
    EXPECT_FALSE(fade.heldForDialog());
}

TEST_F(ConversationTest, bark_consumes_hold_even_when_script_lock_rejects_reveal) {
    auto &fade = _game->globalFade();
    fade.request(GlobalFade::Direction::Out);
    fade.holdForDialog();
    fade.lockUntilScript();
    _conversation->start(makeOneLinerDialog("", ""), nullptr);
    EXPECT_EQ(1, _conversation->barkCount());
    EXPECT_FALSE(fade.heldForDialog());
    EXPECT_TRUE(fade.locked());
    EXPECT_FLOAT_EQ(1, fade.opacity());
}

// The Sand People guard's conversation (K1 tat20_09first_01): the reply leads
// first to an interjection spoken by HK-47, with no condition script, then to
// the line for a party without its translator. With no HK-47 about, the
// interjection is passed over and the second line plays.
std::shared_ptr<Dialog> makeInterjectionDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "interjection_test";
    dialog->entries.resize(2);
    dialog->replies.resize(1);
    for (int index : {0, 1}) {
        Dialog::EntryReplyLink startLink;
        startLink.index = index;
        dialog->startEntries.push_back(startLink);
    }
    dialog->entries[0].text = "interjection";
    dialog->entries[0].speaker = "HK47";
    dialog->entries[0].delay = 100;
    dialog->entries[1].text = "no translator";
    dialog->entries[1].delay = 100;
    for (auto &entry : dialog->entries) {
        Dialog::EntryReplyLink replyLink;
        replyLink.index = 0;
        entry.replies.push_back(replyLink);
    }
    dialog->replies[0].text = "Continue";
    return dialog;
}

TEST_F(ConversationTest, an_entry_whose_speaker_is_absent_is_passed_over) {
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_)).WillRepeatedly(Return(nullptr));

    _conversation->start(makeInterjectionDialog(), nullptr);

    EXPECT_EQ("no translator", _conversation->currentText());
}

// The same after a reply, which is where the Sand People guard's dialogue
// itself leads to the interjection: the reply links to the interjection first
// and the translator-less line second, neither with a condition.
TEST_F(ConversationTest, an_entry_after_a_reply_whose_speaker_is_absent_is_passed_over) {
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_)).WillRepeatedly(Return(nullptr));
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "interjection_after_reply_test";
    dialog->entries.resize(3);
    dialog->replies.resize(2);
    Dialog::EntryReplyLink startLink;
    startLink.index = 0;
    dialog->startEntries.push_back(startLink);
    dialog->entries[0].text = "opening";
    dialog->entries[0].delay = 100;
    dialog->entries[1].text = "interjection";
    dialog->entries[1].speaker = "HK47";
    dialog->entries[1].delay = 100;
    dialog->entries[2].text = "no translator";
    dialog->entries[2].delay = 100;
    Dialog::EntryReplyLink toReply;
    toReply.index = 0;
    dialog->entries[0].replies.push_back(toReply);
    dialog->replies[0].text = "Continue";
    for (int index : {1, 2}) {
        Dialog::EntryReplyLink link;
        link.index = index;
        dialog->replies[0].entries.push_back(link);
    }
    for (int index : {1, 2}) {
        Dialog::EntryReplyLink link;
        link.index = 1;
        dialog->entries[index].replies.push_back(link);
    }
    dialog->replies[1].text = "Done";

    _conversation->start(dialog, nullptr);
    _conversation->update(1.0f);
    _conversation->update(100.0f);
    _conversation->pickReplyForTest(0);
    _conversation->update(0.0f);
    _conversation->update(0.0f);

    EXPECT_EQ("no translator", _conversation->currentText());
}

TEST_F(ConversationTest, an_entry_whose_speaker_is_present_plays) {
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_)).WillRepeatedly(Return(nullptr));
    // The owner itself carries the speaker's tag: the speaker is found.
    auto translator = _game->newCreature();
    translator->setTag("HK47");

    _conversation->start(makeInterjectionDialog(), translator);

    EXPECT_EQ("interjection", _conversation->currentText());
}

// An entry with text of its own and one without both take the next part.
// Past the last part an entry shows its own text, here none.
TEST_F(ConversationTest, each_entry_shows_the_next_part_of_a_line_cut_at_hashes) {
    const auto &shown = playLines({"A ## B ## C", "", "own text", ""});

    EXPECT_EQ(shown, (std::vector<std::string> {"A", "B", "C", ""}));
}

TEST_F(ConversationTest, an_entry_past_the_last_part_cuts_its_own_line) {
    const auto &shown = playLines({"A ## B", "", "C ## D", ""});

    EXPECT_EQ(shown, (std::vector<std::string> {"A", "B", "C", "D"}));
}

// Further spaces stay, and hashes at the end of a line leave no part after
// them.
TEST_F(ConversationTest, hashes_take_one_character_from_either_side_with_them) {
    const auto &shown = playLines({"X ##   ## Y ##", "", "", "own text"});

    EXPECT_EQ(shown, (std::vector<std::string> {"X", " ", "Y", "own text"}));
}

TEST_F(ConversationTest, a_line_is_left_whole_when_a_part_would_start_with_hashes) {
    const auto &shown = playLines({"A ## ## B", "", "## C", ""});

    EXPECT_EQ(shown, (std::vector<std::string> {"A ## ## B", "", "## C", ""}));
}

TEST_F(ConversationTest, a_line_of_more_than_eight_parts_is_left_whole) {
    const std::string nine = "1 ## 2 ## 3 ## 4 ## 5 ## 6 ## 7 ## 8 ## 9";
    const std::string eight = "1 ## 2 ## 3 ## 4 ## 5 ## 6 ## 7 ## 8";

    const auto &shown = playLines({nine, eight, "", "", "", "", "", "", ""});

    EXPECT_EQ(shown, (std::vector<std::string> {nine, "1", "2", "3", "4", "5", "6", "7", "8"}));
}

// The dialogue screen's own update, over a mock GUI.
class FadingDialogGUI : public DialogGUI {
public:
    FadingDialogGUI(Game &game, ServicesView &services) :
        DialogGUI(game, services) {
        auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
        // The bars of the letterbox.
        _bar = std::make_shared<gui::Label>(*gui, services.scene.graphs, services.graphics, services.resource);
        ON_CALL(*gui, findControl(_)).WillByDefault(Return(_bar));
        _gui = std::move(gui);
    }

    float fadeAlpha() const { return entryFade().alpha; }
    int entries {0};

private:
    std::shared_ptr<gui::Label> _bar;

    void onStart() override {}
    void onFinish() override {}
    void onLoadEntry() override { ++entries; }
    void onEntryEnded() override {}
    void setMessage(std::string) override {}
    void setReplyLines(std::vector<std::string>) override {}
};

TEST_F(ConversationTest, the_fade_of_a_line_has_moved_on_by_the_time_the_line_is_first_drawn) {
    struct Fade {
        int type;
        float length;
        float alpha;
    };
    // To the colour and away from it, at once, and away from it in the tenth
    // of a second a fade starts with.
    for (const Fade &fade : {Fade {1, 0.0f, 1.0f}, Fade {4, 0.0f, 1.0f}, Fade {3, 0.0f, 0.0f}, Fade {3, 0.1f, 0.0f}}) {
        SCOPED_TRACE(testing::Message() << "type " << fade.type << ", length " << fade.length);
        auto dialog = makeLineDialog({"first", "second", "third"});
        dialog->entries[1].fadeType = fade.type;
        dialog->entries[1].fadeLength = fade.length;
        FadingDialogGUI gui(*_game, _engine.services());
        gui.start(dialog, nullptr);
        for (int i = 0; i < 10 && gui.entries < 2; ++i) {
            gui.update(1.0f);
        }
        ASSERT_EQ(2, gui.entries);

        EXPECT_FLOAT_EQ(fade.alpha, gui.fadeAlpha());
    }
}

TEST_F(ConversationTest, parts_left_waiting_end_with_the_conversation) {
    playLines({"A ## B ## C", ""});

    const auto &shown = playLines({"next", ""});

    EXPECT_EQ(shown, (std::vector<std::string> {"A", "B", "next", ""}));
}

TEST_F(ConversationTest, the_dialogue_list_keeps_the_part_each_entry_showed) {
    EXPECT_CALL(_engine.resourceModule().scripts(), get(_)).WillRepeatedly(Return(nullptr));
    auto speaker = _game->newCreature();

    playLines({"A ## B", ""}, speaker);

    std::vector<std::string> logged;
    for (const auto &line : _game->messageLog().dialogEntries()) {
        logged.push_back(line.text);
    }
    EXPECT_EQ(logged, (std::vector<std::string> {"A", "B"}));
}

} // namespace

namespace {

// A conversation whose replies are listed in a real list, over the whole of a
// real GUI.
class ListedConversation : public TestConversation {
public:
    ListedConversation(Game &game, TestEngine &engine) :
        TestConversation(game, engine.services()),
        _tooltip(engine.options().graphics) {
        auto &options = engine.options().graphics;
        auto &services = engine.services();
        auto gui = std::make_shared<gui::GUI>(options, services.scene.graphs, services.graphics, services.resource, _clock, _tooltip);
        gui->setResolution(options.width, options.height);
        auto extent = Gff::Builder()
                          .field(Gff::Field::newInt("WIDTH", options.width))
                          .field(Gff::Field::newInt("HEIGHT", options.height))
                          .build();
        gui->load(*Gff::Builder()
                       .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                       .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                       .field(Gff::Field::newStruct("EXTENT", std::move(extent)))
                       .field(Gff::Field::newList("CONTROLS", {}))
                       .build());

        generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(gui::ControlType::ListBox);
        definition.EXTENT = {100, 0, 0, 100};
        generated::GUI_CONTROLS_PROTOITEM row;
        row.CONTROLTYPE = static_cast<int>(gui::ControlType::Button);
        row.EXTENT = {20, 0, 0, 100};
        definition.PROTOITEM = std::move(row);
        _list = std::make_shared<gui::ListBox>(*gui, services.scene.graphs, services.graphics, services.resource);
        _list->load(definition, false);
        _list->setOnItemClick([this](const std::string &item) { pickReply(std::stoi(item)); });
        gui->addControlToFront(_list, gui::IGUI::ControlCoordinates::Screen);
        setGUIForTest(std::move(gui));
    }

    void update(float dt) override { Conversation::update(dt); }

    bool listsReplies() const { return _list->getItemCount() > 0; }
    int chosenReplies() const { return _chosenReplies; }

protected:
    std::shared_ptr<gui::ListBox> replyList() const override { return _list; }

    void setReplyLines(std::vector<std::string> lines) override {
        _list->clearItems();
        for (size_t i = 0; i < lines.size(); ++i) {
            gui::ListBox::Item item;
            item.tag = std::to_string(i);
            item.text = lines[i];
            _list->addItem(std::move(item));
        }
        _list->setSelectedItemIndex(lines.empty() ? -1 : 0);
    }

    void onLoadEntry() override {
        _list->clearItems();
        TestConversation::onLoadEntry();
    }

    void onReplyPicked(const Dialog::EntryReply &) override { ++_chosenReplies; }

private:
    gui::GUIClock _clock;
    gui::Tooltip _tooltip;
    std::shared_ptr<gui::ListBox> _list;
    int _chosenReplies {0};
};

// Input that reaches a conversation through the game, on the real clock.
class ConversationInputTest : public ConversationTest {
protected:
    void SetUp() override {
        ConversationTest::SetUp();
        auto listed = std::make_unique<ListedConversation>(*_game, _engine);
        _listed = listed.get();
        _conversation = std::move(listed);
        clock().now = 10'000'000;
        ON_CALL(_engine.resourceModule().movies(), exists("scene")).WillByDefault(Return(true));
    }

    void TearDown() override {
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::None));
        TestGameModule::setConversation(*_game, nullptr);
    }

    // Lines that lead from one to the next, and the last to a choice of two
    // replies, which lead to a line of their own.
    std::shared_ptr<Dialog> linesThenReplies(size_t lines) {
        auto dialog = makeLineDialog(std::vector<std::string>(lines + 1, "line"));
        for (auto &entry : dialog->entries) {
            entry.delay = 100;
        }
        dialog->skippable = true;
        auto &choice = dialog->replies[lines - 1];
        choice.text = "Answer";
        dialog->entries[lines - 1].replies.push_back(dialog->entries[lines - 1].replies.front());
        return dialog;
    }

    void show(const std::shared_ptr<Dialog> &dialog) {
        _conversation->start(dialog, nullptr);
        attachConversation(Game::Screen::Conversation);
        _game->setInputClass(InputClass::Dialog);
    }

    MockClock &clock() { return static_cast<MockClock &>(_engine.services().system.clock); }
    void wait(uint64_t millis) { clock().now += millis * 1000; }
    void frame() { _conversation->update(0.0f); }

    void press() { _game->handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, 50, 10})); }
    void release() { _game->handle(input::Event::newMouseButtonUp({input::MouseButton::Left, false, 1, 50, 10})); }
    void click() {
        press();
        frame();
        release();
        frame();
    }
    void key(input::KeyCode code, bool repeat = false) {
        _game->handle(input::Event::newKeyDown({true, code, 0, repeat}));
        frame();
    }

    ListedConversation *_listed {nullptr};
};

} // namespace

TEST_F(ConversationInputTest, the_release_of_a_click_that_skipped_a_line_leaves_the_movie_after_it_playing) {
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(_engine.resourceModule().movies(), get("scene")).WillByDefault(Return(movie));
    show(linesThenReplies(2));
    wait(1000);
    press();
    frame();
    ASSERT_EQ(2, _listed->entryLoadCount());
    _game->playVideo("scene");
    wait(1000);

    EXPECT_CALL(*movie, finish()).Times(0);
    release();
    Mock::VerifyAndClearExpectations(movie.get());

    // A click of its own ends it.
    EXPECT_CALL(*movie, finish());
    press();
    release();
}

TEST_F(ConversationInputTest, a_click_skips_a_line_from_a_tenth_of_a_second_after_it_comes_up) {
    show(linesThenReplies(3));

    wait(99);
    click();
    // The early click is dropped, not kept for later.
    wait(1000);
    frame();
    EXPECT_EQ(1, _listed->entryLoadCount());

    click();
    ASSERT_EQ(2, _listed->entryLoadCount());
    // Quick clicks skip one line each.
    wait(100);
    click();
    EXPECT_EQ(3, _listed->entryLoadCount());
}

TEST_F(ConversationInputTest, a_held_button_skips_one_line_and_its_release_chooses_no_reply) {
    show(linesThenReplies(1));
    wait(100);
    press();
    frame();
    ASSERT_TRUE(_listed->listsReplies());

    wait(1000);
    frame();
    release();

    EXPECT_EQ(0, _listed->chosenReplies());
}

TEST_F(ConversationInputTest, a_click_chooses_a_reply_from_half_a_second_after_the_replies_are_listed) {
    show(linesThenReplies(1));
    wait(100);
    click();
    // Listed at once.
    ASSERT_TRUE(_listed->listsReplies());

    // A press that comes too soon does nothing, however late its release.
    wait(499);
    press();
    wait(1000);
    release();
    frame();
    EXPECT_EQ(0, _listed->chosenReplies());

    click();
    EXPECT_EQ(1, _listed->chosenReplies());
    // The click that chose the reply leaves the line it leads to alone.
    EXPECT_EQ(2, _listed->entryLoadCount());
    EXPECT_FALSE(_listed->listsReplies());
}

TEST_F(ConversationInputTest, a_click_chooses_a_reply_at_half_a_second) {
    show(linesThenReplies(1));
    wait(100);
    click();
    wait(500);
    click();
    EXPECT_EQ(1, _listed->chosenReplies());
}

TEST_F(ConversationInputTest, a_reply_taken_without_a_choice_starts_no_wait_of_its_own) {
    auto dialog = linesThenReplies(2);
    dialog->replies[0].delay = 100;
    dialog->replies[0].waitFlags = Dialog::WaitFlags::waitSoundFinish;
    show(dialog);
    wait(100);
    click();
    // The reply holds the next line back.
    ASSERT_EQ(1, _listed->entryEndCount());
    ASSERT_EQ(1, _listed->entryLoadCount());

    click();

    EXPECT_EQ(2, _listed->entryLoadCount());
}

TEST_F(ConversationInputTest, clicks_leave_a_line_that_cannot_be_skipped_alone) {
    auto dialog = linesThenReplies(2);
    dialog->skippable = false;
    show(dialog);
    wait(1000);
    click();
    EXPECT_EQ(1, _listed->entryLoadCount());
}

TEST_F(ConversationInputTest, a_click_while_paused_skips_the_line_once_the_conversation_resumes) {
    show(linesThenReplies(2));
    _listed->pause();
    wait(100);
    click();
    EXPECT_EQ(1, _listed->entryLoadCount());

    _listed->resume();
    frame();
    EXPECT_EQ(2, _listed->entryLoadCount());
}

TEST_F(ConversationInputTest, a_line_just_shown_holds_no_click_back_from_the_movie_after_it) {
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(_engine.resourceModule().movies(), get("scene")).WillByDefault(Return(movie));
    show(linesThenReplies(2));
    _game->playVideo("scene");

    EXPECT_CALL(*movie, finish());
    press();
    release();
}

TEST_F(ConversationInputTest, return_skips_lines_at_once_and_waits_to_choose_a_reply) {
    show(linesThenReplies(2));
    key(input::KeyCode::Return);
    // A held key skips one line.
    key(input::KeyCode::Return, true);
    ASSERT_EQ(2, _listed->entryLoadCount());
    key(input::KeyCode::Return);
    ASSERT_TRUE(_listed->listsReplies());

    wait(499);
    key(input::KeyCode::Return);
    EXPECT_EQ(0, _listed->chosenReplies());
    wait(1);
    key(input::KeyCode::Return);
    EXPECT_EQ(1, _listed->chosenReplies());
}

TEST_F(ConversationInputTest, a_number_key_chooses_a_reply_at_once) {
    show(linesThenReplies(1));
    key(input::KeyCode::Return);
    key(input::KeyCode::Key1);
    EXPECT_EQ(1, _listed->chosenReplies());
}

TEST_F(ConversationInputTest, a_button_held_while_a_key_chooses_a_reply_leaves_the_movie_after_it_playing) {
    auto movie = std::make_shared<NiceMock<movie::MockMovie>>();
    ON_CALL(_engine.resourceModule().movies(), get("scene")).WillByDefault(Return(movie));
    show(linesThenReplies(1));
    key(input::KeyCode::Return);
    wait(500);
    press();
    key(input::KeyCode::Key1);
    ASSERT_EQ(1, _listed->chosenReplies());
    _game->playVideo("scene");

    EXPECT_CALL(*movie, finish()).Times(0);
    release();
}

TEST_F(ConversationInputTest, a_button_held_since_the_replies_before_chooses_no_reply) {
    auto dialog = linesThenReplies(1);
    // The line the replies lead to lists them again.
    dialog->entries[1].replies = dialog->entries[0].replies;
    show(dialog);
    key(input::KeyCode::Return);
    wait(500);
    press();
    key(input::KeyCode::Key1);
    key(input::KeyCode::Return);
    ASSERT_TRUE(_listed->listsReplies());
    ASSERT_EQ(1, _listed->chosenReplies());

    release();
    frame();

    EXPECT_EQ(1, _listed->chosenReplies());
}
