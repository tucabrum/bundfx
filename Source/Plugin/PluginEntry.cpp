// BundFx como plugin VST3: o mesmo motor (GuitarProcessor) e a mesma tela do app, em modo plugin
// (sem configuracao de audio, gravacao, tocar junto e palco: a DAW cuida disso).
#include "../UI/MainComponent.h"

namespace timbre
{
class BundFxEditor : public juce::AudioProcessorEditor
{
public:
    explicit BundFxEditor (GuitarProcessor& p) : juce::AudioProcessorEditor (p), content (&p)
    {
        addAndMakeVisible (content);
        setResizable (true, true);
        setResizeLimits (1180, 700, 2600, 1600);
        setSize (1320, 820);
    }

    void resized() override { content.setBounds (getLocalBounds()); }

private:
    MainComponent content;
};
} // namespace timbre

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    timbre::GuitarProcessor::editorFactory = [] (timbre::GuitarProcessor& p) -> juce::AudioProcessorEditor*
    {
        return new timbre::BundFxEditor (p);
    };
    return new timbre::GuitarProcessor();
}
