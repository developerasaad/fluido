#include "test_harness.hpp"

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    return fluido::test::run_all(argc, argv, filter);
}
