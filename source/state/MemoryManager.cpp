#include "state/MemoryManager.h"

#include <algorithm>
#include <atomic>

namespace drumblend::state
{
namespace
{
std::atomic<size_t> gTestPhysicalRamBytes { 0 };
} // namespace

juce::String SoundCacheKey::makePurgedSignature (const juce::StringArray& purgedMics)
{
    if (purgedMics.isEmpty())
        return {};
    auto sorted = purgedMics;
    sorted.removeDuplicates (false);
    sorted.sort (false);
    return sorted.joinIntoString (",");
}

engine::SoundData::Ptr MemoryManager::find (const SoundCacheKey& key)
{
    std::lock_guard<std::mutex> guard (lock);
    const auto it = cache.find (key);
    return it != cache.end() ? it->second : nullptr;
}

void MemoryManager::store (const SoundCacheKey& key, const engine::SoundData::Ptr& sound)
{
    if (sound == nullptr)
        return;
    std::lock_guard<std::mutex> guard (lock);
    cache[key] = sound;
}

bool MemoryManager::contains (const SoundCacheKey& key) const
{
    std::lock_guard<std::mutex> guard (lock);
    return cache.find (key) != cache.end();
}

void MemoryManager::invalidateLibrary (const juce::String& libraryId)
{
    std::lock_guard<std::mutex> guard (lock);
    for (auto it = cache.begin(); it != cache.end();)
    {
        if (it->first.libraryId == libraryId)
            it = cache.erase (it);
        else
            ++it;
    }
}

void MemoryManager::invalidateRoot (const juce::File& root)
{
    const auto path = root.getFullPathName();
    std::lock_guard<std::mutex> guard (lock);
    for (auto it = cache.begin(); it != cache.end();)
    {
        if (it->first.libraryRoot == path)
            it = cache.erase (it);
        else
            ++it;
    }
}

void MemoryManager::invalidateAll()
{
    std::lock_guard<std::mutex> guard (lock);
    cache.clear();
}

void MemoryManager::pruneUnused()
{
    std::lock_guard<std::mutex> guard (lock);
    for (auto it = cache.begin(); it != cache.end();)
    {
        if (it->second == nullptr || it->second->getReferenceCount() <= 1)
            it = cache.erase (it);
        else
            ++it;
    }
}

size_t MemoryManager::physicalRamBytes() noexcept
{
    if (const auto overrideBytes = gTestPhysicalRamBytes.load (std::memory_order_relaxed); overrideBytes > 0)
        return overrideBytes;
    const auto mb = static_cast<size_t> (std::max (0, juce::SystemStats::getMemorySizeInMegabytes()));
    constexpr size_t fallbackBytes = 4ULL * 1024 * 1024 * 1024;
    return mb > 0 ? mb * 1024ULL * 1024ULL : fallbackBytes;
}

size_t MemoryManager::defaultBudgetBytes() noexcept
{
    constexpr size_t minBudget = 1024ULL * 1024 * 1024; // 1 GB (MEM-04)
    return std::max (minBudget, physicalRamBytes() / 2);
}

size_t MemoryManager::hardLimitBytes() noexcept
{
    return (physicalRamBytes() / 100) * 85; // 85 % of physical RAM (MEM-06)
}

size_t MemoryManager::pagingWarningBytes() noexcept
{
    return (physicalRamBytes() / 100) * 70; // 70 % of physical RAM (MEM-10)
}

size_t MemoryManager::effectiveBudgetBytes (int configuredBudgetMb) noexcept
{
    if (configuredBudgetMb > 0)
        return static_cast<size_t> (configuredBudgetMb) * 1024ULL * 1024ULL;
    return defaultBudgetBytes();
}

size_t MemoryManager::processUsedBytes() noexcept
{
    return engine::SoundData::processAllocatedBytes();
}

bool MemoryManager::isPagingWarning() noexcept
{
    return processUsedBytes() > pagingWarningBytes();
}

BudgetStatus MemoryManager::evaluateBudget (size_t projectedTotalBytes, size_t budgetBytes) noexcept
{
    if (projectedTotalBytes > hardLimitBytes())
        return BudgetStatus::overHardLimit;
    if (projectedTotalBytes > budgetBytes)
        return BudgetStatus::overBudget;
    return BudgetStatus::ok;
}

void MemoryManager::setPhysicalRamForTesting (size_t bytes) noexcept
{
    gTestPhysicalRamBytes.store (bytes, std::memory_order_relaxed);
}
} // namespace drumblend::state
