#ifdef SYNTH_MODULE
#include "SynthModuleHeap.h"

#include <cstdint>
#include <cstring>

namespace
{
// Scopes belong to the main loop: what an interrupt allocates meanwhile isn't meant for here.
bool inInterrupt()
{
    uint32_t number = 0;
#ifdef __arm__
    asm volatile("mrs %0, ipsr" : "=r"(number));
#endif
    return number != 0;
}

// An interrupt may free what the main loop allocated, so the lists change with interrupts off.
class InterruptsOff
{
  public:
    InterruptsOff()
    {
#ifdef __arm__
        asm volatile("mrs %0, primask\n cpsid i" : "=r"(before)::"memory");
#endif
    }
    ~InterruptsOff()
    {
#ifdef __arm__
        asm volatile("msr primask, %0" ::"r"(before) : "memory");
#endif
    }
    InterruptsOff(const InterruptsOff&) = delete;
    InterruptsOff& operator=(const InterruptsOff&) = delete;

  private:
    uint32_t before = 0;
};

// First fit over an address-ordered list.
class Region
{
  public:
    // Payloads start on, and fill, whole lines.
    void init(void* memory, size_t size, size_t line_)
    {
        line = line_;
        const auto address = reinterpret_cast<uintptr_t>(memory);
        const size_t skip = (line - address % line) % line;
        size = (size - skip) / line * line;
        begin = static_cast<uint8_t*>(memory) + skip;
        end = begin + size;
        first = reinterpret_cast<Block*>(begin);
        *first = { size - line, nullptr, 0, 0 };
    }

    void* alloc(size_t size)
    {
        InterruptsOff lock;
        size = (size + line - 1) / line * line;
        for (Block* block = first; block != nullptr; block = block->next)
        {
            if (block->used != 0 || block->size < size)
            {
                continue;
            }
            if (block->size >= size + 2 * line)
            {
                auto* rest = reinterpret_cast<Block*>(payload(block) + size);
                *rest = { block->size - size - line, block->next, 0, 0 };
                block->size = size;
                block->next = rest;
            }
            block->used = 1;
            usedBytes += block->size + line;
            return payload(block);
        }
        return nullptr;
    }

    bool free(void* ptr)
    {
        if (begin == end || ptr < begin || ptr >= end)
        {
            return false;
        }
        InterruptsOff lock;
        auto* freed = reinterpret_cast<Block*>(static_cast<uint8_t*>(ptr) - line);
        freed->used = 0;
        usedBytes -= freed->size + line;
        for (Block* block = first; block != nullptr; block = block->next)
        {
            while (block->used == 0 && block->next != nullptr && block->next->used == 0)
            {
                block->size += block->next->size + line;
                block->next = block->next->next;
            }
        }
        return true;
    }

    [[nodiscard]] size_t used() const { return usedBytes; }
    [[nodiscard]] size_t available() const { return static_cast<size_t>(end - begin) - usedBytes; }

  private:
    struct Block
    {
        size_t size; // payload bytes
        Block* next;
        uint32_t used;
        uint32_t pad;
    };
    static_assert(sizeof(Block) == 16);

    uint8_t* payload(Block* block) const { return reinterpret_cast<uint8_t*>(block) + line; }

    Block* first = nullptr;
    uint8_t* begin = nullptr;
    uint8_t* end = nullptr;
    size_t line = 0;
    size_t usedBytes = 0;
};

// Whole cache lines: the SD driver invalidates the lines it reads into, which would damage a
// neighbour that shared one.
constexpr size_t kExternalLine = 32;
constexpr size_t kFastLine = 16;

Region external;
Region fast[2];
int fastCount = 0;

constexpr int kNoScope = -1;
int scope = kNoScope;

void* allocFast(size_t size)
{
    const bool voice = scope == static_cast<int>(SynthModuleHeap::Memory::kFastVoice);
    for (int i = voice ? fastCount - 1 : 0; i >= 0 && fastCount > 0; i--)
    {
        if (void* ptr = fast[i].alloc(size))
        {
            return ptr;
        }
    }
    return nullptr;
}
}

namespace SynthModuleHeap
{
void initExternal(void* memory, size_t size)
{
    external.init(memory, size, kExternalLine);
}

void addFast(void* memory, size_t size)
{
    if (fastCount < 2)
    {
        fast[fastCount++].init(memory, size, kFastLine);
    }
}

size_t available()
{
    return external.available();
}

size_t usedExternal()
{
    return external.used();
}

size_t usedFast()
{
    return fast[0].used() + fast[1].used();
}

void* alloc(size_t size)
{
    if (scope == kNoScope || inInterrupt())
    {
        return nullptr;
    }
    if (scope != static_cast<int>(Memory::kExternal))
    {
        if (void* ptr = allocFast(size))
        {
            return ptr;
        }
    }
    return external.alloc(size);
}

void* allocPlugin(size_t size)
{
    if (scope == kNoScope || scope == static_cast<int>(Memory::kExternal) || size == 0 ||
        inInterrupt())
    {
        return nullptr;
    }
    void* ptr = allocFast(size);
    if (ptr != nullptr)
    {
        memset(ptr, 0, size); // as the plugin arena does
    }
    return ptr;
}

bool free(void* ptr)
{
    return external.free(ptr) || fast[0].free(ptr) || fast[1].free(ptr);
}

Scope::Scope(Memory memory)
  : previous(scope)
{
    scope = static_cast<int>(memory);
}

Scope::~Scope()
{
    scope = previous;
}
}
#endif
