#pragma once

#include <QtGlobal>
#include <QWidget>

class QLabel;
class QMenuBar;
class QEvent;
class QMouseEvent;
class QPushButton;
class QIcon;

class TitleBar final : public QWidget
{
public:
    explicit TitleBar(QWidget *parent = nullptr);

    void setMenuBar(QMenuBar *menuBar);
    [[nodiscard]] QMenuBar *menuBar() const;
    void setWindowIconPixmap(const QIcon &icon);
    void updateMaximizeButton(bool maximized);
    void updateScale(qreal scaleFactor);
    void refreshThemeStyles();

    [[nodiscard]] QPushButton *getMinimizeButton() const { return minimizeButton; }
    [[nodiscard]] QPushButton *getMaximizeButton() const { return maximizeButton; }
    [[nodiscard]] QPushButton *getCloseButton() const { return closeButton; }

protected:
    void changeEvent(QEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void syncMenuBarFont();
    void updateButtonIcons(bool maximized);
    void refreshWindowButtonStyles();
    void refreshMenuBarStyles();

    QLabel *iconLabel;
    QMenuBar *menuBarWidget = nullptr;
    QPushButton *minimizeButton;
    QPushButton *maximizeButton;
    QPushButton *closeButton;
    qreal scale = 1.0;
    bool refreshingStyles = false;
};
