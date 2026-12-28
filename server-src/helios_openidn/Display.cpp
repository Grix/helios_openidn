#include "Display.hpp"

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

Display::Display(bool flipDisplay)
{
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

void Display::FinishInitialization()
{
	if (!display)
		return;
	
	printf("Display finishing initialization\n");
	//display->printFixed(10, 40, "InitFin");
	//display->showMenu(mainMenu);
	//graphicsEngine->getCanvas().printFixed(10, 40, "InitFin");
	//graphicsEngine->display();

}

void Display::MenuUpdateHeader(bool update)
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

void Display::MenuButtonUp()
{
	if (
	currentMenu == Menus::SettingsDacName ||
	currentMenu == Menus::SettingsWiredNetworkIpAddress)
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

void Display::MenuButtonDown()
{
	if (
	currentMenu == Menus::SettingsDacName ||
	currentMenu == Menus::SettingsWiredNetworkIpAddress)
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

void Display::MenuButtonEnter()
{
	if (
		currentMenu == Menus::SettingsDacName ||
		currentMenu == Menus::SettingsWiredNetworkIpAddress)
	{
		// Menu page with text input form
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
}

void Display::MenuGotoMain()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsMain, NUM_MENU_ITEMS_MAIN, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, true);
	currentMenu = Menus::MainMenu;
}

void Display::MenuGotoSettings()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettings, NUM_MENU_ITEMS_SETTINGS, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsMenu;
}

void Display::MenuGotoSettingsWiredNetwork()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsWiredNetwork, NUM_MENU_ITEMS_SETTINGS_WIREDNETWORK, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWiredNetworkMenu;
}

void Display::MenuGotoSettingsWiredNetworkIpMethod()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsIpMethod, NUM_MENU_ITEMS_SETTINGS_IPMETHOD, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWiredNetworkIpMethod;
}

void Display::MenuGotoSettingsWiredNetworkIpAddress(unsigned int currentIpAddress)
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

void Display::MenuGotoSettingsWifiNetwork()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsWifiNetwork, NUM_MENU_ITEMS_SETTINGS_WIFINETWORK, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsWifiNetworkMenu;
}

void Display::MenuGotoSettingsDmx()
{
	std::lock_guard<std::mutex> lock(threadLock);

	menu = std::make_unique<LcdGfxMenu>(menuItemsSettingsDmx, NUM_MENU_ITEMS_SETTINGS_DMX, (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);
	currentMenu = Menus::SettingsDmxMenu;
}

void Display::MenuGotoApps(std::vector<std::string> apps)
{
	std::lock_guard<std::mutex> lock(threadLock);

	//canvas.clear();
	//MenuUpdateHeader(false);
	//display->drawCanvas(0, 0, canvas);

	int i = 0;
	menuItemsAppsVector.clear();
	for (auto& appEntry : apps)
	{
		menuItemsAppsVector.push_back(appEntry.c_str());
		i++;
	}
	if (menuItemsAppsVector.size() == 0)
	{
		menuItemsAppsVector.push_back(noAppsFoundText);
	}

	menu = std::make_unique<LcdGfxMenu>(menuItemsAppsVector.data(), menuItemsAppsVector.size(), (NanoRect) { { 0, 8 }, { 0,0 } });
	DrawCurrentMenuInDefaultWay(true, false);

	currentMenu = Menus::AppsMenu;
}

void Display::MenuUpdateMainFooter(bool update)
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

void Display::MenuGotoFilePlayer(std::vector<std::string> programs)
{
	std::lock_guard<std::mutex> lock(threadLock);

	//canvas.clear();
	//MenuUpdateHeader(false);
	//display->drawCanvas(0, 0, canvas);

	int i = 0;
	int selection = 0;
	size_t numFiles = menuItemsFilePlayerVector.size();
	if (numFiles != programs.size() || numFiles <= 3)
	{
		menuItemsFilePlayerVector.clear();
		for (auto& programEntry : programs)
		{
			if (programEntry == currentPlayingProgram)
				selection = i;
			menuItemsFilePlayerVector.push_back(programEntry.c_str());
			i++;
		}
	}
	if (menuItemsFilePlayerVector.size() == 0)
	{
		menuItemsFilePlayerVector.push_back(noFilesFoundText);
	}

	menu = std::make_unique<LcdGfxMenu>(menuItemsFilePlayerVector.data(), menuItemsFilePlayerVector.size(), (NanoRect) { { 0, 8 }, {0,0} });
	DrawCurrentMenuInDefaultWay(true, false);

	currentMenu = Menus::FilePlayerMenu;
}

void Display::MenuGotoInformation()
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

int Display::MenuGetSelection()
{
	if (menu)
		return menu->selection();
	else
		return 0;
}

std::string Display::MenuGetSelectedFile()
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

void Display::SetMode(int _mode)
{
	if (_mode == mode)
		return;

	std::lock_guard<std::mutex> lock(threadLock);

	mode = _mode;
	MenuUpdateHeader(true);
}

void Display::SetIpAddrEthernet(std::string _ipAddrEthernet, int _subnetCidr)
{
	if (_ipAddrEthernet == ipAddrEthernet && _subnetCidr == ipAddrEthernetSubnetCidr)
		return;

	ipAddrEthernet = _ipAddrEthernet;
	ipAddrEthernetSubnetCidr = _subnetCidr;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
	else if (currentMenu == Menus::MainMenu)
		MenuUpdateMainFooter(true);
}

void Display::SetIpAddrWiFi(std::string _ipAddrWifi, int _subnetCidr)
{
	if (_ipAddrWifi == ipAddrWifi && _subnetCidr == ipAddrWifiSubnetCidr)
		return;

	ipAddrWifi = _ipAddrWifi;
	ipAddrWifiSubnetCidr = _subnetCidr;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
}

void Display::SetDeviceName(std::string _deviceName)
{
	if (_deviceName == deviceName)
		return;

	std::lock_guard<std::mutex> lock(threadLock);

	deviceName = _deviceName;
	MenuUpdateHeader(true);
}

void Display::SetFirmwareVersion(std::string _version)
{
	firmwareVersion = _version;
}

void Display::SetDmxAddress(int _dmxChannel, int _dmxUniverse)
{
	if (dmxChannel == _dmxChannel && dmxUniverse == _dmxUniverse)
		return;

	dmxChannel = _dmxChannel;
	dmxUniverse = _dmxUniverse;
	if (currentMenu == Menus::InformationMenu)
		MenuGotoInformation();
}

void Display::SetCurrentPlayingProgram(std::string _currentPlayingProgram)
{
	if (_currentPlayingProgram == currentPlayingProgram)
		return;

	currentPlayingProgram = _currentPlayingProgram;
}


void Display::MenuGotoStringInput(char* extraText = 0)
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

void Display::MenuGotoSettingsConfirm()
{
	std::lock_guard<std::mutex> lock(threadLock);
	// todo
}

void Display::DrawScrollIndicator()
{
	canvas.drawBitmap1(canvas.width() - 8, canvas.height() - 8, 8, 8, scrollImage);
}

void Display::DrawCurrentMenuInDefaultWay(bool refreshHeader, bool showFooter)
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
bool Display::StripIpv4Padding(const char* input, char(&out)[16])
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

char* Display::CidrToNetmask(int prefix, char* buf)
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



