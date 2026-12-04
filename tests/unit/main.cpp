#include <cstring>
#include "test.hpp"

int main(int argc, char** argv) {
    int ran = 0;
    for (auto& c : t::registry()) {
        if (argc > 1 && !std::strstr(c.name, argv[1])) continue;
        int before = t::failures();
        c.fn();
        ++ran;
        std::printf("%s %s\n", t::failures() == before ? "ok  " : "FAIL", c.name);
    }
    std::printf("\n%d test cases, %d checks, %d failures\n", ran, t::checks(), t::failures());
    return t::failures() ? 1 : 0;
}
