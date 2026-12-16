#include "MainWindow.h"
#include "KeyboardReader.h"

#include <QApplication>
#include <QCoreApplication>

#include <iostream>
#include <string>

int main(int argc, char *argv[])
{
    // Headless hardware diagnostic: no GUI, no Qt display server required.
    if (argc == 2 && std::string(argv[1]) == "--probe") {
        const KeyboardSnapshot snapshot = readKeyboardSnapshot();
        std::cout << "Device: " << snapshot.devicePath << '\n'
                  << "Status: " << snapshot.message << '\n';
        if (!snapshot.ok) return 1;
        std::cout << "EVision V2: map_size=" << snapshot.mapSize
                  << " macro_capacity=" << snapshot.macroCapacity << " B\n"
                  << "Profile: " << snapshot.profile << '\n'
                  << "Mode: " << snapshot.mode << '\n'
                  << "Brightness: " << snapshot.brightness << '\n'
                  << "Speed: " << snapshot.speed << '\n'
                  << "Direction: " << snapshot.direction << '\n'
                  << "Random colors: " << (snapshot.randomColor ? "yes" : "no") << '\n'
                  << "Mode color: " << snapshot.modeColor << '\n'
                  << "Custom bank: " << snapshot.customBank << '\n';
        return 0;
    }
    // Headless constructor smoke test: catch early widget/signal crashes in CI.
    // It does not show the window or enter the event loop.
    const bool smokeGuiStartup = argc == 2 && std::string(argv[1]) == "--smoke-test-gui";
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Pitriss"));
    QCoreApplication::setApplicationName(QStringLiteral("gk650k-omnis-qt"));
    MainWindow window;
    if (smokeGuiStartup) return 0;
    window.show();
    return app.exec();
}
