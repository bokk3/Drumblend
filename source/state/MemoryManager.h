#pragma once

#include "engine/SoundData.h"

#include <juce_core/juce_core.h>

#include <cstddef>
#include <map>
#include <mutex>
#include <tuple>

// Process-wide shared sample cache and RAM budget accounting (SPEC MEM-04, MEM-08, MEM-10, MEM-12).
// Shared across all plug-in instances in the same process via juce::SharedResourcePointer<MemoryManager>.
namespace drumblend::state
{
struct SoundCacheKey
{
    juce::String libraryRoot;
    juce::String libraryId;
    juce::String soundId;
    engine::StorageFormat format = engine::StorageFormat::float32;
    juce::String purgedSignature; // sorted comma-separated purged mic IDs
    int maxRoundRobins = 0;

    static juce::String makePurgedSignature (const juce::StringArray& purgedMics);

    bool operator< (const SoundCacheKey& other) const noexcept
    {
        return std::tie (libraryRoot, libraryId, soundId, format, purgedSignature, maxRoundRobins) <
               std::tie (other.libraryRoot, other.libraryId, other.soundId, other.format, other.purgedSignature,
                         other.maxRoundRobins);
    }
};

enum class BudgetStatus
{
    ok,
    overBudget,   // above user/default budget, below hard limit (85 % of physical RAM)
    overHardLimit // above hard limit (85 % of physical RAM)
};

class MemoryManager final
{
public:
    MemoryManager() = default;

    // Shared sound cache (MEM-12 / LIB-11). Never called from the audio thread.
    engine::SoundData::Ptr find (const SoundCacheKey& key);
    void store (const SoundCacheKey& key, const engine::SoundData::Ptr& sound);
    bool contains (const SoundCacheKey& key) const;
    void invalidateLibrary (const juce::String& libraryId);
    void invalidateRoot (const juce::File& root);
    void invalidateAll();

    // Drops cache entries that are no longer referenced by any pad, snapshot, or voice (refcount == 1).
    void pruneUnused();

    // Process-wide accounting (MEM-04, MEM-08, MEM-10, MEM-12).
    static size_t physicalRamBytes() noexcept;
    static size_t defaultBudgetBytes() noexcept; // 50 % of physical RAM, minimum 1 GB (MEM-04)
    static size_t hardLimitBytes() noexcept;     // 85 % of physical RAM (MEM-06)
    static size_t pagingWarningBytes() noexcept; // 70 % of physical RAM (MEM-10)
    static size_t effectiveBudgetBytes (int configuredBudgetMb) noexcept;
    static size_t processUsedBytes() noexcept; // exact live bytes across all SoundData instances
    static bool isPagingWarning() noexcept;    // processUsedBytes() > 70 % physical RAM

    static BudgetStatus evaluateBudget (size_t projectedTotalBytes, size_t budgetBytes) noexcept;

    // Deterministic RAM limits for tests (T-MEM-2, T-MEM-5, MEM-06); 0 restores real OS RAM.
    static void setPhysicalRamForTesting (size_t bytes) noexcept;

private:
    mutable std::mutex lock;
    std::map<SoundCacheKey, engine::SoundData::Ptr> cache;
};
} // namespace drumblend::state
