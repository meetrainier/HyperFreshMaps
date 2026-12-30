#include "../src/output.hpp"

#include <charconv>
#include <iostream>
#include <map>

namespace {

using namespace hfm;
constexpr std::string_view usage =
    "HyperFresh Maps Phase 1\n"
    "  hfm build --input FILE --out DIRECTORY [--zooms MIN:MAX] [--quarantine]\n"
    "  hfm inspect --inventory FILE (--first | --tile Z/X/Y)\n"
    "  hfm --help\n"
    "The default zooms are 14:17. Build writes a new directory. Both commands emit JSON.\n";

int integer(std::string_view value) {
    int result{};
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size()) {
        throw InputError("invalid integer: " + std::string(value));
    }
    return result;
}

nlohmann::json command(std::string_view operation, int argc, char** argv) {
    if (operation != "build" && operation != "inspect") throw InputError("unknown command");
    const bool build = operation == "build";
    std::map<std::string, std::string> args;
    for (int i = 2; i < argc; ++i) {
        const std::string option = argv[i];
        const bool flag = build ? option == "--quarantine" : option == "--first";
        const bool parameter = build ? option == "--input" || option == "--out" || option == "--zooms"
                                     : option == "--inventory" || option == "--tile";
        if ((!flag && !parameter) || args.contains(option)) throw InputError("unexpected option: " + option);
        if (parameter && (i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--"))) {
            throw InputError("missing value for " + option);
        }
        args.emplace(option, parameter ? argv[++i] : "");
    }
    const auto required = [&](const char* name) -> const std::string& {
        if (!args.contains(name) || args.at(name).empty()) throw InputError(std::string("required: ") + name);
        return args.at(name);
    };
    if (build) {
        BuildConfig config;
        config.quarantine = args.contains("--quarantine");
        if (args.contains("--zooms")) {
            const auto& zooms = args.at("--zooms");
            const auto colon = zooms.find(':');
            if (colon == std::string::npos) throw InputError("use --zooms MIN:MAX");
            config.min_zoom = integer(std::string_view(zooms).substr(0, colon));
            config.max_zoom = integer(std::string_view(zooms).substr(colon + 1));
        }
        return build_directory(required("--input"), required("--out"), config);
    }
    if (args.contains("--first") == args.contains("--tile")) {
        throw InputError("choose --first or --tile Z/X/Y");
    }
    std::optional<TileKey> key;
    if (args.contains("--tile")) {
        const std::string_view tile = required("--tile");
        const auto slash = tile.find('/');
        const auto second = slash == std::string_view::npos ? slash : tile.find('/', slash + 1);
        if (second == std::string_view::npos) throw InputError("use --tile Z/X/Y");
        key = TileKey{integer(tile.substr(0, slash)), integer(tile.substr(slash + 1, second - slash - 1)),
                      integer(tile.substr(second + 1))};
        validate_key(*key);
    }
    return inspect_directory(required("--inventory"), key);
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 1 || std::string_view(argv[1]) == "--help" ||
        (argc == 3 && std::string_view(argv[2]) == "--help")) {
        std::cout << usage;
        return argc == 1 ? 2 : 0;
    }
    try {
        std::cout << command(argv[1], argc, argv).dump(2) << '\n';
    } catch (const InputError& error) {
        std::cerr << "hfm: " << error.what() << '\n';
        return 2;
    } catch (const ValidationError& error) {
        std::cerr << "hfm: " << error.what() << '\n';
        return 3;
    } catch (const OutputConflict& error) {
        std::cerr << "hfm: " << error.what() << '\n';
        return 4;
    } catch (const std::exception& error) {
        std::cerr << "hfm: " << error.what() << '\n';
        return 1;
    }
}
