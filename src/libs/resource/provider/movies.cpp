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

#include "reone/resource/provider/movies.h"

#include <algorithm>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>

#include "reone/movie/format/bikreader.h"
#include "reone/system/fileutil.h"

using namespace reone::movie;

namespace reone {

namespace resource {

static constexpr char kMovieExtension[] = ".bik";

bool Movies::exists(const std::string &name) const {
    return std::any_of(_folders.begin(), _folders.end(), [&name](const std::filesystem::path &folder) {
        return static_cast<bool>(findFileIgnoreCase(folder, name + kMovieExtension));
    });
}

// A movie plays once, so every playback reads the file afresh.
std::shared_ptr<IMovie> Movies::get(const std::string &name) {
    for (auto folder = _folders.rbegin(); folder != _folders.rend(); ++folder) {
        auto path = findFileIgnoreCase(*folder, name + kMovieExtension);
        if (!path) {
            continue;
        }
        BikReader bik(*path, _graphicsSvc, _audioPlayer);
        bik.load();
        return bik.movie();
    }
    return nullptr;
}

std::vector<std::string> Movies::names() {
    std::vector<std::string> result;
    for (const auto &folder : _folders) {
        // A folder, or an entry, that cannot be read lists nothing more.
        std::error_code error;
        for (std::filesystem::directory_iterator it {folder, error}, end; !error && it != end; it.increment(error)) {
            const auto &entry = *it;
            std::error_code entryError;
            if (!entry.is_regular_file(entryError) || !boost::iequals(entry.path().extension().string(), kMovieExtension)) {
                continue;
            }
            result.push_back(boost::to_lower_copy(entry.path().stem().string()));
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

} // namespace resource

} // namespace reone
