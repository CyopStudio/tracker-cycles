
#ifndef FILEMANAGER_FILEMANAGER_H_
#define FILEMANAGER_FILEMANAGER_H_

#include "Platform.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#include "polyassert.h"

#include <atomic>
#include <optional>
#include <stdint.h>

#include "BeatSliceImport.h"
#include "InstrumentCopy.h"
#include "InstrumentDelete.h"
#include "ProjectOpen.h"
#include "ProjectSave.h"
#include "SampleExport.h"
#include "SampleImport.h"
#include "SampleMemoryReload.h"
#include "SampleMemorySave.h"
#include "WorkspaceProjectLoad.h"
#include "WorkspaceProjectSave.h"

#include "PatternsMetadata.h"

#ifdef FEATURE_SYNTH
#define FILEMANAGER_HANDLE_SYNTH 1
#else
#define FILEMANAGER_HANDLE_SYNTH 0
#endif

//#define FILEMANAGER_DEBUGLOG 1

constexpr uint32_t targetSampleRate = 44100;

enum fileManagerStatus
{
    fmIdle = 0,
    fmBrowsingSamples,
    fmBrowsingFirmwares,
    fmImportingSamplesToWorkspace,
    fmCopyingInstrumentsInWorkspace,
    fmDeleteingInstruments,
    fmPreviewSampleFromSd,
    fmLoadingProjectfromWorkspace,
    fmLoadingProjectFromProjects,
    fmImportingMod,
    fmExportingMod,
    fmSavingProjectToWorkspace,
    fmSavingProjectToProjects,
    fmLoadingPatternFromWorkspace,
    fmExportingSoundSong,
    fmExportingSoundSongStems,
    fmExportingSoundPattern,
    fmExportingSoundPatternStems,
    fmExportingSoundRenderSelection,
    fmExportingProjectSamples,
    fmSavingRecordedSound,
    fmSavingImportingRecordedSound,
    fmImportingSampleFromSampleEditor,
    fmReloadingSamples,
    fmDrawingSampleWaveform,
    fmImportingBeatSlices,

    fmLoadEnd,
    fmSaveEnd,
    fmBrowseSamplesEnd,
    fmBrowseFirmwaresEnd,
    fmImportSamplesEnd,
    fmCopyingInstrumentsEnd,
    fmDeleteInstrumentsEnd,
    fmLoadPatternEnd,
    fmExportSoundEnd,
    fmExportModEnd,
    fmSaveRecordedSoundEnd,
    fmImportSampleFromSampleEditorEnd,
    fmReloadSamplesEnd,
    fmDrawingSampleWaveformEnd,

    fmError,
    fmLoadError,
    fmImportModError,
    fmExportModError,
    fmSaveError,
    fmCopyError,
    fmBrowseSamplesError,
    fmBrowseFirmwaresError,
    fmImportSamplesError,
    fmCopyingInstrumentsError,
    fmDeleteInstrumentsError,
    fmLoadPatternError,
    fmExportSoundError,
    fmSaveRecordedError,
    fmImportSampleFromSampleEditorError,
    fmReloadSamplesError,
    fmDrawingSampleWaveformError,

};

enum fileManagerOperation
{
    fmNoOperation = 0,
    fmLoadWorkspaceProject,    // 1
    fmSaveWorkspaceProject,    // 2
    fmOpenProject,             // 3
    fmCopyWorkspaceToProjects, // 4

    fmBrowseSamples,   // 5
    fmBrowseProjects,  // 6
    fmBrowseMods,      // 7
    fmBrowseFirmwares, // 8

    fmImportSamplesToWorkspace,   // 8.55 :>
    fmCopyInstrumentsInWorkspace, // 9
    fmPreviewSamplesFromSD,       // 10
    fmDeleteInstruments,          // 11

    fmLoadWorkspacePattern, // 12

    fmExportSound,          // 13
    fmExportProjectSamples, // 14
    fmSaveRecordedSound,    // 15

    fmImportSampleFromSampleEditor, // 16

    fmImportModFile, //
    fmExportModFile, //

    fmReloadSamples,

    fmDrawSampleWaveform,

    fmImportBeatSlices,
};

enum enImportModMode
{
    importModFiletype_notSupported,
    importModFiletype_mod,
    importModFiletype_it,
};

struct strProjectFile;
struct strInstrumentFile;
class SdDir;

extern SdDir sdLocation;
extern FileSystem::FileHandle wavfile;
class CrcCalculator;
class Synth;

class cFileManager
{
  public:
    void init(FileSystem* fileSystem, Synth* synth, bool stereoSampleMode);
    void update();
    void setCrcCalculator(CrcCalculator* crcCalculator);
    //-------------------------------------------------
    inline uint8_t getStatus() { return status; }
    void setStatus(uint8_t status) { this->status = status; }

    uint8_t getCurrentOperation() { return currentOperation; }
    void setCurrentOperation(uint8_t operation);
    void resetCurrentOperationStep() { currentOperationStep = 0; }

    uint8_t getProgress();
    FileSystem* getFileSystem() { return fileSystem; }
    Synth* getSynth() { return synth; }
    PatternsMetadata* getPatternsMetadata() { return &patternsMetadata; }

    void clearStatus()
    {
        if (status >= fmLoadEnd)
            status = fmIdle;
    }

    // flagi zmian
    void clearChangeFlags();
    bool isProjectChanged();
    void setAllChangeFlags();

    void setActualPatternStructChanged();
    void setPatternStructChanged(uint8_t pattern);
    bool isPatternStructChanged(uint8_t pattern);
    void clearPatternChanged(uint8_t pattern);

    void setInstrumentStructChanged(uint8_t instrument);
    void setInstrumentSampleChanged(uint8_t instrument);
    bool isInstrumentStructChanged(uint8_t instrument);
    bool isInstrumentSampleChanged(uint8_t instrument);
    void clearInstrumentChanged(uint8_t instrument);
    void clearSampleChanged(uint8_t instrument);

    bool isProjectStructChanged();
    void setProjectStructChanged();
    void clearProjectChangedFlag();

    // getery
    bool projectExist(char* path, char* name);
    bool projectCanBeOpened(const char* path, const char* name);
    uint8_t getProjectsList(char*** list);
    uint8_t getModsList(char*** list);
    uint8_t getFirmwaresList(char*** list);
    uint32_t getSampleFileMemoryUsage(const char* filePath, bool* outIsStereo = nullptr);

    uint8_t getCurrentPatternIndex(); // want to load
    uint8_t getLoadedPatternIndex();  // finished loading

    // setery
    void autosaveProjectStruct_ASAP();

    void stopAudioEngine();
    void startAudioEngine();

    //-------------------------------------------------
    // metody glowne
    bool createNewProjectInWorkspace();
    bool openProjectFromWorkspace();

    bool openProject(char* path, char* name);
    bool importModAfterLoadNewProject(char* path, char* name);
    bool openRecentProject(int indexOnRecentList);

    bool saveProjectToWorkspace(bool forceSaveAll = false);

    // Runs pending workspace saves to completion instead of leaving them to
    // autosave. Refuses while another operation is using the card.
    bool flushWorkspaceSave();

    // For while something else, like a USB host, owns the card. Changes made
    // in the meantime are saved once the suspension ends.
    void setWorkspaceSaveSuspended(bool suspended);

    bool saveProject(char* projectPathToSave = nullptr, char* projectNameToSave = nullptr);

    bool importSamplesToProject(
      const char* sourceDirPath,
      char* const* sourceFileList,
      uint16_t fileFrom,
      uint16_t fileTo,
      int instrument, // id of the first (tidal_banks.h)
      uint16_t dataFrom,
      uint16_t dataTo,
      bool isLofi,
      FileManagerOperation::SampleLoadMode loadMode = FileManagerOperation::SampleLoadMode::kRam);
    bool importSampleToProject(char* filePath, char* fileName, int instrument);
    // Joins the files into one Beat Slice instrument, see BeatSliceImport
    bool importBeatSlicesToProject(const char* sourceDirPath,
                                   char* const* sourceFileList,
                                   uint16_t fileFrom,
                                   uint16_t fileTo,
                                   int instrument);
    const BeatSliceImport& getBeatSliceImport() const { return beatSliceImport; }
    bool copyInstrument(int from, int to); // ids (tidal_banks.h)

    bool browseFirmwares();

    void createPatchesFolder();

    const char* getProjectsDefaultPath();
    const char* getModsDefaultPath();
    void createProjectsAndModFolders();

    bool previevSamplefromSD(const char* filePath, uint16_t from, uint16_t to);
    bool stopPrevievSamplefromSD();

    bool deleteInstruments(int instrumentSlotFrom, int instrumentSlotTo); // ids (tidal_banks.h)


    bool deleteProjectOrFolder(char* projectPath);
    bool deleteMod(char* modPathWithName);


    bool importSampleFromSampleEditor(int16_t* memoryAddressL,
                                      int16_t* memoryAddressR,
                                      uint32_t samplesCount,
                                      uint8_t instrumentIdx);

    // Writes a sample from memory to dirPath/fileName.wav; pass the same
    // address twice for mono. Runs from update().
    bool exportSample(const char* dirPath,
                      const char* fileName,
                      const int16_t* leftChannel,
                      const int16_t* rightChannel,
                      uint32_t length);

    bool reloadSamplesFromWorkspace();

    bool drawSampleWaveform(const char* filePath,
                            std::vector<int8_t*>& lower,
                            std::vector<int8_t*>& upper);
    uint32_t getImportingSamplesCount();

    // to na pozniej \/


    uint8_t getNextSongPattern();
    uint8_t getSongPattern(uint8_t pos);


    // UNDO/REDO


    float importMod_getProgress();
    uint8_t exportItFile_getProgress();

    uint8_t exportItFile();

    //-------------------------------------------------
    // globalne
    void getCurrentProjectPathWithName(char* path, int maxLen);
    char* getCurrentProjectName() { return currentProjectName; }
    char* getCurrentProjectPath() { return currentProjectPatch; }
    void clearCurrentProjectPath() { currentProjectPatch[0] = 0; }
    void clearCurrentProjectName() { currentProjectName[0] = 0; }
    char* getProjectNamefromProjectFile() { return projectNamefromProjectFile; }
    char* getProjectPathfromProjectFile() { return projectPatchfromProjectFile; }

    void addCurrentProjectToRecentList();
    bool getProjectRecentList(char** list, int& listLen);
    bool readProjectRecentList();
    void writeProjectRecentList();
    bool validateRecentListFile();

    void checkLoopParameters(struct strInstrument*);

    void createEmptyInstrumentInWorkspace(int idx, char* name, bool lofi = false);
    bool copySampleIntoWorkspaceInstrument(int idx,
                                           char* sourceFilePath,
                                           char* sourceFileName,
                                           uint16_t sampleStart,
                                           uint16_t sampleEnd,
                                           bool lofi = false);
    // Sample memory (Tracker Cycles: samples can lie anywhere in it, in any order)
    bool placeSample(int idx, bool stereo);
    void releaseSampleMemory(int idx);
    void releaseAllSampleMemory();
    void setSampleAddress(int idx, uint8_t* address, bool stereo);
    void refreshUsedMemory();
    void stopNotesFromMemory(const uint8_t* from, const uint8_t* to);

    bool isFilePtiInstrument(char* file);
    uint32_t getSampleMemorySize(int fromSlot, int toSlot);
    void setDefaultActiveInstrument(struct strInstrument* targetInstrument);
    void removeWavExtensionFromName(char* fileName);

    void copySampleNameWithoutExtension(char* sampleName, const char* fileName, int maxLength);

    bool loadInstrumentFormFileStruct(strInstrument* instrument,
                                      strInstrumentFile* instrumentFile,
                                      uint32_t instrumentFileSize,
                                      uint32_t& instrumentFileDataOffsetOut);

    void completeLoadedInstrumentStruct(int idx, bool success, uint32_t samplesCount = 0);

    bool saveSampleDataToWorkspace(int idx);

    bool saveInstrumentStructToWorkspace(int idx);

    void loadProjectValues();

    void saveProjectFileToWorkspace();

    bool loadProjectFileFormFileStruct(strMtProject* project, strProjectFile* pFile);
    bool writeProjectFileToFileStruct(strMtProject* project, strProjectFile* pFile);
    bool updateProjectFileMetadata(const char* projectDirPath);
    bool updatePtiInstrumentName(const char* ptiFilePath);



    void clearWorkspace();
    bool createWorkspaceDirs();

    bool createCurrentProjectFolderTree();

    bool isInstrumentStereo(int idx);
    bool setInstrumentSampleAddress(int idx, uint16_t channelCount, uint32_t samplesCount);
    bool promoteStreamedInstrumentToRam(int idx);
    bool demoteRamInstrumentToStream(int idx,
                                     const char* backingPtiPath,
                                     uint32_t dataOffset,
                                     bool forceStream = false);

    bool isWorkspaceInstrumentPtiFileValid(int idx);
    bool resolveProjectInstrumentPtiPath(int idx, char* outPath, size_t maxLen);
    // Tracker Cycles: of an instrument in any bank (core/tidal/tidal_banks.h)
    bool resolveProjectSoundPath(int id,
                                 char* outPath,
                                 size_t maxLen,
                                 const char* path = nullptr,
                                 const char* name = nullptr);
    void getProjectSoundFolder(int bank,
                               char* outPath,
                               size_t maxLen,
                               const char* path = nullptr,
                               const char* name = nullptr);
    bool getPtiFileDataOffset(const char* path, uint32_t& dataOffsetOut);
    bool isPtiFileValid(char* path,
                        bool& stereo,
                        uint32_t instrumentFileDataOffset,
                        uint32_t expectedSamplesCountPerChannel);

    uint32_t getWaveSizeAndHederIfValid(const char* fileName, strWavFileHeader& header);
    uint32_t getWaveSizeIfValid(const char* filename);
    uint32_t getWaveSizeAfterConversion(const char* filename,
                                        bool countStereo,
                                        bool* outIsStereo = nullptr);

    bool startNewInstrumentSampleLoad(int idx, char* samplePath, uint32_t& instrumentFileDataOffset);
    bool loadSampleData(int idx,
                        uint8_t& sampleLoadStep,
                        uint32_t instrumentFileDataOffset,
                        bool loadPtiOnly);

    uint8_t saveInstrument(uint8_t idx);
    bool saveInstrumentToPtiFile(uint8_t idx, const char* destPath);
    void writeInstrumentToFileStruct(strInstrument* instrument, strInstrumentFile* instrumentFile);

    FileManagerOperation::SampleChannelMode getSampleMode()
    {
        return stereoSampleMode ? FileManagerOperation::kLeftAndRight : FileManagerOperation::kLeft;
    }


  private:
    friend FileManagerOperation;
    FileSystem* fileSystem = nullptr;
    Synth* synth;

    SampleImport sampleImport;
    BeatSliceImport beatSliceImport;
    WorkspaceProjectLoad workspaceProjectLoad;
    WorkspaceProjectSave workspaceProjectSave;
    ProjectOpen projectOpen;
    ProjectSave projectSave;
    InstrumentCopy instrumentCopy;
    InstrumentDelete instrumentDelete;
    SampleMemoryReload sampleMemoryReload;
    SampleMemorySave sampleMemorySave;
    SampleExport sampleExport;
    int currentPattern = -1; // -1 for asserts
    int loadedPattern = -1;  // -1 for asserts

    PatternsMetadata patternsMetadata;

    bool stereoSampleMode = false;
    bool workspaceSaveSuspended = false;

    // na cele zewnetrzne (popupy itp)
    uint8_t status;
    uint8_t progress;

    // wewnetrzne stany maszynki itp
    uint8_t currentOperation;
    uint8_t currentOperationStep;
    // Pattern that loadWorkspacePattern() was asked for and update() has not started yet.
    volatile uint8_t requestedPattern = 0;
    // Pattern that a finished loadWorkspacePattern() left in the sequencer's buffer pattern;
    // 0 once the buffer has been used for anything else.
    volatile uint8_t preloadedPattern = 0;
    char currentCopyDestPath[PATCH_SIZE];
    bool forceOperation;

    // stringi
    char currentProjectPatch[PATCH_SIZE] = { 0 }; // can be 0 if root folder
    char currentProjectName[PROJECT_NAME_SIZE] = { 0 };
    char projectNamefromProjectFile[PROJECT_NAME_SIZE] = { 0 };
    char projectPatchfromProjectFile[PATCH_SIZE - PROJECT_NAME_SIZE] = { 0 };

    // do obliczania progresu
    uint32_t totalMemoryToTranfser;
    uint32_t actualMemoryTransfered;

    // flagi zmian w aktywnym projekcie
    struct strChangesFlags
    {
        uint8_t save_asap;
        uint8_t project;
        uint8_t instrument[kSampleInstrumentsCount];
        uint8_t sample[kSampleInstrumentsCount];
        uint8_t pattern[PATTERN_INDEX_MAX + 1];
    } changesFlags;

    // metody wewnetrzne ------------------------------------
    void report(const char* text, uint8_t value = 0);
    void report(const char* text, const char* text2);
    void moveToNextOperationStep();
    void moveToPrevOperationStep();
    void calcTotalMemoryToTransfer();

    // glowne update / workspace ------------------------------------
    void updateBrowseSamples();
    void updateBrowseFirmwares();
    void updateBrowseGames();
    void updateDrawSampleWaveform();

    void autoSaveProjectToWorkspace();
    void stopAutosave();

    void stopOperationWithError(uint8_t error);

    bool createNewEmptyProjectInWorkspace();

    uint8_t organizeWorkspaceStep;

    // project ------------------------------------

    void modifyWorkspaceProjectFile();

    void writeProjectFile(const char* name, strMtProject* proj);
    bool readProjectFile(const char* name, strMtProject* proj);
    void getDefaultProject(struct strMtProject* source);
    void getDefaultSong(struct strSong* source);
    void getDefaultValues(struct strMtValues* source);

    // pattern ------------------------------------





    uint32_t calcProjectPatternsSize();

    uint16_t projectPatternsCount = 0;
    uint16_t copiedPatternsCount = 0;

    // instrument ------------------------------------
    void getEmptyInstrument(struct strInstrument* source);

    uint8_t currentInstrument = 0;
    uint8_t lastActiveInstrument = 0; // do przydzielania pamieci
    uint8_t deleteEndInstrument;

    // samples ------------------------------------

    void deleteSamplesFromWorkspace();

    uint32_t getInstrumentSampleSizeIfValid(const char* filename, bool* outIsStereo = nullptr);

    uint32_t currentInstrumentFileStructSize;
    uint8_t deleteEndSample;

    uint32_t newSamplesSize = 0;
    uint32_t oldSamplesSize = 0;

    int8_t importStartSlot;
    int8_t importEndSlot;

    uint32_t samplesMemoryCopied;

    // browsers
    // project
    static const uint8_t list_length_max = 101; // 100 + parent folder
    uint8_t projectsListLength = 0;
    static char* projectsList[list_length_max];

    void browseFirmwaresLocation();
    uint8_t firmwaresListLength = 0;
    static char* firmwaresList[list_length_max];

    void browseModsLocation();
    uint8_t modsListLength = 0;
    static char* modsList[list_length_max];

    // export sound

    // recording
    uint8_t recordingImportSlot;

    /// IMPORT .MOD .IT etc


    bool importModFileAfterNewProject = 0;

    uint8_t importModFileType = importModFiletype_mod;

    struct strImportFileDataCommon
    {
        char filename[PATCH_SIZE]; // tylko nazwa
        char path[PATCH_SIZE];     // cala sciezka

    };
    static strImportFileDataCommon impFileData;

    /// IMPORT .MOD



    int8_t periodToNote(uint16_t period);

    /// IMPORT MOD KONIEC

    // import IT






    // import IT koniec

    // EXPORT MOD


    //  draw sample waweform
    void drawSampleWaveformInit();
    void drawSampleWaveformUpdate();
    void drawSampleWaveformFinish();

    // debug Log
    void saveDebugLogToSd();

    CrcCalculator* crcCalculator;
};

extern int16_t externalRamSampleMemory[];

extern cFileManager newFileManager;
#endif /* FILEMANAGER_FILEMANAGER_H_ */
