#pragma once

// Minimal test harness: no framework, no exceptions.
//
//   NETHER_TEST(name) { CHECK(1 + 1 == 2); }
//   int main() { return nether_test::run_all(); }

#include <stdio.h>

namespace nether_test {

using TestFn = void (*)();

struct TestCase {
    const char* name;
    TestFn      fn;
    TestCase*   next;
};

inline TestCase*& registry() {
    static TestCase* head = nullptr;
    return head;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    TestCase node;
    Registrar(const char* name, TestFn fn) : node{name, fn, nullptr} {
        // Append so tests run in declaration order.
        TestCase** tail = &registry();
        while (*tail) tail = &(*tail)->next;
        *tail = &node;
    }
};

inline int run_all() {
    int tests = 0;
    for (TestCase* t = registry(); t; t = t->next) {
        const int before = failures();
        t->fn();
        printf("%s %s\n", failures() == before ? "[ ok ]" : "[FAIL]", t->name);
        ++tests;
    }
    printf("%d test(s), %d failed check(s)\n", tests, failures());
    return failures() == 0 ? 0 : 1;
}

}  // namespace nether_test

#define NETHER_TEST(name)                                                  \
    static void name();                                                  \
    static nether_test::Registrar name##_registrar(#name, name);           \
    static void name()

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            printf("  %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++nether_test::failures();                                     \
        }                                                                \
    } while (0)
