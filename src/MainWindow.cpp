#include "MainWindow.h"

#include "GeometryPipeline.h"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <gp_Pnt.hxx>

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QDoubleSpinBox>

#include <exception>
#include <string>
#include <vector>

namespace {

std::string localPath(const QString& path)
{
    return QFile::encodeName(path).toStdString();
}

}

OsteoCoreWindow::OsteoCoreWindow()
{
    setWindowTitle("OsteoCore - STL-Prototyp (nicht klinisch validiert)");
    resize(1280, 820);
    setMinimumSize(960, 650);

    auto* centralWidget = new QWidget(this);
    auto* rootLayout = new QHBoxLayout(centralWidget);
    rootLayout->setContentsMargins(12, 12, 12, 12);
    rootLayout->setSpacing(12);

    auto* leftPanel = new QWidget(centralWidget);
    leftPanel->setMinimumWidth(330);
    leftPanel->setMaximumWidth(420);
    auto* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(10);

    auto* title = new QLabel("OsteoCore", leftPanel);
    title->setObjectName("appTitle");
    leftLayout->addWidget(title);

    auto* stlGroup = new QGroupBox("STL-Fläche", leftPanel);
    auto* stlLayout = new QVBoxLayout(stlGroup);
    auto* openButton = new QPushButton("STL-Datei öffnen", stlGroup);
    openButton->setObjectName("primaryAction");
    loadedFileLabel_ = new QLabel("Keine STL-Datei geladen", stlGroup);
    loadedFileLabel_->setObjectName("fileStatus");
    loadedFileLabel_->setWordWrap(true);
    stlLayout->addWidget(openButton);
    stlLayout->addWidget(loadedFileLabel_);
    leftLayout->addWidget(stlGroup);

    auto* analysisGroup = new QGroupBox("Automatische Mesh-Analyse", leftPanel);
    auto* analysisLayout = new QVBoxLayout(analysisGroup);
    meshAnalysisLabel_ = new QLabel("Noch keine STL-Fläche analysiert", analysisGroup);
    meshAnalysisLabel_->setObjectName("meshAnalysis");
    meshAnalysisLabel_->setWordWrap(true);
    meshAnalysisLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    analysisLayout->addWidget(meshAnalysisLabel_);
    leftLayout->addWidget(analysisGroup);

    exportButton_ = new QPushButton("STEP exportieren", leftPanel);
    exportButton_->setEnabled(false);

    auto* vectorGroup = new QGroupBox("Manuelles Vektor-Segment", leftPanel);
    auto* vectorForm = new QFormLayout(vectorGroup);
    vectorForm->setSpacing(8);
    origin_ = {makeCoordinateInput(vectorGroup), makeCoordinateInput(vectorGroup), makeCoordinateInput(vectorGroup)};
    endpoint_ = {makeCoordinateInput(vectorGroup), makeCoordinateInput(vectorGroup), makeCoordinateInput(vectorGroup)};
    endpoint_[2]->setValue(100.0);
    auto* originGrid = new QGridLayout();
    auto* endpointGrid = new QGridLayout();
    originGrid->setSpacing(4);
    endpointGrid->setSpacing(4);
    const char* axisLabels[] = {"X", "Y", "Z"};
    for (std::size_t index = 0; index < origin_.size(); ++index) {
        origin_[index]->setPrefix(QString(axisLabels[index]) + ": ");
        endpoint_[index]->setPrefix(QString(axisLabels[index]) + ": ");
        origin_[index]->setMaximumWidth(118);
        endpoint_[index]->setMaximumWidth(118);
        originGrid->addWidget(origin_[index], 0, static_cast<int>(index));
        endpointGrid->addWidget(endpoint_[index], 0, static_cast<int>(index));
        connect(origin_[index], qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this](double) { invalidateIntersectionCache(); });
        connect(endpoint_[index], qOverload<double>(&QDoubleSpinBox::valueChanged),
                this, [this](double) { invalidateIntersectionCache(); });
    }
    vectorButton_ = new QPushButton("Vektor anzeigen", vectorGroup);
    vectorButton_->setObjectName("primaryAction");
    vectorButton_->setEnabled(false);
    intersectionLabel_ = new QLabel("Schnittpunkte: kein Vector berechnet", vectorGroup);
    intersectionLabel_->setObjectName("intersectionStatus");
    intersectionLabel_->setWordWrap(true);
    vectorForm->addRow("Origin:", originGrid);
    vectorForm->addRow("Endpoint:", endpointGrid);
    vectorForm->addRow(vectorButton_);
    vectorForm->addRow(intersectionLabel_);
    leftLayout->addWidget(vectorGroup);

    auto* patchGroup = new QGroupBox("Lokaler STL-Patch", leftPanel);
    auto* patchForm = new QFormLayout(patchGroup);
    patchRadius_ = new QDoubleSpinBox(patchGroup);
    patchRadius_->setRange(0.001, 100000.0);
    patchRadius_->setDecimals(3);
    patchRadius_->setSingleStep(0.5);
    patchRadius_->setValue(5.0);
    patchButton_ = new QPushButton("Patch am ersten Schnitt anzeigen", patchGroup);
    fullSurfaceButton_ = new QPushButton("Gesamtes STL anzeigen", patchGroup);
    patchButton_->setEnabled(false);
    fullSurfaceButton_->setEnabled(false);
    auto* patchActions = new QHBoxLayout();
    patchActions->addWidget(patchButton_);
    patchActions->addWidget(fullSurfaceButton_);
    patchForm->addRow("Radius in STL-Modellkoordinaten:", patchRadius_);
    patchForm->addRow(patchActions);
    auto* patchUnitHint = new QLabel(
        "Anzeige: Ganze Facetten in STL-Modellkoordinaten; Einheiten nicht als mm verifiziert.",
        patchGroup);
    patchUnitHint->setObjectName("patchHint");
    patchUnitHint->setWordWrap(true);
    patchForm->addRow(patchUnitHint);
    leftLayout->addWidget(patchGroup);

    auto* exportGroup = new QGroupBox("STEP-Oberflächenexport", leftPanel);
    auto* exportLayout = new QVBoxLayout(exportGroup);
    auto* exportHint = new QLabel(
        "Exportiert nur die vollständige geladene STL-Fläche. "
        "Vor dem Export wird die mm-Annahme separat bestätigt.",
        exportGroup);
    exportHint->setObjectName("exportHint");
    exportHint->setWordWrap(true);
    exportLayout->addWidget(exportHint);
    exportLayout->addWidget(exportButton_);
    leftLayout->addWidget(exportGroup);

    auto* warning = new QLabel(
        "Nur STL-Oberflächen. Einheiten und Koordinatensystem sind nicht verifiziert. "
        "Das manuelle Vektor-Segment ist nur eine visuelle Anzeige und kein Bohrplan oder Bohrführungsdesign. "
        "Nicht klinisch validiert.",
        leftPanel);
    warning->setObjectName("warning");
    warning->setWordWrap(true);
    leftLayout->addWidget(warning);
    leftLayout->addStretch();

    auto* leftScroll = new QScrollArea(centralWidget);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setWidget(leftPanel);

    auto* rightPanel = new QWidget(centralWidget);
    auto* rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);

    auto* viewToolbar = new QWidget(rightPanel);
    auto* viewToolbarLayout = new QHBoxLayout(viewToolbar);
    viewToolbarLayout->setContentsMargins(0, 0, 0, 0);
    auto* fitButton = new QPushButton("Ansicht einpassen", viewToolbar);
    auto* resetButton = new QPushButton("Ansicht zurücksetzen", viewToolbar);
    viewToolbarLayout->addWidget(fitButton);
    viewToolbarLayout->addWidget(resetButton);
    viewToolbarLayout->addStretch();
    rightLayout->addWidget(viewToolbar);

    view_ = new OcctViewWidget(centralWidget);
    view_->setObjectName("occtView");
    view_->setStyleSheet(
        "OcctViewWidget { border: 1px solid #3a4654; border-radius: 6px; "
        "background: #1a2028; }");
    rightLayout->addWidget(view_, 1);

    auto* splitter = new QSplitter(Qt::Horizontal, centralWidget);
    splitter->addWidget(leftScroll);
    splitter->addWidget(rightPanel);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({360, 900});
    rootLayout->addWidget(splitter);

    setCentralWidget(centralWidget);
    statusBar()->showMessage("Bereit.");

    setStyleSheet(
        "QMainWindow { background: #f3f5f7; }"
        "QGroupBox { background: #ffffff; border: 1px solid #d8dee6; "
        "border-radius: 6px; margin-top: 10px; padding: 10px 8px 8px 8px; "
        "font-weight: 600; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
        "QLabel#appTitle { font-size: 20px; font-weight: 700; color: #263442; }"
        "QLabel#fileStatus { color: #5d6875; padding: 4px 2px; }"
        "QLabel#intersectionStatus { color: #35566f; background: #edf4f8; "
        "border: 1px solid #c4d7e4; border-radius: 5px; padding: 7px; }"
        "QLabel#patchHint { color: #5d6875; padding: 4px 2px; }"
        "QLabel#exportHint { color: #5d6875; padding: 4px 2px; }"
        "QLabel#meshAnalysis { color: #35566f; background: #f2f6f8; "
        "border: 1px solid #d1dde5; border-radius: 5px; padding: 7px; }"
        "QLabel#warning { background: #fff4d6; border: 1px solid #dfc778; "
        "border-radius: 5px; padding: 8px; color: #5f5127; }"
        "QPushButton { min-height: 28px; padding: 5px 10px; border: 1px solid #bcc5cf; "
        "border-radius: 5px; background: #ffffff; color: #263442; }"
        "QPushButton:hover { background: #edf3f8; }"
        "QPushButton:disabled { color: #98a1aa; background: #f1f3f5; }"
        "QPushButton#primaryAction { background: #2f6f9f; color: white; border-color: #2f6f9f; }"
        "QPushButton#primaryAction:hover { background: #255d85; }"
        "QDoubleSpinBox { min-height: 26px; }"
        "QStatusBar { background: #ffffff; border-top: 1px solid #d8dee6; }");

    connect(openButton, &QPushButton::clicked, this, &OsteoCoreWindow::openStl);
    connect(exportButton_, &QPushButton::clicked, this, &OsteoCoreWindow::exportStep);
    connect(vectorButton_, &QPushButton::clicked, this, &OsteoCoreWindow::displayVector);
    connect(patchButton_, &QPushButton::clicked, this, &OsteoCoreWindow::showLocalPatch);
    connect(fullSurfaceButton_, &QPushButton::clicked, this, &OsteoCoreWindow::showFullSurface);
    connect(fitButton, &QPushButton::clicked, view_, &OcctViewWidget::fitAll);
    connect(resetButton, &QPushButton::clicked, view_, &OcctViewWidget::resetView);
}

QDoubleSpinBox* OsteoCoreWindow::makeCoordinateInput(QWidget* parent)
{
    auto* input = new QDoubleSpinBox(parent);
    input->setRange(-100000.0, 100000.0);
    input->setDecimals(3);
    input->setSingleStep(1.0);
    return input;
}

void OsteoCoreWindow::invalidateIntersectionCache()
{
    segmentIntersections_.clear();
    patchButton_->setEnabled(false);
    if (intersectionLabel_ != nullptr) {
        intersectionLabel_->setText("Schnittpunkte: neu berechnen");
    }
}

void OsteoCoreWindow::showError(const std::exception& error)
{
    QMessageBox::critical(this, "OsteoCore-Fehler", QString::fromUtf8(error.what()));
}

void OsteoCoreWindow::openStl()
{
    const QString path = QFileDialog::getOpenFileName(this, "STL-Fläche öffnen", {}, "STL-Dateien (*.stl)");
    if (path.isEmpty()) {
        return;
    }
    try {
        surface_ = osteocore::loadStlSurface(localPath(path));
        view_->displayTriangulatedShape(surface_);
        const osteocore::MeshAnalysisResult analysis =
            osteocore::analyzeStlMesh(surface_);
        meshAnalysisLabel_->setText(
            QString(
                "Dreiecke: %1\n"
                "Knoten: %2\n"
                "Facetten: %3\n"
                "Oberfläche: %4\n"
                "Degenerierte Dreiecke: %5\n"
                "Offene Kanten: %6\n"
                "Nicht-Mannigfaltig: %7")
                .arg(static_cast<qulonglong>(analysis.triangleCount))
                .arg(static_cast<qulonglong>(analysis.uniqueNodeCount))
                .arg(static_cast<qulonglong>(analysis.faceCount))
                .arg(QString::number(analysis.surfaceArea, 'g', 8))
                .arg(static_cast<qulonglong>(analysis.degenerateTriangleCount))
                .arg(static_cast<qulonglong>(analysis.openEdgeCount))
                .arg(static_cast<qulonglong>(analysis.nonManifoldEdgeCount)));
        segmentIntersections_.clear();
        intersectionLabel_->setText("Schnittpunkte: noch kein Vektor berechnet");
        patchButton_->setEnabled(false);
        loadedFileLabel_->setText(QFileInfo(path).fileName());
        loadedFileLabel_->setToolTip(path);
        exportButton_->setEnabled(true);
        vectorButton_->setEnabled(true);
        fullSurfaceButton_->setEnabled(true);
        statusBar()->showMessage("STL geladen. Die Einheiten der Datei sind nicht verifiziert.");
    } catch (const std::exception& error) {
        showError(error);
    }
}

void OsteoCoreWindow::displayVector()
{
    const gp_Pnt origin(origin_[0]->value(), origin_[1]->value(), origin_[2]->value());
    const gp_Pnt endpoint(endpoint_[0]->value(), endpoint_[1]->value(), endpoint_[2]->value());
    try {
        const TopoDS_Edge vector = osteocore::createVectorEdge(origin, endpoint);
        std::vector<osteocore::SegmentSurfaceIntersection> intersections;
        if (!surface_.IsNull()) {
            intersections = osteocore::intersectSegmentWithSurface(surface_, origin, endpoint);
        }
        segmentIntersections_ = intersections;
        view_->displayVector(vector);
        patchButton_->setEnabled(!surface_.IsNull() && !intersections.empty());
        if (surface_.IsNull()) {
            intersectionLabel_->setText("Schnittpunkte: keine STL-Fläche geladen");
            statusBar()->showMessage("Vektor nur als visuelle Anzeige dargestellt.");
        } else {
            intersectionLabel_->setText(
                QString("Schnittpunkte: %1 gefunden").arg(static_cast<qulonglong>(intersections.size())));
            statusBar()->showMessage(
                QString("Das manuelle Segment schneidet die STL-Fläche in %1 Punkt(en). Die Einheiten sind modellbasiert.")
                    .arg(static_cast<qulonglong>(intersections.size())));
        }
    } catch (const std::exception& error) {
        showError(error);
    }
}

void OsteoCoreWindow::showLocalPatch()
{
    if (surface_.IsNull()) {
        QMessageBox::information(this, "Keine Fläche", "Bitte zuerst eine STL-Fläche laden.");
        return;
    }
    try {
        if (segmentIntersections_.empty()) {
            view_->displayTriangulatedShape(surface_);
            intersectionLabel_->setText("Schnittpunkte: 0 gefunden");
            statusBar()->showMessage("Das endliche Segment schneidet die geladene STL-Fläche nicht.");
            return;
        }
        const TopoDS_Shape patch = osteocore::extractSurfacePatch(
            surface_, segmentIntersections_.front().point, patchRadius_->value());
        if (patch.IsNull()) {
            view_->displayTriangulatedShape(surface_);
            statusBar()->showMessage("Im gewählten Radius wurden keine STL-Facetten gefunden.");
            return;
        }
        view_->displayTriangulatedShape(patch);
        statusBar()->showMessage(
            QString("Lokaler Patch am ersten Schnittpunkt angezeigt (Radius %1 Modellkoordinaten). Gesamte Facetten bleiben erhalten.")
                .arg(patchRadius_->value(), 0, 'f', 3));
    } catch (const std::exception& error) {
        showError(error);
    }
}

void OsteoCoreWindow::showFullSurface()
{
    if (surface_.IsNull()) {
        return;
    }
    view_->displayTriangulatedShape(surface_);
    statusBar()->showMessage("Gesamte geladene STL-Fläche angezeigt.");
}

void OsteoCoreWindow::exportStep()
{
    if (surface_.IsNull()) {
        return;
    }
    const auto confirmation = QMessageBox::question(
        this,
        "STEP-Export bestätigen",
        "Der STEP-Export enthält die vollständige geladene STL-Fläche, nicht den aktuell angezeigten lokalen Patch. "
        "Dabei wird angenommen, dass die Modellkoordinaten Millimeter sind. "
        "Die Ausgabe ist kein konstruiertes oder validiertes Bohrführungsdesign. Fortfahren?",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (confirmation != QMessageBox::Yes) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, "STEP-Fläche exportieren", {}, "STEP-Dateien (*.step *.stp)");
    if (path.isEmpty()) {
        return;
    }
    try {
        osteocore::exportStepSurface(surface_, localPath(path));
        statusBar()->showMessage("STEP-Fläche exportiert; dies ist keine Bohrführung.");
    } catch (const std::exception& error) {
        showError(error);
    }
}
