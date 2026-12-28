#include "MenuInterface.hpp"
#include "AppsHandler.hpp"
#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <unistd.h>

extern FilePlayer filePlayer;
extern AppsHandler appsHandler;

const PROGMEM uint8_t playImage[8] =
{
	0b01111111,
	0b00111110,
	0b00011100,
	0b00001000,
	0b00000000,
	0b00000000,
	0b00000000,
	0b00000000
};

const PROGMEM uint8_t scrollImage[8] =
{
	0b00000000,
	0b00000000,
	0b00100100,
	0b01100110,
	0b11100111,
	0b01100110,
	0b00100100,
	0b00000000
};

/// <summary>
/// Checks if a display exists on i2c-1, and if so, initializes it and shows the main menu.
/// If this is not called or no display is found, the buttons still work for basic file playback.
/// </summary>
void MenuInterface::InitDisplay(bool flipDisplay)
{
	int file = open("/dev/i2c-1", O_RDWR);
	if (file < 0)
		return;

	if (ioctl(file, I2C_SLAVE, 0x3C) < 0)
	{
		close(file);
	}

	char buf[1] = { 0 };
	bool displayFound = (write(file, buf, 1) == 1);
	close(file);
	if (!displayFound)
		return;

	printf("Creating display at i2c-1\n");

	display = new GraphicsDisplay(-1, { 1, 0x3C, -1, -1, 0 });
	display->begin();

	if (flipDisplay)
	{
		display->getInterface().flipVertical(1);
		display->getInterface().flipHorizontal(1);
	}
	display->getInterface().setContrast(50); // todo experiment

	canvas.begin(128, 64, canvasData);
	canvas.setFixedFont(ssd1306xled_font6x8);
	canvas.getFont().setSpacing(0);
	//canvas.setFreeFont(free_calibri11x12, free_calibri11x12);

	menuItemsFilePlayerVector.reserve(255);

	MenuGotoMain();
}

bool MenuInterface::HasDisplay()
{
	return display != nullptr;
}

Menus MenuInterface::GetCurrentMenu()
{
	return currentMenu;
}

void MenuInterface::FinishInitialization()
{
	if (!display)
		return;
	
	printf("Display finishing initialization\n");
	//display->printFixed(10, 40, "InitFin");
	//display->showMenu(mainMenu);
	//graphicsEngine->getCanvas().printFixed(10, 40, "InitFin");
	//graphicsEngine->display();

}

void MenuInterface::MenuUpdateHeader(bool update)
{
	canvas.setBackground(0);
	canvas.setColor(0);
	canvas.fillRect(0, 0, 127, 11);
	canvas.setColor(1);
	if (mode == OUTPUT_MODE_IDN)
	{
		canvas.drawBitmap1(2, 2, 8, 8, playImage);
		canvas.printFixed(10, 2, "IDN");
	}
	else if (mode == OUTPUT_MODE_USB)
	{
		canvas.drawBitmap1(2, 2, 8, 8, playImage);
		canvas.printFixed(10, 2, "USB");
	}
	else if (mode == OUTPUT_MODE_FILE)
	{
		canvas.drawBitmap1(2, 2, 8, 8, playImage);
		canvas.printFixed(10, 2, "File");
	}
	else if (mode == OUTPUT_MODE_DMX)
	{
		canvas.drawBitmap1(2, 2, 8, 8, playImage);
		canvas.printFixed(10, 2, "DMX");
	}
	// todo force-stop state indication
	else
	{

	}
	canvas.drawLine(0, 12, 127, 12);
	const char* deviceNameChar = deviceName.c_str();
	canvas.printFixed(127 - 2 - canvas.getFont().getTextSize(deviceNameChar), 2, deviceNameChar);

	if (update)
	{
		display->drawCanvas(0, 0, canvas);
	}
}

void MenuInterface::EnterButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Enter button. Current menu %d\n", currentMenu);
#endif

	if (display)
	{
		if (currentMenu == Menus::MainMenu)
		{
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				MenuGotoFilePlayer(filePlayer.getCurrentOrderedProgramList());
			}
			else if (selection == 1)
			{
				std::vector<std::string> appNames;
				for (auto& app : appsHandler.getInstalledAppList())
					appNames.push_back(app.name);
				MenuGotoApps(appNames);
			}
			else if (selection == 2)
			{
				MenuGotoInformation();
			}
			else if (selection == 3)
			{
				MenuGotoSettings();
			}
		}
		else if (currentMenu == Menus::FilePlayerMenu)
		{
			if (!filePlayer.programs.empty())
			{
				std::string newFile = MenuGetSelectedFile();

				std::string _currentProgramName = filePlayer.getCurrentProgramName();

				if (newFile != _currentProgramName)
					filePlayer.playFile(newFile);
				else
					filePlayer.playButtonPress();
			}
		}
		else if (currentMenu == Menus::SettingsMenu)
		{
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				// todo use MenuGotoSettingsWifiNetwork(). For now it shows the wired menu, but entering its items does nothing
				MenuGotoSettingsWiredNetwork();
				currentMenu = Menus::SettingsWifiNetworkMenu;
			}
			else if (selection == 2)
			{
				currentMenu = Menus::SettingsDacName; // todo no page for this yet, the settings menu stays on screen
				//MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 3)
			{
				MenuGotoSettingsDmx();
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkMenu)
		{
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				MenuGotoSettingsWiredNetworkIpMethod();
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkIpMethod)
		{
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				// Todo select auto IP, ask for confirm
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//MenuGotoSettingsWiredNetworkIpMethod();
			}
			if (selection == 1)
			{
				int dummy;
				struct in_addr ipAddr;
				if (	settingsWiredIpAddr.length() >= 8 && (inet_pton(AF_INET, settingsWiredIpAddr.c_str(), &ipAddr) == 1))
				{
					MenuGotoSettingsWiredNetworkIpAddress(ipAddr.s_addr);
				}
				else
				{
					inet_pton(AF_INET, "192.168.0.254", &ipAddr); // default
					MenuGotoSettingsWiredNetworkIpAddress(ipAddr.s_addr);
				}
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkIpAddress)
		{
			StringInputNextPosition();

			/*inputNumber += 1;
			if (inputNumber > inputNumberMax)
				inputNumber = inputNumberMin;

			snprintf(inputString, 16, "%d", inputNumber);
			inputStringPosition = 16; // outside range, to hide cursor

			char netMaskText[24];
			MenuGotoStringInput(CidrToNetmask(inputNumber, netMaskText));*/
		}
		else if (currentMenu == Menus::SettingsWifiNetworkMenu)
		{
			// todo
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 2)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 3)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
		}
		else if (currentMenu == Menus::SettingsDacName)
		{
			// todo
		}
		else if (currentMenu == Menus::SettingsDmxMenu)
		{
			// todo
			int selection = MenuGetSelection();
			if (selection == 0)
			{
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//MenuGotoSettingsWiredNetwork();
			}
		}
	}
	else
	{
		// Todo make proper menu work even without a display.
		// Currently we just simulate it taking two button presses to enter the file menu and play a file.
		playButtonPresses++;
		if (playButtonPresses >= 2)
			filePlayer.playButtonPress();
	}
}

void MenuInterface::EscButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Esc button\n"); 
#endif

	playButtonPresses = 0;

	if (display)
	{
		if (
		currentMenu == Menus::SettingsWiredNetworkMenu ||
		currentMenu == Menus::SettingsWifiNetworkMenu ||
		currentMenu == Menus::SettingsDacName ||
		currentMenu == Menus::SettingsDmxMenu)
		{
			MenuGotoSettings();
		}
		else if (
		currentMenu == Menus::SettingsWiredNetworkIpMethod || 
		currentMenu == Menus::SettingsWiredNetworkIpAddress)
		{
			MenuGotoSettingsWiredNetwork();
		}
		else
		{
			// Any other menu just goes back to main
			playButtonPresses = 0;
			filePlayer.stopButtonPress();
			MenuGotoMain();
		}
	}
	else
	{
		// Todo make proper menu work even without a display.
		playButtonPresses = 0;
		filePlayer.stopButtonPress();
		currentMenu = Menus::MainMenu;
	}
}

void MenuInterface::UpButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Up button\n");
#endif

	filePlayer.upButtonPress();

	if (!display)
		return;

	if (currentMenu == Menus::SettingsWiredNetworkIpAddress) // todo also SettingsDacName, once it has its own page
	{
		// Menu page with text input form
		bool foundChar = false;
		if (inputStringType == STRING_INPUT_TYPE_IPADDR)
		{
			int numValidDigits = STRING_INPUT_NUM_NUMBER_CHARS;
			if (inputStringPosition % 4 == 0)
				numValidDigits = 3;
			else if (inputStringPosition % 4 == 1 && inputString[inputStringPosition - 1] == '2')
				numValidDigits = 6;
			else if (inputStringPosition % 4 == 2 && inputString[inputStringPosition - 1] == '5')
				numValidDigits = 6;

			for (int i = 0; i < numValidDigits; i++)
			{
				if (inputString[inputStringPosition] == inputCharactersNumber[i])
				{
					if (i == numValidDigits - 1)
						inputString[inputStringPosition] = inputCharactersNumber[0];
					else
						inputString[inputStringPosition] = inputCharactersNumber[i + 1];
					//printf("CHAR: %c at %d\n", inputString[inputStringPosition], inputStringPosition);
					foundChar = true;
					break;
				}
			}
			if (!foundChar)
				inputString[inputStringPosition] = inputCharactersNumber[0];
		}
		MenuGotoStringInput();
	}
	else if (currentMenu == Menus::SettingsWiredNetworkMask)
	{
		// Menu page with numeric input form
		inputNumber += 1;
		if (inputNumber > inputNumberMax)
			inputNumber = inputNumberMin;

		snprintf(inputString, 16, "%d", inputNumber);
		inputStringPosition = 16; // outside range, to hide cursor

		char netMaskText[24];
		MenuGotoStringInput(CidrToNetmask(inputNumber, netMaskText));
	}
	else if (currentMenu == Menus::InformationMenu)
	{
		// Menu page with static text that can be scrolled
		staticMenuPosition--;
		if (staticMenuPosition < 0)
			staticMenuPosition = NUM_MENU_ITEMS_INFORMATION - 3;

		MenuGotoInformation();
	}
	else if (menu)
	{
		// Menu page with submenu
		menu->up();
		DrawCurrentMenuInDefaultWay(false, false);
	}
}

void MenuInterface::DownButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Down button\n");
#endif

	filePlayer.downButtonPress();

	if (!display)
		return;

	if (currentMenu == Menus::SettingsWiredNetworkIpAddress) // todo also SettingsDacName, once it has its own page
	{
		// Menu page with text input form
		bool foundChar = false;
		if (inputStringType == STRING_INPUT_TYPE_IPADDR)
		{
			int numValidDigits = STRING_INPUT_NUM_NUMBER_CHARS;
			if (inputStringPosition % 4 == 0)
				numValidDigits = 3;
			else if (inputStringPosition % 4 == 1 && inputString[inputStringPosition - 1] == '2')
				numValidDigits = 6;
			else if (inputStringPosition % 4 == 2 && inputString[inputStringPosition - 1] == '5')
				numValidDigits = 6;

			for (int i = 0; i < numValidDigits; i++)
			{
				if (inputString[inputStringPosition] == inputCharactersNumber[i])
				{
					if (i == 0)
						inputString[inputStringPosition] = inputCharactersNumber[numValidDigits -1];
					else
						inputString[inputStringPosition] = inputCharactersNumber[i - 1];
					foundChar = true;
					//printf("CHAR: %c at %d\n", inputString[inputStringPosition], inputStringPosition);
					break;
				}
			}
			if (!foundChar)
				inputString[inputStringPosition] = inputCharactersNumber[0];
		}
		MenuGotoStringInput();
	}
	else if (currentMenu == Menus::SettingsWiredNetworkMask)
	{
		// Menu page with numeric input form
		inputNumber -= 1;
		if (inputNumber < inputNumberMin)
			inputNumber = inputNumberMax;

		snprintf(inputString, 16, "%d", inputNumber);
		inputStringPosition = 16; // outside range, to hide cursor

		char netMaskText[24];
		MenuGotoStringInput(CidrToNetmask(inputNumber, netMaskText));
	}
	else if (currentMenu == Menus::InformationMenu)
	{
		// Menu page with static text that can be scrolled
		staticMenuPosition++;
		if (staticMenuPosition > NUM_MENU_ITEMS_INFORMATION - 3)
			staticMenuPosition = 0;
		
		MenuGotoInformation();
		return;
	}
	else if (menu)
	{
		// Menu page with submenu
		menu->down();
		DrawCurrentMenuInDefaultWay(false, false);
	}
}

/// <summary>
/// Moves the cursor to the next character on a menu page with text input form
/// </summary>
void MenuInterface::StringInputNextPosition()
{
	inputStringPosition++;

	if (inputStringType == STRING_INPUT_TYPE_IPADDR)
	{
		if (inputStringPosition % 4 == 3) // if at the dot between bytes in IP address, skip it
			inputStringPosition++;	

		if (inputStringPosition >= 16)
			inputStringPosition = 0;
	}

	if (inputStringPosition > 23)
		inputStringPosition = 0;
	MenuGotoStringInput();
}

void MenuInterface::MenuGotoMain()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsMain, NUM_MENU_ITEMS_MAIN, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, true);
	currentMenu = Menus::MainMenu;
}

void MenuInterface::MenuGotoSettings()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettings, NUM_MENU_ITEMS_SETTINGS, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsMenu;
}

void MenuInterface::MenuGotoSettingsWiredNetwork()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsWiredNetwork, NUM_MENU_ITEMS_SETTINGS_WIREDNETWORK, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWiredNetworkMenu;
}

void MenuInterface::MenuGotoSettingsWiredNetworkIpMethod()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsIpMethod, NUM_MENU_ITEMS_SETTINGS_IPMETHOD, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWiredNetworkIpMethod;
}

void MenuInterface::MenuGotoSettingsWiredNetworkIpAddress(unsigned int currentIpAddress)
{
	currentMenu = Menus::SettingsWiredNetworkIpAddress;
	inputStringPosition = 0;
	snprintf(inputString, 24, "%03u.%03u.%03u.%03u", 
		(currentIpAddress >> 0) & 0xFF, 
		(currentIpAddress >> 8) & 0xFF, 
		(currentIpAddress >> 16) & 0xFF, 
		(currentIpAddress >> 24) & 0xFF);
	inputStringType = STRING_INPUT_TYPE_IPADDR;
	MenuGotoStringInput();
}

void MenuInterface::MenuGotoSettingsWifiNetwork()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsWifiNetwork, NUM_MENU_ITEMS_SETTINGS_WIFINETWORK, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWifiNetworkMenu;
}

void MenuInterface::MenuGotoSettingsDmx()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsDmx, NUM_MENU_ITEMS_SETTINGS_DMX, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsDmxMenu;
}

void MenuInterface::MenuGotoApps(std::vector<std::string> apps)
{
	std::lock_guard<std::mutex> lock(threadLock);

	//canvas.clear();
	//MenuUpdateHeader(false);
	//display->drawCanvas(0, 0, canvas);

	appsMenuNames = apps; // the menu only stores pointers to the names, so they must be kept
	menuItemsAppsVector.clear();
	for (auto& appEntry : appsMenuNames)
	{
		menuItemsAppsVector.push_back(appEntry.c_str());
	}
	if (menuItemsAppsVector.size() == 0)
	{
		menuItemsAppsVector.push_back(noAppsFoundText);
	}

	menu = std::make_unique<LcdGfxMenu>(menuItemsAppsVector.data(), menuItemsAppsVector.size(), (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);

	currentMenu = Menus::AppsMenu;
}

void MenuInterface::MenuUpdateMainFooter(bool update)
{
	canvas.setBackground(0);
	canvas.setColor(0);
	canvas.fillRect(0, 53, 127, 63);
	canvas.setColor(1);
	canvas.drawLine(0, 53, 127, 53);

	if (ipAddrEthernet.empty())
		snprintf(ipAddrEthernetString, 31, "ETH not connected");
	else
		snprintf(ipAddrEthernetString, 31, "%s  /%d", ipAddrEthernet.c_str(), ipAddrEthernetSubnetCidr);

	canvas.printFixed(4, 56, ipAddrEthernetString);

	if (update)
	{
		display->drawCanvas(0, 0, canvas);
	}
}

void MenuInterface::MenuGotoFilePlayer(std::vector<std::string> programs)
{
	std::lock_guard<std::mutex> lock(threadLock);

	//canvas.clear();
	//MenuUpdateHeader(false);
	//display->drawCanvas(0, 0, canvas);

	filePlayerMenuNames = programs; // the menu only stores pointers to the names, so they must be kept
	menuItemsFilePlayerVector.clear();
	for (auto& programEntry : filePlayerMenuNames)
	{
		menuItemsFilePlayerVector.push_back(programEntry.c_str());
	}
	if (menuItemsFilePlayerVector.size() == 0)
	{
		menuItemsFilePlayerVector.push_back(noFilesFoundText);
	}

	menu = std::make_unique<LcdGfxMenu>(menuItemsFilePlayerVector.data(), menuItemsFilePlayerVector.size(), (NanoRect) { { 0, 8 }, {0,0} });
	DrawCurrentMenuInDefaultWay(true, false);

	currentMenu = Menus::FilePlayerMenu;
}

void MenuInterface::MenuGotoInformation()
{
	std::lock_guard<std::mutex> lock(threadLock);

	if (currentMenu != Menus::InformationMenu)
		staticMenuPosition = 0;

	canvas.clear();
	MenuUpdateHeader(false);
	
	if (ipAddrEthernet.empty())
		snprintf(ipAddrEthernetString, 64, "Not connected");
	else
		snprintf(ipAddrEthernetString, 64, "%s /%d", ipAddrEthernet.c_str(), ipAddrEthernetSubnetCidr);

	if (ipAddrWifi.empty())
		snprintf(ipAddrWifiString, 64, "Not connected");
	else
		snprintf(ipAddrWifiString, 64, "%s /%d", ipAddrWifi.c_str(), ipAddrWifiSubnetCidr);

	snprintf(dmxUniverseString, 64, "DMX universe: %d", dmxUniverse);
	snprintf(dmxChannelString, 64, "DMX address: %d", dmxChannel);

	snprintf(firmwareVersionString, 64, "FW version: %s", firmwareVersion.c_str());

	int posX = 16;
	for (int i = staticMenuPosition; i < NUM_MENU_ITEMS_INFORMATION; i++)
	{
		canvas.printFixed(4, posX, menuItemsInformation[i]);
		posX += 8;
		if (i == 1 || i == 3 || i == 5)
			posX += 4;
	}

	DrawScrollIndicator();

	display->drawCanvas(0, 0, canvas);

	currentMenu = Menus::InformationMenu;
}

int MenuInterface::MenuGetSelection()
{
	if (menu)
		return menu->selection();
	else
		return 0;
}

std::string MenuInterface::MenuGetSelectedFile()
{
	if (currentMenu == Menus::FilePlayerMenu)
	{
		if (menu->size() == 0)
			return std::string("");

		std::string selectedFile = std::string(menu->items()[menu->selection()]);
		if (selectedFile != std::string(noFilesFoundText))
		{
			return selectedFile;
		}
	}
	return std::string("");
}

void MenuInterface::SetMode(int _mode)
{
	if (!display)
		return;

	if (_mode == mode)
		return;

	std::lock_guard<std::mutex> lock(threadLock);

	mode = _mode;
	MenuUpdateHeader(true);
}

void MenuInterface::SetIpAddrEthernet(std::string _ipAddrEthernet, int _subnetCidr)
{
	if (!display)
		return;

	if (_ipAddrEthernet == ipAddrEthernet && _subnetCidr == ipAddrEthernetSubnetCidr)
		return;

	ipAddrEthernet = _ipAddrEthernet;
	ipAddrEthernetSubnetCidr = _subnetCidr;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
	else if (currentMenu == Menus::MainMenu)
		MenuUpdateMainFooter(true);
}

void MenuInterface::SetIpAddrWiFi(std::string _ipAddrWifi, int _subnetCidr)
{
	if (!display)
		return;

	if (_ipAddrWifi == ipAddrWifi && _subnetCidr == ipAddrWifiSubnetCidr)
		return;

	ipAddrWifi = _ipAddrWifi;
	ipAddrWifiSubnetCidr = _subnetCidr;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
}

void MenuInterface::SetDeviceName(std::string _deviceName)
{
	if (!display)
		return;

	if (_deviceName == deviceName)
		return;

	std::lock_guard<std::mutex> lock(threadLock);

	deviceName = _deviceName;
	MenuUpdateHeader(true);
}

void MenuInterface::SetFirmwareVersion(std::string _version)
{
	if (!display)
		return;

	firmwareVersion = _version;
}

void MenuInterface::SetDmxAddress(int _dmxChannel, int _dmxUniverse)
{
	if (!display)
		return;

	if (dmxChannel == _dmxChannel && dmxUniverse == _dmxUniverse)
		return;

	dmxChannel = _dmxChannel;
	dmxUniverse = _dmxUniverse;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
}

void MenuInterface::SetWiredIpAddrSetting(std::string _settingsWiredIpAddr)
{
	settingsWiredIpAddr = _settingsWiredIpAddr;
}

void MenuInterface::SetCurrentPlayingProgram(std::string _currentPlayingProgram)
{
	if (_currentPlayingProgram == currentPlayingProgram)
		return;

	currentPlayingProgram = _currentPlayingProgram;
}


void MenuInterface::MenuGotoStringInput(char* extraText)
{
	std::lock_guard<std::mutex> lock(threadLock);

	canvas.clear();
	MenuUpdateHeader(false);

	int yPos = 32;

	if (extraText)
	{ 
		canvas.printFixed(4, 24, extraText);
		yPos += 8;
	}

	canvas.printFixed(4, yPos, ""); // to set initial cursor position
	//lcdint_t xPos = 4;
	//char singleCharArray[2] = { 0,0 };
	for (int i = 0; i < 24; i++)
	{
		if (inputStringPosition == i)
		{
			canvas.setColor(0);
			canvas.setBackground(1);
		}
		else
		{
			if (inputString[i] == 0)
				break;
			canvas.setColor(1);
			canvas.setBackground(0);
		}
		if (inputString[i] == 0)
			canvas.printChar(' ');
		else
			canvas.printChar(inputString[i]);
		//singleCharArray[0] = inputString[i];
		//canvas.printFixed(xPos, 32, singleCharArray);
		//xPos += canvas.getFont().getHeader().width;
	}
	canvas.setColor(1);
	canvas.setBackground(0);

	display->drawCanvas(0, 0, canvas);
}

void MenuInterface::MenuGotoSettingsConfirm()
{
	std::lock_guard<std::mutex> lock(threadLock);
	// todo
}

void MenuInterface::DrawScrollIndicator()
{
	canvas.drawBitmap1(canvas.width() - 8, canvas.height() - 8, 8, 8, scrollImage);
}

void MenuInterface::DrawCurrentMenuInDefaultWay(bool refreshHeader, bool showFooter)
{
	if (refreshHeader)
	{
		canvas.clear();
		MenuUpdateHeader(false);
	}
	if (showFooter)
	{
		MenuUpdateMainFooter(false);
	}
	menu->show(canvas);
	display->drawCanvas(0, 0, canvas);
}


// "192.168.001.010" -> "192.168.1.10"
// Returns false if the input is invalid
bool MenuInterface::StripIpv4Padding(const char* input, char(&out)[16])
{
	char* output = out;

	for (int i = 0; i < 4; ++i) {
		if (i > 0) {
			if (*input != '.') return false;
			++input;
			*output++ = '.';
		}

		int value = 0, digits = 0;
		while (*input >= '0' && *input <= '9') {
			if (++digits > 3) return false;
			value = value * 10 + (*input++ - '0');
		}
		if (digits == 0 || value > 255) return false;

		if (value >= 100) *output++ = static_cast<char>('0' + value / 100);
		if (value >= 10)  *output++ = static_cast<char>('0' + value / 10 % 10);
		*output++ = static_cast<char>('0' + value % 10);
	}

	*output = '\0';
	return *input == '\0';
}

char* MenuInterface::CidrToNetmask(int prefix, char* buf)
{
	if (buf == NULL || prefix < 0 || prefix > 32)
		return NULL;

	/* Shifting a 32-bit value by 32 is undefined, so handle 0 separately */
	uint32_t mask = (prefix == 0) ? 0 : UINT32_MAX << (32 - prefix);

	snprintf(buf, 16, "%u.%u.%u.%u",
		(unsigned)((mask >> 24) & 0xFF),
		(unsigned)((mask >> 16) & 0xFF),
		(unsigned)((mask >> 8) & 0xFF),
		(unsigned)(mask & 0xFF));
	return buf;
}
