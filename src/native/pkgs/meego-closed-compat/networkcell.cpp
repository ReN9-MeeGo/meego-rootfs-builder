#include "cellular.h"
#include <CellularQt/networkcell.h>

typedef QMap<QString, bool> BoolMap;
Q_DECLARE_METATYPE(BoolMap)

namespace Cellular
{

static const char *const types[] = { "GSM", "WCDMA", 0 };
// In the order of the bits of NetworkCell::Service
static const char *const services[] = { "HasCSServices", "HasGPRSServices", "SupportsGPRS", "SupportsEGPRS", "SupportsDTM",
                                        "SupportsHSDPA", "SupportsHSUPA", 0 };

class NetworkCellPrivate : public QObject
{
    Q_OBJECT

public:
    NetworkCellPrivate(NetworkCell *q);
    void setServices(const BoolMap &map);

    NetworkCell *q;
    BusIface cell;
    int type, id, lac;
    QString name;
    bool display;
    NetworkCell::Services flags;

public slots:
    void cellChanged(const QString &newType, int newId, int newLac, int)
    {
        type = indexOf(types, newType);
        id = newId;
        lac = newLac;
        emit q->cellChanged(id, lac, type);
    }
    void nameChanged(const QString &newName)
    {
        name = newName;
        emit q->cellNameChanged(name);
    }
    void servicesChanged(const QDBusMessage &message)
    {
        if (message.signature() != "a{sb}")
            return;
        setServices(qdbus_cast<BoolMap>(message.arguments().first()));
        emit q->servicesChanged(flags);
    }
    void displayChanged(bool on)
    {
        display = on;
        emit q->cellNameDisplayEnabledChanged(on);
    }
    void displaySet(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        if (call->isError()) {
            qWarning() << "cellular-qt: cell name display:" << call->error().message();
            emit q->cellNameDisplayEnabledChanged(display);
        }
    }
};

NetworkCellPrivate::NetworkCellPrivate(NetworkCell *q)
    : QObject(q), q(q), cell("com.nokia.csd.CSNet", "/com/nokia/csd/csnet", "com.nokia.csd.CSNet.NetworkCell", this)
{
    qRegisterMetaType<NetworkCell::Type>("NetworkCell::Type");
    qRegisterMetaType<NetworkCell::Services>("NetworkCell::Services");
    qDBusRegisterMetaType<BoolMap>();
    cell.onSignal("CellChanged", this, SLOT(cellChanged(QString,int,int,int)));
    cell.onSignal("CellNameChanged", this, SLOT(nameChanged(QString)));
    cell.onSignal("ServicesChanged", this, SLOT(servicesChanged(QDBusMessage)));
    cell.onSignal("CellNameDisplayEnabledChanged", this, SLOT(displayChanged(bool)));
    QVariantMap all = cell.properties();
    type = indexOf(types, all["CellType"].toString());
    id = all["CellId"].toInt();
    lac = all["CellLac"].toInt();
    name = all["CellName"].toString();
    display = all["CellNameDisplayEnabled"].toBool();
    QDBusReply<BoolMap> reply = cell.get("GetServices");
    setServices(reply.value());
}

void NetworkCellPrivate::setServices(const BoolMap &map)
{
    int bits = 0;
    for (int i = 0; services[i]; ++i)
        if (map.value(QLatin1String(services[i])))
            bits |= 1 << i;
    flags = NetworkCell::Services(QFlag(bits));
}

NetworkCell::NetworkCell(QObject *parent) : QObject(parent), d(new NetworkCellPrivate(this))
{
}

NetworkCell::~NetworkCell()
{
}

NetworkCell::Type NetworkCell::type() const
{
    return Type(d->type);
}

NetworkCell::Services NetworkCell::services() const
{
    return d->flags;
}

int NetworkCell::id() const
{
    return d->id;
}

int NetworkCell::lac() const
{
    return d->lac;
}

QString NetworkCell::name() const
{
    return d->name;
}

bool NetworkCell::nameDisplayEnabled() const
{
    return d->display;
}

// The new value comes back with the signal of csd.
void NetworkCell::setNameDisplayEnabled(bool value)
{
    if (value == d->display)
        emit cellNameDisplayEnabledChanged(value);
    else
        d->cell.setProperty("CellNameDisplayEnabled", value, d, SLOT(displaySet(QDBusPendingCallWatcher*)));
}

bool NetworkCell::isValid() const
{
    return d->cell.isValid();
}

}

#include "networkcell.moc"
