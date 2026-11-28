#pragma once
#include "RawFileInfoDlg.h"
#include "YuvFileInfoDlg.h"
#include "common_type.h"
#include "IIVOptionDialog.h"
#include "AppSetting.h"
#include <QColor>
#include <QEvent>
#include <QImage>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QWidget>
#include <array>


struct PaintCoordinateInfo {
    std::array<QPoint, 2> paintCoordinates;       // 记录鼠标绘制矩后的坐标，跟随倍率变换
    std::array<QPoint, 2> originPaintCoordinates; // 记录鼠标绘制矩形时的原始坐标
    float originScaleRatio = 1.0F;                // 记录鼠标绘制矩形时的原始倍率
};

constexpr int ZOOM_LIST_LENGTH = 13;
constexpr int IMG_PREVIEW_ADJ_CURVE_DOTS = 9;

class ImageWidget final : public QWidget
{
    Q_OBJECT
public:
    ImageWidget() = delete;
    ImageWidget(QColor color, int penWidth, QScrollArea *parentScroll, QWidget *parent = nullptr);
    ~ImageWidget() override;
    ImageWidget(const ImageWidget &) = delete;
    ImageWidget &operator=(const ImageWidget &) = delete;
    ImageWidget(ImageWidget &&) = delete;
    ImageWidget &operator=(ImageWidget &&) = delete;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;
    void setPixmap();
    void setPixmap(const QImage &image);
    void setPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height);
    void setDngRawPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height, const uint8_t* raw_buffer);
    void setDngPnmPixmap(int bitDepth, int width, int height, const uint8_t* rgb_buffer);
    void setPixmap(YuvType tp, int bitDepth, int width, int height, int pixSize);
    void setRgbPixmap(int bitDepth, int width, int height, int pixSize);
    void zoomIn(int zoomIdx);
    void zoomOut(int zoomIdx);
    void setMouseActionPaintRoi()
    {
        mouseAction = MouseActionType::PAINT_ROI_ACTION;
    }

    void setMouseActionDragImg()
    {
        mouseAction = MouseActionType::DRAG_IMG_ACTION;
    }

    void setMouseActionNone()
    {
        mouseAction = MouseActionType::NONE_ACTION;
    }

    void setPenWidth(int width)
    {
        penWidth = width;
        repaint();
    }

    void setPaintPenColor(QColor color)
    {
        penColor = color;
        repaint();
    }
    void releaseBuffer();
    void acceptImgFromOther(const ImageWidget *other);
    void restoreImg();

private:
    struct ImageBufferSnapshot
    {
        QImage *pixMap = nullptr;
        QImage *normalDataPixMap = nullptr;
        unsigned char *rawDataPtr = nullptr;
        int rawDataBit = 0;
        unsigned char *pnmDataPtr = nullptr;
        int pnmDataBit = 0;
        unsigned char *pgmDataPtr = nullptr;
        int pgmDataBit = 0;
        unsigned char *yuvDataPtr = nullptr;
        int yuvDataBit = 0;
        unsigned char *rgbDataPtr = nullptr;
        int rgbDataBit = 0;
        BayerPatternType rawBayerType = BayerPatternType::BAYER_UNKNOW;
        ByteOrderType rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
        YuvType yuvType = YuvType::YUV_UNKNOW;
        OpenedImageType openedImgType = OpenedImageType::UNKNOW_IMG;
    };

    void processWheelZoom(QWheelEvent *event, int zoomDelta);
    void drawPixValBackground(QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft, int yOffset, int boxHeight);
    void paintBitMapPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft);
    void paintRawPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft);
    void paintSingleChannelPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft,
                                  const unsigned char *dataPtr, int bitDepth, const QColor &textColor, const char *prefix = nullptr, bool wordWrap = false);
    void paintInterleavedRgbPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft,
                                   const unsigned char *dataPtr, int bitDepth);
    void paintYuvPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft);
    void setPainterColorShape(QPainter &painter) const;
    static BayerPixelType getPixType(int y, int x, BayerPatternType by);
    void updateRoiCorner(int cornerIdx, const QPoint &pos, bool ceilSnap);
    void rescaleRoiCoordinates(float scaleRatio);
    void applyZoomIdx(int newZoomIdx);
    void loadPnmOrPgmFile(bool allowColor);
    void loadHeicFile();
    void loadRawBuffer(BayerPatternType by, ByteOrderType order, int bitDepth, int pixSize, int width, int height, unsigned char *ownedBuffer);
    void finishLoad();
    [[nodiscard]] ImageBufferSnapshot captureBufferState() const;
    void applyBufferState(const ImageBufferSnapshot &state);
    QString generateRoiDataStr();
    void showRoiDataToText();
    void exportRoiDataToDisk();
    void exportRoiYuvData(QString &roiPixelValStr, int roi_top, int roi_bottom, int roi_left, int roi_right);
    void adjustPreviewCurve();
    void plotDataContourf();

public:
    QMenu rightMouseContextMenu;
    QScrollArea *parentScroll;
    MouseActionType mouseAction; // 标记鼠标作用
    QColor penColor;
    int penWidth;
    PaintCoordinateInfo ptCodInfo;
    bool paintBegin;
    bool paintEnd;
    bool doDragImg;
    QPoint imgDragStartPos;
    QPoint imgDragEndPos;
    QImage *pixMap;
    int zoomIdx;
    const std::array<float, ZOOM_LIST_LENGTH> zoomList;
    const std::array<QString, ZOOM_LIST_LENGTH> zoomListLabel;
    QRectF zoomTextRect;
    QRectF pixValPaintRect;
    unsigned char *rawDataPtr;
    int rawDataBit;
    unsigned char *pnmDataPtr;
    int pnmDataBit;
    unsigned char *pgmDataPtr;
    int pgmDataBit;
    unsigned char *yuvDataPtr;
    int yuvDataBit;
    unsigned char *rgbDataPtr;
    int rgbDataBit;
    QImage *normalDataPixMap;
    BayerPatternType rawBayerType;
    ByteOrderType rawByteOrderType;
    YuvType yuvType;
    OpenedImageType openedImgType;
    AppSettings* appSettings; // app设置信息，会通过顶层IIViewer(QMainWindow)传递过来，只使用不持有
    QString* imgName; // 保存IIViewer::openedFile
    std::array<QPoint, IMG_PREVIEW_ADJ_CURVE_DOTS> lastCurve;

private:
    ImageBufferSnapshot backupState;
    qreal nativeZoomRemainder = 0.0;
signals:
    void inform_real_Pos(QPointF, QPointF);
    void inform_drag_img(QPoint, QPoint);
    void inform_zoom_in(int);
    void inform_zoom_out(int);
    void inform_change_master();
    void inform_open_file_selector();
    void inform_plot_contourf();
};
