#include "orders_model.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <QUuid>

using pos::ActionState;

namespace {

QString uniqueExternalId(const QString &prefix)
{
    return prefix + QLatin1Char('-')
        + QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QString orderPayload(const QString &externalId)
{
    const QJsonObject order{
        {QStringLiteral("id"), externalId},
        {QStringLiteral("status"), QStringLiteral("NEW")},
        {QStringLiteral("items"),
         QJsonArray{
             QJsonObject{
                 {QStringLiteral("sku"), QStringLiteral("SKU-QT")},
                 {QStringLiteral("name"), QStringLiteral("Qt test item")},
                 {QStringLiteral("qty"), 1},
             },
         }},
    };

    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("orders"), QJsonArray{order}},
    }).toJson(QJsonDocument::Compact));
}

} // namespace

class OrdersModelTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testSuccessfulRelease();
    void testDroppedResponseThenReconcile();

private:
    int importOrder(const QString &externalId);
    QUrl m_baseUrl;
    QNetworkAccessManager m_manager;
};

void OrdersModelTest::initTestCase()
{
    m_baseUrl = QUrl(qEnvironmentVariable("FLOWER_API_BASE",
                                         QStringLiteral("http://127.0.0.1:8080")));

    QNetworkRequest request(m_baseUrl.resolved(QUrl(QStringLiteral("/api/orders"))));
    request.setRawHeader("Accept", "application/json");

    QNetworkReply *reply = m_manager.get(request);
    QSignalSpy finished(reply, &QNetworkReply::finished);
    if (!finished.wait(3000)) {
        QSKIP("The live API is not reachable; start the server or Docker stack first.");
    }

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();
    if (status != 200) {
        QSKIP("The live API did not answer GET /api/orders with 200.");
    }
}

int OrdersModelTest::importOrder(const QString &externalId)
{
    QNetworkRequest request(m_baseUrl.resolved(QUrl(QStringLiteral("/api/import"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Accept", "application/json");

    QNetworkReply *reply = m_manager.post(request, orderPayload(externalId).toUtf8());
    QSignalSpy finished(reply, &QNetworkReply::finished);
    if (!finished.wait(5000)) {
        reply->deleteLater();
        return 0;
    }

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();
    return status;
}

void OrdersModelTest::testSuccessfulRelease()
{
    const QString externalId = uniqueExternalId(QStringLiteral("MP-QT-OK"));
    QCOMPARE(importOrder(externalId), 201);

    pos::OrdersModel model(m_baseUrl);
    model.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!model.isLoading(), 5000);

    const int row = model.rowOf(externalId);
    QVERIFY2(row >= 0, "The imported order must be loaded from GET /api/orders");
    QCOMPARE(model.orderAt(row).status, QStringLiteral("NEW"));

    model.releaseOrder(row, false);

    QTRY_VERIFY_WITH_TIMEOUT(model.orderAt(row).status == QStringLiteral("RELEASED"), 8000);
    QCOMPARE(model.orderAt(row).actionState, ActionState::Idle);
    QCOMPARE(model.orderAt(row).actionMessage, QStringLiteral("Выдан"));
}

void OrdersModelTest::testDroppedResponseThenReconcile()
{
    const QString externalId = uniqueExternalId(QStringLiteral("MP-QT-DROP"));
    QCOMPARE(importOrder(externalId), 201);

    pos::OrdersModel model(m_baseUrl);
    model.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!model.isLoading(), 5000);

    const int row = model.rowOf(externalId);
    QVERIFY(row >= 0);
    QCOMPARE(model.orderAt(row).status, QStringLiteral("NEW"));

    // The server commits the release and then truncates the response.
    model.releaseOrder(row, true);
    QTRY_VERIFY_WITH_TIMEOUT(model.orderAt(row).actionState == ActionState::Unknown, 8000);

    // Reconcile explicitly through GET /api/orders/{id}.
    model.reconcileOrder(row);
    QTRY_VERIFY_WITH_TIMEOUT(model.orderAt(row).actionState == ActionState::Idle, 8000);
    QCOMPARE(model.orderAt(row).status, QStringLiteral("RELEASED"));
    QCOMPARE(model.orderAt(row).actionMessage, QStringLiteral("Сверено: выдан"));

    // An application restart restores the same status from the server.
    pos::OrdersModel restarted(m_baseUrl);
    restarted.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(!restarted.isLoading(), 5000);
    const int restartedRow = restarted.rowOf(externalId);
    QVERIFY(restartedRow >= 0);
    QCOMPARE(restarted.orderAt(restartedRow).status, QStringLiteral("RELEASED"));
}

QTEST_GUILESS_MAIN(OrdersModelTest)

#include "tst_orders_model.moc"
