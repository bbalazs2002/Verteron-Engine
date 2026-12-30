#pragma once

// The Details panel's section for the curve or surface an entity shows (docs/CurvesAndSurfaces.md 6):
// the asset's kind, degree, closure, sampling, interpolation, the selected control point, the operations
// (degree elevation and reduction, split, knot insertion, point insertion and deletion) and the knots.
// Every change is one undo step (drags merge).

#include "core/EditorContext.h"

namespace vt::editor {

class GeometryDetails {
public:
    void Draw(EditorContext& context, Entity entity);

private:
    void DrawCurve(EditorContext& context, Entity entity, u32 curve);
    void DrawSurface(EditorContext& context, u32 surface);
    // Applies `data` as an undoable edit of the curve (or reports `error` in the status bar).
    void CommitCurve(EditorContext& context, u32 curve, bool ok, CurveData data, const std::string& error,
                     const char* name, bool continuous = false);
    void CommitSurface(EditorContext& context, u32 surface, bool ok, SurfaceData data, const std::string& error,
                       const char* name, bool continuous = false);

    f32 m_parameter = 0.5f; // the t of split and knot insertion
    int m_polygonMethod = static_cast<int>(Parametrization::ChordLength); // knots from the control polygon
    int m_resampleCount = 0;                                               // resample by arc length (0: point count)
};

} // namespace vt::editor
