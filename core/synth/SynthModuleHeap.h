#pragma once
// Memory for the synth module's engines (SYNTH_MODULE images only). While a Scope is open,
// operator new takes its memory from here: the patches of 8 engines don't fit the internal heap,
// and voices render faster from the RAM next to the CPU. See docs/synth_module.md.
#ifdef SYNTH_MODULE
#include <cstddef>

namespace SynthModuleHeap
{
enum class Memory
{
    kExternal,  // SDRAM, through the data cache
    kFast,      // internal RAM next to the CPU (the first area only), then SDRAM
    kFastVoice, // the same, but starting with the last area, so that patches can't fill it all
};

void initExternal(void* memory, size_t size);
void addFast(void* memory, size_t size);

size_t available();    // external bytes left
size_t usedExternal();   // bytes in use, with their headers
size_t usedFast();

// nullptr when no Scope is open (or everything is full): use the normal heap then.
void* alloc(size_t size);
// What a synth plugin asks its host for (its voices). nullptr unless the scope is a fast one.
void* allocPlugin(size_t size);
// False when the pointer isn't from here.
bool free(void* ptr);

class Scope
{
  public:
    explicit Scope(Memory memory);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

  private:
    int previous;
};
}
#endif
