
#include "client/terminal_ui.h"

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <string>
#include <vector>

namespace client
{
    namespace
    {
        using namespace ftxui;

        Element header()
        {
            return vbox({text("MINI ELECTRONIC TRADING EXCHANGE") | bold | center,
                         text("TRADING TERMINAL") | dim | center,
                         separator()});
        }

        Elements split_message_lines(const std::string &message)
        {
            Elements lines;
            std::size_t start = 0;

            while (start < message.size())
            {
                const std::size_t end = message.find('\n', start);
                lines.push_back(text(message.substr(
                    start,
                    end == std::string::npos ? end : end - start)));

                if (end == std::string::npos)
                    break;

                start = end + 1;
            }

            return lines;
        }

        InputOption input_style()
        {
            InputOption option;

            option.transform = [](InputState state)
            {
                return state.element | border |
                       color(state.focused ? Color::Cyan : Color::White);
            };

            return option;
        }
    }

    MainMenuAction show_main_menu(
        std::uint64_t client_id,
        const std::string &server_host,
        std::uint16_t server_port)
    {
        using namespace ftxui;

        std::vector<std::string> entries = {
            "Place Limit Order",
            "Place Market Order",
            "Modify Existing Order",
            "Cancel Existing Order",
            "View Notifications",
            "View Session Information",
            "Disconnect"};

        int selected = 0;
        auto menu = Menu(&entries, &selected);
        auto screen = ScreenInteractive::Fullscreen();

        auto renderer = Renderer(menu, [&]
                                 { return vbox({header(),
                                                hbox({text("CONNECTION: "),
                                                      text("CONNECTED") | color(Color::Green) | bold}),
                                                text("CLIENT ID: " + std::to_string(client_id)),
                                                text("SERVER: " + server_host + ":" +
                                                     std::to_string(server_port)),
                                                separator(),
                                                text("TRADING OPERATIONS") | bold,
                                                menu->Render(),
                                                filler(),
                                                separator(),
                                                text("UP/DOWN  Navigate     ENTER  Select     Q  Disconnect") | dim}) |
                                          border | size(WIDTH, EQUAL, 76); });

        auto component = CatchEvent(renderer, [&](Event event)
                                    {
            if (event == Event::Character('q') ||
                event == Event::Character('Q') ||
                event == Event::Escape)
            {
                selected = static_cast<int>(MainMenuAction::Disconnect);
                screen.Exit();
                return true;
            }

            if (event == Event::Return)
            {
                screen.Exit();
                return true;
            }

            return false; });

        screen.Loop(component);
        return static_cast<MainMenuAction>(selected);
    }

    bool show_order_form(MainMenuAction action, OrderFormData &data)
    {
        using namespace ftxui;

        std::string side = data.side;
        std::string price = data.price;
        std::string quantity = data.quantity;
        std::string order_id = data.order_id;
        std::string new_price = data.new_price;
        std::string new_quantity = data.new_total_quantity;
        std::string error;

        bool submitted = false;
        int selected_side = side == "SELL" ? 1 : 0;
        int selected_field = 0;

        auto screen = ScreenInteractive::Fullscreen();
        auto style = input_style();

        // BUY / SELL: Left and Right change the selector index.
        auto buy = Button(" BUY ", [&]
                          { selected_side = 0; });
        auto sell = Button(" SELL ", [&]
                           { selected_side = 1; });

        auto side_buttons = Container::Horizontal(
            {buy, sell},
            &selected_side);

        auto side_selector = Renderer(side_buttons, [&]
                                      {
            Element buy_view = text(" BUY ") | border;
            Element sell_view = text(" SELL ") | border;

            if (selected_side == 0)
                buy_view = text(" BUY ") | bold | color(Color::Green)
                           | border | color(Color::Green);
            else
                sell_view = text(" SELL ") | bold | color(Color::Green)
                            | border | color(Color::Green);

            return hbox({buy_view, text("  "), sell_view}); });

        // Input fields.
        auto price_input = Input(&price, "Enter limit price", style);
        auto quantity_input = Input(&quantity, "Enter quantity", style);
        auto order_id_input = Input(&order_id, "Enter order ID", style);
        auto new_price_input = Input(&new_price, "Enter new price", style);
        auto new_quantity_input = Input(
            &new_quantity, "Enter new total quantity", style);

        // Submit and Back.
        auto submit = Button(" SUBMIT ", [&]
                             {
            bool invalid =
                (action == MainMenuAction::PlaceLimitOrder &&
                 (price.empty() || quantity.empty())) ||
                (action == MainMenuAction::PlaceMarketOrder &&
                 quantity.empty()) ||
                (action == MainMenuAction::ModifyOrder &&
                 (order_id.empty() || new_price.empty() ||
                  new_quantity.empty())) ||
                (action == MainMenuAction::CancelOrder &&
                 order_id.empty());

            if (invalid)
            {
                error = "Please complete all required fields.";
                return;
            }

            submitted = true;
            screen.Exit(); });

        auto back = Button(" BACK ", [&]
                           { screen.Exit(); });

        // Build fields in navigation order.
        Components fields;
        std::vector<std::string> titles;

        if (action == MainMenuAction::PlaceLimitOrder ||
            action == MainMenuAction::PlaceMarketOrder)
        {
            fields.push_back(side_selector);
            titles.push_back("Order side");

            if (action == MainMenuAction::PlaceLimitOrder)
            {
                fields.push_back(price_input);
                titles.push_back("Limit price");
            }

            fields.push_back(quantity_input);
            titles.push_back("Quantity");
        }
        else
        {
            fields.push_back(order_id_input);
            titles.push_back("Order ID");

            if (action == MainMenuAction::ModifyOrder)
            {
                fields.push_back(new_price_input);
                titles.push_back("New price");

                fields.push_back(new_quantity_input);
                titles.push_back("New total quantity");
            }
        }

        fields.push_back(submit);
        fields.push_back(back);

        // The selector index lets Tab navigation wrap cyclically.
        auto form = Container::Vertical(fields, &selected_field);

        const std::string title =
            action == MainMenuAction::PlaceLimitOrder ? "PLACE LIMIT ORDER" : action == MainMenuAction::PlaceMarketOrder ? "PLACE MARKET ORDER"
                                                                          : action == MainMenuAction::ModifyOrder        ? "MODIFY EXISTING ORDER"
                                                                                                                         : "CANCEL EXISTING ORDER";

        auto renderer = Renderer(form, [&]
                                 {
            Elements rows = {
                header(),
                text(title) | bold,
                separator()
            };

            for (std::size_t i = 0; i < titles.size(); ++i)
            {
                rows.push_back(vbox({
                    text(titles[i]) | bold,
                    fields[i]->Render()
                }));
            }

            rows.push_back(text(error) | color(Color::Red));
            rows.push_back(hbox({
                submit->Render(),
                text("   "),
                back->Render()
            }));

            rows.push_back(filler());
            rows.push_back(separator());
            rows.push_back(
                text("TAB / SHIFT+TAB  Navigate     LEFT/RIGHT  Side     ENTER  Select     ESC  Back") | dim
            );

            return vbox(rows) | border | size(WIDTH, EQUAL, 76); });

        auto component = CatchEvent(renderer, [&](Event event)
                                    {
            if (event == Event::Escape)
            {
                screen.Exit();
                return true;
            }

            if (event == Event::Tab)
            {
                selected_field =
                    (selected_field + 1) % static_cast<int>(fields.size());
                return true;
            }

            if (event == Event::TabReverse)
            {
                selected_field =
                    (selected_field - 1 + static_cast<int>(fields.size())) %
                    static_cast<int>(fields.size());
                return true;
            }

            return false; });

        screen.Loop(component);

        if (!submitted)
            return false;

        data.side = selected_side == 0 ? "BUY" : "SELL";
        data.price = price;
        data.quantity = quantity;
        data.order_id = order_id;
        data.new_price = new_price;
        data.new_total_quantity = new_quantity;

        return true;
    }

    void show_messages(
        const std::string &title,
        const std::vector<std::string> &messages)
    {
        using namespace ftxui;

        auto screen = ScreenInteractive::Fullscreen();
        auto back = Button(" BACK TO MENU ", screen.ExitLoopClosure());

        auto renderer = Renderer(back, [&]
                                 {
            Elements rows = {
                header(),
                text(title) | bold,
                separator()
            };

            if (messages.empty())
            {
                rows.push_back(
                    text(title == "NOTIFICATIONS"
                             ? "No notifications received yet."
                             : "No operation information available.") | dim
                );
            }

            for (const auto &message : messages)
            {
                Color status_color = Color::White;
                std::string status = "UPDATE";

                if (message.find("[ORDER ACCEPTED]") != std::string::npos)
                {
                    status = "ACCEPTED";
                    status_color = Color::RGB(0, 200, 0);
                }
                else if (message.find("[ORDER REJECTED]") != std::string::npos ||
                         message.find("[SERVER ERROR]") != std::string::npos ||
                         message.find("[OPERATION FAILED]") != std::string::npos)
                {
                    status = "REJECTED / ERROR";
                    status_color = Color::RGB(255, 60, 60);
                }
                else if (message.find("[ORDER PARTIALLY FILLED]") != std::string::npos)
                {
                    status = "PARTIAL FILL";
                    status_color = Color::RGB(255, 200, 0);
                }
                else if (message.find("[ORDER FILLED]") != std::string::npos ||
                         message.find("[TRADE EXECUTED]") != std::string::npos)
                {
                    status = "EXECUTED";
                    status_color = Color::RGB(0, 255, 80);
                }
                else if (message.find("[ORDER CANCELLED]") != std::string::npos)
                {
                    status = "CANCELLED";
                    status_color = Color::RGB(255, 60, 60);
                }
                else if (message.find("[ORDER MODIFIED]") != std::string::npos)
                {
                    status = "MODIFIED";
                    status_color = Color::RGB(0, 200, 255);
                }

                rows.push_back(vbox({
                    text(status) | bold | color(status_color),
                    separator(),
                    vbox(split_message_lines(message))
                }) | border);
            }

            rows.push_back(filler());
            rows.push_back(separator());
            rows.push_back(back->Render());

            return vbox(rows) | border | size(WIDTH, EQUAL, 76); });

        auto component = CatchEvent(renderer, [&](Event event)
                                    {
            if (event == Event::Escape || event == Event::Return)
            {
                screen.Exit();
                return true;
            }

            return false; });

        screen.Loop(component);
    }

    void show_session_information(
        std::uint64_t client_id,
        std::uint64_t next_order_id,
        std::uint64_t next_request_id)
    {
        show_messages("SESSION INFORMATION", {"Client ID: " + std::to_string(client_id),
                                              "Next Order ID: " + std::to_string(next_order_id),
                                              "Next Request ID: " + std::to_string(next_request_id)});
    }
}
