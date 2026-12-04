#pragma once

#include <QMainWindow>

class QCheckBox;
class QCloseEvent;
class QLabel;
class QPushButton;
class QSystemTrayIcon;
class QTableView;

namespace pos {
class OrdersModel;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(pos::OrdersModel *model, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildUi();
    void updateActions();
    void updateSelection();
    void showMessage(const QString &text, bool error);
    void ensureTray();
    void restoreFromTray();
    void scheduleRowResize();
    int selectedRow() const;

    pos::OrdersModel *m_model;
    QTableView *m_table = nullptr;
    QLabel *m_selectionLabel = nullptr;
    QLabel *m_actionStatus = nullptr;
    QLabel *m_banner = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QPushButton *m_releaseButton = nullptr;
    QPushButton *m_reconcileButton = nullptr;
    QCheckBox *m_simulateFailure = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    bool m_quitRequested = false;
};
