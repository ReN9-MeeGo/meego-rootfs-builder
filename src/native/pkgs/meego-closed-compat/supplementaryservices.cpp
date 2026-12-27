#include "cellular.h"
#include <CellularQt/supplementaryservices.h>

Q_DECLARE_METATYPE(Cellular::SupplementaryServices::DivertServiceList)

namespace Cellular
{

typedef SupplementaryServices SS;

static const char service[] = "com.nokia.csd.SS", path[] = "/com/nokia/csd/ss";
static const char *const clirStates[] = { "permanent", "on", "off", 0 };
// In the order of SS::Error, from Failure on
static const char *const errors[] = { "", "NotProvisioned", "Password", "InvalidTelephoneNumber", "QuiescentService",
                                      "Incompatibility", "NotAvailable", "TooManyPasswordAttempts", "SubscriptionViolation",
                                      "FixedDialNumbers", "Busy", "Suspended", 0 };
// In the order of SS::UssdError
static const char *const ussdErrors[] = { "", "Failed", "InvalidParameters", "Busy", "Offline", "Network", "Network.Busy",
                                          "NoModemService", "FixedDialNumbers", "MissingRequest", "MissingNotify", "BadData",
                                          "Released", "Suspended", "SystemFailure", "CallBarred", "DataMissing",
                                          "UnexpectedDataValue", "UnknownAlphabet", 0 };
// In the order of SS::UssdOp
static const char *const ussdCalls[] = { "Command", "Reply", "NotifyAck", "Release", 0 };

static const struct {
    const char *method;
    void (SS::*completed)(SS::Error);
} plainCalls[] = {
    { "RegisterDivert", &SS::registerDivertCompleted },
    { "EraseDivert", &SS::eraseDivertCompleted },
    { "ActivateDivert", &SS::activateDivertCompleted },
    { "DeactivateDivert", &SS::deactivateDivertCompleted },
    { "ChangePassword", &SS::changeBarringPasswordCompleted },
    { "ActivateBarring", &SS::activateBarringCompleted },
    { "DeactivateBarring", &SS::deactivateBarringCompleted },
    { "ActivateWaiting", &SS::activateWaitingCompleted },
    { "DeactivateWaiting", &SS::deactivateWaitingCompleted }
};

static const struct {
    const char *method;
    void (SS::*completed)(bool, SS::Error);
} boolCalls[] = {
    { "CheckCLIP", &SS::checkClipCompleted },
    { "CheckCoLP", &SS::checkColpCompleted },
    { "CheckCoLR", &SS::checkColrCompleted },
    { "CheckCNAP", &SS::checkCnapCompleted }
};

static QVariant basicCode(SS::BasicService code)
{
    return QString("%1").arg(qMax(0, int(code)), 2, 10, QChar('0'));
}

static QVariant divertCode(SS::DivertServiceCode code)
{
    return QString("%1").arg(int(code), code < 10 ? 3 : 2, 10, QChar('0'));
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, SS::DivertService &divert)
{
    QString code;
    arg.beginStructure();
    arg >> code >> divert.active >> divert.telephoneNumber >> divert.forwardDelay;
    arg.endStructure();
    divert.basicService = SS::BasicService(code.toInt());
    return arg;
}

static SS::BasicServiceList basicServices(const QStringList &codes)
{
    SS::BasicServiceList list;
    foreach (const QString &code, codes)
        list << SS::BasicService(code.toInt());
    return list;
}

class SupplementaryServicesPrivate : public QObject
{
    Q_OBJECT

public:
    SupplementaryServicesPrivate(SupplementaryServices *q);
    void ask(const char *method, const QVariantList &args = QVariantList());
    void askUssd(SS::UssdOp op, const QVariantList &args = QVariantList());

    SS *q;
    BusIface ss, ussd;

private:
    void complete(const QString &method, const QDBusMessage &reply, SS::Error error);

public slots:
    void finished(QDBusPendingCallWatcher *call);
    void ussdFinished(QDBusPendingCallWatcher *call);
    void busyWith(const QString &what)
    {
        emit q->statusChanged(!what.isEmpty());
    }
    void ussdRequest(const QString &text, const QString &)
    {
        emit q->userActionRequested(text);
    }
    void ussdNotify(const QString &text, const QString &)
    {
        emit q->notifyReceived(text);
    }
    void ussdReleased(const QString &text, const QString &)
    {
        emit q->ussdReleased(text);
    }
};

SupplementaryServicesPrivate::SupplementaryServicesPrivate(SupplementaryServices *q)
    : QObject(q), q(q), ss(service, path, "com.nokia.csd.SS", this), ussd(service, path, "com.nokia.csd.SS.USSD", this)
{
    qRegisterMetaType<SS::UssdOp>("SupplementaryServices::UssdOp");
    qRegisterMetaType<SS::Error>("SupplementaryServices::Error");
    qRegisterMetaType<SS::UssdError>("SupplementaryServices::UssdError");
    qRegisterMetaType<SS::DivertServiceCode>("SupplementaryServices::DivertServiceCode");
    qRegisterMetaType<SS::BarringServiceCode>("SupplementaryServices::BarringServiceCode");
    qRegisterMetaType<SS::OtherServiceCode>("SupplementaryServices::OtherServiceCode");
    qRegisterMetaType<SS::BasicService>("SupplementaryServices::BasicService");
    qRegisterMetaType<SS::BasicServiceList>("SupplementaryServices::BasicServiceList");
    qRegisterMetaType<SS::DivertService>("SupplementaryServices::DivertService");
    qRegisterMetaType<SS::DivertServiceList>("SupplementaryServices::DivertServiceList");
    qRegisterMetaType<SS::ClirStatus>("SupplementaryServices::ClirStatus");
    ss.onSignal("BusyWith", this, SLOT(busyWith(QString)));
    ussd.onSignal("Request", this, SLOT(ussdRequest(QString,QString)));
    ussd.onSignal("Notify", this, SLOT(ussdNotify(QString,QString)));
    ussd.onSignal("Released", this, SLOT(ussdReleased(QString,QString)));
}

void SupplementaryServicesPrivate::ask(const char *method, const QVariantList &args)
{
    if (ss.isValid())
        ss.ask(method, args, this, SLOT(finished(QDBusPendingCallWatcher*)));
    else
        complete(QLatin1String(method), QDBusMessage(), SS::Failure);
}

void SupplementaryServicesPrivate::finished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    SS::Error error = SS::Success;
    if (call->isError()) {
        QDBusError e = call->error();
        qWarning() << "cellular-qt: SS:" << call->objectName() << e.name() << e.message();
        int index = indexOf(errors, e.name().section('.', -1));
        error = e.type() != QDBusError::Other ? SS::UnknownError : index < 0 ? SS::Failure : SS::Error(SS::Failure + index);
    }
    complete(call->objectName(), call->reply(), error);
}

void SupplementaryServicesPrivate::complete(const QString &method, const QDBusMessage &reply, SS::Error error)
{
    for (uint i = 0; i < sizeof(plainCalls) / sizeof(*plainCalls); ++i)
        if (method == QLatin1String(plainCalls[i].method))
            emit (q->*plainCalls[i].completed)(error);
    QVariant value = error == SS::Success ? reply.arguments().value(0) : QVariant();
    for (uint i = 0; i < sizeof(boolCalls) / sizeof(*boolCalls); ++i)
        if (method == QLatin1String(boolCalls[i].method))
            emit (q->*boolCalls[i].completed)(value.toBool(), error);
    if (method == "CheckCLIR") {
        emit q->checkClirCompleted(SS::ClirStatus(indexOf(clirStates, value.toString())), error);
    } else if (method == "CheckWaiting") {
        emit q->checkWaitingCompleted(basicServices(value.toStringList()), error);
    } else if (method == "CheckBarring") {
        emit q->checkBarringCompleted(basicServices(value.toStringList()), error);
    } else if (method == "CheckDivert") {
        SS::DivertServiceList list;
        if (value.isValid() && reply.signature() == "a(sbsu)")
            list = qdbus_cast<SS::DivertServiceList>(value);
        else if (error == SS::Success)
            error = SS::UnknownError;
        emit q->checkDivertCompleted(list, error);
    }
}

void SupplementaryServicesPrivate::askUssd(SS::UssdOp op, const QVariantList &args)
{
    if (ussd.isValid())
        ussd.ask(ussdCalls[op], args, this, SLOT(ussdFinished(QDBusPendingCallWatcher*)));
    else
        emit q->ussdError(op, SS::UnknownUssdError, "Bus communication error");
}

void SupplementaryServicesPrivate::ussdFinished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    SS::UssdOp op = SS::UssdOp(indexOf(ussdCalls, call->objectName()));
    if (call->isError()) {
        QString name = call->error().name();
        int code = indexOf(ussdErrors, name.remove("com.nokia.csd.SS.USSD.Error."));
        emit q->ussdError(op, SS::UssdError(qMax(0, code)), call->error().message());
        return;
    }
    QString text = call->reply().arguments().value(0).toString();
    if (op == SS::UssdCommand)
        emit q->commandCompleted(text);
    else if (op == SS::UssdReply)
        emit q->replyCompleted(text);
    else if (op == SS::UssdNotifyAck)
        emit q->notifyAckCompleted();
}

SupplementaryServices::SupplementaryServices(QObject *parent) : QObject(parent), d(new SupplementaryServicesPrivate(this))
{
}

SupplementaryServices::~SupplementaryServices()
{
}

bool SS::isValid() const
{
    return d->ss.isValid();
}

bool SS::isBusy()
{
    if (!isValid())
        return false;
    QDBusReply<QString> reply = d->ss.get("GetBusyWith");
    return !reply.value().isEmpty();
}

void SS::registerDivert(DivertServiceCode code, BasicService basic, const QString &number, uint delay)
{
    d->ask("RegisterDivert", QVariantList() << divertCode(code) << basicCode(basic) << number << delay);
}

void SS::eraseDivert(DivertServiceCode code, BasicService basic)
{
    d->ask("EraseDivert", QVariantList() << divertCode(code) << basicCode(basic));
}

void SS::activateDivert(DivertServiceCode code, BasicService basic)
{
    d->ask("ActivateDivert", QVariantList() << divertCode(code) << basicCode(basic));
}

void SS::deactivateDivert(DivertServiceCode code, BasicService basic)
{
    d->ask("DeactivateDivert", QVariantList() << divertCode(code) << basicCode(basic));
}

void SS::checkDivert(DivertServiceCode code, BasicService basic)
{
    d->ask("CheckDivert", QVariantList() << divertCode(code) << basicCode(basic));
}

// No page uses call barring; the arguments of these four calls are guessed.
void SS::changeBarringPassword(BarringServiceCode code, const QString &oldPassword, const QString &newPassword)
{
    d->ask("ChangePassword", QVariantList() << QString::number(code) << oldPassword << newPassword);
}

void SS::activateBarring(BarringServiceCode code, BasicService basic, const QString &password)
{
    d->ask("ActivateBarring", QVariantList() << QString::number(code) << basicCode(basic) << password);
}

void SS::deactivateBarring(BarringServiceCode code, BasicService basic, const QString &password)
{
    d->ask("DeactivateBarring", QVariantList() << QString::number(code) << basicCode(basic) << password);
}

void SS::checkBarring(BarringServiceCode code)
{
    d->ask("CheckBarring", QVariantList() << QString::number(code));
}

void SS::activateWaiting(BasicService basic)
{
    d->ask("ActivateWaiting", QVariantList() << basicCode(basic));
}

void SS::deactivateWaiting(BasicService basic)
{
    d->ask("DeactivateWaiting", QVariantList() << basicCode(basic));
}

void SS::checkWaiting(BasicService basic)
{
    d->ask("CheckWaiting", QVariantList() << basicCode(basic));
}

void SS::checkClir()
{
    d->ask("CheckCLIR");
}

void SS::checkClip()
{
    d->ask("CheckCLIP");
}

void SS::checkColp()
{
    d->ask("CheckCoLP");
}

void SS::checkColr()
{
    d->ask("CheckCoLR");
}

void SS::checkCnap()
{
    d->ask("CheckCNAP");
}

// Codes like *#21# are not parsed, no page sends them.
bool SS::isServiceCode(const QString &)
{
    return false;
}

bool SS::sendSSRequest(const QString &)
{
    qWarning("cellular-qt: sendSSRequest is not available");
    return false;
}

void SS::sendCommand(const QString &command)
{
    d->askUssd(UssdCommand, QVariantList() << command);
}

void SS::sendReply(const QString &command)
{
    d->askUssd(UssdReply, QVariantList() << command);
}

void SS::sendNotifyAck()
{
    d->askUssd(UssdNotifyAck);
}

void SS::ussdRelease()
{
    d->askUssd(UssdRelease);
}

}

#include "supplementaryservices.moc"
