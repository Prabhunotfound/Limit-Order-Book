
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace network
{
    enum class ClientEventType
    {
        Connected,
        Data,
        Disconnected,
        Error
    };

    struct ClientEvent
    {
        ClientEventType type;
        int client_fd;
        std::string data;
        std::string error;
    };

    class TCPServer
    {
    public:
        TCPServer(
            const std::string &host,
            std::uint16_t port,
            int backlog = 5);

        ~TCPServer();

        TCPServer(const TCPServer &) = delete;
        TCPServer &operator=(const TCPServer &) = delete;

        void start();

        std::vector<ClientEvent> poll_events(int timeout_ms = 1000);

        void send_message(int client_fd, const std::string &message);

        void stop() noexcept;

        bool is_running() const noexcept;
        std::size_t client_count() const noexcept;

    private:
        std::string host_;
        std::uint16_t port_;
        int backlog_;

        int server_fd_;
        std::unordered_set<int> client_fds_;

        void accept_clients(std::vector<ClientEvent> &events);
        void remove_client(int client_fd) noexcept;
    };
}
