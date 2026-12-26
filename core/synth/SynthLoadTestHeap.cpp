#ifdef SYNTH_LOAD_TEST
#include "SynthLoadTestHeap.h"

#include <cstdint>

// First fit over an address-ordered list. Only used from the main loop.
// Blocks are whole 32-byte cache lines: the SD driver invalidates the lines it reads into, which
// would damage a neighbour that shared one.
namespace
{
constexpr size_t kLine = 32;

struct alignas(kLine) Block
{
    size_t size; // payload bytes
    Block* next;
    uint32_t used;
    uint32_t pad[(kLine - 2 * sizeof(size_t) - sizeof(uint32_t)) / sizeof(uint32_t)];
};
static_assert(sizeof(Block) == kLine);

Block* first = nullptr;
uint8_t* begin = nullptr;
uint8_t* end = nullptr;
size_t usedBytes = 0;
int scopes = 0;
}

namespace SynthLoadTestHeap
{
void init(void* memory, size_t size)
{
    const auto address = reinterpret_cast<uintptr_t>(memory);
    const size_t skip = (kLine - address % kLine) % kLine;
    size = (size - skip) / kLine * kLine;
    begin = static_cast<uint8_t*>(memory) + skip;
    end = begin + size;
    first = reinterpret_cast<Block*>(begin);
    *first = { size - sizeof(Block), nullptr, 0, {} };
}

size_t used()
{
    return usedBytes;
}

size_t available()
{
    return static_cast<size_t>(end - begin) - usedBytes;
}

void* alloc(size_t size)
{
    if (scopes == 0)
    {
        return nullptr;
    }
    size = (size + kLine - 1) / kLine * kLine;
    for (Block* block = first; block != nullptr; block = block->next)
    {
        if (block->used != 0 || block->size < size)
        {
            continue;
        }
        if (block->size >= size + sizeof(Block) + kLine)
        {
            auto* rest =
              reinterpret_cast<Block*>(reinterpret_cast<uint8_t*>(block + 1) + size);
            *rest = { block->size - size - sizeof(Block), block->next, 0, {} };
            block->size = size;
            block->next = rest;
        }
        block->used = 1;
        usedBytes += block->size + sizeof(Block);
        return block + 1;
    }
    return nullptr;
}

bool free(void* ptr)
{
    if (ptr < begin || ptr >= end)
    {
        return false;
    }
    Block* freed = static_cast<Block*>(ptr) - 1;
    freed->used = 0;
    usedBytes -= freed->size + sizeof(Block);
    for (Block* block = first; block != nullptr; block = block->next)
    {
        while (block->used == 0 && block->next != nullptr && block->next->used == 0)
        {
            block->size += block->next->size + sizeof(Block);
            block->next = block->next->next;
        }
    }
    return true;
}

Scope::Scope()
{
    scopes++;
}

Scope::~Scope()
{
    scopes--;
}
}
#endif
