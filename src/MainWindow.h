#pragma once

#include "OcctViewWidget.h"

#include <TopoDS_Shape.hxx>

#include <QMainWindow>

#include <array>
#include <vector>

#include "GeometryPipeline.h"

class QDoubleSpinBox;
class QLabel;
class QPushButton;

class OsteoCoreWindow final : public QMainWindow {
    Q_OBJECT

public:
    OsteoCoreWindow();

private:
    static QDoubleSpinBox* makeCoordinateInput(QWidget* parent);
    void showError(const std::exception& error);
    void openStl();
    void displayVector();
    void showLocalPatch();
    void showFullSurface();
    void exportStep();
    void invalidateIntersectionCache();

    OcctViewWidget* view_ = nullptr;
    TopoDS_Shape surface_;
    std::array<QDoubleSpinBox*, 3> origin_{};
    std::array<QDoubleSpinBox*, 3> endpoint_{};
    QDoubleSpinBox* patchRadius_ = nullptr;
    std::vector<osteocore::SegmentSurfaceIntersection> segmentIntersections_;
    QLabel* loadedFileLabel_ = nullptr;
    QLabel* intersectionLabel_ = nullptr;
    QLabel* meshAnalysisLabel_ = nullptr;
    QPushButton* exportButton_ = nullptr;
    QPushButton* vectorButton_ = nullptr;
    QPushButton* patchButton_ = nullptr;
    QPushButton* fullSurfaceButton_ = nullptr;
};
