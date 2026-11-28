#include "common_type.h"
#include "ImageWidget.h"
#include "ColorSpaceCvt.h"
#include "CurveAdjustDialog.h"
#include <QAction>
#include <QDebug>
#include <QFile>
#include <QMessageBox>
#include <QMouseEvent>
#ifdef Q_OS_MACOS
  #include <QNativeGestureEvent>
#endif
#include <QPainter>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#if (defined _MSC_VER) && (defined HAVE_VISIBILITY)
#undef HAVE_VISIBILITY
#endif
#include <libheif/heif.h>

namespace
{
constexpr BayerPixelType type_RGGB[4] = {PIX_R, PIX_GR, PIX_GB, PIX_B};
constexpr BayerPixelType type_GRBG[4] = {PIX_GR, PIX_R, PIX_B, PIX_GB};
constexpr BayerPixelType type_GBRG[4] = {PIX_GB, PIX_B, PIX_R, PIX_GR};
constexpr BayerPixelType type_BGGR[4] = {PIX_B, PIX_GB, PIX_GR, PIX_R};
constexpr const BayerPixelType *type_bayer2x2[4] = {type_RGGB, type_GRBG, type_GBRG, type_BGGR};

constexpr BayerPixelType type_RGG_IR[16] = {
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
};
constexpr BayerPixelType type_BGG_IR[16] = {
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
};
constexpr BayerPixelType type_GR_IR_G[16] = {
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
};
constexpr BayerPixelType type_GB_IR_G[16] = {
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
};
constexpr BayerPixelType type_G_IR_RG[16] = {
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
};
constexpr BayerPixelType type_G_IR_BG[16] = {
    PIX_GR, PIX_IR, PIX_GB, PIX_IR,
    PIX_B,  PIX_GB, PIX_R,  PIX_GR,
    PIX_GB, PIX_IR, PIX_GR, PIX_IR,
    PIX_R,  PIX_GR, PIX_B,  PIX_GB,
};
constexpr BayerPixelType type_IR_GGR[16] = {
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
};
constexpr BayerPixelType type_IR_GGB[16] = {
    PIX_IR, PIX_GR, PIX_IR, PIX_GB,
    PIX_GB, PIX_B,  PIX_GR, PIX_R,
    PIX_IR, PIX_GB, PIX_IR, PIX_GR,
    PIX_GR, PIX_R,  PIX_GB, PIX_B,
};
constexpr const BayerPixelType *type_rgbir[8] = {
    type_RGG_IR, type_BGG_IR, type_GR_IR_G, type_GB_IR_G, type_G_IR_RG, type_G_IR_BG, type_IR_GGR, type_IR_GGB,
};

inline uint16_t swap16(uint16_t val)
{
    return static_cast<uint16_t>(((val & 0x00ffU) << 8) | ((val & 0xff00U) >> 8));
}

inline uint32_t swap32(uint32_t val)
{
    return ((val & 0x000000ffU) << 24) | ((val & 0x0000ff00U) << 8) |
           ((val & 0x00ff0000U) >> 8) | ((val & 0xff000000U) >> 24);
}

inline unsigned int readSample(const unsigned char *ptr, int bitDepth, size_t idx, bool bigEndian = false)
{
    if (bitDepth <= 8)
    {
        return ptr[idx];
    }
    if (bitDepth <= 16)
    {
        const uint16_t val = reinterpret_cast<const uint16_t *>(ptr)[idx];
        return bigEndian ? swap16(val) : val;
    }
    if (bitDepth <= 32)
    {
        const uint32_t val = reinterpret_cast<const uint32_t *>(ptr)[idx];
        return bigEndian ? swap32(val) : val;
    }
    return 0;
}

bool resolvePixValBgColor(const AppSettings &settings, QColor &color)
{
    switch (settings.pix_val_bg_index)
    {
    case IIVOptionDialog::PaintPixValBgColor::CUSTOM:
        color = settings.pix_val_cus_bg_color;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::WHITE:
        color = Qt::white;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::GRAY:
        color = Qt::gray;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::BLACK:
        color = Qt::black;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::RED:
        color = Qt::red;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::YELLOW:
        color = Qt::yellow;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::GREEN:
        color = Qt::green;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::CYAN:
        color = Qt::cyan;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::BLUE:
        color = Qt::blue;
        return true;
    case IIVOptionDialog::PaintPixValBgColor::MAGENTA:
        color = Qt::magenta;
        return true;
    default:
        return false;
    }
}

bool resolveBayerPixelColor(BayerPixelType pixType, QColor &color)
{
    switch (pixType)
    {
    case BayerPixelType::PIX_R:
        color = QColor(255, 0, 0);
        return true;
    case BayerPixelType::PIX_GR:
    case BayerPixelType::PIX_GB:
        color = QColor(0, 255, 0);
        return true;
    case BayerPixelType::PIX_B:
        color = QColor(0, 0, 255);
        return true;
    case BayerPixelType::PIX_Y:
        color = QColor(200, 200, 200);
        return true;
    case BayerPixelType::PIX_IR:
        color = QColor(100, 100, 100);
        return true;
    default:
        return false;
    }
}

bool pointInRectangle(const QPoint &inPt, const QPoint &p0, const QPoint &p1)
{
    return inPt.x() >= qMin(p0.x(), p1.x()) && inPt.x() < qMax(p0.x(), p1.x()) &&
           inPt.y() >= qMin(p0.y(), p1.y()) && inPt.y() < qMax(p0.y(), p1.y());
}

void decompress10BitData(const uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    const qint64 inputSize = static_cast<qint64>(width) * height * 10 / 8;
    for (qint64 i = 0, j = 0; i < inputSize; i += 5, j += 4)
    {
        outputData[j + 0] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 1] & 0x03U) << 8) | inputData[i + 0]);
        outputData[j + 1] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 2] & 0x0fU) << 6) | ((inputData[i + 1] & 0xfcU) >> 2));
        outputData[j + 2] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 3] & 0x3fU) << 4) | ((inputData[i + 2] & 0xf0U) >> 4));
        outputData[j + 3] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 4] & 0xffU) << 2) | ((inputData[i + 3] & 0xc0U) >> 6));
    }
}

void decompress12BitData(const uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    const qint64 inputSize = static_cast<qint64>(width) * height * 12 / 8;
    for (qint64 i = 0, j = 0; i < inputSize; i += 3, j += 2)
    {
        outputData[j + 0] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 1] & 0x0fU) << 8) | inputData[i + 0]);
        outputData[j + 1] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 2] & 0xffU) << 4) | ((inputData[i + 1] & 0xf0U) >> 4));
    }
}

void decompress14BitData(const uint8_t *inputData, int width, int height, uint16_t *outputData)
{
    const qint64 inputSize = static_cast<qint64>(width) * height * 14 / 8;
    for (qint64 i = 0, j = 0; i < inputSize; i += 7, j += 4)
    {
        outputData[j + 0] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 1] & 0x3fU) << 8) | inputData[i + 0]);
        outputData[j + 1] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 3] & 0x0fU) << 10) | (static_cast<uint16_t>(inputData[i + 2]) << 2) | ((inputData[i + 1] & 0xc0U) >> 6));
        outputData[j + 2] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 5] & 0x03U) << 12) | (static_cast<uint16_t>(inputData[i + 4]) << 4) | ((inputData[i + 3] & 0xf0U) >> 4));
        outputData[j + 3] = static_cast<uint16_t>((static_cast<uint16_t>(inputData[i + 6]) << 6) | ((inputData[i + 5] & 0xfcU) >> 2));
    }
}

template <bool SwapInPlace, bool HasBak>
void fill16BitLinearPreview(uint16_t *src, unsigned char *dst, unsigned char *dstBak,
                            int height, qint64 rowSamples, int dstStride, int shift)
{
    for (qint64 i = 0; i < height; ++i)
    {
        uint16_t *srcRow = src + i * rowSamples;
        unsigned char *dstRow = dst + i * dstStride;
        unsigned char *bakRow = HasBak ? (dstBak + i * dstStride) : nullptr;
        for (qint64 j = 0; j < rowSamples; ++j)
        {
            const uint16_t sample = SwapInPlace ? swap16(srcRow[j]) : srcRow[j];
            if constexpr (SwapInPlace)
            {
                srcRow[j] = sample;
            }
            const auto out = static_cast<unsigned char>(sample >> shift);
            dstRow[j] = out;
            if constexpr (HasBak)
            {
                bakRow[j] = out;
            }
        }
    }
}

void fillPreviewFromLinearBuffer(unsigned char *buffer, int pixSize, int bitDepth,
                                 int width, int height, int channels,
                                 bool swapBigEndianInPlace, QImage *dstImg, QImage *dstBakImg)
{
    const qint64 rowSamples = static_cast<qint64>(width) * channels;
    const int dstStride = static_cast<int>(dstImg->bytesPerLine());
    unsigned char *dst = dstImg->bits();
    unsigned char *dstBak = (dstBakImg != nullptr) ? dstBakImg->bits() : nullptr;

    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; ++i)
        {
            const unsigned char *srcRow = buffer + i * rowSamples;
            std::memcpy(dst + i * dstStride, srcRow, static_cast<size_t>(rowSamples));
            if (dstBak != nullptr)
            {
                std::memcpy(dstBak + i * dstStride, srcRow, static_cast<size_t>(rowSamples));
            }
        }
        return;
    }

    if (pixSize == 2)
    {
        auto *src16 = reinterpret_cast<uint16_t *>(buffer);
        const int shift = (bitDepth > 8) ? (bitDepth - 8) : 0;
        if (swapBigEndianInPlace)
        {
            if (dstBak != nullptr)
            {
                fill16BitLinearPreview<true, true>(src16, dst, dstBak, height, rowSamples, dstStride, shift);
            }
            else
            {
                fill16BitLinearPreview<true, false>(src16, dst, nullptr, height, rowSamples, dstStride, shift);
            }
        }
        else
        {
            if (dstBak != nullptr)
            {
                fill16BitLinearPreview<false, true>(src16, dst, dstBak, height, rowSamples, dstStride, shift);
            }
            else
            {
                fill16BitLinearPreview<false, false>(src16, dst, nullptr, height, rowSamples, dstStride, shift);
            }
        }
    }
}

template <typename SampleT, bool SwapBigEndian>
void fillRawPreviewRows(const SampleT *src, unsigned char *dst,
                        int width, int height, int dstStride, int shift)
{
    for (qint64 i = 0; i < height; ++i)
    {
        const SampleT *srcRow = src + i * width;
        unsigned char *dstRow = dst + i * dstStride;
        for (qint64 j = 0; j < width; ++j)
        {
            SampleT val = srcRow[j];
            if constexpr (SwapBigEndian)
            {
                if constexpr (sizeof(SampleT) == 2)
                {
                    val = swap16(val);
                }
                else if constexpr (sizeof(SampleT) == 4)
                {
                    val = swap32(val);
                }
            }
            dstRow[j] = static_cast<unsigned char>(CLIP3(val >> shift, 0U, 255U));
        }
    }
}

bool parsePnmHeader(QFile &file, bool allowColor, int &width, int &height,
                    int &pixSize, int &bitDepth, bool &isGray, QString &errMsg)
{
    const QByteArray magic = file.readLine();
    const QByteArray dims = file.readLine();
    const QByteArray maxValLine = file.readLine();

    if (!allowColor)
    {
        if (magic != "P5\n")
        {
            errMsg = QStringLiteral("no P5 flag detected in portable gray image");
            return false;
        }
        isGray = true;
    }
    else
    {
        if (magic != "P6\n" && magic != "P5\n")
        {
            errMsg = QStringLiteral("only color & gray pnm format supported");
            return false;
        }
        isGray = (magic == "P5\n");
    }

    auto widthHeight = dims.split(' ');
    widthHeight.removeAll(QByteArray());
    if (widthHeight.size() != 2)
    {
        return false;
    }

    width = widthHeight[0].toInt();
    height = widthHeight[1].toInt();
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    const int maxPixVal = maxValLine.toInt();
    pixSize = (maxPixVal <= 255) ? 1 : 2;
    if (maxPixVal <= 255)
    {
        bitDepth = 8;
    }
    else if (maxPixVal <= 1023)
    {
        bitDepth = 10;
    }
    else if (maxPixVal <= 4095)
    {
        bitDepth = 12;
    }
    else if (maxPixVal <= 16383)
    {
        bitDepth = 14;
    }
    else
    {
        bitDepth = 16;
    }
    return true;
}

qint64 yuvBufferByteSize(YuvType tp, int pixSize, int width, int height)
{
    const qint64 pixelCount = static_cast<qint64>(width) * height;
    switch (tp)
    {
    case YUV444_INTERLEAVE:
    case YUV444_PLANAR:
        return static_cast<qint64>(pixSize) * pixelCount * 3;
    case YUV422_UYVY:
    case YUV422_YUYV:
    case YUV422_UYVY_AS1:
    case YUV422_YUYV_AS1:
        return static_cast<qint64>(pixSize) * pixelCount * 2;
    case YUV420_NV12:
    case YUV420_NV21:
    case YUV420P_YU12:
    case YUV420P_YV12:
        return static_cast<qint64>(pixSize) * pixelCount * 3 / 2;
    case YUV400:
        return static_cast<qint64>(pixSize) * pixelCount;
    default:
        return 0;
    }
}
template <typename PredFn, typename IndexFn>
void drawYuvChannel(QPainter &painter, const unsigned char *yuvDataPtr, int yuvDataBit,
                    int yuvWidth, int yuvHeight, int xStart, int yStart,
                    int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft,
                    const QColor &color, int yOffsetInCell, int rectH, int alignFlags,
                    const char *prefix, int valOffset,
                    const PredFn &predicate, const IndexFn &indexOf)
{
    painter.setPen(color);
    for (int h = 0; h < viewPixHeight; ++h)
    {
        const int py = yStart + h;
        if (py >= yuvHeight)
        {
            continue;
        }
        const qreal rectY = paintPixValTopLeft.y() + h * 96 + 16 + yOffsetInCell;
        for (int w = 0; w < viewPixWidth; ++w)
        {
            const int px = xStart + w;
            if (px >= yuvWidth || !predicate(py, px))
            {
                continue;
            }
            const unsigned int sample = readSample(yuvDataPtr, yuvDataBit, indexOf(py, px));
            const QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, rectY, 64, rectH);
            painter.drawText(pixValRect, alignFlags, QString::asprintf("%s%d", prefix, static_cast<int>(sample) - valOffset));
        }
    }
}
} // namespace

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
      zoomIdx(2), zoomList{0.25F, 0.5F, 1.0F, 2.0F, 4.0F, 8.0F, 12.0F, 16.0F, 24.0F, 32.0F, 48.0F, 64.0F, 96.0F},
      zoomListLabel{"1/4", "1/2", "1x", "2x", "4x", "8x", "12x", "16x", "24x", "32x", "48x", "64x", "96x"},
      rawDataPtr(nullptr), rawDataBit(0),
      pnmDataPtr(nullptr), pnmDataBit(0), pgmDataPtr(nullptr), pgmDataBit(0),
      yuvDataPtr(nullptr), yuvDataBit(0),
      rgbDataPtr(nullptr), rgbDataBit(0),
      normalDataPixMap(nullptr),
      rawBayerType(BayerPatternType::BAYER_UNKNOW), rawByteOrderType(RAW_LITTLE_ENDIAN), yuvType(YuvType::YUV_UNKNOW),
      openedImgType(UNKNOW_IMG),
      appSettings(nullptr),
      imgName(nullptr),
      lastCurve{QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}, QPoint{0, 0}}
{
    const QAction *showRoiData = rightMouseContextMenu.addAction(tr("show roi data"));
    const QAction *exportRoiData = rightMouseContextMenu.addAction(tr("export roi data"));
    const QAction *adjPreviewCurve = rightMouseContextMenu.addAction(tr("adjust preview curve"));
    const QAction *plotDataContourf = rightMouseContextMenu.addAction(tr("visualize roi contourf"));
    connect(showRoiData, &QAction::triggered, this, &ImageWidget::showRoiDataToText);
    connect(exportRoiData, &QAction::triggered, this, &ImageWidget::exportRoiDataToDisk);
    connect(adjPreviewCurve, &QAction::triggered, this, &ImageWidget::adjustPreviewCurve);
    connect(plotDataContourf, &QAction::triggered, this, &ImageWidget::plotDataContourf);
}

ImageWidget::~ImageWidget()
{
    releaseBuffer();
}

BayerPixelType ImageWidget::getPixType(int y, int x, BayerPatternType by)
{
    if (by >= BayerPatternType::RGGB && by <= BayerPatternType::BGGR)
    {
        const uint32_t pos = static_cast<uint32_t>(((y & 0x1) << 1) + (x & 0x1));
        return type_bayer2x2[by - BayerPatternType::RGGB][pos];
    }
    if (by >= BayerPatternType::RGGIR && by <= BayerPatternType::IRGGB)
    {
        const uint32_t pos = static_cast<uint32_t>(((y & 0x3) << 2) + (x & 0x3));
        return type_rgbir[by - BayerPatternType::RGGIR][pos];
    }
    if (by == BayerPatternType::MONO)
    {
        return BayerPixelType::PIX_Y;
    }
    return BayerPixelType::PIX_UNKNOW;
}

void ImageWidget::setPainterColorShape(QPainter &painter) const
{
    QColor bgColor;
    if (resolvePixValBgColor(*appSettings, bgColor))
    {
        painter.setPen(bgColor);
        painter.setBrush(bgColor);
    }
}

void ImageWidget::drawPixValBackground(QPainter &painter, int viewPixWidth, int viewPixHeight,
                                       const QPoint &paintPixValTopLeft, int yOffset, int boxHeight)
{
    if (appSettings->pix_val_bg_index == IIVOptionDialog::PaintPixValBgColor::NONE)
    {
        return;
    }
    setPainterColorShape(painter);
    for (int h = 0; h < viewPixHeight; ++h)
    {
        const qreal rectY = paintPixValTopLeft.y() + h * 96 + yOffset;
        for (int w = 0; w < viewPixWidth; ++w)
        {
            painter.drawRect(QRectF(paintPixValTopLeft.x() + w * 96 + 16, rectY, 64, boxHeight));
        }
    }
}

void ImageWidget::paintBitMapPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft)
{
    drawPixValBackground(painter, viewPixWidth, viewPixHeight, paintPixValTopLeft, 16, 64);

    const int xStart = viewTopLeftPix.x();
    const int yStart = viewTopLeftPix.y();
    const int imgWidth = pixMap->width();
    const int imgHeight = pixMap->height();
    for (int h = 0; h < viewPixHeight; ++h)
    {
        if (yStart + h >= imgHeight)
        {
            continue;
        }
        const int baseY = paintPixValTopLeft.y() + h * 96 + 16;
        for (int w = 0; w < viewPixWidth; ++w)
        {
            if (xStart + w >= imgWidth)
            {
                continue;
            }
            const QColor color = pixMap->pixelColor(xStart + w, yStart + h);
            const int baseX = paintPixValTopLeft.x() + w * 96 + 16;

            painter.setPen(QColor(255, 0, 0));
            painter.drawText(QRectF(baseX, baseY, 64, 21), Qt::AlignCenter, QString::number(color.red()));
            painter.setPen(QColor(0, 255, 0));
            painter.drawText(QRectF(baseX, baseY + 21, 64, 21), Qt::AlignCenter, QString::number(color.green()));
            painter.setPen(QColor(0, 0, 255));
            painter.drawText(QRectF(baseX, baseY + 42, 64, 21), Qt::AlignCenter, QString::number(color.blue()));
        }
    }
}

void ImageWidget::paintRawPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft)
{
    drawPixValBackground(painter, viewPixWidth, viewPixHeight, paintPixValTopLeft, 32, 32);

    const int xStart = viewTopLeftPix.x();
    const int yStart = viewTopLeftPix.y();
    const int rawWidth = pixMap->width();
    const int rawHeight = pixMap->height();
    const bool isBigEndian = (rawByteOrderType == RAW_BIG_ENDIAN);

    const QFont prevFont = painter.font();
    QFont font = prevFont;
    font.setPixelSize(12); // 减小字体大小确保不超出
    painter.setFont(font);

    for (int h = 0; h < viewPixHeight; ++h)
    {
        const int py = yStart + h;
        if (py >= rawHeight)
        {
            continue;
        }
        const qreal rectY = paintPixValTopLeft.y() + h * 96 + 32;
        for (int w = 0; w < viewPixWidth; ++w)
        {
            const int px = xStart + w;
            if (px >= rawWidth)
            {
                continue;
            }
            QColor penCol;
            if (resolveBayerPixelColor(getPixType(py, px, rawBayerType), penCol))
            {
                painter.setPen(penCol);
            }
            const unsigned int gray = readSample(rawDataPtr, rawDataBit, static_cast<size_t>(py) * rawWidth + px, isBigEndian);
            const QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, rectY, 64, 32);
            painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap | Qt::TextWrapAnywhere, QString::number(gray));
        }
    }
    painter.setFont(prevFont);
}

void ImageWidget::paintSingleChannelPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft,
                                           const unsigned char *dataPtr, int bitDepth, const QColor &textColor, const char *prefix, bool wordWrap)
{
    drawPixValBackground(painter, viewPixWidth, viewPixHeight, paintPixValTopLeft, 32, 32);

    const int xStart = viewTopLeftPix.x();
    const int yStart = viewTopLeftPix.y();
    const int imgWidth = pixMap->width();
    const int imgHeight = pixMap->height();
    const int alignFlags = wordWrap ? (Qt::AlignCenter | Qt::TextWordWrap) : Qt::AlignCenter;

    painter.setPen(textColor);
    for (int h = 0; h < viewPixHeight; ++h)
    {
        const int py = yStart + h;
        if (py >= imgHeight)
        {
            continue;
        }
        const qreal rectY = paintPixValTopLeft.y() + h * 96 + 32;
        for (int w = 0; w < viewPixWidth; ++w)
        {
            const int px = xStart + w;
            if (px >= imgWidth)
            {
                continue;
            }
            const unsigned int val = readSample(dataPtr, bitDepth, static_cast<size_t>(py) * imgWidth + px);
            const QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, rectY, 64, 32);
            const QString text = (prefix != nullptr) ? QString::asprintf("%s%u", prefix, val) : QString::number(val);
            painter.drawText(pixValRect, alignFlags, text);
        }
    }
}

void ImageWidget::paintInterleavedRgbPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft,
                                            const unsigned char *dataPtr, int bitDepth)
{
    drawPixValBackground(painter, viewPixWidth, viewPixHeight, paintPixValTopLeft, 16, 64);

    const int xStart = viewTopLeftPix.x();
    const int yStart = viewTopLeftPix.y();
    const int imgWidth = pixMap->width();
    const int imgHeight = pixMap->height();
    const std::array<QColor, 3> channelColors = {QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255)};

    for (int ch = 0; ch < 3; ++ch)
    {
        painter.setPen(channelColors[ch]);
        const int yOff = 16 + ch * 21;
        for (int h = 0; h < viewPixHeight; ++h)
        {
            const int py = yStart + h;
            if (py >= imgHeight)
            {
                continue;
            }
            const qreal rectY = paintPixValTopLeft.y() + h * 96 + yOff;
            for (int w = 0; w < viewPixWidth; ++w)
            {
                const int px = xStart + w;
                if (px >= imgWidth)
                {
                    continue;
                }
                const size_t idx = (static_cast<size_t>(py) * imgWidth + px) * 3 + ch;
                const unsigned int val = readSample(dataPtr, bitDepth, idx);
                const QRectF pixValRect(paintPixValTopLeft.x() + w * 96 + 16, rectY, 64, 21);
                painter.drawText(pixValRect, Qt::AlignCenter | Qt::TextWordWrap, QString::number(val));
            }
        }
    }
}

void ImageWidget::paintYuvPixVal(const QPoint &viewTopLeftPix, QPainter &painter, int viewPixWidth, int viewPixHeight, const QPoint &paintPixValTopLeft)
{
    if (yuvType == YuvType::YUV400)
    {
        paintSingleChannelPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft,
                                 yuvDataPtr, yuvDataBit, QColor(200, 200, 200), "Y:");
        return;
    }

    drawPixValBackground(painter, viewPixWidth, viewPixHeight, paintPixValTopLeft, 16, 64);

    const int xStart = viewTopLeftPix.x();
    const int yStart = viewTopLeftPix.y();
    const int yuvWidth = pixMap->width();
    const int yuvHeight = pixMap->height();
    const size_t planeSize = static_cast<size_t>(yuvWidth) * yuvHeight;
    const int uvOffset = (appSettings->uv_value_disp_mode == 0 && yuvDataBit > 0) ? (1 << (yuvDataBit - 1)) : 0;

    const QColor colorY(200, 200, 200);
    const QColor colorU(0, 50, 255);
    const QColor colorV(255, 50, 0);

    auto drawCh = [&](const QColor &color, int yOffInCell, int rectH, int flags,
                      const char *prefix, int valOff, const auto &pred, const auto &idxFn) {
        drawYuvChannel(painter, yuvDataPtr, yuvDataBit, yuvWidth, yuvHeight, xStart, yStart,
                       viewPixWidth, viewPixHeight, paintPixValTopLeft,
                       color, yOffInCell, rectH, flags, prefix, valOff, pred, idxFn);
    };

    const auto always = [](int, int) { return true; };
    const auto planarYIdx = [yuvWidth](int py, int px) -> size_t {
        return static_cast<size_t>(py) * yuvWidth + px;
    };

    if (yuvType == YuvType::YUV444_INTERLEAVE)
    {
        constexpr int flags = Qt::AlignCenter | Qt::TextWordWrap;
        drawCh(colorY, 0, 21, flags, "Y:", 0, always,
            [yuvWidth](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 3 + 0; });
        drawCh(colorU, 21, 21, flags, "U:", uvOffset, always,
            [yuvWidth](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 3 + 1; });
        drawCh(colorV, 42, 21, flags, "V:", uvOffset, always,
            [yuvWidth](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 3 + 2; });
    }
    else if (yuvType == YuvType::YUV444_PLANAR)
    {
        drawCh(colorY, 0, 21, Qt::AlignCenter, "Y:", 0, always, planarYIdx);
        drawCh(colorU, 21, 21, Qt::AlignCenter, "U:", uvOffset, always,
            [planeSize, yuvWidth](int py, int px) -> size_t { return planeSize + static_cast<size_t>(py) * yuvWidth + px; });
        drawCh(colorV, 42, 21, Qt::AlignCenter, "V:", uvOffset, always,
            [planeSize, yuvWidth](int py, int px) -> size_t { return planeSize * 2 + static_cast<size_t>(py) * yuvWidth + px; });
    }
    else if (yuvType == YuvType::YUV422_UYVY || yuvType == YuvType::YUV422_YUYV)
    {
        const size_t yOff = (yuvType == YuvType::YUV422_UYVY) ? 1 : 0;
        const size_t uvOff = 1 - yOff;
        drawCh(colorY, 0, 32, Qt::AlignCenter, "Y:", 0, always,
            [yuvWidth, yOff](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 2 + yOff; });
        drawCh(colorU, 32, 32, Qt::AlignCenter, "U:", uvOffset,
            [](int, int px) { return (px & 0x1) == 0; },
            [yuvWidth, uvOff](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 2 + uvOff; });
        drawCh(colorV, 32, 32, Qt::AlignCenter, "V:", uvOffset,
            [](int, int px) { return (px & 0x1) != 0; },
            [yuvWidth, uvOff](int py, int px) -> size_t { return (static_cast<size_t>(py) * yuvWidth + px) * 2 + uvOff; });
    }
    else if (yuvType == YuvType::YUV420_NV12 || yuvType == YuvType::YUV420_NV21)
    {
        const size_t uOff = (yuvType == YuvType::YUV420_NV12) ? 0 : 1;
        const size_t vOff = 1 - uOff;
        const auto even2x2 = [](int py, int px) { return ((py & 0x1) == 0) && ((px & 0x1) == 0); };
        drawCh(colorY, 0, 21, Qt::AlignCenter, "Y:", 0, always, planarYIdx);
        drawCh(colorU, 21, 21, Qt::AlignCenter, "U:", uvOffset, even2x2,
            [planeSize, yuvWidth, uOff](int py, int px) -> size_t { return planeSize + static_cast<size_t>(py / 2) * yuvWidth + px + uOff; });
        drawCh(colorV, 42, 21, Qt::AlignCenter, "V:", uvOffset, even2x2,
            [planeSize, yuvWidth, vOff](int py, int px) -> size_t { return planeSize + static_cast<size_t>(py / 2) * yuvWidth + px + vOff; });
    }
    else if (yuvType == YuvType::YUV420P_YU12 || yuvType == YuvType::YUV420P_YV12)
    {
        // YV12 布局为 Y -> V -> U；界面统一按 Y / U(蓝) / V(红) 顺序展示
        const size_t chromaPlaneSize = planeSize / 4;
        const size_t uBase = (yuvType == YuvType::YUV420P_YU12) ? planeSize : (planeSize + chromaPlaneSize);
        const size_t vBase = (yuvType == YuvType::YUV420P_YU12) ? (planeSize + chromaPlaneSize) : planeSize;
        const int halfWidth = yuvWidth / 2;
        constexpr int flags = Qt::AlignCenter | Qt::TextWordWrap;
        drawCh(colorY, 0, 21, flags, "Y:", 0, always, planarYIdx);
        drawCh(colorU, 21, 21, flags, "U:", uvOffset, always,
            [uBase, halfWidth](int py, int px) -> size_t { return uBase + static_cast<size_t>(py / 2) * halfWidth + px / 2; });
        drawCh(colorV, 42, 21, flags, "V:", uvOffset, always,
            [vBase, halfWidth](int py, int px) -> size_t { return vBase + static_cast<size_t>(py / 2) * halfWidth + px / 2; });
    }
}

void ImageWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    if (pixMap == nullptr)
    {
        const QSize curSize = size();
        QFont font = painter.font();
        font.setPixelSize(28);
        painter.setFont(font);

        const qreal radius = static_cast<qreal>(qMin(curSize.height(), curSize.width())) / 16.0;
        QPen cusPen(Qt::CustomDashLine);
        cusPen.setWidth(6);
        cusPen.setColor(QColor(180, 180, 180));
        cusPen.setDashPattern(QVector<qreal>{4, 4});
        painter.setPen(cusPen);
        painter.setRenderHint(QPainter::Antialiasing);

        const QFontMetrics fm(painter.font());
        const int textHeight = fm.height();
        const int spacing = textHeight / 2;
        const int totalHeight = textHeight * 3 + spacing * 2;
        const int startY = (curSize.height() - totalHeight) / 2;

        const std::array<QString, 3> hints = {
            tr("drag image file here"),
            tr("or"),
            tr("double click here"),
        };
        for (int i = 0; i < 3; ++i)
        {
            const QRect lineRect(0, startY + (textHeight + spacing) * i, curSize.width(), textHeight);
            const QRect textRect = painter.boundingRect(lineRect, Qt::AlignmentFlag::AlignHCenter, hints[i]);
            painter.drawText(textRect, hints[i]);
        }

        painter.drawRoundedRect(QRect(10, 10, curSize.width() - 14, curSize.height() - 14), radius, radius);
        return;
    }

    const QRect imgRect(pixMap->rect());
    const float scaleRatio = zoomList[zoomIdx];
    const QRect widgetRect(0, 0,
                           static_cast<int>(static_cast<float>(imgRect.width()) * scaleRatio),
                           static_cast<int>(static_cast<float>(imgRect.height()) * scaleRatio));
    painter.drawImage(widgetRect, *pixMap, imgRect);

    // 鼠标已有绘制或者正在绘制过程中
    if (paintBegin || paintEnd)
    {
        QPen pen(penColor);
        pen.setWidth(penWidth);
        painter.setPen(pen);
        painter.drawRect(ptCodInfo.paintCoordinates[0].x(), ptCodInfo.paintCoordinates[0].y(),
                         ptCodInfo.paintCoordinates[1].x() - ptCodInfo.paintCoordinates[0].x(),
                         ptCodInfo.paintCoordinates[1].y() - ptCodInfo.paintCoordinates[0].y());
    }

    if (scaleRatio >= 96.0F)
    {
        const int sclRatio = static_cast<int>(scaleRatio);
        const int layoutLeftMargin = parentWidget()->layout()->contentsMargins().left();
        const int layoutTopMargin = parentWidget()->layout()->contentsMargins().top();
        const int viewLeftPos = qMin(0, layoutLeftMargin + parentWidget()->geometry().left());
        const int viewTopPos = qMin(0, layoutTopMargin + parentWidget()->geometry().top());
        const QPoint viewTopLeft(-viewLeftPos, -viewTopPos);

        const QPoint viewTopLeftPix = viewTopLeft / sclRatio;
        const int viewPixWidth = static_cast<int>((parentScroll->width() - parentScroll->verticalScrollBar()->width()) / sclRatio) + 1;
        const int viewPixHeight = static_cast<int>((parentScroll->height() - parentScroll->horizontalScrollBar()->height()) / sclRatio) + 1;

        const QPoint paintPixValTopLeft = viewTopLeftPix * sclRatio;
        pixValPaintRect = QRectF(paintPixValTopLeft.x(), paintPixValTopLeft.y(), 96 * viewPixWidth, 96 * viewPixHeight);
        QFont font = painter.font();
        font.setPixelSize(18);
        painter.setFont(font);

        switch (openedImgType)
        {
        case NORMAL_IMG:
            paintBitMapPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            break;
        case RAW_IMG:
            paintRawPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            break;
        case PNM_IMG:
            if (pixMap->format() == QImage::Format_Grayscale8)
            {
                paintSingleChannelPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft,
                                         pnmDataPtr, pnmDataBit, QColor(96, 96, 96), nullptr, true);
            }
            else
            {
                paintInterleavedRgbPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft,
                                          pnmDataPtr, pnmDataBit);
            }
            break;
        case PGM_IMG:
            paintSingleChannelPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft,
                                     pgmDataPtr, pgmDataBit, QColor(96, 96, 96));
            break;
        case YUV_IMG:
            paintYuvPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft);
            break;
        case RGB_IMG:
            paintInterleavedRgbPixVal(viewTopLeftPix, painter, viewPixWidth, viewPixHeight, paintPixValTopLeft,
                                      rgbDataPtr, rgbDataBit);
            break;
        default:
            break;
        }
    }
}

void ImageWidget::updateRoiCorner(int cornerIdx, const QPoint &pos, bool ceilSnap)
{
    QPoint snapped = pos;
    const float scaleRatio = zoomList[zoomIdx];
    if (scaleRatio >= 1.0F)
    {
        const int step = static_cast<int>(scaleRatio);
        if (snapped.x() % step > 0)
        {
            snapped.setX(((snapped.x() / step) + (ceilSnap ? 1 : 0)) * step);
        }
        if (snapped.y() % step > 0)
        {
            snapped.setY(((snapped.y() / step) + (ceilSnap ? 1 : 0)) * step);
        }
    }
    ptCodInfo.paintCoordinates[cornerIdx] = snapped;
    ptCodInfo.originPaintCoordinates[cornerIdx] = snapped;
    ptCodInfo.originScaleRatio = scaleRatio;
    emit inform_real_Pos(ptCodInfo.paintCoordinates[0] / scaleRatio, ptCodInfo.paintCoordinates[1] / scaleRatio);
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
        updateRoiCorner(0, event->pos(), false);
    }
    else if (event->button() == Qt::MouseButton::LeftButton && mouseAction == MouseActionType::DRAG_IMG_ACTION)
    {
        imgDragStartPos = event->pos();
        doDragImg = true;
        setCursor(Qt::CursorShape::ClosedHandCursor);
    }
    else if (event->button() == Qt::MouseButton::RightButton)
    {
        const bool inRoi = paintEnd &&
                           (ptCodInfo.paintCoordinates[0] != ptCodInfo.paintCoordinates[1]) &&
                           pointInRectangle(event->pos(), ptCodInfo.paintCoordinates[0], ptCodInfo.paintCoordinates[1]);
        const auto actions = rightMouseContextMenu.actions();
        actions.at(0)->setEnabled(inRoi);
        actions.at(1)->setEnabled(inRoi);
        actions.at(3)->setEnabled(inRoi);
        rightMouseContextMenu.exec(event->globalPosition().toPoint());
    }
}

void ImageWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (pixMap == nullptr)
    {
        return;
    }
    if (event->button() == Qt::MouseButton::LeftButton && paintBegin && mouseAction == MouseActionType::PAINT_ROI_ACTION)
    {
        paintBegin = false;
        paintEnd = true;
        updateRoiCorner(1, event->pos(), true);
    }
    else if (event->button() == Qt::MouseButton::LeftButton && mouseAction == MouseActionType::DRAG_IMG_ACTION)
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
        updateRoiCorner(1, event->pos(), true);
        repaint();
    }
    if (doDragImg)
    {
        const float scaleRatio = zoomList[zoomIdx];
        update(scaleRatio >= 96.0F ? pixValPaintRect.toRect() : zoomTextRect.toRect());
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
    {
        return;
    }
    emit inform_change_master();
    const int deltaY = event->angleDelta().y() / 120;
    if (deltaY > 0 && zoomIdx < ZOOM_LIST_LENGTH - 1)
    {
        processWheelZoom(event, 1);
    }
    else if (deltaY < 0 && zoomIdx > 0)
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
            {
                nativeZoomRemainder = 0.0;
            }
            event->accept();
            return true;
        }
    }
#endif
    return QWidget::event(event);
}

void ImageWidget::finishLoad()
{
    resize(pixMap->size() * zoomList[zoomIdx]);
    repaint();
}

void ImageWidget::setPixmap(const QImage &image)
{
    releaseBuffer();
    pixMap = new QImage(image);
    normalDataPixMap = new QImage(image);
    openedImgType = NORMAL_IMG;
    finishLoad();
}

void ImageWidget::loadPnmOrPgmFile(bool allowColor)
{
    QFile inputFile(*imgName);
    if (!inputFile.open(QIODevice::ReadOnly))
    {
        const QString msg = allowColor ? QStringLiteral("failed to open pnm image")
                                       : QStringLiteral("failed to open portable gray image");
        QMessageBox::critical(this, "error", msg, QMessageBox::StandardButton::Ok);
        return;
    }

    int width = 0;
    int height = 0;
    int pixSize = 1;
    int bitDepth = 8;
    bool isGray = true;
    QString errMsg;
    if (!parsePnmHeader(inputFile, allowColor, width, height, pixSize, bitDepth, isGray, errMsg))
    {
        if (!errMsg.isEmpty())
        {
            QMessageBox::critical(this, "error", errMsg, QMessageBox::StandardButton::Ok);
        }
        inputFile.close();
        return;
    }

    releaseBuffer();

    const int channels = isGray ? 1 : 3;
    const qint64 byteCount = static_cast<qint64>(pixSize) * width * height * channels;
    auto *buffer = new unsigned char[byteCount];
    inputFile.read(reinterpret_cast<char *>(buffer), byteCount);
    inputFile.close();

    const QImage::Format fmt = isGray ? QImage::Format_Grayscale8 : QImage::Format_RGB888;
    pixMap = new QImage(width, height, fmt);
    normalDataPixMap = new QImage(width, height, fmt);
    fillPreviewFromLinearBuffer(buffer, pixSize, bitDepth, width, height, channels, true, pixMap, normalDataPixMap);

    if (allowColor)
    {
        openedImgType = PNM_IMG;
        pnmDataPtr = buffer;
        pnmDataBit = bitDepth;
    }
    else
    {
        openedImgType = PGM_IMG;
        pgmDataPtr = buffer;
        pgmDataBit = bitDepth;
    }
    finishLoad();
}

void ImageWidget::loadHeicFile()
{
    heif_context *ctx = heif_context_alloc();
    if (ctx == nullptr)
    {
        QMessageBox::information(this, tr("error"), QStringLiteral("Failed to allocate heif context for ") + *imgName, QMessageBox::StandardButton::Ok);
        return;
    }

    heif_error error = heif_context_read_from_file(ctx, imgName->toUtf8().constData(), nullptr);
    if (error.code != heif_error_Ok)
    {
        QMessageBox::information(this, tr("error"),
                                 QStringLiteral("Failed to read HEIC file: ") + *imgName + QStringLiteral("\nError: ") + error.message,
                                 QMessageBox::StandardButton::Ok);
        heif_context_free(ctx);
        return;
    }

    heif_image_handle *handle = nullptr;
    error = heif_context_get_primary_image_handle(ctx, &handle);
    if (error.code != heif_error_Ok)
    {
        QMessageBox::information(this, tr("error"), QStringLiteral("Failed to get primary image handle from ") + *imgName, QMessageBox::StandardButton::Ok);
        heif_context_free(ctx);
        return;
    }

    const int width = heif_image_handle_get_width(handle);
    const int height = heif_image_handle_get_height(handle);
    heif_colorspace csp = heif_colorspace::heif_colorspace_undefined;
    heif_chroma cch = heif_chroma::heif_chroma_undefined;
    heif_image_handle_get_preferred_decoding_colorspace(handle, &csp, &cch);

    heif_image *img = nullptr;
    heif_decoding_options *options = heif_decoding_options_alloc();
    error = heif_decode_image(handle, &img, csp, cch, options);
    heif_decoding_options_free(options);
    if (error.code != heif_error_Ok)
    {
        QMessageBox::information(this, tr("error"),
                                 QStringLiteral("Failed to decode HEIC image: ") + *imgName + QStringLiteral("\nError: ") + error.message,
                                 QMessageBox::StandardButton::Ok);
        heif_image_handle_release(handle);
        heif_context_free(ctx);
        return;
    }

    int strideY = 0;
    int strideCb = 0;
    int strideCr = 0;
    const uint8_t *dataY = heif_image_get_plane_readonly(img, heif_channel_Y, &strideY);
    const uint8_t *dataCb = heif_image_get_plane_readonly(img, heif_channel_Cb, &strideCb);
    const uint8_t *dataCr = heif_image_get_plane_readonly(img, heif_channel_Cr, &strideCr);
    if (dataY == nullptr || dataCb == nullptr || dataCr == nullptr)
    {
        QMessageBox::information(this, tr("error"), QStringLiteral("Failed to get HEIC image data from ") + *imgName, QMessageBox::StandardButton::Ok);
        heif_image_release(img);
        heif_image_handle_release(handle);
        heif_context_free(ctx);
        return;
    }

    releaseBuffer();
    pixMap = new QImage(width, height, QImage::Format_RGB888);
    const int dstPixelsPerLine = static_cast<int>(pixMap->bytesPerLine() / 3);

    if (cch == heif_chroma::heif_chroma_420)
    {
        convertYUV2RGB888(dataY, dataCb, dataCr, pixMap->bits(), 8, strideY, strideCb, strideCr, width, height, YuvRatioType::UV420, dstPixelsPerLine);
    }
    else if (cch == heif_chroma::heif_chroma_422)
    {
        convertYUV2RGB888(dataY, dataCb, dataCr, pixMap->bits(), 8, strideY, strideCb, strideCr, width, height, YuvRatioType::UV422, dstPixelsPerLine);
    }
    else if (cch == heif_chroma::heif_chroma_444)
    {
        convertYUV2RGB888(dataY, dataCb, dataCr, pixMap->bits(), 8, strideY, strideCb, strideCr, width, height, YuvRatioType::UV444, dstPixelsPerLine);
    }

    normalDataPixMap = new QImage(*pixMap);

    heif_image_release(img);
    heif_image_handle_release(handle);
    heif_context_free(ctx);

    openedImgType = NORMAL_IMG;
    finishLoad();
}

void ImageWidget::setPixmap() // jpg, jpeg, bmp, png, pnm, pgm, tiff, heic
{
    if (imgName == nullptr)
    {
        return;
    }
    if (imgName->endsWith(".pgm", Qt::CaseInsensitive))
    {
        loadPnmOrPgmFile(false);
    }
    else if (imgName->endsWith(".pnm", Qt::CaseInsensitive))
    {
        loadPnmOrPgmFile(true);
    }
    else if (imgName->endsWith(".heic", Qt::CaseInsensitive))
    {
        loadHeicFile();
    }
    else
    {
        releaseBuffer();
        pixMap = new QImage(*imgName);
        normalDataPixMap = new QImage(*pixMap);
        openedImgType = NORMAL_IMG;
        finishLoad();
    }
}

void ImageWidget::loadRawBuffer(BayerPatternType by, ByteOrderType order, int bitDepth, int pixSize,
                                int width, int height, unsigned char *ownedBuffer)
{
    pixMap = new QImage(width, height, QImage::Format_Grayscale8);
    unsigned char *bufferShow = pixMap->bits();
    const int dstStride = static_cast<int>(pixMap->bytesPerLine());
    const int shift = (bitDepth > 8) ? (bitDepth - 8) : 0;

    if (pixSize == 1)
    {
        for (qint64 i = 0; i < height; ++i)
        {
            std::memcpy(bufferShow + i * dstStride, ownedBuffer + i * width, static_cast<size_t>(width));
        }
    }
    else if (pixSize == 2)
    {
        const auto *src16 = reinterpret_cast<const uint16_t *>(ownedBuffer);
        if (order == RAW_BIG_ENDIAN)
        {
            fillRawPreviewRows<uint16_t, true>(src16, bufferShow, width, height, dstStride, shift);
        }
        else
        {
            fillRawPreviewRows<uint16_t, false>(src16, bufferShow, width, height, dstStride, shift);
        }
    }
    else if (pixSize == 4)
    {
        const auto *src32 = reinterpret_cast<const uint32_t *>(ownedBuffer);
        if (order == RAW_BIG_ENDIAN)
        {
            fillRawPreviewRows<uint32_t, true>(src32, bufferShow, width, height, dstStride, shift);
        }
        else
        {
            fillRawPreviewRows<uint32_t, false>(src32, bufferShow, width, height, dstStride, shift);
        }
    }

    rawDataPtr = ownedBuffer;
    rawDataBit = bitDepth;
    rawBayerType = by;
    rawByteOrderType = order;
    openedImgType = RAW_IMG;
    finishLoad();
}

void ImageWidget::setPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height) // raw
{
    if (imgName == nullptr)
    {
        return;
    }

    if (compact && bitDepth != 10 && bitDepth != 12 && bitDepth != 14) // 目前只有10,12,14 bit raw有compact
    {
        throw std::runtime_error("compact raw only support 10/12/14 bit!");
    }

    int pixSize = 2;
    if (bitDepth <= 8)
    {
        pixSize = 1;
    }
    else if (bitDepth <= 16)
    {
        pixSize = 2;
    }
    else if (bitDepth <= 32)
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

    const qint64 rawBufferLength = static_cast<qint64>(pixSize) * width * height;
    auto *buffer = new unsigned char[rawBufferLength];

    if (compact)
    {
        const qint64 compactBufferLength = (static_cast<qint64>(bitDepth) * width * height + 7) / 8;
        const std::unique_ptr<unsigned char[]> compactBuffer(new unsigned char[compactBufferLength]);
        rawFile.read(reinterpret_cast<char *>(compactBuffer.get()), compactBufferLength);
        rawFile.close();

        auto *out16 = reinterpret_cast<uint16_t *>(buffer);
        if (bitDepth == 10)
        {
            decompress10BitData(compactBuffer.get(), width, height, out16);
        }
        else if (bitDepth == 12)
        {
            decompress12BitData(compactBuffer.get(), width, height, out16);
        }
        else if (bitDepth == 14)
        {
            decompress14BitData(compactBuffer.get(), width, height, out16);
        }
    }
    else
    {
        rawFile.read(reinterpret_cast<char *>(buffer), rawBufferLength);
        rawFile.close();
    }

    loadRawBuffer(by, order, bitDepth, pixSize, width, height, buffer);
}

void ImageWidget::setDngRawPixmap(BayerPatternType by, ByteOrderType order, int bitDepth, bool compact, int width, int height, const uint8_t *raw_buffer)
{
    Q_UNUSED(compact);
    if (imgName == nullptr)
    {
        return;
    }
    releaseBuffer();

    constexpr int pixSize = 2; // dng store one pix in 2 byte
    const qint64 rawBufferLength = static_cast<qint64>(pixSize) * width * height;
    auto *buffer = new unsigned char[rawBufferLength];
    std::memcpy(buffer, raw_buffer, static_cast<size_t>(rawBufferLength));

    loadRawBuffer(by, order, bitDepth, pixSize, width, height, buffer);
}

void ImageWidget::setDngPnmPixmap(int bitDepth, int width, int height, const uint8_t *rgb_buffer)
{
    if (imgName == nullptr)
    {
        return;
    }
    releaseBuffer();

    constexpr int pixSize = 2; // dng store one pix in 2 byte
    const qint64 totalSize = static_cast<qint64>(pixSize) * width * height * 3;
    auto *buffer = new unsigned char[totalSize];
    std::memcpy(buffer, rgb_buffer, static_cast<size_t>(totalSize));

    pixMap = new QImage(width, height, QImage::Format_RGB888);
    normalDataPixMap = new QImage(width, height, QImage::Format_RGB888);
    fillPreviewFromLinearBuffer(buffer, pixSize, bitDepth, width, height, 3, false, pixMap, normalDataPixMap);

    openedImgType = PNM_IMG;
    pnmDataPtr = buffer;
    pnmDataBit = bitDepth;
    finishLoad();
}

void ImageWidget::setRgbPixmap(int bitDepth, int width, int height, int pixSize) // rgb: 8bit->1byte, >8bit->2byte LSB aligned little-endian
{
    if (imgName == nullptr)
    {
        return;
    }

    const qint64 totalSize = static_cast<qint64>(pixSize) * width * height * 3;
    QFile rgbFile(*imgName);
    if (!rgbFile.open(QIODevice::ReadOnly))
    {
        QMessageBox::critical(this, "error", "failed to open rgb image", QMessageBox::StandardButton::Ok);
        return;
    }

    releaseBuffer();

    auto *buffer = new unsigned char[totalSize];
    rgbFile.read(reinterpret_cast<char *>(buffer), totalSize);
    rgbFile.close();

    pixMap = new QImage(width, height, QImage::Format_RGB888);
    fillPreviewFromLinearBuffer(buffer, pixSize, bitDepth, width, height, 3, false, pixMap, nullptr);

    rgbDataPtr = buffer;
    rgbDataBit = bitDepth;
    openedImgType = RGB_IMG;
    finishLoad();
}

void ImageWidget::setPixmap(YuvType tp, int bitDepth, int width, int height, int pixSize) // yuv
{
    if (imgName == nullptr)
    {
        return;
    }

    const qint64 totalSize = yuvBufferByteSize(tp, pixSize, width, height);
    QFile yuvFile(*imgName);
    if (!yuvFile.open(QIODevice::ReadOnly))
    {
        QMessageBox::critical(this, "error", "failed to open yuv image", QMessageBox::StandardButton::Ok);
        return;
    }

    releaseBuffer();

    auto *buffer = new unsigned char[totalSize];
    yuvFile.read(reinterpret_cast<char *>(buffer), totalSize);
    yuvFile.close();

    pixMap = new QImage(width, height, QImage::Format_RGB888);
    convertYUV2RGB888(buffer, pixMap->bits(), bitDepth, width, height, tp, static_cast<int>(pixMap->bytesPerLine() / 3));

    openedImgType = YUV_IMG;
    yuvDataBit = bitDepth;
    yuvDataPtr = buffer;
    yuvType = tp;
    finishLoad();
}

void ImageWidget::rescaleRoiCoordinates(float scaleRatio)
{
    const float originScaleRatio = ptCodInfo.originScaleRatio;
    ptCodInfo.paintCoordinates[0] = ptCodInfo.originPaintCoordinates[0] * scaleRatio / originScaleRatio;
    ptCodInfo.paintCoordinates[1] = ptCodInfo.originPaintCoordinates[1] * scaleRatio / originScaleRatio;
}

void ImageWidget::applyZoomIdx(int newZoomIdx)
{
    if (newZoomIdx < 0 || newZoomIdx >= ZOOM_LIST_LENGTH)
    {
        return;
    }
    this->zoomIdx = newZoomIdx;
    const float scaleRatio = zoomList[this->zoomIdx];
    rescaleRoiCoordinates(scaleRatio);
    if (pixMap != nullptr)
    {
        resize(pixMap->size() * scaleRatio);
    }
}

void ImageWidget::zoomIn(int newZoomIdx)
{
    applyZoomIdx(newZoomIdx);
}

void ImageWidget::zoomOut(int newZoomIdx)
{
    applyZoomIdx(newZoomIdx);
}

void ImageWidget::processWheelZoom(QWheelEvent *event, int zoomDelta)
{
    int marginLeft = 0;
    int marginTop = 0;
    int marginRight = 0;
    int marginBottom = 0;
    parentScroll->widget()->layout()->getContentsMargins(&marginLeft, &marginTop, &marginRight, &marginBottom);

    const int scrollAreaClientWidth = parentScroll->width() - parentScroll->verticalScrollBar()->width();
    const int scrollAreaClientHeight = parentScroll->height() - parentScroll->horizontalScrollBar()->height();

#if QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
    const QPointF imgPt = event->posF();
#else
    const QPointF imgPt = event->position(); // imageWidget coordinate
#endif

    const float oldScaleRatio = zoomList[zoomIdx];
    const int pixIndX = static_cast<int>(imgPt.x() / oldScaleRatio); // real pix coordinate
    const int pixIndY = static_cast<int>(imgPt.y() / oldScaleRatio);

    const int scrollAreaIndX = imgPt.toPoint().x() + marginLeft - parentScroll->horizontalScrollBar()->value(); // scroll area coordinate
    const int scrollAreaIndY = imgPt.toPoint().y() + marginTop - parentScroll->verticalScrollBar()->value();

    zoomIdx = qBound(0, zoomIdx + zoomDelta, ZOOM_LIST_LENGTH - 1);
    const float scaleRatio = zoomList[zoomIdx];
    rescaleRoiCoordinates(scaleRatio);

    const QSize originSize = pixMap->size();
    const int scaledWidth = static_cast<int>(static_cast<float>(originSize.width()) * scaleRatio);
    const int scaledHeight = static_cast<int>(static_cast<float>(originSize.height()) * scaleRatio);

    const int newContainerX = static_cast<int>(static_cast<float>(pixIndX) * scaleRatio) + marginLeft;
    const int newContainerY = static_cast<int>(static_cast<float>(pixIndY) * scaleRatio) + marginTop;

    int hscrollbarValue = newContainerX - scrollAreaIndX;
    int vscrollbarValue = newContainerY - scrollAreaIndY;

    if (hscrollbarValue < 0)
    {
        marginLeft -= hscrollbarValue;
        hscrollbarValue = 0;
    }
    if (vscrollbarValue < 0)
    {
        marginTop -= vscrollbarValue;
        vscrollbarValue = 0;
    }

    marginBottom = qMax(0, scrollAreaClientHeight - scaledHeight - marginTop);
    marginRight = qMax(0, scrollAreaClientWidth - scaledWidth - marginLeft);

    if (vscrollbarValue > 0 && (vscrollbarValue + scrollAreaClientHeight) > (scaledHeight + marginTop + marginBottom))
    {
        marginBottom = (vscrollbarValue + scrollAreaClientHeight) - (scaledHeight + marginTop);
    }
    if (hscrollbarValue > 0 && (hscrollbarValue + scrollAreaClientWidth) > (scaledWidth + marginLeft + marginRight))
    {
        marginRight = (hscrollbarValue + scrollAreaClientWidth) - (scaledWidth + marginLeft);
    }

    if (hscrollbarValue > marginLeft && scaledWidth > scrollAreaClientWidth)
    {
        hscrollbarValue -= marginLeft;
        marginLeft = 0;
    }
    if (vscrollbarValue > marginTop && scaledHeight > scrollAreaClientHeight)
    {
        vscrollbarValue -= marginTop;
        marginTop = 0;
    }

    parentScroll->widget()->resize(originSize * scaleRatio + QSize(marginLeft + marginRight, marginTop + marginBottom));
    parentScroll->widget()->layout()->setContentsMargins(marginLeft, marginTop, marginRight, marginBottom);
    parentScroll->horizontalScrollBar()->setValue(hscrollbarValue);
    parentScroll->verticalScrollBar()->setValue(vscrollbarValue);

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

ImageWidget::ImageBufferSnapshot ImageWidget::captureBufferState() const
{
    return ImageBufferSnapshot{
        pixMap,
        normalDataPixMap,
        rawDataPtr,
        rawDataBit,
        pnmDataPtr,
        pnmDataBit,
        pgmDataPtr,
        pgmDataBit,
        yuvDataPtr,
        yuvDataBit,
        rgbDataPtr,
        rgbDataBit,
        rawBayerType,
        rawByteOrderType,
        yuvType,
        openedImgType,
    };
}

void ImageWidget::applyBufferState(const ImageBufferSnapshot &state)
{
    pixMap = state.pixMap;
    normalDataPixMap = state.normalDataPixMap;
    rawDataPtr = state.rawDataPtr;
    rawDataBit = state.rawDataBit;
    pnmDataPtr = state.pnmDataPtr;
    pnmDataBit = state.pnmDataBit;
    pgmDataPtr = state.pgmDataPtr;
    pgmDataBit = state.pgmDataBit;
    yuvDataPtr = state.yuvDataPtr;
    yuvDataBit = state.yuvDataBit;
    rgbDataPtr = state.rgbDataPtr;
    rgbDataBit = state.rgbDataBit;
    rawBayerType = state.rawBayerType;
    rawByteOrderType = state.rawByteOrderType;
    yuvType = state.yuvType;
    openedImgType = state.openedImgType;
}

void ImageWidget::releaseBuffer()
{
    delete pixMap;
    delete normalDataPixMap;
    delete[] rawDataPtr;
    delete[] pnmDataPtr;
    delete[] pgmDataPtr;
    delete[] yuvDataPtr;
    delete[] rgbDataPtr;
    applyBufferState(ImageBufferSnapshot{});
}

void ImageWidget::acceptImgFromOther(const ImageWidget *other)
{
    backupState = captureBufferState();
    applyBufferState(other->captureBufferState());
    update();
}

void ImageWidget::restoreImg()
{
    applyBufferState(backupState);
    update();
}

void ImageWidget::adjustPreviewCurve()
{
    if (pixMap == nullptr || pixMap->isNull())
    {
        QMessageBox::warning(this, tr("Warning"), tr("No image loaded to adjust curve."));
        return;
    }

    int imgBits = 8; // default normal image
    void *srcImg = normalDataPixMap;
    switch (openedImgType)
    {
    case OpenedImageType::PGM_IMG:
        imgBits = pgmDataBit;
        srcImg = pgmDataPtr;
        break;
    case OpenedImageType::PNM_IMG:
        imgBits = pnmDataBit;
        srcImg = pnmDataPtr;
        break;
    case OpenedImageType::RAW_IMG:
        imgBits = rawDataBit;
        srcImg = rawDataPtr;
        break;
    case OpenedImageType::YUV_IMG:
        imgBits = yuvDataBit;
        srcImg = yuvDataPtr;
        break;
    case OpenedImageType::RGB_IMG:
        imgBits = rgbDataBit;
        srcImg = rgbDataPtr;
        break;
    default:
        break;
    }

    std::array<QPoint, IMG_PREVIEW_ADJ_CURVE_DOTS> initCurve = lastCurve;
    if (lastCurve[0] == QPoint(0, 0) && lastCurve[IMG_PREVIEW_ADJ_CURVE_DOTS - 1] == QPoint(0, 0)) // no last curve
    {
        constexpr int segments = IMG_PREVIEW_ADJ_CURVE_DOTS - 1;
        const qint64 levels = qint64(1) << imgBits;
        for (int i = 0; i < segments; ++i)
        {
            initCurve[i] = QPoint{static_cast<int>(levels * i / segments), 32 * i};
        }
        initCurve[segments] = QPoint{static_cast<int>(levels - 1), 255};
    }

    auto *curveDialog = new CurveAdjustDialog(pixMap, srcImg, openedImgType, static_cast<quint16>(imgBits), initCurve, this);
    if (openedImgType == OpenedImageType::YUV_IMG)
    {
        curveDialog->setYuvType(yuvType);
    }
    curveDialog->setAttribute(Qt::WA_DeleteOnClose);

    connect(curveDialog, &CurveAdjustDialog::updateDisp, this, [this](const std::array<QPoint, IMG_PREVIEW_ADJ_CURVE_DOTS> &curve) {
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
