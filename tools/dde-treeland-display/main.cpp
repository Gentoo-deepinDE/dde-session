// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "treelanddisplaybridge.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QGuiApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("dde-treeland-display"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("deepin.org"));

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical() << "dde-treeland-display: cannot connect to session bus:"
                    << bus.lastError().message();
        return 1;
    }

    TreelandDisplayBridge bridge;
    const auto options = QDBusConnection::ExportAllSlots |
                         QDBusConnection::ExportAllProperties |
                         QDBusConnection::ExportAllSignals;
    if (!bus.registerObject(QStringLiteral("/org/deepin/dde/Display1"), &bridge, options)) {
        qCritical() << "dde-treeland-display: failed to register Display1 object:"
                    << bus.lastError().message();
        return 1;
    }
    if (!bus.registerService(QStringLiteral("org.deepin.dde.Display1"))) {
        qWarning() << "dde-treeland-display: org.deepin.dde.Display1 is already owned:"
                   << bus.lastError().message();
        return 0;
    }

    qInfo() << "dde-treeland-display: exported org.deepin.dde.Display1 on session bus";
    return app.exec();
}
