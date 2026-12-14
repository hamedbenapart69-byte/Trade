#include "cfss/forward_shadow.hpp"
#include "cfss/atomic_file.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: forward_shadow_tracker <l1.json> <ledger-in.json (may not exist)> <ledger-out.json>\n";
        return 2;
    }
    try {
        std::ifstream l1in(argv[1], std::ios::binary);
        if (!l1in) throw std::runtime_error("forward_l1_open_failed");
        const auto l1 = nlohmann::json::parse(l1in);
        nlohmann::json ledger = cfss::forward::empty_ledger();
        if (std::filesystem::exists(argv[2])) {
            std::ifstream in(argv[2], std::ios::binary);
            ledger = nlohmann::json::parse(in);
        }
        const auto out = cfss::forward::process(l1, ledger);
        cfss::write_file_atomic(argv[3], out.dump(2) + "\n", false);
        std::cout << "FORWARD_SHADOW_OK signals=" << out.at("signals").size()
                  << " start_ms=" << out.at("start_ms") << " actionable=false\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FORWARD_SHADOW_ERROR=" << e.what() << '\n';
        return 1;
    }
}
