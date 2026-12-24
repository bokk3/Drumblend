#include "engine/KitSnapshot.h"

namespace drumblend::engine
{
void KitSnapshot::buildNoteMap() noexcept
{
    padsForNote.fill (0);
    for (size_t p = 0; p < pads.size(); ++p)
        for (const auto note : pads[p].notes)
            if (note >= 0 && note < 128)
                padsForNote[static_cast<size_t> (note)] |= static_cast<std::uint16_t> (1u << p);
}

SnapshotStore::SnapshotStore()
{
    publish (KitSnapshot::Ptr (new KitSnapshot()));
}

void SnapshotStore::publish (KitSnapshot::Ptr snapshot)
{
    jassert (snapshot != nullptr);
    std::lock_guard<std::mutex> guard (lock);
    snapshot->version = nextVersion++;
    snapshot->buildNoteMap();
    for (const auto& pad : snapshot->pads)
        if (pad.sound != nullptr && std::find (sounds.begin(), sounds.end(), pad.sound) == sounds.end())
            sounds.push_back (pad.sound);
    snapshots.push_back (snapshot);
    latest.store (snapshot.get(), std::memory_order_seq_cst);
}

const KitSnapshot* SnapshotStore::acquire() noexcept
{
    // Announce which snapshot this block uses; re-check so a concurrent publish + collect cannot free it.
    KitSnapshot* snapshot = nullptr;
    do
    {
        snapshot = latest.load (std::memory_order_seq_cst);
        inUse.store (snapshot, std::memory_order_seq_cst);
    } while (snapshot != latest.load (std::memory_order_seq_cst));
    return snapshot;
}

void SnapshotStore::collectGarbage()
{
    std::lock_guard<std::mutex> guard (lock);
    const auto* newest = latest.load (std::memory_order_seq_cst);
    const auto* used = inUse.load (std::memory_order_seq_cst);

    snapshots.erase (std::remove_if (snapshots.begin(), snapshots.end(),
                                     [&] (const KitSnapshot::Ptr& s) { return s.get() != newest && s.get() != used; }),
                     snapshots.end());

    // A sound may go once none of the remaining snapshots holds it and no voice plays it. Its reference count says
    // nothing here: the shared cache (MEM-12) and other instances hold references too, and wait for this one to go.
    auto inSnapshot = [this] (const SoundData* sound)
    {
        for (const auto& s : snapshots)
            for (const auto& pad : s->pads)
                if (pad.sound.get() == sound)
                    return true;
        return false;
    };
    sounds.erase (std::remove_if (sounds.begin(), sounds.end(), [&] (const SoundData::Ptr& s)
                                  { return s->activeVoices.load() == 0 && ! inSnapshot (s.get()); }),
                  sounds.end());
}

KitSnapshot::Ptr SnapshotStore::current() const
{
    std::lock_guard<std::mutex> guard (lock);
    return snapshots.empty() ? nullptr : snapshots.back();
}

int SnapshotStore::numRetained() const
{
    std::lock_guard<std::mutex> guard (lock);
    return static_cast<int> (snapshots.size() + sounds.size());
}
} // namespace drumblend::engine
