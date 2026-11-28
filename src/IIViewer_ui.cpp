#include "IIViewer_ui.h"
#include "IIViewer.h"
#include "IconResource.h"
#include <QBoxLayout>
#include <QButtonGroup>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QStyleFactory>
#include <QValidator>

namespace
{
QFrame *createSeparatorLine(QFrame::Shape shape)
{
    auto *line = new QFrame();
    line->setFrameShape(shape);
    line->setFrameShadow(QFrame::Plain);
    line->setLineWidth(1);
    line->setStyleSheet("color: #d9d9d9;");
    return line;
}

QPushButton *createIconButton(const QString &iconName, const QString &tooltip,
                              const QSize &iconSize, int maxWidth = -1, const QString &styleSheet = {})
{
    auto *btn = new QPushButton();
    btn->setIcon(QIcon(iconPath(iconName)));
    if (iconSize.isValid())
    {
        btn->setIconSize(iconSize);
    }
    if (maxWidth > 0)
    {
        btn->setMaximumWidth(maxWidth);
    }
    if (!styleSheet.isEmpty())
    {
        btn->setStyleSheet(styleSheet);
    }
    if (!tooltip.isEmpty())
    {
        btn->setToolTip(tooltip);
    }
    return btn;
}
} // namespace

Ui::IIViewerUi::IIViewerUi()
    : titleBar(nullptr), toolBar(nullptr), openFileLeftAction(nullptr), openFileRightAction(nullptr),
      openUrlLeftAction(nullptr), openUrlRightAction(nullptr),
      reloadFileLeftAction(nullptr), reloadFileRightAction(nullptr),
      exitAction(nullptr),
      closeLeftAction(nullptr), closeRightAction(nullptr), dataAnalyseAction(nullptr), playListAction(nullptr),
      workAreaSingleModeAction(nullptr), workAreaDoubleModeAction(nullptr),
      aboutThisAction(nullptr), checkUpdateAction(nullptr), onlineHelpAction(nullptr),
      useRoiToolAction(nullptr), useMoveToolAction(nullptr),
      sysOptionAction(nullptr), penColorSetBtn(nullptr), penColorSetAction(nullptr),
      penWidthSbox(nullptr), penWidthAction(nullptr),
      mainWidget(nullptr),
      scrollArea{nullptr, nullptr}, scrollAreaCenterFrame(nullptr),
      imageLabelContianer{nullptr, nullptr}, imageLabel{nullptr, nullptr},
      zoomRatioLabel(nullptr), exchangeAreaPreviewBtn(nullptr),
      imageInfoBtn(nullptr), imageDiffInfoBtn(nullptr),
      dataAnalyseDockWgt(nullptr), playListDockWgt(nullptr),
      syncRight(nullptr), syncLeft(nullptr), clearPaintBtn(nullptr),
      fileHistoryTable(nullptr)
{
}

void Ui::IIViewerUi::setupUi(IIViewer *mainWindow)
{
    if (mainWindow->objectName().isEmpty())
    {
        mainWindow->setObjectName(QString::fromUtf8("mainWindow"));
    }

    auto makeAction = [mainWindow](const QString &text, const QString &iconName = {},
                                   const QKeySequence &shortcut = {}, bool checkable = false, bool checked = false) {
        auto *action = new QAction(text, mainWindow);
        if (!iconName.isEmpty())
        {
            action->setIcon(QIcon(iconPath(iconName)));
        }
        if (!shortcut.isEmpty())
        {
            action->setShortcut(shortcut);
        }
        if (checkable)
        {
            action->setCheckable(true);
            action->setChecked(checked);
        }
        return action;
    };

    QMenuBar *mbar = nullptr;
#ifdef Q_OS_WINDOWS
    mbar = new QMenuBar(mainWindow);
    titleBar = new TitleBar(mainWindow);
    titleBar->setMenuBar(mbar);
    mainWindow->setMenuWidget(titleBar);
#else
    mbar = mainWindow->menuBar();
#endif

    QMenu *fileMenu = mbar->addMenu(QApplication::translate("mainWindow", "&File", nullptr));
    toolBar = new QToolBar(mainWindow);
    toolBar->setAllowedAreas(Qt::ToolBarArea::TopToolBarArea);
    toolBar->setMovable(false);
    toolBar->setFloatable(false);
    toolBar->setStyleSheet("QToolBar { border: none; border-top: 1px solid palette(midlight); border-bottom: 1px solid palette(midlight); background: palette(window); spacing: 2px; }"
                           "QToolBar::separator { width: 1px; margin: 4px 6px; background: palette(mid); }");
    mainWindow->addToolBar(Qt::ToolBarArea::TopToolBarArea, toolBar);

    openFileLeftAction = makeAction(QApplication::translate("mainWindow", "Open file in left", nullptr), "file-earmark-left", QKeySequence(Qt::CTRL | Qt::Key_L));
    openFileRightAction = makeAction(QApplication::translate("mainWindow", "Open file in right", nullptr), "file-earmark-right", QKeySequence(Qt::CTRL | Qt::Key_R));
    openUrlLeftAction = makeAction(QApplication::translate("mainWindow", "Open image from URL in left", nullptr), "open-url-left");
    openUrlRightAction = makeAction(QApplication::translate("mainWindow", "Open image from URL in right", nullptr), "open-url-right");
    reloadFileLeftAction = makeAction(QApplication::translate("mainWindow", "Reload left image", nullptr), "reload-left");
    reloadFileRightAction = makeAction(QApplication::translate("mainWindow", "Reload right image", nullptr), "reload-right");
    exitAction = makeAction(QApplication::translate("mainWindow", "Exit", nullptr), {}, QKeySequence(Qt::CTRL | Qt::Key_Q));
    closeLeftAction = makeAction(QApplication::translate("mainWindow", "Close left image", nullptr), "file-x", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    closeRightAction = makeAction(QApplication::translate("mainWindow", "Close right image", nullptr), "file-x", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));

    fileMenu->addActions({openFileLeftAction, openFileRightAction, openUrlLeftAction, openUrlRightAction,
                          reloadFileLeftAction, reloadFileRightAction, closeLeftAction, closeRightAction});
    fileMenu->addSeparator();
    fileMenu->addAction(exitAction);

    QMenu *viewMenu = mbar->addMenu(QApplication::translate("mainWindow", "&View", nullptr));
    auto *dockWidgetMenu = new QMenu(QApplication::translate("mainWindow", "panal", nullptr), mainWindow);
    auto *workAreaModeMenu = new QMenu(QApplication::translate("mainWindow", "img mode", nullptr), mainWindow);
    viewMenu->addMenu(dockWidgetMenu);
    viewMenu->addMenu(workAreaModeMenu);

    dataAnalyseAction = makeAction(QApplication::translate("mainWindow", "data analyse", nullptr), "data-analyse", {}, true, false);
    playListAction = makeAction(QApplication::translate("mainWindow", "play list", nullptr), "play-list", {}, true, false);
    dockWidgetMenu->addActions({dataAnalyseAction, playListAction});

    workAreaSingleModeAction = makeAction(QApplication::translate("mainWindow", "normal mode", nullptr), "single_rect", {}, true, false);
    workAreaDoubleModeAction = makeAction(QApplication::translate("mainWindow", "compare mode", nullptr), "double_rect", {}, true, true);
    workAreaModeMenu->addActions({workAreaSingleModeAction, workAreaDoubleModeAction});

    auto *themeMenu = new QMenu(QApplication::translate("mainWindow", "theme", nullptr), mainWindow);
    themeMenu->setObjectName("themeMenu");
    themeMenu->setIcon(QIcon(iconPath("skin")));
    const auto themeStrings = QStyleFactory::keys();
    for (const auto &theme : themeStrings)
    {
        QAction *themePtr = makeAction(theme, {}, {}, true, theme == themeStrings.first());
        themes.push_back(themePtr);
        themeMenu->addAction(themePtr);
    }

    QMenu *settingMenu = mbar->addMenu(QApplication::translate("mainWindow", "&Setting", nullptr));
    auto *mouseForMenu = new QMenu(QApplication::translate("mainWindow", "mouse for", nullptr), mainWindow);
    mouseForMenu->setObjectName("mouseForMenu");
    mouseForMenu->setIcon(QIcon(iconPath("mouse")));
    useRoiToolAction = makeAction(QApplication::translate("mainWindow", "pen", nullptr), "bounding-box-circles", {}, true, false);
    useMoveToolAction = makeAction(QApplication::translate("mainWindow", "move", nullptr), "arrows-move", {}, true, false);
    mouseForMenu->addActions({useMoveToolAction, useRoiToolAction});

    sysOptionAction = makeAction(QApplication::translate("mainWindow", "options", nullptr), "options");
    settingMenu->addMenu(mouseForMenu);
    settingMenu->addMenu(themeMenu);
    settingMenu->addAction(sysOptionAction);

    QMenu *helpMenu = mbar->addMenu(QApplication::translate("mainWindow", "&Help", nullptr));
    aboutThisAction = makeAction(QApplication::translate("mainWindow", "About | Feedback", nullptr), "info-circle");
    checkUpdateAction = makeAction(QApplication::translate("mainWindow", "Check update", nullptr), "update_version");
    onlineHelpAction = makeAction(QApplication::translate("mainWindow", "Online help", nullptr), "help-circle");
    helpMenu->addActions({aboutThisAction, checkUpdateAction, onlineHelpAction});

    toolBar->addActions({openFileLeftAction, openFileRightAction, openUrlLeftAction, openUrlRightAction,
                         reloadFileLeftAction, reloadFileRightAction, closeLeftAction, closeRightAction,
                         workAreaSingleModeAction, workAreaDoubleModeAction});
    toolBar->addSeparator();
    toolBar->addAction(aboutThisAction);
    toolBar->addSeparator();
    toolBar->addActions({useMoveToolAction, useRoiToolAction});
    toolBar->addSeparator();

    penColorSetBtn = new PenColorButton(toolBar);
    QPixmap penColorIcon(32, 32); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    penColorIcon.fill(QColor(0, 0, 0));
    penColorSetBtn->setIcon(penColorIcon);
    penColorSetBtn->setVisible(false);
    penColorSetBtn->setEnabled(true);
    penColorSetAction = toolBar->addWidget(penColorSetBtn);

    penWidthSbox = new QSpinBox(toolBar);
    penWidthSbox->setRange(1, 32); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    penWidthSbox->setSingleStep(1);
    penWidthSbox->setStepType(QSpinBox::StepType::DefaultStepType);
    penWidthSbox->setSuffix("px");
    penWidthSbox->setEnabled(true);
    penWidthSbox->setValue(2);
    penWidthSbox->setVisible(false);
    penWidthAction = toolBar->addWidget(penWidthSbox);

    mainWidget = new QFrame();
    mainWindow->setCentralWidget(mainWidget);
    auto *scrollAreaLayout = new QHBoxLayout();
    scrollAreaLayout->setContentsMargins(0, 0, 0, 0);
    mainWidget->setLayout(scrollAreaLayout);

    for (int i = 0; i < 2; ++i)
    {
        scrollArea.at(i) = new QScrollArea();
        imageLabelContianer.at(i) = new QWidget();
        scrollArea.at(i)->setWidget(imageLabelContianer.at(i));
        scrollArea.at(i)->setAlignment(Qt::AlignmentFlag::AlignHCenter | Qt::AlignmentFlag::AlignVCenter);
        scrollArea.at(i)->setHorizontalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOn);
        scrollArea.at(i)->setVerticalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOn);
        scrollArea.at(i)->setFrameShape(QFrame::Shape::NoFrame);

        auto *containerLayout = new QVBoxLayout(imageLabelContianer.at(i));
        imageLabel.at(i) = new ImageWidget(mainWindow->settings.penColor, 2, scrollArea.at(i));
        containerLayout->addWidget(imageLabel.at(i));
    }

    zoomRatioLabel = new QLabel("1x");
    zoomRatioLabel->setAlignment(Qt::AlignmentFlag::AlignHCenter);

    const QString centerIconBtnStyle = QStringLiteral("QPushButton{border: none} QPushButton:hover{background-color:#a8a8a8} QPushButton:pressed{background-color:#a7a7a7}");
    exchangeAreaPreviewBtn = createIconButton("right2left", {}, QSize(30, 16), 20, QStringLiteral("QPushButton{border: none}")); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    imageInfoBtn = createIconButton("img-info", QCoreApplication::translate("mainWindow", "show image infomation", nullptr), QSize(), 20, centerIconBtnStyle); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    imageDiffInfoBtn = createIconButton("compare_diff", QCoreApplication::translate("mainWindow", "show left and right image difference report", nullptr), QSize(), 20, centerIconBtnStyle); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)

    scrollAreaCenterFrame = new QFrame(mainWidget);
    auto *centerLayout = new QVBoxLayout();
    scrollAreaCenterFrame->setLayout(centerLayout);
    centerLayout->addStretch(1);
    centerLayout->addWidget(zoomRatioLabel);
    centerLayout->addWidget(exchangeAreaPreviewBtn);
    centerLayout->addWidget(imageInfoBtn);
    centerLayout->addWidget(imageDiffInfoBtn);
    centerLayout->addStretch(1);
    centerLayout->setContentsMargins(0, 0, 0, 0);

    scrollAreaLayout->addWidget(scrollArea.at(0), 1);
    scrollAreaLayout->addWidget(scrollAreaCenterFrame, 0);
    scrollAreaLayout->addWidget(scrollArea.at(1), 1);

    createDockWidget0(mainWindow);
    createDockWidget1(mainWindow);
}

void Ui::IIViewerUi::createDockWidget0(IIViewer *mainWindow)
{
    dataAnalyseDockWgt = new QDockWidget(mainWindow);
    dataAnalyseDockWgt->setObjectName("dataAnalyseDockWgt");
    dataAnalyseDockWgt->setWindowTitle(QCoreApplication::translate("mainWindow", "data analysis", nullptr));
    dataAnalyseDockWgt->setAllowedAreas(Qt::DockWidgetArea::LeftDockWidgetArea | Qt::DockWidgetArea::RightDockWidgetArea);
    dataAnalyseDockWgt->setStyleSheet("QDockWidget#dataAnalyseDockWgt { border: none; }");

    auto *toolBoxContainer = new QWidget();
    toolBoxContainer->setObjectName("dataAnalyseDockContainer");
    toolBoxContainer->setStyleSheet("QWidget#dataAnalyseDockContainer { border-left: 1px solid #c9c9c9; border-right: 1px solid #c9c9c9;}");
    auto *vlayout = new QVBoxLayout();
    vlayout->setContentsMargins(8, 8, 8, 8); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    toolBoxContainer->setLayout(vlayout);
    dataAnalyseDockWgt->setWidget(toolBoxContainer);

    const auto *imageSizeValidator = new QIntValidator(0, 10000, dataAnalyseDockWgt); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    auto createRoiGrid = [imageSizeValidator](RoiEditGroup &group) -> QGridLayout * {
        auto *layout = new QGridLayout();
        const std::array<std::pair<const char *, QLineEdit **>, 4> fields = {{
            {"x0:", &group.startX},
            {"y0:", &group.startY},
            {"x1:", &group.endX},
            {"y1:", &group.endY},
        }};
        for (int row = 0; row < static_cast<int>(fields.size()); ++row)
        {
            auto *edit = new QLineEdit();
            edit->setValidator(imageSizeValidator);
            *fields[row].second = edit;
            layout->addWidget(new QLabel(fields[row].first), row, 0, 1, 1);
            layout->addWidget(edit, row, 1, 1, 1);
        }
        group.applyBtn = createIconButton("check-lg", QCoreApplication::translate("mainWindow", "ok", nullptr), QSize(16, 16)); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
        layout->addWidget(group.applyBtn, 4, 0, 1, 2);
        return layout;
    };

    auto *syncLayout = new QVBoxLayout();
    syncRight = createIconButton("arrow-right-short", QCoreApplication::translate("mainWindow", "sync coordinate to right", nullptr), QSize(16, 16)); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    syncLeft = createIconButton("arrow-left-short", QCoreApplication::translate("mainWindow", "sync coordinate to left", nullptr), QSize(16, 16)); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    clearPaintBtn = createIconButton("eraser", QCoreApplication::translate("mainWindow", "clear", nullptr), QSize(16, 16)); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    syncLayout->addWidget(syncRight);
    syncLayout->addWidget(syncLeft);
    syncLayout->addWidget(clearPaintBtn);

    auto *paintPosLayout = new QHBoxLayout();
    paintPosLayout->addLayout(createRoiGrid(roiEdits.at(0)));
    paintPosLayout->addWidget(createSeparatorLine(QFrame::VLine));
    paintPosLayout->addLayout(syncLayout);
    paintPosLayout->addWidget(createSeparatorLine(QFrame::VLine));
    paintPosLayout->addLayout(createRoiGrid(roiEdits.at(1)));

    vlayout->addLayout(paintPosLayout);
    vlayout->addWidget(createSeparatorLine(QFrame::HLine));
    vlayout->addStretch(1);

    mainWindow->addDockWidget(Qt::LeftDockWidgetArea, dataAnalyseDockWgt);
}

void Ui::IIViewerUi::createDockWidget1(IIViewer *mainWindow)
{
    playListDockWgt = new QDockWidget(mainWindow);
    playListDockWgt->setAllowedAreas(Qt::DockWidgetArea::LeftDockWidgetArea | Qt::DockWidgetArea::RightDockWidgetArea);
    playListDockWgt->setWindowTitle(QApplication::translate("mainWindow", "play list", nullptr));

    auto *pltWgtContainer = new QWidget();
    pltWgtContainer->setObjectName("playListDockWgtContainer");
    pltWgtContainer->setStyleSheet("QWidget#playListDockWgtContainer { border-left: 1px solid #c9c9c9; border-right: 1px solid #c9c9c9;}");

    auto *vlayout = new QVBoxLayout();
    pltWgtContainer->setLayout(vlayout);
    playListDockWgt->setWidget(pltWgtContainer);

    // Create file history table
    fileHistoryTable = new QTableWidget(pltWgtContainer);
    fileHistoryTable->setColumnCount(2);
    fileHistoryTable->setHorizontalHeaderLabels(QStringList() << QApplication::translate("mainWindow", "File Name", nullptr)
                                                              << QApplication::translate("mainWindow", "Operation", nullptr));
    fileHistoryTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    fileHistoryTable->setSelectionMode(QAbstractItemView::SingleSelection);
    fileHistoryTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    fileHistoryTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    fileHistoryTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    fileHistoryTable->setColumnWidth(1, 70); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)

    fileHistoryTable->verticalHeader()->setVisible(false);
    fileHistoryTable->setAlternatingRowColors(true);
    fileHistoryTable->setMouseTracking(true);
    fileHistoryTable->viewport()->setMouseTracking(true);

    vlayout->addWidget(fileHistoryTable);
    mainWindow->addDockWidget(Qt::DockWidgetArea::LeftDockWidgetArea, playListDockWgt);
}
