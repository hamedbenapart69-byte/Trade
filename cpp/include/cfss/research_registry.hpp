#pragma once

#include "cfss/hash.hpp"

#include <nlohmann/json.hpp>

#include <cerrno>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace cfss::research {

using json = nlohmann::json;

inline bool nonempty_string(const json& object, const char* key) {
    return object.is_object() && object.contains(key) &&
           object.at(key).is_string() &&
           !object.at(key).get<std::string>().empty();
}

inline bool is_sha256(const std::string& value) {
    static const std::regex pattern("^[a-fA-F0-9]{64}$");
    return std::regex_match(value, pattern);
}

inline bool is_utc_timestamp(const std::string& value) {
    static const std::regex pattern(
        R"(^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(\.[0-9]{1,9})?Z$)");
    return std::regex_match(value, pattern);
}

struct ValidationResult {
    bool valid{false};
    bool execution_eligible{false};
    std::vector<std::string> errors;
};

inline ValidationResult validate_experiment(const json& record) {
    ValidationResult result;
    auto fail = [&result](const std::string& reason) { result.errors.push_back(reason); };

    if (!record.is_object()) {
        fail("experiment_must_be_object");
        return result;
    }

    if (record.value("artifact_type", std::string{}) != "cfss_research_experiment_v1")
        fail("unsupported_artifact_type");
    if (!nonempty_string(record, "experiment_id")) fail("missing_experiment_id");
    if (!nonempty_string(record, "research_family")) fail("missing_research_family");
    if (!nonempty_string(record, "mechanism_id")) fail("missing_mechanism_id");
    if (!nonempty_string(record, "asset_universe_id")) fail("missing_asset_universe_id");
    if (!nonempty_string(record, "code_commit_sha")) fail("missing_code_commit_sha");
    else if (!is_sha256(record.at("code_commit_sha").get<std::string>()) &&
             !(record.at("code_commit_sha").get<std::string>().size() == 40 &&
               std::regex_match(record.at("code_commit_sha").get<std::string>(), std::regex("^[a-fA-F0-9]{40}$"))))
        fail("invalid_code_commit_sha");
    if (!nonempty_string(record, "owner_approval_ref")) fail("missing_owner_approval_ref");
    if (!nonempty_string(record, "created_at_utc") ||
        !is_utc_timestamp(record.value("created_at_utc", std::string{})))
        fail("invalid_created_at_utc");

    if (!record.contains("hypothesis") || !record.at("hypothesis").is_object()) {
        fail("missing_hypothesis_object");
    } else {
        const auto& h = record.at("hypothesis");
        for (const char* key : {"research_question", "market_mechanism",
                                "measurable_prediction", "falsification_condition",
                                "primary_metric", "expected_success_regime",
                                "expected_failure_regime"}) {
            if (!nonempty_string(h, key)) fail(std::string("hypothesis_missing_") + key);
        }
        if (h.contains("minimum_effect_bps") &&
            (!h.at("minimum_effect_bps").is_number() ||
             !std::isfinite(h.at("minimum_effect_bps").get<double>()) ||
             h.at("minimum_effect_bps").get<double>() <= 0.0))
            fail("hypothesis_minimum_effect_bps_must_be_positive");
        if (!nonempty_string(h, "expected_direction") || !nonempty_string(h, "horizon"))
            fail("hypothesis_requires_direction_and_horizon");
        if (!h.contains("minimum_effect_bps")) fail("hypothesis_requires_minimum_effect_bps");
    }

    if (!record.contains("data") || !record.at("data").is_object()) {
        fail("missing_data_object");
    } else {
        const auto& d = record.at("data");
        for (const char* key : {"snapshot_id", "snapshot_uri", "snapshot_sha256", "snapshot_hash_status", "data_class",
                                "coverage_start_utc", "coverage_end_utc",
                                "provenance_status"}) {
            if (!nonempty_string(d, key)) fail(std::string("data_missing_") + key);
        }
        if (nonempty_string(d, "snapshot_sha256") &&
            !is_sha256(d.at("snapshot_sha256").get<std::string>()))
            fail("invalid_data_snapshot_sha256");

        const auto data_class = d.value("data_class", std::string{});
        if (data_class != "REAL" && data_class != "PROXY" && data_class != "UNAVAILABLE")
            fail("invalid_data_class");

        if (!d.contains("provider_ids") || !d.at("provider_ids").is_array())
            fail("data_provider_ids_must_be_array");
        else {
            if (data_class == "REAL" && d.at("provider_ids").empty())
                fail("real_data_requires_provider_identity");
            for (const auto& provider_id : d.at("provider_ids")) {
                if (!provider_id.is_string() || provider_id.get<std::string>().empty())
                    fail("provider_ids_must_be_nonempty_strings");
            }
        }
        if (data_class == "REAL" && d.value("provenance_status", std::string{}) != "VERIFIED")
            fail("real_data_requires_verified_provenance");
        if (data_class == "REAL" && d.value("snapshot_hash_status", std::string{}) != "VERIFIED")
            fail("real_data_requires_verified_snapshot_hash");

        if (!is_utc_timestamp(d.value("coverage_start_utc", std::string{})) ||
            !is_utc_timestamp(d.value("coverage_end_utc", std::string{})) ||
            d.value("coverage_start_utc", std::string{}) >= d.value("coverage_end_utc", std::string{}))
            fail("invalid_or_reversed_data_coverage_timestamp");

        if ((data_class == "PROXY" || data_class == "UNAVAILABLE") &&
            !nonempty_string(d, "limitations"))
            fail("proxy_or_unavailable_data_requires_limitations");
        if (d.value("provenance_status", std::string{}) == "VERIFIED" &&
            data_class != "REAL")
            fail("non_real_data_cannot_have_verified_real_provenance");
    }

    bool cost_basis_resolved = false;
    if (!record.contains("execution") || !record.at("execution").is_object()) {
        fail("missing_execution_object");
    } else {
        const auto& e = record.at("execution");
        if (e.value("entry_rule", std::string{}) != "NEXT_BAR_OPEN")
            fail("entry_rule_must_be_next_bar_open");
        if (e.value("signal_confirmation", std::string{}) != "CLOSED_BAR_ONLY")
            fail("signal_confirmation_must_use_closed_bar");
        if (!e.contains("commission_pct") || !e.at("commission_pct").is_number() ||
            std::abs(e.at("commission_pct").get<double>() - 0.04) > 1e-12)
            fail("commission_baseline_must_remain_0_04_percent");
        if (!e.contains("slippage_pct") || !e.at("slippage_pct").is_number() ||
            std::abs(e.at("slippage_pct").get<double>() - 0.02) > 1e-12)
            fail("slippage_baseline_must_remain_0_02_percent");
        const auto basis = e.value("cost_basis", std::string{});
        if (basis != "UNRESOLVED" && basis != "ONE_WAY" && basis != "ROUND_TRIP")
            fail("cost_basis_must_be_explicit_or_unresolved");
        cost_basis_resolved = basis == "ONE_WAY" || basis == "ROUND_TRIP";
        if (!nonempty_string(e, "funding_cost_status"))
            fail("missing_funding_cost_status");
    }

    if (!record.contains("validation_plan") || !record.at("validation_plan").is_object()) {
        fail("missing_validation_plan");
    } else {
        const auto& v = record.at("validation_plan");
        for (const char* key : {"walk_forward", "out_of_sample",
                                "parameter_stability", "cost_sensitivity",
                                "pbo", "deflated_sharpe", "regime_analysis",
                                "benchmark_comparison"}) {
            if (!v.contains(key) || !v.at(key).is_boolean() || !v.at(key).get<bool>())
                fail(std::string("validation_plan_must_predeclare_") + key);
        }
        if (v.value("final_holdout_policy", std::string{}) != "PRESERVE_UNTOUCHED")
            fail("final_holdout_policy_must_preserve_untouched_data");
    }

    if (record.value("lifecycle_status", std::string{}) != "REGISTERED_NOT_EXECUTED")
        fail("new_experiment_must_be_registered_not_executed");
    if (record.value("production_eligible", true) ||
        record.value("signals_enabled", true) ||
        record.value("order_execution_enabled", true))
        fail("research_registry_must_fail_closed");

    result.valid = result.errors.empty();
    result.execution_eligible = result.valid && cost_basis_resolved &&
        record.at("data").value("data_class", std::string{}) == "REAL" &&
        record.at("data").value("provenance_status", std::string{}) == "VERIFIED" &&
        record.at("data").value("snapshot_hash_status", std::string{}) == "VERIFIED" &&
        record.at("execution").value("funding_cost_status", std::string{}) == "VERIFIED";
    return result;
}

inline bool read_all(int fd, std::string& output) {
    output.clear();
    if (::lseek(fd, 0, SEEK_SET) < 0) return false;
    char buffer[8192];
    for (;;) {
        const auto count = ::read(fd, buffer, sizeof(buffer));
        if (count == 0) return true;
        if (count < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        output.append(buffer, static_cast<std::size_t>(count));
    }
}

inline bool verify_chain_text(const std::string& content, std::string* error = nullptr) {
    std::size_t start = 0;
    std::uint64_t expected_sequence = 1;
    std::string previous_hash(64, '0');

    while (start < content.size()) {
        const auto end = content.find('\n', start);
        if (end == std::string::npos) {
            if (error) *error = "ledger_has_unterminated_final_record";
            return false;
        }
        const auto line = content.substr(start, end - start);
        start = end + 1;
        if (line.empty()) {
            if (error) *error = "ledger_contains_empty_record";
            return false;
        }

        json event;
        try { event = json::parse(line); }
        catch (...) {
            if (error) *error = "ledger_contains_invalid_json";
            return false;
        }
        if (!event.is_object() ||
            event.value("sequence", std::uint64_t{0}) != expected_sequence ||
            event.value("previous_event_sha256", std::string{}) != previous_hash ||
            !nonempty_string(event, "event_sha256")) {
            if (error) *error = "ledger_sequence_or_previous_hash_mismatch";
            return false;
        }
        const auto claimed_hash = event.at("event_sha256").get<std::string>();
        if (!is_sha256(claimed_hash)) {
            if (error) *error = "ledger_event_hash_format_invalid";
            return false;
        }
        event.erase("event_sha256");
        const auto actual_hash = cfss::sha256_hex(
            event.dump(-1, ' ', false, json::error_handler_t::strict));
        if (actual_hash != claimed_hash) {
            if (error) *error = "ledger_event_hash_mismatch";
            return false;
        }
        previous_hash = claimed_hash;
        ++expected_sequence;
    }
    return true;
}

inline bool append_registered_experiment(const std::filesystem::path& ledger_path,
                                         const json& experiment,
                                         std::string* error = nullptr) {
    const auto validation = validate_experiment(experiment);
    if (!validation.valid) {
        if (error) {
            *error = "experiment_validation_failed:";
            for (const auto& item : validation.errors) *error += item + ",";
        }
        return false;
    }

    const auto parent = ledger_path.parent_path().empty()
        ? std::filesystem::path{"."} : ledger_path.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    if (ec) {
        if (error) *error = "ledger_directory_create_failed";
        return false;
    }

    const int fd = ::open(ledger_path.c_str(), O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) {
        if (error) *error = "ledger_open_failed";
        return false;
    }
    if (::flock(fd, LOCK_EX) != 0) {
        if (error) *error = "ledger_lock_failed";
        (void)::close(fd);
        return false;
    }

    std::string existing;
    bool ok = read_all(fd, existing);
    std::string chain_error;
    if (!ok || !verify_chain_text(existing, &chain_error)) {
        if (error) *error = ok ? chain_error : "ledger_read_failed";
        (void)::flock(fd, LOCK_UN);
        (void)::close(fd);
        return false;
    }

    std::uint64_t sequence = 1;
    std::string previous_hash(64, '0');
    if (!existing.empty()) {
        const auto last_end = existing.rfind('\n');
        const auto last_start = existing.rfind('\n', last_end == 0 ? 0 : last_end - 1);
        const auto last_line = existing.substr(last_start == std::string::npos ? 0 : last_start + 1,
                                               last_end - (last_start == std::string::npos ? 0 : last_start + 1));
        const auto last_event = json::parse(last_line);
        sequence = last_event.at("sequence").get<std::uint64_t>() + 1;
        previous_hash = last_event.at("event_sha256").get<std::string>();
    }

    // A registration event ID is unique. Replays cannot silently duplicate a trial.
    std::size_t pos = 0;
    while (pos < existing.size()) {
        const auto end = existing.find('\n', pos);
        const auto event = json::parse(existing.substr(pos, end - pos));
        if (event.value("event_type", std::string{}) == "EXPERIMENT_REGISTERED" &&
            event.value("experiment_id", std::string{}) ==
                experiment.value("experiment_id", std::string{})) {
            if (error) *error = "experiment_id_already_registered";
            (void)::flock(fd, LOCK_UN);
            (void)::close(fd);
            return false;
        }
        pos = end + 1;
    }

    json event = {
        {"sequence", sequence},
        {"event_type", "EXPERIMENT_REGISTERED"},
        {"experiment_id", experiment.at("experiment_id")},
        {"occurred_at_utc", experiment.at("created_at_utc")},
        {"previous_event_sha256", previous_hash},
        {"execution_eligible", validation.execution_eligible},
        {"payload", experiment}
    };
    const auto canonical = event.dump(-1, ' ', false, json::error_handler_t::strict);
    event["event_sha256"] = cfss::sha256_hex(canonical);
    const auto line = event.dump(-1, ' ', false, json::error_handler_t::strict) + "\n";

    std::size_t written = 0;
    bool write_ok = true;
    while (written < line.size()) {
        const auto n = ::write(fd, line.data() + written, line.size() - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { write_ok = false; break; }
        written += static_cast<std::size_t>(n);
    }
    if (!write_ok || ::fsync(fd) != 0) {
        if (error) *error = "ledger_append_or_fsync_failed";
        (void)::flock(fd, LOCK_UN);
        (void)::close(fd);
        return false;
    }

    (void)::flock(fd, LOCK_UN);
    (void)::close(fd);
    return true;
}

inline bool verify_ledger(const std::filesystem::path& ledger_path,
                          std::string* error = nullptr) {
    std::ifstream input(ledger_path, std::ios::binary);
    if (!input) {
        if (error) *error = "ledger_not_found_or_unreadable";
        return false;
    }
    const std::string content((std::istreambuf_iterator<char>(input)),
                              std::istreambuf_iterator<char>());
    return verify_chain_text(content, error);
}

} // namespace cfss::research
