#pragma once
#include <string>
#include <filesystem>
#include <vector>


typedef struct App
{
	std::string name;
	std::filesystem::path launchScriptPath;
}App;

class AppsHandler
{
public:

	void init();
	std::vector<App> getInstalledAppList();

private:

	void buildAppList();
	void parseMetadata(const std::filesystem::directory_entry& fileEntry);

	std::vector<App> installedApps;

	const std::string appDirectory = "/home/laser/apps/";

};

