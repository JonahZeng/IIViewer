#include "config.h"
#include "IIViewer.h"
#include "RgbFileInfoDlg.h"
#include <QFileInfo>
#include <QImageReader>
#include <QMessageBox>
#include <array>
#include <utility>
#include <libheif/heif.h>
#include <dng/dng_parser.h>

namespace
{
int pixSizeFromBitDepth(int bitDepth, int maxBits)
{
    if (bitDepth <= BIT8)
    {
        return 1;
    }
    if (bitDepth <= BIT16)
    {
        return 2;
    }
    if (maxBits >= BIT32 && bitDepth <= BIT32)
    {
        return 4;
    }
    return 0;
}

qint64 yuvBufferByteSize(YuvType tp, int pixSize, int width, int height)
{
    const qint64 pixelCount = static_cast<qint64>(width) * height;
    switch (tp)
    {
    case YuvType::YUV444_INTERLEAVE:
    case YuvType::YUV444_PLANAR:
        return pixelCount * pixSize * 3;
    case YuvType::YUV422_UYVY:
    case YuvType::YUV422_YUYV:
    case YuvType::YUV422_YUYV_AS1:
    case YuvType::YUV422_UYVY_AS1:
        return pixelCount * pixSize * 2;
    case YuvType::YUV420_NV12:
    case YuvType::YUV420_NV21:
    case YuvType::YUV420P_YU12:
    case YuvType::YUV420P_YV12:
        return pixelCount * pixSize * 3 / 2;
    case YuvType::YUV400:
        return pixelCount * pixSize;
    default:
        return 0;
    }
}
} // namespace

bool IIViewer::loadRgbFile(const QString &fileName, int scrollArea, bool reload)
{
    RgbFileInfoDlg dlg(this);

    dlg.ui.bitDepthSpinBox->setValue(settings.rgb_bitDepth);
    dlg.ui.widthLineEdit->setText(QString::number(settings.rgb_width));
    dlg.ui.heightLineEdit->setText(QString::number(settings.rgb_height));

    if (dlg.exec() != RgbFileInfoDlg::Accepted)
    {
        return false;
    }

    const int bitDepth = dlg.ui.bitDepthSpinBox->value();
    const int pixSize = pixSizeFromBitDepth(bitDepth, BIT16);
    if (pixSize == 0)
    {
        QMessageBox::warning(this, tr("error"), tr("rgb bits > 16"), QMessageBox::StandardButton::Ok);
        return false;
    }

    const int width = dlg.ui.widthLineEdit->text().toInt();
    const int height = dlg.ui.heightLineEdit->text().toInt();
    // 8bit: 1 byte per component; >8bit: 2 bytes, LSB aligned, little-endian
    const qint64 totalSize = static_cast<qint64>(width) * height * pixSize * 3;

    settings.rgb_bitDepth = bitDepth;
    settings.rgb_width = width;
    settings.rgb_height = height;

    if (totalSize > QFileInfo(fileName).size())
    {
        QMessageBox::warning(this, tr("error"), tr("rgb file size < your require"), QMessageBox::StandardButton::Ok);
        return false;
    }

    return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                             [bitDepth, width, height, pixSize](ImageWidget *widget) {
                                 widget->setRgbPixmap(bitDepth, width, height, pixSize);
                             });
}

bool IIViewer::loadYuvFile(const QString &fileName, int scrollArea, bool reload)
{
    YuvFileInfoDlg dlg(this);

    const auto yuvtp = settings.yuvType;
    if (yuvtp >= YuvType::YUV444_INTERLEAVE && yuvtp <= YuvType::YUV422_UYVY_AS1)
    {
        dlg.ui.formatComboBox->setCurrentIndex(static_cast<int>(yuvtp));
    }
    dlg.ui.bitDepthSpinBox->setValue(settings.yuv_bitDepth);
    dlg.ui.widthLineEdit->setText(QString::number(settings.yuv_width));
    dlg.ui.heightLineEdit->setText(QString::number(settings.yuv_height));

    if (dlg.exec() != YuvFileInfoDlg::Accepted)
    {
        return false;
    }

    const int bitDepth = dlg.ui.bitDepthSpinBox->value();
    const int pixSize = pixSizeFromBitDepth(bitDepth, BIT16);
    if (pixSize == 0)
    {
        QMessageBox::warning(this, tr("error"), tr("yuv bits > 16"), QMessageBox::StandardButton::Ok);
        return false;
    }

    const int width = dlg.ui.widthLineEdit->text().toInt();
    const int height = dlg.ui.heightLineEdit->text().toInt();
    const int curIdx = dlg.ui.formatComboBox->currentIndex();
    YuvType yuv_tp = YuvType::YUV444_INTERLEAVE;
    qint64 totalSize = 0;
    if (curIdx >= static_cast<int>(YuvType::YUV444_INTERLEAVE) &&
        curIdx <= static_cast<int>(YuvType::YUV422_UYVY_AS1))
    {
        yuv_tp = static_cast<YuvType>(curIdx);
        totalSize = yuvBufferByteSize(yuv_tp, pixSize, width, height);
    }

    settings.yuvType = yuv_tp;
    settings.yuv_bitDepth = bitDepth;
    settings.yuv_width = width;
    settings.yuv_height = height;

    if (totalSize > QFileInfo(fileName).size())
    {
        QMessageBox::warning(this, tr("error"), tr("yuv file size < your require"), QMessageBox::StandardButton::Ok);
        return false;
    }

    return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                             [yuv_tp, bitDepth, width, height, pixSize](ImageWidget *widget) {
                                 widget->setPixmap(yuv_tp, bitDepth, width, height, pixSize);
                             });
}

bool IIViewer::loadRawFile(const QString &fileName, int scrollArea, bool reload)
{
    RawFileInfoDlg dlg(this);
    const std::array<std::pair<BayerPatternType, QRadioButton *>, 13> bayerButtons = {{
        {BayerPatternType::RGGB, dlg.ui.RGGBRadioButton},
        {BayerPatternType::GRBG, dlg.ui.GRBGRadioButton},
        {BayerPatternType::GBRG, dlg.ui.GBRGRadioButton},
        {BayerPatternType::BGGR, dlg.ui.BGGRRadioButton},
        {BayerPatternType::RGGIR, dlg.ui.RGGIRRadioButton},
        {BayerPatternType::BGGIR, dlg.ui.BGGIRRadioButton},
        {BayerPatternType::GRIRG, dlg.ui.GRIRGRadioButton},
        {BayerPatternType::GBIRG, dlg.ui.GBIRGRadioButton},
        {BayerPatternType::GIRRG, dlg.ui.GIRRGRadioButton},
        {BayerPatternType::GIRBG, dlg.ui.GIRBGRadioButton},
        {BayerPatternType::IRGGR, dlg.ui.IRGGRRadioButton},
        {BayerPatternType::IRGGB, dlg.ui.IRGGBRadioButton},
        {BayerPatternType::MONO, dlg.ui.MONORadioButton},
    }};

    for (const auto &entry : bayerButtons)
    {
        if (entry.first == settings.rawByType)
        {
            entry.second->setChecked(true);
            break;
        }
    }

    if (settings.rawByteOrder == ByteOrderType::RAW_LITTLE_ENDIAN)
    {
        dlg.ui.little_endian->setChecked(true);
    }
    else if (settings.rawByteOrder == ByteOrderType::RAW_BIG_ENDIAN)
    {
        dlg.ui.big_endian->setChecked(true);
    }

    dlg.ui.BitDepthComboBox->setCurrentText(
        settings.raw_compact ? QString("%1-comp").arg(settings.raw_bitDepth)
                             : QString::number(settings.raw_bitDepth));
    dlg.ui.WidthLineEdit->setText(QString::number(settings.raw_width));
    dlg.ui.HeightLineEdit->setText(QString::number(settings.raw_height));

    if (dlg.exec() != RawFileInfoDlg::Accepted)
    {
        return false;
    }

    BayerPatternType bay = BayerPatternType::BAYER_UNKNOW;
    for (const auto &entry : bayerButtons)
    {
        if (entry.second->isChecked())
        {
            bay = entry.first;
            break;
        }
    }

    const ByteOrderType order = dlg.ui.big_endian->isChecked()
                                    ? ByteOrderType::RAW_BIG_ENDIAN
                                    : ByteOrderType::RAW_LITTLE_ENDIAN;

    bool isInt = false;
    const QString bitOptionStr = dlg.ui.BitDepthComboBox->currentText();
    int bitDepth = bitOptionStr.toInt(&isInt, 10); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    bool rawCompact = false;
    if (!isInt && bitOptionStr.endsWith(QStringLiteral("-comp"))) // 12-comp, sep by '-'
    {
        bitDepth = bitOptionStr.split(QChar('-')).at(0).toInt();
        rawCompact = true;
    }
    const int width = dlg.ui.WidthLineEdit->text().toInt();
    const int height = dlg.ui.HeightLineEdit->text().toInt();

    settings.rawByType = bay;
    settings.raw_bitDepth = bitDepth;
    settings.raw_width = width;
    settings.raw_height = height;
    settings.rawByteOrder = order;
    settings.raw_compact = rawCompact;

    const int pixSize = pixSizeFromBitDepth(bitDepth, BIT32);
    const qint64 requiredSize = rawCompact
                                    ? (static_cast<qint64>(width) * height * bitDepth / BIT8)
                                    : (static_cast<qint64>(pixSize) * width * height);
    if (requiredSize > QFileInfo(fileName).size())
    {
        QMessageBox::information(this, tr("error"), tr("raw file size < your input"), QMessageBox::StandardButton::Ok);
        return false;
    }

    return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                             [bay, order, bitDepth, rawCompact, width, height](ImageWidget *widget) {
                                 widget->setPixmap(bay, order, bitDepth, rawCompact, width, height);
                             });
}

bool IIViewer::loadPnmFile(const QString &fileName, int scrollArea, bool reload)
{
    return loadStandardImageFile(fileName, scrollArea, reload, false);
}

bool IIViewer::loadPgmFile(const QString &fileName, int scrollArea, bool reload)
{
    return loadStandardImageFile(fileName, scrollArea, reload, false);
}

bool IIViewer::loadHeifFile(const QString &fileName, int scrollArea, bool reload)
{
    // Load HEIC image using libheif
    heif_context *ctx = heif_context_alloc();
    if (ctx == nullptr)
    {
        QMessageBox::information(this, tr("error"), QStringLiteral("Failed to allocate heif context for ") + fileName, QMessageBox::StandardButton::Ok);
        return false;
    }

    heif_error error = heif_context_read_from_file(ctx, fileName.toUtf8().constData(), nullptr);
    if (error.code != heif_error_Ok)
    {
        QMessageBox::information(this, tr("error"),
                                 QStringLiteral("Failed to read HEIC file: ") + fileName + QStringLiteral("\nError: ") + error.message,
                                 QMessageBox::StandardButton::Ok);
        heif_context_free(ctx);
        return false;
    }

    heif_image_handle *handle = nullptr; // NOLINT(misc-const-correctness)
    error = heif_context_get_primary_image_handle(ctx, &handle);
    if (error.code != heif_error_Ok)
    {
        QMessageBox::information(this, tr("error"), QStringLiteral("Failed to get primary image handle from ") + fileName, QMessageBox::StandardButton::Ok);
        heif_context_free(ctx);
        return false;
    }

    const int width = heif_image_handle_get_width(handle);
    const int height = heif_image_handle_get_height(handle);
    const int lumaBitDepth = heif_image_handle_get_luma_bits_per_pixel(handle);
    const int chromaBitDepth = heif_image_handle_get_chroma_bits_per_pixel(handle);
    heif_colorspace csp = heif_colorspace::heif_colorspace_undefined;
    heif_chroma cch = heif_chroma::heif_chroma_undefined;
    heif_image_handle_get_preferred_decoding_colorspace(handle, &csp, &cch);

    heif_image_handle_release(handle);
    heif_context_free(ctx);

    if (lumaBitDepth > BIT8 || chromaBitDepth > BIT8 || csp != heif_colorspace::heif_colorspace_YCbCr ||
        (cch != heif_chroma::heif_chroma_420 && cch != heif_chroma::heif_chroma_422 && cch != heif_chroma::heif_chroma_444))
    {
        QMessageBox::information(this, tr("error"),
                                 QStringLiteral("Failed to decode HEIC image: ") + fileName + QStringLiteral("\nError: not 8bit yuv image"),
                                 QMessageBox::StandardButton::Ok);
        return false;
    }

    return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                             [](ImageWidget *widget) { widget->setPixmap(); });
}

bool IIViewer::loadDngFile(const QString &fileName, int scrollArea, bool reload)
{
    const dng::DngImage dngImg = dng::DngParser::parse(fileName.toStdString());
    const int bitDepth = dngImg.bits_per_sample;
    const int width = static_cast<int>(dngImg.width);
    const int height = static_cast<int>(dngImg.height);

    if (dngImg.photometric_interpretation == 32803) // CFA
    {
        if (dngImg.cfa_layout != 1 || dngImg.cfa_repeat_cols != 2 || dngImg.cfa_repeat_rows != 2) // not rectangular 2x2 bayer
        {
            QMessageBox::warning(this, tr("warning"), tr("not a 2x2 bayer raw!"), QMessageBox::StandardButton::Ok);
            return false;
        }

        constexpr std::array<std::pair<std::array<uint8_t, 4>, BayerPatternType>, 4> cfaTable = {{
            {{0, 1, 1, 2}, BayerPatternType::RGGB},
            {{1, 0, 2, 1}, BayerPatternType::GRBG},
            {{1, 2, 0, 1}, BayerPatternType::GBRG},
            {{2, 1, 1, 0}, BayerPatternType::BGGR},
        }};

        BayerPatternType bay = BayerPatternType::BAYER_UNKNOW;
        if (dngImg.cfa_pattern.size() >= 4)
        {
            const std::array<uint8_t, 4> pat = {
                dngImg.cfa_pattern[0], dngImg.cfa_pattern[1], dngImg.cfa_pattern[2], dngImg.cfa_pattern[3]
            };
            for (const auto &entry : cfaTable)
            {
                if (entry.first == pat)
                {
                    bay = entry.second;
                    break;
                }
            }
        }
        if (bay == BayerPatternType::BAYER_UNKNOW)
        {
            QMessageBox::warning(this, tr("warning"), tr("bayer not one of RGGB/GRBG/GBRG/BGGR !"), QMessageBox::StandardButton::Ok);
            return false;
        }

        constexpr bool rawCompact = false;
        constexpr ByteOrderType order = ByteOrderType::RAW_LITTLE_ENDIAN;
        return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                                 [bay, order, bitDepth, rawCompact, width, height, &dngImg](ImageWidget *widget) {
                                     widget->setDngRawPixmap(bay, order, bitDepth, rawCompact, width, height, dngImg.raw_pixels.data());
                                 });
    }

    if (dngImg.photometric_interpretation == 34892) // LinearRaw
    {
        if (dngImg.samples_per_pixel != 3)
        {
            QMessageBox::warning(this, tr("warning"), tr("samples_per_pixel != 3"), QMessageBox::StandardButton::Ok);
            return false;
        }
        return commitLoadedImage(scrollArea, fileName, QSize(width, height), reload,
                                 [bitDepth, width, height, &dngImg](ImageWidget *widget) {
                                     widget->setDngPnmPixmap(bitDepth, width, height, dngImg.raw_pixels.data());
                                 });
    }
    return false;
}
