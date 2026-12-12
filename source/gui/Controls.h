#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Controls shared by every view: one value control for faders, knobs and bars with the interactions of GUI-22 and
// accessibility (GUI-06), bound either to an automatable parameter or to anything else (kit state, blend shares).
namespace drumblend
{
// Implemented by the editor: extra context-menu items for a control bound to an automatable parameter (MIDI learn,
// ENG-23). Controls find it among their parents.
class ControlMenuHost
{
public:
    virtual ~ControlMenuHost() = default;
    virtual void addParameterMenuItems (juce::PopupMenu& menu, int parameterIndex) = 0;
};

class ValueSource
{
public:
    virtual ~ValueSource() = default;
    virtual juce::String getName() const = 0;
    virtual float get() const = 0;      // in the source's own units (dB, ms, %)
    virtual void set (float value) = 0; // inside beginGesture / endGesture
    virtual void beginGesture() {}
    virtual void endGesture() {}
    virtual juce::NormalisableRange<float> getRange() const = 0;
    virtual float getDefault() const = 0;
    virtual juce::String toText (float value) const = 0;
    virtual float fromText (const juce::String& text) const { return text.getFloatValue(); }
    virtual float getWheelStep() const { return 0.0f; }  // in units; 0 = 1 % of the travel per notch
    virtual bool isBipolar() const { return false; }     // filled from the centre (pan)
    virtual int getParameterIndex() const { return -1; } // automatable parameter behind it, -1 = none

    std::function<void()> onChange; // the value changed from outside (automation, other views)
};

// An automatable parameter (through juce::ParameterAttachment: gestures and host notification).
class ParameterSource final : public ValueSource
{
public:
    ParameterSource (juce::RangedAudioParameter& parameter, float wheelStep = 0.0f, bool bipolar = false);

    juce::String getName() const override { return parameter.getName (64); }
    float get() const override { return value; }
    void set (float v) override { attachment.setValueAsPartOfGesture (v); }
    void beginGesture() override { attachment.beginGesture(); }
    void endGesture() override { attachment.endGesture(); }
    juce::NormalisableRange<float> getRange() const override { return parameter.getNormalisableRange(); }
    float getDefault() const override { return parameter.convertFrom0to1 (parameter.getDefaultValue()); }
    juce::String toText (float v) const override
    {
        // The parameter's own text plus its unit (as hosts show it).
        const auto text = parameter.getText (parameter.convertTo0to1 (v), 16);
        const auto unit = parameter.getLabel();
        return unit.isEmpty() || text.endsWith (unit) || text == "-inf" || text == "Off" ? text : text + " " + unit;
    }
    float fromText (const juce::String& text) const override
    {
        return parameter.convertFrom0to1 (parameter.getValueForText (text.upToFirstOccurrenceOf (" ", false, false)));
    }
    float getWheelStep() const override { return wheelStep; }
    bool isBipolar() const override { return bipolar; }
    int getParameterIndex() const override { return parameter.getParameterIndex(); }

private:
    juce::RangedAudioParameter& parameter;
    float value = 0.0f;
    float wheelStep;
    bool bipolar;
    juce::ParameterAttachment attachment;
};

// Anything else, through functions (kit state, Linked-mode shares, ...).
class FunctionSource final : public ValueSource
{
public:
    struct Spec
    {
        juce::String name;
        juce::NormalisableRange<float> range { 0.0f, 1.0f };
        float defaultValue = 0.0f;
        std::function<float()> get;
        std::function<void (float)> set;
        std::function<juce::String (float)> toText;
        std::function<float (const juce::String&)> fromText;
        std::function<void()> begin, end;
        float wheelStep = 0.0f;
        bool bipolar = false;
        int parameterIndex = -1; // automatable parameter behind this control (MIDI learn, ENG-23)
    };
    explicit FunctionSource (Spec s)
        : spec (std::move (s))
    {
    }

    juce::String getName() const override { return spec.name; }
    float get() const override { return spec.get != nullptr ? spec.get() : spec.defaultValue; }
    void set (float v) override
    {
        if (spec.set != nullptr)
            spec.set (v);
    }
    void beginGesture() override
    {
        if (spec.begin != nullptr)
            spec.begin();
    }
    void endGesture() override
    {
        if (spec.end != nullptr)
            spec.end();
    }
    juce::NormalisableRange<float> getRange() const override { return spec.range; }
    float getDefault() const override { return spec.defaultValue; }
    juce::String toText (float v) const override
    {
        return spec.toText != nullptr ? spec.toText (v) : juce::String (v, 1);
    }
    float fromText (const juce::String& text) const override
    {
        return spec.fromText != nullptr ? spec.fromText (text) : text.getFloatValue();
    }
    float getWheelStep() const override { return spec.wheelStep; }
    bool isBipolar() const override { return spec.bipolar; }
    int getParameterIndex() const override { return spec.parameterIndex; }

private:
    Spec spec;
};

class ValueControl final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Style
    {
        fader, // vertical console fader, value below
        knob,  // rotary, label above, value below
        bar,   // horizontal bar with the value inside; click jumps to the position
        mini   // small vertical bar (mixer mic rack)
    };

    explicit ValueControl (Style style, std::unique_ptr<ValueSource> source = nullptr);
    ~ValueControl() override;

    void setSource (std::unique_ptr<ValueSource> source);
    ValueSource* getSource() const noexcept { return source.get(); }
    void setLabel (const juce::String& text);
    void setColour (juce::Colour colour);
    void setShowValue (bool show);
    // Re-reads the value (sources without change notifications call this when their data may have changed).
    void refresh();

    std::function<void()> onEdited; // after every user edit

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // Used by the accessibility handler and tests.
    float getValue() const { return value; }
    void setValueFromUser (float newValue); // one complete gesture

private:
    juce::Rectangle<float> trackArea() const;
    float positionFromMouse (juce::Point<float> p) const;
    void applyNormalised (float normalised);
    void resetToDefault();
    void showTextEntry();
    void showMenu();

    Style style;
    std::unique_ptr<ValueSource> source;
    juce::String label;
    juce::Colour colour;
    bool showValue = true;
    float value = 0.0f;
    float dragNormalised = 0.0f;
    juce::Point<float> lastDrag;
    bool dragging = false;
    std::unique_ptr<juce::TextEditor> textEntry;
};

// A toggle bound to a bool parameter (Mute, Solo, ...). onAltClick: Alt/Option-click action (exclusive solo, MXR-08).
class ParameterToggle final : public juce::TextButton
{
public:
    ParameterToggle (const juce::String& text, juce::Colour onColour);
    void bind (juce::RangedAudioParameter* parameter); // nullptr = unbound (disabled)
    std::function<void()> onAltClick;

    void clicked (const juce::ModifierKeys& modifiers) override;
    void mouseDown (const juce::MouseEvent&) override; // right-click: MIDI learn menu

private:
    std::unique_ptr<juce::ButtonParameterAttachment> attachment;
    juce::RangedAudioParameter* bound = nullptr;
};

// A combo box over a fixed list of choices whose value lives elsewhere (kit state): refresh() re-reads it.
class ChoiceBox final : public juce::ComboBox
{
public:
    ChoiceBox (const juce::String& title, const juce::StringArray& items, std::function<int()> getIndex,
               std::function<void (int)> setIndex);
    void refresh();

private:
    std::function<int()> getIndex;
    std::function<void (int)> setIndex;
};

// Small caption text in the secondary colour.
void styleCaption (juce::Label& label, float size = 11.0f, juce::Justification j = juce::Justification::centredLeft);
} // namespace drumblend
