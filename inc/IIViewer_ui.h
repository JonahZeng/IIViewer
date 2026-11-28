#pragma once

class IIViewer;

#include "ImageWidget.h"
#include "PenColorButton.h"
#include "TitleBar.h"
#include <QAction>
#include <QComboBox>
#include <QDockWidget>
#include <QFrame>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QToolBar>
#include <array>

namespace Ui
{
    struct RoiEditGroup
    {
        QLineEdit *startX = nullptr;
        QLineEdit *startY = nullptr;
        QLineEdit *endX = nullptr;
        QLineEdit *endY = nullptr;
        QPushButton *applyBtn = nullptr;

        void clear() const
        {
            startX->clear();
            startY->clear();
            endX->clear();
            endY->clear();
        }

        void setEnabled(bool enabled) const
        {
            startX->setEnabled(enabled);
            startY->setEnabled(enabled);
            endX->setEnabled(enabled);
            endY->setEnabled(enabled);
            applyBtn->setEnabled(enabled);
        }

        bool hasEmptyField() const
        {
            return startX->text().isEmpty() || startY->text().isEmpty() ||
                   endX->text().isEmpty() || endY->text().isEmpty();
        }
    };

    class IIViewerUi
    {
    public:
        IIViewerUi();
        ~IIViewerUi() = default;
        void setupUi(IIViewer *mainWindow);

    public:
        TitleBar *titleBar;
        QToolBar *toolBar;
        QAction *openFileLeftAction;
        QAction *openFileRightAction;
        QAction *openUrlLeftAction;
        QAction *openUrlRightAction;
        QAction *reloadFileLeftAction;
        QAction *reloadFileRightAction;
        QAction *exitAction;
        QAction *closeLeftAction;
        QAction *closeRightAction;
        QAction *dataAnalyseAction;
        QAction *playListAction;
        QAction *workAreaSingleModeAction;
        QAction *workAreaDoubleModeAction;
        QAction *aboutThisAction;
        QAction *checkUpdateAction;
        QAction *onlineHelpAction;
        QAction *useRoiToolAction;
        QAction *useMoveToolAction;
        QAction *sysOptionAction;
        PenColorButton *penColorSetBtn;
        QAction* penColorSetAction;
        QSpinBox *penWidthSbox;
        QAction* penWidthAction;
        QVector<QAction *> themes;
        QFrame *mainWidget;
        std::array<QScrollArea *, 2> scrollArea;
        QFrame *scrollAreaCenterFrame;
        std::array<QWidget *, 2> imageLabelContianer;
        std::array<ImageWidget *, 2> imageLabel;
        QLabel *zoomRatioLabel;
        QPushButton *exchangeAreaPreviewBtn;
        QPushButton *imageInfoBtn;
        QPushButton *imageDiffInfoBtn;
        QDockWidget *dataAnalyseDockWgt;
        QDockWidget *playListDockWgt;
        std::array<RoiEditGroup, 2> roiEdits;
        QPushButton *syncRight;
        QPushButton *syncLeft;
        QPushButton *clearPaintBtn;
        // QPushButton *plot_rgb_contourf_line;
        // QPushButton *plot_rgb_hist;
        // QPushButton *plot_yuv_contourf_line;
        // QPushButton *plot_yuv_hist;
        QTableWidget *fileHistoryTable;

    private:
        void createDockWidget0(IIViewer *mainWindow);
        void createDockWidget1(IIViewer *mainWindow);
    };
}
