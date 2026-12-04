#include "api_client.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace pos {

namespace {
constexpr int REQUEST_TIMEOUT_MS = 15'000;

QString errorFromBody(const QJsonObject &body)
{
    const QString message = body.value(QStringLiteral("error")).toString().trimmed();
    return message.isEmpty() ? QString() : message;
}
} // namespace

ApiClient::ApiClient(const QUrl &baseUrl, QObject *parent)
    : QObject(parent)
    , m_baseUrl(baseUrl)
{
    qRegisterMetaType<pos::ApiResult>("pos::ApiResult");
}

QUrl ApiClient::baseUrl() const
{
    return m_baseUrl;
}

void ApiClient::setBaseUrl(const QUrl &baseUrl)
{
    m_baseUrl = baseUrl;
}

QUrl ApiClient::endpoint(const QString &path) const
{
    return m_baseUrl.resolved(QUrl(path));
}

QNetworkRequest ApiClient::makeRequest(const QString &path) const
{
    QNetworkRequest request(endpoint(path));
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(REQUEST_TIMEOUT_MS);
    return request;
}

void ApiClient::listOrders()
{
    sendGet(QStringLiteral("/api/orders"), [this](const ApiResult &result) {
        QJsonArray orders;
        if (result.ok()) {
            orders = result.body.value(QStringLiteral("orders")).toArray();
        }
        emit ordersLoaded(orders, result);
    });
}

void ApiClient::fetchOrder(const QString &externalId)
{
    const QString path = QStringLiteral("/api/orders/")
        + QString::fromLatin1(QUrl::toPercentEncoding(externalId));

    sendGet(path, [this, externalId](const ApiResult &result) {
        const QJsonObject order = result.body.value(QStringLiteral("order")).toObject();
        emit orderFetched(externalId, order, result);
    });
}

void ApiClient::releaseOrder(const QString &externalId, bool simulateDroppedResponse)
{
    const QString path = QStringLiteral("/api/orders/")
        + QString::fromLatin1(QUrl::toPercentEncoding(externalId))
        + QStringLiteral("/release");

    QNetworkRequest request = makeRequest(path);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (simulateDroppedResponse) {
        request.setRawHeader("X-Test-Fail", "drop-response");
    }

    QNetworkReply *reply = m_manager.post(request, QByteArray());
    attachReply(reply, [this, externalId, simulateDroppedResponse](const ApiResult &result) {
        const QJsonObject order = result.body.value(QStringLiteral("order")).toObject();
        emit releaseFinished(externalId, simulateDroppedResponse, order, result);
    });
}

void ApiClient::sendGet(const QString &path, Handler handler)
{
    attachReply(m_manager.get(makeRequest(path)), std::move(handler));
}

void ApiClient::attachReply(QNetworkReply *reply, Handler handler)
{
    // `this` is the context object: the callback is delivered to the model's
    // client even if the window that started the request is already gone.
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, handler = std::move(handler)]() {
                const ApiResult result = parseReply(reply);
                reply->deleteLater();
                handler(result);
            });
}

ApiResult ApiClient::parseReply(QNetworkReply *reply)
{
    ApiResult result;
    result.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    const QByteArray raw = reply->readAll();
    const QJsonDocument document = QJsonDocument::fromJson(raw);
    if (document.isObject()) {
        result.body = document.object();
    }

    const QNetworkReply::NetworkError networkError = reply->error();
    const bool hasHttpResponse = result.httpStatus > 0;

    if (!hasHttpResponse) {
        result.transportFailure = true;
        result.errorString = reply->errorString();
    } else if (networkError != QNetworkReply::NoError
               && result.httpStatus >= 200 && result.httpStatus < 300) {
        // Headers arrived, but the body did not: this is the dropped-response
        // case (Content-Length is larger than the bytes actually delivered).
        result.transportFailure = true;
        result.errorString = reply->errorString();
    } else if (result.httpStatus >= 200 && result.httpStatus < 300
               && !document.isObject()) {
        // A proxy may normalize a truncated upstream response into a 200 with
        // an empty/incomplete body. Every successful API response is a JSON
        // object, so anything else must not be treated as a valid success.
        result.transportFailure = true;
        result.errorString = raw.isEmpty()
            ? QStringLiteral("Сервер вернул пустой ответ")
            : QStringLiteral("Ответ сервера не получен полностью");
    } else {
        const QString bodyError = errorFromBody(result.body);
        if (!bodyError.isEmpty()) {
            result.errorString = bodyError;
        } else if (networkError != QNetworkReply::NoError) {
            result.errorString = reply->errorString();
        } else if (result.httpStatus >= 400) {
            result.errorString = QStringLiteral("HTTP %1").arg(result.httpStatus);
        }
    }

    return result;
}

} // namespace pos
