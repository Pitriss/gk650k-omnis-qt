#pragma once

namespace tray_policy {

// An inaccessible or disabled tray must never trap an otherwise closed app.
constexpr bool hideOnClose(bool showIcon, bool minimizeOnClose,
                           bool trayAvailable, bool iconVisible,
                           bool explicitQuit)
{
    return showIcon && minimizeOnClose && trayAvailable &&
           iconVisible && !explicitQuit;
}

} // namespace tray_policy
