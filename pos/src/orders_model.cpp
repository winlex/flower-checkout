#include "orders_model.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>

namespace pos {

namespace {
QString stateText(const Order &order)
{
    if (!order.actionMessage.isEmpty()) {
        return order.actionMessage;
    }

    switch (order.actionState) {
    case ActionState::Releasing:
        return QStringLiteral("Ожидание подтверждения…");
    case ActionState::Reconciling:
        return QStringLiteral("Сверяем с сервером…");
    case ActionState::Unknown:
        return QStringLiteral("Результат неизвестен");
    case ActionState::Idle:
        break;
    }

    return statusLabel(order.status);
}

QColor stateColor(const Order &order)
{
    switch (order.actionState) {
    case ActionState::Releasing:
    case ActionState::Reconciling:
        return QColor(QStringLiteral("#1d5f91"));
    case ActionState::Unknown:
        return QColor(QStringLiteral("#a1440f"));
    case ActionState::Idle:
        break;
    }

    return order.status == QStringLiteral("RELEASED")
        ? QColor(QStringLiteral("#2f6b46"))
        : QColor(QStringLiteral("#5b665c"));
}

QString describeFailure(const ApiResult &result)
{
    if (!result.errorString.isEmpty()) {
        return result.errorString;
    }
    if (result.httpStatus > 0) {
        return QStringLiteral("HTTP %1").arg(result.httpStatus);
    }
    return QStringLiteral("нет ответа от сервера");
}
} // namespace

OrdersModel::OrdersModel(const QUrl &apiBase, QObject *parent)
    : QAbstractTableModel(parent)
    , m_api(apiBase, this)
{
    connect(&m_api, &ApiClient::ordersLoaded, this, &OrdersModel::handleOrdersLoaded);
    connect(&m_api, &ApiClient::releaseFinished, this, &OrdersModel::handleReleaseFinished);
    connect(&m_api, &ApiClient::orderFetched, this, &OrdersModel::handleOrderFetched);
}

int OrdersModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_orders.size();
}

int OrdersModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant OrdersModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_orders.size()) {
        return {};
    }

    const Order &order = m_orders.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ExternalIdColumn:
            return order.externalId;
        case StatusColumn:
            return statusLabel(order.status);
        case ItemsColumn:
            return itemsSummary(order.items);
        case ActionColumn:
            return stateText(order);
        default:
            return {};
        }

    case Qt::ToolTipRole:
        if (index.column() == ItemsColumn) {
            return itemsSummary(order.items);
        }
        if (index.column() == ActionColumn && order.actionState == ActionState::Unknown) {
            return QStringLiteral("Ответ сервера был потерян. Нажмите «Сверить с сервером», "
                                  "чтобы получить фактический статус.");
        }
        return {};

    case Qt::ForegroundRole:
        if (index.column() == ActionColumn) {
            return QBrush(stateColor(order));
        }
        if (index.column() == StatusColumn) {
            return QBrush(order.status == QStringLiteral("RELEASED")
                              ? QColor(QStringLiteral("#2f6b46"))
                              : QColor(QStringLiteral("#1d5f91")));
        }
        return {};

    case Qt::FontRole:
        if (index.column() == ActionColumn && order.actionState == ActionState::Unknown) {
            QFont font;
            font.setBold(true);
            return font;
        }
        return {};

    default:
        return {};
    }
}

QVariant OrdersModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    switch (section) {
    case ExternalIdColumn:
        return QStringLiteral("Внешний ID");
    case StatusColumn:
        return QStringLiteral("Статус");
    case ItemsColumn:
        return QStringLiteral("Позиции");
    case ActionColumn:
        return QStringLiteral("Состояние");
    default:
        return {};
    }
}

Order OrdersModel::orderAt(int row) const
{
    if (row < 0 || row >= m_orders.size()) {
        return {};
    }
    return m_orders.at(row);
}

int OrdersModel::rowOf(const QString &externalId) const
{
    for (int row = 0; row < m_orders.size(); ++row) {
        if (m_orders.at(row).externalId == externalId) {
            return row;
        }
    }
    return -1;
}

bool OrdersModel::hasPendingRequests() const
{
    if (m_loading) {
        return true;
    }

    for (const Order &order : m_orders) {
        if (order.actionState == ActionState::Releasing
            || order.actionState == ActionState::Reconciling) {
            return true;
        }
    }

    return false;
}

bool OrdersModel::isLoading() const
{
    return m_loading;
}

QUrl OrdersModel::apiBaseUrl() const
{
    return m_api.baseUrl();
}

void OrdersModel::refresh()
{
    if (m_loading) {
        return;
    }

    m_loading = true;
    emit loadingChanged(true);
    emit pendingChanged();
    m_api.listOrders();
}

void OrdersModel::releaseOrder(int row, bool simulateDroppedResponse)
{
    if (row < 0 || row >= m_orders.size()) {
        return;
    }

    Order &order = m_orders[row];
    if (order.status == QStringLiteral("RELEASED")
        || order.actionState == ActionState::Releasing
        || order.actionState == ActionState::Reconciling) {
        return;
    }

    order.actionState = ActionState::Releasing;
    order.actionMessage = QStringLiteral("Ожидание подтверждения…");
    emitRowChanged(row);
    emit pendingChanged();

    m_api.releaseOrder(order.externalId, simulateDroppedResponse);
}

void OrdersModel::reconcileOrder(int row)
{
    if (row < 0 || row >= m_orders.size()) {
        return;
    }

    Order &order = m_orders[row];
    if (order.actionState == ActionState::Releasing
        || order.actionState == ActionState::Reconciling) {
        return;
    }

    order.actionState = ActionState::Reconciling;
    order.actionMessage = QStringLiteral("Сверяем с сервером…");
    emitRowChanged(row);
    emit pendingChanged();

    m_api.fetchOrder(order.externalId);
}

void OrdersModel::handleOrdersLoaded(const QJsonArray &orders, const ApiResult &result)
{
    m_loading = false;
    emit loadingChanged(false);

    if (!result.ok()) {
        emit message(QStringLiteral("Не удалось загрузить заказы: %1").arg(describeFailure(result)),
                     true);
        emit pendingChanged();
        emit stateChanged();
        return;
    }

    QHash<QString, Order> previous;
    for (const Order &order : m_orders) {
        previous.insert(order.externalId, order);
    }

    QList<Order> merged;
    merged.reserve(orders.size());

    for (const QJsonValue &value : orders) {
        Order incoming = orderFromJson(value.toObject());

        const auto it = previous.constFind(incoming.externalId);
        if (it != previous.constEnd()) {
            const Order &old = it.value();

            if (old.actionState == ActionState::Releasing
                || old.actionState == ActionState::Reconciling) {
                // A list refresh must not hide a request that is still in flight.
                incoming.actionState = old.actionState;
                incoming.actionMessage = old.actionMessage;
            } else if (old.actionState == ActionState::Unknown) {
                // A successful list read is also a reconciliation: the server
                // is authoritative for the status.
                incoming.actionState = ActionState::Idle;
                incoming.actionMessage = incoming.status == QStringLiteral("RELEASED")
                    ? QStringLiteral("Сверено: выдан")
                    : QStringLiteral("Сверено: не выдан");
            }
        }

        merged.append(incoming);
    }

    beginResetModel();
    m_orders = merged;
    endResetModel();

    emit pendingChanged();
    emit stateChanged();
}

void OrdersModel::handleReleaseFinished(const QString &externalId, bool simulated,
                                        const QJsonObject &orderObject,
                                        const ApiResult &result)
{
    const int row = rowOf(externalId);
    if (row < 0) {
        emit pendingChanged();
        return;
    }

    Order &order = m_orders[row];

    // A 2xx is not enough: only a complete release payload proves that the
    // client actually received the server's confirmation. This guards against
    // proxies that turn a truncated upstream body into an empty 200 response.
    const bool validRelease = result.ok()
        && result.body.value(QStringLiteral("result")).toString() == QStringLiteral("released")
        && !orderObject.isEmpty()
        && orderObject.value(QStringLiteral("externalId")).toString() == externalId
        && orderObject.value(QStringLiteral("status")).toString() == QStringLiteral("RELEASED");

    if (validRelease) {
        const Order updated = orderFromJson(orderObject);
        order.status = updated.status;
        order.items = updated.items;
        order.updatedAt = updated.updatedAt;

        const bool alreadyReleased = result.body.value(QStringLiteral("alreadyReleased")).toBool();
        order.actionState = ActionState::Idle;
        order.actionMessage = alreadyReleased ? QStringLiteral("Уже был выдан")
                                              : QStringLiteral("Выдан");
        emitRowChanged(row);
        emit message(alreadyReleased
                         ? QStringLiteral("Заказ %1 уже был выдан ранее.").arg(externalId)
                         : QStringLiteral("Заказ %1 выдан.").arg(externalId),
                     false);
    } else if (isAmbiguous(result) || result.ok()) {
        order.actionState = ActionState::Unknown;
        order.actionMessage = QStringLiteral("Результат неизвестен — сверьте с сервером");
        emitRowChanged(row);
        emit message(simulated
                         ? QStringLiteral("Ответ потерян (имитация). Заказ мог быть выдан — "
                                          "нажмите «Сверить с сервером».")
                         : QStringLiteral("Ответ сервера не распознан: результат выдачи "
                                          "неизвестен — нажмите «Сверить с сервером»."),
                     true);
    } else {
        order.actionState = ActionState::Idle;
        order.actionMessage = QStringLiteral("Ошибка: %1").arg(describeFailure(result));
        emitRowChanged(row);
        emit message(QStringLiteral("Не удалось выдать заказ %1: %2")
                         .arg(externalId, describeFailure(result)),
                     true);
    }

    emit pendingChanged();
}

void OrdersModel::handleOrderFetched(const QString &externalId, const QJsonObject &orderObject,
                                     const ApiResult &result)
{
    const int row = rowOf(externalId);
    if (row < 0) {
        emit pendingChanged();
        return;
    }

    Order &order = m_orders[row];

    if (result.ok() && !orderObject.isEmpty()) {
        const Order updated = orderFromJson(orderObject);
        order.status = updated.status;
        order.items = updated.items;
        order.updatedAt = updated.updatedAt;
        order.actionState = ActionState::Idle;
        order.actionMessage = updated.status == QStringLiteral("RELEASED")
            ? QStringLiteral("Сверено: выдан")
            : QStringLiteral("Сверено: не выдан");

        emitRowChanged(row);
        emit message(updated.status == QStringLiteral("RELEASED")
                         ? QStringLiteral("Сверка с сервером: заказ %1 выдан.").arg(externalId)
                         : QStringLiteral("Сверка с сервером: заказ %1 ещё не выдан.").arg(externalId),
                     false);
    } else {
        order.actionState = ActionState::Unknown;
        order.actionMessage = QStringLiteral("Сверка не удалась — результат неизвестен");
        emitRowChanged(row);
        emit message(QStringLiteral("Не удалось сверить заказ %1: %2")
                         .arg(externalId, describeFailure(result)),
                     true);
    }

    emit pendingChanged();
}

void OrdersModel::emitRowChanged(int row)
{
    if (row < 0 || row >= m_orders.size()) {
        return;
    }

    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    emit stateChanged();
}

bool OrdersModel::isAmbiguous(const ApiResult &result)
{
    return result.transportFailure || result.httpStatus <= 0 || result.httpStatus >= 500;
}

Order OrdersModel::orderFromJson(const QJsonObject &object)
{
    Order order;
    order.id = static_cast<qint64>(object.value(QStringLiteral("id")).toDouble());
    order.externalId = object.value(QStringLiteral("externalId")).toString();
    order.status = object.value(QStringLiteral("status")).toString();
    order.createdAt = object.value(QStringLiteral("createdAt")).toString();
    order.updatedAt = object.value(QStringLiteral("updatedAt")).toString();

    const QJsonArray items = object.value(QStringLiteral("items")).toArray();
    order.items.reserve(items.size());
    for (const QJsonValue &value : items) {
        const QJsonObject itemObject = value.toObject();
        OrderItem item;
        item.sku = itemObject.value(QStringLiteral("sku")).toString();
        item.name = itemObject.value(QStringLiteral("name")).toString();
        item.qty = itemObject.value(QStringLiteral("qty")).toInt(1);
        order.items.append(item);
    }

    return order;
}

} // namespace pos
