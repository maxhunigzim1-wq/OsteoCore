#include "GeometryPipeline.h"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Interface_Static.hxx>
#include <Precision.hxx>
#include <STEPControl_StepModelType.hxx>
#include <STEPControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <StlAPI_Reader.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Dir.hxx>
#include <gp_Lin.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace osteocore {
namespace {

struct QuantizedPoint {
    std::int64_t x;
    std::int64_t y;
    std::int64_t z;

    bool operator==(const QuantizedPoint& other) const
    {
        return x == other.x && y == other.y && z == other.z;
    }
};

struct QuantizedPointHash {
    std::size_t operator()(const QuantizedPoint& point) const
    {
        std::size_t seed = 0;
        const auto hashPart = [&seed](std::size_t value) {
            seed ^= value + 0x9e3779b9u + (seed << 6) + (seed >> 2);
        };
        hashPart(static_cast<std::size_t>(point.x));
        hashPart(static_cast<std::size_t>(point.y));
        hashPart(static_cast<std::size_t>(point.z));
        return seed;
    }
};

QuantizedPoint quantizePoint(const gp_Pnt& point)
{
    const double tolerance = std::max(Precision::Confusion(), 1e-9);
    const double scaleLimit = static_cast<double>(std::numeric_limits<std::int64_t>::max()) * tolerance;
    const auto quantize = [tolerance, scaleLimit](double value) -> std::int64_t {
        if (!std::isfinite(value) || std::fabs(value) > scaleLimit) {
            return 0;
        }
        const double scaled = value / tolerance;
        return static_cast<std::int64_t>(std::llround(std::clamp(
            scaled,
            -static_cast<double>(std::numeric_limits<std::int64_t>::max()),
            static_cast<double>(std::numeric_limits<std::int64_t>::max()))));
    };
    return {quantize(point.X()), quantize(point.Y()), quantize(point.Z())};
}

bool isFinitePoint(const gp_Pnt& point)
{
    return std::isfinite(point.X()) && std::isfinite(point.Y()) && std::isfinite(point.Z());
}

double pointSegmentDistanceSquared(const gp_Pnt& point, const gp_Pnt& start, const gp_Pnt& end)
{
    const gp_Vec segment(start, end);
    const double lengthSquared = segment.SquareMagnitude();
    if (lengthSquared <= Precision::Confusion() * Precision::Confusion()) {
        return point.SquareDistance(start);
    }

    const double parameter = std::clamp(gp_Vec(start, point).Dot(segment) / lengthSquared, 0.0, 1.0);
    return point.SquareDistance(start.Translated(segment * parameter));
}

double pointTriangleDistanceSquared(
    const gp_Pnt& point,
    const gp_Pnt& first,
    const gp_Pnt& second,
    const gp_Pnt& third)
{
    const gp_Vec edgeAB(first, second);
    const gp_Vec edgeAC(first, third);
    const gp_Vec normal = edgeAB.Crossed(edgeAC);
    const double areaSquared = normal.SquareMagnitude();
    const double edgeBCSquared = gp_Vec(second, third).SquareMagnitude();
    const double maximumEdgeSquared = std::max({
        edgeAB.SquareMagnitude(),
        edgeAC.SquareMagnitude(),
        edgeBCSquared
    });
    const double toleranceSquared = Precision::Confusion() * Precision::Confusion();

    if (areaSquared <= maximumEdgeSquared * toleranceSquared) {
        return std::min({
            pointSegmentDistanceSquared(point, first, second),
            pointSegmentDistanceSquared(point, second, third),
            pointSegmentDistanceSquared(point, third, first)
        });
    }

    const gp_Vec pointOffset(first, point);
    const double planeDistanceNumerator = normal.Dot(pointOffset);
    const gp_Vec projectedOffset = pointOffset - normal * (planeDistanceNumerator / areaSquared);
    const double d00 = edgeAB.Dot(edgeAB);
    const double d01 = edgeAB.Dot(edgeAC);
    const double d11 = edgeAC.Dot(edgeAC);
    const double d20 = projectedOffset.Dot(edgeAB);
    const double d21 = projectedOffset.Dot(edgeAC);
    const double barycentricB = (d11 * d20 - d01 * d21) / areaSquared;
    const double barycentricC = (d00 * d21 - d01 * d20) / areaSquared;
    const double barycentricA = 1.0 - barycentricB - barycentricC;

    if (barycentricA >= 0.0 && barycentricB >= 0.0 && barycentricC >= 0.0) {
        return (planeDistanceNumerator * planeDistanceNumerator) / areaSquared;
    }

    return std::min({
        pointSegmentDistanceSquared(point, first, second),
        pointSegmentDistanceSquared(point, second, third),
        pointSegmentDistanceSquared(point, third, first)
    });
}

} // namespace

TopoDS_Shape loadStlSurface(const std::string& path)
{
    if (path.empty() || !std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("The selected STL file does not exist.");
    }

    TopoDS_Shape shape;
    StlAPI_Reader reader;
    try {
        if (!reader.Read(shape, path.c_str()) || shape.IsNull()) {
            throw std::runtime_error("Open CASCADE could not read usable STL geometry.");
        }
        BRepMesh_IncrementalMesh mesh(shape, 0.1, false, 0.5, false);
        mesh.Perform();
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }
    return shape;
}

struct MeshEdgeKey {
    std::size_t first;
    std::size_t second;

    bool operator==(const MeshEdgeKey& other) const
    {
        return first == other.first && second == other.second;
    }
};

struct MeshEdgeHash {
    std::size_t operator()(const MeshEdgeKey& edge) const
    {
        std::size_t seed = edge.first;
        seed ^= edge.second + 0x9e3779b9u + (seed << 6) + (seed >> 2);
        return seed;
    }
};

MeshAnalysisResult analyzeStlMesh(const TopoDS_Shape& surface)
{
    MeshAnalysisResult result;
    if (surface.IsNull()) {
        throw std::invalid_argument("A surface is required for mesh analysis.");
    }

    std::unordered_map<QuantizedPoint, std::size_t, QuantizedPointHash> nodeIds;
    std::unordered_map<MeshEdgeKey, std::size_t, MeshEdgeHash> edgeIncidence;
    nodeIds.reserve(1024);
    edgeIncidence.reserve(2048);

    result.minimumBounds = gp_Pnt(
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::infinity());
    result.maximumBounds = gp_Pnt(
        -std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity());

    double minimumEdgeLength = std::numeric_limits<double>::infinity();
    double maximumEdgeLength = 0.0;
    double minimumTriangleArea = std::numeric_limits<double>::infinity();
    double maximumTriangleArea = 0.0;

    const auto updateBounds = [&result](const gp_Pnt& point) {
        if (!isFinitePoint(point)) {
            return;
        }
        result.minimumBounds.SetX(std::min(result.minimumBounds.X(), point.X()));
        result.minimumBounds.SetY(std::min(result.minimumBounds.Y(), point.Y()));
        result.minimumBounds.SetZ(std::min(result.minimumBounds.Z(), point.Z()));
        result.maximumBounds.SetX(std::max(result.maximumBounds.X(), point.X()));
        result.maximumBounds.SetY(std::max(result.maximumBounds.Y(), point.Y()));
        result.maximumBounds.SetZ(std::max(result.maximumBounds.Z(), point.Z()));
        result.boundsValid = true;
    };

    const auto nodeId = [&nodeIds](const gp_Pnt& point) {
        const QuantizedPoint key = quantizePoint(point);
        const auto existing = nodeIds.find(key);
        if (existing != nodeIds.end()) {
            return existing->second;
        }
        const std::size_t id = nodeIds.size();
        nodeIds.emplace(key, id);
        return id;
    };

    const auto addEdge = [&edgeIncidence, &minimumEdgeLength, &maximumEdgeLength](
        std::size_t first,
        std::size_t second,
        double length) {
        if (first == second) {
            return;
        }
        if (first > second) {
            std::swap(first, second);
        }
        ++edgeIncidence[{first, second}];
        minimumEdgeLength = std::min(minimumEdgeLength, length);
        maximumEdgeLength = std::max(maximumEdgeLength, length);
    };

    try {
        for (TopExp_Explorer faceExplorer(surface, TopAbs_FACE);
             faceExplorer.More();
             faceExplorer.Next()) {
            ++result.faceCount;
            const TopoDS_Face face = TopoDS::Face(faceExplorer.Current());
            TopLoc_Location location;
            const Handle(Poly_Triangulation) triangulation =
                BRep_Tool::Triangulation(face, location);
            if (triangulation.IsNull() || triangulation->NbTriangles() == 0) {
                ++result.untriangulatedFaceCount;
                continue;
            }

            for (int triangleIndex = 1;
                 triangleIndex <= triangulation->NbTriangles();
                 ++triangleIndex) {
                int firstNode = 0;
                int secondNode = 0;
                int thirdNode = 0;
                triangulation->Triangle(triangleIndex).Get(firstNode, secondNode, thirdNode);

                const gp_Pnt first =
                    triangulation->Node(firstNode).Transformed(location.Transformation());
                const gp_Pnt second =
                    triangulation->Node(secondNode).Transformed(location.Transformation());
                const gp_Pnt third =
                    triangulation->Node(thirdNode).Transformed(location.Transformation());
                if (!isFinitePoint(first) || !isFinitePoint(second) || !isFinitePoint(third)) {
                    ++result.degenerateTriangleCount;
                    continue;
                }

                updateBounds(first);
                updateBounds(second);
                updateBounds(third);

                const std::size_t firstId = nodeId(first);
                const std::size_t secondId = nodeId(second);
                const std::size_t thirdId = nodeId(third);

                const gp_Vec edgeAB(first, second);
                const gp_Vec edgeAC(first, third);
                const gp_Vec normal = edgeAB.Crossed(edgeAC);
                const double areaSquared = normal.SquareMagnitude();
                const double triangleArea = 0.5 * std::sqrt(areaSquared);
                const double edgeBCSquared = gp_Vec(second, third).SquareMagnitude();
                const double maximumEdgeSquared = std::max({
                    edgeAB.SquareMagnitude(),
                    edgeAC.SquareMagnitude(),
                    edgeBCSquared
                });
                const double degeneracyTolerance =
                    Precision::Confusion() * Precision::Confusion();

                ++result.triangleCount;
                result.surfaceArea += triangleArea;
                minimumTriangleArea = std::min(minimumTriangleArea, triangleArea);
                maximumTriangleArea = std::max(maximumTriangleArea, triangleArea);
                if (areaSquared <= maximumEdgeSquared * degeneracyTolerance) {
                    ++result.degenerateTriangleCount;
                }

                addEdge(firstId, secondId, first.Distance(second));
                addEdge(secondId, thirdId, second.Distance(third));
                addEdge(thirdId, firstId, third.Distance(first));
            }
        }
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }

    result.uniqueNodeCount = nodeIds.size();
    for (const auto& edge : edgeIncidence) {
        if (edge.second == 1) {
            ++result.openEdgeCount;
        } else if (edge.second > 2) {
            ++result.nonManifoldEdgeCount;
        }
    }

    result.minimumEdgeLength =
        std::isfinite(minimumEdgeLength) ? minimumEdgeLength : 0.0;
    result.maximumEdgeLength = maximumEdgeLength;
    result.minimumTriangleArea =
        std::isfinite(minimumTriangleArea) ? minimumTriangleArea : 0.0;
    result.maximumTriangleArea = maximumTriangleArea;
    result.averageTriangleArea =
        result.triangleCount == 0
            ? 0.0
            : result.surfaceArea / static_cast<double>(result.triangleCount);
    return result;
}

TopoDS_Edge createVectorEdge(const gp_Pnt& origin, const gp_Pnt& endpoint)
{
    if (!isFinitePoint(origin) || !isFinitePoint(endpoint)) {
        throw std::invalid_argument("The vector coordinates must be finite.");
    }
    if (origin.Distance(endpoint) <= Precision::Confusion()) {
        throw std::invalid_argument("The vector origin and endpoint must be different.");
    }

    try {
        BRepBuilderAPI_MakeEdge edgeBuilder(origin, endpoint);
        if (!edgeBuilder.IsDone()) {
            throw std::runtime_error("Open CASCADE could not construct the vector.");
        }
        return edgeBuilder.Edge();
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }
}

std::vector<SegmentSurfaceIntersection> intersectSegmentWithSurface(
    const TopoDS_Shape& surface,
    const gp_Pnt& origin,
    const gp_Pnt& endpoint)
{
    if (surface.IsNull()) {
        throw std::invalid_argument("A surface is required for intersection.");
    }
    if (!isFinitePoint(origin) || !isFinitePoint(endpoint)) {
        throw std::invalid_argument("The vector coordinates must be finite.");
    }

    const double segmentLength = origin.Distance(endpoint);
    if (!std::isfinite(segmentLength) || segmentLength <= Precision::Confusion()) {
        throw std::invalid_argument("The vector origin and endpoint must be different.");
    }

    try {
        const gp_Dir direction(
            endpoint.X() - origin.X(),
            endpoint.Y() - origin.Y(),
            endpoint.Z() - origin.Z());
        const gp_Lin segmentLine(origin, direction);
        IntCurvesFace_ShapeIntersector intersector;
        intersector.Load(surface, Precision::Confusion());
        intersector.Perform(segmentLine, 0.0, segmentLength);
        if (!intersector.IsDone()) {
            throw std::runtime_error("Open CASCADE could not intersect the vector with the surface.");
        }

        std::vector<SegmentSurfaceIntersection> intersections;
        intersections.reserve(static_cast<std::size_t>(intersector.NbPnt()));
        for (int index = 1; index <= intersector.NbPnt(); ++index) {
            intersections.push_back({
                intersector.Pnt(index),
                intersector.WParameter(index) / segmentLength
            });
        }

        std::sort(intersections.begin(), intersections.end(), [](const auto& left, const auto& right) {
            return left.segmentParameter < right.segmentParameter;
        });

        std::vector<SegmentSurfaceIntersection> uniqueIntersections;
        uniqueIntersections.reserve(intersections.size());
        for (const auto& intersection : intersections) {
            const bool duplicatesPrevious = !uniqueIntersections.empty()
                && uniqueIntersections.back().point.Distance(intersection.point) <= Precision::Confusion();
            if (!duplicatesPrevious) {
                uniqueIntersections.push_back(intersection);
            }
        }
        return uniqueIntersections;
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }
}

TopoDS_Shape extractSurfacePatch(const TopoDS_Shape& surface, const gp_Pnt& center, double radius)
{
    if (surface.IsNull()) {
        throw std::invalid_argument("A surface is required to extract a patch.");
    }
    if (!isFinitePoint(center)) {
        throw std::invalid_argument("The patch center coordinates must be finite.");
    }
    if (!std::isfinite(radius) || radius <= 0.0 || !std::isfinite(radius * radius)) {
        throw std::invalid_argument("The patch radius must be positive and finite.");
    }

    const double radiusSquared = radius * radius;
    BRep_Builder builder;
    TopoDS_Compound patch;
    builder.MakeCompound(patch);
    bool foundFace = false;
    bool foundSelectedFace = false;

    try {
        for (TopExp_Explorer explorer(surface, TopAbs_FACE); explorer.More(); explorer.Next()) {
            foundFace = true;
            const TopoDS_Face face = TopoDS::Face(explorer.Current());
            bool faceIsWithinRadius = false;
            TopLoc_Location location;
            const auto& triangulation = BRep_Tool::Triangulation(face, location);
            if (!triangulation.IsNull() && triangulation->NbTriangles() > 0) {
                for (int triangleIndex = 1; triangleIndex <= triangulation->NbTriangles(); ++triangleIndex) {
                    int firstNode = 0;
                    int secondNode = 0;
                    int thirdNode = 0;
                    triangulation->Triangle(triangleIndex).Get(firstNode, secondNode, thirdNode);

                    const gp_Pnt first = triangulation->Node(firstNode).Transformed(location.Transformation());
                    const gp_Pnt second = triangulation->Node(secondNode).Transformed(location.Transformation());
                    const gp_Pnt third = triangulation->Node(thirdNode).Transformed(location.Transformation());
                    if (pointTriangleDistanceSquared(center, first, second, third) <= radiusSquared) {
                        faceIsWithinRadius = true;
                        break;
                    }
                }
            } else {
                std::array<gp_Pnt, 3> vertices;
                std::size_t vertexCount = 0;
                for (TopExp_Explorer vertexExplorer(face, TopAbs_VERTEX);
                     vertexExplorer.More();
                     vertexExplorer.Next()) {
                    const gp_Pnt vertex = BRep_Tool::Pnt(TopoDS::Vertex(vertexExplorer.Current()));
                    const bool duplicate = std::any_of(
                        vertices.begin(),
                        vertices.begin() + vertexCount,
                        [&](const gp_Pnt& existing) {
                            return existing.Distance(vertex) <= Precision::Confusion();
                        });
                    if (!duplicate) {
                        if (vertexCount == vertices.size()) {
                            throw std::invalid_argument("The surface must contain triangular STL faces.");
                        }
                        vertices[vertexCount++] = vertex;
                    }
                }
                if (vertexCount != vertices.size()) {
                    throw std::invalid_argument("The surface must contain triangular STL faces.");
                }
                faceIsWithinRadius = pointTriangleDistanceSquared(
                    center,
                    vertices[0],
                    vertices[1],
                    vertices[2]) <= radiusSquared;
            }

            if (faceIsWithinRadius) {
                builder.Add(patch, face);
                foundSelectedFace = true;
            }
        }
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }

    if (!foundFace) {
        throw std::invalid_argument("The surface contains no faces.");
    }
    return foundSelectedFace ? patch : TopoDS_Shape();
}

void exportStepSurface(const TopoDS_Shape& shape, const std::string& path)
{
    if (shape.IsNull()) {
        throw std::invalid_argument("There is no surface to export.");
    }
    if (path.empty()) {
        throw std::invalid_argument("A STEP output path is required.");
    }

    try {
        Interface_Static::SetCVal("write.step.unit", "MM");
        STEPControl_Writer writer;
        if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone) {
            throw std::runtime_error("Open CASCADE could not transfer the surface to STEP.");
        }
        if (writer.Write(path.c_str()) != IFSelect_RetDone) {
            throw std::runtime_error("Open CASCADE failed to write the STEP file.");
        }
    } catch (const Standard_Failure& failure) {
        throw std::runtime_error(failure.GetMessageString());
    }
}

} // namespace osteocore
