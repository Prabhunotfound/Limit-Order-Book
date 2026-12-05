
#include "network/tcp_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>

TCPServer::TCPServer(const std::string &host, std::uint16_t port, int backlog)
    : host_(host), port_(port), backlog_(backlog), server_fd_(-1), client_fd_(-1)
{
    if (port_ == 0)
    {
        throw std::invalid_argument("TCP server port cannot be zero");
    }

    if (backlog_ <= 0)
    {
        throw std::invalid_argument("TCP server backlog must be positive");
    }
}

TCPServer::~TCPServer()
{
    stop();
}

void TCPServer::start()
{
    if (is_running())
    {
        throw std::logic_error("TCP server is already running");
    }

    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd_ == -1)
    {
        throw std::system_error(errno, std::generic_category(), "socket");
    }

    try
    {
        int reuse = 1;

        if (setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR,
                       &reuse, sizeof(reuse)) == -1)
        {
            throw std::system_error(errno, std::generic_category(), "setsockopt");
        }

        sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port_);

        if (inet_pton(AF_INET, host_.c_str(), &server_addr.sin_addr) != 1)
        {
            throw std::invalid_argument("Invalid IPv4 address: " + host_);
        }

        if (bind(server_fd_,
                 reinterpret_cast<sockaddr *>(&server_addr),
                 sizeof(server_addr)) == -1)
        {
            throw std::system_error(errno, std::generic_category(), "bind");
        }

        if (listen(server_fd_, backlog_) == -1)
        {
            throw std::system_error(errno, std::generic_category(), "listen");
        }
    }
    catch (...)
    {
        stop();
        throw;
    }
}

void TCPServer::accept_client()
{
    if (!is_running())
    {
        throw std::logic_error("TCP server is not running");
    }

    if (has_client())
    {
        throw std::logic_error("A client is already connected");
    }

    sockaddr_in client_addr{};
    socklen_t client_addr_len = sizeof(client_addr);

    client_fd_ = accept(
        server_fd_,
        reinterpret_cast<sockaddr *>(&client_addr),
        &client_addr_len);

    if (client_fd_ == -1)
    {
        throw std::system_error(errno, std::generic_category(), "accept");
    }
}

std::string TCPServer::receive_message(std::size_t max_bytes)
{
    if (!has_client())
    {
        throw std::logic_error("No client is connected");
    }

    if (max_bytes == 0)
    {
        throw std::invalid_argument("Receive buffer size cannot be zero");
    }

    std::string buffer(max_bytes, '\0');

    ssize_t bytes_received;

    do
    {
        bytes_received = recv(client_fd_, buffer.data(), max_bytes, 0);
    } while (bytes_received == -1 && errno == EINTR);

    if (bytes_received == -1)
    {
        throw std::system_error(errno, std::generic_category(), "recv");
    }

    buffer.resize(static_cast<std::size_t>(bytes_received));

    return buffer;
}

void TCPServer::send_message(const std::string &message)
{
    if (!has_client())
    {
        throw std::logic_error("No client is connected");
    }

    std::size_t total_sent = 0;

    while (total_sent < message.size())
    {
        ssize_t bytes_sent = send(
            client_fd_,
            message.data() + total_sent,
            message.size() - total_sent,
            MSG_NOSIGNAL);

        if (bytes_sent == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            throw std::system_error(errno, std::generic_category(), "send");
        }

        if (bytes_sent == 0)
        {
            throw std::runtime_error("Socket connection closed during send");
        }

        total_sent += static_cast<std::size_t>(bytes_sent);
    }
}

void TCPServer::stop() noexcept
{
    if (client_fd_ != -1)
    {
        close(client_fd_);
        client_fd_ = -1;
    }

    if (server_fd_ != -1)
    {
        close(server_fd_);
        server_fd_ = -1;
    }
}

bool TCPServer::is_running() const noexcept
{
    return server_fd_ != -1;
}

bool TCPServer::has_client() const noexcept
{
    return client_fd_ != -1;
}
