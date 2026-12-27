// libSimlockQt: client of simlockd
#include <QtDBus>
#include <simlock.h>

Q_DECLARE_METATYPE(simlock::SIMLock::SIMLockStatus)
Q_DECLARE_METATYPE(simlock::SIMLock::SIMLockLevel)
Q_DECLARE_METATYPE(simlock::SIMLock::SIMLockError)

namespace simlock
{

class SIMLockPrivate : public QObject
{
    Q_OBJECT

public:
    SIMLockPrivate(SIMLock *q) : QObject(q)
    {
        connect(this, SIGNAL(status(SIMLock::SIMLockStatus,SIMLock::SIMLockError)),
                q, SIGNAL(simLockStatusComplete(SIMLock::SIMLockStatus,SIMLock::SIMLockError)));
        connect(this, SIGNAL(unlocked(SIMLock::SIMLockError)), q, SIGNAL(simLockUnlockComplete(SIMLock::SIMLockError)));
        connect(this, SIGNAL(attempts(SIMLock::SIMLockError,int,int)),
                q, SIGNAL(simLockAttemptsComplete(SIMLock::SIMLockError,int,int)));
    }

    // Nokia's library sends no interface, so a service must not ask for one.
    void ask(const char *method, const QVariantList &args)
    {
        QDBusMessage message = QDBusMessage::createMethodCall("com.nokia.simlock", "/request", "", QLatin1String(method));
        message.setArguments(args);
        QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
        watcher->setObjectName(QLatin1String(method));
        connect(watcher, SIGNAL(finished(QDBusPendingCallWatcher*)), this, SLOT(finished(QDBusPendingCallWatcher*)));
    }

signals:
    void status(SIMLock::SIMLockStatus status, SIMLock::SIMLockError error);
    void unlocked(SIMLock::SIMLockError error);
    void attempts(SIMLock::SIMLockError error, int actual, int max);

private slots:
    // As in Nokia's library a failed call gives 0: without simlockd the SIM counts as not locked.
    void finished(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        QVariantList values;
        if (call->isError())
            qWarning() << "libSimlockQt:" << call->objectName() << call->error().message();
        else
            values = call->reply().arguments();
        int first = values.value(0).toInt();
        if (call->objectName() == "getStatus")
            emit status(SIMLock::SIMLockStatus(first), SIMLock::NoError);
        else if (call->objectName() == "unlock")
            emit unlocked(SIMLock::SIMLockError(first));
        else
            emit attempts(SIMLock::NoError, first, values.value(1).toInt());
    }
};

SIMLock::SIMLock(QObject *parent) : QObject(parent), d(new SIMLockPrivate(this))
{
    qRegisterMetaType<SIMLockStatus>("SIMLock::SIMLockStatus");
    qRegisterMetaType<SIMLockLevel>("SIMLock::SIMLockLevel");
    qRegisterMetaType<SIMLockError>("SIMLock::SIMLockError");
}

SIMLock::~SIMLock()
{
}

bool SIMLock::isValid() const
{
    return true;
}

void SIMLock::simLockStatus()
{
    d->ask("getStatus", QVariantList() << int(LevelAll));
}

void SIMLock::simLockUnlock(SIMLock::SIMLockLevel level, const QString &code)
{
    d->ask("unlock", QVariantList() << int(level) << code);
}

void SIMLock::simLockAttempts()
{
    d->ask("getAttempts", QVariantList());
}

}

#include "simlockqt.moc"
