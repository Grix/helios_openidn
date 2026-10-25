#include "AppsHandler.hpp"


void AppsHandler::init()
{
    if (!std::filesystem::is_directory(appDirectory))
        std::filesystem::create_directory(appDirectory);

    buildAppList();
}

std::vector<App> AppsHandler::getInstalledAppList()
{
	return installedApps;
}

// Find all the installed apps using metadata files on the disk
void AppsHandler::buildAppList()
{
    try
    {
        installedApps.clear();

        for (const auto& fileEntry : std::filesystem::directory_iterator(appDirectory))
        {
            parseMetadata(fileEntry);
        }
    }
    catch (std::exception& ex)
    {
        printf("Warning: Error during reading all app metadata: %s\n", ex.what());
    }
}

// Parse metadata for one app and add to installed app list if valid
void AppsHandler::parseMetadata(const std::filesystem::directory_entry& fileEntry)
{
    if (!fileEntry.is_regular_file())
        return;

    try
    {
        std::string id = fileEntry.path().filename();

        // TODO
    }
    catch (std::exception& ex)
    {
        printf("Warning: Error during reading app %s metadata: %s\n", fileEntry.path().filename().string(), ex.what());
    }
}
