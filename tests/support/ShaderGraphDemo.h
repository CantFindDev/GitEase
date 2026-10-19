#pragma once

#include <QByteArray>

namespace gitease::test {

/// A made-up URP Shader Graph ("Ocean Surface") written the way Unity 2022 writes one: colour,
/// speed and texture properties, waves in a group, a fresnel blend into Base Color and a sticky
/// note. `changed` is the next version of it: a Saturate node put in before Base Color, an unused
/// Float node gone, the Multiply moved, the fresnel's power, the smoothness, the wave speed and the
/// note's text changed. For the pictures of the Shader Graph viewer.
QByteArray demoShaderGraph(bool changed);

} // namespace gitease::test
