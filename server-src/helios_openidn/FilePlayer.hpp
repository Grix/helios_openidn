#pragma once

#include "shared/ODFTools.hpp" //logError()
#include "shared/types.h"
#include "server/idn-stream.h"
#include "output/IdtfDecoder.hpp"
#include "output/RTLaproGraphOut.hpp"
#include "shared/DACHWInterface.hpp"
#include "output/V1LaproGraphOut.hpp"
#include "ini.hpp"
#include "EffectFilter.hpp"
#include <string>
#include <map>
#include <cstring>
#include <queue>
#include <cmath>
#include <mutex>
#include <dirent.h>
#include <sys/types.h>
#include <filesystem>
#include <atomic>
#include <random>
#include <variant>

#define FILEPLAYER_MODE_REPEAT 0
#define FILEPLAYER_MODE_ONCE 1
#define FILEPLAYER_MODE_NEXT 2
#define FILEPLAYER_MODE_SHUFFLE 3

#define FILEPLAYER_STATE_STOP 0
#define FILEPLAYER_STATE_PAUSE 1
#define FILEPLAYER_STATE_PLAY 2

#define FILEPLAYER_PARAM_SPEEDTYPE_PPS 0
#define FILEPLAYER_PARAM_SPEEDTYPE_FPS 1

class FilePlayer
{
public:

	typedef struct FileParameters
	{
		int speedType = FILEPLAYER_PARAM_SPEEDTYPE_PPS;
		double speed = 30000;
        unsigned int numRepetitions = 1;
		bool ignore = false;
		int palette = 0;
	} FileParameters;

    typedef struct IldaFile
    {
        std::filesystem::path filePath;
        FileParameters parameters;
        int errorCode = 0;
    } IldaFile;

    typedef struct Program
    {
        std::filesystem::path filePath;
        std::vector<IldaFile> files;
        int dmxIndex = -1;
    } Program;

    typedef struct QueuedChunk
    {
        std::vector<ISPDB25Point> buffer;  // Todo reuse buffers, avoid memory allocation
        unsigned int pps;
    } QueuedChunk;

    typedef struct QueuedFrame
    {
        std::vector<std::shared_ptr<QueuedChunk>> chunks;
        double durationMs;
    } QueuedFrame;

	bool autoplay = false;
    bool handleMissingPrg = true;
    std::map<std::string, Program> programs;
    std::map<uint16_t, std::string> programsDmxIndexed;
    std::vector<std::string> programsAlphabeticSort;
    std::vector<std::string> programsRandomSort;
	std::atomic_int mode;
    std::atomic_int state;
	FileParameters defaultParameters;
    const std::string localFileDirectory = "/home/laser/library/";
    const std::string usbFileDirectory = "/media/usbdrive/";

    FilePlayer();

	void startup();
	void start();
	void stop();
	void pause();
    void playFile(std::string filename); // if name is empty, play random
    void playFileByDmxId(uint16_t dmxId);
    int playFileInnerJob(std::string filename, int fileJob);
    void outputLoop();
    void playButtonPress();
    void stopButtonPress();
    void upButtonPress();
    void downButtonPress();
    void readSettings(mINI::INIStructure ini);
    void buildProgramMap();
    std::string getProgramListString();
    void updateProgramListFromString(std::string settingString);
    std::vector<std::string> getCurrentOrderedProgramList();
    std::string getCurrentProgramName();
    void setCurrentProgramName(std::string name);

private:

    #define ILDACOLOR(r, g, b)      (((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF))

    int checkEOF(FILE* file, const char* debugText);
    uint16_t readShort(FILE* file);
    bool hasIldExtension(const std::string& name);
    bool hasPrgExtension(const std::string& name);
    std::string nextAlphabeticalProgram(const std::string& previousProgramName, bool reverseOrder);
    std::string nextRandomProgram(const std::string& previousProgramName);
    std::string getDirectory(const std::string& filepath);
    std::string getFilename(const std::string& filepath);
    void parsePrgFile(const std::filesystem::directory_entry& fileEntry);
    void parseIldFile(const std::filesystem::directory_entry& fileEntry);
    void doFileEndAction(bool dontAttemptRepeat, bool isDmx);
    void savePrgFile(const std::string& name);
    bool hasEnoughBufferedFileQueue();

    std::deque<std::shared_ptr<QueuedFrame>> queue;
    std::atomic_int fileJob;
    pthread_t outputThread = 0;
    pthread_t playFileThread = 0;
    std::mutex threadLock;
    bool hasStarted = false;
    std::atomic_bool isDmxControlled;
    const double minimumQueueDurationMs = 500;
    std::mutex currentProgramNameLock;
    std::string currentProgramName = "";

    unsigned long customPalette[256];
    unsigned long ildaDefaultPalette[256] =      // LFI / Aura Technologies
    {
        ILDACOLOR(255, 0,   0),                         // Red
        ILDACOLOR(255, 16,  0),
        ILDACOLOR(255, 32,  0),
        ILDACOLOR(255, 48,  0),
        ILDACOLOR(255, 64,  0),
        ILDACOLOR(255, 80,  0),
        ILDACOLOR(255, 96,  0),
        ILDACOLOR(255, 112, 0),
        ILDACOLOR(255, 128, 0),
        ILDACOLOR(255, 144, 0),
        ILDACOLOR(255, 160, 0),
        ILDACOLOR(255, 176, 0),
        ILDACOLOR(255, 192, 0),
        ILDACOLOR(255, 208, 0),
        ILDACOLOR(255, 224, 0),
        ILDACOLOR(255, 240, 0),
        ILDACOLOR(255, 255, 0),                         // Yellow
        ILDACOLOR(224, 255, 0),
        ILDACOLOR(192, 255, 0),
        ILDACOLOR(160, 255, 0),
        ILDACOLOR(128, 255, 0),
        ILDACOLOR(96,  255, 0),
        ILDACOLOR(64,  255, 0),
        ILDACOLOR(32,  255, 0),
        ILDACOLOR(0,   255, 0),                         // Green
        ILDACOLOR(0,   255, 36),
        ILDACOLOR(0,   255, 73),
        ILDACOLOR(0,   255, 109),
        ILDACOLOR(0,   255, 146),
        ILDACOLOR(0,   255, 182),
        ILDACOLOR(0,   255, 219),
        ILDACOLOR(0,   255, 255),                       // Cyan
        ILDACOLOR(0,   227, 255),
        ILDACOLOR(0,   198, 255),
        ILDACOLOR(0,   170, 255),
        ILDACOLOR(0,   142, 255),
        ILDACOLOR(0,   113, 255),
        ILDACOLOR(0,   85,  255),
        ILDACOLOR(0,   56,  255),
        ILDACOLOR(0,   28,  255),
        ILDACOLOR(0,   0,   255),                       // Blue
        ILDACOLOR(32,  0,   255),
        ILDACOLOR(64,  0,   255),
        ILDACOLOR(96,  0,   255),
        ILDACOLOR(128, 0,   255),
        ILDACOLOR(160, 0,   255),
        ILDACOLOR(192, 0,   255),
        ILDACOLOR(224, 0,   255),
        ILDACOLOR(255, 0,   255),                       // Magenta
        ILDACOLOR(255, 32,  255),
        ILDACOLOR(255, 64,  255),
        ILDACOLOR(255, 96,  255),
        ILDACOLOR(255, 128, 255),
        ILDACOLOR(255, 160, 255),
        ILDACOLOR(255, 192, 255),
        ILDACOLOR(255, 224, 255),
        ILDACOLOR(255, 255, 255),                       // White
        ILDACOLOR(255, 224, 224),
        ILDACOLOR(255, 192, 192),
        ILDACOLOR(255, 160, 160),
        ILDACOLOR(255, 128, 128),
        ILDACOLOR(255, 96,  96),
        ILDACOLOR(255, 64,  64),
        ILDACOLOR(255, 32,  32),

        // Unused index entries. Set grey for debuggung
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(64,  64,  64),
    };

    unsigned long ildaStandardPalette[256] =     // ILDA color palette standard (obsolete)
    {
        ILDACOLOR(0,   0,   0),
        ILDACOLOR(255, 255, 255),
        ILDACOLOR(255, 0,   0),
        ILDACOLOR(255, 255, 0),
        ILDACOLOR(0,   255, 0),
        ILDACOLOR(0,   255, 255),
        ILDACOLOR(0,   0,   255),
        ILDACOLOR(255, 0,   255),
        ILDACOLOR(255, 128, 128),
        ILDACOLOR(255, 140, 128),
        ILDACOLOR(255, 151, 128),
        ILDACOLOR(255, 163, 128),
        ILDACOLOR(255, 174, 128),
        ILDACOLOR(255, 186, 128),
        ILDACOLOR(255, 197, 128),
        ILDACOLOR(255, 209, 128),
        ILDACOLOR(255, 220, 128),
        ILDACOLOR(255, 232, 128),
        ILDACOLOR(255, 243, 128),
        ILDACOLOR(255, 255, 128),
        ILDACOLOR(243, 255, 128),
        ILDACOLOR(232, 255, 128),
        ILDACOLOR(220, 255, 128),
        ILDACOLOR(209, 255, 128),
        ILDACOLOR(197, 255, 128),
        ILDACOLOR(186, 255, 128),
        ILDACOLOR(174, 255, 128),
        ILDACOLOR(163, 255, 128),
        ILDACOLOR(151, 255, 128),
        ILDACOLOR(140, 255, 128),
        ILDACOLOR(128, 255, 128),
        ILDACOLOR(128, 255, 140),
        ILDACOLOR(128, 255, 151),
        ILDACOLOR(128, 255, 163),
        ILDACOLOR(128, 255, 174),
        ILDACOLOR(128, 255, 186),
        ILDACOLOR(128, 255, 197),
        ILDACOLOR(128, 255, 209),
        ILDACOLOR(128, 255, 220),
        ILDACOLOR(128, 255, 232),
        ILDACOLOR(128, 255, 243),
        ILDACOLOR(128, 255, 255),
        ILDACOLOR(128, 243, 255),
        ILDACOLOR(128, 232, 255),
        ILDACOLOR(128, 220, 255),
        ILDACOLOR(128, 209, 255),
        ILDACOLOR(128, 197, 255),
        ILDACOLOR(128, 186, 255),
        ILDACOLOR(128, 174, 255),
        ILDACOLOR(128, 163, 255),
        ILDACOLOR(128, 151, 255),
        ILDACOLOR(128, 140, 255),
        ILDACOLOR(128, 128, 255),
        ILDACOLOR(140, 128, 255),
        ILDACOLOR(151, 128, 255),
        ILDACOLOR(163, 128, 255),
        ILDACOLOR(174, 128, 255),
        ILDACOLOR(186, 128, 255),
        ILDACOLOR(197, 128, 255),
        ILDACOLOR(209, 128, 255),
        ILDACOLOR(220, 128, 255),
        ILDACOLOR(232, 128, 255),
        ILDACOLOR(243, 128, 255),
        ILDACOLOR(255, 128, 255),
        ILDACOLOR(255, 128, 243),
        ILDACOLOR(255, 128, 232),
        ILDACOLOR(255, 128, 220),
        ILDACOLOR(255, 128, 209),
        ILDACOLOR(255, 128, 197),
        ILDACOLOR(255, 128, 186),
        ILDACOLOR(255, 128, 174),
        ILDACOLOR(255, 128, 163),
        ILDACOLOR(255, 128, 151),
        ILDACOLOR(255, 128, 140),
        ILDACOLOR(255, 0,   0),
        ILDACOLOR(255, 23,  0),
        ILDACOLOR(255, 46,  0),
        ILDACOLOR(255, 70,  0),
        ILDACOLOR(255, 93,  0),
        ILDACOLOR(255, 116, 0),
        ILDACOLOR(255, 139, 0),
        ILDACOLOR(255, 162, 0),
        ILDACOLOR(255, 185, 0),
        ILDACOLOR(255, 209, 0),
        ILDACOLOR(255, 232, 0),
        ILDACOLOR(255, 255, 0),
        ILDACOLOR(232, 255, 0),
        ILDACOLOR(209, 255, 0),
        ILDACOLOR(185, 255, 0),
        ILDACOLOR(162, 255, 0),
        ILDACOLOR(139, 255, 0),
        ILDACOLOR(116, 255, 0),
        ILDACOLOR(93,  255, 0),
        ILDACOLOR(70,  255, 0),
        ILDACOLOR(46,  255, 0),
        ILDACOLOR(23,  255, 0),
        ILDACOLOR(0,   255, 0),
        ILDACOLOR(0,   255, 23),
        ILDACOLOR(0,   255, 46),
        ILDACOLOR(0,   255, 70),
        ILDACOLOR(0,   255, 93),
        ILDACOLOR(0,   255, 116),
        ILDACOLOR(0,   255, 139),
        ILDACOLOR(0,   255, 162),
        ILDACOLOR(0,   255, 185),
        ILDACOLOR(0,   255, 209),
        ILDACOLOR(0,   255, 232),
        ILDACOLOR(0,   255, 255),
        ILDACOLOR(0,   232, 255),
        ILDACOLOR(0,   209, 255),
        ILDACOLOR(0,   185, 255),
        ILDACOLOR(0,   162, 255),
        ILDACOLOR(0,   139, 255),
        ILDACOLOR(0,   116, 255),
        ILDACOLOR(0,   93,  255),
        ILDACOLOR(0,   70,  255),
        ILDACOLOR(0,   46,  255),
        ILDACOLOR(0,   23,  255),
        ILDACOLOR(0,   0,   255),
        ILDACOLOR(23,  0,   255),
        ILDACOLOR(46,  0,   255),
        ILDACOLOR(70,  0,   255),
        ILDACOLOR(93,  0,   255),
        ILDACOLOR(116, 0,   255),
        ILDACOLOR(139, 0,   255),
        ILDACOLOR(162, 0,   255),
        ILDACOLOR(185, 0,   255),
        ILDACOLOR(209, 0,   255),
        ILDACOLOR(232, 0,   255),
        ILDACOLOR(255, 0,   255),
        ILDACOLOR(255, 0,   232),
        ILDACOLOR(255, 0,   209),
        ILDACOLOR(255, 0,   185),
        ILDACOLOR(255, 0,   162),
        ILDACOLOR(255, 0,   139),
        ILDACOLOR(255, 0,   116),
        ILDACOLOR(255, 0,   93),
        ILDACOLOR(255, 0,   70),
        ILDACOLOR(255, 0,   46),
        ILDACOLOR(255, 0,   23),
        ILDACOLOR(128, 0,   0),
        ILDACOLOR(128, 12,  0),
        ILDACOLOR(128, 23,  0),
        ILDACOLOR(128, 35,  0),
        ILDACOLOR(128, 47,  0),
        ILDACOLOR(128, 58,  0),
        ILDACOLOR(128, 70,  0),
        ILDACOLOR(128, 81,  0),
        ILDACOLOR(128, 93,  0),
        ILDACOLOR(128, 105, 0),
        ILDACOLOR(128, 116, 0),
        ILDACOLOR(128, 128, 0),
        ILDACOLOR(116, 128, 0),
        ILDACOLOR(105, 128, 0),
        ILDACOLOR(93,  128, 0),
        ILDACOLOR(81,  128, 0),
        ILDACOLOR(70,  128, 0),
        ILDACOLOR(58,  128, 0),
        ILDACOLOR(47,  128, 0),
        ILDACOLOR(35,  128, 0),
        ILDACOLOR(23,  128, 0),
        ILDACOLOR(12,  128, 0),
        ILDACOLOR(0,   128, 0),
        ILDACOLOR(0,   128, 12),
        ILDACOLOR(0,   128, 23),
        ILDACOLOR(0,   128, 35),
        ILDACOLOR(0,   128, 47),
        ILDACOLOR(0,   128, 58),
        ILDACOLOR(0,   128, 70),
        ILDACOLOR(0,   128, 81),
        ILDACOLOR(0,   128, 93),
        ILDACOLOR(0,   128, 105),
        ILDACOLOR(0,   128, 116),
        ILDACOLOR(0,   128, 128),
        ILDACOLOR(0,   116, 128),
        ILDACOLOR(0,   105, 128),
        ILDACOLOR(0,   93,  128),
        ILDACOLOR(0,   81,  128),
        ILDACOLOR(0,   70,  128),
        ILDACOLOR(0,   58,  128),
        ILDACOLOR(0,   47,  128),
        ILDACOLOR(0,   35,  128),
        ILDACOLOR(0,   23,  128),
        ILDACOLOR(0,   12,  128),
        ILDACOLOR(0,   0,   128),
        ILDACOLOR(12,  0,   128),
        ILDACOLOR(23,  0,   128),
        ILDACOLOR(35,  0,   128),
        ILDACOLOR(47,  0,   128),
        ILDACOLOR(58,  0,   128),
        ILDACOLOR(70,  0,   128),
        ILDACOLOR(81,  0,   128),
        ILDACOLOR(93,  0,   128),
        ILDACOLOR(105, 0,   128),
        ILDACOLOR(116, 0,   128),
        ILDACOLOR(128, 0,   128),
        ILDACOLOR(128, 0,   116),
        ILDACOLOR(128, 0,   105),
        ILDACOLOR(128, 0,   93),
        ILDACOLOR(128, 0,   81),
        ILDACOLOR(128, 0,   70),
        ILDACOLOR(128, 0,   58),
        ILDACOLOR(128, 0,   47),
        ILDACOLOR(128, 0,   35),
        ILDACOLOR(128, 0,   23),
        ILDACOLOR(128, 0,   12),
        ILDACOLOR(255, 192, 192),
        ILDACOLOR(255, 64,  64),
        ILDACOLOR(192, 0,   0),
        ILDACOLOR(64,  0,   0),
        ILDACOLOR(255, 255, 192),
        ILDACOLOR(255, 255, 64),
        ILDACOLOR(192, 192, 0),
        ILDACOLOR(64,  64,  0),
        ILDACOLOR(192, 255, 192),
        ILDACOLOR(64,  255, 64),
        ILDACOLOR(0,   192, 0),
        ILDACOLOR(0,   64,  0),
        ILDACOLOR(192, 255, 255),
        ILDACOLOR(64,  255, 255),
        ILDACOLOR(0,   192, 192),
        ILDACOLOR(0,   64,  64),
        ILDACOLOR(192, 192, 255),
        ILDACOLOR(64,  64,  255),
        ILDACOLOR(0,   0,   192),
        ILDACOLOR(0,   0,   64),
        ILDACOLOR(255, 192, 255),
        ILDACOLOR(255, 64,  255),
        ILDACOLOR(192, 0,   192),
        ILDACOLOR(64,  0,   64),
        ILDACOLOR(255, 96,  96),
        ILDACOLOR(255, 255, 255),
        ILDACOLOR(245, 245, 245),
        ILDACOLOR(235, 235, 235),
        ILDACOLOR(224, 224, 224),
        ILDACOLOR(213, 213, 213),
        ILDACOLOR(203, 203, 203),
        ILDACOLOR(192, 192, 192),
        ILDACOLOR(181, 181, 181),
        ILDACOLOR(171, 171, 171),
        ILDACOLOR(160, 160, 160),
        ILDACOLOR(149, 149, 149),
        ILDACOLOR(139, 139, 139),
        ILDACOLOR(128, 128, 128),
        ILDACOLOR(117, 117, 117),
        ILDACOLOR(107, 107, 107),
        ILDACOLOR(96,  96,  96),
        ILDACOLOR(85,  85,  85),
        ILDACOLOR(75,  75,  75),
        ILDACOLOR(64,  64,  64),
        ILDACOLOR(53,  53,  53),
        ILDACOLOR(43,  43,  43),
        ILDACOLOR(32,  32,  32),
        ILDACOLOR(21,  21,  21),
        ILDACOLOR(11,  11,  11),
        ILDACOLOR(0,   0,   0)
    };

};



