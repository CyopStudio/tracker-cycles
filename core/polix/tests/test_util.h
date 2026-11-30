// Shared helpers for the tracker-polix host tests.
#pragma once
#include <cstdio>
#include <string>
#include <vector>

inline int g_failures = 0;
inline int g_checks = 0;

#define CHECK_EQ_STR(actual, expected, what)                                                          \
    do                                                                                                \
    {                                                                                                 \
        g_checks++;                                                                                   \
        const std::string a_ = (actual), e_ = (expected);                                             \
        if (a_ != e_)                                                                                 \
        {                                                                                             \
            g_failures++;                                                                             \
            std::printf("FAIL %s\n  expected: %s\n  actual:   %s\n", (what), e_.c_str(), a_.c_str()); \
        }                                                                                             \
    } while (0)

#define CHECK(cond, what)                     \
    do                                        \
    {                                         \
        g_checks++;                           \
        if (!(cond))                          \
        {                                     \
            g_failures++;                     \
            std::printf("FAIL %s\n", (what)); \
        }                                     \
    } while (0)

inline std::string join(const std::vector<int>& v)
{
    std::string s;
    for (size_t i = 0; i < v.size(); i++)
    {
        if (i)
            s += ' ';
        s += std::to_string(v[i]);
    }
    return s;
}
