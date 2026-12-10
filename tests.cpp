#include "inventory.hpp"

#include <exception>
#include <iostream>
#include <sstream>
#include <fstream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void accepts_config_with_whitespace() {
    std::istringstream input("{\n  \"max_stock\" : 5\n}\n");
    require(inventory::read_config(input).max_stock == 5, "max_stock should be 5");
}

void repeats_do_not_apply_twice() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\r\n"
        "E1,RECEIVE,SCOPE,,LAB_A,4\r\n"
        "E2,ISSUE,SCOPE,LAB_A,,3\r\n"
        "E2,ISSUE,SCOPE,LAB_A,,3");
    const auto report = inventory::replay(journal, {5});
    require(report.applied == 2, "expected two applied events");
    require(report.duplicates == 1, "expected one duplicate");
    require(report.total_units == 1, "expected one unit across all warehouses");
    require(report.stock.size() == 1, "expected one stock entry");
    const auto& entry = report.stock.front();
    require(entry.warehouse == "LAB_A" && entry.sku == "SCOPE" && entry.qty == 1,
            "expected one SCOPE at LAB_A");
}

void exact_limit() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,4\n"
        "E2,RECEIVE,SCOPE,,LAB_B,5\n"
        "E3,MOVE,SCOPE,LAB_B,LAB_A,1");
    const auto report = inventory::replay(journal, {5});
    require(report.applied == 3, "expected three applied events");
    require(report.duplicates == 0, "expected zero duplicate");
    require(report.total_units == 9, "expected nine unit across all warehouses");
    require(report.stock.size() == 2, "expected two stock entry");
}

void exceed_limit() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,2\n"
        "E2,RECEIVE,SCOPE,,LAB_B,2\n"
        "E3,MOVE,SCOPE,LAB_B,LAB_A,2");
    bool thrown = false;
    try {
        inventory::replay(journal, {3});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    require(thrown, "expected an error when stock exceeds max_stock");
}

void move_exceed_remainder() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,1\n"
        "E2,RECEIVE,SCOPE,,LAB_B,2\n"
        "E3,MOVE,SCOPE,LAB_B,LAB_A,3");
    bool thrown = false;
    try {
        inventory::replay(journal, {5});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    require(thrown, "expected an error when E3 trying move an amount of SCOPE that exceed remainder");
}

void issue_exceed_remainder() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,1\n"
        "E3,ISSUE,SCOPE,LAB_A,,3");
    bool thrown = false;
    try {
        inventory::replay(journal, {5});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    require(thrown, "expected an error when E3 trying issue an amount of SCOPE that exceed remainder");
}

void request_duplicat_after_stack_change() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\n"
        "E2,MOVE,SCOPE,LAB_A,LAB_B,2\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\n");
    const auto report = inventory::replay(journal, {6});
    require(report.applied == 2, "expected two applied events");
    require(report.duplicates == 1, "expected one duplicate");
    require(report.total_units == 5, "expected five unit across all warehouses");
    require(report.stock.size() == 2, "expected two stock entry");
    const auto& entry = report.stock.front();
    require(entry.warehouse == "LAB_A" && entry.sku == "SCOPE" && entry.qty == 3,
            "expected three SCOPE at LAB_A");
}

void id_conflict() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\n"
        "E1,ISSUE,SCOPE,LAB_A,,3");
    bool thrown = false;
    try {
        inventory::replay(journal, {6});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    require(thrown, "expected an id error");
}

void sorting_test() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,5\n"
        "E2,RECEIVE,METER,,LAB_A,5\n");
    const auto report = inventory::replay(journal, {6});
    const auto& first = report.stock.front();
    const auto& second = report.stock[1];
    require(first.warehouse == "LAB_A" && first.sku == "METER" && first.qty == 5,
            "expected five METER at LAB_A");
    require(second.warehouse == "LAB_A" && second.sku == "SCOPE" && second.qty == 5,
            "expected five SCOPE at LAB_A");
}

void total_units_boundary_test() {
    std::istringstream journal(
        "event_id,op,sku,from,to,qty\n"
        "E1,RECEIVE,SCOPE,,LAB_A,1000000000\n"
        "E2,RECEIVE,METER,,LAB_A,1000000000\n"
        "E3,RECEIVE,METER,,LAB_B,1000000000\n");
    const auto report = inventory::replay(journal, {1'000'000'000});
    require(report.total_units == 3'000'000'000, "expected 3'000'000'000 unit across all warehouses");
}

void success_file_replacing() {
    std::ostringstream error;
    int returned_value_1 = inventory::run("./test_files/config.json", "./test_files/events_test_1.csv", "./test_files/report_1", error);
    require(returned_value_1 == 0, "return of valid file is not 0");
    std::ifstream report1("./test_files/report_1");
    std::string report_text_1 = std::string{std::istreambuf_iterator<char>(report1), std::istreambuf_iterator<char>()};
    require(error.str().empty(), "error isn't empty");
    error.str("");
    int returned_value_2 = inventory::run("./test_files/config.json", "./test_files/events_test_2.csv", "./test_files/report_1", error);
    require(returned_value_2 == 0, "return of valid file is not 0");
    std::ifstream report2("./test_files/report_1");
    std::string report_text_2 =  std::string{std::istreambuf_iterator<char>(report2), std::istreambuf_iterator<char>()};
    require(report_text_1 != report_text_2, "old report was not replaced");
    require(error.str().empty(), "error isn't empty");
}

void unexisting_files_test() {
    std::ostringstream error;
    inventory::run("./test_files/config.json", "./test_files/events_test_1.csv", "./test_files/report_2", error);
    std::ifstream report1("./test_files/report_2");
    std::string report_text_1 = std::string{std::istreambuf_iterator<char>(report1), std::istreambuf_iterator<char>()};
    require(!report_text_1.empty(), "a valid request is empty");
    error.str("");
    int returned_value_2 = inventory::run("./test_files/cool.json", "./test_files/events_test_1.csv", "./test_files/report_2", error);
    std::ifstream report2("./test_files/report_2");
    std::string report_text_2 = std::string{std::istreambuf_iterator<char>(report2), std::istreambuf_iterator<char>()};
    require(returned_value_2 == 1, "return of request with unexisting file is not 1");
    require(!error.str().empty(), "error isn't empty");
    require(report_text_1 == report_text_2, "run with unexisting file changes report");
    error.str("");
    int returned_value_3 = inventory::run("./test_files/config.json", "./test_files/cool", "./test_files/report_2", error);
    std::ifstream report3("./test_files/report_2");
    std::string report_text_3 = std::string{std::istreambuf_iterator<char>(report3), std::istreambuf_iterator<char>()};
    require(returned_value_3 == 1, "return of request with unexisting file is not 1");
    require(!error.str().empty(), "error isn't empty");
    require(report_text_1 == report_text_3, "run with unexisting file changes report");
}

void invalid_log() {
    std::ostringstream error;
    inventory::run("./test_files/config.json", "./test_files/events_test_1.csv", "./test_files/report_3", error);
    std::ifstream report1("./test_files/report_3");
    std::string report_text_1 = std::string{std::istreambuf_iterator<char>(report1), std::istreambuf_iterator<char>()};
    require(!report_text_1.empty(), "a valid request is empty");
    error.str("");
    int returned_value_2 = inventory::run("./test_files/config.json", "./test_files/conflict.csv", "./test_files/report_3", error);
    std::ifstream report2("./test_files/report_3");
    std::string report_text_2 = std::string{std::istreambuf_iterator<char>(report2), std::istreambuf_iterator<char>()};
    require(returned_value_2 == 1, "return of request with invalid file is not 1");
    require(!error.str().empty(), "error isn't empty");
    require(report_text_1 == report_text_2, "invalid log change report file");;
}

}  // namespace

int main() {
    const struct Test {
        const char* name;
        void (*run)();
    } tests[] = {
        {"configuration accepts whitespace", accepts_config_with_whitespace},
        {"repeated events applied once", repeats_do_not_apply_twice},
        {"exact max_stock limit test", exact_limit},
        {"exceeded max_stock limit test", exceed_limit},
        {"move an amount exceeding the balance", move_exceed_remainder},
        {"issue an amount exceeding the balance", issue_exceed_remainder},
        {"repeated events, which interrupted by another event, applied once",request_duplicat_after_stack_change},
        {"id conflict", id_conflict},
        {"sorting test", sorting_test},
        {"testing total units boundary", total_units_boundary_test},
        {"testing replacing the old report", success_file_replacing},
        {"applying unexisting files to run", unexisting_files_test},
        {"invalid log", invalid_log},

    };
    int failed = 0;
    for (const auto& test : tests) {
        try {
            test.run();
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
        }
    }
    return failed == 0 ? 0 : 1;
}