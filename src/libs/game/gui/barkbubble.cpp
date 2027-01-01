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

#include "reone/game/gui/barkbubble.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>

#include "reone/audio/source.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/graphics/font.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/** How far inside the bubble its text is placed from each side, in layout pixels. */
static constexpr int kTextInset = 5;
/** The bark shows while the party leader is within 6 m of its speaker: the distance squared. */
static constexpr float kBarkRangeSquared = 36.0f;
/** A frame this long or longer, in seconds, takes nothing off a bark's time. */
static constexpr float kLongFrameSeconds = 1.5f;

void BarkBubble::preload(IGUI &gui) {
    GameGUI::preload(gui);
    // Laid out on the HUD's canvas, so the bubble keeps its size and place
    // against the HUD. A controller's layout has a canvas of its own.
    gui.setResolution(kHUDCanvasWidth, kHUDCanvasHeight);
    gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
}

void BarkBubble::onGUILoaded() {
    bindControls();
    place();
    _gui->rootControl().setVisible(false);
    _controls.LBL_BARKTEXT->setVisible(false);
}

void BarkBubble::place() {
    // Unlike the HUD, the bubble's text is placed relative to the bubble.
    // PositionRelativeToCenter otherwise anchors both controls as
    // independent screen-space objects and separates them after scaling.
    float scale = _gui->scale();
    auto &root = _gui->rootControl();
    const auto &rootAuthored = root.authoredExtent();
    Control::Extent rootExtent {
        static_cast<int>(std::lround(rootAuthored.left * scale)),
        static_cast<int>(std::lround(rootAuthored.top * scale)),
        static_cast<int>(std::lround(rootAuthored.width * scale)),
        static_cast<int>(std::lround(rootAuthored.height * scale))};
    // TSL puts the bubble's edges where a script last placed them, at the
    // GUI's scale as the layout's are.
    if (_game.isTSL()) {
        if (_placeX != -1) {
            rootExtent.left = static_cast<int>(std::lround(_placeX * scale));
        }
        if (_placeY != -1) {
            rootExtent.top = static_cast<int>(std::lround(_placeY * scale));
        }
    }
    if (_highestTop) {
        rootExtent.top = std::max(rootExtent.top, *_highestTop);
    }
    // While the minimap does not show, the bubble spans the screen less the
    // safe margin on either side, at the GUI's scale as its left edge is,
    // and wherever it starts it ends that margin short of the right edge,
    // but is never narrower than its layout's width.
    if (!_minimapVisible) {
        const int screenWidth {_game.options().graphics.width};
        const int margin {static_cast<int>(std::lround(kSafeMarginX * scale))};
        const int wide {std::min(screenWidth - 2 * margin, screenWidth - margin - rootExtent.left)};
        rootExtent.width = std::max(rootExtent.width, wide);
    }
    root.setExtent(rootExtent);
    root.setPresentationScale(scale);

    // The text is placed inside the bubble by its inset on every side.
    const int inset {textInset()};
    _controls.LBL_BARKTEXT->setExtent({rootExtent.left + inset,
                                       rootExtent.top + inset,
                                       rootExtent.width - 2 * inset,
                                       rootExtent.height - 2 * inset});
    _controls.LBL_BARKTEXT->setPresentationScale(scale);
}

int BarkBubble::textInset() const {
    return static_cast<int>(std::lround(kTextInset * _gui->scale()));
}

void BarkBubble::setMinimapVisible(bool visible) {
    if (_minimapVisible == visible) {
        return;
    }
    _minimapVisible = visible;
    refit();
}

void BarkBubble::setHighestTop(std::optional<int> screenTop) {
    if (_highestTop == screenTop) {
        return;
    }
    _highestTop = screenTop;
    refit();
}

void BarkBubble::setPlace(int x, int y) {
    if (_placeX == x && _placeY == y) {
        return;
    }
    _placeX = x;
    _placeY = y;
    refit();
}

// A bark under way is measured again in the bubble's new place and width,
// its sound kept.
void BarkBubble::refit() {
    if (!_controls.LBL_BARKTEXT) {
        return;
    }
    place();
    if (_barking) {
        auto voice = _voice;
        setBarkText(_barkText, 0.0f, _speaker, _ignoresDistance);
        _voice = std::move(voice);
    }
}

// A bark ends when its sound stops, or without one when its time is up, and
// the bubble hides once. A long frame leaves the time as it was, so a hitch
// does not end a bark before it is read; in a run of them each after the first
// counts, so the bark still ends when every frame is that slow.
void BarkBubble::update(float dt) {
    const bool longFrame = dt >= kLongFrameSeconds;
    if (!longFrame || _longFrame) {
        _timer.update(dt);
    }
    _longFrame = longFrame;
    if (!_barking) {
        return;
    }
    if (_voice ? !_voice->isPlaying() : _timer.elapsed()) {
        setBarkText("", 0.0f);
    } else {
        updateShown();
    }
}

// A bark with no speaker, or with no leader to measure from, shows. One whose
// speaker is gone doesn't; otherwise the leader must stand within range,
// unless the bark ignores the distance.
bool BarkBubble::speakerInRange() const {
    if (_speaker == script::kObjectInvalid) {
        return true;
    }
    const auto leader = _game.party().getLeader();
    if (!leader) {
        return true;
    }
    const auto speaker = _game.getObjectById(_speaker);
    if (!speaker) {
        return false;
    }
    if (_ignoresDistance || speaker->type() == ObjectType::Module || speaker->type() == ObjectType::Area) {
        return true;
    }
    const glm::vec3 offset = leader->position() - speaker->position();
    return glm::dot(offset, offset) < kBarkRangeSquared;
}

// A bark whose speaker is gone or out of range ends, and doesn't come back
// when the speaker is in range again; its sound plays on.
void BarkBubble::updateShown() {
    if (_barking && !speakerInRange()) {
        _barkText.clear();
        _barking = false;
        _speaker = script::kObjectInvalid;
        _ignoresDistance = false;
    }
    _gui->rootControl().setVisible(_barking);
    _controls.LBL_BARKTEXT->setVisible(_barking);
}

void BarkBubble::setVoice(std::shared_ptr<audio::AudioSource> voice) {
    _voice = voice && voice->isPlaying() ? std::move(voice) : nullptr;
}

void BarkBubble::continueFrom(const BarkBubble &other) {
    _placeX = other._placeX;
    _placeY = other._placeY;
    _barkText = other._barkText;
    _barking = other._barking;
    _speaker = other._speaker;
    _ignoresDistance = other._ignoresDistance;
    _voice = other._voice;
    _timer.reset(other._timer.remaining());
    _longFrame = other._longFrame;
    refit();
}

std::optional<int> BarkBubble::shownBottom() const {
    if (!_barking) {
        return std::nullopt;
    }
    // The bubble is drawn at its extent on the screen.
    const auto &root = _gui->rootControl().extent();
    return root.top + root.height;
}

void BarkBubble::setBarkText(const std::string &text, float duration, uint32_t speaker, bool ignoresDistance) {
    _voice.reset();
    if (text.empty()) {
        _barkText.clear();
        _barking = false;
        _speaker = script::kObjectInvalid;
        _ignoresDistance = false;
        updateShown();
    } else {
        _barkText = text;
        _controls.LBL_BARKTEXT->setTextMessage(text);

        // The bubble is the text's ideal height, the text's border on both
        // sides and a margin high.
        static constexpr int kBubbleMargin = 10;
        auto &root = _gui->rootControl();
        const int textHeight {_controls.LBL_BARKTEXT->idealTextHeight(static_cast<int>(_controls.LBL_BARKTEXT->textLines().size()))};
        const int border {_controls.LBL_BARKTEXT->borderDimension()};

        root.setExtentHeight(textHeight + 2 * border + static_cast<int>(std::lround(kBubbleMargin * _gui->scale())));

        // The text fills the bubble less its inset above and below.
        _controls.LBL_BARKTEXT->setExtentHeight(root.extent().height - 2 * textInset());
        _barking = true;
        _speaker = speaker;
        _ignoresDistance = ignoresDistance;
        updateShown();
    }

    if (duration > 0.0f) {
        _timer.reset(duration);
    }
}

} // namespace game

} // namespace reone
