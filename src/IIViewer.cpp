#include "config.h"
#include "IIViewer.h"
#include "AboutDlg.h"
#include "DataVisualDlg.h"
#include "IIVOptionDialog.h"
#include "IconResource.h"
#include <QApplication>
#include <QColorDialog>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QHoverEvent>
// #include <QInputDialog>
#include <QBuffer>
#include <QMessageBox>
#include <QMimeData>
#include <QMenuBar>
#include <QScreen>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QWindow>
#include <QNetworkReply>
#include <QTimer>
#include <QToolTip>
#if (defined _MSC_VER) && (defined HAVE_VISIBILITY)
#undef HAVE_VISIBILITY
#endif


static QFont resolveUiDisplayFont(const AppSettings &settings)
{
    QFont font = QApplication::font();
    if (!settings.uiFontFamily.isEmpty())
    {
        font.setFamily(settings.uiFontFamily);
    }
    if (settings.uiFontPointSize > 0)
    {
        font.setPointSize(settings.uiFontPointSize);
    }
    return font;
}

static void applyColorScheme(IIVOptionDialog::ColorScheme scheme)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // Only the "windows11" and "fusion" styles honor the color scheme hint;
    // legacy styles (e.g. windowsvista) keep painting light. Force a
    // scheme-capable style while dark mode is requested: windows11 where
    // available, otherwise the first style from the factory (fusion is the
    // cross-platform fallback that also honors the scheme).
    const QString curStyle = QApplication::style()->objectName();
    const bool styleSupportsScheme = (curStyle.compare(QLatin1String("fusion"), Qt::CaseInsensitive) == 0)
                                     || (curStyle.compare(QLatin1String("windows11"), Qt::CaseInsensitive) == 0);
    if (scheme == IIVOptionDialog::ColorScheme::DARK && !styleSupportsScheme)
    {
        const QStringList styleKeys = QStyleFactory::keys();
        const int windows11Idx = static_cast<int>(styleKeys.indexOf(QLatin1String("windows11"), Qt::CaseInsensitive));
        QApplication::setStyle(windows11Idx >= 0 ? styleKeys.at(windows11Idx) : styleKeys.first());
    }
    qApp->styleHints()->setColorScheme(scheme == IIVOptionDialog::ColorScheme::DARK
                                           ? Qt::ColorScheme::Dark
                                           : Qt::ColorScheme::Light);
#else
    Q_UNUSED(scheme); // Qt < 6.5 has no dark-mode support and is always light
#endif
}

namespace
{
constexpr int baseToolBarHeight = 34;
constexpr int baseToolBarIconSize = 24;

void refreshWidgetFont(QWidget *widget, const QFont &font)
{
    if (widget == nullptr)
    {
        return;
    }

    widget->setFont(font);
    if (auto *widgetStyle = widget->style(); widgetStyle != nullptr)
    {
        widgetStyle->unpolish(widget);
        widgetStyle->polish(widget);
    }

    const auto childWidgets = widget->findChildren<QWidget *>();
    for (QWidget *childWidget : childWidgets)
    {
        childWidget->setFont(font);
        if (auto *childStyle = childWidget->style(); childStyle != nullptr)
        {
            childStyle->unpolish(childWidget);
            childStyle->polish(childWidget);
        }
        childWidget->updateGeometry();
        childWidget->update();
    }

    widget->updateGeometry();
    widget->update();
}
}

IIViewer::IIViewer(QString& needOpenFilePath, QWidget *parent) // NOLINT(readability-function-cognitive-complexity)
    : QMainWindow(parent),
    originSize{QSize{0, 0}, QSize{0, 0}},
    openedFile{QString(), QString()},
    openedFileLastModifiedTime{QDateTime(), QDateTime()},
    networkManager(this), // 复用连接池，随窗口析构统一回收
    lastFileWatcherNotifyTime{QDateTime(), QDateTime()},
    lastFileWatcherNotifyPath{QString(), QString()},
    lastFileWatcherNotifyIsWaitProcess{false, false}
{
    applyNativeWindowFlags();
    if (settings.loadSettingsFromFile())
    {
        workPath = settings.workPath;
    }
    else
    {
        auto pathList = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation);
        if (!pathList.empty())
        {
            workPath = pathList.last();
        }
        else
        {
            workPath = QDir::currentPath();
        }
    }
    int theme_idx = 0;
    if(QStyleFactory::keys().contains(settings.theme))
    {
        QApplication::setStyle(settings.theme);
        theme_idx = static_cast<int>(QStyleFactory::keys().indexOf(settings.theme));
    }
    // Apply the color scheme after the style: switching style resets the
    // palette, and dark mode may itself force a scheme-capable style.
    applyColorScheme(settings.colorScheme);

    QApplication::setFont(resolveUiDisplayFont(settings));

    setAcceptDrops(true);
    ui.setupUi(this);
    applyNativeSnapLayout();
    ui.imageLabel.at(LEFT_IMG_WIDGET)->appSettings = &settings;
    ui.imageLabel.at(RIGHT_IMG_WIDGET)->appSettings = &settings;

    const QList<QScreen *> screenInfoList = QApplication::screens();
    bool prevScreenExist = false;
    for(const auto *scre: screenInfoList)
    {
        if(scre->name() == settings.windowScreenName)
        {
            prevScreenExist = true;
            break;
        }
    }
    if(!prevScreenExist)
    {
        const QRect screenRect = screenInfoList.at(0)->geometry();
        setGeometry(screenRect.width() / 6, screenRect.height() / 6, screenRect.width() * 2 / 3, screenRect.height() * 2 / 3); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    }
    else
    {
        // Restore window geometry from saved settings
        QRect geometry = settings.windowGeometry;
        
        // Ensure window is visible on current screen
        const QScreen *screen = QApplication::screenAt(geometry.center());
        if (screen != nullptr) {
            const QRect screenRect = screen->geometry();
            geometry = geometry.intersected(screenRect);
        }
        
        if (settings.windowMaximized) {
            showMaximized();
        } else {
            setGeometry(geometry);
        }
    }
    setTitle();

    masterScrollarea = ui.scrollArea.at(LEFT_IMG_WIDGET);
    // set theme idx by settings
    for(int t_idx=0; t_idx < ui.themes.size(); t_idx++)
    {
        ui.themes.at(t_idx)->setChecked(t_idx == theme_idx);
    }

    connect(ui.openFileLeftAction, &QAction::triggered, this, [this]() { openFileDialog(LEFT_IMG_WIDGET); });
    connect(ui.openFileRightAction, &QAction::triggered, this, [this]() { openFileDialog(RIGHT_IMG_WIDGET); });
    connect(ui.openUrlLeftAction, &QAction::triggered, this, [this]() { openUrlDialog(LEFT_IMG_WIDGET); });
    connect(ui.openUrlRightAction, &QAction::triggered, this, [this]() { openUrlDialog(RIGHT_IMG_WIDGET); });
    connect(ui.reloadFileLeftAction, &QAction::triggered, this, [this]() { reloadPane(LEFT_IMG_WIDGET); });
    connect(ui.reloadFileRightAction, &QAction::triggered, this, [this]() { reloadPane(RIGHT_IMG_WIDGET); });
    connect(ui.exchangeAreaPreviewBtn, &QPushButton::pressed, this, &IIViewer::exchangeRight2LeftImg);
    connect(ui.exchangeAreaPreviewBtn, &QPushButton::released, this, &IIViewer::restoreLeftImg);
    connect(ui.imageInfoBtn, &QPushButton::clicked, this, &IIViewer::showImageInfo);
    connect(ui.imageDiffInfoBtn, &QPushButton::clicked, this, &IIViewer::showImageDiffReport);
    connect(ui.closeLeftAction, &QAction::triggered, this, [this]() { closeFile(LEFT_IMG_WIDGET); });
    connect(ui.closeRightAction, &QAction::triggered, this, [this]() { closeFile(RIGHT_IMG_WIDGET); });
    connect(ui.exitAction, &QAction::triggered, this, [this]()
            { this->close(); });
    // connect(ui.aboutQtAction, &QAction::triggered, []()
    //         { qApp->aboutQt(); });
    connect(ui.aboutThisAction, &QAction::triggered, this, [this]()
            { AboutDlg dlg(this); dlg.exec(); });
    connect(ui.checkUpdateAction, &QAction::triggered, this, [this]()
            { checkUpdate(false); });
    connect(ui.onlineHelpAction, &QAction::triggered, this, []()
            { QDesktopServices::openUrl(QUrl("https://jonahzeng.github.io/IIViewer/")); });

    connect(ui.penColorSetBtn, &QPushButton::clicked, this, &IIViewer::selectPenPaintColor);
    connect(ui.penWidthSbox, QOverload<int>::of(&QSpinBox::valueChanged), this, &IIViewer::setPenWidth);
    for (int i = 0; i < ui.themes.size(); ++i)
    {
        connect(ui.themes.at(i), &QAction::triggered, this, [this, i]() { setTheme(i); });
    }

    connect(ui.useMoveToolAction, &QAction::triggered, this, &IIViewer::onUseMoveAction);
    connect(ui.useRoiToolAction, &QAction::triggered, this, &IIViewer::onUseRoiAction);
    connect(ui.sysOptionAction, &QAction::triggered, this, &IIViewer::onSysOptionAction);
    connect(ui.workAreaSingleModeAction, &QAction::triggered, this, [this](bool checked) { applyWorkAreaMode(!checked); });
    connect(ui.workAreaDoubleModeAction, &QAction::triggered, this, [this](bool checked) { applyWorkAreaMode(checked); });

    connect(ui.syncRight, &QPushButton::clicked, this, [this]() { syncRoiEdits(LEFT_IMG_WIDGET, RIGHT_IMG_WIDGET); });
    connect(ui.syncLeft, &QPushButton::clicked, this, [this]() { syncRoiEdits(RIGHT_IMG_WIDGET, LEFT_IMG_WIDGET); });
    connect(ui.clearPaintBtn, &QPushButton::clicked, this, &IIViewer::clearPaint);

    // 统一绑定左右视图的 ROI、缩放、拖拽、滚动条与快捷打开信号
    for (const int pane : {LEFT_IMG_WIDGET, RIGHT_IMG_WIDGET})
    {
        const int otherPane = (pane == LEFT_IMG_WIDGET) ? RIGHT_IMG_WIDGET : LEFT_IMG_WIDGET;
        ImageWidget *label = ui.imageLabel.at(pane);
        QScrollArea *scroll = ui.scrollArea.at(pane);

        connect(ui.roiEdits.at(pane).applyBtn, &QPushButton::clicked, this, [this, pane]() {
            handleInputPaintPos(pane);
        });
        connect(label, &ImageWidget::inform_real_Pos, this, [this, pane](QPointF startPt, QPointF endPt) {
            flushPaintPosEdit(pane, startPt, endPt);
        });
        connect(label, &ImageWidget::inform_drag_img, this, [this, pane](QPoint startPt, QPoint endPt) {
            handleRightMouseBtnDrag(pane, startPt, endPt);
        });
        connect(label, &ImageWidget::inform_zoom_in, this, [this, otherPane](int zoomIdx) {
            syncZoom(otherPane, zoomIdx, true);
        });
        connect(label, &ImageWidget::inform_zoom_out, this, [this, otherPane](int zoomIdx) {
            syncZoom(otherPane, zoomIdx, false);
        });
        connect(label, &ImageWidget::inform_change_master, this, [this, pane]() {
            masterScrollarea = ui.scrollArea.at(pane);
        });
        connect(label, &ImageWidget::inform_open_file_selector, this, [this, pane]() {
            openFileDialog(pane);
        });
        connect(label, &ImageWidget::inform_plot_contourf, this, [this, pane]() {
            plotContourf(pane);
        });
        connect(scroll->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this, pane](int value) {
            syncScrollBar(pane, Qt::Horizontal, value);
        });
        connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [this, pane](int value) {
            syncScrollBar(pane, Qt::Vertical, value);
        });
        connect(scroll->horizontalScrollBar(), &QScrollBar::sliderPressed, this, [this, pane]() {
            masterScrollarea = ui.scrollArea.at(pane);
        });
        connect(scroll->verticalScrollBar(), &QScrollBar::sliderPressed, this, [this, pane]() {
            masterScrollarea = ui.scrollArea.at(pane);
        });
    }

    connect(ui.dataAnalyseAction, &QAction::toggled, this, [this](bool checked) { toggleDockWidget(ui.dataAnalyseDockWgt, checked); });
    connect(ui.playListAction, &QAction::toggled, this, [this](bool checked) { toggleDockWidget(ui.playListDockWgt, checked); });

    // Connect file history table hover event to show tooltip with file path
    connect(ui.fileHistoryTable, &QTableWidget::cellEntered, this, [this](int row, int column) {
        if (column == 0)
        {
            const QTableWidgetItem *item = ui.fileHistoryTable->item(row, 0);
            if (item)
            {
                const QString filePath = item->data(Qt::UserRole).toString();
                if (!filePath.isEmpty())
                {
                    QToolTip::showText(QCursor::pos(), filePath, ui.fileHistoryTable);
                }
            }
        }
    });

    connect(this, &IIViewer::updateExchangeBtnStatus, this, &IIViewer::updateExchangeBtn);
    connect(this, &IIViewer::updateZoomLabelStatus, this, &IIViewer::updateZoomLabelText);
    connect(this, &IIViewer::needOpenFileFromCmdArgv, this, &IIViewer::openGivenFileFromCmdArgv);

    connect(&openedFileWatcher, &QFileSystemWatcher::fileChanged, this, &IIViewer::openedFileChanged);


    ui.dataAnalyseDockWgt->installEventFilter(this);
    ui.playListDockWgt->installEventFilter(this);
    ui.mainWidget->installEventFilter(this);

    ui.dataAnalyseAction->setChecked(settings.dataAnalyseDockVisible);
    ui.playListAction->setChecked(settings.playListDockVisible);
    if (settings.dataAnalyseDockVisible) { ui.dataAnalyseDockWgt->show(); } else { ui.dataAnalyseDockWgt->hide(); }
    if (settings.playListDockVisible)    { ui.playListDockWgt->show(); } else { ui.playListDockWgt->hide(); }
    ui.exchangeAreaPreviewBtn->setEnabled(false);
    ui.imageInfoBtn->setEnabled(false);
    ui.imageDiffInfoBtn->setEnabled(false);
    setWindowIcon(QIcon(":/image/src/resource/aboutlog.png"));
    if (ui.titleBar != nullptr)
    {
        ui.titleBar->setWindowIconPixmap(windowIcon());
        ui.titleBar->updateMaximizeButton(isMaximized());
    }

    applyWorkAreaMode(settings.workAreaDoubleImgMode);

    if(needOpenFilePath.length() > 0)
    {
        emit needOpenFileFromCmdArgv(needOpenFilePath);
    }

    // 启动后延迟执行自动更新检查（每周最多一次），避免影响窗口初始化
    QTimer::singleShot(3000, this, &IIViewer::checkUpdateIfDue);
}

void IIViewer::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::WindowStateChange && ui.titleBar != nullptr)
    {
        ui.titleBar->updateMaximizeButton(isMaximized());
    }

    if (event->type() == QEvent::WindowStateChange)
    {
        refreshNativeShadow();
    }

    QMainWindow::changeEvent(event);
}

void IIViewer::applyDpiScale(QScreen *screen)
{
    if (screen == nullptr)
    {
        return;
    }

#if QT_VERSION_MAJOR >= 6
    const qreal scale = 1.0;
#else
    const qreal scale = screen->logicalDotsPerInch() / 96.0;
#endif
    const int toolBarHeight = qRound(static_cast<qreal>(baseToolBarHeight) * scale);
    const int toolBarIconSize = qRound(static_cast<qreal>(baseToolBarIconSize) * scale);
    ui.toolBar->setFixedHeight(toolBarHeight);
    ui.toolBar->setIconSize(QSize(toolBarIconSize, toolBarIconSize));
    if (ui.titleBar != nullptr)
    {
        ui.titleBar->updateScale(scale);
        ui.titleBar->updateGeometry();
    }
    if (menuWidget() != nullptr)
    {
        menuWidget()->updateGeometry();
    }
    layout()->invalidate();

    // qDebug() << "[DPI] screen=" << screen->name()
    //          << "dpi=" << screen->logicalDotsPerInch()
    //          << "scale=" << scale
    //          << "titleBarHeight=" << (ui.titleBar != nullptr ? ui.titleBar->height() : -1)
    //          << "toolBarHeight=" << ui.toolBar->height()
    //          << "toolBarIconSize=" << ui.toolBar->iconSize();
}

void IIViewer::ensureWindowHandleConnections()
{
    if (windowHandleConnectionsInitialized)
    {
        return;
    }

    const QWindow *handle = window()->windowHandle();
    if (handle == nullptr)
    {
        return;
    }

    connect(handle, &QWindow::screenChanged, this, [this](QScreen *screen) {
        // qDebug() << "[DPI] screenChanged" << (screen != nullptr ? screen->name() : QStringLiteral("<null>"));
        applyDpiScale(screen);
    });

    if (handle->screen() != nullptr)
    {
        connect(handle->screen(), &QScreen::logicalDotsPerInchChanged, this, [this](qreal dpi) {
            Q_UNUSED(dpi);
            // qDebug() << "[DPI] logicalDotsPerInchChanged" << dpi;
            applyDpiScale(window()->windowHandle() != nullptr ? window()->windowHandle()->screen() : nullptr);
        });
    }

    windowHandleConnectionsInitialized = true;
}

void IIViewer::resetEmptyContainerSize(int pane, bool requireVisible)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return;
    }
    if (ui.imageLabel.at(pane)->pixMap != nullptr)
    {
        return;
    }
    if (requireVisible && !ui.scrollArea.at(pane)->isVisible())
    {
        return;
    }

    const int scrollWidth = ui.scrollArea.at(pane)->geometry().width();
    const int scrollHeight = ui.scrollArea.at(pane)->geometry().height();
    const int scrollBarWidth = ui.scrollArea.at(pane)->verticalScrollBar()->width();
    const int scrollBarHeight = ui.scrollArea.at(pane)->horizontalScrollBar()->height();
    ui.imageLabelContianer.at(pane)->resize(scrollWidth - scrollBarWidth, scrollHeight - scrollBarHeight);
    ui.imageLabelContianer.at(pane)->layout()->setContentsMargins(0, 0, 0, 0);
}

void IIViewer::showEvent(QShowEvent *event)
{
    initNativeFrame();

    ensureWindowHandleConnections();

    resetEmptyContainerSize(LEFT_IMG_WIDGET);
    resetEmptyContainerSize(RIGHT_IMG_WIDGET);

    QScreen* screen = window()->windowHandle()->screen(); 
    if (screen == nullptr) 
    {
        return;
    }
    applyDpiScale(screen);

    QMainWindow::showEvent(event);
}

void IIViewer::onUseRoiAction(bool check)
{
    if (check)
    {
        ui.useMoveToolAction->setChecked(false);
        ui.imageLabel.at(LEFT_IMG_WIDGET)->setMouseActionPaintRoi();
        ui.imageLabel.at(RIGHT_IMG_WIDGET)->setMouseActionPaintRoi();

        QPixmap penColorBtnIcon(32, 32); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
        penColorBtnIcon.fill(settings.penColor);
        ui.penColorSetBtn->setIcon(penColorBtnIcon);

        ui.penColorSetAction->setVisible(true);
        ui.penWidthAction->setVisible(true);
        // ui.toolBar->update();
    }
    else
    {
        ui.imageLabel.at(LEFT_IMG_WIDGET)->setMouseActionNone();
        ui.imageLabel.at(RIGHT_IMG_WIDGET)->setMouseActionNone();

        ui.penColorSetAction->setVisible(false);
        ui.penWidthAction->setVisible(false);
        // ui.toolBar->update();
    }
}

void IIViewer::onUseMoveAction(bool check)
{
    if (check)
    {
        ui.useRoiToolAction->setChecked(false);
        ui.penColorSetAction->setVisible(false);
        ui.penWidthAction->setVisible(false);
        ui.imageLabel.at(LEFT_IMG_WIDGET)->setMouseActionDragImg();
        ui.imageLabel.at(RIGHT_IMG_WIDGET)->setMouseActionDragImg();
    }
    else
    {
        ui.imageLabel.at(LEFT_IMG_WIDGET)->setMouseActionNone();
        ui.imageLabel.at(RIGHT_IMG_WIDGET)->setMouseActionNone();
    }
}

void IIViewer::applyWorkAreaMode(bool doubleMode)
{
    ui.workAreaSingleModeAction->setChecked(!doubleMode);
    ui.workAreaDoubleModeAction->setChecked(doubleMode);
    settings.workAreaDoubleImgMode = doubleMode;

    ui.scrollArea.at(RIGHT_IMG_WIDGET)->setVisible(doubleMode);
    ui.scrollAreaCenterFrame->setVisible(doubleMode);
    ui.openFileRightAction->setEnabled(doubleMode);
    ui.openUrlRightAction->setEnabled(doubleMode);
    ui.reloadFileRightAction->setEnabled(doubleMode);
    ui.closeRightAction->setEnabled(doubleMode);

    ui.syncLeft->setEnabled(doubleMode);
    ui.syncRight->setEnabled(doubleMode);
    ui.roiEdits.at(RIGHT_IMG_WIDGET).setEnabled(doubleMode);

    for (int i = 0; i < ui.fileHistoryTable->rowCount(); ++i)
    {
        auto *wgt = qobject_cast<QWidget *>(ui.fileHistoryTable->cellWidget(i, 1));
        if (wgt != nullptr)
        {
            for (const auto &childObj : wgt->children())
            {
                auto *btn = qobject_cast<QPushButton *>(childObj);
                if (btn != nullptr && btn->text() == "R")
                {
                    btn->setEnabled(doubleMode);
                }
            }
        }
    }

    // activate() redistributes space among visible children (triggers
    // QResizeEvent -> layoutChildren() on scroll areas). It does not
    // trigger a mainWidget resize, so eventFilter won't run. Resize
    // empty containers manually to match the new viewport sizes.
    ui.mainWidget->layout()->activate();
    resetEmptyContainerSize(LEFT_IMG_WIDGET, true);
    resetEmptyContainerSize(RIGHT_IMG_WIDGET, true);
    ui.mainWidget->updateGeometry();

    if (doubleMode && ui.imageLabel.at(RIGHT_IMG_WIDGET)->pixMap != nullptr && ui.imageLabel.at(LEFT_IMG_WIDGET)->pixMap != nullptr)
    {
        if (ui.scrollArea.at(RIGHT_IMG_WIDGET)->horizontalScrollBar() != nullptr)
        {
            syncScrollBar(RIGHT_IMG_WIDGET, Qt::Horizontal, ui.scrollArea.at(RIGHT_IMG_WIDGET)->horizontalScrollBar()->value());
        }
        if (ui.scrollArea.at(RIGHT_IMG_WIDGET)->verticalScrollBar() != nullptr)
        {
            syncScrollBar(RIGHT_IMG_WIDGET, Qt::Vertical, ui.scrollArea.at(RIGHT_IMG_WIDGET)->verticalScrollBar()->value());
        }
    }
}

void IIViewer::onSysOptionAction(bool check)
{
    Q_UNUSED(check);
    IIVOptionDialog dlg(this);
    dlg.set_uv_disp_mode(this->settings.uv_value_disp_mode);
    dlg.set_pix_val_bg_color_index(this->settings.pix_val_bg_index);
    dlg.set_pix_val_custom_bg_color(this->settings.pix_val_cus_bg_color);
    dlg.set_color_scheme(this->settings.colorScheme);
    dlg.set_ui_display_font(resolveUiDisplayFont(this->settings));
    if(dlg.exec() == IIVOptionDialog::DialogCode::Accepted)
    {
        this->settings.uv_value_disp_mode = dlg.uv_disp_mode;
        this->settings.pix_val_bg_index = dlg.pix_val_bg_color_index;
        this->settings.pix_val_cus_bg_color = dlg.pix_val_cus_bg_color;
        this->settings.uiFontFamily = dlg.ui_font_family;
        this->settings.uiFontPointSize = dlg.ui_font_point_size;
        if (this->settings.colorScheme != dlg.color_scheme)
        {
            this->settings.colorScheme = dlg.color_scheme;
            if (dlg.color_scheme == IIVOptionDialog::ColorScheme::LIGHT)
            {
                // Restore the style saved in settings when leaving dark mode
                // (dark mode may have forced the windows11 style).
                if (QStyleFactory::keys().contains(this->settings.theme))
                {
                    QApplication::setStyle(this->settings.theme);
                }
            }
            applyColorScheme(this->settings.colorScheme);
            refreshIcons();
        }
        const QFont uiFont = resolveUiDisplayFont(this->settings);
        QApplication::setFont(uiFont);

        refreshWidgetFont(this, uiFont);
        refreshWidgetFont(ui.titleBar, uiFont);
        refreshWidgetFont(ui.dataAnalyseDockWgt, uiFont);
        refreshWidgetFont(ui.playListDockWgt, uiFont);
        refreshWidgetFont(ui.dataAnalyseDockWgt != nullptr ? ui.dataAnalyseDockWgt->widget() : nullptr, uiFont);
        refreshWidgetFont(ui.playListDockWgt != nullptr ? ui.playListDockWgt->widget() : nullptr, uiFont);

        if (ui.titleBar != nullptr)
        {
            if (ui.titleBar->menuBar() != nullptr)
            {
                refreshWidgetFont(ui.titleBar->menuBar(), uiFont);
            }
        }
    }
}

void IIViewer::openedFileChanged(const QString &filePath)
{
    bool matched = false;
    for (const int pane : {LEFT_IMG_WIDGET, RIGHT_IMG_WIDGET})
    {
        if (filePath != openedFile.at(pane))
        {
            continue;
        }
        matched = true;

        const QDateTime curNotifyTime = QDateTime::currentDateTime();
        if (filePath == lastFileWatcherNotifyPath.at(pane) &&
            (lastFileWatcherNotifyTime.at(pane).msecsTo(curNotifyTime) < 100 || lastFileWatcherNotifyIsWaitProcess.at(pane))) // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
        {
            continue;
        }

        lastFileWatcherNotifyPath.at(pane) = filePath;
        lastFileWatcherNotifyTime.at(pane) = curNotifyTime;

        const QDateTime curModifiedTime = QFileInfo(filePath).lastModified();
        if (curModifiedTime > openedFileLastModifiedTime.at(pane))
        {
            lastFileWatcherNotifyIsWaitProcess.at(pane) = true;
            const auto resp = QMessageBox::information(this, tr("file changed"), filePath + tr(" has been changed, reload it?"), QMessageBox::StandardButton::Ok, QMessageBox::StandardButton::No);
            if (resp == QMessageBox::StandardButton::Ok)
            {
                reloadPane(pane);
            }
            lastFileWatcherNotifyIsWaitProcess.at(pane) = false;
        }
    }

    if (!matched)
    {
        openedFileWatcher.removePath(filePath);
    }
}

void IIViewer::closeEvent(QCloseEvent *event)
{
    auto reply = QMessageBox::question(this, tr("Confirm"), tr("Are you sure to quit?"), QMessageBox::StandardButton::Yes | QMessageBox::StandardButton::No);
    if (reply == QMessageBox::Yes)
    {
        // Save window position and screen info
        const QRect geometry = this->geometry();
        const QPoint center = geometry.center();
        const QScreen *screen = QApplication::screenAt(center);

        if (screen != nullptr)
        {
            settings.windowGeometry = geometry;
            settings.windowScreenName = screen->name();

            // Verify the screen still exists (multi-screen environment may change)
            bool screenExists = false;
            for (const QScreen *screen_it : QApplication::screens())
            {
                if (screen_it->name() == screen->name())
                {
                    screenExists = true;
                    break;
                }
            }

            if (!screenExists)
            {
                // Fallback to primary screen if current screen not found
                settings.windowScreenName = QApplication::primaryScreen()->name();
            }
        }
        else
        {
            // No screen found at center, use primary screen
            settings.windowGeometry = geometry;
            settings.windowScreenName = QApplication::primaryScreen()->name();
        }

        // Save window maximized state
        settings.windowMaximized = isMaximized();

        // Save dock panel visibility
        settings.dataAnalyseDockVisible = ui.dataAnalyseAction->isChecked();
        settings.playListDockVisible = ui.playListAction->isChecked();

        closeFile(LEFT_IMG_WIDGET);
        closeFile(RIGHT_IMG_WIDGET);
        QMainWindow::closeEvent(event);
        event->accept();
    }
    else
    {
        event->ignore();
    }
}

void IIViewer::setTitle()
{
#ifndef Q_OS_WINDOWS
    QString openedFile0_t(openedFile[0]);
    QString openedFile1_t(openedFile[1]);
    if (openedFile[0].length() > 50) // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    {
        openedFile0_t = openedFile[0].left(20) + ".........." + openedFile[0].right(20); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    }
    if (openedFile[1].length() > 50) // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    {
        openedFile1_t = openedFile[1].left(20) + ".........." + openedFile[1].right(20); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    }
    if (openedFile[0].isEmpty() && openedFile[1].isEmpty())
    {
        setWindowTitle("IIViewer");
    }
    else if (openedFile[0].isEmpty() || openedFile[1].isEmpty())
    {
        setWindowTitle(openedFile0_t + openedFile1_t + " - IIViewer");
    }
    else
    {
        setWindowTitle(openedFile0_t + "<--->" + openedFile1_t + " - IIViewer");
    }
#endif
}

void IIViewer::addFileToHistory(const QString &filePath)
{
    constexpr int maxHistoryEntries = 50;
    const QString fileName = QFileInfo(filePath).fileName();

    // 若已存在则先移除，随后统一插到顶部
    for (int i = 0; i < ui.fileHistoryTable->rowCount(); ++i)
    {
        const QTableWidgetItem *item = ui.fileHistoryTable->item(i, 0);
        if (item != nullptr && item->data(Qt::UserRole).toString() == filePath)
        {
            ui.fileHistoryTable->removeRow(i);
            break;
        }
    }

    ui.fileHistoryTable->insertRow(0);
    auto *newItem = new QTableWidgetItem(fileName);
    newItem->setData(Qt::UserRole, filePath);
    ui.fileHistoryTable->setItem(0, 0, newItem);

    auto *buttonWidget = new QWidget();
    auto *buttonLayout = new QHBoxLayout(buttonWidget);
    buttonLayout->setContentsMargins(2, 2, 2, 2);
    buttonLayout->setSpacing(2);

    auto *leftBtn = new QPushButton("L", buttonWidget);
    leftBtn->setMaximumWidth(25); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    leftBtn->setToolTip(QCoreApplication::translate("mainWindow", "Open in left", nullptr));
    connect(leftBtn, &QPushButton::clicked, this, [this, filePath]() {
        openLocalFile(filePath, LEFT_IMG_WIDGET);
    });

    auto *rightBtn = new QPushButton("R", buttonWidget);
    rightBtn->setMaximumWidth(25); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    rightBtn->setToolTip(QCoreApplication::translate("mainWindow", "Open in right", nullptr));
    rightBtn->setEnabled(settings.workAreaDoubleImgMode);
    connect(rightBtn, &QPushButton::clicked, this, [this, filePath]() {
        openLocalFile(filePath, RIGHT_IMG_WIDGET);
    });

    buttonLayout->addStretch();
    buttonLayout->addWidget(leftBtn);
    buttonLayout->addWidget(rightBtn);
    ui.fileHistoryTable->setCellWidget(0, 1, buttonWidget);

    while (ui.fileHistoryTable->rowCount() > maxHistoryEntries)
    {
        ui.fileHistoryTable->removeRow(ui.fileHistoryTable->rowCount() - 1);
    }
}

void IIViewer::openFileDialog(int pane)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return;
    }

    auto fileName = QFileDialog::getOpenFileName(this, tr("open images"), settings.workPath,
        "Images files(*.jpg *.JPG *.jpeg *.JPEG *.png *.PNG *.bmp *.BMP *.tif *.TIF *.tiff *.TIFF *.heic *.HEIC);;"
        "Raw files(*.raw *.RAW);;"
        "Pnm files(*.pnm *.PNM);;"
        "Pgm files(*.pgm *.PGM);;"
        "Yuv files(*.yuv *.YUV);;"
        "Tiff files(*.tif *.TIF *.tiff *.TIFF);;"
        "Dng files(*.dng *.DNG);;"
        "All files(*.*)");

    if (fileName.isEmpty())
    {
        return;
    }

    openLocalFile(fileName, pane, true);
}

/**
 * @brief 从命令行参数启动并打开图像，如果注册了文件关联，双击图像直接进入程序
 *
 * @param image
 */
void IIViewer::openGivenFileFromCmdArgv(QString& image)
{
    if (detectImageFormat(image) != ImageFileFormat::Unsupported)
    {
        openLocalFile(image, LEFT_IMG_WIDGET);
    }
}

void IIViewer::loadFilePostProcessLayoutAndScrollValue(int leftOrRight)
{
    int master = LEFT_IMG_WIDGET;
    int slave = RIGHT_IMG_WIDGET;
    if (leftOrRight == LEFT_IMG_WIDGET)
    {
    }
    else if (leftOrRight == RIGHT_IMG_WIDGET)
    {
        master = RIGHT_IMG_WIDGET;
        slave = LEFT_IMG_WIDGET;
    }

    if (!openedFile.at(slave).isEmpty())
    {
        const int zoomIdx = ui.imageLabel.at(slave)->zoomIdx;
        if (zoomIdx > 2)
        {
            ui.imageLabel.at(master)->zoomIn(zoomIdx);
        }
        else if (zoomIdx < 2)
        {
            ui.imageLabel.at(master)->zoomOut(zoomIdx);
        }
        ui.imageLabelContianer.at(master)->layout()->setContentsMargins(ui.imageLabelContianer.at(slave)->layout()->contentsMargins());
        ui.imageLabelContianer.at(master)->resize(ui.imageLabelContianer.at(slave)->size());

        int value = ui.scrollArea.at(slave)->horizontalScrollBar()->value();
        ui.scrollArea.at(master)->horizontalScrollBar()->setValue(value);
        value = ui.scrollArea.at(slave)->verticalScrollBar()->value();
        ui.scrollArea.at(master)->verticalScrollBar()->setValue(value);
    }
    else
    {
        const int scrollAreaClientWidth = ui.scrollArea.at(master)->width() - ui.scrollArea.at(master)->verticalScrollBar()->width();
        const int scrollAreaClientHeight = ui.scrollArea.at(master)->height() - ui.scrollArea.at(master)->horizontalScrollBar()->height();

        ui.imageLabelContianer.at(master)->resize(std::max(scrollAreaClientWidth, originSize.at(master).width()), std::max(scrollAreaClientHeight, originSize.at(master).height()));
        int margin_hor = 0;
        int margin_ver = 0;
        if (scrollAreaClientWidth > originSize.at(master).width())
        {
            margin_hor = (scrollAreaClientWidth - originSize.at(master).width()) / 2;
        }
        if (scrollAreaClientHeight > originSize.at(master).height())
        {
            margin_ver = (scrollAreaClientHeight - originSize.at(master).height()) / 2;
        }
        ui.imageLabelContianer.at(master)->layout()->setContentsMargins(margin_hor, margin_ver, margin_hor, margin_ver);

        const int hmax = ui.scrollArea.at(master)->horizontalScrollBar()->maximum();
        const int hmin = ui.scrollArea.at(master)->horizontalScrollBar()->minimum();
        const int vmax = ui.scrollArea.at(master)->verticalScrollBar()->maximum();
        const int vmin = ui.scrollArea.at(master)->verticalScrollBar()->minimum();

        ui.scrollArea.at(master)->horizontalScrollBar()->setValue((hmax - hmin) / 2);
        ui.scrollArea.at(master)->verticalScrollBar()->setValue((vmax - vmin) / 2);
    }
}

IIViewer::ImageFileFormat IIViewer::detectImageFormat(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg") ||
        suffix == QLatin1String("png") || suffix == QLatin1String("bmp") ||
        suffix == QLatin1String("tif") || suffix == QLatin1String("tiff"))
    {
        return ImageFileFormat::Standard;
    }
    if (suffix == QLatin1String("heic"))
    {
        return ImageFileFormat::Heif;
    }
    if (suffix == QLatin1String("raw"))
    {
        return ImageFileFormat::Raw;
    }
    if (suffix == QLatin1String("pnm"))
    {
        return ImageFileFormat::Pnm;
    }
    if (suffix == QLatin1String("pgm"))
    {
        return ImageFileFormat::Pgm;
    }
    if (suffix == QLatin1String("yuv"))
    {
        return ImageFileFormat::Yuv;
    }
    if (suffix == QLatin1String("rgb"))
    {
        return ImageFileFormat::Rgb;
    }
    if (suffix == QLatin1String("dng"))
    {
        return ImageFileFormat::Dng;
    }
    return ImageFileFormat::Unsupported;
}

bool IIViewer::commitLoadedImage(int pane, const QString &fileName, const QSize &imageSize,
                                 bool reload, const std::function<void(ImageWidget *)> &applyPixmap,
                                 bool addToHistory)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return false;
    }

    const int otherPane = (pane == LEFT_IMG_WIDGET) ? RIGHT_IMG_WIDGET : LEFT_IMG_WIDGET;
    if (!openedFile.at(otherPane).isEmpty() && imageSize != originSize.at(otherPane))
    {
        QMessageBox::warning(this, tr("warning"), tr("image0 size != image1 size"), QMessageBox::StandardButton::Ok);
        return false;
    }

    if (!reload)
    {
        closeFile(pane);
    }

    openedFile.at(pane) = fileName;
    originSize.at(pane) = imageSize;

    ImageWidget *widget = ui.imageLabel.at(pane);
    widget->paintBegin = false;
    widget->paintEnd = false;
    widget->imgName = &openedFile.at(pane); // 使用 openedFile，因为 ImageWidget 会持有它的指针
    applyPixmap(widget);
    widget->lastCurve.fill(QPoint(0, 0));

    if (!reload)
    {
        loadFilePostProcessLayoutAndScrollValue(pane);
        if (addToHistory)
        {
            addFileToHistory(fileName);
        }
    }

    return true;
}

bool IIViewer::loadStandardImageFile(const QString &fileName, int scrollArea, bool reload, bool autoTransform)
{
    QImageReader reader(fileName);
    if (autoTransform)
    {
        reader.setAutoTransform(true);
    }
    if (!reader.canRead())
    {
        const QString txt_info = QString("can not open ") + fileName + QString(" as image!");
        QMessageBox::information(this, tr("error"), txt_info, QMessageBox::StandardButton::Ok);
        return false;
    }
    return commitLoadedImage(scrollArea, fileName, reader.size(), reload,
                             [](ImageWidget *widget) { widget->setPixmap(); });
}

bool IIViewer::openLocalFile(const QString &filePath, int pane, bool updateWorkPath)
{
    if (filePath.isEmpty() || (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET))
    {
        return false;
    }

    const QString path = filePath; // NOLINT(performance-unnecessary-copy-initialization) -- 复制一份，防止历史列表回调在更新行时释放捕获源
    const QFileInfo info(path);
    if (!info.isFile())
    {
        return false;
    }

    if (updateWorkPath)
    {
        settings.workPath = info.absolutePath();
    }

    if (!loadFile(path, pane, false))
    {
        return false;
    }

    masterScrollarea = ui.scrollArea.at(pane);
    openedFileWatcher.addPath(path);
    openedFileLastModifiedTime.at(pane) = info.lastModified();
    setTitle();
    emit updateExchangeBtnStatus();
    emit updateZoomLabelStatus();
    return true;
}

bool IIViewer::reloadPane(int pane)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return false;
    }

    const QString filePath = openedFile.at(pane);
    if (filePath.isEmpty())
    {
        return false;
    }

    if (isRemoteUrl(filePath))
    {
        loadNetworkImage(QUrl(filePath), pane);
        return true;
    }

    if (!loadFile(filePath, pane, true))
    {
        return false;
    }

    masterScrollarea = ui.scrollArea.at(pane);
    openedFileLastModifiedTime.at(pane) = QFileInfo(filePath).lastModified();
    emit updateExchangeBtnStatus();
    return true;
}

bool IIViewer::loadFile(const QString &fileName, int scrollArea, bool reload)
{
    switch (detectImageFormat(fileName))
    {
    case ImageFileFormat::Standard:
        return loadStandardImageFile(fileName, scrollArea, reload, true);
    case ImageFileFormat::Heif:
        return loadHeifFile(fileName, scrollArea, reload);
    case ImageFileFormat::Raw:
        return loadRawFile(fileName, scrollArea, reload);
    case ImageFileFormat::Pnm:
        return loadPnmFile(fileName, scrollArea, reload);
    case ImageFileFormat::Pgm:
        return loadPgmFile(fileName, scrollArea, reload);
    case ImageFileFormat::Yuv:
        return loadYuvFile(fileName, scrollArea, reload);
    case ImageFileFormat::Rgb:
        return loadRgbFile(fileName, scrollArea, reload);
    case ImageFileFormat::Dng:
        return loadDngFile(fileName, scrollArea, reload);
    case ImageFileFormat::Unsupported:
    default:
        QMessageBox::warning(this, tr("not support"), tr("this format file not support yet!"), QMessageBox::StandardButton::Ok);
        return false;
    }
}

void IIViewer::closeFile(int pane)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return;
    }
    if (ui.imageLabel.at(pane)->pixMap == nullptr)
    {
        return;
    }
    const int otherPane = (pane == LEFT_IMG_WIDGET) ? RIGHT_IMG_WIDGET : LEFT_IMG_WIDGET;
    if (ui.imageLabel.at(otherPane)->pixMap != nullptr)
    {
        masterScrollarea = ui.scrollArea.at(otherPane);
    }

    ImageWidget *widget = ui.imageLabel.at(pane);
    widget->releaseBuffer();
    widget->paintBegin = false;
    widget->paintEnd = false;
    widget->zoomIdx = 2; // 关闭之后恢复到1.0x倍率
    widget->openedImgType = UNKNOW_IMG;
    widget->rawBayerType = BayerPatternType::BAYER_UNKNOW;
    widget->rawDataBit = 0;

    const QString closingPath = openedFile.at(pane);
    openedFile.at(pane).clear();
    if (!closingPath.isEmpty() && openedFile.at(otherPane) != closingPath)
    {
        openedFileWatcher.removePath(closingPath);
    }

    setTitle();
    ui.roiEdits.at(pane).clear();

    resetEmptyContainerSize(pane);

    emit updateExchangeBtnStatus();
    emit updateZoomLabelStatus();
}

void IIViewer::setPenWidth(int width)
{
    ui.imageLabel.at(0)->setPenWidth(width);
    ui.imageLabel.at(1)->setPenWidth(width);
}

void IIViewer::refreshIcons()
{
    // Re-set every themed icon after a color scheme change; iconPath()
    // resolves the -light/-dark suffix from the current scheme.
    ui.openFileLeftAction->setIcon(QIcon(iconPath("file-earmark-left")));
    ui.openFileRightAction->setIcon(QIcon(iconPath("file-earmark-right")));
    ui.openUrlLeftAction->setIcon(QIcon(iconPath("open-url-left")));
    ui.openUrlRightAction->setIcon(QIcon(iconPath("open-url-right")));
    ui.reloadFileLeftAction->setIcon(QIcon(iconPath("reload-left")));
    ui.reloadFileRightAction->setIcon(QIcon(iconPath("reload-right")));
    ui.closeLeftAction->setIcon(QIcon(iconPath("file-x")));
    ui.closeRightAction->setIcon(QIcon(iconPath("file-x")));
    ui.dataAnalyseAction->setIcon(QIcon(iconPath("data-analyse")));
    ui.playListAction->setIcon(QIcon(iconPath("play-list")));
    ui.workAreaSingleModeAction->setIcon(QIcon(iconPath("single_rect")));
    ui.workAreaDoubleModeAction->setIcon(QIcon(iconPath("double_rect")));
    ui.useRoiToolAction->setIcon(QIcon(iconPath("bounding-box-circles")));
    ui.useMoveToolAction->setIcon(QIcon(iconPath("arrows-move")));
    ui.sysOptionAction->setIcon(QIcon(iconPath("options")));
    ui.aboutThisAction->setIcon(QIcon(iconPath("info-circle")));
    ui.checkUpdateAction->setIcon(QIcon(iconPath("update_version")));
    ui.onlineHelpAction->setIcon(QIcon(iconPath("help-circle")));
    ui.exchangeAreaPreviewBtn->setIcon(QIcon(iconPath("right2left")));
    ui.imageInfoBtn->setIcon(QIcon(iconPath("img-info")));
    ui.imageDiffInfoBtn->setIcon(QIcon(iconPath("compare_diff")));
    ui.roiEdits.at(LEFT_IMG_WIDGET).applyBtn->setIcon(QIcon(iconPath("check-lg")));
    ui.roiEdits.at(RIGHT_IMG_WIDGET).applyBtn->setIcon(QIcon(iconPath("check-lg")));
    ui.syncRight->setIcon(QIcon(iconPath("arrow-right-short")));
    ui.syncLeft->setIcon(QIcon(iconPath("arrow-left-short")));
    ui.clearPaintBtn->setIcon(QIcon(iconPath("eraser")));
    // Sub-menus have no stored pointer; find them by objectName via the menu
    // bar actions. On Windows the menu bar is hosted inside the custom title
    // bar (QMainWindow::menuBar() would create a new one and evict the title
    // bar from the menu widget area); other platforms use the native menu bar.
    QMenuBar *mbar = (ui.titleBar != nullptr)
                         ? ui.titleBar->menuBar()
                         : QMainWindow::menuBar();
    for (QAction *menuAct : mbar->actions())
    {
        if (QMenu *menu = menuAct->menu())
        {
            for (QAction *subAct : menu->actions())
            {
                if (QMenu *sub = subAct->menu())
                {
                    if (sub->objectName() == QLatin1String("themeMenu"))
                    {
                        sub->setIcon(QIcon(iconPath("skin")));
                    }
                    else if (sub->objectName() == QLatin1String("mouseForMenu"))
                    {
                        sub->setIcon(QIcon(iconPath("mouse")));
                    }
                }
            }
        }
    }
    if (ui.titleBar != nullptr)
    {
        // Refresh hover overlays and themed window-button icons explicitly;
        // palette-change events alone are not reliable on style switches.
        ui.titleBar->refreshThemeStyles();
    }
}

void IIViewer::setTheme(int themeIdx)
{
    const QStringList themeKeys = QStyleFactory::keys();
    if (themeIdx < 0 || themeIdx >= themeKeys.size() || themeIdx >= ui.themes.size())
    {
        return;
    }

    QApplication::setStyle(themeKeys.at(themeIdx));
    settings.theme = themeKeys.at(themeIdx);
    for (int i = 0; i < ui.themes.size(); ++i)
    {
        ui.themes.at(i)->setChecked(i == themeIdx);
    }
}

void IIViewer::toggleDockWidget(QDockWidget *dock, bool checked)
{
    if (dock == nullptr)
    {
        return;
    }
    if (checked)
    {
        dock->show();
    }
    else
    {
        dock->close();
    }

    QLayout *lyout = ui.mainWidget->layout();
    lyout->invalidate();
    lyout->activate();

    QResizeEvent event(this->size(), this->size());
    resizeEvent(&event);
}

void IIViewer::syncRoiEdits(int srcPane, int dstPane) const
{
    const auto &src = ui.roiEdits.at(srcPane);
    const auto &dst = ui.roiEdits.at(dstPane);
    dst.startX->setText(src.startX->text());
    dst.startY->setText(src.startY->text());
    dst.endX->setText(src.endX->text());
    dst.endY->setText(src.endY->text());
}

void IIViewer::flushPaintPosEdit(int pane, QPointF startPt, QPointF endPt) const
{
    const QPoint realStartPt = startPt.toPoint();
    const QPoint realEndPt = endPt.toPoint();
    const auto &edits = ui.roiEdits.at(pane);
    edits.startX->setText(QString::asprintf("%d", realStartPt.x()));
    edits.startY->setText(QString::asprintf("%d", realStartPt.y()));
    edits.endX->setText(QString::asprintf("%d", realEndPt.x()));
    edits.endY->setText(QString::asprintf("%d", realEndPt.y()));
}

void IIViewer::handleInputPaintPos(int pane)
{
    ImageWidget *widget = ui.imageLabel.at(pane);
    const auto &edits = ui.roiEdits.at(pane);
    if (widget->pixMap == nullptr || edits.hasEmptyField())
    {
        return;
    }

    const int maxWidth = widget->pixMap->width();
    const int maxHeight = widget->pixMap->height();
    const int start_x = std::min(edits.startX->text().toInt(), maxWidth);
    const int start_y = std::min(edits.startY->text().toInt(), maxHeight);
    const int end_x = std::min(edits.endX->text().toInt(), maxWidth);
    const int end_y = std::min(edits.endY->text().toInt(), maxHeight);
    const float scale_ratio = widget->zoomList.at(widget->zoomIdx);
    widget->ptCodInfo.paintCoordinates.at(0) = QPoint(static_cast<int>(static_cast<float>(start_x) * scale_ratio), static_cast<int>(static_cast<float>(start_y) * scale_ratio));
    widget->ptCodInfo.paintCoordinates.at(1) = QPoint(static_cast<int>(static_cast<float>(end_x) * scale_ratio), static_cast<int>(static_cast<float>(end_y) * scale_ratio));
    widget->ptCodInfo.originPaintCoordinates.at(0) = QPoint(start_x, start_y);
    widget->ptCodInfo.originPaintCoordinates.at(1) = QPoint(end_x, end_y);
    widget->ptCodInfo.originScaleRatio = 1.0F;
    widget->paintEnd = true;
    widget->repaint();
}

void IIViewer::plotContourf(int pane)
{
    if (pane != LEFT_IMG_WIDGET && pane != RIGHT_IMG_WIDGET)
    {
        return;
    }

    ImageWidget *srcWidget = ui.imageLabel.at(pane);
    const auto &edits = ui.roiEdits.at(pane);
    if (srcWidget->pixMap == nullptr || edits.hasEmptyField())
    {
        return;
    }

    const QPoint st0(edits.startX->text().toInt(), edits.startY->text().toInt());
    const QPoint st1(edits.endX->text().toInt(), edits.endY->text().toInt());

    DataVisualDialog *dlg = new DataVisualDialog(this, true, srcWidget, st0, st1);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->exec();
}

// void IIViewer::plotRgbHist()
// {
// }

void IIViewer::selectPenPaintColor()
{
    QColorDialog dlg(settings.penColor, this);
    if (dlg.exec() == QColorDialog::DialogCode::Accepted)
    {
        settings.penColor = dlg.selectedColor();
        ui.imageLabel.at(LEFT_IMG_WIDGET)->setPaintPenColor(settings.penColor);
        ui.imageLabel.at(RIGHT_IMG_WIDGET)->setPaintPenColor(settings.penColor);
    }
    QPixmap penColorBtnIcon(32, 32); // NOLINT(cppcoreguidelines-avoid-magic-numbers, readability-magic-numbers)
    penColorBtnIcon.fill(settings.penColor);
    ui.penColorSetBtn->setIcon(penColorBtnIcon);
}

void IIViewer::syncZoom(int targetPane, int zoomIdx, bool isZoomIn)
{
    const int srcPane = (targetPane == LEFT_IMG_WIDGET) ? RIGHT_IMG_WIDGET : LEFT_IMG_WIDGET;
    masterScrollarea = ui.scrollArea.at(srcPane);
    if (zoomIdx >= 0 && zoomIdx < ZOOM_LIST_LENGTH)
    {
        ui.zoomRatioLabel->setText(ui.imageLabel.at(targetPane)->zoomListLabel.at(zoomIdx));
    }
    if (ui.imageLabel.at(targetPane)->pixMap != nullptr)
    {
        if (isZoomIn)
        {
            ui.imageLabel.at(targetPane)->zoomIn(zoomIdx);
        }
        else
        {
            ui.imageLabel.at(targetPane)->zoomOut(zoomIdx);
        }
        ui.imageLabelContianer.at(targetPane)->resize(ui.imageLabelContianer.at(srcPane)->size());
        ui.imageLabelContianer.at(targetPane)->layout()->setContentsMargins(ui.imageLabelContianer.at(srcPane)->layout()->contentsMargins());
    }
}

void IIViewer::clearPaint()
{
    for (const int pane : {LEFT_IMG_WIDGET, RIGHT_IMG_WIDGET})
    {
        ui.roiEdits.at(pane).clear();
        ImageWidget *widget = ui.imageLabel.at(pane);
        widget->ptCodInfo.paintCoordinates.at(0) = QPoint();
        widget->ptCodInfo.paintCoordinates.at(1) = QPoint();
        widget->ptCodInfo.originPaintCoordinates.at(0) = QPoint();
        widget->ptCodInfo.originPaintCoordinates.at(1) = QPoint();
        widget->ptCodInfo.originScaleRatio = 1.0F;
        widget->repaint();
    }
}

void IIViewer::handleRightMouseBtnDrag(int pane, QPointF startPt, QPointF endPt)
{
    QScrollArea *scroll = ui.scrollArea.at(pane);
    if (!scroll->horizontalScrollBar()->isVisible() && !scroll->verticalScrollBar()->isVisible())
    {
        return;
    }
    masterScrollarea = scroll;
    const int curHscrollVal = scroll->horizontalScrollBar()->value();
    const int delta_x = static_cast<int>(startPt.x() - endPt.x());
    const int curVscrollVal = scroll->verticalScrollBar()->value();
    const int delta_y = static_cast<int>(startPt.y() - endPt.y());
    scroll->horizontalScrollBar()->setValue(curHscrollVal + delta_x);
    scroll->verticalScrollBar()->setValue(curVscrollVal + delta_y);
}

void IIViewer::syncScrollBar(int srcPane, Qt::Orientation orientation, int value)
{
    const int dstPane = (srcPane == LEFT_IMG_WIDGET) ? RIGHT_IMG_WIDGET : LEFT_IMG_WIDGET;
    ui.imageLabel.at(srcPane)->update(ui.imageLabel.at(srcPane)->zoomTextRect.toRect());
    ui.imageLabel.at(srcPane)->update(ui.imageLabel.at(srcPane)->pixValPaintRect.toRect());
    if (ui.imageLabel.at(dstPane)->pixMap == nullptr || masterScrollarea == ui.scrollArea.at(dstPane))
    {
        return;
    }

    ui.imageLabelContianer.at(dstPane)->layout()->setContentsMargins(ui.imageLabelContianer.at(srcPane)->layout()->contentsMargins());
    ui.imageLabelContianer.at(dstPane)->resize(ui.imageLabelContianer.at(srcPane)->size());
    QScrollBar *dstBar = (orientation == Qt::Horizontal)
                             ? ui.scrollArea.at(dstPane)->horizontalScrollBar()
                             : ui.scrollArea.at(dstPane)->verticalScrollBar();
    dstBar->setValue(value);
}

void IIViewer::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
    {
        event->acceptProposedAction();
    }
    else
    {
        event->ignore();
    }
}

void IIViewer::dropEvent(QDropEvent *event)
{
    const QRect mainWidget_rect = ui.mainWidget->geometry();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    const QPointF dropPt = event->posF();
#else
    const QPointF dropPt = event->position();
#endif
    if (dropPt.x() < mainWidget_rect.left() || dropPt.x() > mainWidget_rect.right() || dropPt.y() < mainWidget_rect.top() || dropPt.y() > mainWidget_rect.bottom())
    {
        return;
    }
    const QMimeData *mData = event->mimeData();
    if (!mData->hasUrls())
    {
        return;
    }
    auto urlList = mData->urls();
    if (urlList.length() == 1)
    {
        const QString fileName0 = urlList.at(0).toLocalFile();
        if (fileName0.isEmpty())
        {
            return;
        }
        const auto scrollArea0_rect = ui.scrollArea.at(LEFT_IMG_WIDGET)->geometry().translated(mainWidget_rect.topLeft());
        const auto scrollArea1_rect = ui.scrollArea.at(RIGHT_IMG_WIDGET)->geometry().translated(mainWidget_rect.topLeft());
        if (scrollArea0_rect.left() < dropPt.x() && dropPt.x() < scrollArea0_rect.right())
        {
            openLocalFile(fileName0, LEFT_IMG_WIDGET, true);
        }
        else if (scrollArea1_rect.left() < dropPt.x() && dropPt.x() < scrollArea1_rect.right())
        {
            openLocalFile(fileName0, RIGHT_IMG_WIDGET, true);
        }
    }
    else
    {
        QMessageBox::critical(this, tr("error"), tr("At most 1 image!"), QMessageBox::StandardButton::Ok);
    }
}

bool IIViewer::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == ui.dataAnalyseDockWgt && event->type() == QEvent::Close)
    {
        ui.dataAnalyseAction->setChecked(false);
        return true;
    }
    if (obj == ui.playListDockWgt && event->type() == QEvent::Close)
    {
        ui.playListAction->setChecked(false);
        return true;
    }
    if (obj == ui.mainWidget && event->type() == QEvent::Resize)
    {
        resetEmptyContainerSize(LEFT_IMG_WIDGET);
        resetEmptyContainerSize(RIGHT_IMG_WIDGET);
    }

    return QMainWindow::eventFilter(obj, event);
}

IIViewer::~IIViewer()
{
    settings.dumpSettingsToFile();
}
