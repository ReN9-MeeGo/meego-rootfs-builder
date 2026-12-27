#include "cellular.h"

namespace Cellular
{

static const int blockTime = 250, waitTime = 120000;

BusIface::BusIface(const char *service, const char *path, const char *iface, QObject *parent)
    : QDBusAbstractInterface(QLatin1String(service), QLatin1String(path), iface, QDBusConnection::systemBus(), parent)
{
}

void BusIface::onSignal(const char *name, QObject *receiver, const char *slot)
{
    connection().connect(service(), path(), interface(), QLatin1String(name), receiver, slot);
}

QDBusMessage BusIface::get(const char *method, const QVariantList &args)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service(), path(), interface(), QLatin1String(method));
    message.setArguments(args);
    QDBusMessage reply = connection().call(message, QDBus::Block, blockTime);
    if (reply.type() != QDBusMessage::ReplyMessage)
        qWarning() << "cellular-qt:" << method << reply.errorName() << reply.errorMessage();
    return reply;
}

QVariantMap BusIface::properties(const char *of)
{
    QString name = of ? QString(QLatin1String(of)) : interface();
    QDBusMessage message = QDBusMessage::createMethodCall(service(), path(), "org.freedesktop.DBus.Properties", "GetAll");
    message << name;
    QDBusReply<QVariantMap> reply = connection().call(message, QDBus::Block, blockTime);
    if (!reply.isValid())
        qWarning() << "cellular-qt: properties of" << name << reply.error().message();
    return reply.value();
}

void BusIface::ask(const char *method, const QVariantList &args, QObject *receiver, const char *slot, const char *tag)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service(), path(), interface(), QLatin1String(method));
    message.setArguments(args);
    send(message, tag ? tag : method, receiver, slot);
}

void BusIface::setProperty(const char *name, const QVariant &value, QObject *receiver, const char *slot)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service(), path(), "org.freedesktop.DBus.Properties", "Set");
    message << interface() << QString(QLatin1String(name)) << QVariant::fromValue(QDBusVariant(value));
    send(message, name, receiver, slot);
}

void BusIface::send(const QDBusMessage &message, const char *tag, QObject *receiver, const char *slot)
{
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(connection().asyncCall(message, waitTime), receiver);
    watcher->setObjectName(QLatin1String(tag));
    QObject::connect(watcher, SIGNAL(finished(QDBusPendingCallWatcher*)), receiver, slot);
}

int indexOf(const char *const *names, const QString &name)
{
    for (int i = 0; names[i]; ++i)
        if (name == QLatin1String(names[i]))
            return i;
    return -1;
}

}
