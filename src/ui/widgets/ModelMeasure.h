#pragma once

#include <QString>
#include <QVector3D>

namespace gitease::ui {

// What GitEase says about a 3D model beside the picture of it: how big it is and what it is made of.
struct ModelFacts {
    bool ok = false;      // the file could be read and has something in it to draw
    QVector3D minimum;    // the box around the whole model, in the file's own units
    QVector3D maximum;
    qint64 vertices = 0;  // corners, across every part of the model
    qint64 triangles = 0; // faces, after the importer split every polygon into triangles
    qint64 parts = 0;     // separately drawn pieces (each mesh part with its own material)
};

// Reads `file` through the same importer the 3D viewer uses, so the numbers match what is on
// screen: every part placed where the file puts it, not where its mesh happens to sit. Slow for a
// big model. Never call it beside the viewer's own import: see ModelCompareView. Needed because Qt 6.8's RuntimeLoader reports empty
// bounds for everything it loads, which would leave the camera no way to frame the model.
ModelFacts measureModel(const QString &file);

} // namespace gitease::ui
