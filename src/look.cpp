// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "look.h"

#include <cmath>

#include <QFontDatabase>
#include <QGuiApplication>

namespace {

struct Colours {
    QRgb background, surface, text, muted, accent, link, comment, string, number, keyword, type, function;
};

const QHash<QString, Colours> &palettes() {
    static const QHash<QString, Colours> all{
        {"dracula", {0x282A36, 0x44475A, 0xF8F8F2, 0x6272A4, 0xBD93F9, 0x8BE9FD, 0x6272A4, 0xF1FA8C, 0xBD93F9, 0xFF79C6, 0x8BE9FD, 0x50FA7B}},
        {"latte", {0xEFF1F5, 0xCCD0DA, 0x4C4F69, 0x6C6F85, 0x8839EF, 0x1E66F5, 0x8C8FA1, 0x40A02B, 0xFE640B, 0x8839EF, 0xDF8E1D, 0x1E66F5}},
        {"frappe", {0x303446, 0x414559, 0xC6D0F5, 0xA5ADCE, 0xCA9EE6, 0x8CAAEE, 0x838BA7, 0xA6D189, 0xEF9F76, 0xCA9EE6, 0xE5C890, 0x8CAAEE}},
        {"macchiato", {0x24273A, 0x363A4F, 0xCAD3F5, 0xA5ADCB, 0xC6A0F6, 0x8AADF4, 0x8087A2, 0xA6DA95, 0xF5A97F, 0xC6A0F6, 0xEED49F, 0x8AADF4}},
        {"mocha", {0x1E1E2E, 0x313244, 0xCDD6F4, 0xA6ADC8, 0xCBA6F7, 0x89B4FA, 0x7F849C, 0xA6E3A1, 0xFAB387, 0xCBA6F7, 0xF9E2AF, 0x89B4FA}},
        {"light", {0xFFFFFF, 0xECECEE, 0x1F1F22, 0x6B6B72, 0x2F6FDE, 0x2F6FDE, 0x7A7A82, 0x3A7D1F, 0xB35900, 0xA626A4, 0x8A5A00, 0x1F5FBF}},
        {"dark", {0x1C1C1F, 0x2E2E33, 0xEAEAEC, 0x9A9AA2, 0x5C9DFF, 0x5C9DFF, 0x85858E, 0x9BD07C, 0xE5A36B, 0xD78BE0, 0xE3C878, 0x7DB4FF}}};
    return all;
}

QColor mix(const QColor &a, const QColor &b, double share) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * share), float(a.greenF() + (b.greenF() - a.greenF()) * share),
                            float(a.blueF() + (b.blueF() - a.blueF()) * share));
}

} // namespace

Look::Look(const Theme *theme, const Settings *settings, QObject *parent) : QQmlPropertyMap(this, parent), m_theme(theme), m_settings(settings) {
    refresh();
    connect(theme, &Theme::changed, this, &Look::refresh);
    connect(settings, &Settings::edited, this, [this](const QString &key) {
        static const QStringList mine{"colorTheme", "panelTint", "opaque", "fontFamily", "monoFamily", "fontSize"};
        if (mine.contains(key)) refresh();
    });
}

void Look::refresh() {
    QVariantHash values;
    const auto chosen = palettes().constFind(m_settings->value("colorTheme").toString());
    QColor background, text, accent;
    if (chosen != palettes().cend()) {
        background = QColor::fromRgb(chosen->background);
        text = QColor::fromRgb(chosen->text);
        accent = QColor::fromRgb(chosen->accent);
        values = {{"surface", QColor::fromRgb(chosen->surface)}, {"muted", QColor::fromRgb(chosen->muted)}, {"link", QColor::fromRgb(chosen->link)},
                  {"comment", QColor::fromRgb(chosen->comment)}, {"string", QColor::fromRgb(chosen->string)}, {"number", QColor::fromRgb(chosen->number)},
                  {"keyword", QColor::fromRgb(chosen->keyword)}, {"type", QColor::fromRgb(chosen->type)}, {"function", QColor::fromRgb(chosen->function)}};
    } else {
        background = m_theme->background();
        text = m_theme->foreground();
        accent = m_theme->accent();
        const QVariantMap colours = m_theme->colors();
        auto pick = [&](const QString &name, const QColor &fallback) { return colours.contains(name) ? colours.value(name).value<QColor>() : fallback; };
        values = {{"surface", mix(background, text, 0.12)}, {"muted", mix(background, text, 0.62)}, {"link", pick("blue", accent)}, {"comment", mix(background, text, 0.55)},
                  {"string", pick("green", accent)}, {"number", pick("orange", pick("yellow", accent))}, {"keyword", pick("magenta", accent)},
                  {"type", pick("yellow", accent)}, {"function", pick("blue", accent)}};
    }
    static const QHash<QString, QRgb> tints{{"graphite", 0x6E6E73}, {"slate", 0x5B7083}, {"sand", 0xB59A6D}, {"sage", 0x7A9A7E}, {"rose", 0xB5727F}};
    if (const auto tint = tints.constFind(m_settings->value("panelTint").toString()); tint != tints.cend()) background = mix(background, QColor::fromRgb(*tint), 0.18);
    const bool light = background.lightnessF() > 0.5;
    QColor panel = background;
    if (!m_settings->value("opaque").toBool()) panel.setAlphaF(0.88f);
    const auto linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    const float luminance = 0.2126f * linear(accent.redF()) + 0.7152f * linear(accent.greenF()) + 0.0722f * linear(accent.blueF());
    const QColor onAccent = luminance > 0.179f ? QColor(0x1a, 0x1a, 0x1a) : QColor(Qt::white);
    const QString family = m_settings->value("fontFamily").toString(), mono = m_settings->value("monoFamily").toString();
    values.insert({{"background", background}, {"panel", panel}, {"text", text}, {"accent", accent}, {"onAccent", onAccent}, {"light", light}, {"radius", m_theme->radius()},
                   {"small", std::min(4, m_theme->radius())}, {"wrong", QColor(0xE5, 0x48, 0x4D)}, {"danger", light ? QColor(0xC6, 0x2F, 0x35) : QColor(0xFF, 0x7B, 0x7F)},
                   {"added", QColor(0x3F, 0xA3, 0x5C)}, {"highlight", mix(background, QColor(0xF2, 0xC9, 0x1D), light ? 0.55 : 0.38)}, {"hover", mix(background, text, 0.07)},
                   {"line", mix(background, text, 0.16)}, {"selected", mix(background, accent, 0.26)}, {"size", m_settings->value("fontSize")},
                   {"family", family.isEmpty() ? QGuiApplication::font().family() : family}, {"mono", mono.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family() : mono}});
    insert(values);
    QVariantMap editor;
    for (const char *key : {"size", "family", "mono", "muted", "accent", "link", "surface", "highlight", "keyword", "string", "comment", "number", "type", "function", "wrong"}) editor.insert(key, value(key));
    insert("editor", editor);
    insert("drawing", QVariantMap{{"font", value("family")}, {"size", value("size")}, {"dark", !light}, {"background", background.name()}, {"surface", value("surface").value<QColor>().name()},
                                  {"text", text.name()}, {"accent", accent.name()}, {"muted", value("muted").value<QColor>().name()}});
    insert("paper", QVariantMap{{"font", value("family")}, {"size", 15}, {"dark", false}, {"background", "#ffffff"}, {"surface", "#f0f0f3"}, {"text", "#1f1f1f"}, {"accent", "#5b6b8c"}, {"muted", "#666666"}});
}
