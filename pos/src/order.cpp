#include "order.h"

#include <QStringList>

namespace pos {

QString statusLabel(const QString &status)
{
    if (status == QStringLiteral("NEW")) {
        return QStringLiteral("Новый");
    }
    if (status == QStringLiteral("RELEASED")) {
        return QStringLiteral("Выдан");
    }
    return status;
}

QString itemsSummary(const QList<OrderItem> &items)
{
    QStringList lines;
    lines.reserve(items.size());

    for (const OrderItem &item : items) {
        const QString name = item.name.isEmpty() ? QStringLiteral("Позиция без названия") : item.name;
        QString line = QStringLiteral("%1 × %2").arg(item.qty).arg(name);
        if (!item.sku.isEmpty()) {
            line += QStringLiteral(" (%1)").arg(item.sku);
        }
        lines << line;
    }

    return lines.isEmpty() ? QStringLiteral("Нет позиций") : lines.join(QLatin1Char('\n'));
}

} // namespace pos
