// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The project's 384 instruments on the device (1.2, docs/tidal_instruments.md):
// a table with everyone's settings, the engine's 48 slots as a cache of it,
// and the loader that keeps in memory what plays and what the page needs.
// `id` is an instrument (tidal/core/sound_banks.h), `slot` an engine slot
// (mtProject.instrument / sampleMemory). Main loop only.
#pragma once
#include <stdint.h>

#include "../../tidal/core/sound_banks.h"

struct strInstrument;

namespace banks {

void init();   // once SDRAM is up
void clear();  // another project: no instruments

// ---- the table ----------------------------------------------------------------
// An instrument's settings: the engine slot's while one holds it.
const strInstrument& info(int id);
bool active(int id);         // it is in the project
int activeCount(int bank);   // slots used in a bank, all banks with -1
strInstrument& stored(int id);  // the table's own entry (project load); then changed()
void changed();              // names or settings changed: look names up again
uint32_t version();          // counts changed() and every load / unload
uint32_t shownVersion();     // the same, only for what the page shows (names, its sounds)
int find(const char* name);  // the instrument code calls `name`, lowest id first, or -1
const char* name(int id);    // what code calls it, "" = not in the project
// `base` with a number if another instrument than `id` has the name; true if so.
bool freeName(char* out, int cap, const char* base, int id);
// The last sound that got a number (its id, `base` what it would have been called), once; or -1
int takeNumbered(char* base, int cap);

// ---- engine slots --------------------------------------------------------------
int held(int slot);          // the instrument in a slot, or -1
int slotOf(int id);          // the slot that holds it, or -1
int fileNumber(int slot);    // of Workspace/instruments/instrument_NN.pti
bool loaded(int id);         // its sample can be played
// A slot with the instrument's settings (its sample may still be on the card);
// -1 if all 48 are in use. An id that isn't in the project gets an empty slot.
int take(int id);
void drop(int id);           // removed from the project: slot and table entry emptied
// Settings back to the table, the working copy written if they changed.
void store(int slot);

// ---- memory ----------------------------------------------------------------------
bool playing(int id);        // a block that plays names it
bool onPage(int id);         // the page shown names it
bool named(int id);          // some page's code names it, or a let (reads the pages when the code changed)
// The pages that name it, "drums, page2, lets"; how many
int pagesNaming(int id, char* out, int cap);
bool stays(int slot);        // not to be unloaded now
uint32_t staysBytes(int exceptSlot = -1);  // sample memory that can't be freed now
void unload(int slot);       // the sample goes, the settings stay
uint32_t lastUsed(int slot);  // ms
// Audio in the working copy that the project's folder doesn't have yet.
void audioChanged(int id);   // it was written
void audioSaved(int id);     // it was copied to the project
bool audioIsSaved(int id);
// The file with an instrument's audio: the working copy, or the project's (of
// the project at `path` / `name`, default the open one).
bool audioFile(int id, char* file, int cap, uint32_t& offset, uint32_t& bytes, const char* path = nullptr,
               const char* name = nullptr);
void rebindStreams();        // the project's files were moved

// ---- loading in the background -----------------------------------------------------
enum class State : uint8_t { Missing, Loading, Loaded, NoRoom };
State state(int id);         // what the page shows for it
State stateOf(const char* name);  // the same, by the name in the code (quick: every word, every frame)
void lookNow();              // what plays or a Launch pad waits for changed
void update();               // once per main-loop pass
void cancel();               // the file manager starts something: stop the load at hand
void settle();               // cancel(), and no sample is half moved: before others place samples
bool busy();                 // a load is under way
bool loadNow(int id);        // waits for it (the music carries on); false: can't
void setPageBank(int bank);  // the bank the pads show: loaded last, if there is room
int pageBank();
// The Sample Editor's buffers are the top of the sample memory: samples stay below meanwhile.
void reserveEditBuffer(bool on);

// ---- the instrument the screens show -------------------------------------------------
int current();                // an instrument's id (the last one while a MIDI channel is picked)
void setCurrent(int id);
void setCurrentOther(int n);  // a MIDI channel / synth, numbered as in lastUsedInstrument
int currentOther();           // -1 with an instrument
// Gives the current instrument an engine slot (lastUsedInstrument) and pins it until the next
// one or closeCurrent(). `load`: waits for its sample; else it is loaded in the background.
bool openCurrent(bool load);
void closeCurrent();
int currentSlot();            // of current(), even while a MIDI channel is picked
void keep(int slot);          // pinned as well, until openCurrent()
// Another name for it, in the code of every page too; true if it got a number because the name is taken.
bool rename(int id, const char* name);
// A name the code uses and the project doesn't have: the Sample Loader looks for it when it opens.
void setWanted(const char* name);
bool takeWanted(char* out, int cap);

}  // namespace banks
