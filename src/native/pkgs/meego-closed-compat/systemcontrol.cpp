#include "cellular.h"
#include <CellularQt/systemcontrol.h>

namespace Cellular
{

static const char *const activities[] = { "Idle", "Signaling", "Call", "Data", 0 };
static const char *const serviceStates[] = { "Normal", "EmergencyOnly", "NoCoverage", 0 };

class SystemControlPrivate : public QObject
{
    Q_OBJECT

public:
    SystemControlPrivate(SystemControl *q);

    SystemControl *q;
    BusIface modem, net;
    bool power;
    int status, activity;

    void setPower(bool on)
    {
        power = on;
        emit q->powerChanged(on);
    }
    void setStatus(int value)
    {
        if (value != status) {
            status = value;
            emit q->statusChanged(value);
        }
    }

public slots:
    void propertiesChanged(const QVariantMap &map);
    void activityChanged(const QString &name)
    {
        activity = indexOf(activities, name);
        emit q->activityChanged(activity);
    }
    void powerRequested(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        if (call->isError()) {
            qWarning() << "cellular-qt: modem power:" << call->error().message();
            emit q->powerChanged(power);
        }
    }
};

SystemControlPrivate::SystemControlPrivate(SystemControl *q)
    : QObject(q), q(q),
      modem("com.nokia.SSC.Modem", "/com/nokia/ssc/modem", "com.nokia.SSC.Modem", this),
      net("com.nokia.csd.CSNet", "/com/nokia/csd/csnet", "com.nokia.csd.CSNet", this)
{
    qRegisterMetaType<SystemControl::Status>("SystemControl::Status");
    modem.onSignal("PropertiesChanged", this, SLOT(propertiesChanged(QVariantMap)));
    net.onSignal("ActivityChanged", this, SLOT(activityChanged(QString)));
    QDBusReply<QVariantMap> reply = modem.get("GetProperties");
    QVariantMap all = reply.value();
    QString state = all["ModemState"].toString();
    power = all["RequestedMode"].toString() == "Active" || state == "Normal";
    status = state == "Service" ? SystemControl::ModemFailure : indexOf(serviceStates, all["ServiceState"].toString());
    activity = indexOf(activities, net.properties()["Activity"].toString());
}

void SystemControlPrivate::propertiesChanged(const QVariantMap &map)
{
    QString state = map["ModemState"].toString(), service = map["ServiceState"].toString(),
            requested = map["RequestedMode"].toString();
    if (state == "Service")
        setStatus(SystemControl::ModemFailure);
    else if (!service.isEmpty())
        setStatus(indexOf(serviceStates, service));
    if (requested == "Deferred" || requested == "Inactive" || state == "Inactive" || state == "Tablet")
        setPower(false);
    else if (requested == "Active" || state == "Normal")
        setPower(true);
}

SystemControl::SystemControl(QObject *parent) : QObject(parent), d(new SystemControlPrivate(this))
{
}

SystemControl::~SystemControl()
{
}

bool SystemControl::power() const
{
    return d->power;
}

SystemControl::Status SystemControl::status() const
{
    return Status(d->status);
}

SystemControl::Activity SystemControl::activity() const
{
    return Activity(d->activity);
}

void SystemControl::setPower(bool value)
{
    if (value == d->power)
        emit powerChanged(value);
    else
        d->modem.ask("RequestRadio", QVariantList() << value << true, d, SLOT(powerRequested(QDBusPendingCallWatcher*)));
}

bool SystemControl::isValid() const
{
    return d->modem.isValid();
}

}

#include "systemcontrol.moc"
