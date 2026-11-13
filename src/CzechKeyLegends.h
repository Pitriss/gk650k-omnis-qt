#pragma once

#include <QString>

// Czech ANSI keycap legends are a presentation choice. IDs (and therefore
// learned native scan codes and physical RGB mapping) always describe the
// same physical key positions, independently of the selected variant.
enum class CzechKeyLegendLayout { Qwertz, Qwerty };

inline QString czechKeyLegend(const QString &id, const QString &ansiLegend,
                              CzechKeyLegendLayout layout)
{
    if (id == QStringLiteral("y"))
        return layout == CzechKeyLegendLayout::Qwertz ? QStringLiteral("Z") : QStringLiteral("Y");
    if (id == QStringLiteral("z"))
        return layout == CzechKeyLegendLayout::Qwertz ? QStringLiteral("Y") : QStringLiteral("Z");

    // Czech XKB base/QWERTY primary symbols. Only visible legends change,
    // never the actual desktop keyboard layout or key identities.
    if (id == QStringLiteral("grave"))         return QStringLiteral(";");
    if (id == QStringLiteral("digit1"))        return QStringLiteral("+");
    if (id == QStringLiteral("digit2"))        return QStringLiteral("ě");
    if (id == QStringLiteral("digit3"))        return QStringLiteral("š");
    if (id == QStringLiteral("digit4"))        return QStringLiteral("č");
    if (id == QStringLiteral("digit5"))        return QStringLiteral("ř");
    if (id == QStringLiteral("digit6"))        return QStringLiteral("ž");
    if (id == QStringLiteral("digit7"))        return QStringLiteral("ý");
    if (id == QStringLiteral("digit8"))        return QStringLiteral("á");
    if (id == QStringLiteral("digit9"))        return QStringLiteral("í");
    if (id == QStringLiteral("digit0"))        return QStringLiteral("é");
    if (id == QStringLiteral("minus"))         return QStringLiteral("=");
    if (id == QStringLiteral("equals"))        return QStringLiteral("´");
    if (id == QStringLiteral("bracket_left"))  return QStringLiteral("ú");
    if (id == QStringLiteral("bracket_right")) return QStringLiteral(")");
    if (id == QStringLiteral("backslash"))     return QStringLiteral("¨");
    if (id == QStringLiteral("semicolon"))     return QStringLiteral("ů");
    if (id == QStringLiteral("apostrophe"))    return QStringLiteral("§");
    if (id == QStringLiteral("slash"))         return QStringLiteral("-");
    if (id == QStringLiteral("num_decimal"))   return QStringLiteral(",");
    if (id == QStringLiteral("print_screen"))  return QStringLiteral("PrtSc");
    return ansiLegend;
}
