#include "FilePlayer.hpp"


//class ManagementInterface;

#include "ManagementInterface.hpp"

extern ManagementInterface* management;
extern EffectFilter effectFilter;

typedef struct PlayFileThreadArgs {
    FilePlayer* filePlayer;
    std::string programName;
    int job;
}PlayFileThreadArgs;

void* playFileThreaded(void* arg);
void* outputLoopThread(void* arg);

FilePlayer::FilePlayer()
{
    state.store(FILEPLAYER_STATE_STOP);
    mode.store(FILEPLAYER_MODE_REPEAT);
    isDmxControlled.store(false);

    if (pthread_create(&outputThread, NULL, &outputLoopThread, this) != 0) 
    {
        printf("ERROR CREATING FILEPLAYER THREAD\n");
    }
    defaultParameters.speedType = FILEPLAYER_PARAM_SPEEDTYPE_PPS;
    defaultParameters.speed = 30000;
    defaultParameters.numRepetitions = 1;

    if (!std::filesystem::is_directory(localFileDirectory))
        std::filesystem::create_directory(localFileDirectory);
}

void FilePlayer::startup()
{
    buildProgramMap();

    if (autoplay)
    {
        playFile(getCurrentProgramName());
    }
}

void FilePlayer::start()
{
	if (state.load() == FILEPLAYER_STATE_STOP)
	{
		// Reset
		//frame = 0;
	}
	state.store(FILEPLAYER_STATE_PLAY);
}

void FilePlayer::stop()
{
	state.store(FILEPLAYER_STATE_STOP);
    fileJob.fetch_add(1); // Cancels current file async loading, if any
    management->relinquishOutput(OUTPUT_MODE_FILE);
    std::lock_guard<std::mutex> lock(threadLock);
    queue.clear();
}

void FilePlayer::pause()
{
	state.store(FILEPLAYER_STATE_PAUSE);
}

void FilePlayer::playFile(std::string programName)
{
    if (!management->requestOutput(OUTPUT_MODE_FILE))
        return;

    isDmxControlled.store(false);

    int job = fileJob.fetch_add(1) + 1; // Cancels current file async loading, if any

    if (playFileThread)
        pthread_join(playFileThread, NULL);
    playFileThread = NULL;

    {
        std::lock_guard<std::mutex> lock(threadLock);
        queue.clear();
    }

    PlayFileThreadArgs* args = new PlayFileThreadArgs();
    args->filePlayer = this;
    args->programName = programName;
    args->job = job;
    if (pthread_create(&playFileThread, NULL, &playFileThreaded, args) != 0)
    {
        printf("ERROR CREATING THREAD WHEN PLAYING FILE %s\n", programName.c_str());
        return;
    }
    pthread_detach(playFileThread);
}

void FilePlayer::playFileByDmxId(uint16_t dmxId)
{
    auto programIterator = programsDmxIndexed.find(dmxId);
    if (programIterator == programsDmxIndexed.end())
        return;

    if (!management->requestOutput(OUTPUT_MODE_DMX))
        return;

    isDmxControlled.store(true);

    int job = fileJob.fetch_add(1) + 1; // Cancels current file async loading, if any

    if (playFileThread)
        pthread_join(playFileThread, NULL);
    playFileThread = NULL;

    {
        std::lock_guard<std::mutex> lock(threadLock);
        queue.clear();
    }

    PlayFileThreadArgs* args = new PlayFileThreadArgs();
    args->filePlayer = this;
    args->programName = programIterator->second;
    args->job = job;
    if (pthread_create(&playFileThread, NULL, &playFileThreaded, args) != 0)
    {
        printf("ERROR CREATING THREAD WHEN PLAYING FILE (DMX) %s\n", programIterator->second.c_str());
        return;
    }
    pthread_detach(playFileThread);
}

void* playFileThreaded(void* _arg)
{
    PlayFileThreadArgs* arg = (PlayFileThreadArgs*)_arg;
    if (arg != NULL)
    {
        FilePlayer* filePlayer = arg->filePlayer;
        std::string programName = arg->programName;
        int job = arg->job;

        filePlayer->playFileInnerJob(programName, job);
        //auto time = std::chrono::steady_clock::now();
        //while (time + std::chrono::seconds(3) > std::chrono::steady_clock::now());
        //printf("finished delay\n");
    }
    delete arg;

    return nullptr;
}



// Threaded inner function. Should not be used directly, call playFile() instead.
// This piecewise loads the file from the disk to RAM while the file is playing, keeping track of buffer size. It cancels loading if a new file is played instead.
int FilePlayer::playFileInnerJob(std::string programName, int job)
{
    bool isDmx = isDmxControlled.load();
    if (!isDmx)
    {
        if (programName.empty())
            programName = nextRandomProgram(usbFileDirectory + "a.ild");
        if (programName.empty())
            programName = nextRandomProgram(localFileDirectory + "a.ild");
    }
    if (programName.empty() || programs.count(programName) == 0)
    {
        stop();
        return -1;
    }

    if (!isDmx)
        setCurrentProgramName(programName);

    Program currentProgram = programs[programName];

    if (management->devices.empty())
    {
        printf("[IDTF] Attempted to play file when no devices are connected");
        return -1;
    }

    //std::lock_guard<std::mutex> lock(threadLock);

    // Determine which palette to use TODO
    //unsigned palOption = options & IDTFOPT_PALETTE_MASK;
    unsigned long* currentPalette = ildaDefaultPalette;
    //if ((palOption == 0) || (palOption == IDTFOPT_PALETTE_IDTF_DEFAULT)) {}
    //else if (palOption == IDTFOPT_PALETTE_ILDA_STANDARD) { currentPalette = ildaStandardPalette; }
    //else { printf("[IDTF] Invalid palette option"); return -1; }*/

    const float xScale = 0xFFFF; //(options & IDTFOPT_MIRROR_X) ?  -xyScale : 0xFFFF;
    const float yScale = 0xFFFF; //(options & IDTFOPT_MIRROR_Y) ?  -xyScale : 0xFFFF;

    do
    {
        for (int fileIndex = 0; fileIndex < currentProgram.files.size(); fileIndex++)
        {
            IldaFile ildaFile = currentProgram.files[fileIndex];
            const char* filename = ildaFile.filePath.c_str();
            // Open the passed file
            FILE* fpIDTF = fopen(filename, "rb");
            if (!fpIDTF)
            {
                printf("[IDTF] %s: Cannot open file (errno: %d)", filename, errno);
                continue;
            }

            long filePos;
            uint8_t ilda[4];

            // Sanity check - Read signature of first section
            filePos = ftell(fpIDTF);
            fread(ilda, sizeof(ilda), 1, fpIDTF);

            // Check for EOF and the signature of first section
            if (feof(fpIDTF) || !((ilda[0] == 'I') && (ilda[1] == 'L') && (ilda[2] == 'D') && (ilda[3] == 'A')))
            {
                printf("[IDTF] %s: Not an IDTF file", filename);
                fclose(fpIDTF);
                continue;
            }

            // Rewind for loop start
            fseek(fpIDTF, filePos, SEEK_SET);

#ifdef DEBUGOUTPUT
            printf("Playing file %s, speed %g %s, reps %d\n", filename, ildaFile.parameters.speed, ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_FPS ? "fps" : "pps", ildaFile.parameters.numRepetitions);
#endif

            // -------------------------------------------------------------------------
            // OK - Read the file
            // -------------------------------------------------------------------------

            int result = 0;

            while (1)
            {
                // Read section signature. Silently abort in case of (incorrect) EOF.
                filePos = ftell(fpIDTF);
                fread(ilda, sizeof(ilda), 1, fpIDTF);
                if (feof(fpIDTF))
                    break;

                // Some systems use this signature before appending further (non-IDTF) data...
                if ((ilda[0] == 0) && (ilda[1] == 0) && (ilda[2] == 0) && (ilda[3] == 0))
                    break;

                // Check for IDTF section signature
                if (!((ilda[0] == 'I') && (ilda[1] == 'L') && (ilda[2] == 'D') && (ilda[3] == 'A')))
                {
                    printf("[IDTF] %s: Bad section signature at pos 0x%08X", filename, filePos);
                    result = -1;
                    break;
                }

                // Skip reserved bytes and read format code
                fgetc(fpIDTF);
                fgetc(fpIDTF);
                fgetc(fpIDTF);
                uint8_t formatCode = (uint8_t)fgetc(fpIDTF);
                if ((result = checkEOF(fpIDTF, "Header")) != 0)
                    break;

                // Read data set name (frame name or color palette name) and company name
                uint8_t dataSetName[8], companyName[8];
                fread(dataSetName, 8, 1, fpIDTF);
                fread(companyName, 8, 1, fpIDTF);
                if ((result = checkEOF(fpIDTF, "Header")) != 0)
                    break;

                //logInfo("dataSetName: %8.8s", dataSetName);
                //logInfo("companyName: %8.8s", companyName);

                // Read record count and data set number (frame number or color palette number)
                uint16_t recordCnt = (uint16_t)readShort(fpIDTF);
                uint16_t dataSetNumber = (uint16_t)readShort(fpIDTF);
                if ((result = checkEOF(fpIDTF, "Header")) != 0)
                    break;

                // Read data set count (not used) and head number (not used)
                uint16_t dataSetCnt = (uint16_t)readShort(fpIDTF);
                uint8_t headNumber = (uint8_t)fgetc(fpIDTF);
                fgetc(fpIDTF);

                //logInfo("Format: %d, Records: %d, Set number: %d, Set count: %d, Head: %d", formatCode, recordCnt, dataSetNumber, dataSetCnt, headNumber);

                // Terminate in case of an empty section (no records - regular end)
                if (recordCnt == 0)
                    break;

                // Handle data section depending on format code
                if ((formatCode == 0) || (formatCode == 1) || (formatCode == 4) || (formatCode == 5))
                {
                    //logInfo("Frame, fmt=%u, filePos 0x%08X", formatCode, filePos);

                    // Terminate on insane frames
                    if (recordCnt <= 1)
                    {
                        printf("[IDTF] %s: Frames should contain at least 2 points", filename);
                        result = -1;
                        break;
                    }

                    // Formats 0 and 4 are X, Y, Z; Formats 1 and 5 are X, Y.
                    int hasZ = (formatCode == 0) || (formatCode == 4);

                    // Formats 0 and 1 have color index; Formats 4 and 5 are true color RGB.
                    int hasIndex = (formatCode == 0) || (formatCode == 1);

#ifdef DEBUGOUTPUT
                    //printf("Playing frame from file %s, speed %d, reps %d\n", filename, parameters.speed, parameters.numRepetitions);
#endif

                //std::vector<std::shared_ptr<QueuedChunk>> chunksInFrame;

                    std::shared_ptr<QueuedFrame> frame = std::make_shared<QueuedFrame>();

                    if (ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS)
                        frame->durationMs = recordCnt / ildaFile.parameters.speed * 1000;
                    else // if (parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_FPS)
                        frame->durationMs = 1.0 / ildaFile.parameters.speed * 1000;

                    std::shared_ptr<QueuedChunk> chunk = std::make_shared<QueuedChunk>();

                    int pointsPerChunk = recordCnt;
                    int maxPointsPerChunk = management->devices.front()->maxBytesPerTransmission() / management->devices.front()->bytesPerPoint();
                    if (recordCnt > maxPointsPerChunk)
                    {
                        if (maxPointsPerChunk == 0)
                            continue;

                        pointsPerChunk = (int)ceil(recordCnt / ceil((double)recordCnt / maxPointsPerChunk));
                        if (pointsPerChunk < maxPointsPerChunk)
                            pointsPerChunk += 1;

                        if (pointsPerChunk == 0)
                            continue;
                    }

                    chunk->buffer.reserve(pointsPerChunk);

                    // Loop through all points
                    unsigned int currentPointInChunk = 0;
                    for (int i = 0; i < recordCnt; i++)
                    {
                        int16_t x, y, z;
                        uint8_t statusCode, r, g, b;

                        // Remember file pos at the beginning of the point
                        filePos = ftell(fpIDTF);

                        // Read coordinates
                        x = (short)((float)(short)readShort(fpIDTF) * xScale);
                        y = (short)((float)(short)readShort(fpIDTF) * yScale);
                        if (hasZ)
                            z = readShort(fpIDTF);
                        else
                            z = 0;

                        // Read status code
                        statusCode = (uint8_t)fgetc(fpIDTF);

                        // Read color
                        if (hasIndex)
                        {
                            uint8_t colorIndex = (uint8_t)fgetc(fpIDTF);
                            long rgb = currentPalette[colorIndex];
                            r = (uint8_t)(rgb >> 16);
                            g = (uint8_t)(rgb >> 8);
                            b = (uint8_t)rgb;
                        }
                        else
                        {
                            b = (uint8_t)fgetc(fpIDTF);
                            g = (uint8_t)fgetc(fpIDTF);
                            r = (uint8_t)fgetc(fpIDTF);
                        }

                        // Check for unexpected EOF
                        if (feof(fpIDTF))
                        {
                            printf("[IDTF] Unexpected end of file: Record %u of %u", i, recordCnt);
                            result = -1;
                            break;
                        }

                        // Output the point
                        if (statusCode & 0x40)
                            r = g = b = 0;

                        ISPDB25Point point;
                        point.x = 0xFFFF - (x + 0x8000);
                        point.y = 0xFFFF - (y + 0x8000);
                        point.r = r * 0x101;
                        point.g = g * 0x101;
                        point.b = b * 0x101;
                        point.intensity = 0xFFFF;
                        point.u1 = point.u2 = point.u3 = point.u4 = 0;
                        chunk->buffer.push_back(point);

                        currentPointInChunk++;

                        if (currentPointInChunk >= pointsPerChunk && i < recordCnt - 1) //  Send partial frame, if frame is split due to being too large for DAC.
                        {
                            if (ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS)
                                chunk->pps = ildaFile.parameters.speed;
                            else // if (parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_FPS)
                                chunk->pps = ildaFile.parameters.speed * recordCnt;

                            //{
                                //std::lock_guard<std::mutex> lock(threadLock);
                                //queue.push_back(chunk);
                            //}
                            frame->chunks.push_back(chunk);

                            //printf("Played chunk from file %s\n", filename.c_str());

                            chunk = std::make_shared<QueuedChunk>();
                            chunk->buffer.reserve(pointsPerChunk);

                            currentPointInChunk = 0;
                        }

                        /*if (cbFunc->putSampleXYRGB(cbContext, x, y, r, g, b))
                        {
                            result = -1;
                            break;
                        }*/

                        // Check the status code (last point) against the record counter
                        int lastPointFlag = ((statusCode & 0x80) != 0);
                        int lastRecordFlag = ((i + 1) == recordCnt);
                        if (lastPointFlag && !lastRecordFlag)
                        {
                            printf("[IDTF] Last point flag set, record count mismatch: Record %u of %u, file pos 0x%08X", i, recordCnt, filePos);
                            result = -1;
                            break;
                        }
                        else if (!lastPointFlag && lastRecordFlag)
                        {
                            printf("[IDTF] Last point flag not set on last record: File pos 0x%08X", filePos);
                        }
                    }
                    if (result != 0)
                        break;


                    if (!chunk->buffer.empty())
                    {
                        if (ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS)
                            chunk->pps = ildaFile.parameters.speed;
                        else // if (parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_FPS)
                            chunk->pps = ildaFile.parameters.speed * recordCnt;

                        {
                            //std::lock_guard<std::mutex> lock(threadLock);
                            //queue.push_back(chunk);
                        }
                        frame->chunks.push_back(chunk);

#ifdef DEBUGOUTPUT
                        //printf("Played chunk from file %s\n", filename.c_str());
#endif
                    }

                    // Wait in the background until the queue is small enough to need new frames
                    struct timespec delay, dummy;
                    delay.tv_sec = 0;
                    delay.tv_nsec = 10000000; // 10 ms
                    while (hasEnoughBufferedFileQueue() && job == fileJob.load())
                    {
                        nanosleep(&delay, &dummy); 
                        //printf(".");
                    }

                    std::lock_guard<std::mutex> lock(threadLock);

                    if (job != fileJob.load())
                    {
                        fclose(fpIDTF);
                        return 0;
                    }

                    queue.push_back(frame);
                    for (int repetition = 1; repetition < ildaFile.parameters.numRepetitions; repetition++)
                    {
                        queue.push_back(frame);
                    }

#ifdef DEBUGOUTPUT
                    //printf("Played frame, pos %d, from file\n", filePos);
#endif

                    if (isDmx || state.load() != FILEPLAYER_STATE_PAUSE)
                        start();
                }
                else if (formatCode == 2)
                {
                    //logInfo("Palette, filePos 0x%08X", formatCode, filePos);

                    // Terminate on insane palettes
                    if (recordCnt > 256)
                    {
                        printf("[IDTF] %s: Palettes shall not contain more than 256 colors", filename);
                        result = -1;
                        break;
                    }

                    // Initialize palette table
                    memset(customPalette, 0, sizeof(customPalette));

                    // Loop through all color indices
                    for (int i = 0; i < recordCnt; i++)
                    {
                        // Read color
                        uint8_t r = (uint8_t)fgetc(fpIDTF);
                        uint8_t g = (uint8_t)fgetc(fpIDTF);
                        uint8_t b = (uint8_t)fgetc(fpIDTF);

                        // Check for unexpected EOF
                        if (feof(fpIDTF))
                        {
                            printf("[IDTF] Unexpected end of file: Record %u of %u", i, recordCnt);
                            result = -1;
                            break;
                        }

                        // Set palette entry
                        customPalette[i] = ILDACOLOR(r, g, b);
                    }
                    if (result != 0)
                        break;

                    // Set custom palette for the next sections
                    currentPalette = customPalette;
                }
                else
                {
                    printf("[IDTF] %s: formatCode = %d", filename, formatCode);
                    result = -1;
                    break;
                }
            }

            fclose(fpIDTF);
        }
        isDmx = isDmxControlled.load();
    }
    while (isDmx || (state.load() == FILEPLAYER_STATE_PLAY && mode.load() == FILEPLAYER_MODE_REPEAT && job == fileJob.load())); // Start over again if looping

    return 0;
}

void* outputLoopThread(void* arg)
{
    FilePlayer* player = (FilePlayer*)arg;

    player->outputLoop();

    return nullptr;
}

void FilePlayer::outputLoop()
{
    while (1) // todo close on exit
    {
        struct timespec delay, dummy;
        delay.tv_sec = 0;
        delay.tv_nsec = 500000; // 500 us

        bool isDmx = isDmxControlled.load();

        if (!isDmx && state.load() == FILEPLAYER_STATE_STOP)
        {
            delay.tv_nsec = 10000000; // 10 ms
        }
        else if (isDmx || state.load() == FILEPLAYER_STATE_PLAY || state.load() == FILEPLAYER_STATE_PAUSE)
        {
            bool empty = false;
            {
                std::lock_guard<std::mutex> lock(threadLock);
                if (queue.empty())
                    empty = true;
            }
            if (empty)
            {
                nanosleep(&delay, &dummy);
                continue;
            }
            else
                delay.tv_nsec = 200000; // 200 us

            if (!management->requestOutput(isDmx ? OUTPUT_MODE_DMX : OUTPUT_MODE_FILE))
            {
                printf("Warning: Requested %s output in loop, but was busy\n", isDmx ? "DMX" : "file");
                {
                    std::lock_guard<std::mutex> lock(threadLock);
                    queue.clear();
                }
                continue;
            }


            {
                std::shared_ptr<QueuedFrame> frame;
                {
                    std::lock_guard<std::mutex> lock(threadLock);
                    if (queue.empty())
                        continue;
                    frame = queue.front();
                    queue.pop_front();
                    //if (mode == FILEPLAYER_MODE_REPEAT)
                    //    queue.push_back(frame);

#ifdef DEBUGOUTPUT
                    //printf("Play frame from file. Queue size %d.\n", queue.size());
#endif
                }

                for (auto chunk : frame->chunks)
                {
                    unsigned int numOfPoints = chunk->buffer.size();

                    if (numOfPoints > 0)
                    {
                        TimeSlice slice;
                        slice.dataChunk = management->devices.front()->convertPoints(chunk->buffer);
                        slice.durationUs = std::round((double)(1000000 * numOfPoints) / chunk->pps);

                        management->devices.front()->writeFrame(slice, slice.durationUs);
                    }
                    else
                    {
                        //delay.tv_nsec = frame->pps / 1000;
                        //nanosleep(&delay, &dummy); // todo sleep if FPS timing mode
                    }
                }

                //if (state.load() != FILEPLAYER_STATE_PAUSE)
                //{
                bool empty;
                {
                    std::lock_guard<std::mutex> lock(threadLock);
                    empty = queue.empty();
                }

                if (empty)
                {
                    doFileEndAction(false, isDmx);
                    continue;
                }
                //}
            }
        }

        nanosleep(&delay, &dummy);
    }
}

void FilePlayer::playButtonPress()
{
    if (state.load() == FILEPLAYER_STATE_PLAY)
    {
        state.store(FILEPLAYER_STATE_PAUSE);
    }
    else if (state.load() == FILEPLAYER_STATE_PAUSE)
    {
        state.store(FILEPLAYER_STATE_PLAY);
    }
    else if (state.load() == FILEPLAYER_STATE_STOP)
    {
        playFile(getCurrentProgramName());
    }
}

void FilePlayer::stopButtonPress()
{
    stop();
}

void FilePlayer::upButtonPress()
{
    if (state.load() == FILEPLAYER_STATE_STOP)
        return;

    stop();
    if (mode.load() == FILEPLAYER_MODE_SHUFFLE)
        playFile(nextRandomProgram(getCurrentProgramName()));
    else
        playFile(nextAlphabeticalProgram(getCurrentProgramName(), true));
}

void FilePlayer::downButtonPress()
{
    if (state.load() == FILEPLAYER_STATE_STOP)
        return;

    stop();
    if (mode.load() == FILEPLAYER_MODE_SHUFFLE)
        playFile(nextRandomProgram(getCurrentProgramName())); // Todo remember last file and go back
    else
        playFile(nextAlphabeticalProgram(getCurrentProgramName(), false));
}

void FilePlayer::readSettings(mINI::INIStructure ini)
{
    // Parse general settings from main ini file
    try
    {
        std::string& fileplayer_autoplay = ini["file_player"]["autoplay"];
        if (!fileplayer_autoplay.empty())
            autoplay = (fileplayer_autoplay == "true" || fileplayer_autoplay == "True" || fileplayer_autoplay == "\"true\"" || fileplayer_autoplay == "\"True\"");

        std::string& fileplayer_handleMissingPrg = ini["file_player"]["handle_missing_prg"];
        if (!fileplayer_handleMissingPrg.empty())
            handleMissingPrg = (fileplayer_handleMissingPrg == "true" || fileplayer_handleMissingPrg == "True" || fileplayer_handleMissingPrg == "\"true\"" || fileplayer_handleMissingPrg == "\"True\"");

        std::string& fileplayer_startingfile = ini["file_player"]["starting_program"];
        if (!fileplayer_startingfile.empty())
            setCurrentProgramName(fileplayer_startingfile);

        std::string& fileplayer_mode = ini["file_player"]["mode"];
        if (!fileplayer_mode.empty())
        {
            if (fileplayer_mode == "once" || fileplayer_mode == "Once" || fileplayer_mode == "\"once\"" || fileplayer_mode == "\"Once\"")
                mode.store(FILEPLAYER_MODE_ONCE);
            else if (fileplayer_mode == "next" || fileplayer_mode == "Next" || fileplayer_mode == "\"next\"" || fileplayer_mode == "\"Next\"")
                mode.store(FILEPLAYER_MODE_NEXT);
            else if (fileplayer_mode == "shuffle" || fileplayer_mode == "Shuffle" || fileplayer_mode == "\"shuffle\"" || fileplayer_mode == "\"Shuffle\"")
                mode.store(FILEPLAYER_MODE_SHUFFLE);
            else
                mode.store(FILEPLAYER_MODE_REPEAT);
        }

        std::string& fileplayer_defaultpps = ini["file_player"]["default_pps"];
        if (!fileplayer_defaultpps.empty())
            defaultParameters.speed = std::stoi(fileplayer_defaultpps);
    }
    catch (std::exception& ex)
    {
        printf("WARNING: Error during parsing of fileplayer ini file settings: %s.\n", ex.what());
    }

}

int FilePlayer::checkEOF(FILE* file, const char* debugText)
{
    if (feof(file))
    { 
        printf("[IDTF] Unexpected end of file (%s)", debugText); return -1;
    }

    return 0;
}

uint16_t FilePlayer::readShort(FILE* file)
{
    uint16_t c1 = ((uint16_t)fgetc(file)) & 0xFF;
    uint16_t c2 = ((uint16_t)fgetc(file)) & 0xFF;

    return (uint16_t)((c1 << 8) | c2);
}

std::string FilePlayer::nextAlphabeticalProgram(const std::string& previousProgramName, bool reverseOrder)
{
    if (programsAlphabeticSort.empty())
        return "";

    // Find the next program name
    if (reverseOrder)
    {
        auto it = std::lower_bound(programsAlphabeticSort.begin(), programsAlphabeticSort.end(), previousProgramName);
        if (it != programsAlphabeticSort.begin())
        {
            --it;
            return *it;
        }
        else
            return programsAlphabeticSort.back();
    }
    else
    {
        auto it = std::upper_bound(programsAlphabeticSort.begin(), programsAlphabeticSort.end(), previousProgramName);
        if (it != programsAlphabeticSort.end())
            return *it;
        else 
            return programsAlphabeticSort.front();
    }
}

std::string FilePlayer::nextRandomProgram(const std::string& previousProgramName)
{
    if (programsRandomSort.empty())
        return "";

    auto it = std::find(programsRandomSort.begin(), programsRandomSort.end(), previousProgramName);
    if (it != programsRandomSort.end() && ++it != programsRandomSort.end())
    { 
        return *it;
    }
    else
    {
        return programsRandomSort.front();
    }
}

// Helper: check if filename ends with ".ild" case-insensitive
bool FilePlayer::hasIldExtension(const std::string& name)
{
    const std::string ext = ".ild";
    if (name.size() < ext.size()) return false;

    return std::equal(
        ext.rbegin(), ext.rend(), name.rbegin(),
        [](char a, char b) { return std::tolower(a) == std::tolower(b); }
    );
}

// Helper: check if filename ends with ".prg" case-insensitive
bool FilePlayer::hasPrgExtension(const std::string& name)
{
    const std::string ext = ".prg";
    if (name.size() < ext.size()) return false;

    return std::equal(
        ext.rbegin(), ext.rend(), name.rbegin(),
        [](char a, char b) { return std::tolower(a) == std::tolower(b); }
    );
}

// Extract directory from path (everything up to an including last '/')
std::string FilePlayer::getDirectory(const std::string& filepath) {
    auto pos = filepath.find_last_of('/');
    if (pos == std::string::npos) return "./"; // no slash = current directory
    return filepath.substr(0, pos+1);
}

// Extract filename from path (everything after last '/')
std::string FilePlayer::getFilename(const std::string& filepath) {
    auto pos = filepath.find_last_of('/');
    if (pos == std::string::npos) return filepath;
    return filepath.substr(pos + 1);
}

// Determine the appropriate pps rate to play a frame from the given file and with the given number of points in the frame. NB: Filename is not including directory.
/*FilePlayer::FileParameters FilePlayer::getFileParameters(const std::string& filename)
{
    std::string lowercaseFilename = filename;
    std::transform(lowercaseFilename.begin(), lowercaseFilename.end(), lowercaseFilename.begin(), [](unsigned char c) { return std::tolower(c); });

    // Check if settings are cached
    if (fileParameters.count(lowercaseFilename))
    {
        return fileParameters[lowercaseFilename];
    }
    
    // Check ini file
    // TODO do only at startup or when detecting file changes

    // Check prg file(s)
    //if (std::filesystem::exists(getDirectory(lowercaseFilename) + ""))
    // TODO do only at startup or when detecting file changes

    // Default settings
    return defaultParameters;
}*/

void FilePlayer::parsePrgFile(const std::filesystem::directory_entry& fileEntry)
{
    if (!fileEntry.is_regular_file() || !hasPrgExtension(fileEntry.path().filename()))
        return;

#ifdef DEBUGOUTPUT
    printf("Trying to parse PRG file %s\n", fileEntry.path().c_str());
#endif

    // Check for duplicate
    if (programs.count(fileEntry.path().filename()) != 0)
        return;

    std::ifstream fileStream(fileEntry.path());
    std::string line;

    if (fileStream)
    {
        Program program;
        std::string programName = fileEntry.path().filename();

        while (std::getline(fileStream, line))
        {
            try
            {
                std::stringstream lineStream(line);
                std::string field1, field2, field3;
                double speed;
                int repetitions;
                bool isFps = false;
                if (std::getline(lineStream, field1, ','))
                {
                    // Check if this is a special variable line
                    if (field1 == "#dmx_index")
                    {
                        std::getline(lineStream, field2);
                        program.dmxIndex = std::stoi(field2); 
                        if (program.dmxIndex <= 0 || program.dmxIndex > 64 * 256)
                            program.dmxIndex = -1;
                        continue;
                    }

                    // Normal ILD file line, check if has enough fields then parse
                    if (!std::getline(lineStream, field2, ','))
                        continue;
                    if (!std::getline(lineStream, field3, ','))
                        continue;

                    size_t fpsSubstringPos = field2.find("fps");
                    if (fpsSubstringPos == std::string::npos)
                        fpsSubstringPos = field2.find("FPS");
                    isFps = fpsSubstringPos != std::string::npos;

                    speed = std::stod(isFps ? field2.substr(0, fpsSubstringPos) : field2);
                    if (!isFps)
                        speed *= 1000;
                    repetitions = std::stoi(field3);
                }
                else
                    continue;

                IldaFile file;
                file.filePath = fileEntry.path().parent_path() / field1;
                file.parameters.speedType = isFps ? FILEPLAYER_PARAM_SPEEDTYPE_FPS : FILEPLAYER_PARAM_SPEEDTYPE_PPS;
                file.parameters.speed = speed;
                file.parameters.numRepetitions = repetitions;
                file.errorCode = 1; // Means file doesn't exist. This will be later cleared in parseIldFile() if the file does exist.

                program.files.push_back(file);

#ifdef DEBUGOUTPUT
                printf("PRG program %s (DMX %d) with file %s, speed %g %s, reps %d\n", programName.c_str(), program.dmxIndex, file.filePath.c_str(), speed, isFps ? "fps" : "pps", repetitions);
#endif
            }
            catch (std::exception& ex)
            {
                printf("Warning: Error during PRG file parsing: %s - %s\n", ex.what(), programName.c_str());
                continue;
            }
        }
        fileStream.close();

        program.filePath = fileEntry.path();

        programs[programName] = program;
    }
    else
    {
        printf("Warning: couldn't open .prg file %s\n", fileEntry.path());
    }

}

void FilePlayer::parseIldFile(const std::filesystem::directory_entry& fileEntry)
{
    if (!fileEntry.is_regular_file() || !hasIldExtension(fileEntry.path().filename()))
        return;

#ifdef DEBUGOUTPUT
    printf("Trying to parse ILD file %s\n", fileEntry.path().c_str());
#endif

    std::filesystem::path filename = fileEntry.path().filename();

    bool found = false;

    for (auto& program : programs)
    {
        for (auto& file : program.second.files)
        {
            if (file.filePath.filename() == filename)
            {
                file.errorCode = 0; // Mark file as exists in the program list
                found = true;
            }
        }
    }

    if (found)
        return;

    // File is missing an accompanying prg file, we create a default one
    Program newProgram;
    newProgram.filePath = fileEntry.path();
    newProgram.filePath = newProgram.filePath.replace_extension(".prg");
    std::string name = newProgram.filePath.filename().string();
    
    size_t length = name.length();
    for (int i = 0; i < length; i++) // Check if the name has a number prefix followed by underscore, if so use as DMX index
    {
        if (name.at(i) == '_')
        {
            std::size_t length = 0;
            std::string potentialNumberPrefix = name.substr(0, i);
            try
            {
                int dmxIndex = std::stoi(potentialNumberPrefix, &length);
                if (dmxIndex > 0 && dmxIndex < (256*64) && length == potentialNumberPrefix.length())
                {
                    newProgram.dmxIndex = dmxIndex;
                    break;
                }
            }
            catch (...) {}
        }
    }

    IldaFile file;
    file.filePath = fileEntry.path();
    file.parameters = defaultParameters;
    file.errorCode = 2; // = Missing PRG, using default
    newProgram.files.push_back(file);
    programs[name] = newProgram;

#ifdef DEBUGOUTPUT
    printf("Adding program %s with default parameters from ILD file, dmxIndex %d\n", name.c_str(), newProgram.dmxIndex);
#endif
}

bool caseInsensitiveLess(const std::string& a, const std::string& b) 
{
    return std::lexicographical_compare( a.begin(), a.end(), b.begin(), b.end(), [](unsigned char c1, unsigned char c2) 
        {
            return std::tolower(c1) < std::tolower(c2);
        }
    );
}

void FilePlayer::buildProgramMap()
{
    // Parse file-specific settings from .prg files in the library folders
    try
    {
        programs.clear();
        programsDmxIndexed.clear();
        programsAlphabeticSort.clear();
        programsRandomSort.clear();

        for (const auto& fileEntry : std::filesystem::recursive_directory_iterator(localFileDirectory))
        {
            parsePrgFile(fileEntry);
        }
        for (const auto& fileEntry : std::filesystem::recursive_directory_iterator(localFileDirectory))
        {
            parseIldFile(fileEntry);
        }
        for (const auto& fileEntry : std::filesystem::recursive_directory_iterator(usbFileDirectory))
        {
            parsePrgFile(fileEntry);
        }
        for (const auto& fileEntry : std::filesystem::recursive_directory_iterator(usbFileDirectory))
        {
            parseIldFile(fileEntry);
        }

        for (const auto& [key, value] : programs)
        {
            programsAlphabeticSort.push_back(key);
            programsRandomSort.push_back(key);
            if (value.dmxIndex > 0)
                programsDmxIndexed[(uint16_t)value.dmxIndex] = key;
        }
        std::sort(programsAlphabeticSort.begin(), programsAlphabeticSort.end(), caseInsensitiveLess);
        auto rng = std::default_random_engine{};
        std::shuffle(std::begin(programsRandomSort), std::end(programsRandomSort), rng);
    }
    catch (std::exception& ex)
    {
        printf("Warning: Error during reading of .prg ilda file parameter files: %s\n", ex.what());
    }
}

std::string FilePlayer::getProgramListString()
{
    std::string result = "";
    result.reserve(programs.size() * 60);

    for (const auto& [key, value] : programs)
    {
        result += key;
        result += ";";
        result += std::to_string(value.dmxIndex);
        result += ";";
        result += value.filePath.string().rfind("/h") == 0 ? "i" : "e";
        result += ";";
        result += std::to_string(value.files.size());
        result += "\n";

        for (const IldaFile& file : value.files)
        {
            result += getFilename(file.filePath);
            result += ";";
            result += std::to_string(file.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS ? file.parameters.speed / 1000 : file.parameters.speed);
            result += ";";
            result += std::to_string(file.parameters.speedType);
            result += ";";
            result += std::to_string(file.parameters.numRepetitions);
            result += ";";
            result += std::to_string(file.parameters.palette);
            result += ";";
            result += std::to_string(file.errorCode);
            result += "\n";
        }
    }
    return result;
}

void FilePlayer::updateProgramListFromString(std::string settingString)
{
    std::stringstream settingStringStream(settingString);
    std::string line;
    std::filesystem::path prgDirectory;
    int numIldaFilesToParse = 0;
    std::vector<Program> programsToUpdate;
    Program newProgram;

    while (std::getline(settingStringStream, line))
    {
        try
        {
            std::stringstream lineStream(line);
            std::string field1, field2, field3, field4, field5;
            if (std::getline(lineStream, field1, ';'))
            {
                if (!std::getline(lineStream, field2, ';'))
                    continue;
                if (!std::getline(lineStream, field3, ';'))
                    continue;
                if (!std::getline(lineStream, field4, ';'))
                    continue;

                if (numIldaFilesToParse == 0)
                {
                    // Parse program line

                    newProgram = Program();
                    newProgram.filePath.clear();
                    newProgram.dmxIndex = std::stoi(field2);
                    if (newProgram.dmxIndex > 64 * 256)
                        newProgram.dmxIndex = -1;
                    prgDirectory = std::filesystem::path((field3 == "i") ? localFileDirectory : usbFileDirectory);
                    newProgram.filePath = prgDirectory / field1;
                    numIldaFilesToParse = std::stoi(field4);
                }
                else
                {
                    // Parse ilda file line

                    if (!std::getline(lineStream, field5, ';'))
                        continue;

                    IldaFile ildaFile;
                    ildaFile.filePath = prgDirectory / field1;
                    ildaFile.errorCode = std::filesystem::exists(ildaFile.filePath) ? 0 : 1;
                    ildaFile.parameters.speedType = std::stoi(field3);
                    ildaFile.parameters.speed = (ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS) ? std::stod(field2)*1000 : std::stod(field2);
                    ildaFile.parameters.numRepetitions = std::stoi(field4);
                    ildaFile.parameters.palette = std::stoi(field5);

                    newProgram.files.push_back(ildaFile);

                    numIldaFilesToParse--;

                    if (numIldaFilesToParse == 0)
                        programsToUpdate.push_back(newProgram);
                }
            }
            else
                continue;
        }
        catch (std::exception& ex)
        {
            printf("WARNING: Other error during updateProgramList: %s.\n", ex.what());
        }
    }

    for (auto& programToUpdate : programsToUpdate)
    {
        programs[programToUpdate.filePath.filename()] = programToUpdate;
        savePrgFile(programToUpdate.filePath.filename());
    }
}

std::vector<std::string> FilePlayer::getCurrentOrderedProgramList()
{
    if (mode.load() == FILEPLAYER_MODE_SHUFFLE)
        return programsRandomSort;
    else
        return programsAlphabeticSort;
}

std::string FilePlayer::getCurrentProgramName()
{
    std::lock_guard<std::mutex> lock(threadLock);
    return currentProgramName;
}

void FilePlayer::setCurrentProgramName(std::string name)
{
    std::lock_guard<std::mutex> lock(threadLock);
    currentProgramName = name;
}

void FilePlayer::doFileEndAction(bool dontAttemptRepeat, bool isDmx)
{
#ifdef DEBUGOUTPUT
    printf("End of file playback action\n");
#endif

    if (isDmx || mode.load() == FILEPLAYER_MODE_REPEAT || state.load() == FILEPLAYER_STATE_PAUSE)
    {
        if (dontAttemptRepeat)
            stop();
        //else
        //    playFile(currentProgramName);
    }
    else if (mode.load() == FILEPLAYER_MODE_ONCE)
        stop();
    else if (mode.load() == FILEPLAYER_MODE_NEXT)
    {
        std::string _currentProgramName = getCurrentProgramName();
        std::string nextFile = nextAlphabeticalProgram(_currentProgramName, false);
        if (getFilename(nextFile) == _currentProgramName)
        {
            if (dontAttemptRepeat)
                stop();
        }
        else
        {
            if (nextFile.empty())
                stop();
            else
                playFile(nextFile);
        }
    }
    else if (mode.load() == FILEPLAYER_MODE_SHUFFLE)
    {
        std::string _currentProgramName = getCurrentProgramName();
        std::string nextFile = nextRandomProgram(_currentProgramName);

        if (getFilename(nextFile) == _currentProgramName)
        {
            if (dontAttemptRepeat)
                stop();
        }
        else
        {
            if (nextFile.empty())
                stop();
            else
                playFile(nextFile);
        }
    }
}

void FilePlayer::savePrgFile(const std::string& name)
{
    if (programs.count(name) <= 0)
    {
        std::printf("Warning: Attempted to save prg file for program that doesn't exist.\n");
        return;
    }
    try
    {
        Program program = programs[name];
        std::ofstream prgFileStream = std::ofstream(program.filePath, std::ios::trunc);
        char line[256];
        for (auto& ildaFile : program.files)
        {
            std::sprintf(line, "%s,%g%s,%d\n",
                ildaFile.filePath.filename().c_str(),
                ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS ? ildaFile.parameters.speed / 1000 : ildaFile.parameters.speed,
                ildaFile.parameters.speedType == FILEPLAYER_PARAM_SPEEDTYPE_PPS ? "" : "fps",
                ildaFile.parameters.numRepetitions);
            prgFileStream << line;
        }
        if (program.dmxIndex > 0)
        {
            std::sprintf(line, "#dmx_index,%d\n", program.dmxIndex);
            prgFileStream << line;
        }
        prgFileStream.close();
        chmod(program.filePath.c_str(), 0666);
        sync();
    }
    catch (std::exception& ex)
    {
        std::printf("Warning: Failed to to save prg file: %s.\n", ex.what());
    }
}

bool FilePlayer::hasEnoughBufferedFileQueue()
{
    std::lock_guard<std::mutex> lock(threadLock);

    double durationMs = 0;
    for (auto& frame : queue)
    {
        durationMs += frame->durationMs;
    }

    return (queue.size() >= 2) && (durationMs > minimumQueueDurationMs);
}

