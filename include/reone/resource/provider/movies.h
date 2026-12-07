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

#include <string>
#include <vector>

#include "reone/graphics/di/services.h"
#include "reone/movie/movie.h"

namespace reone {

namespace audio {

class IAudioMixer;

}

namespace resource {

class IMovies {
public:
    virtual ~IMovies() = default;

    /** A new playback of the movie, from its start; none when the game has no such movie. */
    virtual std::shared_ptr<movie::IMovie> get(const std::string &name) = 0;

    /** Whether a movies folder holds the movie's file. */
    virtual bool exists(const std::string &name) const = 0;

    /**
     * The movies of the movies folders, by their file names without the
     * extension, lowercased, each once, in alphabetical order.
     */
    virtual std::vector<std::string> names() = 0;
};

class Movies : public IMovies, boost::noncopyable {
public:
    /** The folders hold the movies; where two have one of the same name, the later folder's plays. */
    Movies(std::vector<std::filesystem::path> folders,
           graphics::GraphicsServices &graphicsSvc,
           audio::IAudioMixer &audioPlayer) :
        _folders(std::move(folders)),
        _graphicsSvc(graphicsSvc),
        _audioPlayer(audioPlayer) {
    }

    std::shared_ptr<movie::IMovie> get(const std::string &name) override;
    std::vector<std::string> names() override;

    bool exists(const std::string &name) const override;

private:
    std::vector<std::filesystem::path> _folders;
    graphics::GraphicsServices &_graphicsSvc;
    audio::IAudioMixer &_audioPlayer;
};

} // namespace resource

} // namespace reone
