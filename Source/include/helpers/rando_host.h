#pragma once

// Bridge between the in-game randomizer menu and the integrated generator.
#if defined(DUSK_RANDO_INTEGRATED)
namespace dusk::rando::host {
bool ready();
const char* seedName();
void setSeed(const char* value);
void randomSeed();
const char* error();

bool settingsCommit();
unsigned settingsGroupCount();
const char* settingsGroupName(unsigned group);
unsigned settingsRowCount(unsigned group);
const char* settingsRowName(unsigned group, unsigned row);
const char* settingsRowValue(unsigned group, unsigned row);
bool settingsCycle(unsigned group, unsigned row, int direction);
bool settingsResetRow(unsigned group, unsigned row);

unsigned runCount();
int activeRunIndex();
const char* runName(unsigned index);
bool activateRun(unsigned index);

bool startGeneration();
void finishGeneration();
void setGeneratorPool(void* base, unsigned long bytes, bool large = false);
void addGeneratorPool(void* base, unsigned long bytes, bool large = false);
void clearGeneratorPool();
int generationState();
void clearGenerationResult();
unsigned generationPercent();
const char* generationStatus();
const char* generationError();
}
#endif
