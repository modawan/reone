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

#include "reone/resource/types.h"

#include "tool.h"

namespace reone {

class IInputStream;
class IOutputStream;

namespace audio {

class AudioClip;

}

class AudioTool : public Tool {
public:
    void invoke(
        Operation operation,
        const std::filesystem::path &input,
        const std::filesystem::path &outputDir,
        const std::filesystem::path &gamePath) override;

    bool supports(Operation operation, const std::filesystem::path &input) const override;

    void unwrap(IInputStream &wav, IOutputStream &unwrapped, resource::ResType &actualType);

    /** Whether a resource of \p type is a sound, to go by its name. */
    static bool isSound(resource::ResType type);

    /**
     * The sound \p sound holds, decoded as the engine decodes it: what its
     * bytes say it is counts, and \p type only where they say nothing.
     *
     * @return the sound; null when it holds none
     * @throws ValidationException when it is of a kind the engine does not
     *         play, cut off, or longer than a clip may be
     */
    static std::shared_ptr<audio::AudioClip> decode(IInputStream &sound, resource::ResType type);

    /**
     * Writes the samples of \p clip as a PCM WAV, which most programs open.
     *
     * @throws ValidationException when it has none, or they change from one
     *         layout to another on the way
     */
    static void toPcmWav(const audio::AudioClip &clip, IOutputStream &wav);
};

} // namespace reone
