#pragma once

#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <string>
#include <vector>

namespace osteocore {

struct SegmentSurfaceIntersection {
    gp_Pnt point;
    double segmentParameter; // Normalized position from origin (0) to endpoint (1).
};

struct MeshAnalysisResult {
    gp_Pnt minimumBounds;
    gp_Pnt maximumBounds;
    double surfaceArea = 0.0;
    double minimumTriangleArea = 0.0;
    double maximumTriangleArea = 0.0;
    double averageTriangleArea = 0.0;
    double minimumEdgeLength = 0.0;
    double maximumEdgeLength = 0.0;
    std::size_t faceCount = 0;
    std::size_t triangleCount = 0;
    std::size_t uniqueNodeCount = 0;
    std::size_t degenerateTriangleCount = 0;
    std::size_t openEdgeCount = 0;
    std::size_t nonManifoldEdgeCount = 0;
    std::size_t untriangulatedFaceCount = 0;
    bool boundsValid = false;
};

TopoDS_Shape loadStlSurface(const std::string& path);
MeshAnalysisResult analyzeStlMesh(const TopoDS_Shape& surface);
TopoDS_Edge createVectorEdge(const gp_Pnt& origin, const gp_Pnt& endpoint);
std::vector<SegmentSurfaceIntersection> intersectSegmentWithSurface(
    const TopoDS_Shape& surface,
    const gp_Pnt& origin,
    const gp_Pnt& endpoint);
TopoDS_Shape extractSurfacePatch(const TopoDS_Shape& surface, const gp_Pnt& center, double radius);
void exportStepSurface(const TopoDS_Shape& shape, const std::string& path);

} // namespace osteocore
