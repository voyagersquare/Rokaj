#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace rokaj::io
{

enum class FavoriteKind : int
{
    Sample = 0,
    VstEffect = 1,
    VstInstrument = 2,
    BuiltInFx = 3,
    SampleFolder = 4,
    BuiltInInstrument = 5
};

struct FavoriteItem
{
    FavoriteKind kind = FavoriteKind::Sample;
    juce::String id;            // Full file path for Sample, PluginDescription identifierString for VST, integer string for BuiltInFx
    juce::String name;          // Display name
    juce::String manufacturer;  // Optional manufacturer or parent folder
};

class FavoritesManager
{
public:
    FavoritesManager();

    void loadFromDisk();
    void saveToDisk() const;

    [[nodiscard]] bool isFavorite(FavoriteKind kind, const juce::String& id) const;
    void addFavorite(const FavoriteItem& item);
    void removeFavorite(FavoriteKind kind, const juce::String& id);
    void toggleFavorite(const FavoriteItem& item);

    [[nodiscard]] const std::vector<FavoriteItem>& getItems() const noexcept { return items_; }
    [[nodiscard]] static juce::File getAppDataDirectory();
    [[nodiscard]] static juce::File getUserDocumentsDirectory();
    [[nodiscard]] static juce::File getProjectsDirectory();
    [[nodiscard]] static juce::File getExportsDirectory();

private:
    [[nodiscard]] static juce::File getFavoritesFile();

    std::vector<FavoriteItem> items_;
};

} // namespace rokaj::io
