
#include "network/tcp_server.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace network
{
    TCPServer::TCPServer(
        const std::string &host,
        std::uint16_t port,
        int backlog)
        : host_(host),
          port_(port),
          backlog_(backlog),
          server_fd_(-1)
    {
        if (host_.empty())
            throw std::invalid_argument("Server host cannot be empty");

        if (port_ == 0)
            throw std::invalid_argument("TCP server port cannot be zero");

        if (backlog_ <= 0)
            throw std::invalid_argument("TCP server backlog must be positive");
    }

    TCPServer::~TCPServer()
    {
        stop();
    }

    void TCPServer::start()
    {
        if (is_running())
            throw std::logic_error("TCP server is already running");

        server_fd_ = socket(AF_INET, SOCK_STREAM, 0);

        if (server_fd_ == -1)
            throw std::system_error(errno, std::generic_category(), "socket");

        try
        {
            int reuse = 1;

            if (setsockopt(
                    server_fd_,
                    SOL_SOCKET,
                    SO_REUSEADDR,
                    &reuse,
                    sizeof(reuse)) == -1)
            {
                throw std::system_error(
                    errno, std::generic_category(), "setsockopt");
            }

            sockaddr_in server_addr{};
            server_addr.sin_family = AF_INET;
            server_addr.sin_port = htons(port_);

            if (inet_pton(
                    AF_INET,
                    host_.c_str(),
                    &server_addr.sin_addr) != 1)
            {
                throw std::invalid_argument(
                    "Invalid IPv4 address: " + host_);
            }

            if (bind(
                    server_fd_,
                    reinterpret_cast<sockaddr *>(&server_addr),
                    sizeof(server_addr)) == -1)
            {
                throw std::system_error(
                    errno, std::generic_category(), "bind");
            }

            if (listen(server_fd_, backlog_) == -1)
                throw std::system_error(errno, std::generic_category(), "listen");

            const int flags = fcntl(server_fd_, F_GETFL, 0);

            if (flags == -1 ||
                fcntl(server_fd_, F_SETFL, flags | O_NONBLOCK) == -1)
            {
                throw std::system_error(
                    errno, std::generic_category(), "fcntl");
            }
        }
        catch (...)
        {
            stop();
            throw;
        }
    }

    void TCPServer::accept_clients(std::vector<ClientEvent> &events)
    {
        while (true)
        {
            sockaddr_in client_addr{};
            socklen_t client_addr_len = sizeof(client_addr);

            const int client_fd = accept(
                server_fd_,
                reinterpret_cast<sockaddr *>(&client_addr),
                &client_addr_len);

            if (client_fd == -1)
            {
                if (errno == EINTR)
                    continue;

                if (errno == EAGAIN || errno == EWOULDBLOCK)
                    break;

                throw std::system_error(
                    errno, std::generic_category(), "accept");
            }

            const int flags = fcntl(client_fd, F_GETFL, 0);

            if (flags == -1 ||
                fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) == -1)
            {
                close(client_fd);
                continue;
            }

            client_fds_.insert(client_fd);

            events.push_back({ClientEventType::Connected,
                              client_fd,
                              {},
                              {}});
        }
    }

    std::vector<ClientEvent> TCPServer::poll_events(int timeout_ms)
    {
        if (!is_running())
            throw std::logic_error("TCP server is not running");

        if (timeout_ms < -1)
            throw std::invalid_argument("Invalid poll timeout");

        std::vector<pollfd> descriptors;
        descriptors.reserve(client_fds_.size() + 1);

        descriptors.push_back({server_fd_,
                               POLLIN,
                               0});

        for (const int client_fd : client_fds_)
        {
            descriptors.push_back({client_fd,
                                   POLLIN,
                                   0});
        }

        int ready;

        do
        {
            ready = poll(
                descriptors.data(),
                descriptors.size(),
                timeout_ms);
        } while (ready == -1 && errno == EINTR);

        if (ready == -1)
            throw std::system_error(errno, std::generic_category(), "poll");

        std::vector<ClientEvent> events;

        if (ready == 0)
            return events;

        if (descriptors[0].revents & POLLIN)
            accept_clients(events);

        if (descriptors[0].revents & (POLLERR | POLLHUP | POLLNVAL))
            throw std::runtime_error("Listening socket reported an error");

        for (std::size_t i = 1; i < descriptors.size(); ++i)
        {
            const int client_fd = descriptors[i].fd;
            const short revents = descriptors[i].revents;

            if (revents == 0 || !client_fds_.contains(client_fd))
                continue;

            std::string received_data;
            std::string error;
            bool disconnected = false;

            if (revents & POLLIN)
            {
                char buffer[4096];

                while (true)
                {
                    const ssize_t bytes_received = recv(
                        client_fd,
                        buffer,
                        sizeof(buffer),
                        0);

                    if (bytes_received > 0)
                    {
                        received_data.append(
                            buffer,
                            static_cast<std::size_t>(bytes_received));

                        continue;
                    }

                    if (bytes_received == 0)
                    {
                        disconnected = true;
                        break;
                    }

                    if (errno == EINTR)
                        continue;

                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;

                    error = std::system_error(
                                errno,
                                std::generic_category(),
                                "recv")
                                .what();

                    disconnected = true;
                    break;
                }
            }

            if (revents & POLLNVAL)
            {
                error = "Invalid client socket";
                disconnected = true;
            }
            else if (revents & POLLERR)
            {
                error = "Client socket reported an error";
                disconnected = true;
            }
            else if (revents & POLLHUP)
            {
                disconnected = true;
            }

            if (!received_data.empty())
            {
                events.push_back({ClientEventType::Data,
                                  client_fd,
                                  std::move(received_data),
                                  {}});
            }

            if (disconnected)
            {
                remove_client(client_fd);

                events.push_back({error.empty() ? ClientEventType::Disconnected
                                                : ClientEventType::Error,
                                  client_fd,
                                  {},
                                  std::move(error)});
            }
        }

        return events;
    }

    void TCPServer::send_message(
        int client_fd,
        const std::string &message)
    {
        if (!client_fds_.contains(client_fd))
            throw std::logic_error("Client socket is not connected");

        std::size_t total_sent = 0;

        while (total_sent < message.size())
        {
            const ssize_t bytes_sent = send(
                client_fd,
                message.data() + total_sent,
                message.size() - total_sent,
                MSG_NOSIGNAL);

            if (bytes_sent > 0)
            {
                total_sent += static_cast<std::size_t>(bytes_sent);
                continue;
            }

            if (bytes_sent == -1 && errno == EINTR)
                continue;

            if (bytes_sent == -1 &&
                (errno == EAGAIN || errno == EWOULDBLOCK))
            {
                pollfd descriptor{
                    client_fd,
                    POLLOUT,
                    0};

                int ready;

                do
                {
                    ready = poll(&descriptor, 1, -1);
                } while (ready == -1 && errno == EINTR);

                if (ready == -1)
                    throw std::system_error(
                        errno, std::generic_category(), "poll send");

                if (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))
                    throw std::runtime_error("Client disconnected during send");

                continue;
            }

            if (bytes_sent == 0)
                throw std::runtime_error("Socket connection closed during send");

            throw std::system_error(errno, std::generic_category(), "send");
        }
    }

    void TCPServer::remove_client(int client_fd) noexcept
    {
        if (client_fds_.erase(client_fd) > 0)
            close(client_fd);
    }

    void TCPServer::stop() noexcept
    {
        for (const int client_fd : client_fds_)
            close(client_fd);

        client_fds_.clear();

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

    std::size_t TCPServer::client_count() const noexcept
    {
        return client_fds_.size();
    }
}
