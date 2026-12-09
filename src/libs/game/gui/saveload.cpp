/* Copyright (c) 2020-2026 The reone project contributors */

#include "reone/game/gui/saveload.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

#include <boost/algorithm/string.hpp>

#include "reone/game/game.h"
#include "reone/graphics/font.h"
#include "reone/graphics/format/tgareader.h"
#include "reone/graphics/texture.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;
using namespace reone::gui;

namespace reone {
namespace game {
namespace {

constexpr int kStrRefLoadGame = 1585;
constexpr int kStrRefSave = 1587;
constexpr int kStrRefSaveGame = 1588;
constexpr int kStrRefLoad = 1589;
constexpr int kStrRefConfirmOverwrite = 1591;
constexpr int kStrRefConfirmDelete = 1592;
constexpr int kStrRefChangeCharacter = 38693;

// KotOR's arrows that change the character, in the layout's units: at the
// ends of the title bar, level with the title.
constexpr int kCharacterArrowLeft = 130;
constexpr int kCharacterArrowRight = 490;
constexpr int kCharacterArrowTop = 40;

std::string playedTime(uint32_t seconds) {
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << seconds / 3600 << ':'
        << std::setw(2) << (seconds / 60) % 60 << ':'
        << std::setw(2) << seconds % 60;
    return out.str();
}

std::string elideToWidth(
    std::string text,
    const Font &font,
    float maxWidth) {
    if (font.measure(text) <= maxWidth) return text;
    static const std::string suffix = "...";
    while (!text.empty() && font.measure(text + suffix) > maxWidth) {
        text.pop_back();
    }
    return text + suffix;
}

std::string saveListText(
    const SavedGame &save,
    const Font &font,
    float maxWidth) {
    auto hours = save.metadata.timePlayed / 3600;
    auto minutes = (save.metadata.timePlayed / 60) % 60;
    auto name = save.metadata.savegameName.empty()
                    ? save.descriptor.directory.filename().string()
                    : save.metadata.savegameName;
    return saveGameNumberLabel(save) + " - " +
           std::to_string(hours) + "H " + std::to_string(minutes) +
           "M\n" + elideToWidth(std::move(name), font, maxWidth);
}

std::string terminalMessage(const SaveResult &result) {
    if (result.durable) {
        return result.cleanupPending
                   ? "Game saved. Cleanup of the previous slot is pending."
                   : "Game saved successfully.";
    }
    switch (result.status) {
    case SaveStatus::Busy: return "Another save is already in progress.";
    case SaveStatus::NotAllowed: return "The game cannot be saved at this time.";
    case SaveStatus::SnapshotFailure: return "The current game state could not be captured.";
    case SaveStatus::SerializationFailure: return "The save data could not be prepared.";
    case SaveStatus::PublicationFailure: return "The save slot could not be written.";
    case SaveStatus::InternalExecutionFailure: return "The save could not be completed.";
    case SaveStatus::Cancelled: return "The save was cancelled.";
    default: return "The save could not be completed.";
    }
}

} // namespace

namespace detail {

std::vector<SavedGame> prepareSaveBrowserEntries(
    std::vector<SavedGame> saves,
    bool tsl,
    SaveLoadMode mode) {

    if (mode == SaveLoadMode::Save) {
        saves.erase(
            std::remove_if(saves.begin(), saves.end(),
                           [](const auto &save) { return save.slot < 2; }),
            saves.end());
    }
    std::sort(saves.begin(), saves.end(), [tsl](const auto &a, const auto &b) {
        if (!tsl) return a.slot < b.slot;
        auto aTimestamp = a.metadata.timestamp.value_or(0);
        auto bTimestamp = b.metadata.timestamp.value_or(0);
        if (aTimestamp != bTimestamp) return aTimestamp > bTimestamp;
        return a.slot > b.slot;
    });
    return saves;
}

SaveBrowserActivation evaluateSaveBrowserActivation(
    SaveLoadMode mode,
    bool pending,
    bool hasSelectedSlot,
    bool selectedSlotExists) {

    if (pending) return SaveBrowserActivation::None;
    if (mode == SaveLoadMode::Save) {
        if (!hasSelectedSlot) return SaveBrowserActivation::SaveNew;
        return selectedSlotExists ? SaveBrowserActivation::SaveExisting
                                  : SaveBrowserActivation::None;
    }
    return hasSelectedSlot && selectedSlotExists
               ? SaveBrowserActivation::LoadExisting
               : SaveBrowserActivation::None;
}

} // namespace detail

void SaveLoad::onGUILoaded() {
    if (!_game.isTSL()) loadBackground(BackgroundType::Menu);
    bindControls();
    if (!_controls.BTN_FILTER) addCharacterArrows();
    _controls.LBL_PLANETNAME->setVisible(false);
    _controls.LBL_AREANAME->setVisible(false);
    _controls.LB_GAMES->setSelectionMode(ListBox::SelectionMode::OnClick);
    _controls.LB_GAMES->setPadding(3);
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
    _controls.LB_GAMES->setOnItemClick([this](const std::string &tag) {
        chooseGame(tag);
    });
    _controls.LB_GAMES->setOnItemDoubleClick([this](const std::string &) {
        activateSelection();
    });

    _controls.BTN_SAVELOAD->setOnClick([this]() {
        activateSelection();
    });
    _controls.BTN_DELETE->setOnClick([this]() {
        int selected = getSelectedSaveNumber();
        if (selected >= 0 && !_pendingRequestId) deleteGame(static_cast<uint32_t>(selected));
    });
    if (_controls.BTN_FILTER) {
        _controls.BTN_FILTER->setOnClick([this]() {
            if (!_pendingRequestId) showNextCharacter(1);
        });
    }
    if (_controls.BTN_CHARLEFT) {
        _controls.BTN_CHARLEFT->setOnClick([this]() {
            if (!_pendingRequestId) showNextCharacter(-1);
        });
        _controls.BTN_CHARRIGHT->setOnClick([this]() {
            if (!_pendingRequestId) showNextCharacter(1);
        });
    }
    _controls.BTN_BACK->setOnClick([this]() {
        if (_saveNameVisible) {
            hideSaveName();
        } else if (_mode == SaveLoadMode::LoadFromMainMenu) {
            dismissTransientState();
            _game.openMainMenu();
        } else if (_mode == SaveLoadMode::LoadAfterDeath) {
            // Backing out of the load after the party has fallen ends the game.
            dismissTransientState();
            _game.requestEndGame();
        } else {
            dismissTransientState();
            _game.openInGame();
        }
    });

    _saveNameGUI = _services.gui.guis.get(guiResRef("savename"), [this](IGUI &gui) {
        gui.setResolution(_game.isTSL() ? 800 : 640, _game.isTSL() ? 600 : 480);
        gui.setScaling(GUI::ScalingMode::Center);
        gui.setImageButtonTextPulses(_game.isTSL());
    });
    if (_saveNameGUI) {
        _saveNameControls.BTN_CANCEL = std::static_pointer_cast<Button>(_saveNameGUI->findControl("BTN_CANCEL"));
        _saveNameControls.BTN_OK = std::static_pointer_cast<Button>(_saveNameGUI->findControl("BTN_OK"));
        _saveNameControls.EDITBOX = std::static_pointer_cast<Label>(_saveNameGUI->findControl("EDITBOX"));
        _saveNameControls.LBL_TITLE = std::static_pointer_cast<Label>(_saveNameGUI->findControl("LBL_TITLE"));
        _saveNameControls.LBL_TITLE->setTextMessage(_services.resource.strings.getText(kStrRefSaveGame));
        _saveNameControls.BTN_CANCEL->setOnClick([this]() { hideSaveName(); });
        _saveNameControls.BTN_OK->setOnClick([this]() { confirmSaveName(); });
    }
    _confirmation = std::make_unique<ConfirmPopup>(_game, _services);
    _confirmation->init();
}

bool SaveLoad::handle(const input::Event &event) {
    if (_confirmation && _confirmation->isVisible()) {
        return _confirmation->handle(event);
    }
    if (_saveNameVisible && _saveNameGUI) {
        if (_saveNameInput.handle(event)) {
            _saveNameControls.EDITBOX->setTextMessage(std::string(_saveNameBuffer.str()));
            return true;
        }
        return _saveNameGUI->handle(event);
    }
    // In KotOR, left and right change the character, as the arrows do; TSL
    // changes it with its Filter button alone.
    if (!_game.isTSL() && event.type == input::EventType::KeyDown && !_pendingRequestId &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right)) {
        showNextCharacter(event.key.code == input::KeyCode::Left ? -1 : 1);
        return true;
    }
    return GameGUI::handle(event);
}

void SaveLoad::update(float dt) {
    GameGUI::update(dt);
    if (_confirmation && _confirmation->isVisible()) {
        _confirmation->update(dt);
    }
    if (_saveNameVisible && _saveNameGUI) _saveNameGUI->update(dt);
    const auto &result = _game.lastSaveResult();
    if (!consumeTerminalResult(result)) return;
    _controls.BTN_SAVELOAD->setDisabled(false);
    showStatus(terminalMessage(*result));
    if (result->durable) refreshSavedGames();
}

void SaveLoad::render() {
    GameGUI::render();
    if (_confirmation && _confirmation->isVisible()) {
        _confirmation->render();
    }
    if (_saveNameVisible && _saveNameGUI) _saveNameGUI->render();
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
    dismissTransientState();
    _controls.BTN_SAVELOAD->setTextMessage(_services.resource.strings.getText(
        _mode == SaveLoadMode::Save ? kStrRefSave : kStrRefLoad));
    _controls.LBL_AREANAME->setVisible(false);
    _character.reset();
    _charactersNamed = false;
    refreshSavedGames();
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
    if (_characters.empty()) return;
    const int count = static_cast<int>(_characters.size());
    auto shown = std::find(_characters.begin(), _characters.end(), _character.value_or(std::string()));
    const int index = shown == _characters.end() ? 0 : static_cast<int>(shown - _characters.begin());
    _character = _characters[((index + step) % count + count) % count];
    listSavedGames(0);
}

bool SaveLoad::isListed(const SavedGame &save) const {
    return !_character || save.metadata.pcName.empty() || save.metadata.pcName == *_character;
}

void SaveLoad::activateSelection() {
    int selected = getSelectedSaveNumber();
    auto save = selected < 0 ? nullptr : findSave(static_cast<uint32_t>(selected));
    auto activation = detail::evaluateSaveBrowserActivation(
        _mode, _pendingRequestId.has_value(), selected >= 0, save != nullptr);
    switch (activation) {
    case detail::SaveBrowserActivation::SaveNew:
        showSaveName(getNewSaveNumber(), "");
        break;
    case detail::SaveBrowserActivation::SaveExisting:
        showSaveName(static_cast<uint32_t>(selected), save->metadata.savegameName);
        break;
    case detail::SaveBrowserActivation::LoadExisting:
        debug(LogChannel::Loading, "SaveLoad: dispatching selected load slot %d", selected);
        loadGame(static_cast<uint32_t>(selected));
        break;
    case detail::SaveBrowserActivation::None:
        break;
    }
}

void SaveLoad::refreshSavedGames(int row) {
    _saves = detail::prepareSaveBrowserEntries(
        _game.savedGames(), _game.isTSL(), _mode);
    if (!_game.isTSL()) {
        for (auto &save : _saves) {
            if (!save.metadata.pcName.empty()) continue;
            std::error_code ec;
            const auto written = std::filesystem::last_write_time(save.descriptor.archive, ec);
            auto known = _archivedCharacters.find(save.descriptor.directory);
            if (ec || known == _archivedCharacters.end() || known->second.written != written) {
                known = _archivedCharacters.insert_or_assign(
                    save.descriptor.directory, ArchivedCharacter {written, savedGameCharacterName(save)}).first;
            }
            save.metadata.pcName = known->second.name;
        }
    }
    refreshCharacters();
    listSavedGames(row);
}

void SaveLoad::listSavedGames(int row) {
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
    _selectedSaveSlot.reset();
    _controls.LBL_AREANAME->setTextMessage("");
    _controls.LBL_AREANAME->setVisible(false);
    _controls.LBL_PLANETNAME->setTextMessage("");
    _controls.LBL_PLANETNAME->setVisible(false);
    _controls.LB_GAMES->clearItems();
    if (_mode == SaveLoadMode::Save) {
        ListBox::Item item;
        item.tag = "new";
        item.text = "New Save Game";
        _controls.LB_GAMES->addItem(std::move(item));
    }
    for (const auto &save : _saves) {
        if (!isListed(save)) continue;
        ListBox::Item item;
        item.tag = std::to_string(save.slot);
        auto &proto = _controls.LB_GAMES->protoItem();
        float textWidth = static_cast<float>(
            proto.extent().width - 2 * proto.border().dimension);
        item.text = saveListText(
            save, *proto.text().font, std::max(0.0f, textWidth));
        _controls.LB_GAMES->addItem(std::move(item));
    }
    if (_controls.LBL_SCREENSHOT) {
        _controls.LBL_SCREENSHOT->setBorderFill(std::shared_ptr<Texture>());
    }
    if (_controls.LBL_PM1) {
        _controls.LBL_PM1->setBorderFill(std::shared_ptr<Texture>());
    }
    if (_controls.LBL_PM2) {
        _controls.LBL_PM2->setBorderFill(std::shared_ptr<Texture>());
    }
    if (_controls.LBL_PM3) {
        _controls.LBL_PM3->setBorderFill(std::shared_ptr<Texture>());
    }
    _controls.BTN_DELETE->setDisabled(true);
    _controls.BTN_SAVELOAD->setDisabled(_mode != SaveLoadMode::Save);
    _controls.BTN_SAVELOAD->setVisible(_mode == SaveLoadMode::Save);
    // The game at the row is selected and shown, the last when the list is
    // shorter; the list then takes the keyboard afresh, which shows its first
    // game when none is selected.
    const int count = _controls.LB_GAMES->getItemCount();
    if (row > 0 && count > 0) {
        const int selected = std::min(row, count - 1);
        _controls.LB_GAMES->setSelectedItemIndex(selected);
        chooseGame(_controls.LB_GAMES->getItemAt(selected).tag);
    }
    _gui->clearActiveControl();
    _gui->setActiveControl(*_controls.LB_GAMES);
}

void SaveLoad::chooseGame(const std::string &tag) {
    _selectedSaveSlot.reset();
    if (tag != "new") {
        try {
            _selectedSaveSlot = static_cast<uint32_t>(std::stoul(tag));
        } catch (const std::exception &) {
        }
    }
    refreshSelection();
}

void SaveLoad::refreshSelection() {
    int selected = getSelectedSaveNumber();
    const SavedGame *save = selected < 0 ? nullptr : findSave(selected);
    _controls.BTN_DELETE->setDisabled(!save || _pendingRequestId.has_value());
    _controls.BTN_SAVELOAD->setDisabled(
        _pendingRequestId.has_value() || (_mode != SaveLoadMode::Save && !save));
    _controls.BTN_SAVELOAD->setVisible(
        _mode == SaveLoadMode::Save || static_cast<bool>(save));
    if (!save) {
        _controls.LBL_AREANAME->setTextMessage("");
        _controls.LBL_AREANAME->setVisible(false);
        _controls.LBL_PLANETNAME->setTextMessage("");
        _controls.LBL_PLANETNAME->setVisible(false);
        if (_controls.LBL_SCREENSHOT) {
            _controls.LBL_SCREENSHOT->setBorderFill(std::shared_ptr<Texture>());
        }
        if (_controls.LBL_PM1) {
            _controls.LBL_PM1->setBorderFill(std::shared_ptr<Texture>());
        }
        if (_controls.LBL_PM2) {
            _controls.LBL_PM2->setBorderFill(std::shared_ptr<Texture>());
        }
        if (_controls.LBL_PM3) {
            _controls.LBL_PM3->setBorderFill(std::shared_ptr<Texture>());
        }
        return;
    }
    std::shared_ptr<Texture> screenshot;
    if (save->screenshot) {
        try {
            auto screenshotBytes = *save->screenshot;
            MemoryInputStream stream(screenshotBytes);
            TgaReader reader(stream, "save_screen", TextureUsage::GUI);
            reader.load();
            screenshot = reader.texture();
            if (screenshot) screenshot->init();
        } catch (const std::exception &e) {
            warn("Unable to decode save thumbnail: " + std::string(e.what()), LogChannel::Resources);
        }
    }
    if (_controls.LBL_SCREENSHOT) {
        _controls.LBL_SCREENSHOT->setBorderFill(std::move(screenshot));
    }
    auto separator = save->metadata.areaName.find(" - ");
    auto planetName = separator == std::string::npos
                          ? std::string()
                          : save->metadata.areaName.substr(0, separator);
    auto areaName = separator == std::string::npos
                        ? save->metadata.areaName
                        : save->metadata.areaName.substr(separator + 3);
    if (_controls.LBL_AREANAME) {
        _controls.LBL_AREANAME->setTextMessage(std::move(areaName));
        _controls.LBL_AREANAME->setVisible(true);
    }
    if (_controls.LBL_PLANETNAME) {
        _controls.LBL_PLANETNAME->setTextMessage(std::move(planetName));
        _controls.LBL_PLANETNAME->setVisible(true);
    }
    if (_controls.LBL_TIMEPLAYED) {
        _controls.LBL_TIMEPLAYED->setTextMessage(playedTime(save->metadata.timePlayed));
    }
    auto loadPortrait = [this](const std::string &resRef) {
        std::shared_ptr<Texture> portrait;
        if (resRef.empty()) return portrait;
        try {
            portrait = _services.resource.textures.get(
                resRef, TextureUsage::GUI);
        } catch (const std::exception &e) {
            warn("Unable to load save portrait: " + std::string(e.what()), LogChannel::Resources);
        }
        return portrait;
    };
    if (_controls.LBL_PM1) {
        _controls.LBL_PM1->setBorderFill(loadPortrait(save->metadata.portrait0));
    }
    if (_controls.LBL_PM2) {
        _controls.LBL_PM2->setBorderFill(loadPortrait(save->metadata.portrait1));
    }
    if (_controls.LBL_PM3) {
        _controls.LBL_PM3->setBorderFill(loadPortrait(save->metadata.portrait2));
    }
}

void SaveLoad::showStatus(std::string message) {
    _controls.LBL_AREANAME->setTextMessage(std::move(message));
    _controls.LBL_AREANAME->setVisible(true);
}

void SaveLoad::showSaveName(uint32_t slot, std::string name) {
    if (!_saveNameGUI) {
        saveGame(slot, std::move(name));
        return;
    }
    if (name.empty()) name = "Game " + std::to_string(slot);
    _saveNameSlot = slot;
    _saveNameInput.setText(name);
    _saveNameControls.EDITBOX->setTextMessage(name);
    _saveNameVisible = true;
}

void SaveLoad::hideSaveName() { _saveNameVisible = false; }

void SaveLoad::confirmSaveName() {
    auto name = std::string(_saveNameBuffer.str());
    hideSaveName();
    if (findSave(_saveNameSlot) && _confirmation) {
        auto slot = _saveNameSlot;
        _confirmation->showConfirm(
            _services.resource.strings.getText(kStrRefConfirmOverwrite),
            [this, slot, name = std::move(name)]() mutable {
                saveGame(slot, std::move(name));
            });
        return;
    }
    saveGame(_saveNameSlot, std::move(name));
}

void SaveLoad::saveGame(uint32_t number, std::string name) {
    auto result = _game.requestManualSave(number, std::move(name));
    if (result.status == SaveStatus::Accepted) {
        _pendingRequestId = result.requestId;
        _controls.BTN_SAVELOAD->setDisabled(true);
        _controls.BTN_DELETE->setDisabled(true);
        showStatus("Saving game...");
    } else {
        showStatus(terminalMessage(result));
    }
}

// The last save is the first one the load list offers for the current
// character: the list starts with that character's saves and those naming no
// character, most recent first. Only a save naming the character, in any
// case, can be launched.
bool SaveLoad::launchMostRecentSave() {
    const std::string pcName = _game.party().playerCharacterName();
    auto first = std::find_if(_saves.begin(), _saves.end(), [&pcName](const SavedGame &save) {
        return save.metadata.pcName == pcName || save.metadata.pcName.empty();
    });
    if (first == _saves.end() || !boost::iequals(first->metadata.pcName, pcName)) {
        return false;
    }
    loadGame(first->slot);
    return true;
}

void SaveLoad::loadGame(uint32_t number) {
    auto save = findSave(number);
    if (!save) return;
    try {
        // A load from the main menu first fades the menu music out.
        if (_mode == SaveLoadMode::LoadFromMainMenu) {
            _game.fadeOutMenuMusic();
        }
        // Hand over the slot discovered by indexing. Reducing it to a name here
        // would make the loader resolve the directory a second time, and the
        // entity it found need not be the one the player selected.
        _game.loadGame(save->descriptor);
    } catch (const std::exception &e) {
        warn("Unable to load selected save: " + std::string(e.what()), LogChannel::Loading);
        showStatus("The selected game could not be loaded.");
    }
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

void SaveLoad::dismissTransientState() {
    // SaveLoad is a persistent controller. Screen changes must discard only
    // view-local interaction state; an in-flight request remains observed.
    _selectedSaveSlot.reset();
    _saveNameVisible = false;
}

void SaveLoad::setMode(SaveLoadMode mode) { _mode = mode; }

int SaveLoad::getSelectedSaveNumber() const {
    return _selectedSaveSlot
               ? static_cast<int>(*_selectedSaveSlot)
               : -1;
}

uint32_t SaveLoad::getNewSaveNumber() const { return nextManualSaveSlot(_saves); }

const SavedGame *SaveLoad::findSave(uint32_t number) const {
    auto found = std::find_if(_saves.begin(), _saves.end(), [number](const auto &save) {
        return save.slot == number;
    });
    return found == _saves.end() ? nullptr : &*found;
}

void SaveLoad::deleteGame(uint32_t number) {
    auto save = findSave(number);
    if (!save) return;
    if (_confirmation) {
        _confirmation->showConfirm(
            _services.resource.strings.getText(kStrRefConfirmDelete),
            [this, number]() {
                auto confirmed = findSave(number);
                const int row = _controls.LB_GAMES->selectedItemIndex();
                if (!confirmed ||
                    !deleteSavedGame(_game.gamePath(), confirmed->descriptor)) {
                    showStatus("The selected save could not be deleted.");
                    return;
                }
                refreshSavedGames(row);
            });
        return;
    }
    const int row = _controls.LB_GAMES->selectedItemIndex();
    if (!deleteSavedGame(_game.gamePath(), save->descriptor)) {
        showStatus("The selected save could not be deleted.");
        return;
    }
    refreshSavedGames(row);
}

} // namespace game
} // namespace reone
