
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <string>
#include <vector>

using namespace ftxui;

int main()
{
    std::vector<std::string> menu_entries = {
        "Place Limit Order",
        "Place Market Order",
        "Modify Existing Order",
        "Cancel Existing Order",
        "View Notifications",
        "View Session Information",
        "Disconnect"};

    int selected = 0;

    auto menu = Menu(&menu_entries, &selected);

    auto renderer = Renderer(menu, [&]
                             { return vbox({text("MINI ELECTRONIC TRADING EXCHANGE") | bold | center,
                                            text("TRADING TERMINAL") | center,
                                            separator(),
                                            text("CONNECTION: CONNECTED") | color(Color::Green),
                                            text("CLIENT ID: 1"),
                                            separator(),
                                            text("TRADING OPERATIONS") | bold,
                                            menu->Render(),
                                            separator(),
                                            text("UP/DOWN: Navigate    ENTER: Select    Q: Quit")}) |
                                      border | size(WIDTH, EQUAL, 65); });

    auto screen = ScreenInteractive::Fullscreen();

    renderer |= CatchEvent([&](Event event)
                           {
        if (event == Event::Character('q') ||
            event == Event::Character('Q')) {
            screen.Exit();
            return true;
        }

        return false; });

    screen.Loop(renderer);

    return 0;
}
