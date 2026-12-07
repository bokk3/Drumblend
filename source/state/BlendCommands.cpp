#include "state/BlendCommands.h"

#include "engine/Blend.h"
#include "state/Parameters.h"

namespace drumblend::state::blend
{
Weights getPadWeights (juce::AudioProcessorValueTreeState& parameters, int pad)
{
    Weights raw {};
    for (int s = 0; s < params::maxMicSlots; ++s)
        if (auto* value = parameters.getRawParameterValue (params::padMicId (pad, s)))
            raw[static_cast<size_t> (s)] = value->load();
    return raw;
}

void setPadWeights (juce::AudioProcessorValueTreeState& parameters, int pad, const Weights& raw)
{
    std::array<juce::RangedAudioParameter*, params::maxMicSlots> changed {};
    for (int s = 0; s < params::maxMicSlots; ++s)
    {
        auto* parameter = parameters.getParameter (params::padMicId (pad, s));
        if (parameter == nullptr)
            continue;
        const auto value = parameter->convertTo0to1 (raw[static_cast<size_t> (s)]);
        if (juce::exactlyEqual (parameter->getValue(), value))
            continue;
        changed[static_cast<size_t> (s)] = parameter;
        parameter->beginChangeGesture();
    }
    for (int s = 0; s < params::maxMicSlots; ++s)
        if (auto* parameter = changed[static_cast<size_t> (s)])
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (raw[static_cast<size_t> (s)]));
    for (auto* parameter : changed)
        if (parameter != nullptr)
            parameter->endChangeGesture();
}

Weights getLayerWeights (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad, int layer)
{
    if (const auto overridden = kit.getLayerBlend (pad, layer))
        return *overridden;
    return getPadWeights (parameters, pad);
}

void setShare (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer, int slot,
               float share)
{
    // The rule works per sound mic; slots and sound mics map one to one (LIB-14).
    const auto mics = kit.getPadMics (pad);
    std::array<bool, engine::maxMicsPerSound> available {};
    engine::MicArray raw {};
    const auto current = layer < 0 ? getPadWeights (parameters, pad) : getLayerWeights (parameters, kit, pad, layer);
    int index = -1;
    for (size_t m = 0; m < std::min (mics.size(), available.size()); ++m)
        if (mics[m].slot >= 0)
        {
            available[m] = true;
            raw[m] = current[static_cast<size_t> (mics[m].slot)];
            if (mics[m].slot == slot)
                index = static_cast<int> (m);
        }
    if (index < 0)
        return;

    const auto updated = engine::setLinkedShare (raw, available, static_cast<int> (mics.size()), index, share);
    auto result = current;
    for (size_t m = 0; m < std::min (mics.size(), available.size()); ++m)
        if (available[m])
            result[static_cast<size_t> (mics[m].slot)] = updated[m];

    if (layer < 0)
        setPadWeights (parameters, pad, result);
    else
        kit.setLayerBlend (pad, layer, result);
}

void copyPadBlendToLayer (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer)
{
    kit.setLayerBlend (pad, layer, getPadWeights (parameters, pad));
}

void copyLayerToAllLayers (KitManager& kit, int pad, int layer)
{
    const auto source = kit.getLayerBlend (pad, layer);
    for (int l = 0; l < kit.getPadNumLayers (pad); ++l)
        kit.setLayerBlend (pad, l, source);
}

void resetLayer (KitManager& kit, int pad, int layer)
{
    kit.setLayerBlend (pad, layer, std::nullopt);
}

void copyBlendToPads (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int source,
                      const juce::Array<int>& targets)
{
    const auto raw = getPadWeights (parameters, source);
    const auto mode = kit.getPadProperty (source, kitIds::blendMode);
    const auto law = kit.getPadProperty (source, kitIds::blendLaw);
    for (const auto pad : targets)
    {
        if (pad == source || ! juce::isPositiveAndBelow (pad, engine::numPads))
            continue;
        setPadWeights (parameters, pad, raw);
        kit.setPadProperty (pad, kitIds::blendMode, mode);
        kit.setPadProperty (pad, kitIds::blendLaw, law);
    }
}

juce::Array<int> padsWithSameCategory (const KitManager& kit, int pad)
{
    juce::Array<int> pads;
    const auto category = kit.getPadCategory (pad);
    if (category.isEmpty())
        return pads;
    for (int p = 0; p < engine::numPads; ++p)
        if (p != pad && kit.getPadCategory (p) == category)
            pads.add (p);
    return pads;
}

Weights getEditWeights (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad, int layer)
{
    return layer < 0 ? getPadWeights (parameters, pad) : getLayerWeights (parameters, kit, pad, layer);
}

void setEditWeights (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer,
                     const Weights& raw)
{
    if (layer < 0)
        setPadWeights (parameters, pad, raw);
    else
        kit.setLayerBlend (pad, layer, raw);
}

Weights shares (const Weights& raw, const std::vector<KitManager::PadMic>& mics)
{
    Weights result {};
    float total = 0.0f;
    for (const auto& mic : mics)
        if (juce::isPositiveAndBelow (mic.slot, params::maxMicSlots))
            total += raw[static_cast<size_t> (mic.slot)];
    if (total <= 0.0f)
        return result;
    for (const auto& mic : mics)
        if (juce::isPositiveAndBelow (mic.slot, params::maxMicSlots))
            result[static_cast<size_t> (mic.slot)] = raw[static_cast<size_t> (mic.slot)] / total;
    return result;
}

void applyLibraryDefaults (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad,
                           const library::LibraryDefinition& library, const juce::StringArray& micIds)
{
    Weights raw {};
    float total = 0.0f;
    for (const auto& id : micIds)
        if (const auto slot = kit.getMicSlot (library.id, id); juce::isPositiveAndBelow (slot, params::maxMicSlots))
            if (const auto* definition = library.findMic (id))
            {
                raw[static_cast<size_t> (slot)] = definition->defaultWeight;
                total += definition->defaultWeight;
            }
    if (total > 0.0f)
        setPadWeights (parameters, pad, raw);
    kit.setPadProperty (pad, kitIds::alignment, library.defaultAlignmentMode);
    kit.setPadProperty (pad, kitIds::blendLaw, "library");
}
} // namespace drumblend::state::blend
