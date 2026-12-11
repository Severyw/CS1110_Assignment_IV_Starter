#include "inventory.hpp"

#include <ostream>
#include <stdexcept>
#include <vector>
#include <map>
#include <fstream>

namespace inventory {

Config read_config(std::istream& config) {
    int64_t max_stock = 0;
    size_t ind = 0;
    std::string all_text{std::istreambuf_iterator<char>(config), std::istreambuf_iterator<char>()};

    auto skip = [&]() {
        while (ind < all_text.size() && (all_text[ind] == ' ' || all_text[ind] == '\r' || all_text[ind] == '\t' || all_text[ind] == '\n')) {
            ind++;
        }
    };

    auto expect = [&](char sym) {
        skip();
        if (ind >= all_text.size() || all_text[ind] != sym) {
            throw std::runtime_error("Invalid config: expected a required token ('{', ':' or '}')");
        }
        ind++;
    };

    expect('{');

    skip();
    if (all_text.substr(ind, 11) != "\"max_stock\"") {
        throw std::runtime_error("Invalid config: field \"max_stock\" is missing or misspelled");
    }
    ind += 11;

    expect(':');

    skip();

    if (ind >= all_text.size() || all_text[ind] < '1' || all_text[ind] > '9') {
        throw std::runtime_error("Invalid config: max_stock must be a decimal integer without leading zeros");
    }

    while (ind < all_text.size() &&
        all_text[ind] >= '0' &&
        all_text[ind] <= '9') {
        max_stock = max_stock * 10 + (all_text[ind] - '0');
        if (max_stock > 1'000'000'000) {
            throw std::runtime_error("Invalid config: max_stock must be between 1 and 1000000000");
        }
        ind++;
    }

    expect('}');
    skip();

    if (ind != all_text.size()) {
        throw std::runtime_error("Invalid config: unexpected data after the closing '}'");
    }

    return Config{max_stock};
}

Report replay(std::istream& input , const Config& config) {
    std::string line;
    size_t line_number = 1;

    if (!std::getline(input, line) || (line != "event_id,op,sku,from,to,qty" && line != "event_id,op,sku,from,to,qty\r")) {
        throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid header: expected event_id,op,sku,from,to,qty");
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();

    auto check_str = [&](int &start, std::string& nline) -> std::string {
        size_t pos = nline.find(',', start);
        std::string result = nline.substr(start, pos - start);
        if (result.size() > 32 || pos == nline.npos) {
            throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: expected 6 fields, and id, sku and warehouse of 1-32 characters");
        }
        for (char &c : result) {
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
                throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: id, sku and warehouse may contain only A-Z, 0-9 and _");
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
        line_number++;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        int start = 0;
        std::string event_id = check_str(start, line);
        if (!event_id.size()) throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: event_id is empty");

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
        } else throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: op must be RECEIVE, MOVE or ISSUE");

        std::string sku = check_str(start, line);
        if (!sku.size()) throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: sku is empty");

        std::string from = check_str(start, line);
        std::string to = check_str(start, line);

        if (line.find(',', start) != std::string::npos) {
            throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: expected exactly 6 fields");
        }
        std::string qty_str = line.substr(start);
        std::int64_t qty = 0;
        if (qty_str.empty() || qty_str[0] == '0') throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: qty must be a decimal integer without leading zeros");
        for (char &d : qty_str) {
            if (d < '0' || d > '9') throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: qty must contain only digits");
            qty = qty * 10 + (d - '0');
            if (qty > 1'000'000'000) throw std::runtime_error(std::string("Line ") + std::to_string(line_number) + ": Invalid row: qty must not exceed 1000000000");
        }

        auto it = events.find(event_id);
        if (it == events.end()) {
            events[event_id] = Event{op, sku, from, to, qty};
        } else if (it->second == Event{op, sku, from, to, qty}) {
            duplicates++;
            continue;
        } else {
            throw std::runtime_error(std::string("Event ") + event_id + ": the same event_id is used with different fields");
        }
        if (op == Operation::RECEIVE) {
            if (!from.empty() || to.empty()) throw std::runtime_error(std::string("Event ") + event_id + ": RECEIVE requires empty from and non-empty to");
            quantity[{to, sku}] += qty;
            if (quantity[{to, sku}] > max_stock) throw std::runtime_error(std::string("Event ") + event_id + ": stock would exceed max_stock");
            total_units += qty;
        } else if (op == Operation::MOVE) {
            if (from.empty() || to.empty() || from == to) throw std::runtime_error(std::string("Event ") + event_id + ": MOVE requires two different non-empty warehouses");
            quantity[{to, sku}] += qty;
            quantity[{from, sku}] -= qty;
            if (quantity[{to, sku}] > max_stock || quantity[{from, sku}] < 0) throw std::runtime_error(std::string("Event ") + event_id + ": stock would exceed max_stock or drop below zero");
        } else {
            if (from.empty() || !to.empty()) throw std::runtime_error(std::string("Event ") + event_id + ": ISSUE requires non-empty from and empty to");
            quantity[{from, sku}] -= qty;
            if (quantity[{from, sku}] < 0) throw std::runtime_error(std::string("Event ") + event_id + ": stock would drop below zero");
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

namespace {
    class FilePublisher : public ReportPublisher {
    public:
        void publish(const std::filesystem::path &destination, std::string_view json) override {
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
    };
}

int run(const std::filesystem::path& config_path,
            const std::filesystem::path& events_path,
            const std::filesystem::path& report_path,
            std::ostream& errors) {

    FilePublisher publisher;
    return run_with_publisher(config_path, events_path, report_path, publisher, errors);
}
}