#include "mainwindow.h"
#include "orders_model.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QUrl>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("flower-checkout-pos"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("flower-checkout"));

    // Closing the window during an in-flight request hides it instead of
    // quitting; the model keeps running and the tray icon brings it back.
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("flower-checkout — касса (Qt 6) для выдачи заказов."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QString defaultBase = qEnvironmentVariable(
        "FLOWER_API_BASE", QStringLiteral("http://127.0.0.1:8080"));
    QCommandLineOption apiOption(
        QStringList{QStringLiteral("a"), QStringLiteral("api-base")},
        QStringLiteral("Базовый URL API (по умолчанию %1).").arg(defaultBase),
        QStringLiteral("url"), defaultBase);
    parser.addOption(apiOption);
    parser.process(app);

    QUrl baseUrl(parser.value(apiOption).trimmed());
    if (!baseUrl.isValid() || baseUrl.scheme().isEmpty()) {
        baseUrl = QUrl(defaultBase);
    }

    pos::OrdersModel model(baseUrl);
    MainWindow window(&model);
    window.show();

    // First load also restores the actual server state after an application
    // restart; local pending/unknown state is never assumed to be the truth.
    model.refresh();

    return app.exec();
}
