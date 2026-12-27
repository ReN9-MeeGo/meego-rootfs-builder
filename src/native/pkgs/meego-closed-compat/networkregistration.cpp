#include "cellular.h"
#include <CellularQt/networkregistration.h>

Q_DECLARE_METATYPE(QList<Cellular::AvailableOperator>)

namespace Cellular
{

static const char *const availabilities[] = { "Available", "Current", "Forbidden", 0 };
static const char *const preferences[] = { "Home", "Preferred", "Forbidden", 0 };
static const char *const bands[] = { "AllSupported", "GSM_900_1800", "GSM_850_1900", 0 };
static const char *const modes[] = { "Manual", "Auto", "Forced", 0 };
static const char *const statuses[] = { "Home", "Roaming", "Offline", "Searching", "NoSim", "Rejected", "PowerOff",
                                        "PowerSave", "NoCoverage", 0 };
static const char *const rejectCodes[] = {
    "IMSIUnknownInHLR", "IllegalMS", "IMSIUnknownInVLR", "IMEINotAccepted", "IllegalME", "GPRSServicesNotAllowed",
    "GPRSAndNonGPRSServicesNotAllowed", "MSIdentityCannotBeDerived", "ImplicitlyDetached", "PLMNNotAllowed",
    "LocationAreaNotAllowed", "RoamingInThisLocationAreaNotAllowed", "GPRSServicesNotAllowedInThisPLMN",
    "NoSuitableCellsInLocationArea", "MSCTemporarilyNotReachable", "NetworkFailure", "MACFailure", "SynchFailure",
    "Congestion", "AuthenticationUnacceptable", "ServiceOptionNotSupported", "ServiceOptionNotSubscribed",
    "ServiceOptionTemporarilyOutOfOrder", "RetryUponEntryIntoNewCell", "SemanticallyIncorrectMessage",
    "InvalidMandatoryInformation", "MessageTypeNonExistentOrNotImplemented", "ConditionalIEError",
    "MessageTypeIncompatibleWithProtocolState", "UnspecifiedProtocolError", 0
};

class AvailableOperatorData : public QSharedData
{
public:
    AvailableOperatorData()
        : band(AvailableOperator::UnknownBand), availability(AvailableOperator::UnknownAvailability),
          preference(AvailableOperator::UnknownPreference), umts(false) {}

    QString mnc, mcc, name;
    AvailableOperator::Band band;
    AvailableOperator::Availability availability;
    AvailableOperator::Preference preference;
    bool umts;
};

AvailableOperator::AvailableOperator() : d(new AvailableOperatorData)
{
}

AvailableOperator::AvailableOperator(const QString &mnc, const QString &mcc, const QString &name, Band band,
                                     Availability availability, Preference preference, bool umts)
    : d(new AvailableOperatorData)
{
    d->mnc = mnc;
    d->mcc = mcc;
    d->name = name;
    d->band = band;
    d->availability = availability;
    d->preference = preference;
    d->umts = umts;
}

AvailableOperator::AvailableOperator(const AvailableOperator &other) : d(other.d)
{
}

AvailableOperator::~AvailableOperator()
{
}

void AvailableOperator::setMnc(const QString &mnc)
{
    d.detach();
    d->mnc = mnc;
}

void AvailableOperator::setMcc(const QString &mcc)
{
    d.detach();
    d->mcc = mcc;
}

void AvailableOperator::setName(const QString &name)
{
    d.detach();
    d->name = name;
}

void AvailableOperator::setAvailability(AvailableOperator::Availability availability)
{
    d.detach();
    d->availability = availability;
}

void AvailableOperator::setBand(AvailableOperator::Band band)
{
    d.detach();
    d->band = band;
}

void AvailableOperator::setPreference(AvailableOperator::Preference preference)
{
    d.detach();
    d->preference = preference;
}

void AvailableOperator::setUmts(bool umts)
{
    d.detach();
    d->umts = umts;
}

QString AvailableOperator::mnc() const
{
    return d->mnc;
}

QString AvailableOperator::mcc() const
{
    return d->mcc;
}

QString AvailableOperator::name() const
{
    return d->name;
}

AvailableOperator::Availability AvailableOperator::availability() const
{
    return d->availability;
}

static QString nameOf(const char *const *names, int index)
{
    return QLatin1String(index < 0 ? "Unknown" : names[index]);
}

QString AvailableOperator::availabilityName() const
{
    return nameOf(availabilities, d->availability);
}

AvailableOperator::Band AvailableOperator::band() const
{
    return d->band;
}

QString AvailableOperator::bandName() const
{
    return nameOf(bands, d->band);
}

AvailableOperator::Preference AvailableOperator::preference() const
{
    return d->preference;
}

QString AvailableOperator::preferenceName() const
{
    return nameOf(preferences, d->preference);
}

bool AvailableOperator::umts() const
{
    return d->umts;
}

QDebug operator<<(QDebug dbg, const AvailableOperator &op)
{
    dbg.nospace() << "AvailableOperator(" << op.name() << ", " << op.mcc() << op.mnc() << ", " << op.availabilityName()
                  << ", " << op.preferenceName() << ", " << op.bandName() << ", umts " << op.umts() << ")";
    return dbg.space();
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, AvailableOperator &op)
{
    QString name, availability, preference, band, mnc, mcc;
    bool umts;
    arg.beginStructure();
    arg >> name >> availability >> preference >> band >> mnc >> mcc >> umts;
    arg.endStructure();
    op = AvailableOperator(mnc, mcc, name, AvailableOperator::Band(indexOf(bands, band)),
                           AvailableOperator::Availability(indexOf(availabilities, availability)),
                           AvailableOperator::Preference(indexOf(preferences, preference)), umts);
    return arg;
}

class NetworkRegistrationPrivate : public QObject
{
    Q_OBJECT

public:
    NetworkRegistrationPrivate(NetworkRegistration *q);
    void query(const char *tag);
    void select(const QString &mnc, const QString &mcc);
    void ask(const char *method, const QVariantList &args = QVariantList(), const char *tag = 0)
    {
        net.ask(method, args, this, SLOT(finished(QDBusPendingCallWatcher*)), tag);
    }

    NetworkRegistration *q;
    BusIface net;
    int mode, status, rejectCode;
    QList<AvailableOperator> operators;
    bool querying, selecting;

private:
    void queryFinished(const QString &tag, QDBusPendingCallWatcher *call);
    void selectionFinished(QDBusPendingCallWatcher *call);

public slots:
    void finished(QDBusPendingCallWatcher *call);
    void modeChanged(const QString &name)
    {
        mode = indexOf(modes, name);
        emit q->modeChanged(mode);
    }
    void registrationChanged(const QString &newStatus, const QString &code)
    {
        status = indexOf(statuses, newStatus);
        rejectCode = indexOf(rejectCodes, code);
        emit q->statusChanged(status);
        emit q->statusWithRejectCodeChanged(status, rejectCode);
    }
};

NetworkRegistrationPrivate::NetworkRegistrationPrivate(NetworkRegistration *q)
    : QObject(q), q(q),
      net("com.nokia.csd.CSNet", "/com/nokia/csd/csnet", "com.nokia.csd.CSNet.NetworkRegistration", this),
      querying(false), selecting(false)
{
    qRegisterMetaType<NetworkRegistration::Status>("NetworkRegistration::Status");
    qRegisterMetaType<NetworkRegistration::RejectCode>("NetworkRegistration::RejectCode");
    qRegisterMetaType<NetworkRegistration::Mode>("NetworkRegistration::Mode");
    qRegisterMetaType<QList<AvailableOperator> >("QList<AvailableOperator>");
    net.onSignal("SelectionModeChanged", this, SLOT(modeChanged(QString)));
    net.onSignal("RegistrationChanged", this, SLOT(registrationChanged(QString,QString)));
    QVariantMap all = net.properties();
    mode = indexOf(modes, all["SelectionMode"].toString());
    status = indexOf(statuses, all["RegistrationStatus"].toString());
    rejectCode = indexOf(rejectCodes, all["RegistrationRejectCode"].toString());
}

void NetworkRegistrationPrivate::query(const char *tag)
{
    if (!querying) {
        querying = true;
        ask("GetNetworks", QVariantList(), tag);
    }
}

void NetworkRegistrationPrivate::select(const QString &mnc, const QString &mcc)
{
    selecting = true;
    ask("SelectOperator", QVariantList() << mnc << mcc);
}

void NetworkRegistrationPrivate::finished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    QString what = call->objectName();
    bool ok = !call->isError();
    QString message = ok ? QString() : call->error().message();
    if (!ok)
        qWarning() << "cellular-qt:" << what << message;
    if (what == "CancelQuery")
        emit q->availableOperatorsCanceled(ok, message);
    else if (what == "CancelRegister")
        emit q->selectOperatorCanceled(ok, message);
    else if (what == "scan" || what == "query")
        queryFinished(what, call);
    else
        selectionFinished(call);
}

static bool interrupted(const QDBusPendingCall *call)
{
    return call->error().name() == "com.nokia.csd.CSNet.Error.Interrupted";
}

void NetworkRegistrationPrivate::queryFinished(const QString &tag, QDBusPendingCallWatcher *call)
{
    querying = false;
    QDBusMessage reply = call->reply();
    bool ok = !call->isError() && reply.signature() == "a(ssssssb)";
    operators.clear();
    if (ok)
        operators = qdbus_cast<QList<AvailableOperator> >(reply.arguments().first());
    if (tag == "query")
        emit q->availableOperators(ok, operators, call->error().message());
    else if (ok)
        emit q->operatorsSuccess();
    else if (interrupted(call))
        emit q->operatorsCanceled();
    else
        emit q->operatorsFailure();
}

void NetworkRegistrationPrivate::selectionFinished(QDBusPendingCallWatcher *call)
{
    selecting = false;
    if (!call->isError()) {
        emit q->selectionCompleted(NetworkRegistration::Success);
        emit q->selectionCompleted(true, "");
        emit q->selectionSuccess();
        return;
    }
    // csd puts the name of the reject code into the message.
    QString message = call->error().message();
    emit q->selectionCompleted(indexOf(rejectCodes, message));
    emit q->selectionCompleted(false, message);
    if (interrupted(call))
        emit q->selectionCanceled();
    else
        emit q->selectionFailure();
}

NetworkRegistration::NetworkRegistration(QObject *parent) : QObject(parent), d(new NetworkRegistrationPrivate(this))
{
}

NetworkRegistration::~NetworkRegistration()
{
}

NetworkRegistration::Status NetworkRegistration::status() const
{
    return Status(d->status);
}

NetworkRegistration::RejectCode NetworkRegistration::rejectCode() const
{
    return RejectCode(d->rejectCode);
}

NetworkRegistration::Mode NetworkRegistration::mode() const
{
    return Mode(d->mode);
}

QList<AvailableOperator> NetworkRegistration::availableOperators() const
{
    return d->operators;
}

bool NetworkRegistration::isValid() const
{
    return d->net.isValid();
}

void NetworkRegistration::selectOperator()
{
    d->ask("SelectAnyOperator");
}

void NetworkRegistration::selectOperator(const QString &mnc, const QString &mcc)
{
    d->select(mnc, mcc);
}

void NetworkRegistration::selectOperator(const AvailableOperator &oper)
{
    d->select(oper.mnc(), oper.mcc());
}

void NetworkRegistration::selectOperator(int index)
{
    if (index < 0 || index >= d->operators.size())
        emit selectionFailure();
    else
        selectOperator(d->operators.at(index));
}

void NetworkRegistration::cancelSelectOperator()
{
    d->ask("CancelRegister");
}

void NetworkRegistration::queryAvailableOperators()
{
    d->query("query");
}

void NetworkRegistration::cancelQueryAvailableOperators()
{
    d->ask("CancelQuery");
}

void NetworkRegistration::scanOperators()
{
    d->query("scan");
}

void NetworkRegistration::reset()
{
    if (d->querying)
        cancelQueryAvailableOperators();
    if (d->selecting)
        cancelSelectOperator();
}

}

#include "networkregistration.moc"
