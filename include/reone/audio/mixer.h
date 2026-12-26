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

#include <chrono>
#include <functional>
#include <set>

#include "arbiter.h"
#include "feed.h"
#include "options.h"
#include "source.h"
#include "types.h"

namespace reone {

namespace audio {

class AudioClip;
class IContext;
class IPendingClip;

/**
 * A pitch strayed at random by \p variance, taken within 0 to 1: up by up to
 * the variance on one draw in two, down by up to half of it on the other; 1
 * without a variance.
 */
float randomPitch(float variance);

/** How much of a sound at a position is blocked from a listener at another, from 0 to 1. */
using ObstructionTest = std::function<float(const glm::vec3 &source, const glm::vec3 &listener)>;

class IAudioMixer {
public:
    virtual ~IAudioMixer() = default;

    virtual void render() = 0;
    virtual void stop(AudioType type) = 0;
    virtual void stopAll() = 0;
    /**
     * Holds every sound while a movie plays, or lets them go on. Movie audio
     * and the source that plays through the movie keep playing; every other
     * source, music included, waits paused, and a source started while sounds
     * are held starts held.
     *
     * @param held whether sounds are held for a movie
     * @param playingThrough the source that keeps playing when the hold
     *        begins; none for a movie that holds every sound
     */
    virtual void setSoundsHeldForMovie(bool held, const std::shared_ptr<AudioSource> &playingThrough) = 0;
    /**
     * Pauses the sources playing now, apart from those in one of the kept
     * priority groups. Until resumeSources, a source started later starts
     * paused unless it is in a kept group.
     */
    virtual void pauseSources(const std::set<int> &keptGroups) = 0;
    /** Resumes the sources pauseSources paused, and lets new sources play. */
    virtual void resumeSources() = 0;
    /** Sets the priority groups' rows, by group. */
    virtual void setPriorityGroups(std::vector<PriorityGroup> groups) = 0;
    /**
     * Sets the priority groups whose sources play on streamed voices, as the
     * game streams music, ambience and speech; the others play on positional
     * or 2D voices.
     */
    virtual void setStreamedGroups(std::set<int> groups) = 0;
    /** Sets the priority groups whose sources never reach the reverb, as barks keep dry. */
    virtual void setDryGroups(std::set<int> groups) = 0;
    /**
     * Whether the room's environment reaches unstreamed positional sources.
     * A room of GENERIC's type keeps them dry. Sources already playing take
     * it at once.
     */
    virtual void setRoomReverb(bool reverb) = 0;
    /**
     * Renders the rooms' environments, obstruction and air absorption, or
     * with \p on false none of them. Sources already playing take it at
     * once; with it back on, their obstruction is found again and eases in
     * from none.
     */
    virtual void setEffectsOn(bool on) = 0;
    /**
     * Sets how positional sources are found obstructed: as each one starts,
     * and again once it or the listener has moved, or the obstructions were
     * invalidated, as a budget of tests a second allows. A source takes its
     * first obstruction at once and eases to each later one.
     */
    virtual void setObstructionTest(ObstructionTest test) = 0;
    /** Marks every source's obstruction out of date, for when what lies between the sources and the listener has changed. */
    virtual void invalidateObstruction() = 0;
    /** Sets the priority groups whose 2D and streamed sources the room's ambient scale reaches. */
    virtual void setAmbientGroups(std::set<int> groups) = 0;
    /**
     * Eases the ambient scale towards \p scale over a second, from wherever
     * it is now. It scales the gain of the ambient groups' 2D and streamed
     * sources.
     */
    virtual void setAmbientScale(float scale) = 0;
    /** Sets the ambient scale to \p scale at once, ending any easing under way. */
    virtual void jumpAmbientScale(float scale) = 0;
    /** The row of priority group \p group. */
    virtual PriorityGroup priorityGroup(int group) const = 0;
    /**
     * Pauses the sources while the window has lost focus, and a source
     * started meanwhile starts paused. An unstreamed source playing in a
     * group the sound mode in force keeps plays on; streams and movie audio
     * wait with the rest. Regaining focus resumes them, apart from those a
     * sound mode or a movie holds.
     */
    virtual void setFocusLost(bool lost) = 0;
    /** Fades every sound out over half a second, or back in. */
    virtual void setMuted(bool muted) = 0;
    /**
     * Sets the volume of one kind of audio, from 0 to AudioOptions::kMaxVolume,
     * and applies it to the sources of that kind, those already playing and
     * those to come. The volume is kept in the options.
     */
    virtual void setVolume(AudioType type, int volume) = 0;
    /**
     * Sets the music's volume, from 0 to 1, in place of the music volume the
     * options keep, until that is next set. Music already playing takes it at
     * once. The options are not changed.
     */
    virtual void setMusicVolume(float volume) = 0;
    /**
     * Ducks music and the sounds of \p groups to a fifth of their volume, or
     * lifts the ducking. Sources already playing take it at once.
     */
    virtual void setDucked(bool ducked, const std::set<int> &groups) = 0;

    /**
     * Starts a source in its priority group: the group's volume scales its
     * gain, a positional source falls off over the group's distances unless
     * it has its own, and the pitch strays at random by the group's playback
     * variance unless the source has its own. Under a sound mode it starts paused unless the
     * mode keeps its group. A positional one-shot that starts beyond its
     * distance from the listener is not played; a looping one waits paused
     * until the listener comes within it. Its group's room and the voices
     * are shared as SourceArbiter tells: a one-shot without room or a voice
     * is not played, and a loop without them waits paused. A source not
     * played has no OpenAL source.
     *
     * @param group the source's priority group; none for movie audio
     * @param distances the positional source's own distances, which take the
     *        place of its group's
     * @param pitchVariance how far at random the source strays in pitch, in
     *        place of its group's playback variance: up by up to this
     *        fraction, or down by up to half of it, at most 1; none takes the
     *        group's
     * @return the source, played or not, or none when there is no clip to play
     */
    virtual std::shared_ptr<AudioSource> play(
        std::shared_ptr<AudioClip> clip,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) = 0;

    /**
     * As play, for a clip still being decoded: the source starts at once and
     * is heard once the clip comes (see AudioSource). A clip whose decoding
     * has already ended plays as play would play it.
     *
     * @return the source, played or not, or none when there is no clip to play
     */
    virtual std::shared_ptr<AudioSource> playPending(
        std::shared_ptr<IPendingClip> pending,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) = 0;

    /**
     * Plays a sound decoded as it plays, as play tells. The mixer's feed
     * keeps it in sound from then on, whatever the thread that renders the
     * mixer is doing. That thread still decides everything about it, and
     * learns at a render that it has ended. With AudioOptions::stepped each
     * render keeps it in sound.
     *
     * @return the source, played or not, or none when there is no clip to play
     */
    virtual std::shared_ptr<AudioSource> playIncremental(
        std::shared_ptr<IncrementalClip> clip,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) = 0;
};

class AudioMixer : public IAudioMixer, boost::noncopyable {
public:
    /** What the mixer reads the time from. */
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    AudioMixer(AudioOptions &options, IContext &context, Clock clock = std::chrono::steady_clock::now) :
        _options(options),
        _context(context),
        _clock(std::move(clock)) {
        _arbiter.setVoiceCounts(options.voices2D, options.voices3D);
    }

    /**
     * Ends the moving on of sounds decoded as they play before anything
     * they play through goes: the device, and whatever decodes them. A
     * source still held elsewhere is left ended.
     */
    ~AudioMixer() override;

    void render() override;
    void stop(AudioType type) override;
    void stopAll() override;
    void setSoundsHeldForMovie(bool held, const std::shared_ptr<AudioSource> &playingThrough) override;
    void pauseSources(const std::set<int> &keptGroups) override;
    void resumeSources() override;
    void setPriorityGroups(std::vector<PriorityGroup> groups) override;
    void setStreamedGroups(std::set<int> groups) override;
    void setDryGroups(std::set<int> groups) override;
    void setRoomReverb(bool reverb) override;
    void setEffectsOn(bool on) override;
    void setObstructionTest(ObstructionTest test) override;
    void invalidateObstruction() override;
    void setAmbientGroups(std::set<int> groups) override;
    void setAmbientScale(float scale) override;
    void jumpAmbientScale(float scale) override;
    PriorityGroup priorityGroup(int group) const override;
    void setFocusLost(bool lost) override;
    void setMuted(bool muted) override;
    void setVolume(AudioType type, int volume) override;
    void setMusicVolume(float volume) override;
    void setDucked(bool ducked, const std::set<int> &groups) override;

    std::shared_ptr<AudioSource> play(
        std::shared_ptr<AudioClip> clip,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) override;

    std::shared_ptr<AudioSource> playPending(
        std::shared_ptr<IPendingClip> pending,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) override;

    std::shared_ptr<AudioSource> playIncremental(
        std::shared_ptr<IncrementalClip> clip,
        AudioType type,
        std::optional<int> group,
        float gain = 1.0f,
        bool loop = false,
        std::optional<glm::vec3> position = std::nullopt,
        std::optional<SoundDistances> distances = std::nullopt,
        std::optional<float> pitchVariance = std::nullopt) override;

private:
    struct ActiveSource {
        std::shared_ptr<AudioSource> source;
        AudioType type {AudioType::Sound};
        /** The priority group a sound mode keeps or pauses the source by, if it is in one. */
        std::optional<int> group;
        /** Paused by a sound mode. */
        bool modePaused {false};
        /** Paused while the window has lost focus. */
        bool focusPaused {false};
        /** Held while a movie plays. */
        bool movieHeld {false};
        /** A looping positional source waiting for the listener to come within its distance. */
        bool outOfRange {false};
        /** Its id with the arbiter; none for a source in no group, or one the arbiter has let go. */
        std::optional<uint32_t> slotId;
        /** The gain asked for at play, before the volume of its kind. */
        float gain {1.0f};
        /** The source was played at a position. */
        bool positional {false};
        /** The distances a positional source falls off over; none for a 2D one. */
        std::optional<SoundDistances> distances;
        /** The source works out its own falloff, in place of OpenAL's (see streamedFalloff). */
        bool ownFalloff {false};
        /** Its own falloff, taken into its gain; 1 for a source without one. */
        float falloff {1.0f};
        /** The obstruction it is heard with, and the one last found, which it eases towards. */
        float obstruction {0.0f};
        float obstructionTarget {0.0f};
        /** Where it and the listener were when its obstruction was last found. */
        glm::vec3 obstructedAt {0.0f};
        glm::vec3 obstructedListener {0.0f};
        /** Its obstruction is to be found again whether or not anything has moved. */
        bool obstructionInvalid {true};
    };

    AudioOptions &_options;
    IContext &_context;
    Clock _clock;

    /**
     * Moves the sounds decoded as they play on. Its thread starts with the
     * first of them. Each such source holds it too, so one that outlives
     * the mixer is still let go of safely; the mixer stops the feed as it
     * goes, so that no such source is moved on after it.
     */
    std::shared_ptr<IncrementalFeed> _feed {std::make_shared<IncrementalFeed>()};
    std::vector<ActiveSource> _sources;
    /** Shares the groups' room and the voices among the sources in a group. */
    SourceArbiter _arbiter;
    std::set<int> _streamedGroups;
    std::set<int> _dryGroups;
    /** See setRoomReverb. */
    bool _roomReverb {false};
    /** See setEffectsOn. */
    bool _effectsOn {true};
    ObstructionTest _obstructionTest;
    /** The source whose obstruction is worked out next. */
    size_t _nextObstructed {0};
    /** Obstruction tests the budget has accrued and not yet spent. */
    float _obstructionBudget {0.0f};
    /** The device was there at the last render, so the sources were heard. */
    bool _heard {true};
    /** When the mixer last rendered; none before the first render, and after focus is lost or regained. */
    std::optional<std::chrono::steady_clock::time_point> _lastRendered;
    std::set<int> _ambientGroups;
    /** The ambient scale now, and where its easing started from and is going. */
    float _ambientScale {1.0f};
    float _ambientScaleFrom {1.0f};
    float _ambientScaleTo {1.0f};
    /** When the easing under way started; none once it has ended. */
    std::optional<std::chrono::steady_clock::time_point> _ambientScaleStart;
    bool _soundsHeldForMovie {false};
    /** The priority groups the sound mode in force keeps playing; none without a mode. */
    std::optional<std::set<int>> _modeKeptGroups;
    /** The window has lost focus, so the sources are paused and new ones start paused. */
    bool _focusLost {false};
    /** Sound is faded out, or fading out. */
    bool _muted {false};
    /** The music's volume a script set, while it stands in for the options'. */
    std::optional<float> _musicVolume;
    /** Music and the sounds of _duckedGroups play ducked. */
    bool _ducked {false};
    std::set<int> _duckedGroups;
    /** When the fade setMuted began started; none once it has ended. */
    std::optional<std::chrono::steady_clock::time_point> _fadeStart;

    /**
     * The gain a source plays at: the volume of its kind times its priority
     * group's volume and the gain asked for, and for an ambient one the
     * ambient scale, weighed by the 2D3D bias. A positional source raises
     * that to a power below one, so it rises steeply at first; the others
     * keep it linear.
     */
    float gainByType(AudioType type, float gain, bool positional, std::optional<int> group) const;
    /** The gain a source plays at now: gainByType, with its own falloff. */
    float sourceGain(const ActiveSource &active) const;
    /**
     * A streamed positional source's falloff: from full at its full volume
     * distance down a straight line to nothing at its cutoff, a little
     * quieter behind the listener, all raised to the positional gain
     * exponent.
     */
    float streamedFalloff(const ActiveSource &active) const;
    /** Works out again the falloff of each source that has its own. */
    void renderFalloff();
    /** The sources of \p type take its volume. */
    void applyVolume(AudioType type);
    /** How much of a source reaches the reverb, as a send gain from 0 to 1. */
    float reverbSend(const ActiveSource &active) const;
    bool isStreamed(const ActiveSource &active) const;
    /** Works out how obstructed a positional source is now, and with \p jump hears it so at once. */
    void obstruct(ActiveSource &active, bool jump);
    /** Whether obstruction is heard: the effects are on and the device renders it. */
    bool rendersObstruction() const;
    /** Whether a source's obstruction is out of date: it or the listener has moved, or it was invalidated. */
    bool isObstructionStale(const ActiveSource &active, const glm::vec3 &listener) const;
    /** Works out again how obstructed the stale sources are, as far as \p seconds of budget allow. */
    void refreshObstruction(float seconds);
    /** Eases each source's obstruction towards the one last found, over \p seconds. */
    void renderObstruction(float seconds);
    /** Whether the ambient scale reaches a source: a 2D or streamed one in an ambient group. */
    bool isAmbient(bool positional, std::optional<int> group) const;
    /** Moves the ambient scale along its easing, and gives it to the ambient sources. */
    void renderAmbientScale();
    /** Gives the ambient scale now to the ambient sources. */
    void applyAmbientScale();
    /** Resumes a source that nothing holds paused any more. */
    void resumeIfFree(ActiveSource &active);
    /** The arbiter holds the source back: it waits for room or a voice, or is out of range. */
    bool heldBySlot(const ActiveSource &active) const;
    /** Lets the arbiter go of the source. */
    void release(ActiveSource &active);
    /**
     * Tells the arbiter which sources their owners keep, and lets go of those
     * stopped since the last render.
     */
    void syncArbiter();
    /** Stops, pauses or resumes the sources the arbiter has changed. */
    void applyChanges(const std::vector<SlotChange> &changes);
    /**
     * Holds or ends a positional source the listener at \p listener is beyond
     * the distance of, and resumes a held one it is within again.
     *
     * @return false when the source has ended
     */
    bool updateRange(ActiveSource &active, const glm::vec3 &listener);
    /** Sets the overall gain from the fade under way. */
    void renderFade();
    /** Has the sound follow the device; while there is none, the sources go on unheard for \p seconds. */
    void renderDevice(float seconds);
    /**
     * Starts a source of \p clip, or of \p pending or \p incremental when
     * there is no clip, as play tells.
     */
    std::shared_ptr<AudioSource> start(
        std::shared_ptr<AudioClip> clip,
        std::shared_ptr<IPendingClip> pending,
        std::shared_ptr<IncrementalClip> incremental,
        AudioType type,
        std::optional<int> group,
        float gain,
        bool loop,
        std::optional<glm::vec3> position,
        std::optional<SoundDistances> distances,
        std::optional<float> pitchVariance);
};

} // namespace audio

} // namespace reone
