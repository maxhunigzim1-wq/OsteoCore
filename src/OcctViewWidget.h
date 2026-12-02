#pragma once

#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>

#include <QWidget>

class OcctViewWidget final : public QWidget {
    Q_OBJECT

public:
    explicit OcctViewWidget(QWidget* parent = nullptr);

    void displayShape(const TopoDS_Shape& shape);
    void displayTriangulatedShape(const TopoDS_Shape& shape);
    void displayVector(const TopoDS_Edge& edge);
    void fitAll();
    void resetView();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    QPaintEngine* paintEngine() const override;

private:
    class Implementation;
    Implementation* implementation_;
};
