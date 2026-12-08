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

#include "reone/game/gui/credits.h"

#include <algorithm>
#include <cmath>

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/twodautil.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/font.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/textutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/strings.h"

using namespace reone::graphics;

namespace reone {

namespace game {

// The text is made this far from every edge of the screen, and placed in a
// list this far from every edge. Its size follows the screen height, as
// authored for a 480-pixel-high screen.
static constexpr int kTextInset = 44;
static constexpr int kListInset = 40;
static constexpr float kAuthoredScreenHeight = 480.0f;
// Each row but the last fades in over a second, holds for two, fades out over
// a second and leaves a second of nothing before the next.
static constexpr float kFadeSeconds = 1.0f;
static constexpr float kShownSeconds = 3.0f;
static constexpr float kHiddenSeconds = 2.0f;
// The whole height of the last row's text scrolls past in this many seconds.
static constexpr float kScrollSeconds = 305.0f;

CreditsGUI::CreditsGUI(Game &game, ServicesView &services, bool transparentBackground, std::string music, bool backdrop) :
    GameGUI(game, services),
    _transparentBackground(transparentBackground),
    _backdrop(backdrop),
    _musicResRef(std::move(music)) {
    _resRef = guiResRef("credits");
}

CreditsGUI::~CreditsGUI() {
    // Credits without music have none to stop.
    if (_music) {
        _music->stop();
    }
    _game.areaMusic().fadeDialogAmbientTrack();
}

void CreditsGUI::onGUILoaded() {
    if (_backdrop) {
        loadBackground(BackgroundType::Menu);
    }
    // The text takes the colour of the credits list's rows.
    auto list = findControl<gui::ListBox>("LB_CREDITS");
    _textColor = list->protoItem().text().color;
    const auto &options = _game.options().graphics;
    list->setExtent({kListInset, kListInset, options.width - 2 * kListInset, options.height - 2 * kListInset});
    const auto rows = list->getRowsArea();
    // The text is drawn in the list's place, so the GUI draws only the
    // backdrop.
    list->setVisible(false);
    _font = gui::Control::findFont(_services.resource.fonts, "fnt_credits", _gui->smallFonts());
    if (!_font) {
        throw resource::ResourceNotFoundException("Credits font not found: fnt_credits");
    }
    auto table = getRequiredTwoDA(_services.resource.twoDas, "credits");
    for (int row = 0; row < table->getRowCount(); ++row) {
        _strRefs.push_back(table->getInt(row, "name"));
    }
    // A row placed in the list stands the padding in from the room's left
    // and top, as wide as the room less the padding on both sides. It fills
    // the room's height less the padding on both sides when its own height
    // and the padding fit in the room, else it keeps its own height.
    const int padding {static_cast<int>(static_cast<float>(list->padding()) * list->layoutScale())};
    const int madeHeight {options.height - 2 * kTextInset};
    const int placedHeight {madeHeight + padding <= rows.height ? rows.height - 2 * padding : madeHeight};
    _textRegion = {rows.left + padding, rows.top + padding, rows.width - 2 * padding, placedHeight};
    // The scrolling row's blank lines fill the height the text has before
    // that row is placed: placed by an earlier row, or as made.
    _blankLinesHeight = _strRefs.size() > 1 ? placedHeight : madeHeight;
    // An empty credits table has nothing to show.
    if (_strRefs.empty()) {
        _finished = true;
        return;
    }
    // The music plays as a sound effect, in the area-wide ambient priority
    // group.
    if (!_musicResRef.empty()) {
        _music = _services.audio.mixer.playPending(_services.resource.audioClips.request(_musicResRef), audio::AudioType::Sound, kAreaWideAmbientSoundGroup);
    }
    showNextText();
}

// The last row scrolls; every other row is shown on its own. The scrolling
// text starts and ends with a textful of blank lines, so it comes in from
// below and leaves at the top.
void CreditsGUI::showNextText() {
    auto text = _services.resource.strings.getText(_strRefs[_nextRow]);
    if (_nextRow >= static_cast<int>(_strRefs.size()) - 1) {
        _fading = false;
        _alpha = 1.0f;
        const std::string padding(static_cast<size_t>(static_cast<int>(static_cast<float>(_blankLinesHeight) / lineUnit()) + 1), '\n');
        _lines = breakText(padding + text + padding, *_font, _textRegion[2], textScale());
        const int height = textBlockHeight();
        _scrollEnd = std::max(0, height - _textRegion[3]);
        _scrollStep = kScrollSeconds / static_cast<float>(height);
    } else {
        _lines = breakText(text, *_font, _textRegion[2], textScale());
    }
    ++_nextRow;
}

bool CreditsGUI::handle(const input::Event &event) {
    // The key that started the credits may still be held, so its repeats do
    // not end them.
    if ((event.type == input::EventType::MouseButtonDown && event.button.button == input::MouseButton::Left) ||
        (event.type == input::EventType::KeyDown && !event.key.repeat &&
         (event.key.code == input::KeyCode::Return || event.key.code == input::KeyCode::KeypadEnter ||
          event.key.code == input::KeyCode::Escape))) {
        _finished = true;
    }
    return true;
}

void CreditsGUI::update(float dt) {
    if (_finished) {
        return;
    }
    if (_fading) {
        updateFading(dt);
    } else {
        updateScrolling(dt);
    }
}

void CreditsGUI::updateFading(float dt) {
    _fadeTime += dt;
    if (_fadeTime < kFadeSeconds) {
        const float faded {_fadeTime / kFadeSeconds};
        _alpha = _fadingIn ? faded : 1.0f - faded;
    } else if (_fadingIn) {
        _alpha = 1.0f;
        if (_fadeTime >= kShownSeconds) {
            _fadeTime = std::fmod(_fadeTime, kShownSeconds);
            _fadingIn = false;
        }
    } else {
        _alpha = 0.0f;
        if (_fadeTime >= kHiddenSeconds) {
            _fadeTime = std::fmod(_fadeTime, kHiddenSeconds);
            _fadingIn = true;
            showNextText();
        }
    }
}

void CreditsGUI::updateScrolling(float dt) {
    if (_scrollOffset >= _scrollEnd) {
        if (!_music || !_music->isPlaying()) {
            _finished = true;
        }
        return;
    }
    _scrollTime += dt;
    while (_scrollTime >= _scrollStep && _scrollOffset < _scrollEnd) {
        ++_scrollOffset;
        _scrollTime -= _scrollStep;
    }
}

void CreditsGUI::render() {
    auto &graphics = _services.graphics;
    const auto &options = _game.options().graphics;
    if (!_transparentBackground) {
        graphics.context.withBlendMode(BlendMode::Normal, [&]() {
            graphics.uniforms.setLocals([&](auto &locals) {
                locals.reset();
                locals.model = glm::scale(glm::mat4(1.0f), glm::vec3(options.width, options.height, 1.0f));
                locals.color = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
            });
            graphics.context.useProgram(graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
            graphics.meshRegistry.get(MeshName::quad).draw(graphics.statistic);
        });
    }
    // The backdrop covers the screen, black or not.
    if (_backdrop) {
        GameGUI::render();
    }
    graphics.context.withBlendMode(BlendMode::Normal, [&]() {
        const auto &region = _textRegion;
        // Shown rows sit in the middle of the text area; the scrolling text
        // hangs from its top. Each line is a line advance below the one
        // before, unrounded.
        const float advance {lineUnit()};
        float top {static_cast<float>(_fading ? region[1] + (region[3] - textBlockHeight()) / 2 : region[1] - _scrollOffset)};
        // The lines in view are drawn together, in as few draws as their
        // glyphs allow.
        graphics::withScissorRect(graphics.context, {options.width, options.height}, region, [&]() {
            _font->beginLines(glm::vec4(_textColor, _alpha));
            for (const auto &line : _lines) {
                if (top + advance > region[1] && top < region[1] + region[3]) {
                    const glm::vec3 position {static_cast<float>(region[0] + region[2] / 2), top, 0.0f};
                    _font->queueLine(line, position, TextGravity::CenterBottom, textScale());
                }
                top += advance;
            }
            _font->finishLines();
        });
    });
}

float CreditsGUI::textScale() const {
    return static_cast<float>(_game.options().graphics.height) / kAuthoredScreenHeight;
}

int CreditsGUI::textBlockHeight() const {
    return _font->blockHeight(static_cast<int>(_lines.size()), textScale());
}

float CreditsGUI::lineUnit() const {
    return _font->lineAdvance(textScale());
}

} // namespace game

} // namespace reone
