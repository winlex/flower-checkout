#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMetaType>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QUrl>

#include <functional>

class QNetworkReply;

namespace pos {

/**
 * Result of one HTTP call.
 *
 * `transportFailure` means the client never received a complete HTTP response
 * (refused connection, timeout, connection closed mid-body). A 5xx response is
 * a complete response but still ambiguous for the release operation; callers
 * decide how to treat it.
 */
struct ApiResult
{
    bool transportFailure = false;
    int httpStatus = 0;
    QJsonObject body;
    QString errorString;

    bool ok() const
    {
        return !transportFailure && httpStatus >= 200 && httpStatus < 300;
    }
};

/**
 * Asynchronous HTTP client for the checkout API.
 *
 * Every call returns immediately. Replies are connected with this client as the
 * context object, so the result lives in the model layer and is not tied to the
 * lifetime of the main window.
 */
class ApiClient : public QObject
{
    Q_OBJECT

public:
    explicit ApiClient(const QUrl &baseUrl, QObject *parent = nullptr);

    QUrl baseUrl() const;
    void setBaseUrl(const QUrl &baseUrl);

    void listOrders();
    void fetchOrder(const QString &externalId);
    void releaseOrder(const QString &externalId, bool simulateDroppedResponse);

signals:
    void ordersLoaded(const QJsonArray &orders, const pos::ApiResult &result);
    void orderFetched(const QString &externalId, const QJsonObject &order, const pos::ApiResult &result);
    void releaseFinished(const QString &externalId, bool simulated, const QJsonObject &order,
                         const pos::ApiResult &result);

private:
    using Handler = std::function<void(const ApiResult &)>;

    void sendGet(const QString &path, Handler handler);
    void attachReply(QNetworkReply *reply, Handler handler);
    static ApiResult parseReply(QNetworkReply *reply);
    QNetworkRequest makeRequest(const QString &path) const;
    QUrl endpoint(const QString &path) const;

    QUrl m_baseUrl;
    QNetworkAccessManager m_manager;
};

} // namespace pos

Q_DECLARE_METATYPE(pos::ApiResult)
