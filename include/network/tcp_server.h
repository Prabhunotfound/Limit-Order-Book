
#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <cstddef>
#include <cstdint>
#include <string>

class TCPServer
{
public:
    TCPServer(const std::string &host, std::uint16_t port, int backlog = 5);
    ~TCPServer();

    TCPServer(const TCPServer &) = delete;
    TCPServer &operator=(const TCPServer &) = delete;

    void start();
    void accept_client();

    std::string receive_message(std::size_t max_bytes = 4096);
    void send_message(const std::string &message);

    void stop() noexcept;

    bool is_running() const noexcept;
    bool has_client() const noexcept;

private:
    std::string host_;
    std::uint16_t port_;
    int backlog_;
    int server_fd_;
    int client_fd_;
};

#endif
