#pragma once
// Second heap for the synth load test. Eight engines' patches don't fit in the Mini's internal
// heap, so while SynthLoadTestHeap::Scope is alive operator new takes memory from here
// (external RAM); operator delete recognises these blocks by their address.
#ifdef SYNTH_LOAD_TEST
#include <cstddef>

namespace SynthLoadTestHeap
{
void init(void* memory, size_t size);
size_t used();
size_t available();
// Hooks for operator new / delete. alloc() returns nullptr outside a Scope or when full.
void* alloc(size_t size);
bool free(void* ptr);

struct Scope
{
    Scope();
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};
}
#endif
