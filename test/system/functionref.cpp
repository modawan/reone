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

#include <gtest/gtest.h>

#include "reone/system/functionref.h"

using namespace reone;

namespace {

int callWith(FunctionRef<int(int)> function, int value) {
    return function(value);
}

void addTo(FunctionRef<void(int &)> function, int &total) {
    function(total);
}

} // namespace

TEST(FunctionRef, calls_a_lambda_written_in_the_call_and_returns_its_result) {
    EXPECT_EQ(7, callWith([](int value) { return value + 4; }, 3));
}

TEST(FunctionRef, calls_a_const_lambda) {
    const auto doubled = [](int value) { return value * 2; };
    EXPECT_EQ(10, callWith(doubled, 5));
}

TEST(FunctionRef, calls_the_lambda_itself_so_its_state_carries_over_between_calls) {
    int total = 0;
    auto counter = [step = 0](int &sum) mutable { sum += ++step; };
    addTo(counter, total);
    addTo(counter, total);
    EXPECT_EQ(3, total);
}

TEST(FunctionRef, a_copy_calls_the_same_callable) {
    int calls = 0;
    auto count = [&calls](int value) {
        ++calls;
        return value;
    };
    FunctionRef<int(int)> first(count);
    FunctionRef<int(int)> second(first);
    EXPECT_EQ(4, second(4));
    EXPECT_EQ(1, calls);
}

TEST(FunctionRef, drops_the_result_of_a_callable_passed_where_none_is_wanted) {
    int total = 1;
    addTo([](int &sum) { return sum += 5; }, total);
    EXPECT_EQ(6, total);
}
