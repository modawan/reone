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

#pragma once

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace reone {

template <typename Signature>
class FunctionRef;

/**
 * FunctionRef refers to something callable, such as a lambda, without owning
 * or copying it, so it never allocates. Use it to pass a callback to a
 * function that calls it before returning, and never store it: a lambda
 * written in the call lives only until that statement ends.
 */
template <typename Result, typename... Args>
class FunctionRef<Result(Args...)> {
public:
    template <typename Callable,
              typename = std::enable_if_t<!std::is_same_v<std::decay_t<Callable>, FunctionRef> &&
                                          !std::is_function_v<std::remove_reference_t<Callable>> &&
                                          std::is_invocable_r_v<Result, Callable &, Args...>>>
    FunctionRef(Callable &&callable) :
        _callable(const_cast<void *>(static_cast<const void *>(std::addressof(callable)))),
        _call([](void *object, Args... args) -> Result {
            auto &target = *static_cast<std::add_pointer_t<std::remove_reference_t<Callable>>>(object);
            if constexpr (std::is_void_v<Result>) {
                std::invoke(target, std::forward<Args>(args)...);
            } else {
                return std::invoke(target, std::forward<Args>(args)...);
            }
        }) {
    }

    // A callable assigned here is usually a temporary, gone by the next statement.
    template <typename U>
    FunctionRef &operator=(U) = delete;

    Result operator()(Args... args) const {
        return _call(_callable, std::forward<Args>(args)...);
    }

private:
    void *_callable;
    Result (*_call)(void *, Args...);
};

} // namespace reone
