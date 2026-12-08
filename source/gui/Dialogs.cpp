#include "gui/Dialogs.h"

#include "gui/Strings.h"

namespace drumblend::dialogs
{
void askForText (juce::Component* parent, const juce::String& title, const juce::String& prompt,
                 const juce::StringArray& labels, const juce::StringArray& initial,
                 std::function<void (const juce::StringArray&)> done)
{
    auto* window = new juce::AlertWindow (title, prompt, juce::MessageBoxIconType::NoIcon, parent);
    for (int i = 0; i < labels.size(); ++i)
        window->addTextEditor ("field" + juce::String (i), initial[i], labels[i]);
    window->addButton (strings::ok, 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (strings::cancel, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto count = labels.size();
    window->enterModalState (true,
                             juce::ModalCallbackFunction::create (
                                 [window, count, callback = std::move (done)] (int result)
                                 {
                                     if (result != 1 || callback == nullptr)
                                         return;
                                     juce::StringArray values;
                                     for (int i = 0; i < count; ++i)
                                         values.add (window->getTextEditorContents ("field" + juce::String (i)).trim());
                                     callback (values);
                                 }),
                             true);
}

void confirm (juce::Component* parent, const juce::String& title, const juce::String& message,
              const juce::String& okText, std::function<void()> done)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (title)
                                      .withMessage (message)
                                      .withButton (okText, 1)
                                      .withButton (strings::cancel, 0)
                                      .withAssociatedComponent (parent),
                                  [callback = std::move (done)] (int result)
                                  {
                                      if (result == 1 && callback != nullptr)
                                          callback();
                                  });
}

void askForPresetFile (juce::Component* parent, const juce::String& title, const juce::File& folder,
                       const juce::String& extension, const juce::String& initialName,
                       std::function<void (const juce::File&)> done)
{
    askForText (parent, title, {}, { strings::namePrompt }, { initialName },
                [parent, folder, extension, callback = std::move (done)] (const juce::StringArray& values)
                {
                    const auto name = juce::File::createLegalFileName (values[0]);
                    if (name.isEmpty())
                        return;
                    const auto file = folder.getChildFile (name + extension);
                    if (file.existsAsFile())
                        confirm (parent, strings::replaceTitle, strings::replacePrompt, strings::replace,
                                 [callback, file] { callback (file); });
                    else
                        callback (file);
                });
}
} // namespace drumblend::dialogs
