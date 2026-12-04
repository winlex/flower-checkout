#pragma once

#include <QList>
#include <QString>

namespace pos {

struct OrderItem
{
    QString sku;
    QString name;
    int qty = 1;
};

enum class ActionState
{
    Idle,
    Releasing,
    Reconciling,
    Unknown,
};

struct Order
{
    qint64 id = 0;
    QString externalId;
    QString status;
    QList<OrderItem> items;
    QString createdAt;
    QString updatedAt;

    // Local cash-desk state. It is intentionally kept on the model rather than
    // in the window, so closing the window does not lose an in-flight result.
    ActionState actionState = ActionState::Idle;
    QString actionMessage;
};

QString statusLabel(const QString &status);
QString itemsSummary(const QList<OrderItem> &items);

} // namespace pos
