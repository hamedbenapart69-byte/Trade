#include "cfss/provider_federation.hpp"
#include "cfss/universe_selection.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using json = nlohmann::json;

void write_output(const std::string& path, const json& output) {
    if (path.empty() || path == "-") {
        std::cout << output.dump(2) << '\n';
        return;
    }
    const std::filesystem::path target{path};
    if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path());
    const auto temporary = target.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("provider_federation_output_open_failed");
        file << output.dump(2) << '\n';
        if (!file) throw std::runtime_error("provider_federation_output_write_failed");
    }
    std::filesystem::rename(temporary, target);
}
}

int main(int argc, char** argv) {
    if (argc > 2) {
        std::cerr << "Usage: provider_federation_probe [output.json|-]\n";
        return EXIT_FAILURE;
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        std::cerr << "provider_federation_curl_init_failed\n";
        return EXIT_FAILURE;
    }
    try {
        bool production_universe_frozen = false;
        const std::filesystem::path universe_path{"config/universe.json"};
        if (std::filesystem::exists(universe_path)) {
            std::ifstream universe_input(universe_path, std::ios::binary);
            if (!universe_input) throw std::runtime_error("provider_federation_universe_open_failed");
            const auto universe = json::parse(universe_input);
            const auto freeze_verification =
                cfss::universe::verify_owner_approved_fixed_nine(universe);
            production_universe_frozen = freeze_verification.verified;
            if (!production_universe_frozen) {
                std::cerr << "PRODUCTION_UNIVERSE_FREEZE_REJECTED reason="
                          << freeze_verification.reason << '\\n';
            }
        }
        const std::filesystem::path provider_policy_path{"config/provider-policy.v1.json"};
        std::ifstream provider_policy_input(provider_policy_path, std::ios::binary);
        if (!provider_policy_input)
            throw std::runtime_error("provider_federation_policy_open_failed");
        const auto provider_policy = json::parse(provider_policy_input);
        const auto output =
            cfss::federation::collect_market_wide_provider_federation(
                production_universe_frozen, provider_policy);
        write_output(argc == 2 ? argv[1] : "-", output);
        const bool pass = output.value("status", std::string{}) ==
            "TWO_FRESH_LICENSE_ELIGIBLE_PROVIDERS_FULL_NINE_ASSET_MATCH";
        curl_global_cleanup();
        return pass ? EXIT_SUCCESS : 2;
    } catch (const std::exception& error) {
        curl_global_cleanup();
        std::cerr << "provider_federation_probe_failed:" << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
