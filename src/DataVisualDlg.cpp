#include "DataVisualDlg.h"
#include <QGroupBox>
#include <QtDataVisualization/QValue3DAxis>
#include <array>
#include <cstdint>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
using QtDataVisualization::QSurfaceDataArray;
using QtDataVisualization::QSurfaceDataProxy;
using QtDataVisualization::QSurfaceDataRow;
using QtDataVisualization::QValue3DAxis;
#endif

namespace
{
constexpr int BIT8 = 8;
constexpr int BIT16 = 16;
constexpr int BIT32 = 32;

inline uint16_t swap16(uint16_t val)
{
    return static_cast<uint16_t>(((val & 0x00ffU) << 8) | ((val & 0xff00U) >> 8));
}

inline uint32_t swap32(uint32_t val)
{
    return ((val & 0x000000ffU) << 24) | ((val & 0x0000ff00U) << 8) |
           ((val & 0x00ff0000U) >> 8) | ((val & 0xff000000U) >> 24);
}

inline unsigned int readSample(const unsigned char *buffer, int bitDepth, size_t idx, bool bigEndian = false)
{
    if (bitDepth <= BIT8)
    {
        return buffer[idx];
    }
    if (bitDepth <= BIT16)
    {
        const uint16_t val = reinterpret_cast<const uint16_t *>(buffer)[idx];
        return bigEndian ? swap16(val) : val;
    }
    if (bitDepth <= BIT32)
    {
        const uint32_t val = reinterpret_cast<const uint32_t *>(buffer)[idx];
        return bigEndian ? swap32(val) : val;
    }
    return 0;
}

void readYuvPixel(YuvType yuvTp, const unsigned char *buffer, int bitDepth,
                  int lineWidth, int lineHeight, int col, int row,
                  unsigned int &yVal, unsigned int &uVal, unsigned int &vVal)
{
    const size_t planeSize = static_cast<size_t>(lineWidth) * lineHeight;
    const size_t planarIdx = static_cast<size_t>(row) * lineWidth + col;

    switch (yuvTp)
    {
    case YUV444_INTERLEAVE:
    {
        const size_t base = planarIdx * 3;
        yVal = readSample(buffer, bitDepth, base + 0);
        uVal = readSample(buffer, bitDepth, base + 1);
        vVal = readSample(buffer, bitDepth, base + 2);
        break;
    }
    case YUV444_PLANAR:
        yVal = readSample(buffer, bitDepth, planarIdx);
        uVal = readSample(buffer, bitDepth, planeSize + planarIdx);
        vVal = readSample(buffer, bitDepth, planeSize * 2 + planarIdx);
        break;
    case YUV422_UYVY:
    case YUV422_UYVY_AS1:
    {
        const size_t rowBase = static_cast<size_t>(row) * lineWidth * 2;
        yVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col) * 2 + 1);
        uVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col & ~1) * 2 + 0);
        vVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col | 1) * 2 + 0);
        break;
    }
    case YUV422_YUYV:
    case YUV422_YUYV_AS1:
    {
        const size_t rowBase = static_cast<size_t>(row) * lineWidth * 2;
        yVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col) * 2 + 0);
        uVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col & ~1) * 2 + 1);
        vVal = readSample(buffer, bitDepth, rowBase + static_cast<size_t>(col | 1) * 2 + 1);
        break;
    }
    case YUV420_NV12:
    case YUV420_NV21:
    {
        const size_t uvBase = planeSize + static_cast<size_t>(row / 2) * lineWidth + (col & ~1);
        const size_t uOff = (yuvTp == YUV420_NV12) ? 0 : 1;
        yVal = readSample(buffer, bitDepth, planarIdx);
        uVal = readSample(buffer, bitDepth, uvBase + uOff);
        vVal = readSample(buffer, bitDepth, uvBase + (1 - uOff));
        break;
    }
    case YUV420P_YU12:
    case YUV420P_YV12:
    {
        const size_t chromaPlane = planeSize / 4;
        const size_t chromaIdx = static_cast<size_t>(row / 2) * (lineWidth / 2) + (col / 2);
        const size_t uBase = (yuvTp == YUV420P_YU12) ? planeSize : (planeSize + chromaPlane);
        const size_t vBase = (yuvTp == YUV420P_YU12) ? (planeSize + chromaPlane) : planeSize;
        yVal = readSample(buffer, bitDepth, planarIdx);
        uVal = readSample(buffer, bitDepth, uBase + chromaIdx);
        vVal = readSample(buffer, bitDepth, vBase + chromaIdx);
        break;
    }
    case YUV400:
        yVal = readSample(buffer, bitDepth, planarIdx);
        uVal = 0;
        vVal = 0;
        break;
    default:
        yVal = 0;
        uVal = 0;
        vVal = 0;
        break;
    }
}

Q3DSurface::SelectionFlags selectionModeForId(int idx)
{
    switch (idx)
    {
    case 2:
        return Q3DSurface::SelectionItem;
    case 3:
        return Q3DSurface::SelectionItemAndRow | Q3DSurface::SelectionSlice | Q3DSurface::SelectionMultiSeries;
    case 4:
        return Q3DSurface::SelectionItemAndColumn | Q3DSurface::SelectionSlice | Q3DSurface::SelectionMultiSeries;
    default:
        return Q3DSurface::SelectionNone;
    }
}

template <typename SampleFn>
void populateSingleSeries(Q3DSurface *graph,
                          QSurface3DSeries *series0,
                          const std::array<QCheckBox *, 3> &checkBoxes,
                          int leftPos, int topPos, int width, int height,
                          const QColor &color,
                          const SampleFn &sampleAt)
{
    auto *dataArray = new QSurfaceDataArray;
    dataArray->reserve(height);
    for (int i = 0; i < height; ++i)
    {
        auto *row = new QSurfaceDataRow(width);
        for (int j = 0; j < width; ++j)
        {
            (*row)[j].setPosition(QVector3D(static_cast<float>(j), sampleAt(leftPos + j, topPos + i), static_cast<float>(i)));
        }
        dataArray->append(row);
    }
    series0->dataProxy()->resetArray(dataArray);
    series0->setBaseColor(color);
    series0->setVisible(true);
    checkBoxes[0]->setChecked(true);
    checkBoxes[1]->setChecked(false);
    checkBoxes[2]->setChecked(false);
    checkBoxes[1]->setDisabled(true);
    checkBoxes[2]->setDisabled(true);
    graph->addSeries(series0);
}

template <typename SampleFn>
void populateTripleSeries(Q3DSurface *graph,
                          const std::array<QSurface3DSeries *, 3> &seriesList,
                          const std::array<QCheckBox *, 3> &checkBoxes,
                          int leftPos, int topPos, int width, int height,
                          const std::array<QColor, 3> &colors,
                          const SampleFn &sampleTripletAt)
{
    std::array<QSurfaceDataArray *, 3> arrays = {
        new QSurfaceDataArray, new QSurfaceDataArray, new QSurfaceDataArray
    };
    for (auto *arr : arrays)
    {
        arr->reserve(height);
    }
    for (int i = 0; i < height; ++i)
    {
        std::array<QSurfaceDataRow *, 3> rows = {
            new QSurfaceDataRow(width), new QSurfaceDataRow(width), new QSurfaceDataRow(width)
        };
        for (int j = 0; j < width; ++j)
        {
            float c0 = 0.0F;
            float c1 = 0.0F;
            float c2 = 0.0F;
            sampleTripletAt(leftPos + j, topPos + i, c0, c1, c2);
            (*rows[0])[j].setPosition(QVector3D(static_cast<float>(j), c0, static_cast<float>(i)));
            (*rows[1])[j].setPosition(QVector3D(static_cast<float>(j), c1, static_cast<float>(i)));
            (*rows[2])[j].setPosition(QVector3D(static_cast<float>(j), c2, static_cast<float>(i)));
        }
        for (int k = 0; k < 3; ++k)
        {
            arrays[k]->append(rows[k]);
        }
    }
    for (int k = 0; k < 3; ++k)
    {
        seriesList[k]->dataProxy()->resetArray(arrays[k]);
        seriesList[k]->setBaseColor(colors[k]);
        seriesList[k]->setVisible(true);
        checkBoxes[k]->setChecked(true);
        graph->addSeries(seriesList[k]);
    }
}

void populateSurfaceData(Q3DSurface *graph,
                         const std::array<QSurface3DSeries *, 3> &seriesList,
                         const std::array<QCheckBox *, 3> &checkBoxes,
                         ImageWidget *wgt, QPoint st0, QPoint st1)
{
    const int leftPos = qMin(st0.x(), st1.x());
    const int topPos = qMin(st0.y(), st1.y());
    const int width = std::abs(st0.x() - st1.x());
    const int height = std::abs(st0.y() - st1.y());
    const int lineWidth = wgt->pixMap->width();
    const std::array<QColor, 3> rgbColors = {QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255)};

    switch (wgt->openedImgType)
    {
    case OpenedImageType::NORMAL_IMG:
        populateTripleSeries(graph, seriesList, checkBoxes, leftPos, topPos, width, height, rgbColors,
            [wgt](int col, int row, float &r, float &g, float &b) {
                const QColor c = wgt->pixMap->pixelColor(col, row);
                r = static_cast<float>(c.red());
                g = static_cast<float>(c.green());
                b = static_cast<float>(c.blue());
            });
        break;

    case OpenedImageType::PNM_IMG:
        if (wgt->pixMap->format() == QImage::Format_Grayscale8)
        {
            const unsigned char *buffer = wgt->pnmDataPtr;
            const int bitDepth = wgt->pnmDataBit;
            populateSingleSeries(graph, seriesList[0], checkBoxes, leftPos, topPos, width, height, QColor(100, 100, 100),
                [buffer, bitDepth, lineWidth](int col, int row) {
                    return static_cast<float>(readSample(buffer, bitDepth, static_cast<size_t>(row) * lineWidth + col));
                });
        }
        else
        {
            const unsigned char *buffer = wgt->pnmDataPtr;
            const int bitDepth = wgt->pnmDataBit;
            populateTripleSeries(graph, seriesList, checkBoxes, leftPos, topPos, width, height, rgbColors,
                [buffer, bitDepth, lineWidth](int col, int row, float &r, float &g, float &b) {
                    const size_t base = (static_cast<size_t>(row) * lineWidth + col) * 3;
                    r = static_cast<float>(readSample(buffer, bitDepth, base + 0));
                    g = static_cast<float>(readSample(buffer, bitDepth, base + 1));
                    b = static_cast<float>(readSample(buffer, bitDepth, base + 2));
                });
        }
        break;

    case OpenedImageType::RGB_IMG:
    {
        const unsigned char *buffer = wgt->rgbDataPtr;
        const int bitDepth = wgt->rgbDataBit;
        populateTripleSeries(graph, seriesList, checkBoxes, leftPos, topPos, width, height, rgbColors,
            [buffer, bitDepth, lineWidth](int col, int row, float &r, float &g, float &b) {
                const size_t base = (static_cast<size_t>(row) * lineWidth + col) * 3;
                r = static_cast<float>(readSample(buffer, bitDepth, base + 0));
                g = static_cast<float>(readSample(buffer, bitDepth, base + 1));
                b = static_cast<float>(readSample(buffer, bitDepth, base + 2));
            });
        break;
    }

    case OpenedImageType::PGM_IMG:
    {
        const unsigned char *buffer = wgt->pgmDataPtr;
        const int bitDepth = wgt->pgmDataBit;
        populateSingleSeries(graph, seriesList[0], checkBoxes, leftPos, topPos, width, height, QColor(100, 100, 100),
            [buffer, bitDepth, lineWidth](int col, int row) {
                return static_cast<float>(readSample(buffer, bitDepth, static_cast<size_t>(row) * lineWidth + col));
            });
        break;
    }

    case OpenedImageType::RAW_IMG:
    {
        const unsigned char *buffer = wgt->rawDataPtr;
        const int bitDepth = wgt->rawDataBit;
        const bool isBigEndian = (wgt->rawByteOrderType == ByteOrderType::RAW_BIG_ENDIAN);
        populateSingleSeries(graph, seriesList[0], checkBoxes, leftPos, topPos, width, height, QColor(160, 160, 160),
            [buffer, bitDepth, lineWidth, isBigEndian](int col, int row) {
                return static_cast<float>(readSample(buffer, bitDepth, static_cast<size_t>(row) * lineWidth + col, isBigEndian));
            });
        break;
    }

    case OpenedImageType::YUV_IMG:
    {
        const unsigned char *buffer = wgt->yuvDataPtr;
        const int bitDepth = wgt->yuvDataBit;
        const int lineHeight = wgt->pixMap->height();
        const YuvType yuvTp = wgt->yuvType;

        checkBoxes[0]->setText("Y");
        checkBoxes[1]->setText("U");
        checkBoxes[2]->setText("V");

        if (yuvTp == YUV400)
        {
            populateSingleSeries(graph, seriesList[0], checkBoxes, leftPos, topPos, width, height, QColor(200, 200, 200),
                [buffer, bitDepth, lineWidth](int col, int row) {
                    return static_cast<float>(readSample(buffer, bitDepth, static_cast<size_t>(row) * lineWidth + col));
                });
        }
        else
        {
            const std::array<QColor, 3> yuvColors = {
                QColor(200, 200, 200), // Y - gray
                QColor(0, 50, 255),    // U - blue
                QColor(255, 50, 0),    // V - red
            };
            populateTripleSeries(graph, seriesList, checkBoxes, leftPos, topPos, width, height, yuvColors,
                [yuvTp, buffer, bitDepth, lineWidth, lineHeight](int col, int row, float &y, float &u, float &v) {
                    unsigned int yVal = 0;
                    unsigned int uVal = 0;
                    unsigned int vVal = 0;
                    readYuvPixel(yuvTp, buffer, bitDepth, lineWidth, lineHeight, col, row, yVal, uVal, vVal);
                    y = static_cast<float>(yVal);
                    u = static_cast<float>(uVal);
                    v = static_cast<float>(vVal);
                });
        }
        break;
    }

    default:
        break;
    }
}
} // namespace

DataVisualDialog::DataVisualDialog(QWidget *parent, bool prepared, ImageWidget *wgt, QPoint st0, QPoint st1)
    : QDialog(parent), graph(new Q3DSurface())
{
    QWidget *container = QWidget::createWindowContainer(graph, this);

    graph->setAxisX(new QValue3DAxis);
    graph->setAxisY(new QValue3DAxis);
    graph->setAxisZ(new QValue3DAxis);

    graph->axisX()->setTitle("x");
    graph->axisZ()->setTitle("y");
    graph->axisY()->setTitle(tr("pixel value"));

    auto *verticalLayout = new QVBoxLayout(this);
    auto *horizontalLayout = new QHBoxLayout();
    auto *rgbGroup = new QGroupBox(tr("selection mode"));
    auto *rgbGroupLayout = new QHBoxLayout(rgbGroup);
    dispR = new QCheckBox("R");
    dispG = new QCheckBox("G");
    dispB = new QCheckBox("B");
    rgbGroupLayout->addWidget(dispR);
    rgbGroupLayout->addWidget(dispG);
    rgbGroupLayout->addWidget(dispB);

    selectNoItem = new QRadioButton(tr("none"));
    selectNoItem->setChecked(true);
    selectItem = new QRadioButton(tr("item"));
    selectItemAndRow = new QRadioButton(tr("itemAndRow"));
    selectItemAndCol = new QRadioButton(tr("itemAndCol"));

    const std::array<QRadioButton *, 4> modeButtons = {
        selectNoItem, selectItem, selectItemAndRow, selectItemAndCol
    };
    okBtn = new QPushButton(tr("OK"));
    cancelBtn = new QPushButton(tr("Cancel"));

    verticalLayout->addWidget(container);
    horizontalLayout->addWidget(rgbGroup);
    for (int i = 0; i < static_cast<int>(modeButtons.size()); ++i)
    {
        selectionGroup.addButton(modeButtons[i], i + 1);
        horizontalLayout->addWidget(modeButtons[i]);
    }
    horizontalLayout->addStretch(1);
    horizontalLayout->addWidget(okBtn);
    horizontalLayout->addWidget(cancelBtn);
    verticalLayout->addLayout(horizontalLayout);

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    verticalLayout->setMargin(8); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
#else
    verticalLayout->setContentsMargins(8, 8, 8, 8); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
#endif
    resize(1024, 720); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    setWindowTitle(tr("Data Visual"));

    auto createSeries = []() {
        auto *series = new QSurface3DSeries(new QSurfaceDataProxy());
        series->setDrawMode(QSurface3DSeries::DrawSurfaceAndWireframe);
        series->setFlatShadingEnabled(true);
        return series;
    };
    series0 = createSeries();
    series1 = createSeries();
    series2 = createSeries();

    if (prepared)
    {
        populateSurfaceData(graph, {series0, series1, series2}, {dispR, dispG, dispB}, wgt, st0, st1);
    }

    graph->axisX()->setLabelFormat("%.2f");
    graph->axisZ()->setLabelFormat("%.2f");
    graph->axisX()->setAutoAdjustRange(true);
    graph->axisY()->setAutoAdjustRange(true);
    graph->axisZ()->setReversed(true);
    graph->axisZ()->setAutoAdjustRange(true);
    graph->axisX()->setLabelAutoRotation(30); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    graph->axisY()->setLabelAutoRotation(90); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    graph->axisZ()->setLabelAutoRotation(30); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)

    graph->setSelectionMode(Q3DSurface::SelectionNone);

    connect(okBtn, &QPushButton::clicked, this, &DataVisualDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &DataVisualDialog::reject);
    connect(dispR, &QCheckBox::clicked, this, [this](bool checked) { this->series0->setVisible(checked); });
    connect(dispG, &QCheckBox::clicked, this, [this](bool checked) { this->series1->setVisible(checked); });
    connect(dispB, &QCheckBox::clicked, this, [this](bool checked) { this->series2->setVisible(checked); });

#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    connect(&selectionGroup, &QButtonGroup::idClicked, this, [this](int idx) {
        this->graph->setSelectionMode(selectionModeForId(idx));
    });
#else
    connect(&selectionGroup, QOverload<int>::of(&QButtonGroup::buttonClicked), this, [this](int idx) {
        this->graph->setSelectionMode(selectionModeForId(idx));
    });
#endif
}

DataVisualDialog::~DataVisualDialog()
{
    delete graph;
}
