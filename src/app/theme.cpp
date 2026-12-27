#include "app/theme.h"

#include <algorithm>
#include <cmath>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

struct Palette {
  const char* name;
  const char* ground;
  const char* panel;
  const char* raised;
  const char* line;
  const char* text;
  const char* soft;
  const char* block;
  const char* onProject;
  const char* projects[8];
  const char* terminal[16];
};

constexpr Palette kDark = {
    "Hord Dark", "#1f1f28", "#16161d", "#2a2a37", "#54546d", "#f2ecd0", "#c8c093", "#2d3348", "#16161d",
    {"#5fc9d8", "#ff9e64", "#a6d06a", "#b8a0e0", "#ff8fa3", "#e6c384", "#8fb4f0", "#d0d0d8"},
    {"#16161d", "#ff6b76", "#98bb6c", "#ffb454", "#8fb4f0", "#b8a0e0", "#7fd0c0", "#dcd7ba",
     "#8a8a99", "#ff8f98", "#b2d684", "#ffc987", "#abc8f8", "#cdb9ee", "#9ee0d2", "#f2ecd0"}};

constexpr Palette kLight = {
    "Hord Light", "#fbf8e6", "#ebe5c4", "#fffdf2", "#8a8468", "#23232f", "#4b4b5c", "#dde4f2", "#ffffff",
    {"#00707f", "#a84600", "#466f0c", "#5b3a94", "#a8143f", "#7a5300", "#1f4f9c", "#4b4b5c"},
    {"#23232f", "#a8142a", "#3f6318", "#8a4b00", "#1f4f9c", "#5b3a94", "#00646a", "#5a5a68",
     "#4b4b5c", "#b81830", "#466f0c", "#8f5000", "#285db3", "#6a45a8", "#00707f", "#23232f"}};

GhosttyColorRgb rgb(const QColor& colour) {
  return {static_cast<uint8_t>(colour.red()), static_cast<uint8_t>(colour.green()), static_cast<uint8_t>(colour.blue())};
}

double luminance(const QColor& colour) {
  const auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
  return 0.2126 * linear(colour.redF()) + 0.7152 * linear(colour.greenF()) + 0.0722 * linear(colour.blueF());
}

QColor mix(const QColor& from, const QColor& to, double part) {
  const auto blend = [part](int a, int b) { return int(std::lround(a + (b - a) * part)); };
  return {blend(from.red(), to.red()), blend(from.green(), to.green()), blend(from.blue(), to.blue())};
}

// Moves a colour away from the ground until it can be read there.
QColor legible(const QColor& colour, const QColor& ground, double least) {
  const QColor end = luminance(ground) < 0.18 ? Qt::white : Qt::black;
  QColor result = colour;
  for (int step = 1; step <= 20 && Theme::contrast(result, ground) < least; ++step) result = mix(colour, end, step / 20.0);
  return result;
}

Theme own(const Palette& p, bool dark) {
  Theme theme;
  theme.name = p.name;
  theme.terminal.dark = dark;
  theme.terminal.background = rgb(QColor(p.ground));
  theme.terminal.foreground = theme.terminal.cursor = rgb(QColor(p.text));
  for (size_t i = 0; i < 16; ++i) theme.terminal.palette[i] = rgb(QColor(p.terminal[i]));
  theme.window = {{"ground", p.ground}, {"panel", p.panel}, {"raised", p.raised}, {"line", p.line},
                  {"text", p.text},     {"soft", p.soft},   {"block", p.block},   {"onProject", p.onProject}};
  for (const char* colour : p.projects) theme.projects.append(QString(colour));
  return theme;
}

// A borrowed theme only has terminal colours: background, text, cursor and the
// sixteen that programs use. The window's are worked out from those.
Theme borrowed(const QString& name, const QStringList& colours) {
  const auto colour = [&](qsizetype i) { return QColor('#' + colours.value(i)); };
  const QColor ground = colour(0), text = colour(1);
  const bool dark = luminance(ground) < 0.18;

  Theme theme;
  theme.name = name;
  theme.terminal.dark = dark;
  theme.terminal.background = rgb(ground);
  theme.terminal.foreground = rgb(text);
  theme.terminal.cursor = rgb(colour(2));
  for (int i = 0; i < 16; ++i) theme.terminal.palette[static_cast<size_t>(i)] = rgb(colour(3 + i));

  // On a ground in the middle of the scale even white or black is hard to read,
  // so the window's own parts move away from it.
  const QColor strongest = dark ? Qt::white : Qt::black;
  // Black cannot be made any darker.
  const QColor panel = legible(dark && luminance(ground) > 0.004 ? mix(ground, Qt::black, 0.3) : mix(ground, text, 0.1), strongest, 7);
  const QColor raised = legible(dark ? mix(ground, text, 0.08) : mix(ground, Qt::white, 0.6), strongest, 7);
  // Text that reads well here reads well on all three.
  const auto harder = [&](const QColor& a, const QColor& b) { return Theme::contrast(strongest, a) < Theme::contrast(strongest, b); };
  const QColor hardest = std::min({ground, panel, raised}, harder);
  theme.window = {{"ground", ground},
                  {"panel", panel},
                  {"raised", raised},
                  {"line", mix(ground, text, dark ? 0.32 : 0.5)},
                  {"text", legible(text, hardest, 7)},
                  {"soft", legible(mix(text, ground, 0.25), hardest, 4.5)},
                  {"block", mix(ground, colour(3 + 4), 0.2)},
                  {"onProject", (dark ? kDark : kLight).onProject}};
  for (const char* project : (dark ? kDark : kLight).projects) theme.projects.append(legible(QColor(project), hardest, 4.5));
  return theme;
}

}  // namespace

double Theme::contrast(const QColor& a, const QColor& b) {
  const double first = luminance(a), second = luminance(b);
  return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

const QList<Theme>& Theme::all() {
  static const QList<Theme> list = [] {
    QList<Theme> result = {own(kDark, true), own(kLight, false)};
    QFile file(":/themes.json");
    if (!file.open(QIODevice::ReadOnly)) return result;
    const auto themes = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = themes.begin(); it != themes.end(); ++it) result.append(borrowed(it.key(), it.value().toString().split(' ')));
    std::sort(result.begin() + 2, result.end(), [](const Theme& a, const Theme& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return result;
  }();
  return list;
}

const Theme* Theme::find(const QString& name) {
  const auto found = std::find_if(all().begin(), all().end(), [&](const Theme& theme) { return theme.name == name; });
  return found == all().end() ? nullptr : &*found;
}
