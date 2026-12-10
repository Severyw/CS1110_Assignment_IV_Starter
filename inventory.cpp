#include "inventory.hpp"

#include <ostream>
#include <stdexcept>
#include <vector>
#include <map>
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

Report replay(std::istream& input , const Config& config) {
    std::string line;

    if (!std::getline(input, line) || (line != "event_id,op,sku,from,to,qty" && line != "event_id,op,sku,from,to,qty\r")) {
        throw std::runtime_error("Invalid header");
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();

    auto check_str = [&](int &start, std::string& nline) -> std::string {
        int pos = nline.find(',', start);
        std::string result = nline.substr(start, pos - start);
        if (result.size() > 32 || pos == nline.npos) {
            throw std::runtime_error("Invalid csv");
        }
        for (char &c : result) {
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
                throw std::runtime_error("Invalid csv");
            }
        }
        start = pos + 1;
        return result;
    };

    std::map<std::string, Event> events;
    std::map<std::pair<std::string, std::string>, std::int64_t> quantity;
    int duplicates = 0, applied = 0, max_stock = config.max_stock;
    std::int64_t total_units = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        int start = 0;
        std::string event_id = check_str(start, line);
        if (!event_id.size()) throw std::runtime_error("Invalid csv");

        int pos = line.find(',', start);
        std::string op_str = line.substr(start, pos - start);
        start = pos + 1;
        Operation op;
        if (op_str == "RECEIVE") {
            op = RECEIVE;
        } else if (op_str == "MOVE") {
            op = MOVE;
        } else if (op_str == "ISSUE") {
            op = ISSUE;
        } else throw std::runtime_error("Invalid operation");

        std::string sku = check_str(start, line);
        if (!sku.size()) throw std::runtime_error("Invalid csv");

        std::string from = check_str(start, line);
        std::string to = check_str(start, line);

        pos = line.find(',', start);
        std::string qty_str = line.substr(start, pos - start);
        std::int64_t qty = 0;
        if (qty_str.empty() || qty_str[0] == '0') throw std::runtime_error("Invalid qty");
        for (char &d : qty_str) {
            if (d < '0' || d > '9') throw std::runtime_error("Invalid qty");
            qty = qty * 10 + (d - '0');
            if (qty > 1'000'000'000) throw std::runtime_error("Invalid qty");
        }

        auto it = events.find(event_id);
        if (it == events.end()) {
            events[event_id] = Event{op, sku, from, to, qty};
        } else if (it->second == Event{op, sku, from, to, qty}) {
            duplicates++;
            continue;
        } else {
            throw std::runtime_error("Identical ids with different actions");
        }
        if (op == Operation::RECEIVE) {
            if (!from.empty() || to.empty()) throw std::runtime_error("Wrong from/to record");
            quantity[{to, sku}] += qty;
            if (quantity[{to, sku}] > max_stock) throw std::runtime_error("Quantity exceeds max_stock");
            total_units += qty;
        } else if (op == Operation::MOVE) {
            if (from.empty() || to.empty() || from == to) throw std::runtime_error("Wrong from/to record");
            quantity[{to, sku}] += qty;
            quantity[{from, sku}] -= qty;
            if (quantity[{to, sku}] > max_stock || quantity[{from, sku}] < 0) throw std::runtime_error("Quantity exceeds max_stock or is less than zero");
        } else {
            if (from.empty() || !to.empty()) throw std::runtime_error("Wrong from/to record");
            quantity[{from, sku}] -= qty;
            if (quantity[{from, sku}] < 0) throw std::runtime_error("Quantity is less than zero");
            total_units -= qty;
        }
        applied++;
    }
    Report report;
    report.applied = applied;
    report.duplicates = duplicates;
    report.total_units = total_units;
    for (const auto& [key, qty] : quantity) {
        if (qty > 0) {
            report.stock.push_back({key.first, key.second, qty});
        }
    }
    return report;
}

std::string render_json(const Report& report) {
    std::string json = "{\n  \"applied\": " + std::to_string(report.applied) +
                       ",\n  \"duplicates\": " + std::to_string(report.duplicates) +
                       ",\n  \"total_units\": " + std::to_string(report.total_units) +
                       ",\n  \"stock\": [\n";
    if (!report.stock.empty()) {
        for (const StockEntry &stock : report.stock) {
            std::string stock_text = "    {\"warehouse\": \"" + stock.warehouse + "\", \"sku\": \"" + stock.sku + "\", \"qty\": " + std::to_string(stock.qty) + "},\n";
            json.append(stock_text);
        }
        json.pop_back();
        json.pop_back();
    }
    json.append("\n  ]\n}");
    return json;
}

int run_with_publisher(const std::filesystem::path& config_path,
                       const std::filesystem::path& events_path,
                       const std::filesystem::path& report_path,
                       ReportPublisher& publisher,
                       std::ostream& errors) {

    Config config;
    std::ifstream config_file(config_path);
    if (!config_file) {
        errors << config_path.string() << ": file doesn't exist\n";
        return 1;
    }
    try {
        config = read_config(config_file);
    } catch (std::runtime_error& e) {
        errors << config_path.string() << ": " << e.what() << "\n";
        return 1;
    }
    config_file.close();

    Report events;
    std::ifstream events_file(events_path);
    if (!events_file) {
        errors << events_path.string() << ": file doesn't exist\n";
        return 1;
    }
    try {
        events = replay(events_file, config);
    } catch (std::runtime_error& e) {
        errors << events_path.string() << ": " << e.what() << "\n";
        return 1;
    }
    events_file.close();

    std::string json = render_json(events);

    try {
        publisher.publish(report_path, json);
    } catch (std::runtime_error& e) {
        errors << report_path.string() << ": " << e.what() << "\n";
        return 1;
    }

    return 0;
}

int run(const std::filesystem::path&,
        const std::filesystem::path&,
        const std::filesystem::path&,
        std::ostream& errors) {

    ReportPublisher publisher;
    return run_with_publisher(publisher);
}

void ReportPublisher::publish(const std::filesystem::path &destination, std::string_view json) override {
    std::filesystem::path temp;
    for (int i = 0;; ++i) {
        temp = destination;
        temp += ".tmp" + std::to_string(i);
        if (!std::filesystem::exists(temp)) break;
    }

    try {
        std::ofstream out(temp, std::ios::binary);
        if (!out) {
            throw std::runtime_error("cannot create temporary file");
        }
        out.write(json.data(), static_cast<std::streamsize>(json.size()));
        out.close();
        if (out.fail()) {
            throw std::runtime_error("cannot write temporary file");
        }
        std::filesystem::rename(temp, destination);
    } catch (...) {
        std::error_code ec;
        std::filesystem::remove(temp, ec);
        throw;
    }
}
}

