#pragma once

#include "api_client.h"
#include "order.h"

#include <QAbstractTableModel>
#include <QList>
#include <QUrl>

namespace pos {

/**
 * Source of truth for the cash-desk UI.
 *
 * The model owns the API client and all per-order action state, so it outlives
 * the main window. An in-flight release therefore still updates the model when
 * the window is closed; opening the window again shows the result.
 */
class OrdersModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column
    {
        ExternalIdColumn = 0,
        StatusColumn,
        ItemsColumn,
        ActionColumn,
        ColumnCount,
    };

    explicit OrdersModel(const QUrl &apiBase, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    Order orderAt(int row) const;
    int rowOf(const QString &externalId) const;
    bool hasPendingRequests() const;
    bool isLoading() const;
    QUrl apiBaseUrl() const;

public slots:
    void refresh();
    void releaseOrder(int row, bool simulateDroppedResponse);
    void reconcileOrder(int row);

signals:
    void message(const QString &text, bool error);
    void pendingChanged();
    void loadingChanged(bool loading);
    void stateChanged();

private:
    static Order orderFromJson(const QJsonObject &object);

    void handleOrdersLoaded(const QJsonArray &orders, const ApiResult &result);
    void handleReleaseFinished(const QString &externalId, bool simulated,
                               const QJsonObject &order, const ApiResult &result);
    void handleOrderFetched(const QString &externalId, const QJsonObject &order,
                            const ApiResult &result);
    void emitRowChanged(int row);
    static bool isAmbiguous(const ApiResult &result);

    ApiClient m_api;
    QList<Order> m_orders;
    bool m_loading = false;
};

} // namespace pos
