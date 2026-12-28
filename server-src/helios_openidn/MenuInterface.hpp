#pragma once

#include <map>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "thirdparty/lcdgfx/src/lcdgfx.h"
#include "lcdgfx_gui.h"
#include "FilePlayer.hpp"
#include "OutputModes.hpp"

#define NUM_MENU_ITEMS_INFORMATION 7
#define NUM_MENU_ITEMS_MAIN 4
#define NUM_MENU_ITEMS_SETTINGS 4
#define NUM_MENU_ITEMS_SETTINGS_WIREDNETWORK 1
#define NUM_MENU_ITEMS_SETTINGS_IPMETHOD 2
#define NUM_MENU_ITEMS_SETTINGS_WIFINETWORK 3
#define NUM_MENU_ITEMS_SETTINGS_DMX 2

#define STRING_INPUT_TYPE_ASCII 1
#define STRING_INPUT_TYPE_IPADDR 2
#define STRING_INPUT_TYPE_NUMBER 3
#define STRING_INPUT_NUM_NUMBER_CHARS 10
#define STRING_INPUT_NUM_NAME_CHARS (26*2+10+11)

enum Menus 
{
	MainMenu,
		FilePlayerMenu,
		AppsMenu,
		SettingsMenu,
			SettingsWiredNetworkMenu,
				SettingsWiredNetworkIpMethod,
					SettingsWiredNetworkIpAddress,
						SettingsWiredNetworkMask,
							SettingsWiredNetworkIpAddressConfirm,
			SettingsWifiNetworkMenu,
				SettingsWifiNetworkIpMethod,
					SettingsWifiNetworkIpAddress,
			SettingsDacName,
			SettingsDmxMenu,
		InformationMenu
};

/// <summary>
/// Handles the menu system: the screen, the state of the menu, and what the up/down/enter/esc buttons do in it.
/// </summary>
class MenuInterface
{
public:

	void InitDisplay(bool flipDisplay);
	void FinishInitialization();
	bool HasDisplay();
	Menus GetCurrentMenu();

	void EnterButtonPressed();
	void EscButtonPressed();
	void UpButtonPressed();
	void DownButtonPressed();

	// Updates to information shown on the screen
	void SetMode(int mode);
	void SetIpAddrEthernet(std::string ipAddrEthernet, int _subnetCidr);
	void SetIpAddrWiFi(std::string ipAddrWifi, int _subnetCidr);
	void SetDeviceName(std::string deviceName);
	void SetFirmwareVersion(std::string _version);
	void SetDmxAddress(int _dmxChannel, int _dmxUniverse);
	void SetWiredIpAddrSetting(std::string _settingsWiredIpAddr);
	void SetCurrentPlayingProgram(std::string currentPlayingProgram);

private:

	typedef DisplaySSD1306_128x64_I2C GraphicsDisplay;
	//typedef NanoEngine<NanoCanvas<32, 32, 1U>, GraphicsDisplay> GraphicsEngine;

	GraphicsDisplay* display = nullptr;
	//GraphicsEngine* graphicsEngine = nullptr;

	std::unique_ptr<LcdGfxMenu> menu;
	Menus currentMenu = Menus::MainMenu;
	std::vector<std::string> filePlayerMenuNames;
	std::vector<std::string> appsMenuNames;
	std::vector<const char*> menuItemsFilePlayerVector;
	std::vector<const char*> menuItemsAppsVector;

	uint8_t canvasData[128 * (64 / 8)];
	NanoCanvas1 canvas;

	int mode = -1;
	std::string ipAddrEthernet = "";
	int ipAddrEthernetSubnetCidr = 0;
	std::string ipAddrWifi = "";
	int ipAddrWifiSubnetCidr = 0;
	int dmxUniverse = 1;
	int dmxChannel = 0;
	char ipAddrEthernetString[32] = "";
	char ipAddrWifiString[32] = "";
	char firmwareVersionString[24] = "";
	char dmxUniverseString[24] = "";
	char dmxChannelString[24] = "";
	std::string deviceName = "";
	std::string firmwareVersion = "";
	std::string currentPlayingProgram = "";
	std::string settingsWiredIpAddr = "";
	int playButtonPresses = 0; // only used when there is no display
	std::mutex threadLock;
	int staticMenuPosition = 0;
	char inputString[24] = "";
	int inputStringType = STRING_INPUT_TYPE_ASCII;
	int inputStringPosition = 0;
	int inputNumber = 0;
	int inputNumberMax = 255;
	int inputNumberMin = 0;

	const char* menuItemsMain[NUM_MENU_ITEMS_MAIN] =
	{
		new char[24] { "File Player" },
		new char[24] { "Apps" },
		new char[24] { "Information" },
		new char[24] { "Settings" }
	};

	const char* menuItemsSettings[NUM_MENU_ITEMS_SETTINGS] =
	{	
		new char[24] { "Wired Network" },
		new char[24] { "WiFi Network" },
		new char[24] { "DAC Name" },
		new char[24] { "DMX" }
	};

	const char* menuItemsSettingsWiredNetwork[NUM_MENU_ITEMS_SETTINGS_WIREDNETWORK] =
	{	
		new char[24] { "IP Address" },
	};

	const char* menuItemsSettingsIpMethod[NUM_MENU_ITEMS_SETTINGS_IPMETHOD] =
	{
		new char[24] { "Auto (DHCP)" },
		new char[24] { "Manual IP Addr." }
	};

	const char* menuItemsSettingsWifiNetwork[NUM_MENU_ITEMS_SETTINGS_WIFINETWORK] =
	{	
		new char[24] { "Name (SSID)" },
		new char[24] { "Password" },
		new char[24] { "IP Address" }
	};

	const char* menuItemsSettingsDmx[NUM_MENU_ITEMS_SETTINGS_DMX] =
	{	
		new char[24] { "Universe" },
		new char[24] { "Address" }
	};

	const char* menuItemsInformation[NUM_MENU_ITEMS_INFORMATION]
	{
		new char[24] { "Ethernet:" },
		ipAddrEthernetString,
		new char[24] { "Wi-Fi:" },
		ipAddrWifiString,
		dmxChannelString,
		dmxUniverseString,
		firmwareVersionString
	};

	const char* noFilesFoundText = "No files found";
	const char* noAppsFoundText = "No apps installed";

	const char inputCharactersNumber[STRING_INPUT_NUM_NUMBER_CHARS + 1] = "0123456789";
	const char inputCharactersName[STRING_INPUT_NUM_NAME_CHARS + 1] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ _.,!?;:'\"-";

	void MenuGotoMain();
	void MenuGotoSettings();
	void MenuGotoSettingsWiredNetwork();
	void MenuGotoSettingsWiredNetworkIpMethod();
	void MenuGotoSettingsWiredNetworkIpAddress(unsigned int currentIpAddress);
	void MenuGotoSettingsWifiNetwork();
	void MenuGotoSettingsDmx();
	void MenuGotoSettingsConfirm();
	void MenuGotoApps(std::vector<std::string> apps);
	void MenuGotoFilePlayer(std::vector<std::string> programs);
	void MenuGotoInformation();
	void MenuGotoStringInput(char* extraText = 0);
	void StringInputNextPosition();
	int MenuGetSelection();
	std::string MenuGetSelectedFile();

	void MenuUpdateHeader(bool update);
	void MenuUpdateMainFooter(bool update);
	void DrawScrollIndicator();
	void DrawCurrentMenuInDefaultWay(bool refreshHeader, bool showFooter);

	bool StripIpv4Padding(const char* input, char(&out)[16]);
	char* CidrToNetmask(int prefix, char* buf);
};
