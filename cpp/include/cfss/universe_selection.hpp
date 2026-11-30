#pragma once

#include "cfss/hash.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace cfss::universe {

using json = nlohmann::json;

struct FreezeVerification {
    bool verified{false};
    std::string reason{"NOT_VERIFIED"};
    std::string evidence_sha256;
};

inline FreezeVerification verify_owner_approved_fixed_nine(
    const json& manifest,
    const std::filesystem::path& evidence_path =
        "docs/evidence/owner-approved-nine-asset-universe-v1.json") {
    if (!manifest.is_object() || !manifest.contains("assets") ||
        !manifest.at("assets").is_array() || manifest.at("assets").size() != 9U ||
        !manifest.contains("selection_freeze") ||
        !manifest.at("selection_freeze").is_object()) {
        return {false, "MANIFEST_SHAPE_INVALID", {}};
    }

    const auto& freeze = manifest.at("selection_freeze");
    if (freeze.value("status", std::string{}) != "FROZEN") {
        return {false, "FREEZE_STATUS_NOT_FROZEN", {}};
    }
    if (!freeze.contains("selection_timestamp_utc") ||
        !freeze.at("selection_timestamp_utc").is_string() ||
        !freeze.contains("selection_rules_version") ||
        !freeze.at("selection_rules_version").is_string() ||
        !freeze.contains("source_snapshot_hashes") ||
        !freeze.at("source_snapshot_hashes").is_array() ||
        freeze.at("source_snapshot_hashes").empty() ||
        !freeze.contains("exclusions") || !freeze.at("exclusions").is_array() ||
        freeze.value("owner_approval_reference", std::string{}).empty()) {
        return {false, "FREEZE_METADATA_INCOMPLETE", {}};
    }

    try {
        std::ifstream input(evidence_path, std::ios::binary);
        if (!input) return {false, "SELECTION_EVIDENCE_FILE_MISSING", {}};
        const std::string raw{
            std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        if (raw.empty()) return {false, "SELECTION_EVIDENCE_FILE_EMPTY", {}};

        const std::string digest = cfss::sha256_hex(raw);
        const auto& hashes = freeze.at("source_snapshot_hashes");
        const bool digest_registered = std::any_of(
            hashes.begin(), hashes.end(), [&](const json& value) {
                return value.is_string() && value.get<std::string>() == digest;
            });
        if (!digest_registered) return {false, "SELECTION_EVIDENCE_HASH_MISMATCH", digest};

        const auto evidence = json::parse(raw);
        const bool content_matches =
            evidence.value("schema_version", std::string{}) == "1.0.0" &&
            evidence.value("artifact_type", std::string{}) ==
                "cfss_owner_universe_selection_evidence_v1" &&
            evidence.value("selection_basis", std::string{}) == "OWNER_SELECTED_FIXED_LIST" &&
            evidence.value("ranking_claim", std::string{}) == "NONE" &&
            evidence.value("selection_rules_version", std::string{}) ==
                freeze.value("selection_rules_version", std::string{}) &&
            evidence.value("owner_approval_reference", std::string{}) ==
                freeze.value("owner_approval_reference", std::string{}) &&
            evidence.value("frozen_at_utc", std::string{}) ==
                freeze.value("selection_timestamp_utc", std::string{}) &&
            evidence.value("assets", json::array()) == manifest.at("assets") &&
            evidence.value("exclusions", json::array()) == freeze.at("exclusions");
        if (!content_matches) return {false, "SELECTION_EVIDENCE_CONTENT_MISMATCH", digest};
        return {true, "OWNER_APPROVED_FIXED_NINE_VERIFIED", digest};
    } catch (const std::exception& error) {
        return {false, std::string{"SELECTION_EVIDENCE_PARSE_OR_READ_ERROR:"} + error.what(), {}};
    }
}

} // namespace cfss::universe
