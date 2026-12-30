#include "output.hpp"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <fcntl.h>
#include <iostream>
#include <sstream>
#include <sys/resource.h>

namespace hfm {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

std::string read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw InputError("cannot open " + path.string());
    std::ostringstream data;
    data << input.rdbuf();
    if (input.bad() || data.bad()) throw InputError("could not read " + path.string());
    return data.str();
}

void write(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output << bytes;
    output.close();
}

void write_json(const fs::path& path, const Json& value) {
    write(path, value.dump(2) + '\n');
}

class StagingDirectory {
public:
    explicit StagingDirectory(const fs::path& parent) {
        auto pattern = (parent / ".hfm-stage-XXXXXX").string();
        if (!mkdtemp(pattern.data())) {
            throw std::system_error(errno, std::generic_category(), "create staging directory");
        }
        path = std::move(pattern);
    }

    StagingDirectory(const StagingDirectory&) = delete;
    StagingDirectory& operator=(const StagingDirectory&) = delete;

    ~StagingDirectory() {
        if (!path.empty()) {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    }

    void publish(const fs::path& destination) {
        if (renameat2(AT_FDCWD, path.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE) != 0) {
            if (errno == EEXIST) throw OutputConflict("output already exists: " + destination.string());
            throw std::system_error(errno, std::generic_category(), "publish output");
        }
        path.clear();
    }

    fs::path path;
};

TileKey manifest_key(const Json& entry) {
    const auto component = [&](const char* field) {
        const auto& value = entry.at(field);
        if (!value.is_number_integer() || value < 0 || value > INT_MAX) {
            throw ValidationError("invalid inventory tile key");
        }
        return value.get<int>();
    };
    return {component("z"), component("x"), component("y")};
}

} // namespace

nlohmann::json build_directory(const fs::path& input, const fs::path& destination,
                               const BuildConfig& config) {
    const auto start = Clock::now();
    config.validate();
    auto out = fs::absolute(destination).lexically_normal();
    if (!out.has_filename() && out.has_relative_path()) {
        out = out.parent_path();
    }
    if (fs::exists(fs::symlink_status(out))) {
        throw OutputConflict("output already exists: " + out.string());
    }
    const auto bytes = read(input);
    const auto source = read_geojson(bytes, config.quarantine);
    const auto parsed = Clock::now();
    const auto candidates = assign_tiles(source.features, config);
    const auto assigned = Clock::now();
    Json settings{{"schema_version", 1}, {"mvt_version", "2.1"}, {"min_zoom", config.min_zoom},
                  {"max_zoom", config.max_zoom}, {"extent", extent}, {"buffer", buffer},
                  {"quarantine", config.quarantine}};
    const auto settings_digest = digest(settings.dump());
    Json inventory{{"schema_version", 1}, {"source_digest", source.digest},
                   {"settings_digest", settings_digest}, {"digest_algorithm", "fnv1a64"},
                   {"tiles", Json::array()}};

    fs::create_directories(out.parent_path());
    StagingDirectory staging(out.parent_path());
    BuildStats stats;
    stats.tiles_considered = candidates.size();
    std::map<std::string, std::uint64_t> tiles_per_zoom;
    for (const auto& [key, features] : candidates) {
        const auto tile = compile_tile(key, features, stats);
        if (tile.bytes.empty()) continue;
        const auto path = tile_path(key);
        write(staging.path / path, tile.bytes);
        ++tiles_per_zoom[std::to_string(key.z)];
        inventory["tiles"].push_back({{"z", key.z}, {"x", key.x}, {"y", key.y},
            {"path", path}, {"digest", digest(tile.bytes)}, {"bytes", tile.bytes.size()},
            {"feature_counts", tile.feature_counts}});
    }
    write_json(staging.path / "config.json", settings);
    write_json(staging.path / "input-provenance.json",
               {{"schema_version", 1}, {"source_digest", source.digest},
                {"input_bytes_digest", digest(bytes)}, {"digest_algorithm", "fnv1a64"}});
    write_json(staging.path / "inventory.json", inventory);
    for (const auto& item : source.rejected) {
        std::cerr << "quarantined " << item["id"] << ": " << item["reason"] << '\n';
    }
    write(staging.path / "build.log",
          "Build complete\nQuarantined features: " + source.rejected.dump() + "\n");
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        throw std::system_error(errno, std::generic_category(), "read peak RSS");
    }
    const auto end = Clock::now();
    const auto seconds = [](auto elapsed) { return std::chrono::duration<double>(elapsed).count(); };
    Json summary{{"schema_version", 1}, {"source_digest", source.digest}, {"settings_digest", settings_digest},
        {"features", source.features.size()}, {"geometry_counts", source.geometry_counts},
        {"vertices", source.vertices}, {"invalid_features", source.rejected.size()},
        {"discarded_features", source.rejected.size()}, {"quarantined", source.rejected},
        {"tiles_considered", stats.tiles_considered}, {"tiles_rebuilt", stats.tiles_rebuilt},
        {"tiles_written", stats.tiles_written}, {"tiles_reused", 0}, {"tiles_removed", 0},
        {"tiles_per_zoom", tiles_per_zoom}, {"tile_bytes", stats.tile_bytes},
        {"collapsed_rings", stats.collapsed_rings}, {"collapsed_lines", stats.collapsed_lines},
        {"wall_seconds", seconds(end - start)}, {"peak_rss_kib", usage.ru_maxrss},
        {"stage_seconds", {{"ingest", seconds(parsed - start)}, {"assignment", seconds(assigned - parsed)},
                           {"compile_and_write", seconds(end - assigned)}}}};
    write_json(staging.path / "summary.json", summary);
    staging.publish(out);
    return summary;
}

nlohmann::json inspect_directory(const fs::path& inventory, std::optional<TileKey> key) {
    try {
        const auto manifest = Json::parse(read(inventory));
        if (manifest.at("schema_version") != 1 || manifest.at("digest_algorithm") != "fnv1a64" ||
            !manifest.at("tiles").is_array()) {
            throw ValidationError("unsupported inventory format");
        }
        for (const auto& entry : manifest["tiles"]) {
            const auto actual_key = manifest_key(entry);
            const auto expected = tile_path(actual_key);
            if (entry.at("path") != expected) throw ValidationError("invalid inventory tile path");
            if (key && *key != actual_key) continue;
            const auto root = fs::canonical(fs::absolute(inventory).parent_path());
            const auto file = root / expected;
            if (!fs::exists(file) || fs::canonical(file) != file) {
                throw ValidationError("missing tile or unexpected symbolic link");
            }
            const auto data = read(file);
            if (entry.at("bytes") != data.size() || entry.at("digest") != digest(data)) {
                throw ValidationError("tile size or digest mismatch: " + expected);
            }
            return inspect_tile(actual_key, data);
        }
    } catch (const Json::exception& error) {
        throw ValidationError(error.what());
    } catch (const InputError& error) {
        throw ValidationError(error.what());
    }
    throw ValidationError(key ? "tile absent from inventory" : "inventory has no tiles");
}

} // namespace hfm
