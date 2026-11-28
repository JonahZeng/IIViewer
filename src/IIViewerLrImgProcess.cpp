#include "ImgInfoDlg.h"
#include "IIViewer.h"
#include "IconResource.h"
#include "ImgDiffReportDlg.h"
#include <QMessageBox>
#include <algorithm>
#include <cstdint>

namespace
{
struct ImgDiffResult
{
    QString report;
    QPoint maxDiffPos{-1, -1};
};

struct DiffStats
{
    quint64 sum = 0;
    quint32 maxDiff = 0;
    quint32 minDiff = 0;
    QPoint maxPos{-1, -1};

    explicit DiffStats(quint32 initMin) : minDiff(initMin) {}

    void update(quint32 diff, int x, int y)
    {
        if (diff > maxDiff)
        {
            maxDiff = diff;
            maxPos = QPoint(x, y);
        }
        minDiff = std::min(minDiff, diff);
        sum += diff;
    }

    [[nodiscard]] QString format(const QString &prefix, qint64 count) const
    {
        return QString("%1max diff:%2 @ [%5, %6], min diff:%3, mean diff:%4\n")
            .arg(prefix)
            .arg(maxDiff)
            .arg(minDiff)
            .arg(static_cast<qreal>(sum) / static_cast<qreal>(count))
            .arg(maxPos.y())
            .arg(maxPos.x());
    }
};

inline quint32 absDiff(unsigned int a, unsigned int b)
{
    return a > b ? (a - b) : (b - a);
}

inline quint32 maxValueForBits(int bits)
{
    return bits >= 32 ? UINT32_MAX : ((1U << bits) - 1U);
}

void fillImageInfoForPane(ImgInfoDlg &dlg, const QString &imgName, const QSize &imgSize, const ImageWidget *widget, bool isLeft)
{
    if (imgName.endsWith("raw", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, widget->rawBayerType, YUV_UNKNOW, widget->rawDataBit, isLeft);
    }
    else if (imgName.endsWith("pnm", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, YUV_UNKNOW, widget->pnmDataBit, isLeft);
    }
    else if (imgName.endsWith("pgm", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, YUV_UNKNOW, widget->pgmDataBit, isLeft);
    }
    else if (imgName.endsWith("yuv", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, widget->yuvType, widget->yuvDataBit, isLeft);
    }
    else if (imgName.endsWith("rgb", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, YUV_UNKNOW, widget->rgbDataBit, isLeft);
    }
    else if (imgName.endsWith("jpg", Qt::CaseInsensitive) || imgName.endsWith("jpeg", Qt::CaseInsensitive) ||
             imgName.endsWith("bmp", Qt::CaseInsensitive) || imgName.endsWith("png", Qt::CaseInsensitive) ||
             imgName.endsWith("tif", Qt::CaseInsensitive) || imgName.endsWith("tiff", Qt::CaseInsensitive) ||
             imgName.endsWith("heic", Qt::CaseInsensitive))
    {
        dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, YUV_UNKNOW, BIT8, isLeft);
    }
    else if (imgName.endsWith("dng", Qt::CaseInsensitive))
    {
        if (widget->rawBayerType != BayerPatternType::BAYER_UNKNOW)
        {
            dlg.setImgInfo(imgName, imgSize, widget->rawBayerType, YUV_UNKNOW, widget->rawDataBit, isLeft);
        }
        else if (widget->openedImgType == OpenedImageType::PNM_IMG)
        {
            dlg.setImgInfo(imgName, imgSize, BAYER_UNKNOW, YUV_UNKNOW, widget->pnmDataBit, isLeft);
        }
    }
}

ImgDiffResult compareNormalImage(const QImage *left, const QImage *right)
{
    Q_ASSERT(left->size() == right->size());
    const QSize imgSize = left->size();
    DiffStats stats(3U * 255U);

    for (int y = 0; y < imgSize.height(); y++)
    {
        for (int x = 0; x < imgSize.width(); x++)
        {
            const QRgb lp = left->pixel(x, y);
            const QRgb rp = right->pixel(x, y);
            const quint32 diff = absDiff(qRed(lp), qRed(rp)) +
                                 absDiff(qGreen(lp), qGreen(rp)) +
                                 absDiff(qBlue(lp), qBlue(rp));
            stats.update(diff, x, y);
        }
    }
    const qint64 pixCnt = static_cast<qint64>(imgSize.height()) * imgSize.width();
    return {stats.format(QString(), pixCnt), stats.maxPos};
}

template <typename T>
DiffStats compareSingleChannelTyped(const T *left, const T *right, int width, int height,
                                    int xScale, int yScale, quint32 maxVal)
{
    DiffStats stats(maxVal);
    for (int y = 0; y < height; y++)
    {
        const size_t rowBase = static_cast<size_t>(y) * width;
        for (int x = 0; x < width; x++)
        {
            stats.update(absDiff(left[rowBase + x], right[rowBase + x]), x * xScale, y * yScale);
        }
    }
    return stats;
}

template <typename T>
DiffStats compareStridedChannelTyped(const T *left, const T *right,
                                     int height, int rowStride, int colStart, int colEnd, int colStep,
                                     int xDiv, int yScale, quint32 maxVal)
{
    DiffStats stats(maxVal);
    for (int y = 0; y < height; y++)
    {
        const size_t rowBase = static_cast<size_t>(y) * rowStride;
        for (int x = colStart; x < colEnd; x += colStep)
        {
            stats.update(absDiff(left[rowBase + x], right[rowBase + x]), x / xDiv, y * yScale);
        }
    }
    return stats;
}

ImgDiffResult compareSingleChannelImage(const unsigned char *left, const unsigned char *right, int bits, const QSize &imgSize)
{
    const int width = imgSize.width();
    const int height = imgSize.height();
    const quint32 maxVal = maxValueForBits(bits);
    DiffStats stats(maxVal);

    if (bits <= BIT8)
    {
        stats = compareSingleChannelTyped(left, right, width, height, 1, 1, maxVal);
    }
    else if (bits <= BIT16)
    {
        stats = compareSingleChannelTyped(reinterpret_cast<const quint16 *>(left), reinterpret_cast<const quint16 *>(right), width, height, 1, 1, maxVal);
    }
    else
    {
        stats = compareSingleChannelTyped(reinterpret_cast<const quint32 *>(left), reinterpret_cast<const quint32 *>(right), width, height, 1, 1, maxVal);
    }

    const qint64 pixCnt = static_cast<qint64>(height) * width;
    return {stats.format(QString(), pixCnt), stats.maxPos};
}

template <typename T>
ImgDiffResult compareInterleavedRgbTyped(const T *left, const T *right, const QSize &imgSize, quint32 maxVal)
{
    const int width = imgSize.width();
    const int height = imgSize.height();
    DiffStats stats(3U * maxVal);

    for (int y = 0; y < height; y++)
    {
        const size_t rowBase = static_cast<size_t>(y) * width * 3;
        for (int x = 0; x < width; x++)
        {
            const size_t base = rowBase + static_cast<size_t>(x) * 3;
            const quint32 diff = absDiff(left[base + 0], right[base + 0]) +
                                 absDiff(left[base + 1], right[base + 1]) +
                                 absDiff(left[base + 2], right[base + 2]);
            stats.update(diff, x, y);
        }
    }
    const qint64 pixCnt = static_cast<qint64>(height) * width;
    return {stats.format(QString(), pixCnt), stats.maxPos};
}

ImgDiffResult compareInterleavedRgbImage(const unsigned char *left, const unsigned char *right, int bits, const QSize &imgSize)
{
    const quint32 maxVal = maxValueForBits(bits);
    if (bits <= BIT8)
    {
        return compareInterleavedRgbTyped(left, right, imgSize, maxVal);
    }
    return compareInterleavedRgbTyped(reinterpret_cast<const quint16 *>(left), reinterpret_cast<const quint16 *>(right), imgSize, maxVal);
}

QPoint pickMaxDiffPos(const DiffStats &firstStats, const DiffStats &secondStats, const DiffStats &thirdStats)
{
    quint32 maxDiff = firstStats.maxDiff;
    QPoint maxPos = firstStats.maxPos;
    if (secondStats.maxDiff > maxDiff)
    {
        maxDiff = secondStats.maxDiff;
        maxPos = secondStats.maxPos;
    }
    if (thirdStats.maxDiff > maxDiff)
    {
        maxPos = thirdStats.maxPos;
    }
    return maxPos;
}

template <typename T>
ImgDiffResult compareYuvTyped(const T *left, const T *right, int bits, YuvType yuvTp, const QSize &imgSize)
{
    const int width = imgSize.width();
    const int height = imgSize.height();
    const qint64 pixCnt = static_cast<qint64>(height) * width;
    const quint32 maxVal = maxValueForBits(bits);

    if (yuvTp == YuvType::YUV400)
    {
        const DiffStats yStats = compareSingleChannelTyped(left, right, width, height, 1, 1, maxVal);
        return {yStats.format("Y ", pixCnt), yStats.maxPos};
    }

    if (yuvTp == YuvType::YUV420_NV12 || yuvTp == YuvType::YUV420_NV21)
    {
        const DiffStats yStats = compareSingleChannelTyped(left, right, width, height, 1, 1, maxVal);
        const T *lUv = left + pixCnt;
        const T *rUv = right + pixCnt;
        const DiffStats c0Stats = compareStridedChannelTyped(lUv, rUv, height / 2, width, 0, width, 2, 1, 2, maxVal);
        const DiffStats c1Stats = compareStridedChannelTyped(lUv, rUv, height / 2, width, 1, width, 2, 1, 2, maxVal);
        const bool isNv12 = (yuvTp == YuvType::YUV420_NV12);
        const QString report = yStats.format("Y ", pixCnt) +
                               c0Stats.format(isNv12 ? "U " : "V ", pixCnt / 4) +
                               c1Stats.format(isNv12 ? "V " : "U ", pixCnt / 4);
        return {report, pickMaxDiffPos(yStats, c0Stats, c1Stats)};
    }

    if (yuvTp == YuvType::YUV420P_YU12 || yuvTp == YuvType::YUV420P_YV12)
    {
        const DiffStats yStats = compareSingleChannelTyped(left, right, width, height, 1, 1, maxVal);
        const T *lC0 = left + pixCnt;
        const T *rC0 = right + pixCnt;
        const T *lC1 = lC0 + pixCnt / 4;
        const T *rC1 = rC0 + pixCnt / 4;
        const DiffStats c0Stats = compareSingleChannelTyped(lC0, rC0, width / 2, height / 2, 2, 2, maxVal);
        const DiffStats c1Stats = compareSingleChannelTyped(lC1, rC1, width / 2, height / 2, 2, 2, maxVal);
        const bool isYu12 = (yuvTp == YuvType::YUV420P_YU12);
        const QString report = yStats.format("Y ", pixCnt) +
                               c0Stats.format(isYu12 ? "U " : "V ", pixCnt / 4) +
                               c1Stats.format(isYu12 ? "V " : "U ", pixCnt / 4);
        return {report, pickMaxDiffPos(yStats, c0Stats, c1Stats)};
    }

    if (yuvTp == YuvType::YUV422_UYVY || yuvTp == YuvType::YUV422_YUYV)
    {
        const bool isUyvy = (yuvTp == YuvType::YUV422_UYVY);
        const int yStart = isUyvy ? 1 : 0;
        const int uStart = isUyvy ? 0 : 1;
        const int vStart = isUyvy ? 2 : 3;
        const int rowStride = width * 2;
        const DiffStats yStats = compareStridedChannelTyped(left, right, height, rowStride, yStart, rowStride, 2, 2, 1, maxVal);
        const DiffStats uStats = compareStridedChannelTyped(left, right, height, rowStride, uStart, rowStride, 4, 2, 1, maxVal);
        const DiffStats vStats = compareStridedChannelTyped(left, right, height, rowStride, vStart, rowStride, 4, 2, 1, maxVal);
        const QString report = yStats.format("Y ", pixCnt) +
                               uStats.format("U ", pixCnt / 2) +
                               vStats.format("V ", pixCnt / 2);
        return {report, pickMaxDiffPos(yStats, uStats, vStats)};
    }

    if (yuvTp == YuvType::YUV444_INTERLEAVE)
    {
        const int rowStride = width * 3;
        const DiffStats yStats = compareStridedChannelTyped(left, right, height, rowStride, 0, rowStride, 3, 3, 1, maxVal);
        const DiffStats uStats = compareStridedChannelTyped(left, right, height, rowStride, 1, rowStride, 3, 3, 1, maxVal);
        const DiffStats vStats = compareStridedChannelTyped(left, right, height, rowStride, 2, rowStride, 3, 3, 1, maxVal);
        const QString report = yStats.format("Y ", pixCnt) +
                               uStats.format("U ", pixCnt) +
                               vStats.format("V ", pixCnt);
        return {report, pickMaxDiffPos(yStats, uStats, vStats)};
    }

    if (yuvTp == YuvType::YUV444_PLANAR)
    {
        const DiffStats yStats = compareSingleChannelTyped(left, right, width, height, 1, 1, maxVal);
        const DiffStats uStats = compareSingleChannelTyped(left + pixCnt, right + pixCnt, width, height, 1, 1, maxVal);
        const DiffStats vStats = compareSingleChannelTyped(left + pixCnt * 2, right + pixCnt * 2, width, height, 1, 1, maxVal);
        const QString report = yStats.format("Y ", pixCnt) +
                               uStats.format("U ", pixCnt) +
                               vStats.format("V ", pixCnt);
        return {report, pickMaxDiffPos(yStats, uStats, vStats)};
    }

    return {"error yuv format\n", QPoint(-1, -1)};
}

ImgDiffResult compareYuvImage(const unsigned char *left, const unsigned char *right, int bits, YuvType yuvTp, const QSize &imgSize)
{
    if (bits <= BIT8)
    {
        return compareYuvTyped(left, right, bits, yuvTp, imgSize);
    }
    return compareYuvTyped(reinterpret_cast<const quint16 *>(left), reinterpret_cast<const quint16 *>(right), bits, yuvTp, imgSize);
}
} // namespace

void IIViewer::updateExchangeBtn()
{
    const bool bothOpened = (ui.imageLabel.at(0)->openedImgType != UNKNOW_IMG) && (ui.imageLabel.at(1)->openedImgType != UNKNOW_IMG);
    ui.exchangeAreaPreviewBtn->setEnabled(bothOpened);
    ui.imageDiffInfoBtn->setEnabled(bothOpened);
    ui.imageInfoBtn->setEnabled((ui.imageLabel.at(0)->openedImgType != UNKNOW_IMG) || (ui.imageLabel.at(1)->openedImgType != UNKNOW_IMG));
}

void IIViewer::updateZoomLabelText()
{
    if (ui.imageLabel.at(0)->openedImgType == UNKNOW_IMG && ui.imageLabel.at(1)->openedImgType == UNKNOW_IMG)
    {
        ui.zoomRatioLabel->setEnabled(false);
        ui.zoomRatioLabel->setText("1x");
    }
    else
    {
        ui.zoomRatioLabel->setEnabled(true);
    }
}

void IIViewer::exchangeRight2LeftImg()
{
    ui.imageLabel.at(0)->acceptImgFromOther(ui.imageLabel.at(1));
    ui.exchangeAreaPreviewBtn->setIcon(QIcon(iconPath("right2left-pressed")));
}

void IIViewer::restoreLeftImg()
{
    ui.imageLabel.at(0)->restoreImg();
    ui.exchangeAreaPreviewBtn->setIcon(QIcon(iconPath("right2left")));
}

void IIViewer::showImageInfo()
{
    ImgInfoDlg dlg(this);
    fillImageInfoForPane(dlg, openedFile.at(0), originSize.at(0), ui.imageLabel.at(0), true);
    fillImageInfoForPane(dlg, openedFile.at(1), originSize.at(1), ui.imageLabel.at(1), false);
    dlg.exec();
}

void IIViewer::showImageDiffReport()
{
    const ImageWidget *leftWgt = ui.imageLabel[0];
    const ImageWidget *rightWgt = ui.imageLabel[1];
    if (leftWgt->pixMap == nullptr || rightWgt->pixMap == nullptr || openedFile[0].isEmpty() || openedFile[1].isEmpty())
    {
        QMessageBox::critical(this, tr("error"), tr("no image exist on left or right side!"), QMessageBox::StandardButton::Close);
        return;
    }
    if (leftWgt->openedImgType != rightWgt->openedImgType)
    {
        QMessageBox::critical(this, tr("error"), tr("left image type not same as right side!"), QMessageBox::StandardButton::Close);
        return;
    }
    if (originSize[0] != originSize[1])
    {
        QMessageBox::critical(this, tr("error"), tr("left image size not equal to right side!"), QMessageBox::StandardButton::Close);
        return;
    }

    auto checkBitWidthEqual = [this](int leftBits, int rightBits) -> bool {
        if (leftBits != rightBits)
        {
            QMessageBox::critical(this, tr("error"), tr("left image bit width not equal to right side!"), QMessageBox::StandardButton::Close);
            return false;
        }
        return true;
    };

    ImgDiffResult result;
    switch (leftWgt->openedImgType)
    {
    case OpenedImageType::NORMAL_IMG:
        result = compareNormalImage(leftWgt->pixMap, rightWgt->pixMap);
        break;
    case OpenedImageType::PGM_IMG:
        if (!checkBitWidthEqual(leftWgt->pgmDataBit, rightWgt->pgmDataBit))
        {
            return;
        }
        result = compareSingleChannelImage(leftWgt->pgmDataPtr, rightWgt->pgmDataPtr, leftWgt->pgmDataBit, originSize[0]);
        break;
    case OpenedImageType::PNM_IMG:
        if (!checkBitWidthEqual(leftWgt->pnmDataBit, rightWgt->pnmDataBit))
        {
            return;
        }
        result = compareInterleavedRgbImage(leftWgt->pnmDataPtr, rightWgt->pnmDataPtr, leftWgt->pnmDataBit, originSize[0]);
        break;
    case OpenedImageType::RAW_IMG:
        if (!checkBitWidthEqual(leftWgt->rawDataBit, rightWgt->rawDataBit))
        {
            return;
        }
        result = compareSingleChannelImage(leftWgt->rawDataPtr, rightWgt->rawDataPtr, leftWgt->rawDataBit, originSize[0]);
        break;
    case OpenedImageType::RGB_IMG:
        if (!checkBitWidthEqual(leftWgt->rgbDataBit, rightWgt->rgbDataBit))
        {
            return;
        }
        result = compareInterleavedRgbImage(leftWgt->rgbDataPtr, rightWgt->rgbDataPtr, leftWgt->rgbDataBit, originSize[0]);
        break;
    case OpenedImageType::YUV_IMG:
        if (!checkBitWidthEqual(leftWgt->yuvDataBit, rightWgt->yuvDataBit))
        {
            return;
        }
        if (leftWgt->yuvType != rightWgt->yuvType)
        {
            QMessageBox::critical(this, tr("error"), tr("left image yuv type not equal to right side!"), QMessageBox::StandardButton::Close);
            return;
        }
        result = compareYuvImage(leftWgt->yuvDataPtr, rightWgt->yuvDataPtr, leftWgt->yuvDataBit, leftWgt->yuvType, originSize[0]);
        break;
    default:
        break;
    }

    const QString report = QString("%1 <------> %2\n").arg(openedFile[0], openedFile[1]) + result.report;
    ImgDiffReportDlg dlg(this);
    dlg.setReportInfo(report);
    if (dlg.exec() == ImgDiffReportDlg::GOTO_MAX_DIFF_RESULT)
    {
        scrollToPixelPos(result.maxDiffPos);
    }
}

void IIViewer::scrollToPixelPos(const QPoint &pixelPos)
{
    if (pixelPos.x() < 0 || pixelPos.y() < 0)
    {
        return;
    }

    constexpr int targetZoomIdx = ZOOM_LIST_LENGTH - 1;
    for (int idx = 0; idx < 2; ++idx)
    {
        if (ui.imageLabel[idx]->zoomIdx != targetZoomIdx)
        {
            ui.imageLabel[idx]->zoomIn(targetZoomIdx);
        }
    }
    ui.zoomRatioLabel->setText(ui.imageLabel[0]->zoomListLabel[targetZoomIdx]);

    const float scaleRatio = ui.imageLabel[0]->zoomList[ui.imageLabel[0]->zoomIdx];
    const int targetX = static_cast<int>(static_cast<float>(pixelPos.x()) * scaleRatio);
    const int targetY = static_cast<int>(static_cast<float>(pixelPos.y()) * scaleRatio);

    for (int idx = 0; idx < 2; ++idx)
    {
        const int viewportWidth = ui.scrollArea[idx]->viewport()->width();
        const int viewportHeight = ui.scrollArea[idx]->viewport()->height();
        const int centerX = viewportWidth / 2;
        const int centerY = viewportHeight / 2;
        const QSize imageSize = ui.imageLabel[idx]->size();

        const int marginLeft = centerX > targetX ? centerX - targetX : 0;
        const int marginTop = centerY > targetY ? centerY - targetY : 0;

        const int desiredHVal = targetX + marginLeft - centerX;
        const int desiredVVal = targetY + marginTop - centerY;

        const int marginRight = desiredHVal + viewportWidth > imageSize.width() + marginLeft
                                    ? desiredHVal + viewportWidth - imageSize.width() - marginLeft
                                    : 0;
        const int marginBottom = desiredVVal + viewportHeight > imageSize.height() + marginTop
                                     ? desiredVVal + viewportHeight - imageSize.height() - marginTop
                                     : 0;

        ui.imageLabelContianer[idx]->layout()->setContentsMargins(marginLeft, marginTop, marginRight, marginBottom);
        ui.imageLabelContianer[idx]->resize(imageSize + QSize(marginLeft + marginRight, marginTop + marginBottom));

        const int hVal = qBound(ui.scrollArea[idx]->horizontalScrollBar()->minimum(), desiredHVal,
                                ui.scrollArea[idx]->horizontalScrollBar()->maximum());
        const int vVal = qBound(ui.scrollArea[idx]->verticalScrollBar()->minimum(), desiredVVal,
                                ui.scrollArea[idx]->verticalScrollBar()->maximum());
        ui.scrollArea[idx]->horizontalScrollBar()->setValue(hVal);
        ui.scrollArea[idx]->verticalScrollBar()->setValue(vVal);
    }
}
