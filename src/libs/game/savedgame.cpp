/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/savedgame.h"

#include <algorithm>
#include <cctype>
#include <functional>

#include <boost/algorithm/string.hpp>
#include <boost/format.hpp>

#include "reone/game/saveslotpublisher.h"
#include "reone/resource/format/erfreader.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/gff.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/fileinput.h"

namespace reone {
namespace game {

namespace {

constexpr char kSavesDirectoryName[] = "saves";

// The slot a save's folder is named for: the six digits its name starts with,
// ending the name or followed by a space; none for a folder of another name.
std::optional<uint32_t> slotOfFolder(const std::string &name) {
    constexpr size_t kDigits = 6;
    if (name.size() < kDigits ||
        !std::all_of(name.begin(), name.begin() + kDigits, [](unsigned char ch) { return std::isdigit(ch); }) ||
        (name.size() > kDigits && name[kDigits] != ' ')) {
        return std::nullopt;
    }
    return static_cast<uint32_t>(std::stoul(name.substr(0, kDigits)));
}

// The file of a save folder named \p name: the name as given when the folder
// holds it, and otherwise the first file with that name in another case.
std::filesystem::path folderFile(const std::filesystem::path &directory, const std::string &name) {
    std::error_code ec;
    auto exact = directory / name;
    if (std::filesystem::exists(exact, ec)) {
        return exact;
    }
    for (const auto &entry : std::filesystem::directory_iterator(directory, ec)) {
        if (boost::iequals(entry.path().filename().string(), name)) {
            return entry.path();
        }
    }
    return exact;
}

ByteBuffer readFile(const std::filesystem::path &path) {
    FileInputStream stream(path);
    ByteBuffer result(stream.length());
    if (!result.empty() && stream.read(result.data(), result.size()) != result.size()) {
        throw std::runtime_error("short save-slot file read");
    }
    return result;
}

// Whether a folder holds a whole save: SAVEGAME.sav and a description that
// reads, and no corrupt mark.
bool isCompleteSave(const std::filesystem::path &directory) {
    if (!std::filesystem::is_regular_file(folderFile(directory, "SAVEGAME.sav")) ||
        std::filesystem::exists(folderFile(directory, "CORRUPT"))) {
        return false;
    }
    const auto nfoPath = folderFile(directory, "savenfo.res");
    if (!std::filesystem::is_regular_file(nfoPath)) {
        return false;
    }
    FileInputStream nfoStream {nfoPath};
    resource::GffReader reader {nfoStream};
    reader.load();
    resource::parseNFO(*reader.root());
    return true;
}

SavedGame readSlot(uint32_t slot, const std::filesystem::path &directory) {
    SavedGame result;
    result.slot = slot;
    // The folder's files are found whatever the case of their names.
    result.descriptor = {directory, folderFile(directory, "SAVEGAME.sav")};
    result.hasArchive = std::filesystem::is_regular_file(result.descriptor.archive);
    result.corrupt = std::filesystem::exists(folderFile(directory, "CORRUPT"));
    result.metadata.savegameName = result.corrupt ? kCorruptSaveGameName : kOldSaveGameName;
    // A folder marked corrupt is listed as such, named "Bad", and nothing else
    // in it is read. A description that cannot be read leaves the defaults.
    if (!result.corrupt) {
        try {
            FileInputStream nfoStream {folderFile(directory, "savenfo.res")};
            resource::GffReader reader {nfoStream};
            reader.load();
            const auto &root = *reader.root();
            result.metadata = resource::parseNFO(root);
            if (!root.readString(result.metadata.savegameName, "SAVEGAMENAME")) {
                result.metadata.savegameName = kOldSaveGameName;
            }
        } catch (const std::exception &e) {
            warn("Unable to read the description of saved game '" + directory.string() + "': " + e.what(), LogChannel::Resources);
        }
        // A picture that cannot be read counts as none.
        try {
            auto screenshot = folderFile(directory, "Screen.tga");
            if (std::filesystem::is_regular_file(screenshot)) {
                result.screenshot = readFile(screenshot);
            }
        } catch (const std::exception &e) {
            warn("Unable to read the picture of saved game '" + directory.string() + "': " + e.what(), LogChannel::Resources);
        }
    }
    return result;
}

std::optional<ByteBuffer> readArchived(
    IInputStream &archive,
    const std::function<bool(const resource::ResourceId &)> &wanted) {
    archive.seek(0, SeekOrigin::Begin);
    resource::ErfReader reader(archive);
    reader.load();
    for (size_t i = 0; i < reader.keys().size(); ++i) {
        if (!wanted(reader.keys()[i].resId)) continue;
        const auto &entry = reader.resources()[i];
        ByteBuffer result(entry.size);
        archive.seek(entry.offset, SeekOrigin::Begin);
        if (!result.empty() && archive.read(result.data(), result.size()) != static_cast<int>(result.size())) {
            throw std::runtime_error("short save archive read");
        }
        return result;
    }
    return std::nullopt;
}

std::shared_ptr<resource::Gff> decodeGff(ByteBuffer &bytes) {
    MemoryInputStream stream(bytes);
    resource::GffReader reader(stream);
    reader.load();
    return reader.root();
}

int controlledNpc(const std::filesystem::path &directory) {
    const auto partyTable = folderFile(directory, "partytable.res");
    if (!std::filesystem::is_regular_file(partyTable)) {
        return -1;
    }
    FileInputStream stream(partyTable);
    resource::GffReader reader(stream);
    reader.load();
    return reader.root()->getInt("PT_CONTROLLED_NP", -1);
}

} // namespace

std::string savedGameCharacterName(const SavedGame &save) {
    try {
        FileInputStream archive(save.descriptor.archive);
        if (controlledNpc(save.descriptor.directory) != -1) {
            auto pc = readArchived(archive, [](const auto &id) {
                return id.type == resource::ResType::Utc && id.resRef.value() == "pc";
            });
            if (pc) return decodeGff(*pc)->getString("FirstName");
        }
        // Every module state names the same player. A save made on a
        // transition has no state for the module it enters, so any visited
        // module's state then names the player instead.
        const std::string lastModule = boost::to_lower_copy(save.metadata.lastModule);
        auto playerIn = [&archive](const std::function<bool(const resource::ResourceId &)> &wanted) {
            auto module = readArchived(archive, wanted);
            if (!module) return std::string();
            MemoryInputStream moduleStream(*module);
            auto ifo = readArchived(moduleStream, [](const auto &id) {
                return id.type == resource::ResType::Ifo;
            });
            if (!ifo) return std::string();
            const auto players = decodeGff(*ifo)->getList("Mod_PlayerList");
            return players.empty() ? std::string() : players.front()->getString("FirstName");
        };
        auto name = playerIn([&lastModule](const auto &id) {
            return id.type == resource::ResType::Sav && id.resRef.value() == lastModule;
        });
        if (name.empty()) {
            name = playerIn([](const auto &id) { return id.type == resource::ResType::Sav; });
        }
        return name;
    } catch (const std::exception &e) {
        warn("Error reading the character of saved game '" + save.descriptor.directory.string() + "': " + e.what(), LogChannel::Resources);
        return std::string();
    }
}

std::filesystem::path savedGamesDirectory(const std::filesystem::path &gamePath) {
    std::error_code ec;
    if (!std::filesystem::is_directory(gamePath, ec)) {
        return gamePath / kSavesDirectoryName;
    }

    auto foldsToSaves = [](const std::string &name) {
        static const std::string canonical {kSavesDirectoryName};
        if (name.size() != canonical.size()) {
            return false;
        }
        return std::equal(
            name.begin(), name.end(), canonical.begin(),
            [](unsigned char lhs, unsigned char rhs) {
                return std::tolower(lhs) == std::tolower(rhs);
            });
    };

    std::vector<std::filesystem::path> roots;
    for (const auto &entry : std::filesystem::directory_iterator(gamePath, ec)) {
        if (entry.is_directory(ec) && foldsToSaves(entry.path().filename().string())) {
            roots.push_back(entry.path());
        }
    }
    if (roots.empty()) {
        return gamePath / kSavesDirectoryName;
    }
    std::sort(roots.begin(), roots.end());

    auto chosen = roots.front();
    for (const auto &root : roots) {
        if (root.filename().string() == kSavesDirectoryName) {
            chosen = root;
            break;
        }
    }

    // A second save root is not cosmetic: every slot below the roots that lose
    // is invisible to the list, and saves written here will not be found by
    // anything that resolved differently. Say so rather than quietly picking.
    for (const auto &root : roots) {
        if (root == chosen) {
            continue;
        }
        warn("Save root '" + root.filename().string() + "' is shadowed by '" +
                 chosen.filename().string() + "': saves stored there are not listed. " +
                 "Merge them into '" + chosen.filename().string() + "' to recover them",
             LogChannel::Game);
    }
    return chosen;
}

std::vector<SavedGame> discoverSavedGames(const std::filesystem::path &gamePath) {
    std::vector<SavedGame> result;
    auto savesPath = savedGamesDirectory(gamePath);
    if (!std::filesystem::is_directory(savesPath)) return result;

    std::vector<std::pair<std::string, std::filesystem::path>> directories;
    for (const auto &entry : std::filesystem::directory_iterator(savesPath)) {
        try {
            // A folder not named for a slot is no save. Among them are the
            // hidden ones a save is written in before it takes its place, and
            // the old save it replaces, which an interrupted save leaves
            // behind.
            auto status = entry.symlink_status();
            const auto name = entry.path().filename().string();
            if (std::filesystem::is_symlink(status) || !std::filesystem::is_directory(status) || !slotOfFolder(name)) {
                continue;
            }
            directories.emplace_back(boost::to_lower_copy(name), entry.path());
        } catch (const std::exception &e) {
            warn("Error indexing saved game '" + entry.path().string() + "': " + e.what(), LogChannel::Game);
        }
    }
    std::sort(directories.begin(), directories.end());
    for (const auto &[name, directory] : directories) {
        try {
            result.push_back(readSlot(*slotOfFolder(name), directory));
        } catch (const std::exception &e) {
            warn("Error indexing saved game '" + directory.string() + "': " + e.what(), LogChannel::Game);
        }
    }
    return result;
}

std::optional<std::filesystem::path> savedGameDirectoryOfSlot(const std::filesystem::path &gamePath, uint32_t slot) {
    auto savesPath = savedGamesDirectory(gamePath);
    if (!std::filesystem::is_directory(savesPath)) {
        return std::nullopt;
    }
    std::optional<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    for (const auto &entry : std::filesystem::directory_iterator(savesPath)) {
        try {
            auto status = entry.symlink_status();
            if (std::filesystem::is_symlink(status) || !std::filesystem::is_directory(status) ||
                slotOfFolder(entry.path().filename().string()) != slot || !isCompleteSave(entry.path())) {
                continue;
            }
            const auto modified = std::filesystem::last_write_time(entry.path());
            if (!found || modified > found->first ||
                (modified == found->first && entry.path().string() < found->second.string())) {
                found = std::make_pair(modified, entry.path());
            }
        } catch (const std::exception &e) {
            warn("Error indexing saved game '" + entry.path().string() + "': " + e.what(), LogChannel::Game);
        }
    }
    if (!found) {
        return std::nullopt;
    }
    return found->second;
}

void validateSavedPlayer(const resource::Gff &saveInfo, const resource::Gff *playerInfo, bool templateWorld) {
    const bool autosave = saveInfo.findStruct("AUTOSAVEPARAMS") != nullptr;
    if (!autosave && !templateWorld) {
        return;
    }
    if (!playerInfo || playerInfo->getList("Mod_PlayerList").empty()) {
        throw ValidationException(
            templateWorld
                ? "Template-world save restore requires pifo.ifo player state"
                : "Autosave restore requires pifo.ifo player state");
    }
    if (!autosave) {
        throw ValidationException("Template-world save restore requires AUTOSAVEPARAMS");
    }
}

bool savedWithCheat(const resource::NFO &nfo, bool tsl) {
    return tsl ? (nfo.cheatUsed & 1) != 0 : nfo.cheatUsed != 0;
}

bool savedModded(const resource::NFO &nfo) {
    return (nfo.cheatUsed & 2) != 0;
}

std::set<uint32_t> usedSaveSlots(const std::filesystem::path &gamePath) {
    std::set<uint32_t> result;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(savedGamesDirectory(gamePath), error)) {
        try {
            auto name = entry.path().filename().string();
            // The hidden folder of a save being replaced is named for the
            // save's own, between a dot and ".save-".
            if (name.front() == '.') {
                name.erase(0, 1);
                name = name.substr(0, name.find(".save-"));
            }
            if (const auto slot = slotOfFolder(name)) {
                result.insert(*slot);
            }
        } catch (const std::exception &e) {
            warn("Error reading the number of a saved game: " + std::string(e.what()), LogChannel::Game);
        }
    }
    return result;
}

std::optional<uint32_t> nextManualSaveSlot(const std::set<uint32_t> &used) {
    constexpr uint32_t kFirstManualSaveSlot = 2; // 0/1 are quick/autosave identities.
    const uint32_t next = used.empty() ? kFirstManualSaveSlot : std::max(kFirstManualSaveSlot, *used.rbegin() + 1);
    if (next < kSaveSlotLimit) {
        return next;
    }
    for (uint32_t slot = kFirstManualSaveSlot; slot < kSaveSlotLimit; ++slot) {
        if (used.count(slot) == 0) {
            return slot;
        }
    }
    return std::nullopt;
}

std::optional<uint64_t> savedGamesFreeSpace(const std::filesystem::path &gamePath) {
    std::error_code error;
    auto saves = savedGamesDirectory(gamePath);
    const auto &measured = std::filesystem::is_directory(saves, error) ? saves : gamePath;
    const auto space = std::filesystem::space(measured, error);
    if (error) {
        return std::nullopt;
    }
    return space.available;
}

std::string saveSpaceShortfall(uint64_t requiredBlocks, uint64_t freeBlocks) {
    const float megabytes = static_cast<float>((requiredBlocks - freeBlocks) * kSaveSpaceBlockSize) * 1e-6f;
    return str(boost::format("%2.3f") % megabytes);
}

bool deleteSavedGame(
    const std::filesystem::path &gamePath,
    const resource::SaveSlotDescriptor &slot) {
    std::error_code ec;
    auto saves = std::filesystem::weakly_canonical(savedGamesDirectory(gamePath), ec);
    if (ec) return false;
    auto target = std::filesystem::weakly_canonical(slot.directory, ec);
    if (ec || target.parent_path() != saves || target == saves ||
        std::filesystem::is_symlink(std::filesystem::symlink_status(target, ec))) {
        return false;
    }
    if (ec || slot.archive.parent_path() != slot.directory ||
        target.filename() != slot.directory.filename() ||
        !slotOfFolder(target.filename().string())) {
        return false;
    }
    // A save of the slot left unfinished has the slot's other save beside it,
    // out of the list. It is settled first: deleting the folder alone would
    // bring that one back, or leave what blocks the next save of the slot.
    // The slot's archive may be named in another case than a save names it.
    const resource::SaveSlotDescriptor settled {slot.directory, slot.directory / "SAVEGAME.sav"};
    SaveSlotPublisher publisher;
    if (publisher.interrupted(settled) && publisher.recover(settled).error != SaveSlotPublishError::None) {
        return false;
    }
    return std::filesystem::remove_all(target, ec) > 0 && !ec;
}

} // namespace game
} // namespace reone
