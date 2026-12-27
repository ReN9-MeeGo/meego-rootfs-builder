#include "cellular.h"
#include <CellularQt/calltimers.h>

namespace Cellular
{

class CallTimersPrivate : public QObject
{
    Q_OBJECT

public:
    CallTimersPrivate(CallTimers *q)
        : QObject(q), q(q), call("com.nokia.csd.Call", "/com/nokia/csd/call", "com.nokia.csd.Call", this)
    {
        qRegisterMetaType<CallTimers::CallTimersInfo>("CallTimers::CallTimersInfo");
        call.onSignal("CallTimers", this, SLOT(changed(uint,uint,uint,uint)));
    }

    CallTimers *q;
    BusIface call;

public slots:
    void changed(uint last, uint dialled, uint received, uint total)
    {
        CallTimers::CallTimersInfo info = { last, dialled, received, total };
        emit q->timersUpdated(info);
    }
};

CallTimers::CallTimers(QObject *parent) : QObject(parent), d(new CallTimersPrivate(this))
{
}

CallTimers::~CallTimers()
{
}

CallTimers::CallTimersInfo CallTimers::timers() const
{
    CallTimersInfo info = { 0, 0, 0, 0 };
    QDBusMessage reply = d->call.get("GetCallTimers");
    if (reply.signature() == "uuuu") {
        QVariantList values = reply.arguments();
        info.last = values[0].toUInt();
        info.dialled = values[1].toUInt();
        info.received = values[2].toUInt();
        info.total = values[3].toUInt();
    }
    return info;
}

void CallTimers::clearTimers() const
{
    d->call.get("ClearCallTimers");
}

uint CallTimers::callUpdateTime() const
{
    QDBusReply<uint> reply = d->call.get("GetCallUpdateTime");
    return reply.value();
}

void CallTimers::setCallUpdateTime(uint seconds) const
{
    d->call.get("SetCallUpdateTime", QVariantList() << seconds);
}

bool CallTimers::isValid() const
{
    return d->call.isValid();
}

}

Q_DECLARE_METATYPE(Cellular::CallTimers::CallTimersInfo)

#include "calltimers.moc"
