#include "common_type.h"
#include "ImageWidget.h"
#include "ColorSpaceCvt.h"
#include "CurveAdjustDialog.h"
#include <QDebug>
#include <QFile>
#include <QMessageBox>
#include <QMouseEvent>
#ifdef Q_OS_MACOS
  #include <QNativeGestureEvent>
#endif
#include <QPainter>
#include <QAction>
#include <stdexcept>
#if (defined _MSC_VER) && (defined HAVE_VISIBILITY)
#undef HAVE_VISIBILITY
#endif
#include <libheif/heif.h>

ImageWidget::ImageWidget(QColor color, int penWidth, QScrollArea *parentScroll, QWidget *parent)
    : QWidget(parent),
      rightMouseContextMenu(this),
      parentScroll(parentScroll),
      mouseAction(NONE_ACTION),
      penColor(color),
      penWidth(penWidth),
      ptCodInfo{{QPoint(0, 0), QPoint(0, 0)}, {QPoint(0, 0), QPoint(0, 0)}, 1.0},
      paintBegin(false), paintEnd(false),
      doDragImg(false), imgDragStartPos(0, 0), imgDragEndPos(0, 0),
      pixMap(nullptr),
      zoomIdx(2), zoomList{0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 12.0f, 16.0f, 24.0f, 32.0f, 48.0f, 64.0f, 96.0f},
      zoomListLabel{"1/4", "1/2", "1x", "2x", "4x", "8x", "12x", "16x", "24x", "32x", "48x", "64x", "96x"},
      zoomTextRect(), 
      pixValPaintRect(), 
      rawDataPtr(nullptr), rawDataBit(0),
      pnmDataPtr(nullptr), pnmDataBit(0), pgmDataPtr(nullptr), pgmDataBit(0),
      yuvDataPtr(nullptr), yuvDataBit(0),
      rgbDataPtr(nullptr), rgbDataBit(0),
      normalDataPixMap(nullptr),
      rawBayerType(BayerPatternType::BAYER_UNKNOW), rawByteOrderType(RAW_LITTLE_ENDIAN), yuvType(YuvType::YUV_UNKNOW),
      openedImgType(UNKNOW_IMG),
      imgName(nullptr),
      lastCurve{QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}}
{
    const QAction* showRoiData = rightMouseContextMenu.addAction(tr("show roi data"));
    const QAction* exportRoiData = rightMouseContextMenu.addAction(tr("export roi data"));
    const QAction* adjPreviewCurve = rightMouseContextMenu.addAction(tr("adjust preview curve"));
    const QAction* plotDataContourf = rightMouseContextMenu.addAction(tr("visualize roi contourf"));
    connect(showRoiData, &QAction::triggered, this, &ImageWidget::showRoiDataToText);
    connect(exportRoiData, &QAction::triggered, this, &ImageWidget::exportRoiDataToDisk);
    connect(adjPreviewCurve, &QAction::triggered, this, &ImageWidget::adjustPreviewCurve);
    connect(plotDataContourf, &QAction::triggered, this, &ImageWidget::plotDataContourf);
}

ImageWidget::~ImageWidget()
{
    releaseBuffer();
}

static const BayerPixelType type_RGGB[4] = {PIX_R, PIX_GR, PIX_GB, PIX_B};
static const BayerPixelType type_GRBG[4] = {PIX_GR, PIX_R, PIX_B, PIX_GB};
static const BayerPixelType type_GBRG[4] = {PIX_GB, PIX_B, PIX_R, PIX_GR};
static const BayerPixelType type_BGGR[4] = {PIX_B, PIX_GB, PIX_GR, PIX_R};

static const BayerPixelType type_RGG_IR[16] = {
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
};
static const BayerPixelType type_BGG_IR[16] = {
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
};
static const BayerPixelType type_GR_IR_G[16] = {
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
};
static const BayerPixelType type_GB_IR_G[16] = {
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
};
static const BayerPixelType type_G_IR_RG[16] = {
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
};
static const BayerPixelType type_G_IR_BG[16] = {
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
};
static const BayerPixelType type_IR_GGR[16] = {
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
};
static const BayerPixelType type_IR_GGB[16] = {
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
};

static const BayerPixelType* type_rgbir[8] = {
    type_RGG_IR, type_BGG_IR, type_GR_IR_G, type_GB_IR_G, type_G_IR_RG, type_G_IR_BG, type_IR_GGR, type_IR_GGB,
};

BayerPixelType ImageWidget::getPixType(int y, int x, BayerPatternType by)
{
    if (by >= BayerPatternType::RGGB && by <= BayerPatternType::BGGR)
    {
        uint32_t pos = ((y & 0x1) << 1) + (x & 0x1);

        const BayerPixelType *type = type_RGGB;
        if (by == BayerPatternType::RGGB)
        {
            type = type_RGGB;
        }
        else if (by == BayerPatternType::GRBG)
        {
            type = type_GRBG;
        }
        else if (by == BayerPatternType::GBRG)
        {
            type = type_GBRG;
        }
        else if (by == BayerPatternType::BGGR)
        {
            type = type_BGGR;
        }

        return type[pos];
    }
    else if(by >= BayerPatternType::RGGIR && by <= BayerPatternType::IRGGB)
    {
        uint32_t pos = ((y & 0x3) << 2) + (x & 0x3);
        const BayerPixelType *type = type_rgbir[by - BayerPatternType::RGGIR];
        return type[pos];
    }
    else if(by == BayerPatternType::MONO)
    {
        return BayerPixelType::PIX_Y;
    }
    return BayerPixelType::PIX_UNKNOW;
}

void ImageWidget::setPainterColorShape(QPainter &painter)
{
    switch (appSettings->pix_val_bg_index)
    {
    case IIVOptionDialog::PaintPixValBgColor::CUSTOM:
        painter.setPen(appSettings->pix_val_cus_bg_color);
        painter.setBrush(appSettings->pix_val_cus_bg_color);
        break;
    case IIVOptionDialog::PaintPixValBgColor::WHITE:
        painter.setPen(Qt::white);
        painter.setBrush(Qt::white);
        break;
    case IIVOptionDialog::PaintPixValBgColor::GRAY:
        painter.setPen(Qt::gray);
        painter.setBrush(Qt::gray);
        break;
    case IIVOptionDialog::PaintPixValBgColor::BLACK:
        painter.setPen(Qt::black);
        painter.setBrush(Qt::black);
        break;
    case IIVOptionDialog::PaintPixValBgColor::RED:
        painter.setPen(Qt::red);
        painter.setBrush(Qt::red);
        break;
    case IIVOptionDialog::PaintPixValBgColor::YELLOW:
        painter.setPen(Qt::yellow);
        painter.setBrush(Qt::yellow);
        break;
    case IIVOptionDialog::PaintPixValBgColor::GREEN:
        painter.setPen(Qt::green);
        painter.setBrush(Qt::green);
        break;
    case IIVOptionDialog::PaintPixValBgColor::CYAN:
        painter.setPen(Qt::cyan);
        painter.setBrush(Qt::cyan);
        break;
    case IIVOptionDialog::PaintPixValBgColor::BLUE:
        painter.setPen(Qt::blue);
        painter.setBrush(Qt::blue);
        break;
    case IIVOptionDialog::PaintPixValBgColor::MAGENTA:
        painter.setPen(Qt::magenta);
        painter.setBrush(Qt::magenta);
        break;
    default:
        break;
    }
}

void ImageWidget::paintBitMapPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int start_x = viewTopLeftPix.x();
    int start_y = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    const int imgWidth = pixMap->width();
    const int imgHeight = pixMap->height();
    for (int h = 0; h < viewPixHeight; h++)
    {
        if (start_y + h >= imgHeight)
        {
            continue;
        }
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (start_x + w >= imgWidth)
            {
                continue;
            }
            const QColor color = pixMap->pixelColor(start_x + w, start_y + h);
            const int baseX = paintPixValTopLeft.x() + w * 96 + 16;
            const int baseY = paintPixValTopLeft.y() + h * 96 + 16;

            painter.setPen(QColor(255, 0, 0));
            painter.drawText(QRectF(baseX, baseY, 64, 21), Qt::AlignCenter, QString::asprintf("%d", color.red()));
            painter.setPen(QColor(0, 255, 0));
            painter.drawText(QRectF(baseX, baseY + 21, 64, 21), Qt::AlignCenter, QString::asprintf("%d", color.green()));
            painter.setPen(QColor(0, 0, 255));
            painter.drawText(QRectF(baseX, baseY + 42, 64, 21), Qt::AlignCenter, QString::asprintf("%d", color.blue()));
        }
    }
}

void ImageWidget::paintRawPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int rawWidth = pixMap->width();
    int rawHeight = pixMap->height();

    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < rawHeight && xStart + w < rawWidth)
            {
                BayerPixelType pixType = getPixType(yStart + h, xStart + w, rawBayerType);
                if (pixType == BayerPixelType::PIX_R)
                {
                    painter.setPen(QColor(255, 0, 0));
                }
                else if (pixType == BayerPixelType::PIX_GR || pixType == BayerPixelType::PIX_GB)
                {
                    painter.setPen(QColor(0, 255, 0));
                }
                else if (pixType == BayerPixelType::PIX_B)
                {
                    painter.setPen(QColor(0, 0, 255));
                }
                else if (pixType == BayerPixelType::PIX_Y)
                {
                    painter.setPen(QColor(200, 200, 200));
                }
                else if (pixType == BayerPixelType::PIX_IR)
                {
                    painter.setPen(QColor(100, 100, 100));
                }
                unsigned int gray = 0;
                if (rawDataBit <= 8)
                {
                    gray = ((unsigned char *)rawDataPtr)[(yStart + h) * rawWidth + xStart + w];
                }
                else if (rawDataBit > 8 && rawDataBit <= 16)
                {
                    gray = ((unsigned short *)rawDataPtr)[(yStart + h) * rawWidth + xStart + w];
                    if (rawByteOrderType == RAW_BIG_ENDIAN)
                    {
                        gray = ((gray & 0x00ff) << 8) | ((gray & 0xff00) >> 8);
                    }
                }
                else if (rawDataBit > 16 && rawDataBit <= 32)
                {
                    gray = ((unsigned int *)rawDataPtr)[(yStart + h) * rawWidth + xStart + w];
                    if (rawByteOrderType == RAW_BIG_ENDIAN)
                    {
                        gray = ((gray & 0x000000ff) << 24) | ((gray & 0x0000ff00) << 8) | ((gray & 0x00ff0000) >> 8) | ((gray & 0xff000000) >> 24);
                    }
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);
                
                QFont font = painter.font();
                font.setPixelSize(12); // 减小字体大小确保不超出
                painter.setFont(font);
                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap | Qt::TextWrapAnywhere, QString::asprintf("%d", gray));
            }
        }
    }
}

void ImageWidget::paintPnmPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int pnmWidth = pixMap->width();
    int pnmHeight = pixMap->height();

    bool isGray = (pixMap->format() == QImage::Format_Grayscale8);

    if (isGray)
    {
        painter.setPen(QColor(96, 96, 96));
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                if (yStart + h < pnmHeight && xStart + w < pnmWidth)
                {
                    unsigned int gray = 0;
                    if (pnmDataBit <= 8)
                    {
                        gray = ((unsigned char *)pnmDataPtr)[(yStart + h) * pnmWidth + (xStart + w)];
                    }
                    else if (pnmDataBit > 8 && pnmDataBit <= 16)
                    {
                        gray = ((unsigned short *)pnmDataPtr)[(yStart + h) * pnmWidth + (xStart + w)];
                    }

                    QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);

                    painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", gray));
                }
            }
        }
        return;
    }

    painter.setPen(QColor(255, 0, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < pnmHeight && xStart + w < pnmWidth)
            {
                unsigned int r = 0;
                if (pnmDataBit <= 8)
                {
                    r = ((unsigned char *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3];
                }
                else if (pnmDataBit > 8 && pnmDataBit <= 16)
                {
                    r = ((unsigned short *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", r));
            }
        }
    }

    painter.setPen(QColor(0, 255, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < pnmHeight && xStart + w < pnmWidth)
            {
                unsigned int g = 0;
                if (pnmDataBit <= 8)
                {
                    g = ((unsigned char *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3 + 1];
                }
                else if (pnmDataBit > 8 && pnmDataBit <= 16)
                {
                    g = ((unsigned short *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", g));
            }
        }
    }
    painter.setPen(QColor(0, 0, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < pnmHeight && xStart + w < pnmWidth)
            {
                unsigned int b = 0;
                if (pnmDataBit <= 8)
                {
                    b = ((unsigned char *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3 + 2];
                }
                else if (pnmDataBit > 8 && pnmDataBit <= 16)
                {
                    b = ((unsigned short *)pnmDataPtr)[(yStart + h) * pnmWidth * 3 + (xStart + w) * 3 + 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", b));
            }
        }
    }
}

void ImageWidget::paintPgmPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int pgmWidth = pixMap->width();
    int pgmHeight = pixMap->height();

    painter.setPen(QColor(96, 96, 96));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < pgmHeight && xStart + w < pgmWidth)
            {
                unsigned int gray = 0;
                if (pgmDataBit <= 8)
                {
                    gray = ((unsigned char *)pgmDataPtr)[(yStart + h) * pgmWidth + (xStart + w)];
                }
                else if (pgmDataBit > 8 && pgmDataBit <= 16)
                {
                    gray = ((unsigned short *)pgmDataPtr)[(yStart + h) * pgmWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("%d", gray));
            }
        }
    }
}

void ImageWidget::paintRgbPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int rgbWidth = pixMap->width();
    int rgbHeight = pixMap->height();

    painter.setPen(QColor(255, 0, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < rgbHeight && xStart + w < rgbWidth)
            {
                unsigned int r = 0;
                if (rgbDataBit <= 8)
                {
                    r = ((unsigned char *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3];
                }
                else if (rgbDataBit > 8 && rgbDataBit <= 16)
                {
                    r = ((unsigned short *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", r));
            }
        }
    }

    painter.setPen(QColor(0, 255, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < rgbHeight && xStart + w < rgbWidth)
            {
                unsigned int g = 0;
                if (rgbDataBit <= 8)
                {
                    g = ((unsigned char *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3 + 1];
                }
                else if (rgbDataBit > 8 && rgbDataBit <= 16)
                {
                    g = ((unsigned short *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", g));
            }
        }
    }
    painter.setPen(QColor(0, 0, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < rgbHeight && xStart + w < rgbWidth)
            {
                unsigned int b = 0;
                if (rgbDataBit <= 8)
                {
                    b = ((unsigned char *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3 + 2];
                }
                else if (rgbDataBit > 8 && rgbDataBit <= 16)
                {
                    b = ((unsigned short *)rgbDataPtr)[(yStart + h) * rgbWidth * 3 + (xStart + w) * 3 + 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("%d", b));
            }
        }
    }
}

void ImageWidget::paintYuv444InterleavePixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("Y:%d", y));
            }
        }
    }

    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3 + 1];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3 + 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 3 + (xStart + w) * 3 + 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
            }
        }
    }
}

void ImageWidget::paintYuv444PlanarPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + (yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + (yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight * 2 + (yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight * 2 + (yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
            }
        }
    }
}

void ImageWidget::paintYuv422UYVYPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 32);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    if ((xStart & 0x1) == 0x0)
    {
        painter.setPen(QColor(0, 50, 255));
    }
    else
    {
        painter.setPen(QColor(255, 50, 0));
    }
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w += 2)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 32, 64, 32);

                if ((xStart & 0x1) == 0x0)
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
                }
                else
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)): (int)u));
                }
            }
        }
    }
    if ((xStart & 0x1) == 0x0)
    {
        painter.setPen(QColor(255, 50, 0));
    }
    else
    {
        painter.setPen(QColor(0, 50, 255));
    }
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 1; w < viewPixWidth; w += 2)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 32, 64, 32);

                if ((xStart & 0x1) == 0x0)
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
                else
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
            }
        }
    }
}

void ImageWidget::paintYuv422YUYVPixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 32);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    if ((xStart & 0x1) == 0x0)
    {
        painter.setPen(QColor(0, 50, 255));
    }
    else
    {
        painter.setPen(QColor(255, 50, 0));
    }
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w += 2)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 32, 64, 32);
                if ((xStart & 0x1) == 0x0)
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
                }
                else
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
                }
            }
        }
    }
    if ((xStart & 0x1) == 0x0)
    {
        painter.setPen(QColor(255, 50, 0));
    }
    else
    {
        painter.setPen(QColor(0, 50, 255));
    }
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 1; w < viewPixWidth; w += 2)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth * 2 + (xStart + w) * 2 + 1];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 32, 64, 32);

                if ((xStart & 0x1) == 0x0)
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
                else
                {
                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
            }
        }
    }
}

// YYYYYYYY
// UVUVUVUV
//
void ImageWidget::paintYuv420NV12PixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (((yStart + h) & 0x1) == 0x0 && ((xStart + w) & 0x1) == 0x0)
            {
                if (yStart + h < yuvHeight && xStart + w < yuvWidth)
                {
                    unsigned int u = 0;
                    if (yuvDataBit <= 8)
                    {
                        u = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w)];
                    }
                    else if (yuvDataBit > 8 && yuvDataBit <= 16)
                    {
                        u = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w)];
                    }

                    QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
                }
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (((yStart + h) & 0x1) == 0x0 && ((xStart + w) & 0x1) == 0x0)
            {
                if (yStart + h < yuvHeight && xStart + w < yuvWidth)
                {
                    unsigned int v = 0;
                    if (yuvDataBit <= 8)
                    {
                        v = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w) + 1];
                    }
                    else if (yuvDataBit > 8 && yuvDataBit <= 16)
                    {
                        v = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w) + 1];
                    }

                    QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
            }
        }
    }
}

void ImageWidget::paintYuv420NV21PixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (((yStart + h) & 0x1) == 0x0 && ((xStart + w) & 0x1) == 0x0)
            {
                if (yStart + h < yuvHeight && xStart + w < yuvWidth)
                {
                    unsigned int u = 0;
                    if (yuvDataBit <= 8)
                    {
                        u = ((unsigned char *)yuvDataPtr)[(yuvWidth * yuvHeight) + (((yStart + h) / 2) * yuvWidth) + (xStart + w) + 1];
                    }
                    else if (yuvDataBit > 8 && yuvDataBit <= 16)
                    {
                        u = ((unsigned short *)yuvDataPtr)[(yuvWidth * yuvHeight) + (((yStart + h) / 2) * yuvWidth) + (xStart + w) + 1];
                    }

                    QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
                }
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (((yStart + h) & 0x1) == 0x0 && ((xStart + w) & 0x1) == 0x0)
            {
                if (yStart + h < yuvHeight && xStart + w < yuvWidth)
                {
                    unsigned int v = 0;
                    if (yuvDataBit <= 8)
                    {
                        v = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w)];
                    }
                    else if (yuvDataBit > 8 && yuvDataBit <= 16)
                    {
                        v = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth + (xStart + w)];
                    }

                    QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                    painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
                }
            }
        }
    }
}

void ImageWidget::paintYuv420PYU12PixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter | Qt::TextWordWrap, QString::asprintf("Y:%d", y));
            }
        }
    }

    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth / 2 + (xStart + w) / 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + ((yStart + h) / 2) * yuvWidth / 2 + (xStart + w) / 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter | Qt::TextWordWrap, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[yuvWidth * yuvHeight + yuvWidth * yuvHeight / 4 + ((yStart + h) / 2) * yuvWidth / 2 + (xStart + w) / 2];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[yuvWidth * yuvHeight + yuvWidth * yuvHeight / 4 + ((yStart + h) / 2) * yuvWidth / 2 + (xStart + w) / 2];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter | Qt::TextWordWrap, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
            }
        }
    }
}

void ImageWidget::paintYuv420PYV12PixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 64);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    int uv_disp_mode = appSettings->uv_value_disp_mode;

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }

    // YV12 布局为 Y -> V -> U；界面统一按 Y / U(蓝) / V(红) 顺序展示
    painter.setPen(QColor(0, 50, 255));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int u = 0;
                const size_t uIdx = static_cast<size_t>(yuvWidth) * yuvHeight + static_cast<size_t>(yuvWidth) * yuvHeight / 4 + static_cast<size_t>((yStart + h) / 2) * (yuvWidth / 2) + (xStart + w) / 2;
                if (yuvDataBit <= 8)
                {
                    u = ((unsigned char *)yuvDataPtr)[uIdx];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    u = ((unsigned short *)yuvDataPtr)[uIdx];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter, QString::asprintf("U:%d", uv_disp_mode == 0 ? (int)u - (1 << (yuvDataBit - 1)) : (int)u));
            }
        }
    }
    painter.setPen(QColor(255, 50, 0));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int v = 0;
                const size_t vIdx = static_cast<size_t>(yuvWidth) * yuvHeight + static_cast<size_t>((yStart + h) / 2) * (yuvWidth / 2) + (xStart + w) / 2;
                if (yuvDataBit <= 8)
                {
                    v = ((unsigned char *)yuvDataPtr)[vIdx];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    v = ((unsigned short *)yuvDataPtr)[vIdx];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 16 + 21 + 21, 64, 21);

                painter.drawText(pixValRect, Qt::AlignmentFlag::AlignCenter, QString::asprintf("V:%d", uv_disp_mode == 0 ? (int)v - (1 << (yuvDataBit - 1)) : (int)v));
            }
        }
    }
}

void ImageWidget::paintYuv400PixVal(QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, QPoint &paintPixValTopLeft)
{
    int xStart = viewTopLeftPix.x();
    int yStart = viewTopLeftPix.y();

    if(appSettings->pix_val_bg_index != IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        setPainterColorShape(painter);
        for (int h = 0; h < viewPixHeight; h++)
        {
            for (int w = 0; w < viewPixWidth; w++)
            {
                QRectF pixValBgRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);
                painter.drawRect(pixValBgRect);
            }
        }
    }

    int yuvWidth = pixMap->width();
    int yuvHeight = pixMap->height();

    painter.setPen(QColor(200, 200, 200));
    for (int h = 0; h < viewPixHeight; h++)
    {
        for (int w = 0; w < viewPixWidth; w++)
        {
            if (yStart + h < yuvHeight && xStart + w < yuvWidth)
            {
                unsigned int y = 0;
                if (yuvDataBit <= 8)
                {
                    y = ((unsigned char *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }
                else if (yuvDataBit > 8 && yuvDataBit <= 16)
                {
                    y = ((unsigned short *)yuvDataPtr)[(yStart + h) * yuvWidth + (xStart + w)];
                }

                QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, paintPixValTopLeft.y() + h * 96 + 32, 64, 32);

                painter.drawText(pixValRect, Qt::AlignCenter, QString::asprintf("Y:%d", y));
            }
        }
    }
}

void ImageWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    if (pixMap == nullptr)
    {
        QSize curSize = size();
        QFont font = painter.font();
        font.setPixelSize(28);
        painter.setFont(font);

        qreal radius = qMin(curSize.height(), curSize.width()) / 16;
        QPen cusPen(Qt::CustomDashLine);
        cusPen.setWidth(6);
        cusPen.setColor(QColor(180, 180, 180));
        QVector<qreal> dashes{4, 4};
        cusPen.setDashPattern(dashes);
        painter.setPen(cusPen);
        painter.setRenderHint(QPainter::Antialiasing);

        QFontMetrics fm(painter.font());
        int textHeight = fm.height();
        int spacing = textHeight / 2;
        int totalHeight = textHeight * 3 + spacing * 2;
        int startY = (curSize.height() - totalHeight) / 2;

        QRect appearRect0 = painter.boundingRect(QRect(0, startY, curSize.width(), textHeight), Qt::AlignmentFlag::AlignHCenter, tr("drag image file here"));
        painter.drawText(appearRect0, tr("drag image file here"));
        
        QRect appearRect1 = painter.boundingRect(QRect(0, startY + textHeight + spacing, curSize.width(), textHeight), Qt::AlignmentFlag::AlignHCenter, tr("or"));
        painter.drawText(appearRect1, tr("or"));
        
        QRect appearRect2 = painter.boundingRect(QRect(0, startY + (textHeight + spacing) * 2, curSize.width(), textHeight), Qt::AlignmentFlag::AlignHCenter, tr("double click here"));
        painter.drawText(appearRect2, tr("double click here"));

        painter.drawRoundedRect(QRect(10, 10, curSize.width() - 14, curSize.height() - 14), radius, radius);
        return;
    }
    QRect imgRect(pixMap->rect());
    float scaleRatio = zoomList[zoomIdx];
    QRect widgetRect(0, 0, imgRect.width() * scaleRatio, imgRect.height() * scaleRatio);
    painter.drawImage(widgetRect, *pixMap, imgRect);

    // 鼠标已有绘制或者正在绘制过程中
    if (paintBegin || paintEnd)
    {
        QPen pen(penColor);
        pen.setWidth(penWidth);
        painter.setPen(pen);
        painter.drawRect(ptCodInfo.paintCoordinates[0].x(), ptCodInfo.paintCoordinates[0].y(),
        ptCodInfo.paintCoordinates[1].x() - ptCodInfo.paintCoordinates[0].x(), ptCodInfo.paintCoordinates[1].y() - ptCodInfo.paintCoordinates[0].y());
        // qDebug() << ptCodInfo.paintCoordinates[0].x() << ", " << ptCodInfo.paintCoordinates[0].y() << "; " << ptCodInfo.paintCoordinates[1].x() - ptCodInfo.paintCoordinates[0].x() << ", " << ptCodInfo.paintCoordinates[1].y() - ptCodInfo.paintCoordinates[0].y();
    }
    if (scaleRatio >= 96.0)
    {
        int sclRatio = int(scaleRatio);
        int layoutLeftMargin = parentWidget()->layout()->contentsMargins().left();
        int layoutTopMargin = parentWidget()->layout()->contentsMargins().top();
        int viewLeftPos = layoutLeftMargin + parentWidget()->geometry().left();
        viewLeftPos = viewLeftPos > 0 ? 0 : viewLeftPos;
        int viewTopPos = layoutTopMargin + parentWidget()->geometry().top();
        viewTopPos = viewTopPos > 0 ? 0 : viewTopPos;
        QPoint viewTopLeft(-viewLeftPos, -viewTopPos);

        QPoint viewTopLeftPix = viewTopLeft / sclRatio;
        int viewPixWidth = int((parentScroll->width() - parentScroll->verticalScrollBar()->width()) / sclRatio) + 1;
        int viewPixHeight = int((parentScroll->height() - parentScroll->horizontalScrollBar()->height()) / sclRatio) + 1;
        //        qDebug() << parentWidget()->geometry().topLeft() << viewTopLeftPix;
        //        qDebug() << viewPixWidth << viewPixHeight;

        QPoint paintPixValTopLeft = viewTopLeftPix * sclRatio;
        pixValPaintRect = QRectF(paintPixValTopLeft.x(), paintPixValTopLeft.y(), 96 * viewPixWidth, 96 * viewPixHeight);
        QFont font = painter.font();
        font.setPixelSize(18);
        painter.setFont(font);

        if (openedImgType == NORMAL_IMG)
        {
            paintBitMapPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
        }
        else if (openedImgType == RAW_IMG)
        {
            paintRawPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
        }
        else if (openedImgType == PNM_IMG)
        {
            paintPnmPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
        }
        else if (openedImgType == PGM_IMG)
        {
            paintPgmPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
        }
        else if (openedImgType == YUV_IMG)
        {
            if (yuvType == YuvType::YUV444_INTERLEAVE)
            {
                paintYuv444InterleavePixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV444_PLANAR)
            {
                paintYuv444PlanarPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV422_UYVY)
            {
                paintYuv422UYVYPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV422_YUYV)
            {
                paintYuv422YUYVPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV420_NV12)
            {
                paintYuv420NV12PixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV420_NV21)
            {
                paintYuv420NV21PixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV420P_YU12)
            {
                paintYuv420PYU12PixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV420P_YV12)
            {
                paintYuv420PYV12PixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
            else if (yuvType == YuvType::YUV400)
            {
                paintYuv400PixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            }
        }
        else if (openedImgType == RGB_IMG)
        {
            paintRgbPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
        }
    }
}

static bool pointInRectangle(const QPoint& in_pt, const QPoint& p0, const QPoint& p1)
{
    if(in_pt.x() >= qMin(p0.x(), p1.x()) && in_pt.x() < qMax(p0.x(), p1.x()))
    {
        if(in_pt.y() >= qMin(p0.y(), p1.y()) && in_pt.y() < qMax(p0.y(), p1.y()))
        {
            return true;
        }
    }
    return false;
}

void ImageWidget::mousePressEvent(QMouseEvent *event)
{
    if (pixMap == nullptr)
    {
        return;
    }
    if (event->button() == Qt::MouseButton::LeftButton && !paintBegin && mouseAction == MouseActionType::PAINT_ROI_ACTION)
    {
        paintBegin = true;
        paintEnd = false;
        ptCodInfo.paintCoordinates[0] = event->pos();
        float scale_ratio = zoomList[zoomIdx];
        if (scale_ratio >= 1.0)
        {
            if (ptCodInfo.paintCoordinates[0].x() % int(scale_ratio) > 0)
            {
                int newX = (ptCodInfo.paintCoordinates[0].x() / int(scale_ratio)) * int(scale_ratio);
                ptCodInfo.paintCoordinates[0].setX(newX);
            }
            if (ptCodInfo.paintCoordinates[0].y() % int(scale_ratio) > 0)
            {
                int newY = (ptCodInfo.paintCoordinates[0].y() / int(scale_ratio)) * int(scale_ratio);
                ptCodInfo.paintCoordinates[0].setY(newY);
            }
        }
        ptCodInfo.originPaintCoordinates[0].setX(ptCodInfo.paintCoordinates[0].x());
        ptCodInfo.originPaintCoordinates[0].setY(ptCodInfo.paintCoordinates[0].y());
        ptCodInfo.originScaleRatio = scale_ratio;
        emit inform_real_Pos(ptCodInfo.paintCoordinates[0] / scale_ratio, ptCodInfo.paintCoordinates[1] / scale_ratio);
    }
    else if (event->button() == Qt::MouseButton::LeftButton && mouseAction == MouseActionType::DRAG_IMG_ACTION)
    {
        imgDragStartPos = event->pos();
        doDragImg = true;
        setCursor(Qt::CursorShape::ClosedHandCursor);
    }
    else if(event->button() == Qt::MouseButton::RightButton && pixMap != nullptr)
    {
        if (paintEnd)
        {
            // 检查roi坐标是否构成一个rectangel
            if (ptCodInfo.paintCoordinates[0] != ptCodInfo.paintCoordinates[1])
            {
                // 如果鼠标点在roi范围内，弹出右键菜单
                QPoint cur_pos = event->pos();
                if (pointInRectangle(cur_pos, ptCodInfo.paintCoordinates[0], ptCodInfo.paintCoordinates[1]))
                {
                    rightMouseContextMenu.actions().at(0)->setEnabled(true);
                    rightMouseContextMenu.actions().at(1)->setEnabled(true);
                    rightMouseContextMenu.actions().at(3)->setEnabled(true);
                    rightMouseContextMenu.exec(event->globalPosition().toPoint());
                    return;
                }
            }
        }
        rightMouseContextMenu.actions().at(0)->setEnabled(false);
        rightMouseContextMenu.actions().at(1)->setEnabled(false);
        rightMouseContextMenu.actions().at(3)->setEnabled(false);
        rightMouseContextMenu.exec(event->globalPosition().toPoint());
    }
}

void ImageWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (pixMap == nullptr)
        return;
    if (event->button() == Qt::LeftButton && paintBegin && mouseAction == MouseActionType::PAINT_ROI_ACTION)
    {
        paintBegin = false;
        paintEnd = true;
        ptCodInfo.paintCoordinates[1] = event->pos();
        float scale_ratio = zoomList[zoomIdx];
        if (scale_ratio >= 1.0)
        {
            if (ptCodInfo.paintCoordinates[1].x() % int(scale_ratio) > 0)
            {
                int newX = ((ptCodInfo.paintCoordinates[1].x() / int(scale_ratio)) + 1) * int(scale_ratio);
                ptCodInfo.paintCoordinates[1].setX(newX);
            }
            if (ptCodInfo.paintCoordinates[1].y() % int(scale_ratio) > 0)
            {
                int newY = ((ptCodInfo.paintCoordinates[1].y() / int(scale_ratio)) + 1) * int(scale_ratio);
                ptCodInfo.paintCoordinates[1].setY(newY);
            }
        }
        ptCodInfo.originPaintCoordinates[1].setX(ptCodInfo.paintCoordinates[1].x());
        ptCodInfo.originPaintCoordinates[1].setY(ptCodInfo.paintCoordinates[1].y());
        ptCodInfo.originScaleRatio = scale_ratio;
        emit inform_real_Pos(ptCodInfo.paintCoordinates[0] / scale_ratio, ptCodInfo.paintCoordinates[1] / scale_ratio);
    }
    else if (event->button() == Qt::LeftButton && mouseAction == MouseActionType::DRAG_IMG_ACTION)
    {
        doDragImg = false;
        setCursor(Qt::ArrowCursor);
    }
}

void ImageWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (pixMap == nullptr)
    {
        return;
    }
    if (paintBegin)
    {
        ptCodInfo.paintCoordinates[1] = event->pos();
        float scale_ratio = zoomList[zoomIdx];
        if (scale_ratio >= 1.0)
        {
            if (ptCodInfo.paintCoordinates[1].x() % int(scale_ratio) > 0)
            {
                int newX = ((ptCodInfo.paintCoordinates[1].x() / int(scale_ratio)) + 1) * int(scale_ratio);
                ptCodInfo.paintCoordinates[1].setX(newX);
            }
            if (ptCodInfo.paintCoordinates[1].y() % int(scale_ratio) > 0)
            {
                int newY = ((ptCodInfo.paintCoordinates[1].y() / int(scale_ratio)) + 1) * int(scale_ratio);
                ptCodInfo.paintCoordinates[1].setY(newY);
            }
        }
        ptCodInfo.originPaintCoordinates[1].setX(ptCodInfo.paintCoordinates[1].x());
        ptCodInfo.originPaintCoordinates[1].setY(ptCodInfo.paintCoordinates[1].y());
        ptCodInfo.originScaleRatio = scale_ratio;
        emit inform_real_Pos(ptCodInfo.paintCoordinates[0] / scale_ratio, ptCodInfo.paintCoordinates[1] / scale_ratio);
        repaint();
    }
    if (doDragImg && pixMap != nullptr)
    {
        float scaleRatio = zoomList[zoomIdx];
        if (scaleRatio >= 96.0)
        {
            update(pixValPaintRect.toRect());
        }
        else
        {
            update(zoomTextRect.toRect());
        }
        imgDragEndPos = event->pos();
        emit inform_drag_img(imgDragStartPos, imgDragEndPos);
    }
}

void ImageWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    if (pixMap != nullptr)
    {
        return;
    }
    emit inform_open_file_selector();
}

void ImageWidget::wheelEvent(QWheelEvent *event)
{
    if (pixMap == nullptr)
        return;
    emit inform_change_master();
    int delta_y = event->angleDelta().y() / 120;
    if (delta_y > 0 && zoomIdx < ZOOM_LIST_LENGTH - 1)
    {
        processWheelZoom(event, 1);
    }
    else if (delta_y < 0 && zoomIdx > 0)
    {
        processWheelZoom(event, -1);
    }
    event->accept();
}

bool ImageWidget::event(QEvent *event)
{
#ifdef Q_OS_MACOS
    if (event->type() == QEvent::NativeGesture)
    {
        auto *gestureEvent = static_cast<QNativeGestureEvent *>(event);
        if (gestureEvent->gestureType() == Qt::BeginNativeGesture ||
            gestureEvent->gestureType() == Qt::EndNativeGesture)
        {
            nativeZoomRemainder = 0.0;
        }
        else if (gestureEvent->gestureType() == Qt::ZoomNativeGesture && pixMap != nullptr)
        {
            nativeZoomRemainder += gestureEvent->value();
            constexpr qreal zoomStepThreshold = 0.15;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const QPointF globalPosition = gestureEvent->globalPosition();
#else
            const QPointF globalPosition = gestureEvent->screenPos();
#endif
            const QPointF localPosition = mapFromGlobal(globalPosition.toPoint());
            while (nativeZoomRemainder >= zoomStepThreshold && zoomIdx < ZOOM_LIST_LENGTH - 1)
            {
                QWheelEvent syntheticEvent(localPosition, globalPosition, QPoint(), QPoint(0, 120),
                                            Qt::NoButton, gestureEvent->modifiers(), Qt::NoScrollPhase, false);
                wheelEvent(&syntheticEvent);
                nativeZoomRemainder -= zoomStepThreshold;
            }
            while (nativeZoomRemainder <= -zoomStepThreshold && zoomIdx > 0)
            {
                QWheelEvent syntheticEvent(localPosition, globalPosition, QPoint(), QPoint(0, -120),
                                            Qt::NoButton, gestureEvent->modifiers(), Qt::NoScrollPhase, false);
                wheelEvent(&syntheticEvent);
                nativeZoomRemainder += zoomStepThreshold;
            }
            if ((zoomIdx == ZOOM_LIST_LENGTH - 1 && nativeZoomRemainder > 0.0) ||
                (zoomIdx == 0 && nativeZoomRemainder < 0.0))
                nativeZoomRemainder = 0.0;
            event->accept();
            return true;
        }
    }
#endif
    return QWidget::event(event);
}

void ImageWidget::setPixmap(const QImage &image)
{
    releaseBuffer();
    pixMap = new QImage(image);
    normalDataPixMap = new QImage(image);
    openedImgType = NORMAL_IMG;
    rawBayerType = BayerPatternType::BAYER_UNKNOW;
    rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
    rawDataBit = 0;
    rawDataPtr = nullptr;
    pnmDataBit = 0;
    pnmDataPtr = nullptr;
    pgmDataBit = 0;
    pgmDataPtr = nullptr;
    yuvDataBit = 0;
    yuvDataPtr = nullptr;
    yuvType = YuvType::YUV_UNKNOW;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setPixmap() // jpg, jpeg, bmp, png, pnm, pgm, tiff
{
    if(imgName == nullptr)
    {
        return;
    }
    if (imgName->endsWith(".pgm", Qt::CaseInsensitive))
    {
        QFile input_f(*imgName);
        bool open_result = input_f.open(QIODevice::ReadOnly);
        if (!open_result)
        {
            QMessageBox::critical(this, "error", "failed to open portable gray image", QMessageBox::StandardButton::Ok);
            return;
        }
        QByteArray p5 = input_f.readLine();
        QByteArray w_h = input_f.readLine();
        QByteArray maxVal = input_f.readLine();
        if (p5 != QString("P5\n"))
        {
            QMessageBox::critical(this, "error", "no P5 flag detected in portable gray image", QMessageBox::StandardButton::Ok);
            input_f.close();
            return;
        }
        int maxPixVal = maxVal.toInt();
        auto width_height = w_h.split(' ');
        width_height.removeAll(QByteArray(nullptr));
        if (width_height.size() != 2)
        {
            input_f.close();
            return;
        }
        int pixSize = 2;
        if (maxPixVal <= 255)
        {
            pixSize = 1;
        }
        else if (maxPixVal > 255 && maxPixVal <= 65535)
        {
            pixSize = 2;
        }
        int bitDepth = 8;
        if (maxPixVal <= 255)
        {
            bitDepth = 8;
        }
        else if (maxPixVal > 255 && maxPixVal <= 1023)
        {
            bitDepth = 10;
        }
        else if (maxPixVal > 1023 && maxPixVal <= 4095)
        {
            bitDepth = 12;
        }
        else if (maxPixVal > 4095 && maxPixVal <= 16383)
        {
            bitDepth = 14;
        }
        else if (maxPixVal > 16383 && maxPixVal <= 65535)
        {
            bitDepth = 16;
        }

        int width = width_height[0].toInt();
        int height = width_height[1].toInt();
        releaseBuffer();

        unsigned char *buffer = new unsigned char[pixSize * width * height];
        pixMap = new QImage(width, height, QImage::Format_Grayscale8);
        input_f.read((char *)buffer, qint64(pixSize) * width * height);
        input_f.close();

        normalDataPixMap = new QImage(width, height, QImage::Format_Grayscale8);

        unsigned char *bufferShow = pixMap->bits();
        unsigned char *bufferShowBak = normalDataPixMap->bits();
        int bytesperline = pixMap->bytesPerLine();

        if (pixSize == 1)
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * bytesperline + j] = buffer[i * width + j];
                    bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                }
            }
        }
        else if (pixSize == 2)
        {
            unsigned short *buffer_us = (unsigned short *)buffer;
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    buffer_us[i * width + j] = ((buffer_us[i * width + j] & 0xff00) >> 8) | ((buffer_us[i * width + j] & 0x00ff) << 8);
                    bufferShow[i * bytesperline + j] = buffer_us[i * width + j] >> (bitDepth - 8);
                    bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                }
            }
        }

        rawDataPtr = nullptr;
        rawDataBit = 0;
        rawBayerType = BayerPatternType::BAYER_UNKNOW;
        rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
        yuvDataBit = 0;
        yuvDataPtr = nullptr;
        yuvType = YuvType::YUV_UNKNOW;
        pnmDataPtr = nullptr;
        pnmDataBit = 0;
        openedImgType = PGM_IMG;
        pgmDataPtr = buffer;
        pgmDataBit = bitDepth;

        resize(pixMap->size() * zoomList[zoomIdx]);
        repaint();
    }
    else if (imgName->endsWith(".pnm", Qt::CaseInsensitive))
    {
        bool isGray = false;
        QFile input_f(*imgName);
        bool open_result = input_f.open(QIODevice::ReadOnly);
        if (!open_result)
        {
            QMessageBox::critical(this, "error", "failed to open pnm image", QMessageBox::StandardButton::Ok);
            return;
        }
        QByteArray p6 = input_f.readLine();
        QByteArray w_h = input_f.readLine();
        QByteArray maxVal = input_f.readLine();
        if (p6 != QString("P6\n") && p6 != QString("P5\n"))
        {
            QMessageBox::critical(this, "error", "only color & gray pnm format supported", QMessageBox::StandardButton::Ok);
            input_f.close();
            return;
        }
        if (p6 == QString("P5\n"))
        {
            isGray = true;
        }
        int maxPixVal = maxVal.toInt();
        auto width_height = w_h.split(' ');
        width_height.removeAll(QByteArray(nullptr));
        if (width_height.size() != 2)
        {
            input_f.close();
            return;
        }

        int pixSize = 2;
        if (maxPixVal <= 255)
        {
            pixSize = 1;
        }
        else if (maxPixVal > 255 && maxPixVal <= 65535)
        {
            pixSize = 2;
        }

        int bitDepth = 8;
        if (maxPixVal <= 255)
        {
            bitDepth = 8;
        }
        else if (maxPixVal > 255 && maxPixVal <= 1023)
        {
            bitDepth = 10;
        }
        else if (maxPixVal > 1023 && maxPixVal <= 4095)
        {
            bitDepth = 12;
        }
        else if (maxPixVal > 4095 && maxPixVal <= 16383)
        {
            bitDepth = 14;
        }
        else if (maxPixVal > 16383 && maxPixVal <= 65535)
        {
            bitDepth = 16;
        }

        int width = width_height[0].toInt();
        int height = width_height[1].toInt();

        releaseBuffer();

        unsigned char *buffer = nullptr;
        if (isGray)
        {
            buffer = new unsigned char[pixSize * width * height];
            pixMap = new QImage(width, height, QImage::Format_Grayscale8);
            input_f.read((char *)buffer, qint64(pixSize) * width * height);
            input_f.close();

            normalDataPixMap = new QImage(width, height, QImage::Format_Grayscale8);

            int bytesperline = pixMap->bytesPerLine();
            unsigned char *bufferShow = pixMap->bits();
            unsigned char *bufferShowBak = normalDataPixMap->bits();

            if (pixSize == 1)
            {
                for (qint64 i = 0; i < height; i++)
                {
                    for (qint64 j = 0; j < width; j++)
                    {
                        bufferShow[i * bytesperline + j] = buffer[i * width + j];
                        bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                    }
                }
            }
            else if (pixSize == 2)
            {
                unsigned short *buffer_us = (unsigned short *)buffer;
                for (qint64 i = 0; i < height; i++)
                {
                    for (qint64 j = 0; j < width; j++)
                    {
                        buffer_us[i * width + j] = ((buffer_us[i * width + j] & 0xff00) >> 8) | ((buffer_us[i * width + j] & 0x00ff) << 8);
                        bufferShow[i * bytesperline + j] = buffer_us[i * width + j] >> (bitDepth - 8);
                        bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                    }
                }
            }
        }
        else
        {
            buffer = new unsigned char[pixSize * width * height * 3];
            pixMap = new QImage(width, height, QImage::Format_RGB888);
            input_f.read((char *)buffer, qint64(pixSize) * width * height * 3);
            input_f.close();

            normalDataPixMap = new QImage(width, height, QImage::Format_RGB888);

            int bytesperline = pixMap->bytesPerLine();
            unsigned char *bufferShow = pixMap->bits();
            unsigned char *bufferShowBak = normalDataPixMap->bits();

            if (pixSize == 1)
            {
                for (qint64 i = 0; i < height; i++)
                {
                    for (qint64 j = 0; j < width * 3; j++)
                    {
                        bufferShow[i * bytesperline + j] = buffer[i * width * 3 + j];
                        bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                    }
                }
            }
            else if (pixSize == 2)
            {
                unsigned short *buffer_us = (unsigned short *)buffer;
                for (qint64 i = 0; i < height; i++)
                {
                    for (qint64 j = 0; j < width * 3; j++)
                    {
                        buffer_us[i * width * 3 + j] = ((buffer_us[i * width * 3 + j] & 0xff00) >> 8) | ((buffer_us[i * width * 3 + j] & 0x00ff) << 8);
                        bufferShow[i * bytesperline + j] = buffer_us[i * width * 3 + j] >> (bitDepth - 8);
                        bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
                    }
                }
            }
        }

        rawDataPtr = nullptr;
        rawDataBit = 0;
        rawBayerType = BayerPatternType::BAYER_UNKNOW;
        rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
        yuvDataBit = 0;
        yuvDataPtr = nullptr;
        yuvType = YuvType::YUV_UNKNOW;
        openedImgType = PNM_IMG;
        pnmDataPtr = buffer;
        pnmDataBit = bitDepth;
        pgmDataPtr = nullptr;
        pgmDataBit = 0;

        resize(pixMap->size() * zoomList[zoomIdx]);
        repaint();
    }
    else if (imgName->endsWith(".heic", Qt::CaseInsensitive))
    {
        // Load HEIC image using libheif
        heif_context *ctx = heif_context_alloc();
        if (!ctx)
        {
            QString t = QString("Failed to allocate heif context for ") + *imgName;
            QMessageBox::information(this, tr("error"), t, QMessageBox::StandardButton::Ok);
            return;
        }

        heif_error error = heif_context_read_from_file(ctx, imgName->toUtf8().constData(), nullptr);
        if (error.code != heif_error_Ok)
        {
            QString t = QString("Failed to read HEIC file: ") + *imgName + QString("\nError: ") + error.message;
            QMessageBox::information(this, tr("error"), t, QMessageBox::StandardButton::Ok);
            heif_context_free(ctx);
            return;
        }

        heif_image_handle *handle;
        error = heif_context_get_primary_image_handle(ctx, &handle);
        if (error.code != heif_error_Ok)
        {
            QString t = QString("Failed to get primary image handle from ") + *imgName;
            QMessageBox::information(this, tr("error"), t, QMessageBox::StandardButton::Ok);
            heif_context_free(ctx);
            return;
        }

        int width = heif_image_handle_get_width(handle);
        int height = heif_image_handle_get_height(handle);
        heif_colorspace csp = heif_colorspace::heif_colorspace_undefined;
        heif_chroma cch = heif_chroma::heif_chroma_undefined;
        heif_image_handle_get_preferred_decoding_colorspace(handle, &csp, &cch);
        releaseBuffer();

        // Decode HEIC image to RGB format
        heif_image *img;
        heif_decoding_options *options = heif_decoding_options_alloc();
        error = heif_decode_image(handle, &img, csp, cch, options);
        heif_decoding_options_free(options);
        if (error.code != heif_error_Ok)
        {
            QString t = QString("Failed to decode HEIC image: ") + *imgName + QString("\nError: ") + error.message;
            QMessageBox::information(this, tr("error"), t, QMessageBox::StandardButton::Ok);
            heif_image_handle_release(handle);
            heif_context_free(ctx);
            return;
        }

        // Get image data
        int stride_y, stride_cb, stride_cr;
        const uint8_t* data_y = heif_image_get_plane_readonly(img, heif_channel_Y, &stride_y);
        const uint8_t* data_cb = heif_image_get_plane_readonly(img, heif_channel_Cb, &stride_cb);
        const uint8_t* data_cr = heif_image_get_plane_readonly(img, heif_channel_Cr, &stride_cr);
        if (!data_y || !data_cb || !data_cr)
        {
            QString t = QString("Failed to get HEIC image data from ") + *imgName;
            QMessageBox::information(this, tr("error"), t, QMessageBox::StandardButton::Ok);
            heif_image_release(img);
            heif_image_handle_release(handle);
            heif_context_free(ctx);
            return;
        }

        // Create QImage and fill with HEIC data
        pixMap = new QImage(width, height, QImage::Format_RGB888);
        normalDataPixMap = new QImage(width, height, QImage::Format_RGB888);

        int bytesperline = pixMap->bytesPerLine();
        unsigned char *bufferShow = pixMap->bits();
        unsigned char *bufferShowBak = normalDataPixMap->bits();

        if(cch == heif_chroma::heif_chroma_420)
        {
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShow, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV420, bytesperline / 3);
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShowBak, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV420, bytesperline / 3);
        }
        else if(cch == heif_chroma::heif_chroma_422)
        {
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShow, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV422, bytesperline / 3);
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShowBak, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV422, bytesperline / 3);
        }
        else if(cch == heif_chroma::heif_chroma_444)
        {
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShow, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV444, bytesperline / 3);
            convertYUV2RGB888(data_y, data_cb, data_cr, bufferShowBak, 8, stride_y, stride_cb, stride_cr, width, height, YuvRatioType::UV444, bytesperline / 3);
        }
        // Copy HEIC data to QImage buffer
        /* for (int i = 0; i < height; i++)
        {
            for (int j = 0; j < width * 3; j++)
            {
                bufferShow[i * bytesperline + j] = heif_data[i * stride + j];
                bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
            }
        } */

        // Clean up heif resources
        heif_image_release(img);
        heif_image_handle_release(handle);
        heif_context_free(ctx);

        openedImgType = NORMAL_IMG;
        rawBayerType = BayerPatternType::BAYER_UNKNOW;
        rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
        rawDataBit = 0;
        rawDataPtr = nullptr;
        pnmDataBit = 0;
        pnmDataPtr = nullptr;
        pgmDataBit = 0;
        pgmDataPtr = nullptr;
        yuvDataBit = 0;
        yuvDataPtr = nullptr;
        yuvType = YuvType::YUV_UNKNOW;

        resize(pixMap->size() * zoomList[zoomIdx]);
        repaint();
    }
    else
    {
        releaseBuffer();
        pixMap = new QImage(*imgName);
        normalDataPixMap = new QImage(*pixMap);
        openedImgType = NORMAL_IMG;
        rawBayerType = BayerPatternType::BAYER_UNKNOW;
        rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
        rawDataBit = 0;
        rawDataPtr = nullptr;
        pnmDataBit = 0;
        pnmDataPtr = nullptr;
        pgmDataBit = 0;
        pgmDataPtr = nullptr;
        yuvDataBit = 0;
        yuvDataPtr = nullptr;
        yuvType = YuvType::YUV_UNKNOW;

        resize(pixMap->size() * zoomList[zoomIdx]);
        repaint();
    }
}

static void decompress10BitData(uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    int inputSize = width * height * 10 / 8;
    // int outputSize = width * height;

    for (int i = 0, j = 0; i < inputSize; i += 5, j += 4)
    {
        outputData[j + 0] = (((uint16_t)(inputData[i + 1] & 0x03)) << 8) | (uint16_t)inputData[i + 0];
        outputData[j + 1] = (((uint16_t)(inputData[i + 2] & 0x0f)) << 6) | (uint16_t)((inputData[i + 1] & 0xfc) >> 2);
        outputData[j + 2] = (((uint16_t)(inputData[i + 3] & 0x3f)) << 4) | (uint16_t)((inputData[i + 2] & 0xf0) >> 4);
        outputData[j + 3] = (((uint16_t)(inputData[i + 4] & 0xff)) << 2) | (uint16_t)((inputData[i + 3] & 0xc0) >> 6);
    }
}

static void decompress12BitData(uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    int inputSize = width * height * 12 / 8;
    // int outputSize = width * height;

    for (int i = 0, j = 0; i < inputSize; i += 3, j += 2)
    {
        outputData[j + 0] = (((uint16_t)(inputData[i + 1] & 0x0f)) << 8) | (uint16_t)inputData[i + 0];
        outputData[j + 1] = (((uint16_t)(inputData[i + 2] & 0xff)) << 4) | (uint16_t)((inputData[i + 1] & 0xf0) >> 4);
    }
}

static void decompress14BitData(uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    int inputSize = width * height * 14 / 8;
    // int outputSize = width * height;

    for (int i = 0, j = 0; i < inputSize; i += 7, j += 4)
    {
        outputData[j + 0] = (((uint16_t)(inputData[i + 1] & 0x3f)) << 8) | (uint16_t)inputData[i + 0];
        outputData[j + 1] = (((uint16_t)(inputData[i + 3] & 0x0f)) << 10) | (((uint16_t)(inputData[i + 2] & 0xff)) << 2) | (uint16_t)((inputData[i + 1] & 0xc0) >> 6);
        outputData[j + 2] = (((uint16_t)(inputData[i + 5] & 0x03)) << 12) | (((uint16_t)(inputData[i + 4] & 0xff)) << 4) | (uint16_t)((inputData[i + 3] & 0xf0) >> 4);
        outputData[j + 3] = (((uint16_t)(inputData[i + 6] & 0xff)) << 6) | (uint16_t)((inputData[i + 5] & 0xfc) >> 2);
    }
}

void ImageWidget::setPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height) // raw
{
    if(imgName == nullptr)
    {
        return;
    }

    int pixSize = 2;
    if (bitDepth <= 8)
    {
        pixSize = 1;
    }
    else if (bitDepth > 8 && bitDepth <= 16)
    {
        pixSize = 2;
    }
    else if (bitDepth > 16 && bitDepth <= 32)
    {
        pixSize = 4;
    }
    QFile rawFile(*imgName);
    if (!rawFile.open(QIODevice::ReadOnly))
    {
        QMessageBox::critical(this, "error", "failed to open raw image", QMessageBox::StandardButton::Ok);
        return;
    }

    releaseBuffer();

    const qint64 raw_buffer_length = static_cast<qint64>(pixSize) * width * height;
    const qint64 compact_buffer_length = (static_cast<qint64>(bitDepth) * width * height + 7) / 8;
    unsigned char *buffer = new unsigned char[raw_buffer_length];
    unsigned char *compact_buffer = compact ? new unsigned char[compact_buffer_length] : nullptr;

    pixMap = new QImage(width, height, QImage::Format_Grayscale8);
    unsigned char *bufferShow = pixMap->bits();

    if (compact)
        rawFile.read((char *)compact_buffer, compact_buffer_length);
    else
        rawFile.read((char *)buffer, raw_buffer_length);
    rawFile.close();

    if (compact) // 目前只有10,12,14 bit raw有compact
    {
        if (bitDepth != 10 && bitDepth != 12 && bitDepth != 14)
        {
            throw std::runtime_error("compact raw only support 10/12/14 bit!");
        }

        if (bitDepth == 10)
        {
            decompress10BitData(compact_buffer, width, height, (uint16_t *)buffer);
        }
        else if (bitDepth == 12)
        {
            decompress12BitData(compact_buffer, width, height, (uint16_t *)buffer);
        }
        else if (bitDepth == 14)
        {
            decompress14BitData(compact_buffer, width, height, (uint16_t *)buffer);
        }
        if (compact_buffer)
            delete[] compact_buffer;
    }

    int buffer_show_width = pixMap->bytesPerLine();
    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width; j++)
            {
                bufferShow[i * buffer_show_width + j] = buffer[i * width + j];
            }
        }
    }
    else if (pixSize == 2)
    {
        unsigned short *buffer_us = (unsigned short *)buffer;
        if (order == RAW_BIG_ENDIAN)
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3((((buffer_us[i * width + j] & 0x00ff) << 8) | ((buffer_us[i * width + j] & 0xff00) >> 8)) >> (bitDepth - 8), 0, 255);
                }
            }
        }
        else
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3(buffer_us[i * width + j] >> (bitDepth - 8), 0, 255);
                }
            }
        }
    }
    else if (pixSize == 4)
    {
        unsigned int *buffer_ui = (unsigned int *)buffer;
        if (order == RAW_BIG_ENDIAN)
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3((((buffer_ui[i * width + j] & 0x000000ffU) << 24) | ((buffer_ui[i * width + j] & 0x0000ff00U) << 8) | ((buffer_ui[i * width + j] & 0x00ff0000U) >> 8) | ((buffer_ui[i * width + j] & 0xff000000U) >> 24)) >> (bitDepth - 8), 0, 255);
                }
            }
        }
        else
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3(buffer_ui[i * width + j] >> (bitDepth - 8), 0, 255);
                }
            }
        }
    }

    rawDataPtr = buffer;
    rawDataBit = bitDepth;
    rawBayerType = by;
    rawByteOrderType = order;
    openedImgType = RAW_IMG;
    pnmDataPtr = nullptr;
    pnmDataBit = 0;
    pgmDataPtr = nullptr;
    pgmDataBit = 0;
    yuvDataBit = 0;
    yuvDataPtr = nullptr;
    normalDataPixMap = nullptr;
    yuvType = YuvType::YUV_UNKNOW;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setDngRawPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height, const uint8_t* raw_buffer)
{
    if(imgName == nullptr)
    {
        return;
    }
    releaseBuffer();

    int pixSize = 2; // dng store one pix in 2 byte
    qint64 raw_buffer_length = pixSize * width * height;
    unsigned char *buffer = new unsigned char[raw_buffer_length];

    pixMap = new QImage(width, height, QImage::Format_Grayscale8);
    unsigned char *bufferShow = pixMap->bits();

    memcpy(buffer, raw_buffer, raw_buffer_length);

    int buffer_show_width = pixMap->bytesPerLine();
    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width; j++)
            {
                bufferShow[i * buffer_show_width + j] = buffer[i * width + j];
            }
        }
    }
    else if (pixSize == 2)
    {
        unsigned short *buffer_us = (unsigned short *)buffer;
        if (order == RAW_BIG_ENDIAN)
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3((((buffer_us[i * width + j] & 0x00ff) << 8) | ((buffer_us[i * width + j] & 0xff00) >> 8)) >> (bitDepth - 8), 0, 255);
                }
            }
        }
        else
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3(buffer_us[i * width + j] >> (bitDepth - 8), 0, 255);
                }
            }
        }
    }
    else if (pixSize == 4)
    {
        unsigned int *buffer_ui = (unsigned int *)buffer;
        if (order == RAW_BIG_ENDIAN)
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3((((buffer_ui[i * width + j] & 0x000000ffU) << 24) | ((buffer_ui[i * width + j] & 0x0000ff00U) << 8) | ((buffer_ui[i * width + j] & 0x00ff0000U) >> 8) | ((buffer_ui[i * width + j] & 0xff000000U) >> 24)) >> (bitDepth - 8), 0, 255);
                }
            }
        }
        else
        {
            for (qint64 i = 0; i < height; i++)
            {
                for (qint64 j = 0; j < width; j++)
                {
                    bufferShow[i * buffer_show_width + j] = CLIP3(buffer_ui[i * width + j] >> (bitDepth - 8), 0, 255);
                }
            }
        }
    }

    rawDataPtr = buffer;
    rawDataBit = bitDepth;
    rawBayerType = by;
    rawByteOrderType = order;
    openedImgType = RAW_IMG;
    pnmDataPtr = nullptr;
    pnmDataBit = 0;
    pgmDataPtr = nullptr;
    pgmDataBit = 0;
    yuvDataBit = 0;
    yuvDataPtr = nullptr;
    normalDataPixMap = nullptr;
    yuvType = YuvType::YUV_UNKNOW;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setDngPnmPixmap(int bitDepth, int width, int height, const uint8_t* rgb_buffer)
{
    if(imgName == nullptr)
    {
        return;
    }
    releaseBuffer();

    int pixSize = 2; // dng store one pix in 2 byte
    qint64 raw_buffer_length = pixSize * width * height;

    unsigned char* buffer = new unsigned char[pixSize * width * height * 3];
    memcpy(buffer, rgb_buffer, pixSize * width * height * 3);
    pixMap = new QImage(width, height, QImage::Format_RGB888);
    normalDataPixMap = new QImage(width, height, QImage::Format_RGB888);

    int bytesperline = pixMap->bytesPerLine();
    unsigned char *bufferShow = pixMap->bits();
    unsigned char *bufferShowBak = normalDataPixMap->bits();

    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width * 3; j++)
            {
                bufferShow[i * bytesperline + j] = buffer[i * width * 3 + j];
                bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
            }
        }
    }
    else if (pixSize == 2)
    {
        unsigned short *buffer_us = (unsigned short *)buffer;
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width * 3; j++)
            {
                // buffer_us[i * width * 3 + j] = ((buffer_us[i * width * 3 + j] & 0xff00) >> 8) | ((buffer_us[i * width * 3 + j] & 0x00ff) << 8);
                bufferShow[i * bytesperline + j] = buffer_us[i * width * 3 + j] >> (bitDepth - 8);
                bufferShowBak[i * bytesperline + j] = bufferShow[i * bytesperline + j];
            }
        }
    }

    rawDataPtr = nullptr;
    rawDataBit = 0;
    rawBayerType = BayerPatternType::BAYER_UNKNOW;
    rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
    yuvDataBit = 0;
    yuvDataPtr = nullptr;
    yuvType = YuvType::YUV_UNKNOW;
    openedImgType = PNM_IMG;
    pnmDataPtr = buffer;
    pnmDataBit = bitDepth;
    pgmDataPtr = nullptr;
    pgmDataBit = 0;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setRgbPixmap(int bitDepth, int width, int height, int pixSize) // rgb: 8bit->1byte, >8bit->2byte LSB aligned little-endian
{
    if(imgName == nullptr)
    {
        return;
    }

    const qint64 total_size = static_cast<qint64>(pixSize) * width * height * 3;

    QFile rgbFile(*imgName);
    if (!rgbFile.open(QIODevice::ReadOnly))
    {
        QMessageBox::critical(this, "error", "failed to open rgb image", QMessageBox::StandardButton::Ok);
        return;
    }

    releaseBuffer();

    unsigned char *buffer = new unsigned char[total_size];
    pixMap = new QImage(width, height, QImage::Format_RGB888);
    int bytesperline = pixMap->bytesPerLine();
    unsigned char *bufferShow = pixMap->bits();

    rgbFile.read((char *)buffer, total_size);
    rgbFile.close();

    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width * 3; j++)
            {
                bufferShow[i * bytesperline + j] = buffer[i * width * 3 + j];
            }
        }
    }
    else // 2 bytes per component, LSB aligned, little-endian
    {
        unsigned short *buffer_us = (unsigned short *)buffer;
        for (qint64 i = 0; i < height; i++)
        {
            for (qint64 j = 0; j < width * 3; j++)
            {
                bufferShow[i * bytesperline + j] = buffer_us[i * width * 3 + j] >> (bitDepth - 8);
            }
        }
    }

    rawDataPtr = nullptr;
    rawDataBit = 0;
    rawBayerType = BAYER_UNKNOW;
    rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
    pnmDataPtr = nullptr;
    pnmDataBit = 0;
    pgmDataPtr = nullptr;
    pgmDataBit = 0;
    yuvDataPtr = nullptr;
    yuvDataBit = 0;
    yuvType = YUV_UNKNOW;
    rgbDataPtr = buffer;
    rgbDataBit = bitDepth;
    openedImgType = RGB_IMG;
    normalDataPixMap = nullptr;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setPixmap(YuvType tp, int bitDepth, int width, int height, int pixSize) // yuv
{
    if(imgName == nullptr)
    {
        return;
    }

    const qint64 pixelCount = static_cast<qint64>(width) * height;
    qint64 total_size = 0;

    if (tp == YUV444_INTERLEAVE || tp == YUV444_PLANAR)
    {
        total_size = static_cast<qint64>(pixSize) * pixelCount * 3;
    }
    else if (tp == YUV422_UYVY || tp == YUV422_YUYV || tp == YUV422_UYVY_AS1 || tp == YUV422_YUYV_AS1)
    {
        total_size = static_cast<qint64>(pixSize) * pixelCount * 2;
    }
    else if (tp == YUV420_NV12 || tp == YUV420_NV21 || tp == YUV420P_YU12 || tp == YUV420P_YV12)
    {
        total_size = static_cast<qint64>(pixSize) * pixelCount * 3 / 2;
    }
    else if (tp == YUV400)
    {
        total_size = static_cast<qint64>(pixSize) * pixelCount;
    }

    QFile yuvFile(*imgName);
    if (!yuvFile.open(QIODevice::ReadOnly))
    {
        QMessageBox::critical(this, "error", "failed to open yuv image", QMessageBox::StandardButton::Ok);
        return;
    }

    releaseBuffer();

    unsigned char *buffer = new unsigned char[total_size];
    pixMap = new QImage(width, height, QImage::Format_RGB888);
    int entirpixperline = pixMap->bytesPerLine() / 3;
    unsigned char *bufferShow = pixMap->bits();

    yuvFile.read((char *)buffer, total_size);
    yuvFile.close();

    convertYUV2RGB888(buffer, bufferShow, bitDepth, width, height, tp, entirpixperline);

    rawDataPtr = nullptr;
    rawDataBit = 0;
    rawBayerType = BAYER_UNKNOW;
    rawByteOrderType = ByteOrderType::RAW_LITTLE_ENDIAN;
    openedImgType = YUV_IMG;
    pnmDataPtr = nullptr;
    pnmDataBit = 0;
    pgmDataPtr = nullptr;
    pgmDataBit = 0;
    yuvDataBit = bitDepth;
    yuvDataPtr = buffer;
    yuvType = tp;
    normalDataPixMap = nullptr;

    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::zoomIn(int newZoomIdx)
{
    if (newZoomIdx <= ZOOM_LIST_LENGTH - 1)
    {
        float oldScaleRatio = ptCodInfo.originScaleRatio;
        this->zoomIdx = newZoomIdx;
        float scaleRatio = zoomList[this->zoomIdx];
        ptCodInfo.paintCoordinates[0] = ptCodInfo.originPaintCoordinates[0] * scaleRatio / oldScaleRatio;
        ptCodInfo.paintCoordinates[1] = ptCodInfo.originPaintCoordinates[1] * scaleRatio / oldScaleRatio;

        if (pixMap != nullptr)
        {
            QSize originSize = pixMap->size();
            resize(originSize * scaleRatio);
        }
    }
}

void ImageWidget::zoomOut(int newZoomIdx)
{
    if (newZoomIdx >= 0)
    {
        float oldScaleRatio = ptCodInfo.originScaleRatio;
        this->zoomIdx = newZoomIdx;
        float scaleRatio = zoomList[this->zoomIdx];
        ptCodInfo.paintCoordinates[0] = ptCodInfo.originPaintCoordinates[0] * scaleRatio / oldScaleRatio;
        ptCodInfo.paintCoordinates[1] = ptCodInfo.originPaintCoordinates[1] * scaleRatio / oldScaleRatio;

        if (pixMap != nullptr)
        {
            QSize originSize = pixMap->size();
            resize(originSize * scaleRatio);
        }
    }
}

void ImageWidget::processWheelZoom(QWheelEvent *event, int zoomDelta)
{
    int margin_left = 0, margin_top = 0, margin_right = 0, margin_bottom = 0;
    parentScroll->widget()->layout()->getContentsMargins(&margin_left, &margin_top, &margin_right, &margin_bottom);
    //    qDebug() << "old margin(l, t, r, b) " << margin_left << margin_top << margin_right << margin_bottom;

    int scrollAreaClientWidth = parentScroll->width() - parentScroll->horizontalScrollBar()->height();
    int scrollAreaClientHeight = parentScroll->height() - parentScroll->verticalScrollBar()->width();
    //    qDebug() << "old hv scroll client width/height " <<  scrollAreaClientWidth << scrollAreaClientHeight;

    //    qDebug() << "old hv scroll bar value " <<  parentScroll->horizontalScrollBar()->value() << parentScroll->verticalScrollBar()->value();
#if QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
    QPointF img_pt = event->posF();
#else
    QPointF img_pt = event->position(); // imageWidget coordinate
#endif

    float oldScaleRatio = zoomList[zoomIdx];
    int pix_ind_x = img_pt.x() / oldScaleRatio; // real pix coordinate
    int pix_ind_y = img_pt.y() / oldScaleRatio;
    //    qDebug() << "pixel coordinate pos:" << pix_ind_x << pix_ind_y;

    int scrollArea_ind_x = img_pt.toPoint().x() + margin_left - parentScroll->horizontalScrollBar()->value(); // scroll area coordinate
    int scrollArea_ind_y = img_pt.toPoint().y() + margin_top - parentScroll->verticalScrollBar()->value();

    //    qDebug() << "scroll area coordinate pos:" << scrollArea_ind_x << scrollArea_ind_y;

    zoomIdx += zoomDelta;
    zoomIdx = zoomIdx < 0 ? 0 : zoomIdx;
    zoomIdx = zoomIdx > ZOOM_LIST_LENGTH - 1 ? ZOOM_LIST_LENGTH - 1 : zoomIdx;
    float scaleRatio = zoomList[zoomIdx];
    float originPtSclRatio = ptCodInfo.originScaleRatio;
    ptCodInfo.paintCoordinates[0] = ptCodInfo.originPaintCoordinates[0] * scaleRatio / originPtSclRatio;
    ptCodInfo.paintCoordinates[1] = ptCodInfo.originPaintCoordinates[1] * scaleRatio / originPtSclRatio;

    QSize originSize = pixMap->size();

    int new_img_pt_x = pix_ind_x * scaleRatio; // img widget coordinate
    int new_img_pt_y = pix_ind_y * scaleRatio;

    int new_container_x = new_img_pt_x + margin_left; // container coordinate
    int new_container_y = new_img_pt_y + margin_top;

    //    qDebug() << "new container coordinate pos:" << new_container_x << new_container_y;

    int hscrollbar_value = new_container_x - scrollArea_ind_x;
    int vscrollbar_value = new_container_y - scrollArea_ind_y;

    if (hscrollbar_value < 0)
    {
        margin_left = margin_left - hscrollbar_value;
        hscrollbar_value = 0;
    }
    if (vscrollbar_value < 0)
    {
        margin_top = margin_top - vscrollbar_value;
        vscrollbar_value = 0;
    }

    //    qDebug() << "h v scrollbar: " << hscrollbar_value << vscrollbar_value;

    if (originSize.height() * scaleRatio + margin_top + margin_bottom < scrollAreaClientHeight)
    {
        margin_bottom = scrollAreaClientHeight - originSize.height() * scaleRatio - margin_top;
    }
    if (originSize.width() * scaleRatio + margin_left + margin_right < scrollAreaClientWidth)
    {
        margin_right = scrollAreaClientWidth - originSize.width() * scaleRatio - margin_left;
    }

    if (originSize.height() * scaleRatio + margin_top + margin_bottom > scrollAreaClientHeight)
    {
        margin_bottom = scrollAreaClientHeight - originSize.height() * scaleRatio - margin_top;
        margin_bottom = margin_bottom < 0 ? 0 : margin_bottom;
    }
    if (margin_left + margin_right + originSize.width() * scaleRatio > scrollAreaClientWidth)
    {
        margin_right = scrollAreaClientWidth - originSize.width() * scaleRatio - margin_left;
        margin_right = margin_right < 0 ? 0 : margin_right;
    }

    //    qDebug() << "new margin(l, t, r, b) " << margin_left << margin_top << margin_right << margin_bottom;
    if (vscrollbar_value > 0 && (vscrollbar_value + scrollAreaClientHeight) > (originSize.height() * scaleRatio + margin_top + margin_bottom))
    {
        margin_bottom = (vscrollbar_value + scrollAreaClientHeight) - (originSize.height() * scaleRatio + margin_top);
    }
    if (hscrollbar_value > 0 && (hscrollbar_value + scrollAreaClientWidth) > (originSize.width() * scaleRatio + margin_left + margin_right))
    {
        margin_right = (hscrollbar_value + scrollAreaClientWidth) - (originSize.width() * scaleRatio + margin_left);
    }

    if (hscrollbar_value > margin_left && originSize.width() * scaleRatio > scrollAreaClientWidth)
    {
        hscrollbar_value -= margin_left;
        margin_left = 0;
    }
    if (vscrollbar_value > margin_top && originSize.height() * scaleRatio > scrollAreaClientHeight)
    {
        vscrollbar_value -= margin_top;
        margin_top = 0;
    }

    parentScroll->widget()->resize(originSize * scaleRatio + QSize(margin_left + margin_right, margin_top + margin_bottom));
    parentScroll->widget()->layout()->setContentsMargins(margin_left, margin_top, margin_right, margin_bottom);
    parentScroll->horizontalScrollBar()->setValue(hscrollbar_value);
    parentScroll->verticalScrollBar()->setValue(vscrollbar_value);

    resize(originSize * scaleRatio);

    if (zoomDelta > 0)
    {
        emit inform_zoom_in(zoomIdx);
    }
    else
    {
        emit inform_zoom_out(zoomIdx);
    }
}

void ImageWidget::releaseBuffer()
{
    if (pixMap != nullptr)
    {
        delete pixMap;
        pixMap = nullptr;
    }
    if (normalDataPixMap != nullptr)
    {
        delete normalDataPixMap;
        normalDataPixMap = nullptr;
    }
    if (rawDataPtr != nullptr)
    {
        delete[] rawDataPtr;
        rawDataPtr = nullptr;
    }
    if (pnmDataPtr != nullptr)
    {
        delete[] pnmDataPtr;
        pnmDataPtr = nullptr;
    }
    if (pgmDataPtr != nullptr)
    {
        delete[] pgmDataPtr;
        pgmDataPtr = nullptr;
    }
    if (yuvDataPtr != nullptr)
    {
        delete[] yuvDataPtr;
        yuvDataPtr = nullptr;
    }
    if (rgbDataPtr != nullptr)
    {
        delete[] rgbDataPtr;
        rgbDataPtr = nullptr;
    }
}

void ImageWidget::acceptImgFromOther(const ImageWidget *other)
{
    pixMapBak = pixMap;
    normalDataPixMapBak = normalDataPixMap; 
    rawDataPtrBak = rawDataPtr;
    rawDataBitBak = rawDataBit;
    pnmDataPtrBak = pnmDataPtr;
    pnmDataBitBak = pnmDataBit;
    pgmDataPtrBak = pgmDataPtr;
    pgmDataBitBak = pgmDataBit;
    yuvDataPtrBak = yuvDataPtr;
    yuvDataBitBak = yuvDataBit;
    rgbDataPtrBak = rgbDataPtr;
    rgbDataBitBak = rgbDataBit;
    rawBayerTypeBak = rawBayerType;
    rawByteOrderTypeBak = rawByteOrderType;
    yuvTypeBak = yuvType;
    openedImgTypeBak = openedImgType;

    pixMap = other->pixMap;
    normalDataPixMap = other->normalDataPixMap;
    rawDataPtr = other->rawDataPtr;
    rawDataBit = other->rawDataBit;
    pnmDataPtr = other->pnmDataPtr;
    pnmDataBit = other->pnmDataBit;
    pgmDataPtr = other->pgmDataPtr;
    pgmDataBit = other->pgmDataBit;
    yuvDataPtr = other->yuvDataPtr;
    yuvDataBit = other->yuvDataBit;
    rgbDataPtr = other->rgbDataPtr;
    rgbDataBit = other->rgbDataBit;
    rawBayerType = other->rawBayerType;
    rawByteOrderType = other->rawByteOrderType;
    yuvType = other->yuvType;
    openedImgType = other->openedImgType;
    update();
}

void ImageWidget::restoreImg()
{
    pixMap = pixMapBak;
    normalDataPixMap = normalDataPixMapBak;
    rawDataPtr = rawDataPtrBak;
    rawDataBit = rawDataBitBak;
    pnmDataPtr = pnmDataPtrBak;
    pnmDataBit = pnmDataBitBak;
    pgmDataPtr = pgmDataPtrBak;
    pgmDataBit = pgmDataBitBak;
    yuvDataPtr = yuvDataPtrBak;
    yuvDataBit = yuvDataBitBak;
    rgbDataPtr = rgbDataPtrBak;
    rgbDataBit = rgbDataBitBak;
    rawBayerType = rawBayerTypeBak;
    rawByteOrderType = rawByteOrderTypeBak;
    yuvType = yuvTypeBak;
    openedImgType = openedImgTypeBak;
    update();
}

void ImageWidget::adjustPreviewCurve()
{
    if (pixMap == nullptr || pixMap->isNull()) {
        QMessageBox::warning(this, tr("Warning"), tr("No image loaded to adjust curve."));
        return;
    }

    int img_bits = 8; // defalut normal image
    void* src_img = normalDataPixMap; // defalut normal image
    if(openedImgType == OpenedImageType::PGM_IMG)
    {
        img_bits = pgmDataBit;
        src_img = pgmDataPtr;
    }
    else if(openedImgType == OpenedImageType::PNM_IMG)
    {
        img_bits = pnmDataBit;
        src_img = pnmDataPtr;
    }
    else if(openedImgType == OpenedImageType::RAW_IMG)
    {
        img_bits = rawDataBit;
        src_img = rawDataPtr;
    }
    else if(openedImgType == OpenedImageType::YUV_IMG)
    {
        img_bits = yuvDataBit;
        src_img = yuvDataPtr;
    }
    else if(openedImgType == OpenedImageType::RGB_IMG)
    {
        img_bits = rgbDataBit;
        src_img = rgbDataPtr;
    }

    CurveAdjustDialog* curveDialog = nullptr;
    if (lastCurve[0] == QPoint(0, 0) && lastCurve[8] == QPoint(0, 0)) // no last curve
    {
        qint32 max_v = (1 << img_bits) - 1;
        qint32 v0 = (max_v + 1) / 8;
        qint32 v1 = (max_v + 1) / 4;
        qint32 v2 = (max_v + 1) * 3 / 8;
        qint32 v3 = (max_v + 1) / 2;
        qint32 v4 = (max_v + 1) * 5 / 8;
        qint32 v5 = (max_v + 1) * 3 / 4;
        qint32 v6 = (max_v + 1) * 7 / 8;

        std::array<QPoint, 9> reset_curve = {QPoint{0, 0}, QPoint{v0, 32}, QPoint{v1, 64}, QPoint{v2, 96}, QPoint{v3, 128}, QPoint{v4, 160}, QPoint{v5, 192}, QPoint{v6, 224}, {max_v, 255}};
        curveDialog = new CurveAdjustDialog(pixMap, src_img, openedImgType, (quint16)img_bits, reset_curve, this);
    }
    else
    {
        curveDialog = new CurveAdjustDialog(pixMap, src_img, openedImgType, (quint16)img_bits, lastCurve, this);
    }

    if(openedImgType == OpenedImageType::YUV_IMG)
    {
        curveDialog->setYuvType(yuvType);
    }
    curveDialog->setAttribute(Qt::WA_DeleteOnClose);
    
    connect(curveDialog, &CurveAdjustDialog::updateDisp, this, [this](const std::array<QPoint, IMG_PREVIEW_ADJ_CURVE_DOTS> & curve) {
        lastCurve = curve;
        this->repaint();
    });

    // 显示非模态对话框
    curveDialog->show();
    curveDialog->raise();
    curveDialog->activateWindow();
}

void ImageWidget::plotDataContourf()
{
    emit inform_plot_contourf();
}
