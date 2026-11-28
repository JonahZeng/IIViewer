#include "CurveAdjustDialog.h"
// #include "ImageWidget.h"
#include "ColorSpaceCvt.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QGroupBox>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QDebug>
#include <QtMath>
#include <QtCharts/QValueAxis>
#include <QGraphicsSceneEvent>


CurveAdjustChart::CurveAdjustChart(quint16 srcImgBits) : m_currentSpSeries(nullptr), m_currentScaSeries(nullptr),
    m_selectedPointIdx(-1), m_dragging(false), m_srcImgBits(srcImgBits)
{
    initUI();
}

void CurveAdjustChart::initUI()
{
    const quint32 x_max = (1U << m_srcImgBits) - 1U;
    // 创建坐标轴
    QValueAxis* m_axisX = new QValueAxis();
    QValueAxis* m_axisY = new QValueAxis();
    m_axisX->setRange(0, x_max);
    m_axisY->setRange(0, 255);
    m_axisX->setTitleText(tr("Input"));
    m_axisY->setTitleText(tr("Output"));
    m_axisX->setLabelFormat("%d");
    m_axisY->setLabelFormat("%d");
    addAxis(m_axisX, Qt::AlignmentFlag::AlignBottom);
    addAxis(m_axisY, Qt::AlignmentFlag::AlignLeft);

    m_currentSpSeries = new QSplineSeries();
    m_currentScaSeries = new QScatterSeries();
    addSeries(m_currentSpSeries);
    addSeries(m_currentScaSeries);

    m_currentSpSeries->attachAxis(m_axisX);
    m_currentSpSeries->attachAxis(m_axisY);
    m_currentScaSeries->attachAxis(m_axisX);
    m_currentScaSeries->attachAxis(m_axisY);

    m_currentScaSeries->setMarkerSize(12);
    m_currentScaSeries->setMarkerShape(QScatterSeries::MarkerShape::MarkerShapeCircle);
    // 设置散点系列可点击
    m_currentScaSeries->setPointsVisible(true);

    connect(m_currentScaSeries, &QScatterSeries::pressed, this, &CurveAdjustChart::pointSelected);
}

void CurveAdjustChart::pointSelected(QPointF pst)
{
    int k_cnt = 0;
    for(const QPointF& p_t: m_currentScaSeries->points())
    {
        if(p_t == pst)
        {
            m_selectedPointIdx = k_cnt;
            m_dragging = true;
            grabMouse();
            break;
        }
        k_cnt += 1;
    }
}

void CurveAdjustChart::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    Q_UNUSED(event);
}

void CurveAdjustChart::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if(m_dragging && event->button() == Qt::MouseButton::LeftButton)
    {
        ungrabMouse();
        m_selectedPointIdx = -1;
        m_dragging = false;
    }
}

void CurveAdjustChart::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if(m_dragging)
    {
        QPointF new_pos = mapToValue(event->pos(), m_currentScaSeries);
        auto old_x = m_currentScaSeries->at(m_selectedPointIdx).x();
        new_pos.setX(old_x);
        auto new_y = new_pos.y();
        new_pos.setY(CLIP3(new_y, 0.0, 255.0));
        m_currentScaSeries->replace(m_selectedPointIdx, new_pos);
        m_currentSpSeries->replace(m_selectedPointIdx, new_pos);
    }
}

CurveAdjustDialog::CurveAdjustDialog(QImage *disp_image, void* src_img, OpenedImageType img_type, quint16 src_img_bits, const std::array<QPoint, 9>& preset_curve, QWidget *parent)
    : QDialog(parent)
    , m_originalImage(src_img)
    , m_originImgType(img_type)
    , m_dispImage(disp_image)
    , m_yuvType(YuvType::YUV_UNKNOW)
    , m_chartView(nullptr)
    , m_chart(nullptr)
    , m_rgbCurve(preset_curve)
    , m_srcImgBits(src_img_bits)
{
    setModal(false); // 设置为非模态对话框
    setWindowTitle(tr("Curve Adjustment"));
    setMinimumSize(600, 600);
    initUI();

    // Calculate spline parameters from preset_curve and populate srcToDispLut
    calculateSplineLutFromCurve();
}

void CurveAdjustDialog::initUI()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    
    m_chartView = new QChartView(this);
    m_chart = new CurveAdjustChart(m_srcImgBits);
    m_chart->setTitle(tr("Curve Adjustment"));
    m_chart->legend()->hide();
    m_chartView->setChart(m_chart);
    m_chartView->setRenderHint(QPainter::RenderHint::Antialiasing);

    mainLayout->addWidget(m_chartView);
    
    // 按钮区域
    QHBoxLayout* buttonLayout = new QHBoxLayout();
    m_resetButton = new QPushButton(tr("Reset"));
    m_applyButton = new QPushButton(tr("Apply"));
    m_cancelButton = new QPushButton(tr("Cancel"));
    
    connect(m_resetButton, &QPushButton::clicked, this, &CurveAdjustDialog::onResetClicked);
    connect(m_applyButton, &QPushButton::clicked, this, &CurveAdjustDialog::onApplyClicked);
    connect(m_cancelButton, &QPushButton::clicked, this, &CurveAdjustDialog::onCancelClicked);
    
    buttonLayout->addWidget(m_resetButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_applyButton);
    buttonLayout->addWidget(m_cancelButton);
    
    mainLayout->addLayout(buttonLayout);

    m_applyButton->setFocus();
    
    // 更新图表显示
    updateChartFromCurve();
}

void CurveAdjustDialog::updateChartFromCurve()
{
    const QColor curveColor = Qt::GlobalColor::black;

    m_chart->m_currentSpSeries->clear();
    m_chart->m_currentScaSeries->clear();
    for (const QPoint& point : m_rgbCurve) {
        m_chart->m_currentSpSeries->append(point.x(), point.y());
        m_chart->m_currentScaSeries->append(point.x(), point.y());
    }
    
    QPen pen(curveColor);
    pen.setWidth(2);
    m_chart->m_currentSpSeries->setPen(pen);
    m_chart->m_currentScaSeries->setColor(curveColor);
}

void CurveAdjustDialog::updateCurveFromChart()
{
    for (int i = 0; i < 9; i++)
    {
        m_rgbCurve[i].setY(static_cast<int>(m_chart->m_currentSpSeries->at(i).y()));
    }
}

namespace
{
template <bool HighBit>
inline uint8_t lookupCurveLut(const std::array<uint32_t, 257> &lut, uint32_t val, int shift, uint32_t step)
{
    if constexpr (!HighBit)
    {
        return static_cast<uint8_t>(lut[val]);
    }
    else
    {
        const uint32_t idx0 = val >> shift;
        const uint32_t idx1 = qMin(idx0 + 1U, 256U);
        const uint32_t delta = val - (idx0 << shift);
        return static_cast<uint8_t>((lut[idx0] * (step - delta) + lut[idx1] * delta) >> shift);
    }
}

template <bool HighBit, typename T>
inline uint8_t downshiftChroma(T val, int shift)
{
    if constexpr (!HighBit)
    {
        return static_cast<uint8_t>(val);
    }
    else
    {
        return static_cast<uint8_t>(val >> shift);
    }
}

template <typename T, bool HighBit>
void applyGrayscaleCurve(const T *srcImg, QImage *dispImage, const std::array<uint32_t, 257> &lut, int shift, uint32_t step)
{
    const int imgW = dispImage->width();
    const int imgH = dispImage->height();
    for (int y = 0; y < imgH; y++)
    {
        const size_t rowBase = static_cast<size_t>(y) * imgW;
        for (int x = 0; x < imgW; x++)
        {
            const uint8_t outGray = lookupCurveLut<HighBit>(lut, srcImg[rowBase + x], shift, step);
            dispImage->setPixel(x, y, qRgb(outGray, outGray, outGray));
        }
    }
}

template <typename T, bool HighBit>
void applyInterleavedRgbCurve(const T *srcImg, QImage *dispImage, const std::array<uint32_t, 257> &lut, int shift, uint32_t step)
{
    const int imgW = dispImage->width();
    const int imgH = dispImage->height();
    for (int y = 0; y < imgH; y++)
    {
        const size_t rowBase = static_cast<size_t>(y) * imgW * 3;
        for (int x = 0; x < imgW; x++)
        {
            const size_t base = rowBase + static_cast<size_t>(x) * 3;
            const uint8_t outR = lookupCurveLut<HighBit>(lut, srcImg[base + 0], shift, step);
            const uint8_t outG = lookupCurveLut<HighBit>(lut, srcImg[base + 1], shift, step);
            const uint8_t outB = lookupCurveLut<HighBit>(lut, srcImg[base + 2], shift, step);
            dispImage->setPixel(x, y, qRgb(outR, outG, outB));
        }
    }
}

template <typename T, bool HighBit>
void applyYuvCurve(const T *srcImg, QImage *dispImage, YuvType yuvType, const std::array<uint32_t, 257> &lut, int shift, uint32_t step)
{
    if (yuvType == YuvType::YUV400)
    {
        applyGrayscaleCurve<T, HighBit>(srcImg, dispImage, lut, shift, step);
        return;
    }

    const int imgW = dispImage->width();
    const int imgH = dispImage->height();
    const size_t planeSize = static_cast<size_t>(imgH) * imgW;
    const int entirpixperline = static_cast<int>(dispImage->bytesPerLine() / 3);
    unsigned char *bufferShow = dispImage->bits();

    std::unique_ptr<uint8_t[]> yuvBuf8b;
    if (yuvType == YuvType::YUV420_NV12 || yuvType == YuvType::YUV420_NV21 ||
        yuvType == YuvType::YUV420P_YU12 || yuvType == YuvType::YUV420P_YV12)
    {
        yuvBuf8b.reset(new uint8_t[planeSize * 3 / 2]);
        for (size_t i = 0; i < planeSize; i++)
        {
            yuvBuf8b[i] = lookupCurveLut<HighBit>(lut, srcImg[i], shift, step);
        }
        const size_t chromaSize = planeSize / 2;
        for (size_t i = 0; i < chromaSize; i++)
        {
            yuvBuf8b[planeSize + i] = downshiftChroma<HighBit>(srcImg[planeSize + i], shift);
        }
    }
    else if (yuvType == YuvType::YUV422_UYVY || yuvType == YuvType::YUV422_YUYV)
    {
        const size_t totalSamples = planeSize * 2;
        const size_t yOff = (yuvType == YuvType::YUV422_UYVY) ? 1 : 0;
        const size_t uvOff = 1 - yOff;
        yuvBuf8b.reset(new uint8_t[totalSamples]);
        for (size_t i = 0; i < totalSamples; i += 2)
        {
            yuvBuf8b[i + yOff] = lookupCurveLut<HighBit>(lut, srcImg[i + yOff], shift, step);
            yuvBuf8b[i + uvOff] = downshiftChroma<HighBit>(srcImg[i + uvOff], shift);
        }
    }
    else if (yuvType == YuvType::YUV444_INTERLEAVE)
    {
        const size_t totalSamples = planeSize * 3;
        yuvBuf8b.reset(new uint8_t[totalSamples]);
        for (size_t i = 0; i < totalSamples; i += 3)
        {
            yuvBuf8b[i + 0] = lookupCurveLut<HighBit>(lut, srcImg[i + 0], shift, step);
            yuvBuf8b[i + 1] = downshiftChroma<HighBit>(srcImg[i + 1], shift);
            yuvBuf8b[i + 2] = downshiftChroma<HighBit>(srcImg[i + 2], shift);
        }
    }
    else if (yuvType == YuvType::YUV444_PLANAR)
    {
        yuvBuf8b.reset(new uint8_t[planeSize * 3]);
        for (size_t i = 0; i < planeSize; i++)
        {
            yuvBuf8b[i] = lookupCurveLut<HighBit>(lut, srcImg[i], shift, step);
        }
        const size_t chromaSize = planeSize * 2;
        for (size_t i = 0; i < chromaSize; i++)
        {
            yuvBuf8b[planeSize + i] = downshiftChroma<HighBit>(srcImg[planeSize + i], shift);
        }
    }
    else
    {
        return;
    }

    convertYUV2RGB888(yuvBuf8b.get(), bufferShow, 8, imgW, imgH, yuvType, entirpixperline);
}
} // namespace

void CurveAdjustDialog::applyCurveToImage()
{
    // 1. 根据originImgType和m_srcImgBits，转换m_originalImage类型
    // 2. 获取m_dispImage size
    // 3. 根据m_rgbCurve插值出完整的x-->y映射lut
    // 4. 像素索引x获得y
    const int img_w = m_dispImage->width();
    const int img_h = m_dispImage->height();
    calculateSplineLutFromCurve();

    const int shift = m_srcImgBits > 8 ? (m_srcImgBits - 8) : 0;
    const uint32_t step = 1U << shift;

    if (m_originImgType == OpenedImageType::NORMAL_IMG)
    {
        const QImage *src_img = reinterpret_cast<const QImage *>(m_originalImage);
        for (int y = 0; y < img_h; y++)
        {
            for (int x = 0; x < img_w; x++)
            {
                const QRgb rgb = src_img->pixel(x, y);
                m_dispImage->setPixel(x, y, qRgb(static_cast<int>(srcToDispLut[qRed(rgb)]),
                                                 static_cast<int>(srcToDispLut[qGreen(rgb)]),
                                                 static_cast<int>(srcToDispLut[qBlue(rgb)])));
            }
        }
    }
    else if (m_originImgType == OpenedImageType::PGM_IMG || m_originImgType == OpenedImageType::RAW_IMG)
    {
        if (m_srcImgBits <= 8)
        {
            applyGrayscaleCurve<uint8_t, false>(reinterpret_cast<const uint8_t *>(m_originalImage), m_dispImage, srcToDispLut, 0, 1U);
        }
        else if (m_srcImgBits <= 16)
        {
            applyGrayscaleCurve<uint16_t, true>(reinterpret_cast<const uint16_t *>(m_originalImage), m_dispImage, srcToDispLut, shift, step);
        }
        else if (m_originImgType == OpenedImageType::RAW_IMG && m_srcImgBits <= 28)
        {
            applyGrayscaleCurve<uint32_t, true>(reinterpret_cast<const uint32_t *>(m_originalImage), m_dispImage, srcToDispLut, shift, step);
        }
    }
    else if (m_originImgType == OpenedImageType::PNM_IMG)
    {
        if (m_srcImgBits <= 8)
        {
            applyInterleavedRgbCurve<uint8_t, false>(reinterpret_cast<const uint8_t *>(m_originalImage), m_dispImage, srcToDispLut, 0, 1U);
        }
        else if (m_srcImgBits <= 16)
        {
            applyInterleavedRgbCurve<uint16_t, true>(reinterpret_cast<const uint16_t *>(m_originalImage), m_dispImage, srcToDispLut, shift, step);
        }
    }
    else if (m_originImgType == OpenedImageType::YUV_IMG)
    {
        if (m_srcImgBits <= 8)
        {
            applyYuvCurve<uint8_t, false>(reinterpret_cast<const uint8_t *>(m_originalImage), m_dispImage, m_yuvType, srcToDispLut, 0, 1U);
        }
        else if (m_srcImgBits <= 16)
        {
            applyYuvCurve<uint16_t, true>(reinterpret_cast<const uint16_t *>(m_originalImage), m_dispImage, m_yuvType, srcToDispLut, shift, step);
        }
    }
}

void CurveAdjustDialog::onResetClicked()
{
    // qint32 max_v = (1 << m_srcImgBits) - 1;
    // qint32 v0 = (max_v + 1) / 8;
    // qint32 v1 = (max_v + 1) / 4;
    // qint32 v2 = (max_v + 1) * 3 / 8;
    // qint32 v3 = (max_v + 1) / 2;
    // qint32 v4 = (max_v + 1) * 5 / 8;
    // qint32 v5 = (max_v + 1) * 3 / 4;
    // qint32 v6 = (max_v + 1) * 7 / 8;

    // std::array<QPoint, 9> reset_curve = {QPoint{0, 0}, QPoint{v0, 32}, QPoint{v1, 64}, QPoint{v2, 96}, QPoint{v3, 128}, QPoint{v4, 160}, QPoint{v5, 192}, QPoint{v6, 224}, {max_v, 255}};

    m_rgbCurve.at(0).setY(0);
    m_rgbCurve.at(1).setY(32);
    m_rgbCurve.at(2).setY(64);
    m_rgbCurve.at(3).setY(96);
    m_rgbCurve.at(4).setY(128);
    m_rgbCurve.at(5).setY(160);
    m_rgbCurve.at(6).setY(192);
    m_rgbCurve.at(7).setY(224);
    m_rgbCurve.at(8).setY(255);

    updateChartFromCurve();
    applyCurveToImage();
    emit updateDisp(m_rgbCurve);
}

void CurveAdjustDialog::onApplyClicked()
{
    // accept();
    updateCurveFromChart();
    applyCurveToImage();
    emit updateDisp(m_rgbCurve);
}

void CurveAdjustDialog::onCancelClicked()
{
    reject();
}

void CurveAdjustDialog::calculateSplineLutFromCurve()
{
    // Convert QPoint array to QPointF vector for spline calculation
    QVector<QPointF> points;
    for (const auto &point : m_rgbCurve)
    {
        points.append(QPointF(point.x(), point.y()));
    }

    // Ensure points are sorted by x coordinate
    // std::sort(points.begin(), points.end(), 
    //           [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });

    const int n = static_cast<int>(points.size());
    if (n < 2)
    {
        // Not enough points for spline, use linear mapping
        const uint32_t step = (1U << m_srcImgBits) / 256U;
        for (int i = 0; i < 256; i++)
        {
            srcToDispLut[i] = i * step;
        }
        if (m_srcImgBits > 8)
        {
            srcToDispLut[255] -= 1;
        }
        return;
    }

    // Calculate natural cubic spline coefficients
    QVector<double> h(n - 1);  // differences between x values
    QVector<double> alpha(n);  // intermediate values
    QVector<double> l(n);      // diagonal elements
    QVector<double> mu(n);     // off-diagonal elements
    QVector<double> z(n);      // right-hand side
    QVector<double> c(n);      // second derivatives

    // Step 1: Calculate h[i] = x[i+1] - x[i]
    for (int i = 0; i < n - 1; i++)
    {
        h[i] = points[i + 1].x() - points[i].x();
    }

    // Step 2: Calculate alpha[i]
    for (int i = 1; i < n - 1; i++)
    {
        alpha[i] = (3.0 / h[i]) * (points[i + 1].y() - points[i].y()) -
                   (3.0 / h[i - 1]) * (points[i].y() - points[i - 1].y());
    }

    // Step 3: Solve tridiagonal system
    l[0] = 1.0;
    mu[0] = 0.0;
    z[0] = 0.0;

    for (int i = 1; i < n - 1; i++)
    {
        l[i] = 2.0 * (points[i + 1].x() - points[i - 1].x()) - h[i - 1] * mu[i - 1];
        mu[i] = h[i] / l[i];
        z[i] = (alpha[i] - h[i - 1] * z[i - 1]) / l[i];
    }

    l[n - 1] = 1.0;
    z[n - 1] = 0.0;
    c[n - 1] = 0.0;
    
    // Back substitution
    for (int i = n - 2; i >= 0; i--)
    {
        c[i] = z[i] - mu[i] * c[i + 1];
    }

    // Calculate b and d coefficients
    QVector<double> b(n - 1);
    QVector<double> d(n - 1);

    for (int i = 0; i < n - 1; i++)
    {
        b[i] = (points[i + 1].y() - points[i].y()) / h[i] -
               h[i] * (c[i + 1] + 2.0 * c[i]) / 3.0;
        d[i] = (c[i + 1] - c[i]) / (3.0 * h[i]);
    }

    // Populate srcToDispLut using spline interpolation
    const uint32_t max_input = (1U << m_srcImgBits) - 1U;
    
    for (int i = 0; i < 257; i++)
    {
        const double x = i < 256 ? static_cast<double>(i) * (max_input + 1) / 256.0 : max_input;
        
        // Find the segment that contains x
        int segment = 0;
        while (segment < n - 1 && x > points[segment + 1].x())
        {
            segment++;
        }
        
        if (segment >= n - 1)
        {
            // x is beyond the last point, use last point's y value
            srcToDispLut[i] = static_cast<uint32_t>(points[n - 1].y());
            continue;
        }
        
        if (x < points[0].x())
        {
            // x is before the first point, use first point's y value
            srcToDispLut[i] = static_cast<uint32_t>(points[0].y());
            continue;
        }
        
        // Evaluate cubic spline: S(x) = a + b*(x-x_i) + c*(x-x_i)^2 + d*(x-x_i)^3
        const double dx = x - points[segment].x();
        double y = points[segment].y() + 
                   b[segment] * dx + 
                   c[segment] * dx * dx + 
                   d[segment] * dx * dx * dx;
        
        // Clamp to valid range [0, 255]
        y = qBound(0.0, y, 255.0);
        srcToDispLut[i] = static_cast<uint32_t>(y);
    }

    // for(int i=0; i<257; i++)
    //     qDebug() << srcToDispLut[i];
}
