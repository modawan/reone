/* Copyright (c) 2020-2026 The reone project contributors */

#include "reone/game/gui/saveload.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <tuple>

#include <boost/algorithm/string.hpp>

#include "reone/game/game.h"
#include "reone/game/savegame.h"
#include "reone/graphics/font.h"
#include "reone/graphics/format/tgareader.h"
#include "reone/graphics/texture.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/strings.h"
#include "reone/scene/render/pass.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::scene;

namespace reone {
namespace game {
namespace {

constexpr int kStrRefLoadGame = 1585;
constexpr int kStrRefSave = 1587;
constexpr int kStrRefSaveGame = 1588;
constexpr int kStrRefLoad = 1589;
constexpr int kStrRefNewSave = 1590;
constexpr int kStrRefConfirmOverwrite = 1591;
constexpr int kStrRefConfirmDelete = 1592;
constexpr int kStrRefAutoSave = 1593;
constexpr int kStrRefConfirmLoad = 32155;
constexpr int kStrRefNoFreeSlot = 42490;

constexpr int kStrRefK1NoSpace = 47989;
constexpr int kStrRefK1QuickSave = 47991;
constexpr int kStrRefK1TimePlayed = 48205;
constexpr int kStrRefK1SaveRow = 48519;

constexpr int kStrRefQuickSave = 48752;
constexpr int kStrRefSaveRow = 48753;
constexpr int kStrRefNoSpace = 48754;
constexpr int kStrRefTimePlayed = 48755;
constexpr int kStrRefDate = 49126;
constexpr int kStrRefNoCharacterSaves = 128527;

constexpr size_t kSaveNameLength = 16;
// The height of a save row: KotOR's, and TSL's before the text scalar.
constexpr float kK1SaveRowHeight = 42.0f;
constexpr float kTSLSaveRowHeight = 36.0f;
constexpr char kNewSaveRowTag[] = "new";
constexpr char kCheatUsedText[] = "Cheat Used";
constexpr char kModdedPrefix[] = "[Modded] ";

// KotOR's arrows that change the character, in the layout's units: at the
// ends of the title bar, level with the title.
constexpr int kCharacterArrowLeft = 130;
constexpr int kCharacterArrowRight = 490;
constexpr int kCharacterArrowTop = 40;

// Play time in seconds as whole hours and the minutes past the hour.
std::pair<std::string, std::string> playedHoursAndMinutes(uint32_t seconds) {
    constexpr uint32_t kSecondsPerMinute = 60;
    constexpr uint32_t kMinutesPerHour = 60;
    const uint32_t minutes = seconds / kSecondsPerMinute;
    return {std::to_string(minutes / kMinutesPerHour), std::to_string(minutes % kMinutesPerHour)};
}

std::string elideToWidth(
    std::string text,
    const Font &font,
    float maxWidth) {
    if (font.measure(text) <= maxWidth) {
        return text;
    }
    static const std::string suffix = "...";
    while (!text.empty() && font.measure(text + suffix) > maxWidth) {
        text.pop_back();
    }
    return text + suffix;
}

std::string elideLinesToWidth(
    const std::string &text,
    const Font &font,
    float maxWidth) {
    std::vector<std::string> lines;
    boost::split(lines, text, boost::is_any_of("\n"));
    std::string result;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            result += '\n';
        }
        result += elideToWidth(std::move(lines[i]), font, maxWidth);
    }
    return result;
}

std::string zeroPadded(int value, int digits) {
    char text[16];
    std::snprintf(text, sizeof(text), "%.*d", digits, value);
    return text;
}

std::string saveFailureMessage(const SaveResult &result) {
    switch (result.status) {
    case SaveStatus::Busy: return "Another save is already in progress.";
    case SaveStatus::NotAllowed: return "The game cannot be saved at this time.";
    case SaveStatus::SnapshotFailure: return "The current game state could not be captured.";
    case SaveStatus::SerializationFailure: return "The save data could not be prepared.";
    case SaveStatus::PublicationFailure: return "The save slot could not be written.";
    default: return "The save could not be completed.";
    }
}

// KotOR's panel art (lbl_saveload) holds a box behind each of the rows its
// save list shows at full row density: rows a save row high, padded as the
// layout pads them, sharing the room left below them, six in all. The list
// covers the boxes with the dark between two of them and paints the first
// box again under each row it shows, so the boxes follow the rows at any
// row density.
void useBakedSaveBoxes(Control &root, ListBox &listBox) {
    auto panel = root.border().fill;
    const auto &authoredCanvas = root.authoredExtent();
    const glm::vec2 canvas(authoredCanvas.width, authoredCanvas.height);
    if (!panel || canvas.x <= 0.0f || canvas.y <= 0.0f) {
        return;
    }
    // KotOR's list has no border, so its room is the list less the scroll
    // bar, and the layout places the prototype at the first row's place.
    const int padding = listBox.padding();
    const int room = listBox.authoredExtent().height;
    const int pitch = static_cast<int>(kK1SaveRowHeight) + padding;
    const int rows = pitch > 0 ? room / pitch : 0;
    if (rows <= 0) {
        return;
    }
    const auto &proto = listBox.protoItem().authoredExtent();
    const Control::Extent box {
        proto.left,
        proto.top,
        proto.width,
        static_cast<int>(kK1SaveRowHeight) + (room - rows * pitch - padding) / rows};
    const glm::vec4 gap(
        (box.left + box.width / 2 + 0.5f) / canvas.x,
        1.0f - (box.top + box.height + padding / 2 + 0.5f) / canvas.y,
        0.0f,
        0.0f);
    const glm::mat3x4 boxUV(
        glm::vec4(box.width / canvas.x, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, box.height / canvas.y, 0.0f, 0.0f),
        glm::vec4(box.left / canvas.x, 1.0f - (box.top + box.height) / canvas.y, 0.0f, 0.0f));
    listBox.setBackgroundRenderer([panel, gap, boxUV](const ListBox &list, const glm::ivec2 &offset, IRenderPass &pass) {
        auto area = list.itemsViewport();
        const auto &first = list.protoItem().extent();
        area.left = first.left;
        area.width = first.width;
        if (area.width <= 0 || area.height <= 0) {
            return;
        }
        // A zero-scale UV makes every fragment sample the one texel.
        pass.drawImage(
            *panel,
            {area.left + offset.x, area.top + offset.y},
            {area.width, area.height},
            glm::vec4(1.0f),
            glm::mat3x4(glm::vec4(0.0f), glm::vec4(0.0f), gap));
        for (const auto &row : list.visibleItemExtents()) {
            if (row.width > 0 && row.height > 0) {
                pass.drawImage(*panel, {row.left + offset.x, row.top + offset.y}, {row.width, row.height}, glm::vec4(1.0f), boxUV);
            }
        }
    });
}

} // namespace

namespace detail {

std::vector<SavedGame> prepareSaveBrowserEntries(
    std::vector<SavedGame> saves,
    bool tsl,
    SaveLoadMode mode,
    uint64_t now) {

    if (tsl) {
        saves.erase(
            std::remove_if(saves.begin(), saves.end(),
                           [](const auto &save) { return !save.hasArchive; }),
            saves.end());
    }
    // A save is not written over the quick save or the autosave.
    if (mode == SaveLoadMode::Save) {
        saves.erase(
            std::remove_if(saves.begin(), saves.end(),
                           [](const auto &save) { return save.slot < 2; }),
            saves.end());
    }
    // TSL lists the newest first, saves of equal timestamps in the order they
    // were found; a save without a timestamp counts as made now.
    if (tsl) {
        std::stable_sort(saves.begin(), saves.end(), [now](const SavedGame &a, const SavedGame &b) {
            return a.metadata.timestamp.value_or(now) > b.metadata.timestamp.value_or(now);
        });
    }
    return saves;
}

bool isLoadable(const SavedGame &save) {
    return !save.metadata.rebootAutoSave;
}

SaveBrowserActivation evaluateSaveBrowserActivation(
    SaveLoadMode mode,
    bool pending,
    std::optional<std::reference_wrapper<const SavedGame>> save) {
    if (pending) {
        return SaveBrowserActivation::None;
    }
    if (mode == SaveLoadMode::Save) {
        if (!save) {
            return SaveBrowserActivation::SaveNew;
        }
        return SaveBrowserActivation::SaveExisting;
    }
    if (!save || !isLoadable(*save)) {
        return SaveBrowserActivation::None;
    }
    return mode == SaveLoadMode::LoadFromInGame
               ? SaveBrowserActivation::ConfirmLoad
               : SaveBrowserActivation::Load;
}

bool closesEmptyList(SaveLoadMode mode, size_t saveCount) {
    return mode != SaveLoadMode::Save && saveCount == 0;
}

SaveBrowserExit saveBrowserExit(SaveLoadMode mode, bool back) {
    switch (mode) {
    case SaveLoadMode::LoadFromMainMenu:
        return SaveBrowserExit::MainMenu;
    case SaveLoadMode::LoadAfterDeath:
        return back ? SaveBrowserExit::EndGame : SaveBrowserExit::DeathScreen;
    default:
        return SaveBrowserExit::OptionsTab;
    }
}

std::pair<std::string, std::string> splitAreaName(const std::string &areaName, bool tsl) {
    auto dash = areaName.find('-');
    if (dash == std::string::npos) {
        return {areaName, std::string()};
    }
    std::string planet;
    std::string area;
    if (tsl) {
        planet = areaName.substr(0, dash);
        area = areaName.substr(dash + 1);
        if (!area.empty() && area.front() == ' ') {
            area.erase(0, 1);
        }
    } else {
        planet = areaName.substr(0, dash > 0 ? dash - 1 : 0);
        area = areaName.substr(std::min(areaName.size(), dash + 2));
    }
    return {planet, area};
}

int selectionAfterDelete(int previous, int count) {
    if (count <= 0) {
        return -1;
    }
    return std::min(std::max(previous, 0), count - 1);
}

uint64_t requiredSaveSpace(bool optionsWritten) {
    return (optionsWritten ? kSaveScreenSpaceBlocks : kSaveScreenSpaceBlocksWithoutOptions) * kSaveSpaceBlockSize;
}

} // namespace detail

void SaveLoad::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();
    if (!_controls.BTN_FILTER) {
        addCharacterArrows();
    }
    _saveNameInput.setCodePage(resource::codePageOfLanguage(_services.resource.strings.language()));
    // A click, or Up and Down while the list holds the keyboard, selects and
    // describes a row; a double click, Return or the save or load button acts
    // on it.
    _controls.LB_GAMES->setSelectionMode(ListBox::SelectionMode::OnClick);
    if (!_game.isTSL()) {
        useBakedSaveBoxes(_gui->rootControl(), *_controls.LB_GAMES);
    }
    // KotOR frames the save rows in its blue and lights them yellow; TSL
    // keeps the layout's colours. In both, a lit row's frame pulses.
    if (!_game.isTSL()) {
        _controls.LB_GAMES->protoItem().setUseBorderColorOverride(true);
        _controls.LB_GAMES->protoItem().setBorderColorOverride(kK1ColorBlue);
        _controls.LB_GAMES->protoItem().setHilightColor(kK1ColorYellow);
    }
    _controls.LB_GAMES->protoItem().setHilightPulsing(true, false);
    if (_controls.CB_CLOUDSAVE) {
        _controls.CB_CLOUDSAVE->showAsCheckBox(_baseColor, _hilightColor);
    }
    _controls.LB_GAMES->setOnSelectedItemChanged([this](int row) {
        describeRow(row);
    });
    _controls.LB_GAMES->setOnItemDoubleClick([this](const std::string &) {
        activateRow(_controls.LB_GAMES->selectedItemIndex());
    });
    _screenshotTextColor = _controls.LBL_SCREENSHOT->text().color;
    colourButton(*_controls.BTN_SAVELOAD, true);

    _controls.BTN_SAVELOAD->setOnClick([this]() {
        activateRow(_controls.LB_GAMES->selectedItemIndex());
    });
    _controls.BTN_DELETE->setOnClick([this]() {
        deleteGame(_controls.LB_GAMES->selectedItemIndex());
    });
    _controls.BTN_BACK->setOnClick([this]() {
        back();
    });
    if (_controls.BTN_FILTER) {
        _controls.BTN_FILTER->setOnClick([this]() {
            showNextCharacter(1);
        });
    }
    if (_controls.BTN_CHARLEFT) {
        _controls.BTN_CHARLEFT->setOnClick([this]() {
            showNextCharacter(-1);
        });
        _controls.BTN_CHARRIGHT->setOnClick([this]() {
            showNextCharacter(1);
        });
    }
    // There is no cloud to keep the saves in.
    if (_controls.CB_CLOUDSAVE) {
        _controls.CB_CLOUDSAVE->setVisible(false);
    }
    // The buttons never take the keyboard from the list.
    if (_game.isTSL()) {
        followKeyboard(*_gui, {"CB_CLOUDSAVE", "BTN_SAVELOAD", "BTN_BACK", "BTN_DELETE", "BTN_FILTER"});
    } else {
        followKeyboard(*_gui, {"BTN_SAVELOAD", "BTN_BACK", "BTN_DELETE", "BTN_CHARLEFT", "BTN_CHARRIGHT"});
    }

    _saveNameGUI = _services.gui.guis.get(guiResRef("savename"), [this](IGUI &gui) {
        gui.setResolution(_game.isTSL() ? 800 : 640, _game.isTSL() ? 600 : 480);
        gui.setScaling(GUI::ScalingMode::Center);
        setActiveTextColors(gui);
    });
    if (!_saveNameGUI) {
        throw resource::ResourceNotFoundException("GUI not found: " + guiResRef("savename"));
    }
    _saveNameControls.BTN_CANCEL = std::static_pointer_cast<Button>(_saveNameGUI->findControl("BTN_CANCEL"));
    _saveNameControls.BTN_OK = std::static_pointer_cast<Button>(_saveNameGUI->findControl("BTN_OK"));
    _saveNameControls.EDITBOX = std::static_pointer_cast<Label>(_saveNameGUI->findControl("EDITBOX"));
    _saveNameControls.BTN_CANCEL->setOnClick([this]() { hideSaveName(); });
    _saveNameControls.BTN_OK->setOnClick([this]() { confirmSaveName(); });
    followKeyboard(*_saveNameGUI, {"BTN_OK", "BTN_CANCEL"});
    _saveNameGUI->setEventListener(*this);
    _saveNameInput.setMaxLength(kSaveNameLength);
}

bool SaveLoad::handle(const input::Event &event) {
    if (_saveNameVisible) {
        if (event.type == input::EventType::KeyDown) {
            // Enter and the keypad's Enter answer the name box as OK does,
            // Escape as Cancel does.
            const auto key = event.key.code;
            if (key == input::KeyCode::Return || key == input::KeyCode::KeypadEnter) {
                if (!event.key.repeat) {
                    confirmSaveName();
                }
                return true;
            }
            if (key == input::KeyCode::Escape) {
                if (!event.key.repeat) {
                    hideSaveName();
                }
                return true;
            }
        }
        // The panel takes no arrow key, wherever the keyboard is.
        if ((event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp) &&
            (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right ||
             event.key.code == input::KeyCode::Up || event.key.code == input::KeyCode::Down)) {
            return true;
        }
        if (!saveNameBoxHoldsKeyboard()) {
            return _saveNameGUI->handle(event);
        }
        if (_saveNameInput.handle(event)) {
            _saveNameControls.EDITBOX->setTextMessage(std::string(_saveNameBuffer.str()));
            return true;
        }
        return _saveNameGUI->handle(event);
    }
    // Escape goes back as Back does.
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        if (!event.key.repeat) {
            playClickSound();
            back();
        }
        return true;
    }
    // In KotOR, left and right change the character, as the arrows do; TSL
    // changes it with its Filter button alone.
    if (!_game.isTSL() && event.type == input::EventType::KeyDown &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right)) {
        showNextCharacter(event.key.code == input::KeyCode::Left ? -1 : 1);
        return true;
    }
    return GameGUI::handle(event);
}

void SaveLoad::update(float dt) {
    GameGUI::update(dt);
    if (_saveNameVisible) {
        _saveNameGUI->update(dt);
    }
}

void SaveLoad::saveEnded(const SaveResult &result) {
    if (!consumeTerminalResult(result)) {
        return;
    }
    describeRow(_controls.LB_GAMES->selectedItemIndex());
    // A save cancelled went with the game it was of.
    if (!result.durable && result.status != SaveStatus::Cancelled) {
        _game.showMessagePopup(saveFailureMessage(result));
    }
}

void SaveLoad::render() {
    GameGUI::render();
    if (_saveNameVisible) {
        _saveNameGUI->render();
    }
}

void SaveLoad::addCharacterArrows() {
    const auto gff = _services.resource.gffs.get(guiResRef("map"), resource::ResType::Gui);
    if (!gff) {
        throw resource::ResourceNotFoundException("GUI not found: " + guiResRef("map"));
    }
    const auto layout = resource::generated::parseGUI(*gff);
    auto up = std::find_if(layout.CONTROLS.begin(), layout.CONTROLS.end(), [](const auto &control) {
        return control.TAG == "BTN_UP";
    });
    if (up == layout.CONTROLS.end()) {
        // Without character arrows, list every character's saves.
        _characterFilterAvailable = false;
        return;
    }
    // The arrows are the map's, which step through its notes, turned to
    // point sideways and drawn in this screen's colours.
    auto addArrow = [this, &up](std::string tag, int left, Control::Border::FillTransform turn) {
        auto arrow = *up;
        arrow.TAG = std::move(tag);
        arrow.EXTENT.LEFT = left;
        arrow.EXTENT.TOP = kCharacterArrowTop;
        auto control = std::shared_ptr<Control>(_gui->newControl(ControlType::Button, arrow.TAG));
        control->load(arrow);
        control->setBorderFillTransform(turn);
        control->setHilightFillTransform(turn);
        control->setBorderColor(_baseColor);
        control->setHilightColor(_hilightColor);
        _gui->addControlToFront(control, IGUI::ControlCoordinates::Authored);
        return std::static_pointer_cast<Button>(control);
    };
    _controls.BTN_CHARLEFT = addArrow("BTN_CHARLEFT", kCharacterArrowLeft, Control::Border::FillTransform::Rotate270);
    _controls.BTN_CHARRIGHT = addArrow("BTN_CHARRIGHT", kCharacterArrowRight, Control::Border::FillTransform::Rotate90);
}

void SaveLoad::refresh() {
    hideSaveName();
    _controls.BTN_SAVELOAD->setTextMessage(_services.resource.strings.getText(
        _mode == SaveLoadMode::Save ? kStrRefSave : kStrRefLoad));
    _character.reset();
    _charactersNamed = false;
    loadSaves();
    listSavedGames(0);
}

void SaveLoad::loadSaves() {
    _saves = detail::prepareSaveBrowserEntries(
        _game.savedGames(), _game.isTSL(), _mode, undatedSaveTime());
    if (!_game.isTSL()) {
        for (auto &save : _saves) {
            // A folder marked corrupt is not read any further, and one without
            // an archive has none to read.
            if (!save.metadata.pcName.empty() || !save.valid() || !save.hasArchive) {
                continue;
            }
            std::error_code ec;
            const auto written = std::filesystem::last_write_time(save.descriptor.archive, ec);
            auto known = _archivedCharacters.find(save.descriptor.directory);
            if (ec || known == _archivedCharacters.end() || known->second.written != written) {
                ArchivedCharacter character {written, savedGameCharacterName(save)};
                known = _archivedCharacters.insert_or_assign(save.descriptor.directory, std::move(character)).first;
            }
            save.metadata.pcName = known->second.name;
        }
    }
    refreshCharacters();
}

// The saves name their characters. The list opens on the party's character
// when a game is in progress, whether or not a save names it yet, and
// otherwise on the character of the first save. Without the character
// arrows it opens on none, listing every save. The characters are named
// once as the screen opens: a delete or a save keeps them, and the one shown,
// even when none of its saves is left.
void SaveLoad::refreshCharacters() {
    if (_charactersNamed) {
        return;
    }
    _charactersNamed = true;
    _characters.clear();
    if (!_characterFilterAvailable) {
        _character.reset();
        return;
    }
    for (const auto &save : _saves) {
        const auto &name = save.metadata.pcName;
        if (!name.empty() && std::find(_characters.begin(), _characters.end(), name) == _characters.end()) {
            _characters.push_back(name);
        }
    }
    std::string current;
    if (_mode != SaveLoadMode::LoadFromMainMenu) {
        current = _game.party().playerCharacterName();
        if (!current.empty() && std::find(_characters.begin(), _characters.end(), current) == _characters.end()) {
            _characters.insert(_characters.begin(), current);
        }
    }
    if (_character && std::find(_characters.begin(), _characters.end(), *_character) != _characters.end()) {
        return;
    }
    if (!current.empty()) {
        _character = std::move(current);
    } else if (!_characters.empty()) {
        _character = _characters.front();
    } else {
        _character.reset();
    }
}

void SaveLoad::showNextCharacter(int step) {
    if (_characters.empty()) {
        return;
    }
    const int count = static_cast<int>(_characters.size());
    auto shown = std::find(_characters.begin(), _characters.end(), _character.value_or(std::string()));
    const int index = shown == _characters.end() ? 0 : static_cast<int>(shown - _characters.begin());
    _character = _characters[((index + step) % count + count) % count];
    listSavedGames(0);
}

bool SaveLoad::isListed(const SavedGame &save) const {
    return !_character || save.metadata.pcName.empty() || save.metadata.pcName == *_character;
}

void SaveLoad::listSavedGames(int selectedRow) {
    auto &list = *_controls.LB_GAMES;
    list.clearItems();
    // Each row is a save entry high.
    list.setItemAuthoredHeight(_game.isTSL() ? kTSLSaveRowHeight : kK1SaveRowHeight);
    // TSL names the shown character above the screenshot; KotOR's layout has
    // no such label, and names it in the title.
    std::string title = _services.resource.strings.getText(
        _mode == SaveLoadMode::Save ? kStrRefSaveGame : kStrRefLoadGame);
    if (_controls.LBL_PCNAME) {
        _controls.LBL_PCNAME->setTextMessage(_character.value_or(std::string()));
    } else if (_character) {
        title += " - " + *_character;
    }
    _controls.LBL_PANELNAME->setTextMessage(std::move(title));
    auto &proto = list.protoItem();
    float textWidth = std::max(0.0f, static_cast<float>(proto.extent().width - 2 * proto.border().dimension));
    if (_mode == SaveLoadMode::Save) {
        ListBox::Item item;
        item.tag = kNewSaveRowTag;
        item.text = _services.resource.strings.getText(kStrRefNewSave);
        list.addItem(std::move(item));
    }
    for (size_t i = 0; i < _saves.size(); ++i) {
        const auto &save = _saves[i];
        if (!isListed(save)) {
            continue;
        }
        ListBox::Item item;
        item.tag = std::to_string(i);
        item.text = elideLinesToWidth(rowText(save), *proto.text().font, textWidth);
        // A TSL save made with modifications is greyed, as modifications are
        // never in use.
        if (_game.isTSL() && savedModded(save.metadata)) {
            item.textColor = kTSLColorDisabledText;
        }
        list.addItem(std::move(item));
    }
    // The selection describes its row; a list left with none, as filling it
    // leaves it, is described as such.
    int row = detail::selectionAfterDelete(selectedRow, list.getItemCount());
    list.setSelectedItemIndex(row);
    if (row < 0) {
        describeRow(row);
    }
    // The list takes the keyboard afresh.
    _gui->clearActiveControl();
    _gui->setActiveControl(*_controls.LB_GAMES);
}

// A button is shown usable, or unusable as a Delete with no save to delete;
// KotOR's border shows it too.
void SaveLoad::colourButton(Button &button, bool usable) const {
    showButtonUsable(button, usable);
    if (!isTSL()) {
        button.setBorderColor(usable ? kColorWhite : kColorDisabledIcon);
    }
}

void SaveLoad::describeRow(int row) {
    const bool tsl = _game.isTSL();
    const auto save = rowSave(row);

    if (tsl) {
        if (row < 0) {
            _controls.LBL_TIMEPLAYED->setTextMessage("");
        } else {
            const auto [hours, minutes] = playedHoursAndMinutes(save ? save->get().metadata.timePlayed : 0);
            _controls.LBL_TIMEPLAYED->setTextMessage(_game.getInterfaceText(
                kStrRefTimePlayed, {{0, hours}, {1, minutes}}));
        }
    }

    std::string planetName;
    std::string areaName;
    std::shared_ptr<Texture> screenshot;
    // The pictures a save names are shown by name, missing ones too.
    std::string screenshotResRef;
    std::array<std::string, 3> portraits;
    std::string screenshotText;
    bool cheatUsed = false;
    if (save && save->get().valid()) {
        const auto &metadata = save->get().metadata;
        std::tie(planetName, areaName) = detail::splitAreaName(metadata.areaName, tsl);
        portraits = {metadata.portrait0, metadata.portrait1, metadata.portrait2};
        // A save made on entering a module shows its module's load screen.
        if (metadata.pcAutoSave || metadata.rebootAutoSave) {
            screenshotResRef = metadata.screenshot;
        } else if (save->get().screenshot) {
            try {
                auto screenshotBytes = *save->get().screenshot;
                MemoryInputStream stream {screenshotBytes};
                TgaReader reader {stream, "save_screen", TextureUsage::GUI};
                reader.load();
                screenshot = reader.texture();
                if (screenshot) {
                    screenshot->init();
                }
            } catch (const std::exception &e) {
                warn("Unable to decode save thumbnail: " + std::string(e.what()), LogChannel::Resources);
            }
        }
        cheatUsed = savedWithCheat(metadata, tsl);
        if (cheatUsed) {
            screenshotText = kCheatUsedText;
        }
    } else if (row < 0 && _mode != SaveLoadMode::Save) {
        // The shown character has no save to load: TSL says so, and KotOR
        // says there are no saved games.
        screenshotText = _services.resource.strings.getText(tsl ? kStrRefNoCharacterSaves : kStrRefNoSavedGames);
    } else {
        screenshotText = _services.resource.strings.getText(kStrRefNewSave);
    }

    // While a save asked for is pending, nothing is saved, loaded or deleted;
    // a save that is not loadable is not loaded either.
    const bool unloadable = _mode != SaveLoadMode::Save && save && !detail::isLoadable(*save);
    _controls.BTN_SAVELOAD->setDisabled(_pendingRequestId.has_value() || unloadable);
    // Any save can be deleted, a corrupt one too.
    _controls.BTN_DELETE->setDisabled(!save || _pendingRequestId.has_value());
    colourButton(*_controls.BTN_DELETE, save.has_value());
    _controls.LBL_PLANETNAME->setTextMessage(std::move(planetName));
    _controls.LBL_AREANAME->setTextMessage(std::move(areaName));
    if (!screenshotResRef.empty()) {
        _controls.LBL_SCREENSHOT->setBorderFill(std::move(screenshotResRef));
    } else {
        _controls.LBL_SCREENSHOT->setBorderFill(std::move(screenshot));
    }
    _controls.LBL_SCREENSHOT->setTextMessage(std::move(screenshotText));
    _controls.LBL_SCREENSHOT->setTextColor(cheatUsed ? kColorYellow : _screenshotTextColor);
    _controls.LBL_PM1->setBorderFill(std::move(portraits[0]));
    _controls.LBL_PM2->setBorderFill(std::move(portraits[1]));
    _controls.LBL_PM3->setBorderFill(std::move(portraits[2]));
}

void SaveLoad::activateRow(int row) {
    if (row < 0 || row >= _controls.LB_GAMES->getItemCount()) {
        return;
    }
    const auto save = rowSave(row);
    switch (detail::evaluateSaveBrowserActivation(_mode, _pendingRequestId.has_value(), save)) {
    case detail::SaveBrowserActivation::SaveNew:
        if (!hasSaveSpace()) {
            return;
        }
        showSaveName(std::nullopt, "");
        break;
    case detail::SaveBrowserActivation::SaveExisting: {
        // Overwriting a save is not refused for want of free space, and
        // replaces the folder of the save chosen.
        uint32_t slot = save->get().slot;
        std::string name = save->get().metadata.savegameName;
        auto directory = save->get().descriptor.directory;
        _game.showConfirmPopup(
            _services.resource.strings.getText(kStrRefConfirmOverwrite),
            [this, slot, name, directory]() { showSaveName(slot, name, directory); });
        break;
    }
    case detail::SaveBrowserActivation::ConfirmLoad: {
        SavedGame chosen = save->get();
        _game.showConfirmPopup(
            _services.resource.strings.getText(kStrRefConfirmLoad),
            [this, chosen]() { loadGame(chosen); });
        break;
    }
    case detail::SaveBrowserActivation::Load:
        loadGame(save->get());
        break;
    case detail::SaveBrowserActivation::None:
        break;
    }
}

void SaveLoad::back() {
    leave(true);
}

void SaveLoad::exitScreen() {
    leave(false);
}

void SaveLoad::leave(bool back) {
    hideSaveName();
    switch (detail::saveBrowserExit(_mode, back)) {
    case detail::SaveBrowserExit::MainMenu:
        _game.openMainMenu();
        break;
    case detail::SaveBrowserExit::OptionsTab:
        // The screen lies over the menu, which shows its options page again
        // without opening anew.
        _game.openInGameMenuPage(InGameMenuTab::Options);
        break;
    case detail::SaveBrowserExit::DeathScreen:
        _game.displayDeathMessage();
        break;
    case detail::SaveBrowserExit::EndGame:
        _game.requestEndGame();
        break;
    }
}

bool SaveLoad::hasSaveSpace() {
    // The options count as written once the configuration file holds something.
    const auto &configuration = _game.options().game.configurationPath;
    std::error_code error;
    const auto configurationSize = std::filesystem::file_size(configuration, error);
    const bool optionsWritten = !error && configurationSize > 0;
    const uint64_t requiredBlocks = detail::requiredSaveSpace(optionsWritten) / kSaveSpaceBlockSize;
    // Space that cannot be measured refuses nothing.
    const auto freeSpace = savedGamesFreeSpace(_game.gamePath());
    if (!freeSpace) {
        return true;
    }
    const uint64_t freeBlocks = *freeSpace / kSaveSpaceBlockSize;
    if (freeBlocks >= requiredBlocks) {
        return true;
    }
    _game.showMessagePopup(_game.getInterfaceText(
        _game.isTSL() ? kStrRefNoSpace : kStrRefK1NoSpace, {{0, saveSpaceShortfall(requiredBlocks, freeBlocks)}}));
    return false;
}

void SaveLoad::showSaveName(std::optional<uint32_t> slot, const std::string &name,
                            std::optional<std::filesystem::path> directory) {
    _saveNameSlot = slot;
    _saveNameDirectory = std::move(directory);
    _saveNameInput.setText(name);
    _saveNameControls.EDITBOX->setTextMessage(name);
    _saveNameVisible = true;
    // The box takes the keyboard as the panel comes up, sounding as it is
    // entered.
    _saveNameGUI->clearActiveControl();
    playEnterSound();
    _saveNameGUI->selectActiveControl(*_saveNameControls.EDITBOX);
    _saveNameGUI->hoverOnOpening(_game.pointerPosition());
}

bool SaveLoad::saveNameBoxHoldsKeyboard() const {
    auto active = _saveNameGUI->activeControl();
    return active && &active->get() == _saveNameControls.EDITBOX.get();
}

// The box leaving takes the hilight from the control under the pointer.
void SaveLoad::hideSaveName() {
    _saveNameVisible = false;
    _saveNameGUI->clearSelection();
}

void SaveLoad::confirmSaveName() {
    std::string name {_saveNameBuffer.empty() ? std::string_view() : _saveNameBuffer.str()};
    hideSaveName();
    writeGame(_saveNameSlot, name, _saveNameDirectory);
}

// The save is asked for, and once it is taken the screen closes; a save not
// taken says why, and a taken save that fails says so as it does (saveEnded).
// A save written over keeps its slot and replaces its folder.
void SaveLoad::writeGame(std::optional<uint32_t> slot, const std::string &name,
                         std::optional<std::filesystem::path> directory) {
    auto target = slot ? slot : nextManualSaveSlot(usedSaveSlots(_game.gamePath()));
    if (!target) {
        _game.showMessagePopup(_services.resource.strings.getText(kStrRefNoFreeSlot));
        return;
    }
    auto result = _game.requestManualSave(*target, name, std::move(directory));
    if (result.status != SaveStatus::Accepted) {
        _game.showMessagePopup(saveFailureMessage(result));
        return;
    }
    _pendingRequestId = result.requestId;
    exitScreen();
}

bool SaveLoad::consumeTerminalResult(
    const std::optional<SaveResult> &result) {
    if (!_pendingRequestId || !result ||
        result->requestId != *_pendingRequestId ||
        result->status == SaveStatus::Accepted) {
        return false;
    }
    _pendingRequestId.reset();
    return true;
}

// The saves are listed most recent first, and names are compared whatever
// their case. A folder marked corrupt, or whose description cannot be read,
// names no character, so it does not hide the saves listed after it. A save
// without a timestamp is listed as made now, but how old it is isn't known, so
// one with a timestamp comes before it here.
std::optional<std::reference_wrapper<const SavedGame>> SaveLoad::mostRecentSave() const {
    const std::string pcName = _game.party().playerCharacterName();
    std::optional<std::reference_wrapper<const SavedGame>> undated;
    for (const auto &save : _saves) {
        if (!save.valid() || !detail::isLoadable(save) || !boost::iequals(save.metadata.pcName, pcName)) {
            continue;
        }
        if (save.metadata.timestamp) {
            return save;
        }
        if (!undated) {
            undated = save;
        }
    }
    return undated;
}

void SaveLoad::loadGame(const SavedGame &save) {
    const bool fromMainMenu = _mode == SaveLoadMode::LoadFromMainMenu;
    // Hand over the folder discovered by indexing. Reducing it to a name here
    // would make the loader resolve the directory a second time, and the
    // entity it found need not be the one the player selected. From the main
    // menu its music fades out as the load begins.
    _game.loadChosenGame(save.descriptor, fromMainMenu);
}

void SaveLoad::deleteGame(int row) {
    const auto save = rowSave(row);
    if (!save || _pendingRequestId) {
        return;
    }
    const auto descriptor = save->get().descriptor;
    _game.showConfirmPopup(
        _services.resource.strings.getText(kStrRefConfirmDelete),
        [this, descriptor, row]() {
            if (!deleteSavedGame(_game.gamePath(), descriptor)) {
                warn("Unable to delete saved game '" + descriptor.directory.string() + "'", LogChannel::Game);
                _game.showMessagePopup("The selected save could not be deleted.");
            }
            // A delete that fails can have removed some of the folder's files.
            loadSaves();
            if (detail::closesEmptyList(_mode, _saves.size())) {
                exitScreen();
                _game.showNoSavedGamesMessage();
                return;
            }
            listSavedGames(row);
        });
}

void SaveLoad::setMode(SaveLoadMode mode) {
    _mode = mode;
}

// TSL dates a save without a timestamp as made now in game; from the main
// menu it gives no date and lists the save after the dated ones.
uint64_t SaveLoad::undatedSaveTime() const {
    return _mode == SaveLoadMode::LoadFromMainMenu ? 0 : currentFileTime();
}

std::string SaveLoad::dateText(const SavedGame &save) {
    static const char *const kMonths[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const uint64_t timestamp = save.metadata.timestamp.value_or(undatedSaveTime());
    if (timestamp == 0) {
        return std::string();
    }
    auto time = saveTime(timestamp);
    return _game.getInterfaceText(kStrRefDate, {{0, kMonths[time.month - 1]},
                                                {1, zeroPadded(time.day, 2)},
                                                {2, zeroPadded(time.year, 4)},
                                                {3, zeroPadded(time.hour, 2)},
                                                {4, zeroPadded(time.minute, 2)},
                                                {5, zeroPadded(time.second, 2)}});
}

std::string SaveLoad::rowText(const SavedGame &save) {
    auto &strings = _services.resource.strings;
    const auto &metadata = save.metadata;
    if (_game.isTSL()) {
        const std::string prefix = savedModded(metadata) ? kModdedPrefix : "";
        if (save.slot >= 2) {
            auto date = dateText(save);
            return prefix + _game.getInterfaceText(kStrRefSaveRow, {{0, std::to_string(metadata.saveNumber.value_or(0))},
                                                                    {1, metadata.savegameName},
                                                                    {2, date}});
        }
        std::string title;
        if (save.slot == 1) {
            title = strings.getText(kStrRefAutoSave);
        } else if (save.corrupt) {
            title = save.descriptor.directory.filename().string();
        } else {
            title = strings.getText(kStrRefQuickSave);
        }
        return prefix + title + "\n" + dateText(save);
    }
    const auto [hours, minutes] = playedHoursAndMinutes(metadata.timePlayed);
    if (save.slot >= 2) {
        return _game.getInterfaceText(kStrRefK1SaveRow, {{0, std::to_string(save.slot - 1)},
                                                         {1, hours},
                                                         {2, minutes},
                                                         {3, metadata.savegameName}});
    }
    auto title = strings.getText(save.slot == 1 ? kStrRefAutoSave : kStrRefK1QuickSave);
    return title + _game.getInterfaceText(kStrRefK1TimePlayed, {{0, hours}, {1, minutes}});
}

std::optional<std::reference_wrapper<const SavedGame>> SaveLoad::rowSave(int row) const {
    if (row < 0 || row >= _controls.LB_GAMES->getItemCount()) {
        return std::nullopt;
    }
    const auto &tag = _controls.LB_GAMES->getItemAt(row).tag;
    if (tag == kNewSaveRowTag) {
        return std::nullopt;
    }
    return _saves[std::stoul(tag)];
}

} // namespace game
} // namespace reone
