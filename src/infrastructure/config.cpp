
#include "config.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace exchange
{
    namespace
    {
        std::string trim(std::string value)
        {
            const auto first = std::find_if_not(
                value.begin(), value.end(),
                [](unsigned char character)
                {
                    return std::isspace(character);
                });

            const auto last = std::find_if_not(
                                  value.rbegin(), value.rend(),
                                  [](unsigned char character)
                                  {
                                      return std::isspace(character);
                                  })
                                  .base();

            if (first >= last)
                return {};

            return std::string(first, last);
        }

        bool parse_bool(const std::string &value, std::size_t line_number)
        {
            if (value == "true" || value == "1" ||
                value == "yes" || value == "on")
                return true;

            if (value == "false" || value == "0" ||
                value == "no" || value == "off")
                return false;

            throw std::runtime_error(
                "Invalid boolean at config line " + std::to_string(line_number));
        }

        template <typename T>
        T parse_integer(const std::string &value, std::size_t line_number)
        {
            T result{};

            const char *begin = value.data();
            const char *end = begin + value.size();

            const auto [ptr, error] = std::from_chars(begin, end, result);

            if (error != std::errc{} || ptr != end)
            {
                throw std::runtime_error(
                    "Invalid integer at config line " + std::to_string(line_number));
            }

            return result;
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
            {
                throw std::runtime_error(
                    "Expected key=value at config line " + std::to_string(line_number));
            }

            const std::string key = trim(line.substr(0, separator));
            const std::string value = trim(line.substr(separator + 1));

            if (section == "logging")
            {
                if (key == "enabled")
                    config.logging.enabled = parse_bool(value, line_number);
                else if (key == "orders_log")
                    config.logging.orders_log = value;
                else if (key == "trades_log")
                    config.logging.trades_log = value;
                else if (key == "exchange_log")
                    config.logging.exchange_log = value;
                else
                    throw std::runtime_error(
                        "Unknown logging setting at config line " +
                        std::to_string(line_number) + ": " + key);
            }
            else if (section == "network")
            {
                if (key == "host")
                    config.network.host = value;
                else if (key == "port")
                {
                    const auto port = parse_integer<unsigned int>(value, line_number);

                    if (port == 0 || port > 65535)
                        throw std::runtime_error("Network port must be between 1 and 65535");

                    config.network.port = static_cast<std::uint16_t>(port);
                }
                else if (key == "backlog")
                {
                    config.network.backlog = parse_integer<int>(value, line_number);

                    if (config.network.backlog <= 0)
                        throw std::runtime_error("Network backlog must be positive");
                }
                else if (key == "max_message_size")
                {
                    config.network.max_message_size =
                        parse_integer<std::size_t>(value, line_number);

                    if (config.network.max_message_size == 0)
                        throw std::runtime_error("Maximum message size must be positive");
                }
                else
                {
                    throw std::runtime_error(
                        "Unknown network setting at config line " +
                        std::to_string(line_number) + ": " + key);
                }
            }
        }

        if (config.network.host.empty())
            throw std::runtime_error("Network host cannot be empty");

        return config;
    }
}
