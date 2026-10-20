#pragma once

#include <QByteArray>

namespace gitease::test {

/// A made-up URP Shader Graph ("Ocean Surface") written the way Unity 2022 writes one: colour,
/// speed and texture properties, waves in a group, a fresnel blend into Base Color and a sticky
/// note. `changed` is the next version of it: a Saturate node put in before Base Color, an unused
/// Float node gone, the Multiply moved, the fresnel's power, the smoothness, the wave speed and the
/// note's text changed. For the pictures of the Shader Graph viewer.
QByteArray demoShaderGraph(bool changed);

/// A small graph the way Shader Graph before 10 (Unity 2019) wrote it: a colour property into a
/// Multiply into the Albedo of a PBR master node, in a group, a sticky note, and a wire from a
/// node that is not there. `multiplyB` is the Multiply's own B value, `twoSided` the master node's
/// setting.
QByteArray legacyShaderGraph(double multiplyB = 2.0, bool twoSided = false);

} // namespace gitease::test
