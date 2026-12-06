#include "cfss/atomic_file.hpp"
#include "cfss/c10_l1.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

using json = nlohmann::json;
static json read_json(const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("input_open_failed:" + p);
    return json::parse(in);
}

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "usage: c10_report_probe <universe.json> <release_gate.json> <l1.json|-> <run_id> <output.json>\n";
        return 2;
    }
    try {
        const auto universe = read_json(argv[1]);
        const auto gate = cfss::c10::gate_from_json(read_json(argv[2]));
        json l1 = json::object();
        std::string l1_error;
        if (std::string(argv[3]) != "-") {
            try { l1 = read_json(argv[3]); } catch (const std::exception& e) { l1_error = e.what(); }
        }
        const auto report = cfss::c10::build_report(cfss::c10::universe_ids(universe),
                                                    cfss::c10::inputs_from_l1(universe, l1), gate, argv[4],
                                                    universe.value("version", std::string{"UNKNOWN"}));
        const auto violations = cfss::c10::validate_report(report);
        auto j = cfss::c10::to_json(report);
        j["l1_input_error"] = l1_error.empty() ? json(nullptr) : json(l1_error);
        j["contract_violations"] = violations;
        cfss::write_file_atomic(argv[5], j.dump(2) + "\n", true);
        std::cout << "C10_REPORT complete=" << report.complete << " actionable=" << report.actionable_signal_count
                  << " violations=" << violations.size() << '\n';
        return violations.empty() ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "C10_REPORT_ERROR=" << e.what() << '\n';
        return 1;
    }
}
