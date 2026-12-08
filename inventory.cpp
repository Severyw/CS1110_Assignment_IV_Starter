#include "inventory.hpp"

#include <ostream>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <fstream>

namespace inventory {

Config read_config(std::istream& config) {
    int64_t max_stock = 0;
    int ind = 0;
    std::string all_text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};

    auto skip = [&]() {
        while (ind < all_text.size() && (all_text[ind] == ' ' || all_text[ind] == '\r' || all_text[ind] == '\t' || all_text[ind] == '\n')) {
            ind++;
        }
    };

    auto expect = [&](char sym) {
        skip();
        if (ind >= all_text.size() || all_text[ind] != sym) {
            throw std::runtime_error("Invalid config file");
        }
        ind++;
    };

    expect('{');

    skip();
    if (all_text.substr(ind, 11) != "\"max_stock\"") {
        throw std::runtime_error("Invalid config file");
    }
    ind += 11;

    expect(':');

    skip();

    if (ind >= all_text.size() || all_text[ind] < '1' || all_text[ind] > '9') {
        throw std::runtime_error("Invalid config file");
    }

    while (ind < all_text.size() &&
        all_text[ind] >= '0' &&
        all_text[ind] <= '9') {
        max_stock = max_stock * 10 + (all_text[ind] - '0');
        if (max_stock > 1'000'000'000) {
            throw std::runtime_error("Max stock is out of range");
        }
        ind++;
    }

    expect('}');
    skip();

    if (ind != all_text.size()) {
        throw std::runtime_error("Invalid config file");
    }

    return Config{max_stock};
}

Report replay(std::istream&, const Config&) {
    // TODO: Parse the journal, apply operations and return the inventory snapshot.
    throw std::runtime_error("replay is not implemented");
}

std::string render_json(const Report&) {
    // TODO: Serialize the report in a deterministic format.
    throw std::runtime_error("render_json is not implemented");
}

int run_with_publisher(const std::filesystem::path&,
                       const std::filesystem::path&,
                       const std::filesystem::path&,
                       ReportPublisher&,
                       std::ostream& errors) {
    // TODO: Validate inputs and call the publisher once with the final report.
    errors << "inventory: processing is not implemented\n";
    return 1;
}

int run(const std::filesystem::path&,
        const std::filesystem::path&,
        const std::filesystem::path&,
        std::ostream& errors) {
    // TODO: Implement the file publisher and call run_with_publisher.
    errors << "inventory: processing is not implemented\n";
    return 1;
}

}  // namespace inventory

