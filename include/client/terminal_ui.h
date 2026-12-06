#ifndef CLIENT_TERMINAL_UI_H
#define CLIENT_TERMINAL_UI_H

#include <cstdint>
#include <string>
#include <vector>

namespace client
{
    enum class MainMenuAction
    {
        PlaceLimitOrder,
        PlaceMarketOrder,
        ModifyOrder,
        CancelOrder,
        ViewNotifications,
        ViewSessionInformation,
        Disconnect
    };

    struct OrderFormData
    {
        std::string side{"BUY"};
        std::string price;
        std::string quantity;
        std::string order_id;
        std::string new_price;
        std::string new_total_quantity;
    };

    MainMenuAction show_main_menu(
        std::uint64_t client_id,
        const std::string &server_host,
        std::uint16_t server_port);

    bool show_order_form(MainMenuAction action, OrderFormData &data);

    void show_messages(
        const std::string &title,
        const std::vector<std::string> &messages);

    void show_session_information(
        std::uint64_t client_id,
        std::uint64_t next_order_id,
        std::uint64_t next_request_id);
}

#endif
