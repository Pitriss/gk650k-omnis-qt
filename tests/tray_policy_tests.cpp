#include "TrayPolicy.h"

#include <cassert>

int main()
{
    assert(!tray_policy::hideOnClose(false, false, true, false, false));
    assert(!tray_policy::hideOnClose(false, true, true, false, false));
    assert(!tray_policy::hideOnClose(true, false, true, true, false));
    assert(!tray_policy::hideOnClose(true, true, false, true, false));
    assert(!tray_policy::hideOnClose(true, true, true, false, false));
    assert(tray_policy::hideOnClose(true, true, true, true, false));
    assert(!tray_policy::hideOnClose(true, true, true, true, true));
    return 0;
}
