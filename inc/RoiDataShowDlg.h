#pragma once
#include <QDialog>
#include <QPushButton>
#include <QTextEdit>

class RoiDataShowDlg final : public QDialog
{
    Q_OBJECT
public:
    RoiDataShowDlg() = delete;
    explicit RoiDataShowDlg(QWidget *parent);
    void setRoiExportText(const QString &info);

private:
    void initUI();
    QTextEdit* roiInfoEdit;
    QPushButton* closeBtn;

public slots:
    void onCloseBtn();
};

