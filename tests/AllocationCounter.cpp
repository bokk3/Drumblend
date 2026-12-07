#include "AllocationCounter.h"

#include <cstdlib>
#include <new>

namespace
{
thread_local bool counting = false;
thread_local int count = 0;

void* allocate (std::size_t size)
{
    if (counting)
        ++count;
    if (void* p = std::malloc (size == 0 ? 1 : size))
        return p;
    throw std::bad_alloc();
}
} // namespace

namespace allocations
{
void beginCounting() noexcept
{
    count = 0;
    counting = true;
}

int endCounting() noexcept
{
    counting = false;
    return count;
}
} // namespace allocations

void* operator new (std::size_t size)
{
    return allocate (size);
}

void* operator new[] (std::size_t size)
{
    return allocate (size);
}

void* operator new (std::size_t size, const std::nothrow_t&) noexcept
{
    if (counting)
        ++count;
    return std::malloc (size == 0 ? 1 : size);
}

void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept
{
    if (counting)
        ++count;
    return std::malloc (size == 0 ? 1 : size);
}

void operator delete (void* p) noexcept
{
    std::free (p);
}

void operator delete[] (void* p) noexcept
{
    std::free (p);
}

void operator delete (void* p, std::size_t) noexcept
{
    std::free (p);
}

void operator delete[] (void* p, std::size_t) noexcept
{
    std::free (p);
}

void operator delete (void* p, const std::nothrow_t&) noexcept
{
    std::free (p);
}

void operator delete[] (void* p, const std::nothrow_t&) noexcept
{
    std::free (p);
}
