#include "InkDesign.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtGui/QColor>
#include <QtQml/QQmlEngine>
#include <algorithm>
#include <cmath>

namespace {

// Relative luminance as WCAG 2 defines it.
double luminance(const QColor &colour) {
    const auto linear = [](double value) {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(colour.redF()) + 0.7152 * linear(colour.greenF()) + 0.0722 * linear(colour.blueF());
}

double contrast(const QColor &one, const QColor &other) {
    const auto [dark, light] = std::minmax({luminance(one), luminance(other)});
    return (light + 0.05) / (dark + 0.05);
}

void diffPair(QObject *tokens) {
    const auto colour = [tokens](const char *name) { return tokens->property(name).value<QColor>(); };
    const QColor paper = colour("paper"), ink = colour("ink"), removed = colour("removed"), added = colour("added");
    check(removed.red() > removed.green() && added.green() > added.red(), "removed text is red and added text green");
    for (const char *name : {"removed", "added"})
        check(contrast(colour(name), paper) >= 4.5,
              QString("%1 text reads on paper, at %2").arg(name).arg(contrast(colour(name), paper)));
    check(contrast(removed, added) >= 1.5 && contrast(removed, ink) >= 1.5 && contrast(added, ink) >= 1.5,
          "without hue the pair still differs from ink and from each other");
    tokens->setProperty("monochrome", true);
    check(colour("removed") == colour("ink3") && colour("added") == ink, "a monochrome panel gets a grey and ink");
    tokens->setProperty("monochrome", false);
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    QQmlEngine engine;
    auto *tokens = engine.singletonInstance<QObject *>("Ink.Design", "Tokens");
    if (!tokens) qFatal("There are no tokens");
    diffPair(tokens);
    return failures ? 1 : 0;
}
