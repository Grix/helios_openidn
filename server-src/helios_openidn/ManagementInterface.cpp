#include "ManagementInterface.hpp"

FilePlayer filePlayer;
OlaDmxInterface olaInterface;
EffectFilter effectFilter;
AppsHandler appsHandler;

#define UDP_MAXBUFFERSIZE 8192



ManagementInterface::ManagementInterface()
{
	currentMode.store(-1);

	mountUsbDrive();

	// LEDs

	if (getHardwareType() == HARDWARE_V2)
	{
		writeTo("/sys/class/leds/heliospro:orange:power/trigger", "none"); // manual internal LED control, stops heartbeat blinking
		writeTo("/sys/class/leds/heliospro:green:output1/brightness", "0"); // turn LED off.
		writeTo("/sys/class/leds/heliospro:red:output2/brightness", "0"); // turn LED off
		writeTo("/sys/class/leds/heliospro:orange:power/brightness", "0"); // turn LED off
	}
	else if (getHardwareType() == HARDWARE_ROCKS0)
	{
		writeTo("/sys/class/leds/rock-s0:green:power/trigger", "none"); // manual internal LED control, stops heartbeat blinking
		writeTo("/sys/class/leds/rock-s0:green:power/brightness", "0"); // turn LED off

		writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "0"); // turn LED off.
		writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "0"); // turn LED off
		writeTo("/sys/class/leds/rock-s0:orange:user5/brightness", "0"); // turn LED off
	}
	else if (getHardwareType() == HARDWARE_ROCKPIS)
	{
		writeTo("/sys/class/leds/rockpis:blue:user/brightness", "none"); // manual blue LED control, stops heartbeat blinking
		writeTo("/sys/class/leds/rockpis:blue:user/trigger", "0"); // turn LED off
	}

	// Screen, keyboard etc

	if (getHardwareType() == HARDWARE_V2 || getHardwareType() == HARDWARE_ROCKS0)
	{
		// Check if display exists on i2c-1, create display object only if so
		int file = open("/dev/i2c-1", O_RDWR);
		if (file >= 0)
		{
			if (ioctl(file, I2C_SLAVE, 0x3C) < 0)
			{
				close(file);
			}

			char buf[1] = { 0 };
			if (write(file, buf, 1) == 1)
			{
				close(file);
				display = new Display(getHardwareType() == HARDWARE_ROCKS0);
			}
			else
				close(file);
		}

		if (pthread_create(&keyboardThread, NULL, &keyboardThreadFunction, this) != 0) {
			printf("WARNING: failed to create keyboard thread, buttons will not work\n");
		}
		if (pthread_create(&statusInfoThread, NULL, &statusInfoThreadFunction, this) != 0) {
			printf("WARNING: failed to create status info update thread, information page on display will not work\n");
		}
	}

}

/// <summary>
/// Looks for a file "settings.ini" on a USB drive connected to the computer, and if it exists, applies the settings there. 
/// See example_settings.ini in the source files for how the file could look. 
/// For this function to work, a folder must have been created at /media/usbdrive, and the USB drive must always be assigned by the system as /dev/sda1
/// </summary>
void ManagementInterface::readAndStoreUsbFiles()
{
	printf("Checking for new USB settings.\n");

	char command[256];

	try
	{
		if (!std::filesystem::exists(newSettingsPath))
		{
			return;
		}
	}
	catch (std::filesystem::filesystem_error)
	{
		unmountUsbDrive();
		return;
	}

	printf("New settings file found! Replacing previous settings...\n");

	std::error_code ec;
	std::filesystem::copy_file(newSettingsPath, settingsPath, std::filesystem::copy_options::overwrite_existing, ec);
	if (ec)
		std::fprintf(stderr, "error copy settings file: %s\n", ec.message().c_str());

	printf("Finished checking new USB settings.\n");
}

void ManagementInterface::runStartup()
{
	appsHandler.init();
	filePlayer.startup();
	olaInterface.run();
}

/// <summary>
/// Reads and applies the settings file permanently stored on the device at path settingsPath.
/// </summary>
void ManagementInterface::readSettingsFile()
{
	printf("Reading main settings file.\n");

	char command[256];
	bool shouldRewrite = false;

	try
	{
		if (!std::filesystem::exists(settingsPath))
		{
			printf("WARNING: Could not find/open main settings file.\n");
			return;
		}
	}
	catch (std::filesystem::filesystem_error)
	{
		printf("WARNING: Could not find/open main settings file.\n");
		return;
	}
	mINI::INIFile file(settingsPath);
	mINI::INIStructure ini;
	if (!file.read(ini))
	{
		printf("WARNING: Could not find/open main settings file.\n");
		return;
	}

	printf("Main settings file found as expected. Applying...\n");

	std::string& ignore_network_settings = ini["network"]["already_applied"];

	if (ignore_network_settings != "true")
	{
		sleep(10); // To make sure nmcli has started before we try to use it

		// Ethernet network config
		const char* ethernetConnectionId = "\"Wired connection 1\"";
		std::string& eth0_ip_addresses = ini["network"]["ethernet_ip_addresses"];
		if (!eth0_ip_addresses.empty())
		{
			eth0_ip_addresses.erase(std::remove(eth0_ip_addresses.begin(), eth0_ip_addresses.end(), '\"'), eth0_ip_addresses.end()); // Remove quote marks

			sprintf(command, "nmcli connection down %s", ethernetConnectionId);
			system(command);
			if (eth0_ip_addresses == "auto" || eth0_ip_addresses == "dhcp" || eth0_ip_addresses == "default")
			{
				settingsWiredIpMethodIsAuto = true;
				printf("eth0 DHCP\n");
				sprintf(command, "nmcli connection modify %s ipv4.method auto", ethernetConnectionId);
				system(command);
				sprintf(command, "nmcli connection modify %s ipv4.addresses \"\"", ethernetConnectionId);
				system(command);
			}
			else
			{
				settingsWiredIpMethodIsAuto = false;
				settingsWiredIpAddr = eth0_ip_addresses;

				if (eth0_ip_addresses.find('/') == std::string::npos)
					eth0_ip_addresses = eth0_ip_addresses.append("/24"); // 255.255.255.0 as default netmask

				printf("eth0 %s\n", eth0_ip_addresses.c_str());
				sprintf(command, "nmcli connection modify %s ipv4.addresses \"%s\"", ethernetConnectionId, eth0_ip_addresses.c_str());
				system(command);
				sprintf(command, "nmcli connection modify %s ipv4.method manual", ethernetConnectionId);
				system(command);
			}
			sprintf(command, "nmcli connection up %s", ethernetConnectionId);
			system(command);
		}

		// Wifi network config
		const char* wifiConnectionId = "\"Wifi connection 1\"";

		std::string& wlan0_enable = ini["network"]["wifi_enable"];
		std::string& wlan0_ssid = ini["network"]["wifi_ssid"];

		// Remove previous wifi
		sprintf(command, "nmcli connection delete %s", wifiConnectionId);
		system(command);
		if (!wlan0_ssid.empty())
		{
			sprintf(command, "nmcli connection delete \"%s\"", wlan0_ssid.c_str()); // Backwards compatibility, previously the connection name was the ssid
			system(command);
		}
		sleep(2);

		// Add back wifi with new settings, if enabled
		if ((wlan0_enable.empty() && !wlan0_ssid.empty()) || wlan0_enable == "true" || wlan0_enable == "True" || wlan0_enable == "\"true\"" || wlan0_enable == "\"True\"")
		{
			std::string& wlan0_ip_addresses = ini["network"]["wifi_ip_addresses"];
			if (!wlan0_ssid.empty() && !wlan0_ip_addresses.empty())
			{
				sleep(10); // To make sure nmcli has started before we try to use it. Extra long delay needed for wifi.

				std::string& wlan0_password = ini["network"]["wifi_password"];

				wlan0_ip_addresses.erase(std::remove(wlan0_ip_addresses.begin(), wlan0_ip_addresses.end(), '\"'), wlan0_ip_addresses.end()); // Remove quote marks

				if (wlan0_password.empty())
					sprintf(command, "nmcli device wifi connect \"%s\" name %s", wlan0_ssid.c_str(), wifiConnectionId);
				else
					sprintf(command, "nmcli device wifi connect \"%s\" password \"%s\" name %s", wlan0_ssid.c_str(), wlan0_password.c_str(), wifiConnectionId);
				system(command);

				sleep(2);

				if (wlan0_ip_addresses == "auto" || wlan0_ip_addresses == "dhcp" || wlan0_ip_addresses == "default")
				{
					printf("wlan0 DHCP, %s\n", wlan0_ssid.c_str());
					sprintf(command, "nmcli connection modify %s ipv4.method auto", wifiConnectionId);
					system(command);
					sprintf(command, "nmcli connection modify %s ipv4.addresses \"\"", wifiConnectionId);
					system(command);
				}
				else
				{
					if (wlan0_ip_addresses.find('/') == std::string::npos)
						wlan0_ip_addresses = wlan0_ip_addresses.append("/24"); // 255.255.255.0 as default netmask

					printf("wlan0 %s, %s\n", wlan0_ip_addresses.c_str(), wlan0_ssid.c_str());
					sprintf(command, "nmcli connection modify %s ipv4.addresses \"%s\"", wifiConnectionId, wlan0_ip_addresses.c_str());
					system(command);
					sprintf(command, "nmcli connection modify %s ipv4.method manual", wifiConnectionId);
					system(command);
				}
				sprintf(command, "nmcli connection down %s", wifiConnectionId);
				system(command);
				sprintf(command, "nmcli connection up %s", wifiConnectionId);
				system(command);

			}
		}

		ini["network"]["already_applied"] = std::string("true");
		shouldRewrite = true;
	}

	std::string& idn_hostname = ini["idn_server"]["name"];
	if (!idn_hostname.empty())
		settingIdnHostname = idn_hostname;
	else if (getHardwareType() == HARDWARE_V2 || getHardwareType() == HARDWARE_ROCKS0)
	{
		// Set default unique name based on MAC address
		unsigned char name_suffix[2] = { 0 };
		unsigned char* dummy;
		std::ifstream file;
		file.open("/sys/class/net/end0/address");
		if (file.is_open())
		{
			char buffer[19] = { 0 };
			file.read(buffer, 18);
			if (file)
			{
				settingIdnHostname.append(" ");
				settingIdnHostname.append(buffer + 12, 2);
				settingIdnHostname.append(buffer + 15, 2);
				/*sscanf(buffer, "%2hhx:%2hhx:%2hhx:%2hhx:%2hhx:%2hhx", dummy, dummy, dummy, dummy, &name_suffix[0], &name_suffix[1]);
				std::stringstream hexString;
				hexString << std::hex << name_suffix[0] << name_suffix[1];
				settingIdnHostname.append(" ");
				settingIdnHostname.append(hexString.str());*/
			}
			else
			{
				printf("Error reading file for MAC address or file has less than 8 bytes\n");
			}
			file.close();
		}
		else
			printf("Error reading file for MAC address\n");
	}

	std::string& buffer_duration = ini["output"]["buffer_duration"];
	try
	{
		if (!buffer_duration.empty())
		{
			for (int i = 0; i < driverBridges.size(); i++)
				driverBridges[i]->setBufferTargetMs(std::stoi(buffer_duration));
		}
	}
	catch (...)
	{
		printf("Failed to parse buffer_duration setting, must be a number\n");
	}

	try 
	{
		std::string& idn_mode_priority = ini["mode_priority"]["idn"];
		if (!idn_mode_priority.empty())
			modePriority[OUTPUT_MODE_IDN] = std::stoi(idn_mode_priority);

		std::string& usb_mode_priority = ini["mode_priority"]["usb"];
		if (!usb_mode_priority.empty())
			modePriority[OUTPUT_MODE_USB] = std::stoi(usb_mode_priority);

		std::string& dmx_mode_priority = ini["mode_priority"]["dmx"];
		if (!dmx_mode_priority.empty())
			modePriority[OUTPUT_MODE_DMX] = std::stoi(dmx_mode_priority);

		std::string& file_mode_priority = ini["mode_priority"]["file"];
		if (!file_mode_priority.empty())
			modePriority[OUTPUT_MODE_FILE] = std::stoi(file_mode_priority);
	}
	catch (...)
	{
		printf("Failed to parse mode priority settings, must be numbers\n");
	}

	filePlayer.readSettings(ini);
	olaInterface.setName(settingIdnHostname);
	olaInterface.readSettings(ini);

	if (shouldRewrite)
	{
		file.write(ini);
		// Todo reboot if network settings has changed
	}

	printf("Finished reading main settings.\n");


	if (getHardwareType() == HARDWARE_V2)
	{
		writeTo("/sys/class/leds/heliospro:orange:power/brightness", "1");
		if (display)
		{
			display->FinishInitialization();
			display->SetDeviceName(settingIdnHostname);
			display->SetFirmwareVersion(std::string(softwareVersion));
			display->SetDmxAddress(olaInterface.getChannelOffset(), olaInterface.getUniverse());
		}
	}
	else if (getHardwareType() == HARDWARE_ROCKS0)
	{
		writeTo("/sys/class/leds/rock-s0:orange:user5/brightness", "1");
		if (display)
		{
			display->FinishInitialization();
			display->SetDeviceName(settingIdnHostname);
			display->SetFirmwareVersion(std::string(softwareVersion));
			display->SetDmxAddress(olaInterface.getChannelOffset(), olaInterface.getUniverse());
		}
	}
	else if (getHardwareType() == HARDWARE_ROCKPIS)
		writeTo("/sys/class/leds/rockpis:blue:user/brightness", "1");
}

void ManagementInterface::networkLoop(int sd) {
	unsigned int len;
	int num_bytes;
	struct sockaddr_in remote;
	char buffer_in[UDP_MAXBUFFERSIZE];

	len = sizeof(remote);

	while (1)
	{
		num_bytes = recvfrom(sd, buffer_in, UDP_MAXBUFFERSIZE, 0, (struct sockaddr*)&remote, &len);

		if (num_bytes >= 2)
		{
			if (buffer_in[0] == 0xE5) // Valid command
			{
				if (buffer_in[1] == 0x1) // Ping
				{
					char responseBuffer[2] = { 0xE6, 0x1 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);
				}
				else if (buffer_in[1] == 0x2) // Get software version
				{
					char responseBuffer[20] = { 0 };
					responseBuffer[0] = 0xE6;
					responseBuffer[1] = 0x2;
					strncpy(responseBuffer + 2, softwareVersion, 10);
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);
				}
				else if (buffer_in[1] == 0x3) // Set name
				{
					char responseBuffer[2] = { 0xE6, 0x3 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					if (num_bytes > 3) // Name must not be empty
					{
						if (num_bytes > 22)
							num_bytes = 22; // Can't have longer name than 20 chars
						buffer_in[num_bytes] = '\0'; // Make sure we don't fuck up
						settingIdnHostname = std::string((char*)&buffer_in[2]);
						idnServer->setHostName((uint8_t*)settingIdnHostname.c_str(), settingIdnHostname.length() + 1);
						if (display)
						{
							display->SetDeviceName(settingIdnHostname);
						}

						try
						{
							mINI::INIFile file(settingsPath);
							mINI::INIStructure ini;
							if (!file.read(ini))
							{
								printf("WARNING: Could not find/open main settings file when setting new name.\n");
								continue;
							}
							ini["idn_server"]["name"] = settingIdnHostname;
							file.write(ini);
							sync();
						}
						catch (std::exception& ex)
						{
							printf("WARNING: Failed to save settings file with new name: %s.\n", ex.what());
							continue;
						}
					}
				}
				else if (buffer_in[1] == 0x4) // Get settings
				{
					char responseBuffer[UDP_MAXBUFFERSIZE] = { 0xE6, 0x4, 0, 1 };
					size_t msgSize = 4;

					try
					{
						std::ifstream file(settingsPath);
						if (!file.is_open())
						{
							printf("WARNING: Could not find/open main settings file during get settings file command.\n");
							responseBuffer[2] = 0;
							responseBuffer[3] = 2;
							msgSize = 4;
						}
						else
						{
							std::stringstream buffer;
							buffer << file.rdbuf();
							std::string settingsString = buffer.str();
							size_t settingsStringLength = settingsString.length() + 1;
							if (settingsStringLength > UDP_MAXBUFFERSIZE - 2)
							{
								settingsStringLength = UDP_MAXBUFFERSIZE - 3;
								responseBuffer[UDP_MAXBUFFERSIZE - 1] = '\0';
							}
							strncpy(responseBuffer + 2, settingsString.c_str(), settingsStringLength);
							msgSize = 2 + settingsStringLength;
						}
					}
					catch (std::exception& ex)
					{
						printf("WARNING: Other error during get settings file command: %s.\n", ex.what());
						responseBuffer[2] = 0;
						responseBuffer[3] = 3;
						msgSize = 4;
					}

					sendto(sd, &responseBuffer, msgSize, 0, (struct sockaddr*)&remote, len);
					continue;
				}
				else if (buffer_in[1] == 0x5) // Get program list
				{
					char responseBuffer[UDP_MAXBUFFERSIZE] = { 0xE6, 0x5, 0 };
					size_t msgSize = 3;

					try
					{
						std::string programListString = filePlayer.getProgramListString();
						strncpy(responseBuffer + 2, programListString.c_str(), UDP_MAXBUFFERSIZE - 3);
						msgSize = programListString.size() + 3;
					}
					catch (std::exception& ex)
					{
						printf("WARNING: Error during get program list command: %s.\n", ex.what());
						responseBuffer[2] = 0;
						msgSize = 3;
					}

					sendto(sd, &responseBuffer, msgSize, 0, (struct sockaddr*)&remote, len);
					continue;
				}
				else if (buffer_in[1] == 0x6) // Set/update program list
				{
					char responseBuffer[2] = { 0xE6, 0x6 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					try
					{
						if (num_bytes <= 2 || buffer_in[num_bytes - 1] != '\0')
							continue;

						std::string settingString;
						settingString.reserve(num_bytes - 2);
						settingString.append(buffer_in + 2);

						filePlayer.updateProgramListFromString(settingString);
					}
					catch (std::exception& ex)
					{
						printf("WARNING: Error during set/update program list command: %s.\n", ex.what());
					}

					continue;
				}
				else if (buffer_in[1] == 0x7) // Set/update settings
				{
					char responseBuffer[2] = { 0xE6, 0x7 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					try
					{
						if (num_bytes <= 2 || buffer_in[num_bytes - 1] != '\0')
							continue;

						std::string settingString;
						settingString.reserve(num_bytes - 2);
						settingString.append(buffer_in + 2);

						std::ofstream tempFile(settingsPath + "_new");
						tempFile << settingString;
						tempFile.close();
						sync();

						// Try to open the temp file to check whether it's a valid INI file
						mINI::INIFile file(settingsPath + "_new");
						mINI::INIStructure ini;
						if (!file.read(ini))
						{
							printf("WARNING: Could not find/open temp settings file during set settings command.\n");
							continue;
						}

						std::filesystem::rename(settingsPath + "_new", settingsPath);
					}
					catch (std::exception& ex)
					{
						printf("WARNING: Failed to save settings file after set settings command: %s.\n", ex.what());
						continue;
					}
				}
				else if (buffer_in[1] == 0x08) // Stop button
				{
					char responseBuffer[2] = { 0xE6, 0x08 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					emitEscButtonPressed();

					continue;
				}
				else if (buffer_in[1] == 0x09) // Play button
				{
					char responseBuffer[2] = { 0xE6, 0x09 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					emitEnterButtonPressed();

					continue;
				}
				else if (buffer_in[1] == 0x10) // Up button
				{
					char responseBuffer[2] = { 0xE6, 0x10 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					emitUpButtonPressed();

					continue;
				}
				else if (buffer_in[1] == 0x11) // Down button
				{
					char responseBuffer[2] = { 0xE6, 0x11 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					emitDownButtonPressed();

					continue;
				}
				else if (buffer_in[1] == 0x12) // Get status
				{
					char responseBuffer[128] = { 0 };
					responseBuffer[0] = 0xE6;
					responseBuffer[1] = 0x12;
					responseBuffer[2] = (char)currentMode.load();
					strncpy(responseBuffer + 10, filePlayer.getCurrentProgramName().c_str(), 100);
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					continue;
				}
				else if (buffer_in[1] == 0x13) // Play file
				{
					char success = 0;
					size_t nameLength = strnlen(&buffer_in[2], num_bytes - 2);
					if (nameLength > 0 && nameLength < (num_bytes - 2))
					{
						std::string programName(&buffer_in[2]);
						if (filePlayer.programs.count(programName) >= 1)
						{ 
							if (requestOutput(OUTPUT_MODE_FILE))
							{
								filePlayer.playFile(programName);
							}
							else
								success = -1;
						}
					}
					char responseBuffer[3] = { 0 };
					responseBuffer[0] = 0xE6;
					responseBuffer[1] = 0x13;
					responseBuffer[2] = success;
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);
					continue;
				}
				else if (buffer_in[1] == 0xF0) // Stop/lock output, can be used as emergency stop
				{
					char responseBuffer[2] = { 0xE6, 0xF0 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					/*for (auto& device : devices) // Todo force more immediate stop instead of waiting for chunk to finish
					{
						device->stop(true);
					}*/
					requestOutput(OUTPUT_MODE_FORCESTOP);

					continue;
				}
				else if (buffer_in[1] == 0xF1) // Unlock output, to allow output again after a stop/lock command
				{
					char responseBuffer[2] = { 0xE6, 0xF1 };
					sendto(sd, &responseBuffer, sizeof(responseBuffer), 0, (struct sockaddr*)&remote, len);

					relinquishOutput(OUTPUT_MODE_FORCESTOP);

					continue;
				}
			}
		}

		struct timespec delay, dummy; // Prevents hogging 100% CPU use
		delay.tv_sec = 0;
		delay.tv_nsec = 500000;
		nanosleep(&delay, &dummy);
	}
}

void ManagementInterface::mountUsbDrive()
{
	// The reason we don't let linux automatically mount drives at boot is that if the drive does not exist, checking for files takes way too long and
	// there isn't a way to reduce the timeout as far as I see. It's better to copy all files locally anyway to prevent issues with plugging out the drive
	// when files are being played etc.

	const char* FSTypes[5] = { "vfat", "fuse", "ntfs", "ext4", "btrfs" };
	bool success = false;
	for (int i = 0; i < 5; i++)
	{
		if (mount("/dev/sda1", usbDrivePath.c_str(), FSTypes[i], MS_NOATIME, "uid=1000,gid=1000") != 0)
		{
			success = true;
			printf("Mounted USB drive with fs %s\n", FSTypes[i]);
			break;
		}
	}
	if (!success)
	{
		printf("Didn't find a USB drive\n");
		return;
	}

	usleep(500000);

	try
	{
		if (!std::filesystem::is_empty(usbDrivePath))
			usbDriveMounted = true;
		else
			unmountUsbDrive();
	}
	catch (std::filesystem::filesystem_error)
	{
		unmountUsbDrive();
		return;
	}
}

void ManagementInterface::unmountUsbDrive()
{
	usbDriveMounted = false;

	if (umount(usbDrivePath.c_str()) != 0) 
	{
		printf("Failed to unmount USB drive\n");
	}
}

void ManagementInterface::emitEnterButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Enter button. Current menu %d\n", currentMenu);
#endif

	relinquishOutput(OUTPUT_MODE_FORCESTOP);

	if (display)
	{
		if (currentMenu == Menus::MainMenu)
		{
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				currentMenu = Menus::FilePlayerMenu;
				display->MenuGotoFilePlayer(filePlayer.getCurrentOrderedProgramList());
			}
			else if (selection == 1)
			{
				currentMenu = Menus::AppsMenu;
				std::vector<std::string> appNames;
				for (auto& app : appsHandler.getInstalledAppList())
					appNames.push_back(app.name);
				display->MenuGotoApps(appNames);
			}
			else if (selection == 2)
			{
				currentMenu = Menus::InformationMenu;
				display->MenuGotoInformation();
			}
			else if (selection == 3)
			{
				currentMenu = Menus::SettingsMenu;
				display->MenuGotoSettings();
			}
		}
		else if (currentMenu == Menus::FilePlayerMenu)
		{
			if (!filePlayer.programs.empty())
			{
				std::string newFile = display->MenuGetSelectedFile();

				std::string _currentProgramName = filePlayer.getCurrentProgramName();

				if (newFile != _currentProgramName)
					filePlayer.playFile(newFile);
				else
					filePlayer.playButtonPress();
			}
		}
		else if (currentMenu == Menus::SettingsMenu)
		{
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				currentMenu = Menus::SettingsWiredNetworkMenu;
				display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				currentMenu = Menus::SettingsWifiNetworkMenu;
				display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 2)
			{
				currentMenu = Menus::SettingsDacName;
				//display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 3)
			{
				currentMenu = Menus::SettingsDmxMenu;
				display->MenuGotoSettingsDmx();
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkMenu)
		{
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				currentMenu = Menus::SettingsWiredNetworkIpMethod;
				display->MenuGotoSettingsWiredNetworkIpMethod();
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkIpMethod)
		{
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				// Todo select auto IP, ask for confirm
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//display->MenuGotoSettingsWiredNetworkIpMethod();
			}
			if (selection == 1)
			{
				currentMenu = Menus::SettingsWiredNetworkIpAddress;
				int dummy;
				struct in_addr ipAddr;
				if (	settingsWiredIpAddr.length() >= 8 && (inet_pton(AF_INET, settingsWiredIpAddr.c_str(), &ipAddr) == 1))
				{
					display->MenuGotoSettingsWiredNetworkIpAddress(ipAddr.s_addr);
				}
				else
				{
					inet_pton(AF_INET, "192.168.0.254", &ipAddr); // default
					display->MenuGotoSettingsWiredNetworkIpAddress(ipAddr.s_addr);
				}
			}
		}
		else if (currentMenu == Menus::SettingsWiredNetworkIpAddress)
		{
			display->MenuButtonEnter();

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
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 2)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 3)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
			}
		}
		else if (currentMenu == Menus::SettingsDacName)
		{
			// todo
		}
		else if (currentMenu == Menus::SettingsDmxMenu)
		{
			// todo
			int selection = display->MenuGetSelection();
			if (selection == 0)
			{
				//currentMenu = Menus::SettingsWiredNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
			}
			else if (selection == 1)
			{
				//currentMenu = Menus::SettingsWifiNetworkMenu;
				//display->MenuGotoSettingsWiredNetwork();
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

void ManagementInterface::emitEscButtonPressed()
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
			currentMenu = Menus::SettingsMenu;
			display->MenuGotoSettings();
		}
		else if (
		currentMenu == Menus::SettingsWiredNetworkIpMethod || 
		currentMenu == Menus::SettingsWiredNetworkIpAddress)
		{
			currentMenu = Menus::SettingsWiredNetworkMenu;
			display->MenuGotoSettingsWiredNetwork();
		}
		else
		{
			// Any other menu just goes back to main
			playButtonPresses = 0;
			filePlayer.stopButtonPress();
			currentMenu = Menus::MainMenu;
			display->MenuGotoMain();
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

void ManagementInterface::emitUpButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Up button\n");
#endif

	filePlayer.upButtonPress();
	if (display)
		display->MenuButtonUp();
}

void ManagementInterface::emitDownButtonPressed()
{
#ifdef DEBUGOUTPUT
	printf("Down button\n");
#endif

	filePlayer.downButtonPress();
	if (display)
		display->MenuButtonDown();
}

ConnectionInfo ManagementInterface::getNetworkConnectionInfo(const std::string& connection_name)
{
	ConnectionInfo info;

	//printf("checking %s\n", connection_name.c_str());

	if (!client)
		return info;

	const GPtrArray* active_connections = nm_client_get_active_connections(client);

	if (!active_connections)
		return info;

	for (guint i = 0; i < active_connections->len; i++)
	{
		auto* activeConnection = NM_ACTIVE_CONNECTION(g_ptr_array_index(active_connections, i));

		const char* name = nm_active_connection_get_id(activeConnection);

		//printf("comparing %s == %s, %d\n", connection_name.c_str(), name, connection_name != name);

		if (!name || connection_name != name)
			continue;

		//printf("found match\n");

		// We found the connection we're interested in.
		if (nm_active_connection_get_state(activeConnection) != NM_ACTIVE_CONNECTION_STATE_ACTIVATED)
		{
			//printf("connection state is not activated\n");
			return info;
		}

		// Get the IP configuration from the active connection itself.
		NMIPConfig* ip4 = nm_active_connection_get_ip4_config(activeConnection);

		if (!ip4)
		{
			//printf("no ipv4 config\n");
			return info;
		}

		const GPtrArray* addresses = nm_ip_config_get_addresses(ip4);

		if (!addresses || addresses->len == 0)
		{
			//printf("no addresses\n");
			return info;
		}

		const char* linkLocalAddress = nullptr;

		// Look through all IPv4 addresses.
		for (guint j = 0; j < addresses->len; j++)
		{
			NMIPAddress* addr = static_cast<NMIPAddress*>(g_ptr_array_index(addresses, j));

			const char* ip = nm_ip_address_get_address(addr);

			//printf("checking address %s\n", ip);

			if (!ip)
				continue;

			// Remember link-local, but prefer a normal IPv4 address.
			if (g_str_has_prefix(ip, "169.254."))
			{
				//printf("link local temp found\n");
				linkLocalAddress = ip;
				continue;
			}

			info.connected = true;
			info.ipAddress = ip;
			info.ipSubnetCidr = nm_ip_address_get_prefix(addr);
			//printf("normal found\n");
			return info;
		}

		// No normal IPv4 address, but we have an IPv4 link-local address.
		if (linkLocalAddress)
		{
			//printf("link local found\n");
			info.connected = true;
			info.ipAddress = linkLocalAddress;
			info.ipSubnetCidr = 16;
		}

		//printf("return end of matched connection\n");
		return info;
	}

	//printf("return, no matching connection found\n");
	return info;
}

void ManagementInterface::stopAndClean()
{
	if (getHardwareType() == HARDWARE_ROCKPIS)
		writeTo("/sys/class/leds/rockpis:blue:user/trigger", "heartbeat");
	// Todo indicate on display a reboot
	unmountUsbDrive();
	filePlayer.stop();
	olaInterface.close();
}

int ManagementInterface::writeTo(const char* file, const char* data)
{
	int fd = open(file, O_WRONLY);
	if (fd < 0)
		return -1;

	size_t numBytes = strlen(data) + 1;
	ssize_t written = write(fd, data, numBytes);
	if (written == numBytes)
	{
		close(fd);
		return 0;
	}
	else
	{
		close(fd);
		perror("writeTo");
		return -1;
	}
}

/// <summary>
/// Starts a thread which listens to commands over UDP, such as ping requests.
/// </summary>
/// <returns></returns>
void* ManagementInterface::networkThreadEntry() {
	printf("Starting network thread in management class\n");

	usleep(500000);

	// Setup socket
	int ld;
	struct sockaddr_in sockaddr;
	unsigned int length;

	if ((ld = socket(PF_INET, SOCK_DGRAM, 0)) < 0) {
		printf("Problem creating socket\n");
		exit(1);
	}

	sockaddr.sin_family = AF_INET;
	sockaddr.sin_addr.s_addr = htonl(INADDR_ANY);
	sockaddr.sin_port = htons(MANAGEMENT_PORT);

	if (bind(ld, (struct sockaddr*)&sockaddr, sizeof(sockaddr)) < 0) 
	{
		printf("Problem binding\n");
		exit(0);
	}

	// Set Socket Timeout
	// This allows to react on cancel requests by control thread every 3ms
	struct timeval timeout;
	timeout.tv_sec = 0;
	timeout.tv_usec = 3000;

	if (setsockopt(ld, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeout, sizeof(timeout)) < 0)
		printf("setsockopt failed\n");

	if (setsockopt(ld, SOL_SOCKET, SO_SNDTIMEO, (char*)&timeout, sizeof(timeout)) < 0)
		printf("setsockopt failed\n");

	networkLoop(ld);

	close(ld);


	return NULL;
}

void* ManagementInterface::keyboardThreadEntry() {
	printf("Starting keyboard/button handling thread in management class\n");

	const char* keyboardDev = "/dev/input/event0";
	int keyboardFd = open(keyboardDev, O_RDONLY);
	if (keyboardFd < 0) {
		printf("WARNING: failed to open keyboard, buttons will not work");
		return NULL; // Todo retry?
	}

	auto lastPlayButtonPressedTime = std::chrono::steady_clock::now();
	struct input_event event;
	while (true) 
	{
		ssize_t bytesRead = read(keyboardFd, &event, sizeof(event));
		if (bytesRead == (ssize_t)sizeof(event) && event.type == EV_KEY)
		{
			if (event.code == KEY_ENTER) 
			{
				if (event.value == 1)
				{
					// play key pressed, check how long it is held to determine button function
					lastPlayButtonPressedTime = std::chrono::steady_clock::now();
				}
				else if (event.value == 0)
				{
					if (std::chrono::steady_clock::now() - lastPlayButtonPressedTime > std::chrono::milliseconds(400))
						emitEscButtonPressed();
					else
						emitEnterButtonPressed();
				}
				continue;
			}
			else if (event.code == KEY_UP && event.value == 1)
			{
				emitUpButtonPressed();
				continue;
			}
			else if (event.code == KEY_DOWN && event.value == 1)
			{
				emitDownButtonPressed();
				continue;
			}
		}
	}
	if (keyboardFd >= 0)
		close(keyboardFd);
	return NULL;
}

void* ManagementInterface::statusInfoThreadEntry()
{
	GError* error = nullptr;
	client = nm_client_new(nullptr, &error);
	if (error)
		printf("libnm client creation error: %s\n", error->message);

	bool hasInited = false;

	if (!display)
		return nullptr;

	std::this_thread::sleep_for(std::chrono::seconds(5)); // Let NM initialize fully

	printf("Starting status info update thread in management class\n");

	const std::string ethernetConnectionId = std::string("Wired connection 1");
	const std::string wifiConnectionId = std::string("Wifi connection 1");
	const std::string fallbackEthernetConnectionId = std::string("Wired connection fallback");

	while (true)
	{
		g_main_context_iteration(nullptr, FALSE);

		if (hasInited && currentMenu != Menus::InformationMenu)
		{
			std::this_thread::sleep_for(std::chrono::seconds(5));
		}

		//NMState nmstate = nm_client_get_state(client);
		//printf("NMclient state: %d\n", nmstate);

		std::string ethernetIpAddr = "";
		std::string wifiIpAddr = "";

		ConnectionInfo ethernetConnectionInfo = getNetworkConnectionInfo(ethernetConnectionId);
		if (ethernetConnectionInfo.connected && !ethernetConnectionInfo.ipAddress.empty())
		{
			ethernetIpAddr = ethernetConnectionInfo.ipAddress;
			hasInited = true;
		}
		else
		{
			ConnectionInfo fallbackEthernetConnectionInfo = getNetworkConnectionInfo(fallbackEthernetConnectionId);
			if (fallbackEthernetConnectionInfo.connected)
			{
				ethernetIpAddr = fallbackEthernetConnectionInfo.ipAddress;
				hasInited = true;
			}
		}

		ConnectionInfo wifiConnectionInfo = getNetworkConnectionInfo(wifiConnectionId);
		if (wifiConnectionInfo.connected)
		{
			wifiIpAddr = wifiConnectionInfo.ipAddress;
			hasInited = true;
		}

		display->SetIpAddrEthernet(ethernetIpAddr, ethernetConnectionInfo.ipSubnetCidr);
		display->SetIpAddrWiFi(wifiIpAddr, wifiConnectionInfo.ipSubnetCidr);

		//printf("updated %s %s\n", ethernetIpAddr.c_str(), wifiIpAddr.c_str());

		display->SetDmxAddress(olaInterface.getChannelOffset(), olaInterface.getUniverse());

		std::this_thread::sleep_for(std::chrono::seconds(1));
	}

	return nullptr;
}



/*void ManagementInterface::setMode(unsigned int _mode)
{
	if (mode == _mode || _mode > OUTPUT_MODE_MAX)
		return;

	mode = _mode;
	
	// todo turn on and off modules
}

int ManagementInterface::getMode()
{
	return mode;
}*/

int ManagementInterface::hardwareType = -1;

int ManagementInterface::getHardwareType()
{
	if (hardwareType < 0)
	{
		struct utsname unameData;
		if (uname(&unameData) == 0)
		{
			if (strstr(unameData.nodename, "heliospro2") != NULL)
				hardwareType = HARDWARE_V2;
			else if (strstr(unameData.nodename, "heliospro") != NULL || strstr(unameData.nodename, "rock-s0") != NULL)
				hardwareType = HARDWARE_ROCKS0;
			else if (strstr(unameData.nodename, "rockpi-s") != NULL)
				hardwareType = HARDWARE_ROCKPIS;
			else
				hardwareType = HARDWARE_UNKNOWN;
		}
		else
			hardwareType = -1;
	}

	return hardwareType;
}

bool ManagementInterface::requestOutput(int outputMode)
{
	if (outputMode < 0 || outputMode > OUTPUT_MODE_MAX)
		return false;

	int _currentMode = currentMode.load();

	if (_currentMode != outputMode)
	{
		int currentPriority = (_currentMode >= 0) ? modePriority[_currentMode] : -1;
		int newPriority = modePriority[outputMode];
		if (newPriority <= 0 || currentPriority >= newPriority)
			return false;
	}
	else
		return true;

	printf("Switching output to mode %d\n", outputMode);

	currentMode.store(outputMode);

	if (getHardwareType() == HARDWARE_V2)
	{
		if (outputMode == OUTPUT_MODE_IDN)
		{
			writeTo("/sys/class/leds/heliospro:green:output1/brightness", "1");
			writeTo("/sys/class/leds/heliospro:red:output2/brightness", "0");
		}
		else if (outputMode == OUTPUT_MODE_USB)
		{
			writeTo("/sys/class/leds/heliospro:green:output1/brightness", "0");
			writeTo("/sys/class/leds/heliospro:red:output2/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_FILE)
		{
			writeTo("/sys/class/leds/heliospro:green:output1/brightness", "1");
			writeTo("/sys/class/leds/heliospro:red:output2/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_DMX)
		{
			writeTo("/sys/class/leds/heliospro:green:output1/brightness", "1");
			writeTo("/sys/class/leds/heliospro:red:output2/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_FORCESTOP)
		{
			writeTo("/sys/class/leds/heliospro:green:output1/brightness", "0");
			writeTo("/sys/class/leds/heliospro:red:output2/brightness", "0");
		}
	}
	else if (getHardwareType() == HARDWARE_ROCKS0)
	{
		if (outputMode == OUTPUT_MODE_IDN)
		{
			writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "1");
			writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "0");
		}
		else if (outputMode == OUTPUT_MODE_USB)
		{
			writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "0");
			writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_FILE)
		{
			writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "1");
			writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_DMX)
		{
			writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "1");
			writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "1");
		}
		else if (outputMode == OUTPUT_MODE_FORCESTOP)
		{
			writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "0");
			writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "0");
		}
	}

	if (display)
	{
		display->SetMode(outputMode);
	}

	return true;
}

void ManagementInterface::relinquishOutput(int outputMode)
{
	int _currentMode = currentMode.load();

	if (_currentMode != outputMode)
		return;

	printf("Stopping output in mode %d\n", _currentMode);

	if (getHardwareType() == HARDWARE_V2)
	{
		writeTo("/sys/class/leds/heliospro:green:output1/brightness", "0");
		writeTo("/sys/class/leds/heliospro:red:output2/brightness", "0");
	}
	else if (getHardwareType() == HARDWARE_ROCKS0)
	{
		writeTo("/sys/class/leds/rock-s0:green:user3/brightness", "0");
		writeTo("/sys/class/leds/rock-s0:red:user4/brightness", "0");
	}

	currentMode.store(-1);

	if (display)
	{
		display->SetMode(-1);
	}

	return;
}

void* keyboardThreadFunction(void* args) 
{
	ManagementInterface* management = (ManagementInterface*)args;
	management->keyboardThreadEntry();
	return nullptr;
}

void* statusInfoThreadFunction(void* args)
{
	ManagementInterface* management = (ManagementInterface*)args;
	management->statusInfoThreadEntry();
	return nullptr;
}
