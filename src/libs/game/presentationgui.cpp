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

#include "reone/game/presentationgui.h"

#include "reone/audio/mixer.h"
#include "reone/game/gui/sounds.h"
#include "reone/gui/control.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/control/progressbar.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/render/pass.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

static constexpr char kItemCountFont[] = "fnt_d16x16";
// An item entry is this high in each title. Its stack count sits on the
// bottom of a box at the icon's lower right, this wide, or wider for a count
// of three or more digits; TSL grows the box by a pixel past the icon.
static constexpr float kK1ItemRowHeight = 56.0f;
static constexpr float kTSLItemRowHeight = 36.0f;
static constexpr float kItemCountWidth = 21.0f;
static constexpr float kK1ItemCountWideWidth = 42.0f;
static constexpr float kTSLItemCountWideWidth = 55.0f;
static constexpr float kTSLItemCountGrowth = 1.0f;
// The workbench's item and upgrade lists box a stack count as an item list
// does, or this wide for a count of three or more digits in both titles.
static constexpr float kUpgradeListCountWideWidth = 42.0f;
// A skill entry is this high in each title.
static constexpr int kSkillRowHeight = 42;

PresentationGUI::PresentationGUI(resource::GameID gameId,
                                 const graphics::GraphicsOptions &options,
                                 PresentationServices services) :
    _gameId(gameId),
    _graphicsOptions(options),
    _presentation(services) {

    if (isTSL()) {
        _baseColor = kTSLGUIColorBase;
        _hilightColor = kTSLGUIColorHilight;
    } else {
        _baseColor = kGUIColorBase;
        _hilightColor = kGUIColorHilight;
    }
}

void PresentationGUI::init() {
    if (_resRef.empty()) {
        throw std::logic_error("GUI resRef must not be empty");
    }
    auto preload = std::bind(&PresentationGUI::preload, this, std::placeholders::_1);
    _gui = _ownGUI ? _presentation.guis.load(_resRef, preload) : _presentation.guis.get(_resRef, preload);
    if (!_gui) {
        throw ResourceNotFoundException(str(boost::format("GUI not found: %s") % _resRef));
    }
    _gui->setEventListener(*this);

    onGUILoaded();
}

void PresentationGUI::preload(IGUI &gui) {
    // Every game GUI defaults to scaled mode. It preserves the authored
    // aspect and fits the layout on the limiting screen axis.
    //
    // Subclasses that need edge anchoring override this after the base call.
    gui.setScaling(IGUI::ScalingMode::Scaled);
    if (isTSL()) {
        gui.setResolution(800, 600);
    } else {
        // A selected control's text takes KotOR's hilight colour, whatever
        // colour the control's own hilight is authored in; a type that
        // setActiveTextColors names takes its colour from there instead.
        gui.setSelectedTextColor(kGUIColorHilight);
        // Its arrow keys pass over a hidden control, as over a disabled one.
        gui.setArrowWalkVisibleOnly(true);
    }
    setActiveTextColors(gui);
}

// A tag the layout has no control of names nothing to change.
void PresentationGUI::followKeyboard(IGUI &gui, std::initializer_list<std::string_view> noKeyboardOnHover) {
    gui.setHilightFollowsKeyboard(true);
    for (std::string_view tag : noKeyboardOnHover) {
        if (auto control = gui.findControl(std::string(tag))) {
            control->setTakesKeyboardOnHover(false);
        }
    }
}

void PresentationGUI::setActiveTextColors(IGUI &gui) const {
    gui.setImageButtonTextPulses(isTSL());
    if (isTSL()) {
        // An active button or image button draws its text in the highlight
        // colour, pulsing.
        gui.setActiveTextColor(ControlType::Button, activeButtonTextColor());
        gui.setActiveTextColor(ControlType::ToggleButton, activeButtonTextColor());
        gui.setActiveTextColor(ControlType::ImageButton, activeButtonTextColor());
    } else {
        // An active button draws its text yellow, pulsing; an image button's
        // text keeps its colour and does not pulse.
        gui.setActiveTextColor(ControlType::Button, activeButtonTextColor());
        gui.setActiveTextColor(ControlType::ToggleButton, activeButtonTextColor());
        gui.setActiveTextColor(ControlType::ImageButton, std::nullopt);
    }
}

glm::vec3 PresentationGUI::activeButtonTextColor() const {
    return isTSL() ? kTSLColorNewHighlight : kColorYellow;
}

void PresentationGUI::showButtonUsable(Button &button, bool usable) const {
    if (isTSL()) {
        button.setTextColor(usable ? kTSLColorNewText : kTSLColorNewGreen);
        button.setBorderColor(usable ? kTSLColorNewGreen : kTSLColorDisabledText);
    } else {
        button.setTextColor(usable ? kK1ColorBlue : kK1ColorDisabledText);
    }
}

bool PresentationGUI::handle(const input::Event &event) {
    if (!_gui) {
        return false;
    }
    return _gui->handle(event);
}

void PresentationGUI::update(float dt) {
    if (_gui) {
        _gui->update(dt);
    }
}

void PresentationGUI::render() {
    if (_gui) {
        _gui->render();
    }
}

bool PresentationGUI::coversScreen() const {
    return _gui && _gui->hasBackground();
}

// TSL's full-screen backdrop is named for the screen height, the largest of
// the backdrop sizes it reaches.
static std::string backdropResolution(int screenHeight) {
    if (screenHeight >= 1200) {
        return "1600x1200";
    }
    if (screenHeight >= 1024) {
        return "1280x1024";
    }
    if (screenHeight >= 960) {
        return "1280x960";
    }
    if (screenHeight >= 768) {
        return "1024x768";
    }
    return "800x600";
}

// KotOR's backdrops are made round its 640x480 panels, most going on with the
// panels' art past their edges and the loading screen's framing its picture,
// each size in its name reaching further out than the one before, so they are
// drawn round the layout at its scale. The 800x600 ones are not used: widescreen
// mods replace them with pictures of another shape.
void PresentationGUI::loadK1Backdrop(const std::string &suffix) {
    static constexpr std::array<glm::ivec2, 3> kSizes {{{1024, 768}, {1280, 960}, {1600, 1200}}};
    static const glm::vec2 kPanelSize {640.0f, 480.0f};
    const glm::vec2 screen(_graphicsOptions.width, _graphicsOptions.height);
    const float scale = std::min(screen.x / kPanelSize.x, screen.y / kPanelSize.y) * _graphicsOptions.guiScale;
    std::shared_ptr<Texture> backdrop;
    glm::vec2 span(1.0f);
    for (const glm::ivec2 &size : kSizes) {
        auto art = _presentation.textures.get(std::to_string(size.x) + "x" + std::to_string(size.y) + suffix, TextureUsage::MainTex);
        if (!art) {
            continue;
        }
        backdrop = std::move(art);
        span = glm::vec2(size) / kPanelSize;
        if (size.x * scale >= screen.x && size.y * scale >= screen.y) {
            break;
        }
    }
    if (!backdrop) {
        _gui->setBackground(_presentation.textures.get("blackfill", TextureUsage::MainTex));
        return;
    }
    _gui->setBackground(std::move(backdrop));
    _gui->setBackgroundSpan(span);
}

void PresentationGUI::loadBackground(BackgroundType type, int computerType) {
    if (!_gui) {
        return;
    }
    std::string resRef;

    if (isTSL()) {
        switch (type) {
        case BackgroundType::Menu:
        case BackgroundType::Map:
        case BackgroundType::Pazaak:
        case BackgroundType::Load:
            // TSL's pause-menu plate is transparent outside its authored
            // frame. TSL's menus put blackfill behind it so the paused world
            // cannot show through at wider aspect ratios.
            resRef = "blackfill";
            break;
        case BackgroundType::Computer:
            // The terminal bezel is the computer_p panel's own fill; using it
            // as the backdrop too drew a cropped second copy behind the
            // panel. TSL's terminal sits on a void fill.
            resRef = "black";
            break;
        case BackgroundType::Store:
        case BackgroundType::Upgrade: {
            // The store's backdrop, or the upgrade bench's, or the menus'
            // fill where there is none.
            const std::string suffix = type == BackgroundType::Store ? "store" : "back";
            auto backdrop = _presentation.textures.get(backdropResolution(_graphicsOptions.height) + suffix, TextureUsage::MainTex);
            _gui->setBackground(backdrop ? backdrop : _presentation.textures.get("blackfill", TextureUsage::MainTex));
            return;
        }
        default:
            return;
        }
    } else {
        switch (type) {
        case BackgroundType::Menu:
        case BackgroundType::Upgrade:
            loadK1Backdrop("back");
            return;
        case BackgroundType::Computer:
            loadK1Backdrop("comp" + std::to_string(computerType));
            return;
        case BackgroundType::Store:
            loadK1Backdrop("store");
            return;
        case BackgroundType::Map:
            loadK1Backdrop("map");
            return;
        case BackgroundType::Pazaak:
            loadK1Backdrop("pazaak");
            return;
        case BackgroundType::Load:
            loadK1Backdrop("load");
            return;
        default:
            return;
        }
    }

    _gui->setBackground(_presentation.textures.get(resRef, TextureUsage::MainTex));
}

void PresentationGUI::useBakedItemSlotArt(ListBox &listBox) {
    if (isTSL()) {
        return;
    }
    auto &root = _gui->rootControl();
    if (!root.border().fill) {
        return;
    }

    // Pixel bounds measured in K1's authored 640x480 canvas. The panel art
    // stores one slot as separate icon and nameplate silhouettes, so the two
    // can be repainted independently of the baked strip - whose period is
    // fractional in this canvas and so never registers with the row pitch.
    // Everything else is derived from the proto item.
    static constexpr int kIconInkLeft = 5;
    static constexpr int kInkTop = 3;
    static constexpr int kInkOvershoot = 1;
    static constexpr int kNameplateInkLeft = 8;
    static constexpr int kNameplateInkTrim = 9;
    static constexpr int kIconOutlineInset = 5;
    static constexpr int kNameplateOutlineInset = 2;

    const auto &authoredCanvas = root.authoredExtent();
    const auto &slot = listBox.protoItem().authoredExtent();
    glm::vec2 canvas(authoredCanvas.width, authoredCanvas.height);
    if (canvas.x <= 0.0f || canvas.y <= 0.0f) {
        return;
    }
    auto panel = root.border().fill;

    Control::Extent iconInk {
        slot.left + kIconInkLeft,
        slot.top + kInkTop,
        slot.height - kIconInkLeft,
        slot.height + kInkOvershoot};
    Control::Extent nameplateInk {
        slot.left + slot.height + kNameplateInkLeft,
        slot.top + kInkTop,
        slot.width - slot.height - kNameplateInkTrim,
        slot.height + kInkOvershoot};

    listBox.setBackgroundRenderer(
        [panel, canvas, iconInk, nameplateInk](const ListBox &list, const glm::ivec2 &offset, IRenderPass &pass) {
            auto viewport = list.itemsViewport();
            if (viewport.width <= 0 || viewport.height <= 0 || list.layoutScale() <= 0.0f) {
                return;
            }
            auto blit = [&](const Control::Extent &source, const Control::Extent &destination) {
                if (source.width <= 0 || source.height <= 0 ||
                    destination.width <= 0 || destination.height <= 0) {
                    return;
                }
                glm::mat3x4 uv(
                    glm::vec4(source.width / canvas.x, 0.0f, 0.0f, 0.0f),
                    glm::vec4(0.0f, source.height / canvas.y, 0.0f, 0.0f),
                    glm::vec4(source.left / canvas.x,
                              1.0f - (source.top + source.height) / canvas.y,
                              0.0f,
                              0.0f));
                pass.drawImage(
                    *panel,
                    {destination.left + offset.x, destination.top + offset.y},
                    {destination.width, destination.height},
                    glm::vec4(1.0f),
                    uv);
            };

            // Cover the baked strip with a single texel lifted from the gap
            // between two authored slots, so only the rows placed below
            // survive. A zero-scale UV makes every fragment sample that texel.
            const auto &slot = list.protoItem().authoredExtent();
            glm::vec4 gap(
                (slot.left + slot.height / 2 + 0.5f) / canvas.x,
                1.0f - (slot.top + slot.height + list.padding() / 2 + 0.5f) / canvas.y,
                0.0f,
                0.0f);
            pass.drawImage(
                *panel,
                {viewport.left + offset.x, viewport.top + offset.y},
                {viewport.width, viewport.height},
                glm::vec4(1.0f),
                glm::mat3x4(glm::vec4(0.0f), glm::vec4(0.0f), gap));

            int iconInset = static_cast<int>(std::lround(kIconOutlineInset * list.layoutScale()));
            int plateInset = static_cast<int>(std::lround(kNameplateOutlineInset * list.layoutScale()));
            for (const auto &row : list.visibleItemExtents()) {
                int iconSize = std::max(row.height - 2 * iconInset, 0);
                blit(iconInk, {row.left + iconInset, row.top + iconInset, iconSize, iconSize});
                blit(nameplateInk,
                     {row.left + row.height + plateInset,
                      row.top + plateInset,
                      std::max(row.width - row.height - 2 * plateInset, 0),
                      std::max(row.height - 2 * plateInset, 0)});
            }
        });
}

void PresentationGUI::useK1ListEntryColors(Control &protoItem) {
    if (isTSL()) {
        return;
    }
    protoItem.setBorderColor(_baseColor);
    protoItem.setHilightColor(_hilightColor);
}

void PresentationGUI::useNewEntryStyle(ListBox::Item &entry) const {
    static constexpr float kNewEntryFrameAlpha = 0.5f;
    const glm::vec3 color {isTSL() ? kTSLColorBonus : kGUIColorNew};
    entry.borderColor = color;
    entry.hilightColor = color;
    entry.frameAlpha = kNewEntryFrameAlpha;
}

void PresentationGUI::useItemRowColors(ListBox &listBox) const {
    auto &protoItem = listBox.protoItem();
    if (isTSL()) {
        protoItem.setBorderColor(kTSLColorNewGreen);
    } else {
        protoItem.setBorderColor(kK1ColorBlue);
    }
    protoItem.setHilightColor(activeButtonTextColor());
    protoItem.setSelectedTextColor(activeButtonTextColor());
    // The text pulses while hilighted, as an active button's does.
    Control::Text text(protoItem.text());
    text.hilightPulsing = true;
    protoItem.setText(std::move(text));
}

void PresentationGUI::useItemList(ListBox &items, ListBox &description, int padding) {
    useItemEntryLayout(items);
    items.setSelectionMode(ListBox::SelectionMode::OnClick);
    items.setPadding(padding);
    useBakedItemSlotArt(items);
    usePulsingItemFrames(items);
    if (isTSL()) {
        items.setBorderColor(_baseColor);
        description.setBorderColor(_baseColor);
    }
    useItemRowColors(items);
}

void PresentationGUI::useItemEntryLayout(ListBox &listBox) const {
    listBox.setIconTextFont(kItemCountFont);
    if (isTSL()) {
        listBox.setIconTextBox({kTSLItemRowHeight, kItemCountWidth, kTSLItemCountWideWidth, kTSLItemCountGrowth, true});
        listBox.setItemAuthoredHeight(static_cast<int>(kTSLItemRowHeight));
    } else {
        listBox.setIconTextBox({kK1ItemRowHeight, kItemCountWidth, kK1ItemCountWideWidth, 0.0f, false});
        listBox.setItemAuthoredHeight(static_cast<int>(kK1ItemRowHeight));
    }
    // The layouts make the rows buttons, and each draws its item's icon.
    listBox.setRenderItemIconsForButtonProto(true);
    // The games' item entries are buttons, even where the layout makes the
    // rows image buttons, as KotOR's container does: a selected entry's text
    // takes an active button's colour, and pulses.
    auto &protoItem = listBox.protoItem();
    protoItem.setSelectedTextColor(activeButtonTextColor());
    protoItem.setSelectedTextPulsing(true);
}

void PresentationGUI::useUpgradeListLayout(ListBox &listBox) const {
    useItemEntryLayout(listBox);
    usePulsingItemFrames(listBox);
    if (isTSL()) {
        listBox.setIconTextBox({kTSLItemRowHeight, kItemCountWidth, kUpgradeListCountWideWidth, kTSLItemCountGrowth, false});
    } else {
        listBox.setIconTextBox({kK1ItemRowHeight, kItemCountWidth, kUpgradeListCountWideWidth, 0.0f, false});
    }
}

void PresentationGUI::usePulsingItemFrames(ListBox &listBox) const {
    listBox.protoItem().setHilightPulsing(true, false);
    listBox.setIconFrameHilightPulsing(true);
}

glm::vec3 PresentationGUI::itemCountColor() const {
    return isTSL() ? kTSLColorNewText : kK1ColorBlue;
}

void PresentationGUI::useSkillEntryHeight(ListBox &listBox) const {
    listBox.setItemAuthoredHeight(kSkillRowHeight);
}

void PresentationGUI::centerRootInCanvas(int canvasWidth, int canvasHeight) {
    auto &root = _gui->rootControl();
    auto authored = root.authoredExtent();
    authored.left = std::max(0, (canvasWidth - authored.width) / 2);
    authored.top = std::max(0, (canvasHeight - authored.height) / 2);
    root.setAuthoredExtent(std::move(authored));
    _gui->refreshLayout();
}

// A control is drawn its extent from the offset of the controls under the
// root.
std::optional<Control::Extent> PresentationGUI::screenExtentOf(const std::string &tag) const {
    auto control = _gui ? _gui->findControl(tag) : nullptr;
    if (!control) {
        return std::nullopt;
    }
    Control::Extent extent = control->extent();
    extent.left += _gui->controlOffset().x;
    extent.top += _gui->controlOffset().y;
    return extent;
}

ListBox::Item PresentationGUI::itemRow(std::shared_ptr<Texture> icon, int stackSize) const {
    ListBox::Item row;
    row.iconTexture = std::move(icon);
    row.iconFrame = itemFrameTexture(stackSize);
    if (stackSize > 1) {
        row.iconText = std::to_string(stackSize);
    }
    row.iconTextColor = itemCountColor();
    return row;
}

std::shared_ptr<Texture> PresentationGUI::itemFrameTexture(int stackSize) const {
    // The wider plates exist to carry the stack count. Picking one for a
    // stack that does not need it puts a three-digit plate behind a single
    // digit.
    static const char *kTSLFrames[] {"uibit_eqp_itm1", "uibit_eqp_itm2", "uibit_eqp_itm3"};
    static const char *kK1Frames[] {"lbl_hex_3", "lbl_hex_6", "lbl_hex_7"};
    int tier = stackSize >= 100 ? 2 : (stackSize > 1 ? 1 : 0);
    auto resRef = isTSL() ? kTSLFrames[tier] : kK1Frames[tier];
    return _presentation.textures.get(resRef, TextureUsage::GUI);
}

void PresentationGUI::fillK2SectionStrip(const std::shared_ptr<Control> &topBar, const std::shared_ptr<Control> &bottomBar) {
    static constexpr int kLineThickness = 2;

    if (!isTSL() || !topBar || !bottomBar) {
        return;
    }

    topBar->setBorderFill("uibit_brdr_16we");

    bottomBar->setBorderFill("uibit_brdr_16we");
    bottomBar->setBorderFillTransform(Control::Border::FillTransform::Rotate180);

    auto &upper = topBar->extent();
    auto &lower = bottomBar->extent();
    int lowerLineTop = lower.top + kLineThickness;
    bottomBar->setExtentTop(lowerLineTop - lower.height);

    int top = upper.top;
    int height = lowerLineTop - top;
    if (height <= 0) {
        return;
    }

    // The fill goes behind the strip in the GUI that has the bars, which may
    // be a page drawn over this one.
    auto &gui = topBar->gui();
    auto fill = std::shared_ptr<Control>(gui.newControl(ControlType::Label, topBar->tag() + "_SECTION_FILL"));
    fill->setExtent({upper.left, top, upper.width, height});
    fill->setBorderFill("uibit_fill_2wt");
    fill->setBorderColor(topBar->border().color);
    gui.addControlToFront(std::move(fill), IGUI::ControlCoordinates::Authored);
}

void PresentationGUI::showText(Control &label, std::string text) {
    if (label.text().text != text) {
        label.setTextMessage(std::move(text));
    }
}

void PresentationGUI::showVitality(Control &label, int current, int maximum) {
    const std::string plain = std::to_string(current) + "/" + std::to_string(maximum);
    const std::string wrapping = std::to_string(current) + "/ " + std::to_string(maximum);
    if (label.text().text == plain || label.text().text == wrapping) {
        return;
    }
    label.setTextMessage(plain);
    if (label.textBlockHeight(static_cast<int>(label.textLines().size())) > label.textLineUnit()) {
        label.setTextMessage(wrapping);
    }
}

void PresentationGUI::showVitalityPoisoned(ProgressBar &bar, bool poisoned) const {
    static constexpr char kPoisonedFill[] = "greenfill";
    static constexpr char kVitalityFill[] = "redfill";
    if (isTSL()) {
        bar.setProgressColor(poisoned ? kColorGreen : kColorRed);
    } else {
        bar.setProgressFill(poisoned ? kPoisonedFill : kVitalityFill);
    }
}

void PresentationGUI::showForcePoints(ProgressBar &bar, int forcePoints, int maxForcePoints) {
    const bool force {maxForcePoints != 0};
    bar.setMaxValue(force ? maxForcePoints : 1);
    bar.setCurValue(force ? forcePoints : 0);
}

void PresentationGUI::showPortraitButtons(const MenuPortraitButtons &buttons, Control &first, Control &second,
                                          OptionalControl left, OptionalControl right) {
    std::array<std::reference_wrapper<Control>, 2> controls {first, second};
    for (int index = 0; index < 2; ++index) {
        auto &button = controls[index].get();
        const auto &portrait = buttons.portraits[index];
        button.setVisible(portrait.has_value());
        button.setBorderFill(portrait.value_or(std::string()));
        button.setHilightFill(portrait.value_or(std::string()));
    }
    for (const auto &arrow : {left, right}) {
        if (arrow) {
            arrow->get().setVisible(buttons.arrows);
        }
    }
}

void PresentationGUI::updateK2FilterButton(const std::shared_ptr<Control> &button, bool selected, const glm::vec3 &otherColor) {
    if (!button) {
        return;
    }

    // The chosen filter is told apart by its text colour alone; it is not
    // selected, so its text pulses only while hovered, as any button's.
    button->setTextColor(selected ? kTSLColorNewHighlight : otherColor);
}

void PresentationGUI::turnK1PartyArrowRight() {
    if (isTSL()) {
        return;
    }
    if (auto arrow = _gui->findControl("BTN_CHARRIGHT")) {
        arrow->setBorderFillTransform(Control::Border::FillTransform::Rotate180);
        arrow->setHilightFillTransform(Control::Border::FillTransform::Rotate180);
    }
}

std::string PresentationGUI::guiResRef(const std::string &base) const {
    return isTSL() ? base + "_p" : base;
}

void PresentationGUI::hoverOnOpening(glm::ivec2 pointer) {
    if (_gui) {
        _gui->hoverOnOpening(pointer);
    }
}

void PresentationGUI::clickControl(const std::string &tag) {
    auto control = _gui->findControl(tag);
    onClick(tag);
    control->handleClick(0, 0);
}

// A tag the layout has no control of names nothing to change.
void PresentationGUI::setControlTooltip(const std::string &tag, std::string text) {
    if (auto control = _gui->findControl(tag)) {
        control->setTooltip(std::move(text));
    }
}

void PresentationGUI::onClick(const std::string &control) {
    playClickSound();
}

void PresentationGUI::playEnterSound() {
    _audioSource = _presentation.sounds.play(_presentation.sounds.getOnEnter());
}

void PresentationGUI::playClickSound() {
    _audioSource = _presentation.sounds.play(_presentation.sounds.getOnClick());
}

void PresentationGUI::playCheckBoxSound() {
    _audioSource = _presentation.sounds.play(_presentation.sounds.getCheckboxCheck());
}

bool PresentationGUI::isPartyKey(const input::Event &event) const {
    return event.type == input::EventType::KeyDown && _presentation.changeCharacterKey &&
           _presentation.changeCharacterKey(event.key);
}

bool PresentationGUI::changeCharacterOnKey(const MenuCharacterChange &change) {
    playEnterSound();
    return change.browsing() ? change.showNext() : change.passOn(1);
}

bool PresentationGUI::changeCharacterOnButton(int button, const MenuCharacterChange &change) {
    if (change.browsing()) {
        change.showButton(button);
        return true;
    }
    return changeCharacterByPortrait(button, change.takeMember);
}

bool PresentationGUI::changeCharacterOnArrow(bool right, const MenuCharacterChange &change) {
    return changeCharacterByPortrait(right ? 1 : -1, change.passOn);
}

bool PresentationGUI::changeCharacterByPortrait(int target, const std::function<bool(int)> &change) {
    if (!change(target)) {
        return false;
    }
    playEnterSound();
    return true;
}

void PresentationGUI::onSelectionChanged(const std::string &control, bool selected) {
}

void PresentationGUI::onEntered(const std::string &control) {
    playEnterSound();
}

} // namespace game

} // namespace reone
