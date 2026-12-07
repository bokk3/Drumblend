#pragma once

#include <cstddef>

namespace drumblend
{
// Index a std::vector-like container with an int without sign-conversion warnings (clang -Wsign-conversion).
template <typename Container>
decltype (auto) at (Container& container, int index)
{
    return container[static_cast<std::size_t> (index)];
}

template <typename Container>
int sizeOf (const Container& container) noexcept
{
    return static_cast<int> (container.size());
}
} // namespace drumblend
