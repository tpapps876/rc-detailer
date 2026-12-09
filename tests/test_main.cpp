#include "test_framework.hpp"

int main() {
    int run = 0;
    for (const auto& c : rcdtest::registry()) {
        const int before = rcdtest::failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            rcdtest::fail(__FILE__, __LINE__, c.name + " threw: " + e.what());
        }
        std::cout << (rcdtest::failures() == before ? "PASS  " : "FAIL  ") << c.name << "\n";
        ++run;
    }
    std::cout << "\n" << run << " tests, " << rcdtest::failures() << " failed checks\n";
    return rcdtest::failures() == 0 ? 0 : 1;
}
