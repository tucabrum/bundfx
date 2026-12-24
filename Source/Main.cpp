#include <juce_gui_basics/juce_gui_basics.h>
#include "UI/MainComponent.h"

class BundFxApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
        openFiles (commandLine);
    }
    void shutdown() override                       { mainWindow = nullptr; }
    void systemRequestedQuit() override            { quit(); }
    // duplo clique num .bundfxpack com o BundFx ja aberto: o Windows abre outra instancia, que manda
    // a linha de comando para esta e fecha
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (mainWindow == nullptr) return;
        if (mainWindow->isMinimised()) mainWindow->setMinimised (false);
        mainWindow->toFront (true);
        openFiles (commandLine);
    }

    void openFiles (const juce::String& commandLine)
    {
        if (mainWindow != nullptr)
            if (auto* main = dynamic_cast<timbre::MainComponent*> (mainWindow->getContentComponent()))
                main->openFromCommandLine (commandLine);
    }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, juce::Colour (0xff121418), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new timbre::MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1260, 700, 3840, 2160);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (BundFxApplication)
