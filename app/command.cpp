#include "command.hpp"

#include <charconv>
#include <system_error>
#include <vector>

namespace ob {

namespace {

std::vector<std::string_view> split(std::string_view line) {
    constexpr std::string_view whitespace = " \t\r";
    std::vector<std::string_view> words;
    std::size_t start = line.find_first_not_of(whitespace);
    while (start != std::string_view::npos) {
        const std::size_t end = line.find_first_of(whitespace, start);
        words.push_back(line.substr(start, end - start));
        start = line.find_first_not_of(whitespace, end);
    }
    return words;
}

// from_chars reports out-of-range values and rejects a minus sign for unsigned types, unlike
// std::stoul, which would turn "-1" into a huge number.
template <typename Integer>
bool parse_integer(std::string_view word, Integer& value) {
    const char* const end = word.data() + word.size();
    const auto [parsed_to, error] = std::from_chars(word.data(), end, value);
    // Stopping early means trailing junk such as the ".5" in "100.5".
    return error == std::errc{} && parsed_to == end;
}

bool parse_side(std::string_view word, Side& side) {
    if (word == "BUY") {
        side = Side::Buy;
        return true;
    }
    if (word == "SELL") {
        side = Side::Sell;
        return true;
    }
    return false;
}

}  // namespace

std::optional<Command> parse_command(std::string_view line) {
    const std::vector<std::string_view> words = split(line);
    if (words.empty()) {
        return std::nullopt;
    }

    if (words[0] == "LIMIT" && words.size() == 5) {
        LimitCommand command;
        if (parse_integer(words[1], command.id) && parse_side(words[2], command.side) &&
            parse_integer(words[3], command.price) && parse_integer(words[4], command.quantity)) {
            return command;
        }
    } else if (words[0] == "MARKET" && words.size() == 4) {
        MarketCommand command;
        if (parse_integer(words[1], command.id) && parse_side(words[2], command.side) &&
            parse_integer(words[3], command.quantity)) {
            return command;
        }
    } else if (words[0] == "CANCEL" && words.size() == 2) {
        CancelCommand command;
        if (parse_integer(words[1], command.id)) {
            return command;
        }
    } else if (words[0] == "PRINT" && words.size() == 1) {
        return PrintCommand{};
    }
    return std::nullopt;
}

}  // namespace ob
