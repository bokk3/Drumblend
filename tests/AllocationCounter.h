#pragma once

// T-RT-1: counts heap allocations made by the current thread while a ScopedAllocationCount is alive.
// The global operator new of the test executable is replaced in AllocationCounter.cpp.
namespace allocations
{
void beginCounting() noexcept;
int endCounting() noexcept;

struct Scoped
{
    Scoped() noexcept { beginCounting(); }
    ~Scoped() { endCounting(); }
    int finish() noexcept { return endCounting(); }
};
} // namespace allocations
