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

#include "portrait.h"

namespace reone {

namespace resource {

class TwoDAs;

} // namespace resource

namespace game {

class IPortraits {
public:
    virtual ~IPortraits() = default;

    virtual const std::vector<Portrait> &portraits() const = 0;
};

class Portraits : public IPortraits, boost::noncopyable {
public:
    Portraits(resource::TwoDAs &twoDas) :
        _twoDas(twoDas) {
    }

    void init();

    const std::vector<Portrait> &portraits() const override { return _portraits; }

private:
    resource::TwoDAs &_twoDas;

    std::vector<Portrait> _portraits;
};

/**
 * The rows of the portraits offered a new character of the gender, in table
 * order: the class buttons draw from those whose forpc cell is set, the
 * portrait list offers those whose forpc cell is 1. The two differ only for
 * a portraits table whose forpc cells hold more than 0 and 1; the stock
 * tables' do not.
 *
 * @param portraitList whether the rows are the portrait list's rather than the class buttons'
 */
std::vector<int> playerPortraitRows(const std::vector<Portrait> &portraits, Gender gender, bool portraitList);

/**
 * The appearance a portrait gives a new character of the class: the large
 * body for a Soldier or Jedi Guardian, the small body for a Scoundrel or
 * Jedi Consular and the standard body for any other class. A title creates
 * only its own classes, so the pairs never meet.
 */
int portraitAppearance(const Portrait &portrait, ClassType clazz);

} // namespace game

} // namespace reone
