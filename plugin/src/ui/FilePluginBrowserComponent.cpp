#include "FilePluginBrowserComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <array>

namespace rokaj::ui
{

FilePluginBrowserComponent::FilePluginBrowserComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    currentDirectory_ = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (!currentDirectory_.isDirectory())
        currentDirectory_ = juce::File::getSpecialLocation(juce::File::userHomeDirectory);

    // Top 3 tabs: Samples | VST / FX | Favs
    favsTabBtn_.setButtonText(juce::String::fromUTF8("\xe2\x98\x85 Favs"));
    for (auto* btn : { &samplesTabBtn_, &pluginsTabBtn_, &favsTabBtn_ })
    {
        btn->setClickingTogglesState(false);
        addAndMakeVisible(*btn);
    }
    samplesTabBtn_.onClick = [this] { setActiveTab(BrowserTab::Samples); };
    pluginsTabBtn_.onClick = [this] { setActiveTab(BrowserTab::Plugins); };
    favsTabBtn_.onClick = [this] { setActiveTab(BrowserTab::Favorites); };

    // Live search bar
    searchBox_.setTextToShowWhenEmpty("Search samples, VST3, FX...", colours::textMuted.withAlpha(0.65f));
    searchBox_.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0f141a));
    searchBox_.setColour(juce::TextEditor::outlineColourId, colours::border);
    searchBox_.setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
    searchBox_.setColour(juce::TextEditor::textColourId, colours::textPrimary);
    searchBox_.setFont(juce::Font(juce::FontOptions(11.5f)));
    searchBox_.onTextChange = [this] { rebuildEntries(); };
    addAndMakeVisible(searchBox_);

    clearSearchBtn_.setTooltip("Clear search");
    clearSearchBtn_.onClick = [this] {
        searchBox_.clear();
        rebuildEntries();
    };
    addAndMakeVisible(clearSearchBtn_);

    // Samples toolbar
    upDirBtn_.setTooltip("Parent folder");
    upDirBtn_.onClick = [this] {
        const auto parent = currentDirectory_.getParentDirectory();
        if (parent.isDirectory() && parent != currentDirectory_)
            navigateToDirectory(parent);
    };
    folderBtn_.setTooltip("Browse sample folder or quick jump");
    folderBtn_.onClick = [this] { showFolderMenu(); };
    pathLabel_.setFont(juce::Font(juce::FontOptions(10.0f)));
    pathLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    pathLabel_.setMinimumHorizontalScale(0.75f);
    addAndMakeVisible(upDirBtn_);
    addAndMakeVisible(folderBtn_);
    addAndMakeVisible(pathLabel_);

    // Plugins toolbar
    for (auto* btn : { &filterAllBtn_, &filterFxBtn_, &filterInstBtn_, &scanBtn_, &addScanDirBtn_ })
        addChildComponent(*btn);

    filterAllBtn_.onClick = [this] { setPluginFilter(PluginFilter::All); };
    filterFxBtn_.onClick = [this] { setPluginFilter(PluginFilter::Effects); };
    filterInstBtn_.onClick = [this] { setPluginFilter(PluginFilter::Instruments); };

    scanBtn_.setTooltip("Scan installed Windows VST3 effects & instruments");
    scanBtn_.onClick = [this] {
        auto& host = processor_.getPluginHost();
        if (host.isScanning())
        {
            host.stopScan();
            scanBtn_.setButtonText("Scan");
            rebuildEntries();
        }
        else
        {
            scanBtn_.setButtonText("Stop");
            host.startScan();
            rebuildEntries();
        }
    };

    addScanDirBtn_.setTooltip("Scan a custom VST3 folder");
    addScanDirBtn_.onClick = [this] { openCustomPluginFolderScan(); };

    statusLabel_.setFont(juce::Font(juce::FontOptions(10.0f)));
    statusLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    addChildComponent(statusLabel_);

    // ListBox
    listBox_.setModel(this);
    listBox_.setRowHeight(22);
    listBox_.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff10151c));
    listBox_.setColour(juce::ListBox::outlineColourId, colours::border.withAlpha(0.7f));
    listBox_.setOutlineThickness(1);
    listBox_.setMultipleSelectionEnabled(false);
    addAndMakeVisible(listBox_);

    processor_.getPluginHost().onPluginListChanged = [this] {
        scanBtn_.setButtonText(processor_.getPluginHost().isScanning() ? "Stop" : "Scan");
        rebuildEntries();
    };

    setPluginFilter(PluginFilter::All);
    setActiveTab(BrowserTab::Samples);
}

FilePluginBrowserComponent::~FilePluginBrowserComponent()
{
    processor_.getPluginHost().onPluginListChanged = nullptr;
    listBox_.setModel(nullptr);
}

void FilePluginBrowserComponent::refreshList()
{
    rebuildEntries();
}

void FilePluginBrowserComponent::setActiveTab(BrowserTab tab)
{
    activeTab_ = tab;

    auto styleTab = [](juce::TextButton& b, bool active) {
        b.setToggleState(active, juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId, active ? colours::accentBright : juce::Colour(0xff252d38));
        b.setColour(juce::TextButton::buttonOnColourId, colours::accentBright);
    };

    styleTab(samplesTabBtn_, tab == BrowserTab::Samples);
    styleTab(pluginsTabBtn_, tab == BrowserTab::Plugins);
    styleTab(favsTabBtn_, tab == BrowserTab::Favorites);

    const bool isSamples = (tab == BrowserTab::Samples);
    const bool isPlugins = (tab == BrowserTab::Plugins);

    upDirBtn_.setVisible(isSamples);
    folderBtn_.setVisible(isSamples);
    pathLabel_.setVisible(isSamples);

    filterAllBtn_.setVisible(isPlugins);
    filterFxBtn_.setVisible(isPlugins);
    filterInstBtn_.setVisible(isPlugins);
    scanBtn_.setVisible(isPlugins);
    addScanDirBtn_.setVisible(isPlugins);
    statusLabel_.setVisible(isPlugins || tab == BrowserTab::Favorites);

    resized();
    rebuildEntries();
}

void FilePluginBrowserComponent::setPluginFilter(PluginFilter filter)
{
    pluginFilter_ = filter;

    auto stylePill = [](juce::TextButton& b, bool active) {
        b.setToggleState(active, juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId, active ? colours::accentCyan : juce::Colour(0xff2a3340));
        b.setColour(juce::TextButton::buttonOnColourId, colours::accentCyan);
    };

    stylePill(filterAllBtn_, filter == PluginFilter::All);
    stylePill(filterFxBtn_, filter == PluginFilter::Effects);
    stylePill(filterInstBtn_, filter == PluginFilter::Instruments);

    if (activeTab_ == BrowserTab::Plugins)
        rebuildEntries();
}

bool FilePluginBrowserComponent::isSupportedAudioFile(const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".mp3" || ext == ".flac"
        || ext == ".aif" || ext == ".aiff" || ext == ".ogg"
        || ext == ".wma" || ext == ".m4a";
}

rokaj::io::FavoriteKind FilePluginBrowserComponent::toFavoriteKind(EntryKind kind) noexcept
{
    switch (kind)
    {
        case EntryKind::Sample:        return rokaj::io::FavoriteKind::Sample;
        case EntryKind::BuiltInFx:     return rokaj::io::FavoriteKind::BuiltInFx;
        case EntryKind::VstEffect:     return rokaj::io::FavoriteKind::VstEffect;
        case EntryKind::VstInstrument: return rokaj::io::FavoriteKind::VstInstrument;
        case EntryKind::Directory:     return rokaj::io::FavoriteKind::Sample;
    }
    return rokaj::io::FavoriteKind::Sample;
}

void FilePluginBrowserComponent::navigateToDirectory(const juce::File& dir)
{
    if (dir.isDirectory())
    {
        currentDirectory_ = dir;
        rebuildEntries();
    }
}

void FilePluginBrowserComponent::rebuildEntries()
{
    entries_.clear();
    const juce::String query = searchBox_.getText().trim().toLowerCase();
    const auto& favs = processor_.getFavorites();

    if (activeTab_ == BrowserTab::Samples)
    {
        pathLabel_.setText(currentDirectory_.getFullPathName(), juce::dontSendNotification);

        if (query.isEmpty())
        {
            juce::Array<juce::File> dirs;
            currentDirectory_.findChildFiles(dirs, juce::File::findDirectories, false);
            dirs.sort();
            for (const auto& d : dirs)
            {
                if (d.getFileName().startsWithChar('.'))
                    continue;
                entries_.push_back(BrowserEntry {
                    .kind = EntryKind::Directory,
                    .id = d.getFullPathName(),
                    .displayName = d.getFileName(),
                    .subtitle = "DIR",
                    .isFavorite = false
                });
            }

            juce::Array<juce::File> files;
            currentDirectory_.findChildFiles(files, juce::File::findFiles, false);
            files.sort();
            for (const auto& f : files)
            {
                if (!isSupportedAudioFile(f))
                    continue;
                const auto full = f.getFullPathName();
                entries_.push_back(BrowserEntry {
                    .kind = EntryKind::Sample,
                    .id = full,
                    .displayName = f.getFileNameWithoutExtension(),
                    .subtitle = f.getFileExtension().trimCharactersAtStart(".").toUpperCase(),
                    .isFavorite = favs.isFavorite(rokaj::io::FavoriteKind::Sample, full)
                });
            }
        }
        else
        {
            // Recursive search inside current directory (capped for UI responsiveness)
            constexpr int kMaxSearchResults = 400;
            int found = 0;
            for (const auto& iter : juce::RangedDirectoryIterator(currentDirectory_, true, "*", juce::File::findFiles))
            {
                const auto f = iter.getFile();
                if (!isSupportedAudioFile(f))
                    continue;
                if (f.getFileName().toLowerCase().contains(query))
                {
                    const auto full = f.getFullPathName();
                    entries_.push_back(BrowserEntry {
                        .kind = EntryKind::Sample,
                        .id = full,
                        .displayName = f.getFileNameWithoutExtension(),
                        .subtitle = f.getFileExtension().trimCharactersAtStart(".").toUpperCase(),
                        .isFavorite = favs.isFavorite(rokaj::io::FavoriteKind::Sample, full)
                    });
                    if (++found >= kMaxSearchResults)
                        break;
                }
            }
            std::sort(entries_.begin(), entries_.end(), [](const BrowserEntry& a, const BrowserEntry& b) {
                return a.displayName.compareIgnoreCase(b.displayName) < 0;
            });
        }
    }
    else if (activeTab_ == BrowserTab::Plugins)
    {
        auto& host = processor_.getPluginHost();

        // 1. Always show built-in Rokaj drag-and-drop FX when All or Effects filter is active
        if (pluginFilter_ == PluginFilter::All || pluginFilter_ == PluginFilter::Effects)
        {
            constexpr std::array<rokaj::dsp::BuiltInFxType, 6> kBuiltIns {
                rokaj::dsp::BuiltInFxType::Chorus,
                rokaj::dsp::BuiltInFxType::Flanger,
                rokaj::dsp::BuiltInFxType::TapeDrive,
                rokaj::dsp::BuiltInFxType::StereoDelay,
                rokaj::dsp::BuiltInFxType::RoomReverb,
                rokaj::dsp::BuiltInFxType::AutoPan
            };

            for (const auto type : kBuiltIns)
            {
                const juce::String name(std::string(rokaj::dsp::getBuiltInFxName(type)));
                if (query.isNotEmpty() && !name.toLowerCase().contains(query) && !juce::String("rokaj built-in fx").contains(query))
                    continue;

                const juce::String id = juce::String(static_cast<int>(type));
                entries_.push_back(BrowserEntry {
                    .kind = EntryKind::BuiltInFx,
                    .id = id,
                    .displayName = name,
                    .subtitle = "Rokaj",
                    .isFavorite = favs.isFavorite(rokaj::io::FavoriteKind::BuiltInFx, id)
                });
            }
        }

        // 2. Discovered Windows VST3 Effects & Instruments
        auto plugins = host.getKnownPlugins();
        std::sort(plugins.begin(), plugins.end(), [](const juce::PluginDescription& a, const juce::PluginDescription& b) {
            return a.name.compareIgnoreCase(b.name) < 0;
        });

        for (const auto& desc : plugins)
        {
            if (pluginFilter_ == PluginFilter::Effects && desc.isInstrument)
                continue;
            if (pluginFilter_ == PluginFilter::Instruments && !desc.isInstrument)
                continue;

            if (query.isNotEmpty()
                && !desc.name.toLowerCase().contains(query)
                && !desc.manufacturerName.toLowerCase().contains(query)
                && !desc.category.toLowerCase().contains(query))
                continue;

            const auto kind = desc.isInstrument ? EntryKind::VstInstrument : EntryKind::VstEffect;
            const auto id = desc.createIdentifierString();
            entries_.push_back(BrowserEntry {
                .kind = kind,
                .id = id,
                .displayName = desc.name,
                .subtitle = desc.manufacturerName,
                .isFavorite = favs.isFavorite(toFavoriteKind(kind), id)
            });
        }

        const auto scanTxt = host.getScanStatusText();
        if (host.isScanning())
            statusLabel_.setText(scanTxt, juce::dontSendNotification);
        else if (scanTxt.isNotEmpty())
            statusLabel_.setText(scanTxt, juce::dontSendNotification);
        else
            statusLabel_.setText("6 Built-In · " + juce::String(plugins.size()) + " VST3 (click Scan)", juce::dontSendNotification);
    }
    else // BrowserTab::Favorites
    {
        for (const auto& item : favs.getItems())
        {
            if (query.isNotEmpty()
                && !item.name.toLowerCase().contains(query)
                && !item.manufacturer.toLowerCase().contains(query))
                continue;

            EntryKind kind = EntryKind::Sample;
            switch (item.kind)
            {
                case rokaj::io::FavoriteKind::Sample:        kind = EntryKind::Sample; break;
                case rokaj::io::FavoriteKind::BuiltInFx:     kind = EntryKind::BuiltInFx; break;
                case rokaj::io::FavoriteKind::VstEffect:     kind = EntryKind::VstEffect; break;
                case rokaj::io::FavoriteKind::VstInstrument: kind = EntryKind::VstInstrument; break;
            }

            entries_.push_back(BrowserEntry {
                .kind = kind,
                .id = item.id,
                .displayName = item.name,
                .subtitle = item.manufacturer,
                .isFavorite = true
            });
        }
        statusLabel_.setText(
            entries_.empty()
                ? "Right-click any Sample or VST/FX to add"
                : (juce::String(static_cast<int>(entries_.size())) + " favorites (drag to pad or FX slot)"),
            juce::dontSendNotification);
    }

    listBox_.updateContent();
    listBox_.repaint();
}

int FilePluginBrowserComponent::getNumRows()
{
    return static_cast<int>(entries_.size());
}

void FilePluginBrowserComponent::paintListBoxItem(
    int rowNumber,
    juce::Graphics& g,
    int width,
    int height,
    bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(entries_.size()))
        return;

    const auto& entry = entries_[static_cast<std::size_t>(rowNumber)];

    if (rowIsSelected)
        g.setColour(colours::accent.withAlpha(0.26f));
    else if ((rowNumber % 2) == 1)
        g.setColour(juce::Colours::white.withAlpha(0.03f));
    else
        g.setColour(juce::Colours::transparentBlack);

    g.fillRect(0, 0, width, height);

    if (rowIsSelected)
    {
        g.setColour(colours::accentBright);
        g.fillRect(0, 1, 2, height - 2);
    }

    // Badge tag
    juce::String tag;
    juce::Colour tagCol = colours::textMuted;
    switch (entry.kind)
    {
        case EntryKind::Directory:
            tag = "DIR";
            tagCol = colours::accentAmber;
            break;
        case EntryKind::Sample:
            tag = entry.subtitle.isNotEmpty() ? entry.subtitle.substring(0, 4) : "WAV";
            tagCol = colours::accentGreen;
            break;
        case EntryKind::BuiltInFx:
            tag = "FX";
            tagCol = colours::accentCyan;
            break;
        case EntryKind::VstEffect:
            tag = "VST3";
            tagCol = colours::accentBright;
            break;
        case EntryKind::VstInstrument:
            tag = "VSTi";
            tagCol = juce::Colour(0xffc084fc);
            break;
    }

    const juce::Rectangle<float> badgeRect(5.0f, 3.0f, 32.0f, static_cast<float>(height - 6));
    g.setColour(tagCol.withAlpha(0.20f));
    g.fillRoundedRectangle(badgeRect, 3.0f);
    g.setColour(tagCol);
    g.drawRoundedRectangle(badgeRect, 3.0f, 0.8f);
    g.setFont(juce::Font(juce::FontOptions(8.5f, juce::Font::bold)));
    g.drawText(tag, badgeRect, juce::Justification::centred, false);

    int rightMargin = 6;
    if (entry.isFavorite)
    {
        g.setColour(colours::accentBright);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText(juce::String::fromUTF8("\xe2\x98\x85"), width - 18, 0, 15, height, juce::Justification::centred);
        rightMargin = 20;
    }

    g.setColour(rowIsSelected ? juce::Colours::white : colours::textPrimary);
    g.setFont(juce::Font(juce::FontOptions(11.0f, entry.kind == EntryKind::Directory ? juce::Font::bold : juce::Font::plain)));
    g.drawText(entry.displayName, 42, 0, std::max(10, width - 42 - rightMargin), height, juce::Justification::centredLeft, true);
}

void FilePluginBrowserComponent::listBoxItemClicked(int row, const juce::MouseEvent& event)
{
    if (row < 0 || row >= static_cast<int>(entries_.size()))
        return;

    const auto& entry = entries_[static_cast<std::size_t>(row)];

    if (event.mods.isPopupMenu())
    {
        showEntryContextMenu(entry);
        return;
    }

    if (entry.kind == EntryKind::Sample)
    {
        (void) processor_.previewAudioFile(juce::File(entry.id));
    }
}

void FilePluginBrowserComponent::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= static_cast<int>(entries_.size()))
        return;

    const auto entry = entries_[static_cast<std::size_t>(row)];
    const std::size_t pad = processor_.getSelectedPad();

    switch (entry.kind)
    {
        case EntryKind::Directory:
            navigateToDirectory(juce::File(entry.id));
            break;

        case EntryKind::Sample:
            if (processor_.loadAudioFileToPad(pad, juce::File(entry.id)))
            {
                if (onDataChanged)
                    onDataChanged();
            }
            break;

        case EntryKind::BuiltInFx:
        case EntryKind::VstEffect:
        {
            const int slot = processor_.getPluginHost().findFirstEmptyFxSlot(pad);
            if (slot >= 0)
                insertEntryToPadFxSlot(entry, pad, static_cast<std::size_t>(slot));
            break;
        }

        case EntryKind::VstInstrument:
            loadVstInstrumentEntry(entry, pad);
            break;
    }
}

juce::var FilePluginBrowserComponent::getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe)
{
    if (rowsToDescribe.isEmpty())
        return {};

    const int row = rowsToDescribe[0];
    if (row < 0 || row >= static_cast<int>(entries_.size()))
        return {};

    const auto& entry = entries_[static_cast<std::size_t>(row)];
    switch (entry.kind)
    {
        case EntryKind::Directory:     return {};
        case EntryKind::Sample:        return juce::String(drag::kSamplePrefix) + entry.id;
        case EntryKind::BuiltInFx:     return juce::String(drag::kBuiltInFxPrefix) + entry.id;
        case EntryKind::VstEffect:     return juce::String(drag::kVstFxPrefix) + entry.id;
        case EntryKind::VstInstrument: return juce::String(drag::kVstInstPrefix) + entry.id;
    }
    return {};
}

void FilePluginBrowserComponent::insertEntryToPadFxSlot(const BrowserEntry& entry, std::size_t padIndex, std::size_t slotIndex)
{
    auto& host = processor_.getPluginHost();
    if (entry.kind == EntryKind::BuiltInFx)
    {
        const auto fxType = static_cast<rokaj::dsp::BuiltInFxType>(entry.id.getIntValue());
        host.loadBuiltInFxToSlot(padIndex, slotIndex, fxType, 0.6f);
        if (onDataChanged)
            onDataChanged();
    }
    else if (entry.kind == EntryKind::VstEffect)
    {
        if (const auto desc = host.findPluginByIdentifier(entry.id))
        {
            juce::String err;
            if (host.loadVst3FxToSlot(padIndex, slotIndex, *desc, err))
            {
                if (onDataChanged)
                    onDataChanged();
            }
            else if (err.isNotEmpty())
            {
                statusLabel_.setText("Load err: " + err, juce::dontSendNotification);
            }
        }
    }
}

void FilePluginBrowserComponent::loadVstInstrumentEntry(const BrowserEntry& entry, std::size_t padIndex)
{
    auto& host = processor_.getPluginHost();
    if (const auto desc = host.findPluginByIdentifier(entry.id))
    {
        juce::String err;
        if (host.loadVst3InstrumentToPad(padIndex, *desc, err))
        {
            if (onDataChanged)
                onDataChanged();
        }
        else if (err.isNotEmpty())
        {
            statusLabel_.setText("Load err: " + err, juce::dontSendNotification);
        }
    }
}

void FilePluginBrowserComponent::showEntryContextMenu(const BrowserEntry& entry)
{
    juce::PopupMenu menu;
    const std::size_t pad = processor_.getSelectedPad();

    if (entry.kind == EntryKind::Directory)
    {
        menu.addItem(1, "Open Folder");
        menu.showMenuAsync(juce::PopupMenu::Options {}, [this, entry](int choice) {
            if (choice == 1)
                navigateToDirectory(juce::File(entry.id));
        });
        return;
    }

    const auto favKind = toFavoriteKind(entry.kind);
    const bool alreadyFav = processor_.getFavorites().isFavorite(favKind, entry.id);

    menu.addItem(10, alreadyFav ? "Remove from Favorites" : juce::String::fromUTF8("\xe2\x98\x85 Add to Favorites"));
    menu.addSeparator();

    if (entry.kind == EntryKind::Sample)
    {
        menu.addItem(20, "Preview Sample");
        menu.addItem(21, "Load to Selected Pad");
    }
    else if (entry.kind == EntryKind::BuiltInFx || entry.kind == EntryKind::VstEffect)
    {
        for (int s = 0; s < static_cast<int>(rokaj::dsp::kFxSlotsPerPad); ++s)
            menu.addItem(30 + s, "Insert in Pad FX Slot " + juce::String(s + 1));
    }
    else if (entry.kind == EntryKind::VstInstrument)
    {
        menu.addItem(40, "Load VST3 Instrument to Selected Pad");
    }

    menu.showMenuAsync(juce::PopupMenu::Options {}, [this, entry, favKind, pad](int choice) {
        if (choice == 10)
        {
            processor_.getFavorites().toggleFavorite(rokaj::io::FavoriteItem {
                .kind = favKind,
                .id = entry.id,
                .name = entry.displayName,
                .manufacturer = entry.subtitle
            });
            rebuildEntries();
            return;
        }
        if (choice == 20)
        {
            (void) processor_.previewAudioFile(juce::File(entry.id));
            return;
        }
        if (choice == 21)
        {
            if (processor_.loadAudioFileToPad(pad, juce::File(entry.id)) && onDataChanged)
                onDataChanged();
            return;
        }
        if (choice >= 30 && choice < 30 + static_cast<int>(rokaj::dsp::kFxSlotsPerPad))
        {
            insertEntryToPadFxSlot(entry, pad, static_cast<std::size_t>(choice - 30));
            return;
        }
        if (choice == 40)
        {
            loadVstInstrumentEntry(entry, pad);
        }
    });
}

void FilePluginBrowserComponent::showFolderMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Choose Folder...");
    menu.addSeparator();
    menu.addItem(2, "Music");
    menu.addItem(3, "Desktop");
    menu.addItem(4, "Documents");
    menu.addItem(5, "Home");

    juce::Array<juce::File> roots;
    juce::File::findFileSystemRoots(roots);
    if (!roots.isEmpty())
    {
        menu.addSeparator();
        for (int i = 0; i < roots.size(); ++i)
            menu.addItem(100 + i, "Drive: " + roots[i].getFullPathName());
    }

    menu.showMenuAsync(juce::PopupMenu::Options {}.withTargetComponent(&folderBtn_), [this, roots](int choice) {
        if (choice == 1)
        {
            fileChooser_ = std::make_unique<juce::FileChooser>("Choose Sample Folder", currentDirectory_);
            fileChooser_->launchAsync(
                juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [this](const juce::FileChooser& chooser) {
                    const auto dir = chooser.getResult();
                    if (dir.isDirectory())
                        navigateToDirectory(dir);
                });
        }
        else if (choice == 2) navigateToDirectory(juce::File::getSpecialLocation(juce::File::userMusicDirectory));
        else if (choice == 3) navigateToDirectory(juce::File::getSpecialLocation(juce::File::userDesktopDirectory));
        else if (choice == 4) navigateToDirectory(juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
        else if (choice == 5) navigateToDirectory(juce::File::getSpecialLocation(juce::File::userHomeDirectory));
        else if (choice >= 100 && choice - 100 < roots.size())
            navigateToDirectory(roots[choice - 100]);
    });
}

void FilePluginBrowserComponent::openCustomPluginFolderScan()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Scan Custom VST3 Folder...");
    menu.addSeparator();
    menu.addItem(2, "Clear Plugin Cache & Rescan All");

    menu.showMenuAsync(juce::PopupMenu::Options {}.withTargetComponent(&addScanDirBtn_), [this](int choice) {
        if (choice == 1)
        {
            fileChooser_ = std::make_unique<juce::FileChooser>(
                "Select Custom VST3 Plugin Folder",
                juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory));

            fileChooser_->launchAsync(
                juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [this](const juce::FileChooser& chooser) {
                    const auto dir = chooser.getResult();
                    if (dir.isDirectory())
                    {
                        juce::FileSearchPath customOnly;
                        customOnly.add(dir);
                        scanBtn_.setButtonText("Stop");
                        processor_.getPluginHost().startScan(customOnly, false);
                        rebuildEntries();
                    }
                });
        }
        else if (choice == 2)
        {
            scanBtn_.setButtonText("Stop");
            processor_.getPluginHost().startScan({}, true);
            rebuildEntries();
        }
    });
}

void FilePluginBrowserComponent::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff161b23));
    g.fillRoundedRectangle(b, 4.0f);
    g.setColour(colours::border.withAlpha(0.75f));
    g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);
}

void FilePluginBrowserComponent::resized()
{
    auto area = getLocalBounds().reduced(5);

    // Row 1: 3 Browser Tabs
    auto tabRow = area.removeFromTop(22);
    const int tabW = (tabRow.getWidth() - 6) / 3;
    samplesTabBtn_.setBounds(tabRow.removeFromLeft(tabW));
    tabRow.removeFromLeft(3);
    pluginsTabBtn_.setBounds(tabRow.removeFromLeft(tabW));
    tabRow.removeFromLeft(3);
    favsTabBtn_.setBounds(tabRow);

    area.removeFromTop(4);

    // Row 2: Live search bar + Clear button
    auto searchRow = area.removeFromTop(22);
    clearSearchBtn_.setBounds(searchRow.removeFromRight(22));
    searchRow.removeFromRight(3);
    searchBox_.setBounds(searchRow);

    area.removeFromTop(4);

    // Row 3: Contextual toolbar
    if (activeTab_ == BrowserTab::Samples)
    {
        auto bar = area.removeFromTop(20);
        upDirBtn_.setBounds(bar.removeFromLeft(30));
        bar.removeFromLeft(3);
        folderBtn_.setBounds(bar.removeFromLeft(62));
        bar.removeFromLeft(4);
        pathLabel_.setBounds(bar);
        area.removeFromTop(4);
    }
    else if (activeTab_ == BrowserTab::Plugins)
    {
        auto bar = area.removeFromTop(20);
        filterAllBtn_.setBounds(bar.removeFromLeft(32));
        bar.removeFromLeft(2);
        filterFxBtn_.setBounds(bar.removeFromLeft(30));
        bar.removeFromLeft(2);
        filterInstBtn_.setBounds(bar.removeFromLeft(36));
        bar.removeFromLeft(4);
        addScanDirBtn_.setBounds(bar.removeFromRight(36));
        bar.removeFromRight(3);
        scanBtn_.setBounds(bar);

        area.removeFromTop(3);
        statusLabel_.setBounds(area.removeFromTop(15));
        area.removeFromTop(3);
    }
    else // Favorites
    {
        statusLabel_.setBounds(area.removeFromTop(16));
        area.removeFromTop(3);
    }

    // Remaining area: Scrollable ListBox
    listBox_.setBounds(area);
}

} // namespace rokaj::ui
