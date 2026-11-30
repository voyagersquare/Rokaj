#pragma once

#include "../PluginProcessor.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace rokaj::ui
{

namespace drag
{
inline constexpr const char* kSamplePrefix      = "rokaj_sample|";
inline constexpr const char* kBuiltInFxPrefix   = "rokaj_builtinfx|";
inline constexpr const char* kBuiltInInstPrefix = "rokaj_builtininst|";
inline constexpr const char* kVstFxPrefix       = "rokaj_vstfx|";
inline constexpr const char* kVstInstPrefix     = "rokaj_vstinst|";
} // namespace drag

class FilePluginBrowserComponent final : public juce::Component,
                                         private juce::ListBoxModel
{
public:
    explicit FilePluginBrowserComponent(RokajAudioProcessor& processor);
    ~FilePluginBrowserComponent() override;

    std::function<void()> onDataChanged;

    void refreshList();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    enum class BrowserTab
    {
        Samples = 0,
        FavoriteSamples = 1,
        Plugins = 2,
        FavoritePlugins = 3
    };

    enum class PluginFilter
    {
        All = 0,
        Effects = 1,
        Instruments = 2
    };

    enum class EntryKind
    {
        Directory = 0,
        Sample = 1,
        BuiltInFx = 2,
        BuiltInInstrument = 3,
        VstEffect = 4,
        VstInstrument = 5
    };

    struct BrowserEntry
    {
        EntryKind kind = EntryKind::Sample;
        juce::String id;            // Full path, built-in int string, or VST identifierString
        juce::String displayName;
        juce::String subtitle;      // Extension, manufacturer, or category
        bool isFavorite = false;
    };

    // juce::ListBoxModel
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent& event) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& event) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe) override;

    void setActiveTab(BrowserTab tab);
    void setPluginFilter(PluginFilter filter);
    void rebuildEntries();
    void navigateToDirectory(const juce::File& dir);
    void showFolderMenu();
    void openCustomPluginFolderScan();
    void showEntryContextMenu(const BrowserEntry& entry);
    void insertEntryToPadFxSlot(const BrowserEntry& entry, std::size_t padIndex, std::size_t slotIndex);
    void loadVstInstrumentEntry(const BrowserEntry& entry, std::size_t padIndex);
    static bool isSupportedAudioFile(const juce::File& file);
    static rokaj::io::FavoriteKind toFavoriteKind(EntryKind kind) noexcept;

    RokajAudioProcessor& processor_;
    BrowserTab activeTab_ = BrowserTab::Samples;
    PluginFilter pluginFilter_ = PluginFilter::All;

    juce::File currentDirectory_;
    std::vector<BrowserEntry> entries_;

    // Header tab buttons (4 dedicated containers)
    juce::TextButton samplesTabBtn_    { "Samples" };
    juce::TextButton favSamplesTabBtn_ { "Fav Smpl" };
    juce::TextButton pluginsTabBtn_    { "VST / FX" };
    juce::TextButton favPluginsTabBtn_ { "Fav VST" };

    // Live search bar
    juce::TextEditor searchBox_;
    juce::TextButton clearSearchBtn_ { "X" };

    // Samples toolbar
    juce::TextButton upDirBtn_   { "Up" };
    juce::TextButton folderBtn_  { "Folder..." };
    juce::Label pathLabel_;

    // VST / FX toolbar
    juce::TextButton filterAllBtn_  { "All" };
    juce::TextButton filterFxBtn_   { "FX" };
    juce::TextButton filterInstBtn_ { "Inst" };
    juce::TextButton scanBtn_       { "Scan" };
    juce::TextButton addScanDirBtn_ { "+Dir" };
    juce::Label statusLabel_;

    juce::ListBox listBox_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FilePluginBrowserComponent)
};

} // namespace rokaj::ui
