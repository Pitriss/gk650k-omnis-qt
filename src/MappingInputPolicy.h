#pragma once

#include <QString>

namespace mapping_input_policy {
// KDE/Wayland can consume PrintScreen as a global screenshot shortcut before
// the application receives any key event. Never request a physical press.
// Its RGB slot remains assignable by clicking the key on the visual model.
inline bool needsVisualAssignment(const QString &keyId)
{
    return keyId == QStringLiteral("print_screen");
}
} // namespace mapping_input_policy
