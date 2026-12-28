// SPDX-License-Identifier: MIT
#pragma once
#include <cstdio>
#include <cstdlib>
#ifdef _MSC_VER
#pragma warning(disable: 4702)    // a check that the compiler can evaluate makes the failure path unreachable
#endif
inline int g_checks = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            std::exit(1);                                               \
        }                                                               \
    } while (0)
