#include "config.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>

namespace exchange
{
    namespace
    {
        std::string trim(std::string value)
        {
            const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char character)
                                                { return std::isspace(character); });
            const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char character)
                                               { return std::isspace(character); })
                                  .base();
            if (first >= last)
                return {};
            return std::string(first, last);
        }

        bool parse_bool(const std::string &value, std::size_t line_number)
        {
            if (value == "true" || value == "1" || value == "yes" || value == "on")
                return true;
            if (value == "false" || value == "0" || value == "no" || value == "off")
                return false;
            throw std::runtime_error("Invalid boolean at config line " + std::to_string(line_number));
        }
    }

    ExchangeConfig load_config(const std::filesystem::path &path)
    {
        std::ifstream file(path);
        if (!file)
            throw std::runtime_error("Cannot open configuration file: " + path.string());

        ExchangeConfig config;
        std::string section;
        std::string line;
        std::size_t line_number = 0;

        while (std::getline(file, line))
        {
            ++line_number;
            line = trim(line);
            if (line.empty() || line.front() == '#' || line.front() == ';')
                continue;

            if (line.front() == '[' && line.back() == ']')
            {
                section = trim(line.substr(1, line.size() - 2));
                continue;
            }

            const std::size_t separator = line.find('=');
            if (separator == std::string::npos)
                throw std::runtime_error("Expected key=value at config line " + std::to_string(line_number));

            const std::string key = trim(line.substr(0, separator));
            const std::string value = trim(line.substr(separator + 1));
            if (section != "logging")
                continue;

            if (key == "enabled")
                config.logging.enabled = parse_bool(value, line_number);
            else if (key == "orders_log")
                config.logging.orders_log = value;
            else if (key == "trades_log")
                config.logging.trades_log = value;
            else if (key == "exchange_log")
                config.logging.exchange_log = value;
            else
                throw std::runtime_error("Unknown logging setting at config line " + std::to_string(line_number) + ": " + key);
        }

        return config;
    }
}
