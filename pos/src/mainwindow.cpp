#include "mainwindow.h"

#include "orders_model.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

using pos::ActionState;
using pos::Order;
using pos::OrdersModel;

namespace {

QLabel *makeLabel(const QString &text, const QString &objectName = QString())
{
    auto *label = new QLabel(text);
    if (!objectName.isEmpty()) {
        label->setObjectName(objectName);
    }
    label->setWordWrap(true);
    return label;
}

} // namespace

MainWindow::MainWindow(OrdersModel *model, QWidget *parent)
    : QMainWindow(parent)
    , m_model(model)
{
    setWindowTitle(QStringLiteral("flower-checkout — касса"));
    resize(1080, 720);
    buildUi();

    connect(m_model, &OrdersModel::stateChanged, this, &MainWindow::updateSelection);
    connect(m_model, &OrdersModel::pendingChanged, this, &MainWindow::updateSelection);
    connect(m_model, &OrdersModel::loadingChanged, this, [this](bool loading) {
        m_refreshButton->setText(loading ? QStringLiteral("Обновление…") : QStringLiteral("Обновить"));
        m_refreshButton->setEnabled(!loading);
        updateSelection();
    });
    connect(m_model, &OrdersModel::message, this, [this](const QString &text, bool error) {
        showMessage(text, error);
        if (isHidden() && m_tray != nullptr && m_tray->isVisible()) {
            m_tray->showMessage(QStringLiteral("flower-checkout — касса"), text,
                                error ? QSystemTrayIcon::Warning : QSystemTrayIcon::Information,
                                4000);
        }
    });
    connect(m_model, &QAbstractItemModel::modelReset, this, [this]() {
        scheduleRowResize();
        if (m_model->rowCount() > 0 && selectedRow() < 0) {
            m_table->selectRow(0);
        }
        updateSelection();
    });
    connect(m_model, &QAbstractItemModel::dataChanged, this, [this]() {
        scheduleRowResize();
        updateSelection();
    });

    updateSelection();
}

MainWindow::~MainWindow() = default;

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("central"));
    setCentralWidget(central);

    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(26, 22, 26, 18);
    root->setSpacing(14);

    // Header ---------------------------------------------------------------
    auto *header = new QVBoxLayout;
    header->setSpacing(6);

    auto *title = makeLabel(QStringLiteral("Касса"), QStringLiteral("title"));
    auto *subtitle = makeLabel(
        QStringLiteral("Выдача заказов, импортированных в веб-админке. "
                       "Список загружается с сервера, интерфейс не блокируется."),
        QStringLiteral("subtitle"));

    auto *toolbar = new QHBoxLayout;
    auto *apiLabel = makeLabel(QStringLiteral("API: %1").arg(m_model->apiBaseUrl().toString()),
                               QStringLiteral("api"));
    apiLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_refreshButton = new QPushButton(QStringLiteral("Обновить"));
    m_refreshButton->setObjectName(QStringLiteral("secondaryButton"));
    connect(m_refreshButton, &QPushButton::clicked, m_model, &OrdersModel::refresh);

    toolbar->addWidget(apiLabel);
    toolbar->addStretch(1);
    toolbar->addWidget(m_refreshButton);

    header->addWidget(title);
    header->addWidget(subtitle);
    header->addLayout(toolbar);
    root->addLayout(header);

    // Result banner --------------------------------------------------------
    m_banner = makeLabel(QString(), QStringLiteral("banner"));
    m_banner->hide();
    root->addWidget(m_banner);

    // Orders table ---------------------------------------------------------
    auto *tableFrame = new QFrame;
    tableFrame->setObjectName(QStringLiteral("card"));
    auto *tableLayout = new QVBoxLayout(tableFrame);
    tableLayout->setContentsMargins(0, 0, 0, 0);

    m_table = new QTableView;
    m_table->setModel(m_model);
    m_table->setAlternatingRowColors(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(true);
    m_table->setShowGrid(false);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setMinimumSectionSize(44);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setSectionResizeMode(OrdersModel::ExternalIdColumn,
                                                      QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(OrdersModel::StatusColumn,
                                                      QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(OrdersModel::ItemsColumn,
                                                      QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(OrdersModel::ActionColumn,
                                                      QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setMinimumSectionSize(120);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &MainWindow::updateSelection);

    tableLayout->addWidget(m_table);
    root->addWidget(tableFrame, 1);

    // Action panel ---------------------------------------------------------
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("actionPanel"));
    auto *panelLayout = new QGridLayout(panel);
    panelLayout->setContentsMargins(20, 16, 20, 16);
    panelLayout->setHorizontalSpacing(12);
    panelLayout->setVerticalSpacing(10);

    m_selectionLabel = makeLabel(QStringLiteral("Заказ не выбран"), QStringLiteral("selection"));
    m_simulateFailure = new QCheckBox(QStringLiteral("Имитировать потерю ответа"));
    m_simulateFailure->setToolTip(
        QStringLiteral("Добавляет заголовок X-Test-Fail: drop-response. Сервер фиксирует "
                       "выдачу и обрывает ответ, чтобы проверить сценарий «Результат неизвестен»."));

    m_actionStatus = makeLabel(QStringLiteral("—"), QStringLiteral("actionStatus"));

    m_reconcileButton = new QPushButton(QStringLiteral("Сверить с сервером"));
    m_reconcileButton->setObjectName(QStringLiteral("secondaryButton"));
    connect(m_reconcileButton, &QPushButton::clicked, this, [this]() {
        const int row = selectedRow();
        if (row >= 0) {
            m_model->reconcileOrder(row);
        }
    });

    m_releaseButton = new QPushButton(QStringLiteral("Выдать заказ"));
    m_releaseButton->setObjectName(QStringLiteral("primaryButton"));
    m_releaseButton->setDefault(true);
    connect(m_releaseButton, &QPushButton::clicked, this, [this]() {
        const int row = selectedRow();
        if (row >= 0) {
            m_model->releaseOrder(row, m_simulateFailure->isChecked());
        }
    });

    panelLayout->addWidget(m_selectionLabel, 0, 0, 1, 2);
    panelLayout->addWidget(m_simulateFailure, 0, 2, 1, 2, Qt::AlignRight);
    panelLayout->addWidget(m_actionStatus, 1, 0, 1, 2);
    panelLayout->addWidget(m_reconcileButton, 1, 2);
    panelLayout->addWidget(m_releaseButton, 1, 3);

    root->addWidget(panel);

    auto *footer = makeLabel(
        QStringLiteral("Ответ привязан к модели заказов: если закрыть окно во время запроса, "
                       "результат сохранится и будет виден при следующем открытии."),
        QStringLiteral("footer"));
    root->addWidget(footer);

    setStyleSheet(QStringLiteral(R"(
        QWidget#central { background: #f4f6f1; }
        QLabel#title { font-size: 28px; font-weight: 700; color: #1f2d23; }
        QLabel#subtitle { color: #5f6d61; font-size: 14px; }
        QLabel#api { color: #768276; font-size: 12px; }
        QLabel#banner {
            padding: 12px 16px;
            border: 1px solid #c6dcec;
            border-radius: 8px;
            background: #eef6fb;
            color: #174a6b;
        }
        QLabel#selection { font-size: 17px; font-weight: 600; color: #233326; }
        QLabel#actionStatus { font-size: 15px; font-weight: 600; }
        QLabel#footer { color: #778378; font-size: 12px; }
        QFrame#card, QFrame#actionPanel {
            background: #ffffff;
            border: 1px solid #dde4d9;
            border-radius: 10px;
        }
        QTableView {
            background: #ffffff;
            border: none;
            selection-background-color: #e7f0e5;
            selection-color: #1f2d23;
            font-size: 14px;
        }
        QTableView::item { padding: 8px 12px; }
        QHeaderView::section {
            padding: 9px 12px;
            border: none;
            border-bottom: 1px solid #e2e8de;
            background: #f7f9f4;
            color: #657166;
            font-size: 11px;
            font-weight: 700;
        }
        QPushButton {
            min-height: 38px;
            padding: 8px 18px;
            border-radius: 8px;
            font-weight: 600;
        }
        QPushButton#primaryButton {
            border: 1px solid #3f7a55;
            background: #3f7a55;
            color: #ffffff;
        }
        QPushButton#primaryButton:hover:not(:disabled) { background: #336646; }
        QPushButton#secondaryButton {
            border: 1px solid #cfd8cb;
            background: #ffffff;
            color: #2f3c32;
        }
        QPushButton#secondaryButton:hover:not(:disabled) { background: #f3f6f0; }
        QPushButton#primaryButton:disabled, QPushButton#secondaryButton:disabled {
            color: #9aa39a;
            background: #f2f4ef;
            border-color: #e1e6dd;
        }
        QCheckBox { color: #4c5a4e; spacing: 8px; }
        QCheckBox:disabled { color: #9aa39a; }
    )"));
}

void MainWindow::updateSelection()
{
    const int row = selectedRow();
    if (row < 0) {
        m_selectionLabel->setText(QStringLiteral("Заказ не выбран"));
        m_actionStatus->setText(QStringLiteral("Выберите заказ в списке."));
        m_actionStatus->setStyleSheet(QStringLiteral("color: #778378;"));
        m_releaseButton->setEnabled(false);
        m_reconcileButton->setEnabled(false);
        m_simulateFailure->setEnabled(false);
        return;
    }

    const Order order = m_model->orderAt(row);
    m_selectionLabel->setText(
        QStringLiteral("%1 — %2").arg(order.externalId, pos::statusLabel(order.status)));

    switch (order.actionState) {
    case ActionState::Releasing:
        m_actionStatus->setText(QStringLiteral("Ожидание подтверждения…"));
        m_actionStatus->setStyleSheet(QStringLiteral("color: #1d5f91;"));
        break;
    case ActionState::Reconciling:
        m_actionStatus->setText(QStringLiteral("Сверяем с сервером…"));
        m_actionStatus->setStyleSheet(QStringLiteral("color: #1d5f91;"));
        break;
    case ActionState::Unknown:
        m_actionStatus->setText(
            order.actionMessage.isEmpty()
                ? QStringLiteral("Результат неизвестен")
                : order.actionMessage);
        m_actionStatus->setStyleSheet(QStringLiteral("color: #a1440f;"));
        break;
    case ActionState::Idle:
        if (!order.actionMessage.isEmpty()) {
            m_actionStatus->setText(order.actionMessage);
            m_actionStatus->setStyleSheet(
                order.status == QStringLiteral("RELEASED")
                    ? QStringLiteral("color: #2f6b46;")
                    : QStringLiteral("color: #5b665c;"));
        } else if (order.status == QStringLiteral("RELEASED")) {
            m_actionStatus->setText(QStringLiteral("Выдан"));
            m_actionStatus->setStyleSheet(QStringLiteral("color: #2f6b46;"));
        } else {
            m_actionStatus->setText(QStringLiteral("Готово к выдаче"));
            m_actionStatus->setStyleSheet(QStringLiteral("color: #5b665c;"));
        }
        break;
    }

    const bool idle = order.actionState == ActionState::Idle;
    const bool canRelease = order.status == QStringLiteral("NEW") && idle;
    m_releaseButton->setEnabled(canRelease);
    m_reconcileButton->setEnabled(order.actionState == ActionState::Unknown);
    m_simulateFailure->setEnabled(canRelease);
}

void MainWindow::showMessage(const QString &text, bool error)
{
    m_banner->setText(text);
    m_banner->setStyleSheet(error
        ? QStringLiteral("padding: 12px 16px; border: 1px solid #ecc9c9; border-radius: 8px; "
                         "background: #fdf1f1; color: #7d2b2b;")
        : QStringLiteral("padding: 12px 16px; border: 1px solid #bfdcc9; border-radius: 8px; "
                         "background: #eef7f0; color: #255c3b;"));
    m_banner->show();
}

void MainWindow::ensureTray()
{
    if (m_tray != nullptr) {
        return;
    }

    const QIcon icon = windowIcon().isNull()
        ? style()->standardIcon(QStyle::SP_ComputerIcon)
        : windowIcon();
    m_tray = new QSystemTrayIcon(icon, this);
    m_tray->setToolTip(QStringLiteral("flower-checkout — касса"));

    auto *menu = new QMenu(this);
    QAction *openAction = menu->addAction(QStringLiteral("Открыть кассу"));
    connect(openAction, &QAction::triggered, this, &MainWindow::restoreFromTray);
    menu->addSeparator();
    QAction *quitAction = menu->addAction(QStringLiteral("Выход"));
    connect(quitAction, &QAction::triggered, this, [this]() {
        m_quitRequested = true;
        if (m_tray != nullptr) {
            m_tray->hide();
        }
        QCoreApplication::quit();
    });
    m_tray->setContextMenu(menu);

    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                    restoreFromTray();
                }
            });
}

void MainWindow::restoreFromTray()
{
    if (m_tray != nullptr) {
        m_tray->hide();
    }
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::scheduleRowResize()
{
    QTimer::singleShot(0, m_table, &QTableView::resizeRowsToContents);
}

int MainWindow::selectedRow() const
{
    if (m_table->selectionModel() == nullptr) {
        return -1;
    }

    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) {
        return rows.first().row();
    }

    const QModelIndex current = m_table->currentIndex();
    return current.isValid() ? current.row() : -1;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_quitRequested) {
        event->accept();
        return;
    }

    if (m_model->hasPendingRequests()) {
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            showMessage(QStringLiteral("Запрос ещё выполняется: окно закроется после получения "
                                       "ответа. Дождитесь результата."),
                        true);
            event->ignore();
            return;
        }

        ensureTray();
        m_tray->show();
        m_tray->showMessage(
            QStringLiteral("flower-checkout — касса"),
            QStringLiteral("Запрос ещё выполняется. Ответ сохранится в модели; "
                           "откройте кассу из значка, чтобы увидеть результат."),
            QSystemTrayIcon::Information, 4000);
        hide();
        event->ignore();
        return;
    }

    event->accept();
    QCoreApplication::quit();
}
