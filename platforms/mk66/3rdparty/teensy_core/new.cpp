/* Teensyduino Core Library
 * http://www.pjrc.com/teensy/
 * Copyright (c) 2017 PJRC.COM, LLC.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * 1. The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 * ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "new.h"
#include <bits/functexcept.h>

void * operator new(size_t size)
{
  return malloc(size);
}

void * operator new[](size_t size)
{
  return malloc(size);
}

void operator delete(void * ptr) noexcept
{
  free(ptr);
}

void operator delete[](void * ptr) noexcept
{
  free(ptr);
}

void operator delete(void * ptr, size_t size) noexcept
{
  free(ptr);
}

void operator delete[](void * ptr, size_t size) noexcept
{
  free(ptr);
}

//int __cxa_guard_acquire(__guard *g) {return !*(char *)(g);};
//void __cxa_guard_release (__guard *g) {*(char *)g = 1;};
//void __cxa_guard_abort (__guard *) {}; 

//void __cxa_pure_virtual(void) {};

// Minimal terminate handler: the libstdc++ default (__verbose_terminate_handler)
// demangles the exception type name and pulls in ~26 KB of cp-demangle code,
// and its stderr output cannot be seen on this platform anyway.
// Trap instead of spinning so the terminate reaches the fault handler, where a
// crash reporter can see it (PC in this function, LR at the caller).
namespace __gnu_cxx {
void __verbose_terminate_handler()
{
  __builtin_trap();
}
}

// Tracker Cycles: the same trap, right where the standard library would throw
// (a std::vector too long, an empty std::function called ...). Nothing can
// catch here (-fno-exceptions), so a throw always ended in the handler above,
// but libstdc++'s own versions link ~11 KB of exception and unwinding code.
// A throw function missing here brings all of it back: see "Original FLASH" in
// the build's output (platforms/mk66/makefile).
namespace std {
void __throw_bad_alloc() { __builtin_trap(); }
void __throw_logic_error(const char*) { __builtin_trap(); }
void __throw_length_error(const char*) { __builtin_trap(); }
void __throw_invalid_argument(const char*) { __builtin_trap(); }
void __throw_out_of_range(const char*) { __builtin_trap(); }
void __throw_out_of_range_fmt(const char*, ...) { __builtin_trap(); }
void __throw_bad_function_call() { __builtin_trap(); }
}
