#include "sdd.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;

SDD_CARD(selftest_reports) {
    ctx.actual("Value", ctx.given("Input"));
}

SDD_CARD(selftest_crash) {
    ctx.actual("Value", "reached");
    std::abort();
}

SDD_CARD(selftest_segfault) {
    volatile int* ptr = nullptr;
    *ptr = 1;
    ctx.actual("Value", "reached");
}

SDD_CARD(selftest_hang) {
    std::this_thread::sleep_for(std::chrono::seconds(30));
    ctx.actual("Value", "reached");
}

SDD_CARD(selftest_throw) {
    throw std::runtime_error("deliberate");
}

SDD_CARD(selftest_exit) {
    std::exit(0);
}

SDD_CARD(selftest_nothing) {
    (void)ctx;
}

SDD_CARD(selftest_stray_file) {
    const std::string marker = ctx.given("Marker");
    const bool alreadyPresent = fs::exists("left_behind.txt");
    std::ofstream out("left_behind.txt");
    out << marker;
    out.close();
    ctx.actual("Value", !alreadyPresent);
    ctx.actual("Isolated", marker);
}
