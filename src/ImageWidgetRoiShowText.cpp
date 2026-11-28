#include "ImageWidget.h"
#include "RoiDataShowDlg.h"
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QTextStream>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace
{
void computeRoiDataStats(const std::vector<unsigned int> &data,
                         unsigned int &mean,
                         unsigned long long &variance,
                         unsigned int &stddev)
{
    const size_t n = data.size();
    if (n == 0)
    {
        mean = 0;
        variance = 0;
        stddev = 0;
        return;
    }

    const unsigned long long sum = std::accumulate(data.begin(), data.end(), 0ULL);
    mean = static_cast<unsigned int>(sum / n);

    variance = std::accumulate(data.begin(), data.end(), 0ULL,
        [mean](unsigned long long acc, unsigned int x) {
            const unsigned long long diff = x > mean ? (x - mean) : (mean - x);
            return acc + diff * diff;
        }) / n;

    stddev = static_cast<unsigned int>(std::sqrt(static_cast<double>(variance)));
}

unsigned int readSample(const unsigned char *ptr, int bitDepth, size_t idx, bool bigEndian = false)
{
    if (bitDepth <= 8)
    {
        return ptr[idx];
    }
    if (bitDepth <= 16)
    {
        const uint16_t val = reinterpret_cast<const uint16_t *>(ptr)[idx];
        if (!bigEndian)
        {
            return val;
        }
        return ((val & 0x00ffU) << 8) | ((val & 0xff00U) >> 8);
    }
    if (bitDepth <= 32)
    {
        const uint32_t val = reinterpret_cast<const uint32_t *>(ptr)[idx];
        if (!bigEndian)
        {
            return val;
        }
        return ((val & 0x000000ffU) << 24) | ((val & 0x0000ff00U) << 8) |
               ((val & 0x00ff0000U) >> 8) | ((val & 0xff000000U) >> 24);
    }
    return 0;
}

template <typename CellFormatter>
void appendMatrix2D(QString &out,
                    int rowStart, int rowEnd, int rowStep,
                    int colStart, int colEnd, int colStep,
                    const CellFormatter &formatCell)
{
    out.append('[');
    for (int row = rowStart; row < rowEnd; row += rowStep)
    {
        out.append('[');
        for (int col = colStart; col < colEnd; col += colStep)
        {
            formatCell(row, col, out);
            if (col + colStep < colEnd)
            {
                out.append(", ");
            }
        }
        out.append(row + rowStep < rowEnd ? "],\n" : "]");
    }
    out.append(']');
}

void appendInterleavedRgbMatrix(QString &out,
                                const unsigned char *dataPtr,
                                int bitDepth,
                                int imgWidth,
                                int roiTop, int roiBottom,
                                int roiLeft, int roiRight)
{
    appendMatrix2D(out, roiTop, roiBottom, 1, roiLeft, roiRight, 1,
        [dataPtr, bitDepth, imgWidth](int row, int col, QString &dst) {
            const size_t base = (static_cast<size_t>(row) * imgWidth + col) * 3;
            const unsigned int r = readSample(dataPtr, bitDepth, base + 0);
            const unsigned int g = readSample(dataPtr, bitDepth, base + 1);
            const unsigned int b = readSample(dataPtr, bitDepth, base + 2);
            dst.append(QString("[%1, %2, %3]").arg(r).arg(g).arg(b));
        });
}

void appendSingleChannelMatrix(QString &out,
                               const unsigned char *dataPtr,
                               int bitDepth,
                               int imgWidth,
                               int roiTop, int roiBottom,
                               int roiLeft, int roiRight)
{
    appendMatrix2D(out, roiTop, roiBottom, 1, roiLeft, roiRight, 1,
        [dataPtr, bitDepth, imgWidth](int row, int col, QString &dst) {
            const size_t idx = static_cast<size_t>(row) * imgWidth + col;
            dst.append(QString::number(readSample(dataPtr, bitDepth, idx)));
        });
}

void appendChannelStats(QString &out, const char *label, const std::vector<unsigned int> &values)
{
    unsigned int mean = 0;
    unsigned int stddev = 0;
    unsigned long long variance = 0;
    computeRoiDataStats(values, mean, variance, stddev);
    out.append(QString("%1 mean=%2, var=%3, std_dev=%4\n").arg(label).arg(mean).arg(variance).arg(stddev));
}

int alignEven(int v)
{
    return ((v & 0x1) != 0) ? (v + 1) : v;
}

int alignOdd(int v)
{
    return ((v & 0x1) != 0) ? v : (v + 1);
}
} // namespace

QString ImageWidget::generateRoiDataStr()
{
    const int roi_left = qBound(0, static_cast<int>(static_cast<float>(qMin(ptCodInfo.originPaintCoordinates[0].x(), ptCodInfo.originPaintCoordinates[1].x())) / ptCodInfo.originScaleRatio), pixMap->width());
    const int roi_right = qBound(0, static_cast<int>(static_cast<float>(qMax(ptCodInfo.originPaintCoordinates[0].x(), ptCodInfo.originPaintCoordinates[1].x())) / ptCodInfo.originScaleRatio), pixMap->width());
    const int roi_top = qBound(0, static_cast<int>(static_cast<float>(qMin(ptCodInfo.originPaintCoordinates[0].y(), ptCodInfo.originPaintCoordinates[1].y())) / ptCodInfo.originScaleRatio), pixMap->height());
    const int roi_bottom = qBound(0, static_cast<int>(static_cast<float>(qMax(ptCodInfo.originPaintCoordinates[0].y(), ptCodInfo.originPaintCoordinates[1].y())) / ptCodInfo.originScaleRatio), pixMap->height());

    const int pixCnt = (roi_right - roi_left) * (roi_bottom - roi_top);
    if (pixCnt > 4096) // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    {
        const auto ans = QMessageBox::question(this, tr("warning"), tr("pixel in roi count > 4096, are you sure to export?"), QMessageBox::StandardButton::Yes, QMessageBox::StandardButton::No);
        if (ans != QMessageBox::StandardButton::Yes)
        {
            return {};
        }
    }

    QString roiPixelValStr = QString("IMAGE:%1\nL:%2, R:%3, T:%4, B:%5\n").arg(*imgName).arg(roi_left).arg(roi_right).arg(roi_top).arg(roi_bottom);
    const int imgWidth = pixMap->width();

    if (openedImgType == OpenedImageType::NORMAL_IMG)
    {
        appendMatrix2D(roiPixelValStr, roi_top, roi_bottom, 1, roi_left, roi_right, 1,
            [this](int row, int col, QString &dst) {
                const QColor c = pixMap->pixelColor(col, row);
                dst.append(QString("[%1, %2, %3]").arg(c.red()).arg(c.green()).arg(c.blue()));
            });
    }
    else if (openedImgType == OpenedImageType::PGM_IMG)
    {
        appendSingleChannelMatrix(roiPixelValStr, pgmDataPtr, pgmDataBit, imgWidth, roi_top, roi_bottom, roi_left, roi_right);
    }
    else if (openedImgType == OpenedImageType::PNM_IMG)
    {
        if (pixMap->format() == QImage::Format_Grayscale8)
        {
            appendSingleChannelMatrix(roiPixelValStr, pnmDataPtr, pnmDataBit, imgWidth, roi_top, roi_bottom, roi_left, roi_right);
        }
        else
        {
            appendInterleavedRgbMatrix(roiPixelValStr, pnmDataPtr, pnmDataBit, imgWidth, roi_top, roi_bottom, roi_left, roi_right);
        }
    }
    else if (openedImgType == OpenedImageType::RGB_IMG)
    {
        appendInterleavedRgbMatrix(roiPixelValStr, rgbDataPtr, rgbDataBit, imgWidth, roi_top, roi_bottom, roi_left, roi_right);
    }
    else if (openedImgType == OpenedImageType::RAW_IMG)
    {
        const bool isBigEndian = (rawByteOrderType == ByteOrderType::RAW_BIG_ENDIAN);
        std::vector<unsigned int> roi_r;
        std::vector<unsigned int> roi_g;
        std::vector<unsigned int> roi_b;
        std::vector<unsigned int> roi_ir;
        std::vector<unsigned int> roi_y;

        appendMatrix2D(roiPixelValStr, roi_top, roi_bottom, 1, roi_left, roi_right, 1,
            [&](int row, int col, QString &dst) {
                const unsigned int gray = readSample(rawDataPtr, rawDataBit, static_cast<size_t>(row) * imgWidth + col, isBigEndian);
                dst.append(QString::number(gray));

                switch (getPixType(row, col, rawBayerType))
                {
                case BayerPixelType::PIX_R:
                    roi_r.push_back(gray);
                    break;
                case BayerPixelType::PIX_GR:
                case BayerPixelType::PIX_GB:
                    roi_g.push_back(gray);
                    break;
                case BayerPixelType::PIX_B:
                    roi_b.push_back(gray);
                    break;
                case BayerPixelType::PIX_IR:
                    roi_ir.push_back(gray);
                    break;
                case BayerPixelType::PIX_Y:
                    roi_y.push_back(gray);
                    break;
                default:
                    break;
                }
            });
        roiPixelValStr.append('\n');

        if (rawBayerType >= BayerPatternType::RGGB && rawBayerType <= BayerPatternType::BGGR) // 2x2 bayer
        {
            appendChannelStats(roiPixelValStr, "R", roi_r);
            appendChannelStats(roiPixelValStr, "G", roi_g);
            appendChannelStats(roiPixelValStr, "B", roi_b);
        }
        else if (rawBayerType >= BayerPatternType::RGGIR && rawBayerType <= BayerPatternType::IRGGB) // rgbir 4x4
        {
            appendChannelStats(roiPixelValStr, "R", roi_r);
            appendChannelStats(roiPixelValStr, "G", roi_g);
            appendChannelStats(roiPixelValStr, "B", roi_b);
            appendChannelStats(roiPixelValStr, "IR", roi_ir);
        }
        else // mono
        {
            appendChannelStats(roiPixelValStr, "Y", roi_y);
        }
    }
    else if (openedImgType == OpenedImageType::YUV_IMG)
    {
        exportRoiYuvData(roiPixelValStr, roi_top, roi_bottom, roi_left, roi_right);
    }
    return roiPixelValStr;
}

void ImageWidget::exportRoiYuvData(QString &roiPixelValStr, int roi_top, int roi_bottom, int roi_left, int roi_right)
{
    const int yWidth = pixMap->width();
    const int yHeight = pixMap->height();
    const size_t planeSize = static_cast<size_t>(yWidth) * yHeight;

    auto appendPlane = [&](const char *header,
                           int rowStart, int rowEnd, int rowStep,
                           int colStart, int colEnd, int colStep,
                           bool trailingNewline,
                           auto &&indexOf) {
        if (header != nullptr)
        {
            roiPixelValStr.append(header);
        }
        appendMatrix2D(roiPixelValStr, rowStart, rowEnd, rowStep, colStart, colEnd, colStep,
            [this, &indexOf](int row, int col, QString &dst) {
                dst.append(QString::number(readSample(yuvDataPtr, yuvDataBit, indexOf(row, col))));
            });
        if (trailingNewline)
        {
            roiPixelValStr.append('\n');
        }
    };

    const auto planarYIndex = [yWidth](int row, int col) -> size_t {
        return static_cast<size_t>(row) * yWidth + col;
    };

    if (yuvType == YuvType::YUV444_INTERLEAVE)
    {
        appendPlane("Y: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true,
            [yWidth](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 3 + 0; });
        appendPlane("U: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true,
            [yWidth](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 3 + 1; });
        appendPlane("V: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, false,
            [yWidth](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 3 + 2; });
    }
    else if (yuvType == YuvType::YUV444_PLANAR)
    {
        appendPlane("Y: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true, planarYIndex);
        appendPlane("U: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true,
            [planeSize, yWidth](int row, int col) { return planeSize + static_cast<size_t>(row) * yWidth + col; });
        appendPlane("V: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, false,
            [planeSize, yWidth](int row, int col) { return planeSize * 2 + static_cast<size_t>(row) * yWidth + col; });
    }
    else if (yuvType == YuvType::YUV422_UYVY || yuvType == YuvType::YUV422_YUYV)
    {
        const size_t yOff = (yuvType == YuvType::YUV422_UYVY) ? 1 : 0;
        const size_t uvOff = 1 - yOff;
        appendPlane("Y: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true,
            [yWidth, yOff](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 2 + yOff; });
        appendPlane("U: \n", roi_top, roi_bottom, 1, alignEven(roi_left), roi_right, 2, true,
            [yWidth, uvOff](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 2 + uvOff; });
        appendPlane("V: \n", roi_top, roi_bottom, 1, alignOdd(roi_left), roi_right, 2, false,
            [yWidth, uvOff](int row, int col) { return (static_cast<size_t>(row) * yWidth + col) * 2 + uvOff; });
    }
    else if (yuvType == YuvType::YUV420_NV12 || yuvType == YuvType::YUV420_NV21)
    {
        const size_t uOff = (yuvType == YuvType::YUV420_NV12) ? 0 : 1;
        const size_t vOff = 1 - uOff;
        const int rowStart = alignEven(roi_top);
        const int colStart = alignEven(roi_left);
        appendPlane("Y: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true, planarYIndex);
        appendPlane("U: \n", rowStart, roi_bottom, 2, colStart, roi_right, 2, true,
            [planeSize, yWidth, uOff](int row, int col) { return planeSize + static_cast<size_t>(row / 2) * yWidth + col + uOff; });
        appendPlane("V: \n", rowStart, roi_bottom, 2, colStart, roi_right, 2, false,
            [planeSize, yWidth, vOff](int row, int col) { return planeSize + static_cast<size_t>(row / 2) * yWidth + col + vOff; });
    }
    else if (yuvType == YuvType::YUV420P_YU12 || yuvType == YuvType::YUV420P_YV12)
    {
        const size_t chromaPlaneSize = planeSize / 4;
        const size_t uBase = (yuvType == YuvType::YUV420P_YU12) ? planeSize : (planeSize + chromaPlaneSize);
        const size_t vBase = (yuvType == YuvType::YUV420P_YU12) ? (planeSize + chromaPlaneSize) : planeSize;
        const int rowStart = alignEven(roi_top);
        const int colStart = alignEven(roi_left);
        const int halfWidth = yWidth / 2;
        appendPlane("Y: \n", roi_top, roi_bottom, 1, roi_left, roi_right, 1, true, planarYIndex);
        appendPlane("U: \n", rowStart, roi_bottom, 2, colStart, roi_right, 2, true,
            [uBase, halfWidth](int row, int col) { return uBase + static_cast<size_t>(row / 2) * halfWidth + col / 2; });
        appendPlane("V: \n", rowStart, roi_bottom, 2, colStart, roi_right, 2, false,
            [vBase, halfWidth](int row, int col) { return vBase + static_cast<size_t>(row / 2) * halfWidth + col / 2; });
    }
    else if (yuvType == YuvType::YUV400)
    {
        appendPlane(nullptr, roi_top, roi_bottom, 1, roi_left, roi_right, 1, false, planarYIndex);
    }
}

void ImageWidget::showRoiDataToText()
{
    const QString roiPixelValStr = generateRoiDataStr();
    if (roiPixelValStr.isEmpty())
    {
        return;
    }

    RoiDataShowDlg detailDlg(this);
    detailDlg.setRoiExportText(roiPixelValStr);
    detailDlg.exec();
}

void ImageWidget::exportRoiDataToDisk()
{
    const QString roiPixelValStr = generateRoiDataStr();
    if (roiPixelValStr.isEmpty())
    {
        return;
    }

    const QFileInfo curImgInfo(*imgName);
    const QDir targetDir = curImgInfo.absoluteDir();
    const QString targetDirName = curImgInfo.absolutePath();
    if (!targetDir.exists())
    {
        const QString errMsg = targetDirName + tr(" not exist!");
        QMessageBox::warning(this, tr("error"), errMsg);
        return;
    }

    const QString targetTxtPathName = QString("%1/%2_.txt").arg(targetDirName, curImgInfo.baseName());
    const QString userSelFn = QFileDialog::getSaveFileName(this, tr("save roi data to text file"), targetTxtPathName, "Text files(*.txt *.TXT );;All files(*.*)");

    if (!userSelFn.isEmpty())
    {
        QFile file(userSelFn);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&file);
            out << roiPixelValStr;
        }
    }
}
