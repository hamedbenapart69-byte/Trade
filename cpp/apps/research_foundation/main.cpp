#include "cfss/research_registry.hpp"

#include <iostream>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (!((mode == "--register" && argc == 4) || (mode == "--verify" && argc == 3))) {
        std::cerr << "Usage: research_foundation --register <experiment.json> <ledger.jsonl>\n"
                     "   or: research_foundation --verify <ledger.jsonl> <unused>\n";
        return 2;
    }

    const std::string input_path = argv[2];
    const std::string ledger_path = mode == "--register" ? argv[3] : argv[2];

    if (mode == "--register") {
        try {
            std::ifstream input(input_path);
            if (!input) {
                std::cerr << "INPUT_OPEN_FAILED\n";
                return 2;
            }
            const auto experiment = cfss::research::json::parse(input);
            std::string error;
            if (!cfss::research::append_registered_experiment(ledger_path, experiment, &error)) {
                std::cerr << "REGISTRATION_REJECTED " << error << "\n";
                return 3;
            }
            const auto validation = cfss::research::validate_experiment(experiment);
            std::cout << "REGISTRATION=ACCEPTED\n"
                      << "EXPERIMENT_ID=" << experiment.at("experiment_id").get<std::string>() << "\n"
                      << "EXECUTION_ELIGIBLE=" << (validation.execution_eligible ? "true" : "false") << "\n"
                      << "LIFECYCLE=REGISTERED_NOT_EXECUTED\n";
            return 0;
        } catch (const std::exception& ex) {
            std::cerr << "REGISTRATION_ERROR " << ex.what() << "\n";
            return 2;
        }
    }

    std::string error;
    if (!cfss::research::verify_ledger(input_path, &error)) {
        std::cerr << "LEDGER_VERIFY=FAIL " << error << "\n";
        return 4;
    }
    std::cout << "LEDGER_VERIFY=PASS\n";
    return 0;
}
