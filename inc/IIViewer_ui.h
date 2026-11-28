#pragma once

class IIViewer;
class QIntValidator;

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

        [[nodiscard]] bool hasEmptyField() const
        {
            return startX->text().isEmpty() || startY->text().isEmpty() ||
                   endX->text().isEmpty() || endY->text().isEmpty();
        }
    };

    class IIViewerUi
    {
    public:
        IIViewerUi() = default;
        void setupUi(IIViewer *mainWindow);

        TitleBar *titleBar = nullptr;
        QToolBar *toolBar = nullptr;
        QAction *openFileLeftAction = nullptr;
        QAction *openFileRightAction = nullptr;
        QAction *openUrlLeftAction = nullptr;
        QAction *openUrlRightAction = nullptr;
        QAction *reloadFileLeftAction = nullptr;
        QAction *reloadFileRightAction = nullptr;
        QAction *exitAction = nullptr;
        QAction *closeLeftAction = nullptr;
        QAction *closeRightAction = nullptr;
        QAction *dataAnalyseAction = nullptr;
        QAction *playListAction = nullptr;
        QAction *workAreaSingleModeAction = nullptr;
        QAction *workAreaDoubleModeAction = nullptr;
        QAction *aboutThisAction = nullptr;
        QAction *checkUpdateAction = nullptr;
        QAction *onlineHelpAction = nullptr;
        QAction *useRoiToolAction = nullptr;
        QAction *useMoveToolAction = nullptr;
        QAction *sysOptionAction = nullptr;
        PenColorButton *penColorSetBtn = nullptr;
        QAction *penColorSetAction = nullptr;
        QSpinBox *penWidthSbox = nullptr;
        QAction *penWidthAction = nullptr;
        QVector<QAction *> themes;
        QFrame *mainWidget = nullptr;
        std::array<QScrollArea *, 2> scrollArea{nullptr, nullptr};
        QFrame *scrollAreaCenterFrame = nullptr;
        std::array<QWidget *, 2> imageLabelContianer{nullptr, nullptr};
        std::array<ImageWidget *, 2> imageLabel{nullptr, nullptr};
        QLabel *zoomRatioLabel = nullptr;
        QPushButton *exchangeAreaPreviewBtn = nullptr;
        QPushButton *imageInfoBtn = nullptr;
        QPushButton *imageDiffInfoBtn = nullptr;
        QDockWidget *dataAnalyseDockWgt = nullptr;
        QDockWidget *playListDockWgt = nullptr;
        std::array<RoiEditGroup, 2> roiEdits;
        QPushButton *syncRight = nullptr;
        QPushButton *syncLeft = nullptr;
        QPushButton *clearPaintBtn = nullptr;
        QTableWidget *fileHistoryTable = nullptr;

    private:
        void createDockWidget0(IIViewer *mainWindow);
        void createDockWidget1(IIViewer *mainWindow);
        QIntValidator *imageSizeValidator = nullptr;
    };
}
