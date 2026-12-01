#include "FavoritesManager.h"

#include <algorithm>

namespace rokaj::io
{

FavoritesManager::FavoritesManager()
{
    loadFromDisk();
}

juce::File FavoritesManager::getAppDataDirectory()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Rokaj");
    if (!dir.exists())
        (void) dir.createDirectory();
    return dir;
}

juce::File FavoritesManager::getUserDocumentsDirectory()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Rokaj");
    if (!dir.exists())
        (void) dir.createDirectory();
    return dir;
}

juce::File FavoritesManager::getProjectsDirectory()
{
    auto dir = getUserDocumentsDirectory().getChildFile("Projects");
    if (!dir.exists())
        (void) dir.createDirectory();
    return dir;
}

juce::File FavoritesManager::getExportsDirectory()
{
    auto dir = getUserDocumentsDirectory().getChildFile("Exports");
    if (!dir.exists())
        (void) dir.createDirectory();
    return dir;
}

juce::File FavoritesManager::getFavoritesFile()
{
    return getAppDataDirectory().getChildFile("favorites.json");
}

void FavoritesManager::loadFromDisk()
{
    items_.clear();
    const auto file = getFavoritesFile();
    if (!file.existsAsFile())
        return;

    const juce::var parsed = juce::JSON::parse(file.loadFileAsString());
    auto* arr = parsed.getArray();
    if (arr == nullptr)
        return;

    for (const auto& entry : *arr)
    {
        auto* obj = entry.getDynamicObject();
        if (obj == nullptr)
            continue;

        FavoriteItem item {};
        item.kind = static_cast<FavoriteKind>(static_cast<int>(obj->getProperty("kind")));
        item.id = obj->getProperty("id").toString();
        item.name = obj->getProperty("name").toString();
        item.manufacturer = obj->getProperty("manufacturer").toString();
        if (item.id.isNotEmpty() && item.name.isNotEmpty())
            items_.push_back(std::move(item));
    }
}

void FavoritesManager::saveToDisk() const
{
    juce::Array<juce::var> arr;
    for (const auto& item : items_)
    {
        auto obj = std::make_unique<juce::DynamicObject>();
        obj->setProperty("kind", static_cast<int>(item.kind));
        obj->setProperty("id", item.id);
        obj->setProperty("name", item.name);
        obj->setProperty("manufacturer", item.manufacturer);
        arr.add(juce::var(obj.release()));
    }

    const auto file = getFavoritesFile();
    (void) file.replaceWithText(juce::JSON::toString(juce::var(arr), true));
}

bool FavoritesManager::isFavorite(FavoriteKind kind, const juce::String& id) const
{
    return std::any_of(items_.begin(), items_.end(), [&](const FavoriteItem& it) {
        return it.kind == kind && it.id == id;
    });
}

void FavoritesManager::addFavorite(const FavoriteItem& item)
{
    if (item.id.isEmpty() || isFavorite(item.kind, item.id))
        return;
    items_.push_back(item);
    saveToDisk();
}

void FavoritesManager::removeFavorite(FavoriteKind kind, const juce::String& id)
{
    const auto before = items_.size();
    items_.erase(
        std::remove_if(items_.begin(), items_.end(), [&](const FavoriteItem& it) {
            return it.kind == kind && it.id == id;
        }),
        items_.end());

    if (items_.size() != before)
        saveToDisk();
}

void FavoritesManager::toggleFavorite(const FavoriteItem& item)
{
    if (isFavorite(item.kind, item.id))
        removeFavorite(item.kind, item.id);
    else
        addFavorite(item);
}

} // namespace rokaj::io
