#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace
{

struct ScanJobContext
{
    juce::String pluginPath;
    juce::OwnedArray<juce::PluginDescription> results;
    bool cppException = false;
};

void runVst3ScanCpp(void* rawCtx)
{
    auto* ctx = static_cast<ScanJobContext*>(rawCtx);
    try
    {
        juce::AudioPluginFormatManager mgr;
        juce::addDefaultFormatsToManager(mgr);

        for (int i = 0; i < mgr.getNumFormats(); ++i)
        {
            if (auto* fmt = mgr.getFormat(i))
            {
                if (fmt->fileMightContainThisPluginType(ctx->pluginPath))
                    fmt->findAllTypesForFile(ctx->results, ctx->pluginPath);
            }
        }
    }
    catch (...)
    {
        ctx->cppException = true;
    }
}

bool invokeWithSehGuard(void (*fn)(void*), void* ctx) noexcept
{
#if defined(_MSC_VER)
    __try
    {
        fn(ctx);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
#else
    fn(ctx);
    return true;
#endif
}

class RokajScannerApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "RokajScanner"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise(const juce::String&) override
    {
#if JUCE_WINDOWS
        // Suppress Windows crash dialogs & CRT abort popups if a broken VST3 crashes during probing.
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#if defined(_MSC_VER)
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif

        const auto args = getCommandLineParameterArray();
        if (args.size() < 1)
            std::_Exit(1);

        const juce::File jobFile(args[0].unquoted());
        if (!jobFile.existsAsFile())
            std::_Exit(1);

        juce::StringArray lines;
        jobFile.readLines(lines);
        if (lines.size() < 2)
            std::_Exit(1);

        const juce::String pluginPath = lines[0].trim();
        const juce::File outXmlFile(lines[1].trim());
        if (pluginPath.isEmpty())
            std::_Exit(1);

        ScanJobContext ctx;
        ctx.pluginPath = pluginPath;

        const bool sehOk = invokeWithSehGuard(&runVst3ScanCpp, &ctx);
        if (!sehOk || ctx.cppException)
            std::_Exit(2);

        auto root = std::make_unique<juce::XmlElement>("ROKAJ_SCAN_RESULT");
        for (auto* desc : ctx.results)
        {
            if (desc != nullptr)
            {
                if (auto xml = desc->createXml())
                    root->addChildElement(xml.release());
            }
        }

        const bool written = root->writeTo(outXmlFile);
        // Exit immediately after flushing XML so buggy plugin DllMain teardown cannot hang or crash the scan.
        std::_Exit(written ? 0 : 3);
    }

    void shutdown() override {}
};

} // namespace

START_JUCE_APPLICATION(RokajScannerApplication)
