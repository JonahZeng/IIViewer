#pragma once
#include "common_type.h"
#include "IIVOptionDialog.h"
#include <QColor>
#include <QDateTime>
#include <QJsonObject>
#include <QString>

class AppSettings
{
public:
    AppSettings();

    QString workPath;
    YuvType yuvType = YuvType::YUV444_INTERLEAVE;
    int yuv_bitDepth = 8;
    int yuv_width = 0;
    int yuv_height = 0;
    int rgb_bitDepth = 8;
    int rgb_width = 0;
    int rgb_height = 0;
    BayerPatternType rawByType = BayerPatternType::RGGB;
    int raw_bitDepth = 8;
    int raw_width = 0;
    int raw_height = 0;
    ByteOrderType rawByteOrder = ByteOrderType::RAW_LITTLE_ENDIAN;
    bool raw_compact = false;
    QString theme;
    IIVOptionDialog::ColorScheme colorScheme = IIVOptionDialog::ColorScheme::LIGHT;
    int uv_value_disp_mode = 0; // 0:0=gray 1: half-max=gray
    IIVOptionDialog::PaintPixValBgColor pix_val_bg_index = IIVOptionDialog::PaintPixValBgColor::RED;
    QColor pix_val_cus_bg_color{0, 0, 0};
    QString uiFontFamily;
    int uiFontPointSize = 0;
    bool workAreaDoubleImgMode = false;
    QRect windowGeometry{0, 0, 800, 600};
    QString windowScreenName;
    bool windowMaximized = false;
    QColor penColor;
    bool dataAnalyseDockVisible = false;
    bool playListDockVisible = false;
    QDateTime lastUpdateCheckTime; // 上次成功检查更新的时间，无效表示从未检查过

    bool loadSettingsFromFile();
    void dumpSettingsToFile();

private:
    void read(const QJsonObject &json);
    void write(QJsonObject &json) const;
};
