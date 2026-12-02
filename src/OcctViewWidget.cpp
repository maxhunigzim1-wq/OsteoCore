#include "OcctViewWidget.h"

#include <AIS_InteractiveContext.hxx>
#include <AIS_Shape.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Aspect_Handle.hxx>
#include <BRep_Tool.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_NameOfColor.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>
#include <WNT_Window.hxx>

#include <QMouseEvent>
#include <QResizeEvent>
#include <QWheelEvent>

#include <stdexcept>

namespace {

template<class HandleType>
HandleType newHandle(typename HandleType::element_type* pointer)
{
    return HandleType(pointer);
}

}

class OcctViewWidget::Implementation {
public:
    occ::handle<Aspect_DisplayConnection> displayConnection;
    occ::handle<OpenGl_GraphicDriver> graphicDriver;
    occ::handle<V3d_Viewer> viewer;
    occ::handle<AIS_InteractiveContext> context;
    occ::handle<V3d_View> view;
    occ::handle<WNT_Window> window;
    occ::handle<AIS_Shape> shape;
    occ::handle<AIS_Shape> vector;
    QPoint lastPosition;
    bool rotating = false;
    bool panning = false;
};

OcctViewWidget::OcctViewWidget(QWidget* parent)
    : QWidget(parent), implementation_(new Implementation())
{
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setMinimumSize(640, 480);
    setMouseTracking(true);

    implementation_->displayConnection = new Aspect_DisplayConnection();
    implementation_->graphicDriver = new OpenGl_GraphicDriver(implementation_->displayConnection);
    implementation_->viewer = new V3d_Viewer(implementation_->graphicDriver);
    implementation_->viewer->SetDefaultLights();
    implementation_->viewer->SetLightOn();
    implementation_->context = new AIS_InteractiveContext(implementation_->viewer);
    implementation_->view = implementation_->viewer->CreateView();
    const Aspect_Handle nativeHandle = reinterpret_cast<Aspect_Handle>(winId());
    implementation_->window = new WNT_Window(nativeHandle, Quantity_NOC_BLACK);
    implementation_->view->SetWindow(implementation_->window);
    if (!implementation_->window->IsMapped()) {
        implementation_->window->Map();
    }
    implementation_->view->SetBackgroundColor(Quantity_Color(0.10, 0.13, 0.17, Quantity_TOC_RGB));
    implementation_->view->MustBeResized();
}

QPaintEngine* OcctViewWidget::paintEngine() const
{
    return nullptr;
}

void OcctViewWidget::displayShape(const TopoDS_Shape& shape)
{
    implementation_->shape = new AIS_Shape(shape);
    implementation_->context->RemoveAll(false);
    implementation_->context->Display(implementation_->shape, AIS_Shaded, -1, false);
    if (!implementation_->vector.IsNull()) {
        implementation_->context->Display(implementation_->vector, false);
    }
    implementation_->context->UpdateCurrentViewer();
    fitAll();
}

void OcctViewWidget::displayTriangulatedShape(const TopoDS_Shape& shape)
{
    bool foundTriangulation = false;
    for (TopExp_Explorer explorer(shape, TopAbs_FACE); explorer.More(); explorer.Next()) {
        const TopoDS_Face face = TopoDS::Face(explorer.Current());
        TopLoc_Location location;
        const Handle(Poly_Triangulation) triangulation =
            BRep_Tool::Triangulation(face, location);
        if (!triangulation.IsNull() && triangulation->NbTriangles() > 0) {
            foundTriangulation = true;
            break;
        }
    }
    if (!foundTriangulation) {
        throw std::runtime_error("The surface has no Poly_Triangulation mesh.");
    }
    displayShape(shape);
}

void OcctViewWidget::displayVector(const TopoDS_Edge& edge)
{
    implementation_->vector = new AIS_Shape(edge);
    implementation_->context->SetColor(implementation_->vector, Quantity_Color(Quantity_NOC_RED), false);
    implementation_->context->Display(implementation_->vector, false);
    implementation_->context->UpdateCurrentViewer();
    implementation_->view->Redraw();
}

void OcctViewWidget::fitAll()
{
    implementation_->view->FitAll(0.01, true);
    implementation_->view->Redraw();
}

void OcctViewWidget::resetView()
{
    implementation_->view->Reset();
    implementation_->view->FitAll(0.01, true);
    implementation_->view->Redraw();
}

void OcctViewWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (!implementation_->view.IsNull()) {
        implementation_->view->MustBeResized();
        implementation_->view->Redraw();
    }
}

void OcctViewWidget::mousePressEvent(QMouseEvent* event)
{
    implementation_->lastPosition = event->pos();
    if (event->button() == Qt::LeftButton) {
        implementation_->view->StartRotation(event->pos().x(), event->pos().y());
        implementation_->rotating = true;
    } else if (event->button() == Qt::MiddleButton) {
        implementation_->view->Pan(0, 0, 1.0, true);
        implementation_->panning = true;
    }
}

void OcctViewWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (implementation_->rotating && (event->buttons() & Qt::LeftButton)) {
        implementation_->view->Rotation(event->pos().x(), event->pos().y());
    } else if (implementation_->panning && (event->buttons() & Qt::MiddleButton)) {
        const QPoint delta = event->pos() - implementation_->lastPosition;
        implementation_->view->Pan(delta.x(), -delta.y(), 1.0, false);
        implementation_->lastPosition = event->pos();
    }
}

void OcctViewWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        implementation_->rotating = false;
    } else if (event->button() == Qt::MiddleButton) {
        implementation_->panning = false;
    }
}

void OcctViewWidget::wheelEvent(QWheelEvent* event)
{
    implementation_->view->SetZoom(event->angleDelta().y() > 0 ? 1.15 : 0.87);
    implementation_->view->Redraw();
}
