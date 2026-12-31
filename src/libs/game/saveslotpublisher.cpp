/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/saveslotpublisher.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <limits>
#include <new>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include <boost/algorithm/string/case_conv.hpp>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

#include "reone/game/savedgame.h"
#include "reone/resource/format/erfreader.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/gff.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/resource/parser/gff/git.h"
#include "reone/resource/parser/gff/gvt.h"
#include "reone/resource/parser/gff/ifo.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/system/stream/filereader.h"
#include "reone/system/stream/memoryinput.h"

namespace reone {
namespace game {

namespace {

using resource::ErfReader;
using resource::ErfWriter;
using resource::Gff;
using resource::GffReader;
using resource::ResType;
using resource::ResourceId;
using resource::SaveSlotDescriptor;
using resource::SaveWorkingState;
using resource::SaveWorkingStateCandidate;
using resource::openErf;

constexpr const char *kArchiveName = "SAVEGAME.sav";
constexpr const char *kGlobalsName = "GLOBALVARS.res";
constexpr const char *kPartyName = "PARTYTABLE.res";
constexpr const char *kNfoName = "savenfo.res";
constexpr const char *kPlayerInfoName = "pifo.ifo";
constexpr const char *kScreenshotName = "Screen.tga";
constexpr const char *kMarkerMagic = "SAVE_TRANSACTION";

enum class TransactionPhase {
    CandidateValidated = 1,
    OldTargetBackedUp = 2,
    NewTargetPublished = 3,
    NewTargetReopened = 4,
};

struct TransactionMarker {
    TransactionPhase phase {TransactionPhase::CandidateValidated};
    std::string targetName;
    std::string candidateName;
    std::string backupName;
};

/** Files by name. Their bytes may be held by a state made of them too. */
using SlotFiles = std::map<std::string, std::shared_ptr<const ByteBuffer>>;

struct ExpectedSlot {
    SlotFiles files;
    std::set<ResourceId> outerIds;
    /** The saved modules whose bytes have been parsed before. */
    std::set<ResourceId> parsedModules;
    /** None for a save without its module's state. */
    std::optional<ResourceId> activeModule;
    std::string moduleName;
    std::string areaName;
    resource::GameID gameId {resource::GameID::KotOR};
    bool screenshotPresent {false};
};

/** A slot's files, each as it was the one time it was read. */
struct SlotContents {
    /** The loose files. */
    SlotFiles files;
    /** Made of the bytes the slot's archive held. */
    std::shared_ptr<const SaveWorkingState> state;
};

struct ValidatedSlot {
    std::shared_ptr<const SaveWorkingState> state;
    size_t nestedModules {0};
};

std::set<std::string> activeTargets;

std::string lower(std::string value) {
    boost::algorithm::to_lower(value);
    return value;
}

uint64_t fnv1a(const char *data, size_t size) {
    uint64_t hash = 1469598103934665603ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string digest(const ByteBuffer &bytes) {
    std::ostringstream stream;
    stream << std::hex << std::setfill('0') << std::setw(16)
           << fnv1a(bytes.data(), bytes.size());
    return stream.str();
}

/** Throws where there is no memory for what is put in, and would otherwise hold a part of it. */
std::ostringstream wholeText() {
    std::ostringstream stream;
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    return stream;
}

std::string uniqueSuffix() {
    static std::atomic<uint64_t> sequence {0};
    std::random_device random;
    auto stream = wholeText();
    stream << std::hex << std::setfill('0')
           << std::setw(8) << random()
           << std::setw(8) << random()
           << std::setw(16) << ++sequence;
    return stream.str();
}

bool inject(
    const SaveSlotPackageInput &input,
    SaveSlotPublishCheckpoint checkpoint) {
    return input.failureInjector && input.failureInjector(checkpoint);
}

/** A file could not be read: it says nothing of what the file holds, and another try may read it. */
struct ReadFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

ByteBuffer readFile(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream.is_open()) {
        throw ReadFailure("Unable to open " + path.string());
    }
    auto end = stream.tellg();
    if (end < 0) {
        throw ReadFailure("Unable to determine size of " + path.string());
    }
    ByteBuffer bytes(static_cast<size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!bytes.empty()) {
        stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (stream.gcount() != static_cast<std::streamsize>(bytes.size())) {
            throw ReadFailure("Short read from " + path.string());
        }
    }
    return bytes;
}

/** Whether a file holds these very bytes. It is read once, and never held whole. */
bool holdsBytes(const std::filesystem::path &path, const ByteBuffer &bytes) {
    constexpr size_t kPieceSize = 64 * 1024;
    FileReader file(path);
    if (file.size() != bytes.size()) {
        return false;
    }
    ByteBuffer piece(std::min(bytes.size(), kPieceSize));
    for (size_t offset = 0; offset < bytes.size(); offset += piece.size()) {
        const auto length = std::min(piece.size(), bytes.size() - offset);
        file.readAt(offset, piece.data(), length);
        if (!std::equal(piece.begin(), piece.begin() + length, bytes.begin() + offset)) {
            return false;
        }
    }
    return true;
}

void writeFile(const std::filesystem::path &path, const ByteBuffer &bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) {
        throw std::runtime_error("Unable to create " + path.string());
    }
    size_t offset = 0;
    while (offset < bytes.size()) {
        auto count = static_cast<std::streamsize>(std::min<size_t>(
            bytes.size() - offset,
            static_cast<size_t>(std::numeric_limits<std::streamsize>::max())));
        stream.write(bytes.data() + offset, count);
        if (!stream) {
            throw std::runtime_error("Short write to " + path.string());
        }
        offset += static_cast<size_t>(count);
    }
    stream.flush();
    if (!stream) {
        throw std::runtime_error("Unable to flush " + path.string());
    }
    stream.close();
    if (!stream) {
        throw std::runtime_error("Unable to close " + path.string());
    }
}

std::filesystem::path markerPath(const SaveSlotDescriptor &target) {
    auto name = target.directory.filename().string();
    auto hash = wholeText();
    hash << std::hex << fnv1a(name.data(), name.size());
    return target.directory.parent_path() /
           (".save-transaction-" + hash.str() + ".marker");
}

bool isSafeSiblingName(const std::string &name) {
    if (name.empty() || name == "." || name == ".." ||
        name.find('\0') != std::string::npos) {
        return false;
    }
    auto path = std::filesystem::path(name);
    return !path.is_absolute() && path.filename() == path &&
           !path.has_parent_path();
}

void validateDescriptor(const SaveSlotDescriptor &target) {
    if (target.directory.empty() || !target.directory.is_absolute()) {
        throw std::invalid_argument("Save target directory must be absolute");
    }
    auto normalizedDirectory = target.directory.lexically_normal();
    auto expectedArchive = (normalizedDirectory / kArchiveName).lexically_normal();
    if (target.archive.lexically_normal() != expectedArchive) {
        throw std::invalid_argument(
            "Save target archive must be the target slot's SAVEGAME.sav");
    }
    if (!isSafeSiblingName(normalizedDirectory.filename().string())) {
        throw std::invalid_argument("Save target must be one direct child directory");
    }
    auto parent = normalizedDirectory.parent_path();
    if (!std::filesystem::is_directory(parent)) {
        throw std::invalid_argument(
            "Save target parent must be a directory");
    }
    if (std::filesystem::exists(normalizedDirectory) &&
        (!std::filesystem::is_directory(normalizedDirectory))) {
        throw std::invalid_argument(
            "Save target must be absent or an existing directory");
    }
}

std::shared_ptr<Gff> readGff(
    const ByteBuffer &bytes, const std::string &signature) {
    ByteBuffer copy(bytes);
    MemoryInputStream stream(copy);
    GffReader reader(stream);
    reader.load();
    auto root = reader.root();
    if (!root->signature() || *root->signature() != signature) {
        throw std::runtime_error(
            "Expected " + signature + " structured resource");
    }
    return root;
}

std::set<ResourceId> readArchiveIds(
    const ByteBuffer &bytes, const std::string &signature) {
    ByteBuffer copy(bytes);
    MemoryInputStream stream(copy);
    ErfReader reader(stream);
    reader.load();
    if (reader.signature() != signature) {
        throw std::runtime_error("Unexpected archive signature");
    }
    std::set<ResourceId> ids;
    for (const auto &key : reader.keys()) {
        if (!ids.insert(key.resId).second) {
            throw std::runtime_error("Archive contains a duplicate resource identity");
        }
    }
    return ids;
}

size_t validateNestedModule(const ByteBuffer &bytes) {
    auto ids = readArchiveIds(bytes, std::string("MOD V1.0", 8));
    size_t ifos = 0;
    size_t ares = 0;
    size_t gits = 0;
    for (const auto &id : ids) {
        if (id == ResourceId("module", ResType::Ifo)) {
            ++ifos;
        } else if (id.type == ResType::Are) {
            ++ares;
        } else if (id.type == ResType::Git) {
            ++gits;
        }
    }
    if (ids.size() != 3 || ifos != 1 || ares != 1 || gits != 1) {
        throw std::runtime_error(
            "Saved module must contain exactly module.ifo, one ARE and one GIT");
    }

    auto container = openErf(ByteBuffer(bytes));
    auto ifo = container->findResourceData({"module", ResType::Ifo});
    auto areId = *std::find_if(ids.begin(), ids.end(), [](const ResourceId &id) {
        return id.type == ResType::Are;
    });
    auto gitId = *std::find_if(ids.begin(), ids.end(), [](const ResourceId &id) {
        return id.type == ResType::Git;
    });
    auto ifoGff = readGff(*ifo, "IFO V3.2");
    auto areGff = readGff(*container->findResourceData(areId), "ARE V3.2");
    auto gitGff = readGff(*container->findResourceData(gitId), "GIT V3.2");
    (void)resource::generated::parseIFO(*ifoGff);
    (void)resource::generated::parseARE(*areGff);
    (void)resource::generated::parseGIT(*gitGff);
    return 1;
}

void validateTga(const ByteBuffer &bytes) {
    if (bytes.size() < 18) {
        throw std::runtime_error("Screenshot TGA header is truncated");
    }
    auto byte = [&bytes](size_t at) {
        return static_cast<uint8_t>(bytes[at]);
    };
    auto word = [&byte](size_t at) {
        return static_cast<uint16_t>(byte(at) | (byte(at + 1) << 8));
    };
    auto type = byte(2);
    auto width = word(12);
    auto height = word(14);
    auto depth = byte(16);
    if ((type != 2 && type != 3 && type != 10 && type != 11) ||
        width == 0 || height == 0 ||
        (depth != 8 && depth != 24 && depth != 32)) {
        throw std::runtime_error("Unsupported or invalid screenshot TGA");
    }
    size_t offset = 18 + byte(0);
    if (byte(1)) {
        offset += static_cast<size_t>(word(5)) * ((byte(7) + 7) / 8);
    }
    if (offset > bytes.size()) {
        throw std::runtime_error("Screenshot TGA tables are truncated");
    }
    if (type == 2 || type == 3) {
        uint64_t payload = static_cast<uint64_t>(width) * height * (depth / 8);
        if (payload > bytes.size() - offset) {
            throw std::runtime_error("Screenshot TGA pixels are truncated");
        }
    } else if (offset == bytes.size()) {
        throw std::runtime_error("Screenshot TGA has no encoded pixels");
    }
}

void validatePassthrough(const std::map<std::string, ByteBuffer> &files) {
    static const std::set<std::string> managed {
        lower(kArchiveName), lower(kGlobalsName), lower(kPartyName),
        lower(kNfoName), lower(kScreenshotName), lower(kPlayerInfoName)};
    std::set<std::string> seen;
    for (const auto &[name, bytes] : files) {
        (void)bytes;
        auto folded = lower(name);
        if (!isSafeSiblingName(name) || managed.count(folded) ||
            folded.find(".save-") != std::string::npos ||
            !seen.insert(folded).second) {
            throw std::invalid_argument(
                "Unsafe or managed loose passthrough filename: " + name);
        }
    }
}

ByteBuffer packageCandidate(const SaveWorkingStateCandidate &candidate, const std::function<void(size_t, size_t)> &onRecordWritten) {
    ErfWriter writer;
    const auto ids = candidate.deterministicResourceIds();
    for (size_t index = 0; index < ids.size(); ++index) {
        const auto &id = ids[index];
        auto view = candidate.find(id);
        if (!view) {
            throw std::runtime_error("Candidate lost " + id.string());
        }
        writer.add(ErfWriter::Resource::lazy(
            id, [retained = std::move(*view), id, index, count = ids.size(), &onRecordWritten]() mutable {
                auto resource = retained.read();
                if (!resource) {
                    throw std::runtime_error(
                        "Unable to read candidate resource " + id.string());
                }
                if (onRecordWritten) {
                    onRecordWritten(index, count);
                }
                return std::move(resource->data);
            }));
    }
    return writer.toBytes(ErfWriter::FileType::MOD);
}

void validateExpectedInput(const SaveSlotPackageInput &input) {
    validateDescriptor(input.target);
    validatePassthrough(input.loosePassthrough);
    if (!input.committedWorkingState) {
        throw std::invalid_argument("A committed save working state is required");
    }
    if (input.saveWide.moduleName.empty() || input.saveWide.areaName.empty()) {
        throw std::invalid_argument("Save-wide active module is not named");
    }
    const auto &current = input.currentModule;
    if (current &&
        (current->target.type != ResType::Sav ||
         current->archiveBytes.empty() || !current->ifo ||
         !current->are || !current->git)) {
        throw std::invalid_argument("Current module snapshot is incomplete");
    }
    if (current &&
        current->target.resRef.value() != lower(input.saveWide.moduleName)) {
        throw std::invalid_argument(
            "Save-wide active module does not match the current module artifact");
    }
    if (!input.saveWide.outerWorkingResources.count({"inventory", ResType::Res}) ||
        !input.saveWide.outerWorkingResources.count({"repute", ResType::Fac})) {
        throw std::invalid_argument(
            "Save-wide snapshot lacks inventory.res or repute.fac");
    }
    if (current) {
        validateNestedModule(current->archiveBytes);
        auto currentArchive = openErf(ByteBuffer(current->archiveBytes));
        auto archiveIfo = currentArchive->findResourceData({"module", ResType::Ifo});
        auto archiveAre = currentArchive->findResourceData(
            {input.saveWide.areaName, ResType::Are});
        auto archiveGit = currentArchive->findResourceData(
            {input.saveWide.areaName, ResType::Git});
        if (!archiveIfo || !archiveAre || !archiveGit ||
            *archiveIfo != current->ifoBytes ||
            *archiveAre != current->areBytes ||
            *archiveGit != current->gitBytes ||
            resource::GffWriter(
                resource::GffFileFormat::v32("IFO "),
                *current->ifo).toBytes() != current->ifoBytes ||
            resource::GffWriter(
                resource::GffFileFormat::v32("ARE "),
                *current->are).toBytes() != current->areBytes ||
            resource::GffWriter(
                resource::GffFileFormat::v32("GIT "),
                *current->git).toBytes() != current->gitBytes) {
            throw std::invalid_argument(
                "Current module semantic, encoded and nested archive forms disagree");
        }
    }
    if (input.screenshot) {
        validateTga(*input.screenshot);
    }

    const std::map<std::string, ResourceId> loose {
        {kGlobalsName, {"globalvars", ResType::Res}},
        {kPartyName, {"partytable", ResType::Res}},
        {kNfoName, {"savenfo", ResType::Res}},
    };
    auto required = loose;
    // A save without its module's state rebuilds the player from its own list.
    if (!current) {
        required.emplace(kPlayerInfoName, ResourceId("pifo", ResType::Ifo));
    }
    for (const auto &[name, id] : required) {
        auto found = input.saveWide.looseSlotResources.find(id);
        if (found == input.saveWide.looseSlotResources.end()) {
            throw std::invalid_argument("Save-wide snapshot lacks " + name);
        }
    }
    if (input.saveWide.looseSlotResources.size() != required.size()) {
        throw std::invalid_argument(
            "Save-wide snapshot contains an unsupported loose managed resource");
    }
    auto globals = readGff(
        input.saveWide.looseSlotResources.at({"globalvars", ResType::Res}),
        "GVT V3.2");
    (void)resource::parseGVT(*globals);
    auto party = readGff(
        input.saveWide.looseSlotResources.at({"partytable", ResType::Res}),
        "PT  V3.2");
    auto nfo = readGff(
        input.saveWide.looseSlotResources.at({"savenfo", ResType::Res}),
        "NFO V3.2");
    if (lower(nfo->getString("LASTMODULE")) != lower(input.saveWide.moduleName)) {
        throw std::invalid_argument(
            "Save metadata does not identify the active module");
    }
    // Only an autosave written on the way into a module, which has no module
    // being played to store, is marked as one.
    if (current && nfo->getBool("PCAUTOSAVE")) {
        throw std::invalid_argument(
            "Save metadata marks a save of the module being played as an autosave on entering it");
    }
    (void)resource::parseNFO(*nfo);
    if (!current && !nfo->findStruct("AUTOSAVEPARAMS")) {
        throw std::invalid_argument(
            "A save without its module's state lacks AUTOSAVEPARAMS");
    }

    std::set<ResourceId> encodedIds;
    for (const auto &[id, bytes] : input.saveWide.looseSlotResources) {
        (void)bytes;
        encodedIds.insert(id);
    }
    for (const auto &[id, bytes] : input.saveWide.outerWorkingResources) {
        (void)bytes;
        if (!input.saveWide.managedOuterResources.count(id)) {
            throw std::invalid_argument(
                "Save-wide output contains an unmanaged resource: " + id.string());
        }
        encodedIds.insert(id);
    }
    std::set<ResourceId> semanticIds;
    for (const auto &[id, gff] : input.saveWide.semanticResources) {
        if (!gff) {
            throw std::invalid_argument(
                "Save-wide semantic resource is null: " + id.string());
        }
        semanticIds.insert(id);
    }
    if (semanticIds != encodedIds) {
        throw std::invalid_argument(
            "Save-wide semantic and encoded resource identities differ");
    }
    auto validateSemanticBytes = [&input](
        const ResourceId &id, const ByteBuffer &bytes) {
        std::string signature;
        if (id == ResourceId("globalvars", ResType::Res)) signature = "GVT ";
        else if (id == ResourceId("partytable", ResType::Res)) signature = "PT  ";
        else if (id == ResourceId("savenfo", ResType::Res)) signature = "NFO ";
        else if (id == ResourceId("pifo", ResType::Ifo)) signature = "IFO ";
        else if (id == ResourceId("inventory", ResType::Res)) signature = "INV ";
        else if (id == ResourceId("repute", ResType::Fac)) signature = "FAC ";
        else if (id.type == ResType::Utc) signature = "UTC ";
        else {
            throw std::invalid_argument(
                "Unsupported managed save-wide semantic resource: " + id.string());
        }
        auto encoded = resource::GffWriter(
            resource::GffFileFormat::v32(signature),
            *input.saveWide.semanticResources.at(id)).toBytes();
        if (encoded != bytes) {
            throw std::invalid_argument(
                "Save-wide semantic and encoded bytes disagree: " + id.string());
        }
    };
    for (const auto &[id, bytes] : input.saveWide.looseSlotResources) {
        validateSemanticBytes(id, bytes);
    }
    for (const auto &[id, bytes] : input.saveWide.outerWorkingResources) {
        validateSemanticBytes(id, bytes);
    }

    const size_t npcCount = input.saveWide.gameId == resource::GameID::TSL
                                ? 12 : 9;
    auto availableNpcs = party->getList("PT_AVAIL_NPCS");
    if (availableNpcs.size() != npcCount) {
        throw std::invalid_argument("PARTYTABLE NPC topology has the wrong title size");
    }
    for (size_t index = 0; index < npcCount; ++index) {
        bool expected = availableNpcs[index]->getBool("PT_NPC_AVAIL");
        bool present = input.saveWide.outerWorkingResources.count(
                           {"availnpc" + std::to_string(index), ResType::Utc}) != 0;
        if (present != expected) {
            throw std::invalid_argument(
                "PARTYTABLE and availnpc topology disagree");
        }
    }
    int controlled = party->getInt("PT_CONTROLLED_NP", -1);
    bool pcExpected = input.saveWide.gameId == resource::GameID::TSL ||
                      controlled != -1;
    if ((input.saveWide.outerWorkingResources.count({"pc", ResType::Utc}) != 0) !=
        pcExpected) {
        throw std::invalid_argument("PARTYTABLE and pc.utc topology disagree");
    }
    // The single player is the primary one, whichever creature it controls.
    // A save of the template world lists it in the player info instead.
    if (current) {
        auto players = current->ifo->getList("Mod_PlayerList");
        if (players.size() != 1 ||
            players.front()->getUint("ObjectId", UINT32_MAX) == UINT32_MAX ||
            !players.front()->getBool("Mod_IsPrimaryPlr")) {
            throw std::invalid_argument(
                "The current module's player list is not a single primary player");
        }
    } else {
        auto playerInfo = readGff(
            input.saveWide.looseSlotResources.at({"pifo", ResType::Ifo}), "IFO V3.2");
        auto listedPlayers = playerInfo->getList("Mod_PlayerList");
        if (listedPlayers.size() != 1 || !listedPlayers.front()->getBool("Mod_IsPrimaryPlr")) {
            throw std::invalid_argument("The player info is not a single primary player");
        }
    }
    if (input.saveWide.gameId == resource::GameID::TSL) {
        auto availablePuppets = party->getList("PT_AVAIL_PUPS");
        if (availablePuppets.size() != 3) {
            throw std::invalid_argument("K2 PARTYTABLE puppet topology is incomplete");
        }
        for (size_t index = 0; index < availablePuppets.size(); ++index) {
            bool expected = availablePuppets[index]->getBool("PT_PUP_AVAIL");
            bool present = input.saveWide.outerWorkingResources.count(
                               {"availpup" + std::to_string(index), ResType::Utc}) != 0;
            if (present != expected) {
                throw std::invalid_argument(
                    "PARTYTABLE and availpup topology disagree");
            }
        }
    } else if (party->has("PT_AVAIL_PUPS")) {
        throw std::invalid_argument("K1 PARTYTABLE contains K2 puppet state");
    }

    auto factions = readGff(
        input.saveWide.outerWorkingResources.at({"repute", ResType::Fac}),
        "FAC V3.2");
    auto factionCount = factions->getList("FactionList").size();
    std::set<std::pair<uint32_t, uint32_t>> pairs;
    for (const auto &entry : factions->getList("RepList")) {
        auto source = entry->getUint("FactionID1", UINT32_MAX);
        auto target = entry->getUint("FactionID2", UINT32_MAX);
        if (source >= factionCount || target == 0 || target >= factionCount ||
            !pairs.emplace(source, target).second) {
            throw std::invalid_argument("FAC contains an invalid reputation reference");
        }
    }
    readGff(
        input.saveWide.outerWorkingResources.at({"inventory", ResType::Res}),
        "INV V3.2");
    for (const auto &[id, bytes] : input.saveWide.outerWorkingResources) {
        if (id.type == ResType::Utc) {
            auto utc = readGff(bytes, "UTC V3.2");
            if (utc->has("ObjectId")) {
                throw std::invalid_argument(
                    "Detached save-wide UTC has a world ObjectId: " + id.string());
            }
        }
    }
}

ExpectedSlot compose(const SaveSlotPackageInput &input) {
    auto candidate = SaveWorkingStateCandidate::fromCommitted(
        input.committedWorkingState);
    const auto &current = input.currentModule;
    if (current) {
        candidate.replaceModule(
            current->target,
            current->archiveBytes,
            ResourceId(current->target.resRef, ResType::Rsv));
    }
    input.saveWide.applyTo(candidate);

    auto validation = candidate.validate([&input, &current](
        const SaveWorkingStateCandidate &value,
        resource::SaveWorkingStateCandidateValidation &result) {
        if (!value.contains({"inventory", ResType::Res})) {
            result.addError("Missing inventory.res");
        }
        if (!value.contains({"repute", ResType::Fac})) {
            result.addError("Missing repute.fac");
        }
        if (current && !value.contains(current->target)) {
            result.addError("Missing active saved module");
        }
        if (current && value.contains({current->target.resRef, ResType::Rsv})) {
            result.addError("Matching active module .rsv was not tombstoned");
        }
        for (const auto &id : {
                 ResourceId("globalvars", ResType::Res),
                 ResourceId("partytable", ResType::Res),
                 ResourceId("savenfo", ResType::Res),
                 ResourceId("pifo", ResType::Ifo)}) {
            if (value.contains(id)) {
                result.addError("Loose managed resource leaked into outer archive: " +
                                id.string());
            }
        }
        for (const auto &id : input.saveWide.managedOuterResources) {
            auto expected = input.saveWide.outerWorkingResources.count(id) != 0;
            if (value.contains(id) != expected) {
                result.addError("Managed outer topology mismatch: " + id.string());
            }
        }
    });
    if (!validation) {
        std::ostringstream message;
        for (const auto &error : validation.errors) {
            if (message.tellp() > 0) {
                message << "; ";
            }
            message << error;
        }
        throw std::runtime_error(message.str());
    }

    ExpectedSlot expected;
    const auto expect = [&expected](const std::string &name, ByteBuffer bytes) {
        expected.files.emplace(name, std::make_shared<const ByteBuffer>(std::move(bytes)));
    };
    expect(kArchiveName, packageCandidate(candidate, input.onRecordWritten));
    expect(kGlobalsName, input.saveWide.looseSlotResources.at({"globalvars", ResType::Res}));
    expect(kPartyName, input.saveWide.looseSlotResources.at({"partytable", ResType::Res}));
    expect(kNfoName, input.saveWide.looseSlotResources.at({"savenfo", ResType::Res}));
    if (!current) {
        expect(kPlayerInfoName, input.saveWide.looseSlotResources.at({"pifo", ResType::Ifo}));
    }
    if (input.screenshot) {
        expect(kScreenshotName, *input.screenshot);
    }
    for (const auto &[name, bytes] : input.loosePassthrough) {
        expect(name, bytes);
    }
    auto finalIds = candidate.deterministicResourceIds();
    expected.outerIds = std::set<ResourceId>(finalIds.begin(), finalIds.end());
    if (input.parsedWorkingState) {
        for (const auto &id : finalIds) {
            // Only what is borrowed from the committed state is still its entry.
            if (id.type == ResType::Sav &&
                candidate.find(id)->origin() == resource::SaveResourceOrigin::Borrowed &&
                input.parsedWorkingState->holdsSameEntry(*input.committedWorkingState, id)) {
                expected.parsedModules.insert(id);
            }
        }
    }
    if (current) {
        expected.activeModule = current->target;
    }
    expected.moduleName = input.saveWide.moduleName;
    expected.areaName = input.saveWide.areaName;
    expected.gameId = input.saveWide.gameId;
    expected.screenshotPresent = input.screenshot.has_value();
    return expected;
}

// Reads each file of a slot once. With the files expected of it, each must hold
// the very bytes, and there must be a screenshot or player info only if one is
// expected.
SlotContents readSlot(
    const std::filesystem::path &directory,
    const ExpectedSlot *expected = nullptr) {
    if (!std::filesystem::is_directory(directory) ||
        std::filesystem::is_symlink(directory)) {
        throw std::runtime_error("Published slot is not a safe directory");
    }
    for (const auto *name : {kArchiveName, kGlobalsName, kPartyName, kNfoName}) {
        auto path = directory / name;
        if (!std::filesystem::is_regular_file(path) ||
            std::filesystem::is_symlink(path)) {
            throw std::runtime_error(std::string("Published slot lacks ") + name);
        }
    }
    std::set<std::string> names {kArchiveName, kGlobalsName, kPartyName, kNfoName};
    for (const auto *name : {kPlayerInfoName, kScreenshotName}) {
        if (std::filesystem::exists(directory / name)) {
            names.insert(name);
        }
    }
    if (expected) {
        for (const auto &[name, bytes] : expected->files) {
            names.insert(name);
        }
    }

    SlotContents contents;
    for (const auto &name : names) {
        auto path = directory / name;
        if (!std::filesystem::is_regular_file(path)) {
            throw std::runtime_error("Published slot lacks " + name);
        }
        std::shared_ptr<const ByteBuffer> bytes;
        if (expected) {
            auto prepared = expected->files.find(name);
            if (prepared == expected->files.end() || !holdsBytes(path, *prepared->second)) {
                throw std::runtime_error(
                    "Published file differs from prepared candidate: " + name);
            }
            bytes = prepared->second;
        } else {
            bytes = std::make_shared<const ByteBuffer>(readFile(path));
        }
        if (name == kArchiveName) {
            contents.state = std::make_shared<const SaveWorkingState>(std::move(bytes));
        } else {
            contents.files.emplace(name, std::move(bytes));
        }
    }
    return contents;
}

ValidatedSlot validateSlot(
    const std::filesystem::path &directory,
    const ExpectedSlot *expected = nullptr,
    const std::function<void()> &onStep = nullptr) {
    const auto step = [&onStep]() {
        if (onStep) {
            onStep();
        }
    };
    step();
    // Everything below is about the bytes the files held here, and none is read
    // again: a file changed meanwhile can't be parsed as one thing and kept as
    // another.
    auto [files, state] = readSlot(directory, expected);
    step();
    auto globals = readGff(*files.at(kGlobalsName), "GVT V3.2");
    (void)resource::parseGVT(*globals);
    readGff(*files.at(kPartyName), "PT  V3.2");
    auto nfo = readGff(*files.at(kNfoName), "NFO V3.2");
    const auto info = resource::parseNFO(*nfo);
    if (auto screenshot = files.find(kScreenshotName); screenshot != files.end()) {
        validateTga(*screenshot->second);
    }

    if (!state->contains({"inventory", ResType::Res}) ||
        !state->contains({"repute", ResType::Fac})) {
        throw std::runtime_error("Published outer archive lacks required save-wide state");
    }
    readGff(state->find({"inventory", ResType::Res})->data, "INV V3.2");
    readGff(state->find({"repute", ResType::Fac})->data, "FAC V3.2");
    for (const auto &id : state->resourceIds()) {
        if (id.type == ResType::Utc) {
            readGff(state->find(id)->data, "UTC V3.2");
        }
    }

    size_t nestedModules = 0;
    for (const auto &id : state->resourceIds()) {
        if (id.type != ResType::Sav) {
            continue;
        }
        if (expected && expected->parsedModules.count(id) > 0) {
            ++nestedModules;
            continue;
        }
        nestedModules += validateNestedModule(state->find(id)->data);
        step();
    }
    std::shared_ptr<Gff> playerInfo;
    if (auto found = files.find(kPlayerInfoName); found != files.end() && nfo->findStruct("AUTOSAVEPARAMS")) {
        playerInfo = readGff(*found->second, "IFO V3.2");
    }
    validateSavedPlayer(
        *nfo, playerInfo.get(),
        !state->contains({info.lastModule, ResType::Sav}) && !state->contains({info.lastModule, ResType::Rsv}));

    if (expected) {
        std::set<ResourceId> actual(
            state->resourceIds().begin(), state->resourceIds().end());
        if (actual != expected->outerIds) {
            throw std::runtime_error("Published outer archive identity set differs");
        }
        if (lower(nfo->getString("LASTMODULE")) != lower(expected->moduleName)) {
            throw std::runtime_error("Published metadata cross-link is invalid");
        }
    }
    if (expected && expected->activeModule) {
        const auto &activeModule = *expected->activeModule;
        if (!state->contains(activeModule) ||
            state->contains({activeModule.resRef, ResType::Rsv})) {
            throw std::runtime_error("Published active module topology is invalid");
        }
        auto active = state->find(activeModule);
        auto module = openErf(ByteBuffer(active->data));
        auto ifoBytes = module->findResourceData({"module", ResType::Ifo});
        auto ifo = readGff(*ifoBytes, "IFO V3.2");
        ResourceId areId;
        ResourceId gitId;
        for (const auto &id : module->resourceIds()) {
            if (id.type == ResType::Are) areId = id;
            if (id.type == ResType::Git) gitId = id;
        }
        if (areId.resRef.value() != lower(expected->areaName) ||
            gitId.resRef != areId.resRef) {
            throw std::runtime_error(
                "Published active ARE/GIT identity is inconsistent");
        }
        auto are = readGff(*module->findResourceData(areId), "ARE V3.2");
        auto git = readGff(*module->findResourceData(gitId), "GIT V3.2");
        (void)resource::generated::parseIFO(*ifo);
        (void)resource::generated::parseARE(*are);
        (void)resource::generated::parseGIT(*git);
        auto areaList = ifo->getList("Mod_Area_list");
        if (lower(ifo->getString("Mod_Entry_Area")) !=
                lower(expected->areaName) ||
            areaList.size() != 1 ||
            lower(areaList.front()->getString("Area_Name")) !=
                lower(expected->areaName) ||
            areaList.front()->getUint("ObjectId", UINT32_MAX) !=
                ifo->getUint("Mod_Area", UINT32_MAX) ||
            ifo->getUint("Mod_NextObjId0") < 2) {
            throw std::runtime_error("Published active module cross-link is invalid");
        }
        constexpr uint32_t invalidObjectId = 0x7f000000u;
        uint32_t nextId = ifo->getUint("Mod_NextObjId0");
        if (nextId < 2 || nextId >= invalidObjectId) {
            throw std::runtime_error("Published Mod_NextObjId0 is outside the ordinary namespace");
        }
        std::set<uint32_t> ordinaryIds;
        std::set<uint32_t> reservedPartyIds;
        auto addOrdinaryId = [&ordinaryIds, invalidObjectId](const std::shared_ptr<Gff> &record,
                                            const char *kind) {
            auto id = record->getUint("ObjectId", invalidObjectId);
            if (id >= invalidObjectId || !ordinaryIds.insert(id).second) {
                throw std::runtime_error(std::string("Published ") + kind +
                                         " has an invalid or duplicate object ID");
            }
        };
        auto addPartyId = [&addOrdinaryId, &reservedPartyIds, invalidObjectId](
                              const std::shared_ptr<Gff> &record, const char *kind) {
            auto id = record->getUint("ObjectId", invalidObjectId);
            if (id < invalidObjectId) {
                addOrdinaryId(record, kind);
            } else if (id == invalidObjectId || id > 0x7fffffffu ||
                       !reservedPartyIds.insert(id).second) {
                throw std::runtime_error(std::string("Published ") + kind +
                                         " has an invalid or duplicate reserved ID");
            }
        };
        auto addItems = [&addOrdinaryId](const std::shared_ptr<Gff> &owner,
                                         bool includeInventory) {
            for (const auto &item : owner->getList("Equip_ItemList")) {
                addOrdinaryId(item, "equipped item");
            }
            if (!includeInventory) return;
            for (const auto &item : owner->getList("ItemList")) {
                addOrdinaryId(item, "contained item");
            }
        };
        auto areaObjectId = ifo->getUint("Mod_Area", invalidObjectId);
        if (areaObjectId >= invalidObjectId ||
            !ordinaryIds.insert(areaObjectId).second) {
            throw std::runtime_error("Published active area has an invalid world ID");
        }
        static const std::array<const char *, 10> lists {
            "Creature List", "Door List", "Placeable List", "TriggerList",
            "Encounter List", "StoreList", "WaypointList", "SoundList", "List",
            "AreaEffectList"};
        for (const char *label : lists) {
            for (const auto &record : git->getList(label)) {
                addOrdinaryId(record, "GIT object");
                if (std::string(label) == "Creature List") addItems(record, true);
                if (std::string(label) == "Placeable List" ||
                    std::string(label) == "StoreList") {
                    for (const auto &item : record->getList("ItemList")) {
                        addOrdinaryId(item, "contained item");
                    }
                }
            }
        }
        for (const auto &record : ifo->getList("Mod_PlayerList")) {
            addPartyId(record, "module player");
            if (!record->getList("ItemList").empty()) {
                throw std::runtime_error("Published module player duplicates shared inventory");
            }
            addItems(record, false);
        }
        for (const auto &record : ifo->getList("Creature List")) {
            addPartyId(record, "limbo creature");
            addItems(record, true);
        }
        if (!ordinaryIds.empty() && nextId <= *ordinaryIds.rbegin()) {
            throw std::runtime_error(
                "Published Mod_NextObjId0 does not advance beyond ordinary object IDs");
        }
        if (!reservedPartyIds.empty() && ifo->getUint("Mod_NextCharId0") >= *reservedPartyIds.begin()) {
            throw std::runtime_error(
                "Published Mod_NextCharId0 does not descend below reserved party IDs");
        }
    }
    return {std::move(state), nestedModules};
}

SaveSlotManifest makeManifest(
    const ExpectedSlot &expected, size_t nestedModules) {
    SaveSlotManifest manifest;
    for (const auto &[name, bytes] : expected.files) {
        manifest.files.push_back({name, bytes->size(), digest(*bytes)});
    }
    manifest.outerResourceCount = expected.outerIds.size();
    manifest.nestedModuleCount = nestedModules;
    manifest.activeModule = expected.activeModule.value_or(ResourceId());
    manifest.gameId = expected.gameId;
    manifest.screenshotPresent = expected.screenshotPresent;
    return manifest;
}

void writeMarker(
    const std::filesystem::path &path, const TransactionMarker &marker) {
    auto text = wholeText();
    text << kMarkerMagic << '\n'
         << static_cast<int>(marker.phase) << '\n'
         << marker.targetName << '\n'
         << marker.candidateName << '\n'
         << marker.backupName << '\n';
    auto value = text.str();
    auto next = path;
    next += ".next";
    try {
        writeFile(next, ByteBuffer(value.begin(), value.end()));
#ifdef _WIN32
        if (!MoveFileExW(
                next.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            throw std::runtime_error(
                "Unable to atomically replace save transaction marker: " +
                std::to_string(GetLastError()));
        }
#else
        std::filesystem::rename(next, path);
#endif
    } catch (...) {
        std::error_code error;
        std::filesystem::remove(next, error);
        throw;
    }
}

TransactionMarker parseMarker(const ByteBuffer &bytes) {
    std::istringstream stream(std::string(bytes.begin(), bytes.end()));
    std::string magic;
    std::string phase;
    TransactionMarker marker;
    if (!std::getline(stream, magic) || magic != kMarkerMagic ||
        !std::getline(stream, phase) ||
        !std::getline(stream, marker.targetName) ||
        !std::getline(stream, marker.candidateName) ||
        !std::getline(stream, marker.backupName)) {
        // A line there was no memory for ends the reading as a missing one does.
        if (stream.bad()) {
            throw std::bad_alloc();
        }
        throw std::runtime_error("Malformed save transaction marker");
    }
    int value = 0;
    try {
        size_t used = 0;
        value = std::stoi(phase, &used);
        if (used != phase.size()) {
            throw std::invalid_argument("phase");
        }
    } catch (const std::logic_error &) {
        throw std::runtime_error("Malformed save transaction phase");
    }
    if (value < static_cast<int>(TransactionPhase::CandidateValidated) ||
        value > static_cast<int>(TransactionPhase::NewTargetReopened)) {
        throw std::runtime_error("Unsupported save transaction phase");
    }
    marker.phase = static_cast<TransactionPhase>(value);
    if (!isSafeSiblingName(marker.targetName) ||
        !isSafeSiblingName(marker.candidateName) ||
        (!marker.backupName.empty() && !isSafeSiblingName(marker.backupName))) {
        throw std::runtime_error("Unsafe path in save transaction marker");
    }
    auto candidatePrefix = "." + marker.targetName + ".save-staging-";
    auto backupPrefix = "." + marker.targetName + ".save-backup-";
    if (marker.candidateName.rfind(candidatePrefix, 0) != 0) {
        throw std::runtime_error("Candidate path is not bound to marker target");
    }
    auto identity = marker.candidateName.substr(candidatePrefix.size());
    if (identity.size() != 32 ||
        !std::all_of(identity.begin(), identity.end(), [](unsigned char value) {
            return std::isxdigit(value) != 0;
        }) ||
        (!marker.backupName.empty() &&
         marker.backupName != backupPrefix + identity)) {
        throw std::runtime_error("Transaction sibling identity is invalid");
    }
    return marker;
}

/** A marker was read whole, and what it holds is no marker of its slot. */
struct DamagedMarker : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Throws DamagedMarker only for what the marker holds. Any other failure is
// one to read it, after which the marker may still be good.
TransactionMarker readMarker(const std::filesystem::path &path) {
    if (!std::filesystem::is_regular_file(path) ||
        std::filesystem::is_symlink(path)) {
        throw std::runtime_error("Save transaction marker is not a safe file");
    }
    const auto bytes = readFile(path);
    TransactionMarker marker;
    try {
        marker = parseMarker(bytes);
    } catch (const std::bad_alloc &) {
        throw;
    } catch (const std::exception &e) {
        throw DamagedMarker(e.what());
    }
    const auto slot = path.parent_path() / marker.targetName;
    if (markerPath({slot, slot / kArchiveName}).filename() != path.filename()) {
        throw DamagedMarker("Save transaction marker is not named for its slot");
    }
    return marker;
}

// A damaged marker is moved out of the way of later saves of its slot. It is
// kept, for what it still tells of the folders left beside it.
std::string setMarkerAside(const std::filesystem::path &markerFile) {
    auto aside = markerFile;
    aside += ".damaged-" + uniqueSuffix();
    std::filesystem::rename(markerFile, aside);
    return aside.filename().string();
}

SaveSlotPublishResult failure(
    SaveSlotPublishError error, std::string message) {
    SaveSlotPublishResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

void removeTree(const std::filesystem::path &path) {
    if (!std::filesystem::exists(path)) {
        return;
    }
    if (!std::filesystem::is_directory(path) ||
        std::filesystem::is_symlink(path)) {
        throw std::runtime_error("Refusing to remove unsafe transaction path");
    }
    std::filesystem::remove_all(path);
}

class ActiveTargetGuard {
public:
    explicit ActiveTargetGuard(std::string target) : _target(std::move(target)) {
        _active = activeTargets.insert(_target).second;
    }
    ~ActiveTargetGuard() {
        if (_active) {
            activeTargets.erase(_target);
        }
    }
    bool active() const { return _active; }

private:
    std::string _target;
    bool _active {false};
};

/** Why a slot is being put right. */
enum class Recovery {
    /** A save found unfinished: by this run of the game at its start, or by the next save of the slot. */
    Found,
    /** The save that is failing now, whose caller is told so: the slot goes back to what it was. */
    Failed,
};

// A folder of a transaction is acted on only as a folder of its own. Something
// else under its name, or a link to a folder elsewhere, is not the
// transaction's: it is left alone and counts as no folder.
bool hasFolder(const std::filesystem::path &path) {
    return std::filesystem::is_directory(std::filesystem::symlink_status(path));
}

void removeMarker(const std::filesystem::path &markerFile) {
    std::filesystem::remove(markerFile);
    auto next = markerFile;
    next += ".next";
    std::filesystem::remove(next);
}

SaveSlotPublishResult recoverInternal(const SaveSlotDescriptor &target, Recovery recovery) {
    validateDescriptor(target);
    auto markerFile = markerPath(target);
    if (!std::filesystem::exists(markerFile)) {
        if (!std::filesystem::exists(target.directory)) {
            return failure(
                SaveSlotPublishError::RecoveryFailure,
                "No transaction marker or durable target exists");
        }
        auto validated = validateSlot(target.directory);
        SaveSlotPublishResult result;
        result.publishedSlot = target;
        result.committedWorkingState = std::move(validated.state);
        result.durable = true;
        result.message = "No interrupted transaction was present";
        return result;
    }

    TransactionMarker marker;
    try {
        marker = readMarker(markerFile);
        if (marker.targetName != target.directory.filename().string()) {
            throw DamagedMarker("Transaction marker identifies another target");
        }
    } catch (const DamagedMarker &e) {
        return failure(
            SaveSlotPublishError::RecoveryFailure,
            std::string("Set a damaged save transaction marker aside as '") + setMarkerAside(markerFile) +
                "' (" + e.what() + "); the slot's folders are left as they are");
    }
    auto parent = target.directory.parent_path();
    auto candidate = parent / marker.candidateName;
    auto backup = marker.backupName.empty()
                      ? std::filesystem::path()
                      : parent / marker.backupName;
    const bool targetExists = hasFolder(target.directory);
    if (!targetExists && std::filesystem::exists(std::filesystem::symlink_status(target.directory))) {
        throw std::runtime_error("Save slot path is not a folder of its own");
    }
    const bool candidateExists = hasFolder(candidate);
    const bool backupExists = !backup.empty() && hasFolder(backup);
    // The new save took the slot's place and was read back whole: the old save
    // is not put back, whatever failed since, and may be half removed. What the
    // new one holds now is another matter.
    const bool newSaveVerified = marker.phase == TransactionPhase::NewTargetReopened;

    // The save the slot had before this one is the player's, and is put back
    // or left in place whether or not it would pass the check a new save is
    // put to: a save from another version of the game, or from the original
    // game, may not. Only the new save is judged.
    bool slotHoldsOldSave = false;
    std::shared_ptr<const SaveWorkingState> state;
    std::string message;
    // Once the slot holds the save it is to hold, a folder that cannot be
    // removed is left for the next look, and is no failure of the slot's.
    std::string notRemoved;
    auto discard = [&notRemoved](const std::filesystem::path &folder) {
        try {
            removeTree(folder);
        } catch (const std::exception &e) {
            notRemoved = "; '" + folder.filename().string() + "' could not be removed: " + e.what();
        }
    };
    if (candidateExists && (newSaveVerified || (targetExists && backupExists))) {
        // No step of a save leaves all three, nor a save still being written
        // once the new one was read back whole. Which is the player's cannot
        // be told, so all there is stays.
        removeMarker(markerFile);
        SaveSlotPublishResult result;
        result.message = "Left '" + marker.candidateName + (backupExists ? "' and '" + marker.backupName : "") +
                         (targetExists ? "' beside the slot's save" : "' where found, and the slot empty") +
                         ": a save left more than it can have";
        return result;
    }
    if (candidateExists) {
        // The new save never took the slot's place.
        if (backupExists) {
            std::filesystem::rename(backup, target.directory);
            slotHoldsOldSave = true;
            message = "Restored the old save after an unfinished save";
        } else if (targetExists) {
            slotHoldsOldSave = true;
            message = "Kept the old save after an unfinished save";
        } else if (recovery == Recovery::Found) {
            // Nothing else of the slot is left: what was being written is kept
            // where it is, out of the list, and no longer stands in the way of
            // a save of the slot.
            removeMarker(markerFile);
            SaveSlotPublishResult result;
            result.message = "Left the unfinished save '" + marker.candidateName +
                             "' where it is: the slot holds no other";
            return result;
        } else {
            removeTree(candidate);
            removeMarker(markerFile);
            return failure(
                SaveSlotPublishError::RecoveryFailure,
                "Removed the save that failed; the slot held none before it");
        }
        discard(candidate);
    } else if (targetExists && backupExists) {
        // The new save is in the slot and the old one beside it.
        bool keepNew = newSaveVerified || recovery == Recovery::Found;
        if (recovery == Recovery::Found) {
            // The save that put it there may not have got to its last look at
            // it, or it may have been damaged since. One that cannot be read
            // now, or that there is no memory to look at, is not judged: all
            // stays as it is for another try.
            try {
                state = validateSlot(target.directory).state;
            } catch (const ReadFailure &) {
                throw;
            } catch (const std::filesystem::filesystem_error &) {
                throw;
            } catch (const std::bad_alloc &) {
                throw;
            } catch (const std::exception &e) {
                if (newSaveVerified) {
                    // The slot is the new save's, and the old one may be all
                    // there is that loads: neither is removed.
                    removeMarker(markerFile);
                    SaveSlotPublishResult result;
                    result.message = "Left the old save '" + marker.backupName +
                                     "' beside the slot's save, which no longer passes the check (" + e.what() + ")";
                    return result;
                }
                keepNew = false;
            }
        }
        if (keepNew) {
            // From here the old save is being removed and can no longer be
            // gone back to.
            if (!newSaveVerified) {
                marker.phase = TransactionPhase::NewTargetReopened;
                writeMarker(markerFile, marker);
            }
            discard(backup);
            message = "Kept the new save of an unfinished save and not the old one";
        } else {
            // It goes back to being a candidate first, so that one half
            // removed is never taken for the slot's.
            std::filesystem::rename(target.directory, candidate);
            std::filesystem::rename(backup, target.directory);
            slotHoldsOldSave = true;
            message = recovery == Recovery::Failed
                          ? "Removed the save that failed and restored the old one"
                          : "Removed a new save that does not pass the check and restored the old one";
            discard(candidate);
        }
    } else if (targetExists) {
        // The slot's folder alone: a new slot's save in place, a save whose
        // old one is already removed, or a marker left behind.
        if (recovery == Recovery::Failed && marker.backupName.empty() && !newSaveVerified) {
            std::filesystem::rename(target.directory, candidate);
            removeTree(candidate);
            removeMarker(markerFile);
            return failure(
                SaveSlotPublishError::RecoveryFailure,
                "Removed the save that failed; the slot held none before it");
        }
        message = "Kept the slot's save and removed the marker of an unfinished save";
    } else if (backupExists && newSaveVerified) {
        // The new save was the slot's and has been taken away since. What is
        // left of the old one is not put back in its place.
        removeMarker(markerFile);
        SaveSlotPublishResult result;
        result.message = "Left '" + marker.backupName + "' where it is: a newer save had replaced it";
        return result;
    } else if (backupExists) {
        std::filesystem::rename(backup, target.directory);
        slotHoldsOldSave = true;
        message = "Restored the old save from where an unfinished save had put it";
    } else {
        removeMarker(markerFile);
        SaveSlotPublishResult result;
        result.message = "Removed the marker of an unfinished save of which nothing is left";
        return result;
    }
    if (notRemoved.empty()) {
        removeMarker(markerFile);
    }

    // The slot's state is told where its save passes the check. A save that
    // does not stays all the same, and the result says why.
    if (!state) {
        try {
            state = validateSlot(target.directory).state;
        } catch (const std::exception &e) {
            if (!slotHoldsOldSave && recovery == Recovery::Found) {
                message += "; it does not pass the check (" + std::string(e.what()) + ")";
            }
        }
    }
    SaveSlotPublishResult result;
    result.publishedSlot = target;
    result.committedWorkingState = std::move(state);
    result.durable = true;
    result.message = message + notRemoved;
    if (!notRemoved.empty()) {
        result.error = SaveSlotPublishError::CleanupFailure;
        result.cleanupPending = true;
    }
    return result;
}

} // namespace

SaveSlotPublishResult SaveSlotPublisher::recover(
    const SaveSlotDescriptor &target) const noexcept {
    try {
        ActiveTargetGuard guard(lower(
            target.directory.lexically_normal().string()));
        if (!guard.active()) {
            return failure(
                SaveSlotPublishError::Busy,
                "Another save publication is active for this target");
        }
        return recoverInternal(target, Recovery::Found);
    } catch (const std::exception &e) {
        return failure(SaveSlotPublishError::RecoveryFailure, e.what());
    } catch (...) {
        return failure(
            SaveSlotPublishError::RecoveryFailure,
            "Unknown interrupted-save recovery failure");
    }
}

bool SaveSlotPublisher::interrupted(
    const SaveSlotDescriptor &target) const noexcept {
    try {
        validateDescriptor(target);
        return std::filesystem::exists(std::filesystem::symlink_status(markerPath(target)));
    } catch (...) {
        // It cannot be told. Recovering the slot tells why.
        return true;
    }
}

std::vector<std::string> SaveSlotPublisher::recoverPending(
    const std::filesystem::path &savesDirectory) const noexcept {
    static const std::string markerPrefix {".save-transaction-"};
    static const std::string markerSuffix {".marker"};
    std::vector<std::string> report;
    try {
        if (!savesDirectory.is_absolute() || !std::filesystem::is_directory(savesDirectory)) {
            return report;
        }
        std::vector<std::filesystem::path> markers;
        for (const auto &entry : std::filesystem::directory_iterator(savesDirectory)) {
            const auto name = entry.path().filename().string();
            if (name.size() > markerPrefix.size() + markerSuffix.size() &&
                name.compare(0, markerPrefix.size(), markerPrefix) == 0 &&
                name.compare(name.size() - markerSuffix.size(), markerSuffix.size(), markerSuffix) == 0 &&
                std::filesystem::is_regular_file(entry.symlink_status())) {
                markers.push_back(entry.path());
            }
        }
        std::sort(markers.begin(), markers.end());
        for (const auto &markerFile : markers) {
            // The marker names its slot. A damaged one names none, and one
            // that cannot be read now may at the next start.
            SaveSlotDescriptor target;
            try {
                target.directory = savesDirectory / readMarker(markerFile).targetName;
                target.archive = target.directory / kArchiveName;
            } catch (const DamagedMarker &e) {
                try {
                    report.push_back(
                        "Set a damaged save transaction marker aside as '" + setMarkerAside(markerFile) +
                        "' (" + e.what() + "); the folders it stood for are left as they are");
                } catch (const std::exception &inner) {
                    report.push_back("A damaged save transaction marker could not be set aside: " + std::string(inner.what()));
                }
                continue;
            } catch (const std::exception &e) {
                report.push_back(
                    "Left '" + markerFile.filename().string() + "' for the next start: it could not be read (" +
                    e.what() + ")");
                continue;
            }
            auto recovered = recover(target);
            report.push_back("Save '" + target.directory.filename().string() + "': " + recovered.message);
        }

        // What no marker tells of is not the publisher's to judge: the old
        // save of a slot, or a save that was being written, may be all there
        // is of it. Such folders are kept and told of.
        std::vector<std::string> kept;
        for (const auto &entry : std::filesystem::directory_iterator(savesDirectory)) {
            const auto name = entry.path().filename().string();
            if (name.size() > 1 && name.front() == '.' &&
                (name.find(".save-staging-") != std::string::npos ||
                 name.find(".save-backup-") != std::string::npos) &&
                std::filesystem::is_directory(entry.symlink_status())) {
                kept.push_back(name);
            }
        }
        std::sort(kept.begin(), kept.end());
        for (const auto &name : kept) {
            report.push_back("Kept '" + name + "', left by a save that did not finish");
        }
    } catch (const std::exception &e) {
        report.push_back(std::string("Unfinished saves could not be looked for: ") + e.what());
    } catch (...) {
        report.push_back("Unfinished saves could not be looked for");
    }
    return report;
}

SaveSlotPublishResult SaveSlotPublisher::publish(
    SaveSlotPackageInput input) const noexcept {
    std::filesystem::path candidatePath;
    std::filesystem::path backupPath;
    std::filesystem::path markerFile;
    try {
        try {
            validateExpectedInput(input);
        } catch (const std::exception &e) {
            return failure(SaveSlotPublishError::InvalidInput, e.what());
        }
        auto targetKey = lower(
            input.target.directory.lexically_normal().string());
        ActiveTargetGuard guard(targetKey);
        if (!guard.active()) {
            return failure(
                SaveSlotPublishError::Busy,
                "Another save publication is active for this target");
        }

        markerFile = markerPath(input.target);
        if (std::filesystem::exists(markerFile)) {
            auto recovered = recoverInternal(input.target, Recovery::Found);
            if (recovered.error == SaveSlotPublishError::CleanupFailure) {
                // What is left of the earlier save is out of the slot's way.
                // It is kept without its marker, which must not be taken for
                // the marker of the save made now.
                removeMarker(markerFile);
            } else if (recovered.error != SaveSlotPublishError::None) {
                return recovered;
            }
        }

        ExpectedSlot expected;
        try {
            expected = compose(input);
        } catch (const std::exception &e) {
            return failure(SaveSlotPublishError::CompositionFailure, e.what());
        }
        if (inject(input, SaveSlotPublishCheckpoint::AfterOuterPackaging)) {
            return failure(
                SaveSlotPublishError::PackagingFailure,
                "Injected failure after outer archive packaging");
        }

        auto parent = input.target.directory.parent_path();
        auto suffix = uniqueSuffix();
        auto targetName = input.target.directory.filename().string();
        candidatePath = parent / ("." + targetName + ".save-staging-" + suffix);
        backupPath = parent / ("." + targetName + ".save-backup-" + suffix);
        if (std::filesystem::exists(candidatePath) ||
            std::filesystem::exists(backupPath) ||
            !std::filesystem::create_directory(candidatePath)) {
            return failure(
                SaveSlotPublishError::CandidateWriteFailure,
                "Unable to reserve unique transaction sibling paths");
        }

        size_t written = 0;
        for (const auto &[name, bytes] : expected.files) {
            writeFile(candidatePath / name, *bytes);
            if (++written == 1 &&
                inject(input, SaveSlotPublishCheckpoint::DuringCandidateWrite)) {
                removeTree(candidatePath);
                return failure(
                    SaveSlotPublishError::CandidateWriteFailure,
                    "Injected failure during candidate write");
            }
        }
        if (inject(input, SaveSlotPublishCheckpoint::BeforeCandidateValidation)) {
            removeTree(candidatePath);
            return failure(
                SaveSlotPublishError::CandidateValidationFailure,
                "Injected failure before candidate validation");
        }
        const size_t nestedModules = validateSlot(candidatePath, &expected, input.onStep).nestedModules;

        TransactionMarker marker;
        marker.targetName = targetName;
        marker.candidateName = candidatePath.filename().string();
        const bool replacingTarget =
            std::filesystem::exists(input.target.directory);
        marker.backupName = replacingTarget
                                ? backupPath.filename().string()
                                : std::string();
        marker.phase = TransactionPhase::CandidateValidated;
        writeMarker(markerFile, marker);
        if (inject(input, SaveSlotPublishCheckpoint::AfterCandidateValidation)) {
            if (!input.leaveRecoveryStateOnInjectedFailure) {
                auto restored = recoverInternal(input.target, Recovery::Failed);
                (void)restored;
            }
            return failure(
                SaveSlotPublishError::TransactionFailure,
                "Injected interruption after candidate validation");
        }

        if (replacingTarget) {
            std::filesystem::rename(input.target.directory, backupPath);
            marker.phase = TransactionPhase::OldTargetBackedUp;
            writeMarker(markerFile, marker);
            if (inject(input, SaveSlotPublishCheckpoint::AfterTargetBackup)) {
                if (!input.leaveRecoveryStateOnInjectedFailure) {
                    auto restored = recoverInternal(input.target, Recovery::Failed);
                    (void)restored;
                }
                return failure(
                    SaveSlotPublishError::TransactionFailure,
                    "Injected interruption after target backup");
            }
        }

        std::filesystem::rename(candidatePath, input.target.directory);
        marker.phase = TransactionPhase::NewTargetPublished;
        writeMarker(markerFile, marker);
        if (inject(input, SaveSlotPublishCheckpoint::CorruptPublishedTarget)) {
            writeFile(input.target.archive, ByteBuffer {'b', 'a', 'd'});
        }
        if (inject(input, SaveSlotPublishCheckpoint::AfterTargetPublish) ||
            inject(input, SaveSlotPublishCheckpoint::CorruptPublishedTarget)) {
            if (input.leaveRecoveryStateOnInjectedFailure) {
                return failure(
                    SaveSlotPublishError::TransactionFailure,
                    "Injected interruption after target publication");
            }
            // An interruption after the save took its place is recovered as
            // one found later is; a save damaged in place has failed.
            auto recovered = recoverInternal(
                input.target,
                inject(input, SaveSlotPublishCheckpoint::CorruptPublishedTarget)
                    ? Recovery::Failed
                    : Recovery::Found);
            if (recovered &&
                inject(input, SaveSlotPublishCheckpoint::AfterTargetPublish)) {
                recovered.message =
                    "Publication completed through interrupted-transaction recovery";
                return recovered;
            }
            return failure(
                SaveSlotPublishError::PublishedValidationFailure,
                "Invalid published target was rolled back");
        }

        // The candidate's files hold the bytes prepared, and those bytes have
        // been parsed. So the files in place are only compared with them, and
        // the state returned is made of the bytes compared. Nothing is told
        // from here on: what is read now is the last word on the save.
        SaveSlotPublishResult result;
        result.publishedSlot = input.target;
        result.manifest = makeManifest(expected, nestedModules);
        result.message = "Durable save slot published and reopened";
        try {
            if (input.onStep) {
                input.onStep();
            }
            result.committedWorkingState = readSlot(input.target.directory, &expected).state;
        } catch (const std::exception &e) {
            // What is in place is not the save that was checked, even if it
            // would load. It goes back to being a candidate, for the recovery
            // to discard and put the old target back.
            std::filesystem::rename(input.target.directory, candidatePath);
            auto recovered = recoverInternal(input.target, Recovery::Failed);
            return failure(
                SaveSlotPublishError::PublishedValidationFailure,
                recovered.error == SaveSlotPublishError::None ? e.what() : e.what() + ("; " + recovered.message));
        }
        result.durable = true;

        // The save is in place and is the one prepared: what fails from here
        // on is the clearing up after it, not the save.
        try {
            marker.phase = TransactionPhase::NewTargetReopened;
            writeMarker(markerFile, marker);
            if (inject(input, SaveSlotPublishCheckpoint::BeforeBackupCleanup)) {
                throw std::runtime_error("Injected failure before backup cleanup");
            }
            if (!marker.backupName.empty()) {
                removeTree(backupPath);
            }
            std::filesystem::remove(markerFile);
        } catch (const std::exception &e) {
            result.error = SaveSlotPublishError::CleanupFailure;
            result.cleanupPending = true;
            result.message = std::string(
                "Durable save published; cleanup remains pending: ") + e.what();
        }
        return result;
    } catch (const std::invalid_argument &e) {
        return failure(SaveSlotPublishError::InvalidInput, e.what());
    } catch (const std::exception &e) {
        // Before a marker exists, an internally named candidate is safe to
        // discard. Once this save's marker exists the slot may be without its
        // old save, which is put back before the failure is told: nothing
        // else would until the game is started again.
        std::string message = e.what();
        try {
            if (!markerFile.empty() && !candidatePath.empty()) {
                if (std::filesystem::exists(markerFile)) {
                    auto restored = recoverInternal(input.target, Recovery::Failed);
                    if (restored.error != SaveSlotPublishError::None) {
                        message += "; " + restored.message;
                    }
                } else {
                    removeTree(candidatePath);
                }
            }
        } catch (const std::exception &inner) {
            message += "; the slot is left to be put right when the game next starts: ";
            message += inner.what();
        } catch (...) {
            message += "; the slot is left to be put right when the game next starts";
        }
        return failure(SaveSlotPublishError::TransactionFailure, std::move(message));
    } catch (...) {
        return failure(
            SaveSlotPublishError::TransactionFailure,
            "Unknown durable save publication failure");
    }
}

} // namespace game
} // namespace reone
