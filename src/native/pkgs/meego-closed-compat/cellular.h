// Shared by the classes of libcellular-qt.
#ifndef CELLULAR_H
#define CELLULAR_H

#include <QtDBus>

// Signals are public here (as in Qt 5), so that the private classes can emit them.
#undef signals
#undef Q_SIGNALS
#define signals public
#define Q_SIGNALS public

namespace Cellular
{

// One interface of csd on the system bus.
class BusIface : public QDBusAbstractInterface
{
public:
    BusIface(const char *service, const char *path, const char *iface, QObject *parent);

    void onSignal(const char *name, QObject *receiver, const char *slot);
    // Blocks for at most 250 ms, like Nokia's library.
    QDBusMessage get(const char *method, const QVariantList &args = QVariantList());
    QVariantMap properties(const char *of = 0);
    // The slot takes a QDBusPendingCallWatcher, whose object name is the tag or the method.
    void ask(const char *method, const QVariantList &args, QObject *receiver, const char *slot, const char *tag = 0);
    void setProperty(const char *name, const QVariant &value, QObject *receiver, const char *slot);

private:
    void send(const QDBusMessage &message, const char *tag, QObject *receiver, const char *slot);
};

// Index of the name in a list that ends with 0, or -1. The enums of the API have the same order.
int indexOf(const char *const *names, const QString &name);

}

#endif
