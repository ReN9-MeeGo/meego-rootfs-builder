#include "cellular.h"
#include <CellularQt/sim.h>

namespace Cellular
{
namespace SIM
{

static const char service[] = "com.nokia.csd.SIM", path[] = "/com/nokia/csd/sim";
static const char *const statuses[] = { "Ok", "NoSIM", "PermanentlyBlocked", "NotReady", "PINRequired", "PUKRequired",
                                        "Rejected", "SIMLockRejected", 0 };
static const char *const pinTypes[] = { "pin", "pin2", 0 };
static const char *const pukTypes[] = { "puk", "puk2", 0 };
// In the order of SIMError; the first two do not come from csd.
static const char *const errors[] = { "", "", "InvalidParameter", "ModemNotReady", "ServiceBusy", "Modem", "DataNotAvailable",
                                      "WrongPassword", "PINDisabled", "CodeBlocked", "NoSIM", "SIMRejected",
                                      "SecurityCodeRequired", "Unknown", 0 };

static SIMError errorOf(const QDBusPendingCall *call)
{
    if (!call->isError())
        return NoError;
    QDBusError error = call->error();
    qWarning() << "cellular-qt: SIM:" << error.name() << error.message();
    if (error.type() != QDBusError::Other)
        return BusCommunicationError;
    int index = indexOf(errors, error.name().section('.', -1));
    return index < 2 ? Unknown : SIMError(index);
}

class SIMStatusPrivate : public QObject
{
    Q_OBJECT

public:
    SIMStatusPrivate(SIMStatus *q) : QObject(q), q(q), sim(service, path, "com.nokia.csd.SIM", this)
    {
        qRegisterMetaType<SIMStatus::Status>("SIMStatus::Status");
        qRegisterMetaType<SIMError>("SIMError");
        sim.onSignal("SIMStatus", this, SLOT(changed(QString)));
    }

    SIMStatus *q;
    BusIface sim;

public slots:
    void changed(const QString &status)
    {
        emit q->statusChanged(SIMStatus::Status(indexOf(statuses, status)));
    }
    void finished(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        QDBusPendingReply<QString> reply = *call;
        SIMError error = errorOf(&reply);
        int status = error == NoError ? indexOf(statuses, reply.value()) : -1;
        emit q->statusComplete(SIMStatus::Status(status), error);
    }
};

SIMStatus::SIMStatus(QObject *parent) : QObject(parent), d(new SIMStatusPrivate(this))
{
}

SIMStatus::~SIMStatus()
{
}

bool SIMStatus::isValid() const
{
    return d->sim.isValid();
}

void SIMStatus::status()
{
    d->sim.ask("GetSIMStatus", QVariantList(), d, SLOT(finished(QDBusPendingCallWatcher*)));
}

class SIMIdentityPrivate : public QObject
{
    Q_OBJECT

public:
    SIMIdentityPrivate(SIMIdentity *q) : QObject(q), q(q), sim(service, path, "com.nokia.csd.SIM.Identity", this)
    {
        qRegisterMetaType<SIMError>("SIMError");
    }
    void ask(const char *method, const QVariantList &args = QVariantList())
    {
        sim.ask(method, args, this, SLOT(finished(QDBusPendingCallWatcher*)));
    }

    SIMIdentity *q;
    BusIface sim;

public slots:
    void finished(QDBusPendingCallWatcher *call);
};

void SIMIdentityPrivate::finished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    QString method = call->objectName();
    SIMError error = errorOf(call);
    QVariantList values;
    if (error == NoError)
        values = call->reply().arguments();
    if (method == "GetHPLMN")
        emit q->hplmnComplete(values.value(0).toString(), values.value(1).toString(), error);
    else if (method == "GetIMSI")
        emit q->imsiComplete(values.value(0).toString(), error);
    else if (method == "GetServiceProviderName")
        emit q->serviceProviderNameComplete(values.value(0).toString(), error);
    else if (method == "GetLanguages")
        emit q->languagesComplete(values.value(0).toStringList(), error);
    else if (method == "GetICCID")
        emit q->iccidComplete(values.value(0).toString(), error);
    else
        emit q->authComplete(values.value(0).toByteArray(), values.value(1).toByteArray(), values.value(2).toByteArray(),
                             values.value(3).toByteArray(), error);
}

SIMIdentity::SIMIdentity(QObject *parent) : QObject(parent), d(new SIMIdentityPrivate(this))
{
}

SIMIdentity::~SIMIdentity()
{
}

bool SIMIdentity::isValid() const
{
    return d->sim.isValid();
}

void SIMIdentity::hplmn()
{
    d->ask("GetHPLMN");
}

void SIMIdentity::imsi()
{
    d->ask("GetIMSI");
}

void SIMIdentity::serviceProviderName()
{
    d->ask("GetServiceProviderName");
}

void SIMIdentity::languages()
{
    d->ask("GetLanguages");
}

void SIMIdentity::iccid()
{
    d->ask("GetICCID");
}

void SIMIdentity::auth(QByteArray rand)
{
    d->ask("GetAuth", QVariantList() << rand);
}

class SIMSecurityPrivate : public QObject
{
    Q_OBJECT

public:
    SIMSecurityPrivate(SIMSecurity *q) : QObject(q), q(q), sim(service, path, "com.nokia.csd.SIM.Security", this)
    {
        qRegisterMetaType<SIMError>("SIMError");
        qRegisterMetaType<SIMSecurity::PINType>("SIMSecurity::PINType");
        qRegisterMetaType<SIMSecurity::PUKType>("SIMSecurity::PUKType");
        qRegisterMetaType<SIMSecurity::PINQuery>("SIMSecurity::PINQuery");
        sim.onSignal("VerifyCodeRequired", this, SLOT(codeRequired(QString)));
    }
    void ask(const char *method, const char *type, const QStringList &codes = QStringList())
    {
        QVariantList args;
        args << QString(QLatin1String(type));
        foreach (const QString &code, codes)
            args << code;
        sim.ask(method, args, this, SLOT(finished(QDBusPendingCallWatcher*)));
    }

    SIMSecurity *q;
    BusIface sim;

public slots:
    void codeRequired(const QString &type)
    {
        if (indexOf(pinTypes, type) >= 0)
            emit q->verifyPINRequired(SIMSecurity::PINType(indexOf(pinTypes, type)));
        else if (indexOf(pukTypes, type) >= 0)
            emit q->verifyPUKRequired(SIMSecurity::PUKType(indexOf(pukTypes, type)));
    }
    void finished(QDBusPendingCallWatcher *call);
};

void SIMSecurityPrivate::finished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    QString method = call->objectName();
    SIMError error = errorOf(call);
    QVariant value = error == NoError ? call->reply().arguments().value(0) : QVariant();
    // A reply without a value is also a success.
    bool ok = error == NoError && (!value.isValid() || value.toBool());
    int attempts = value.isValid() ? value.toInt() : -1;
    if (method == "GetPINQueryState")
        emit q->pinQueryStateComplete(error != NoError ? SIMSecurity::UnknownState
                                      : value.toBool() ? SIMSecurity::Enabled : SIMSecurity::Disabled, error);
    else if (method == "ChangePIN")
        emit q->changePINComplete(ok, error);
    else if (method == "DisablePINQuery")
        emit q->disablePINQueryComplete(error);
    else if (method == "EnablePINQuery")
        emit q->enablePINQueryComplete(error);
    else if (method == "VerifyPIN")
        emit q->verifyPINComplete(ok, error);
    else if (method == "VerifyPUK")
        emit q->verifyPUKComplete(ok, error);
    else if (method == "PINAttemptsLeft")
        emit q->pinAttemptsLeftComplete(attempts, error);
    else
        emit q->pukAttemptsLeftComplete(attempts, error);
}

SIMSecurity::SIMSecurity(QObject *parent) : QObject(parent), d(new SIMSecurityPrivate(this))
{
}

SIMSecurity::~SIMSecurity()
{
}

bool SIMSecurity::isValid() const
{
    return d->sim.isValid();
}

void SIMSecurity::changePIN(PINType type, const QString &oldCode, const QString &newCode)
{
    d->ask("ChangePIN", pinTypes[type], QStringList() << oldCode << newCode);
}

void SIMSecurity::disablePINQuery(PINType type, const QString &code)
{
    d->ask("DisablePINQuery", pinTypes[type], QStringList(code));
}

void SIMSecurity::enablePINQuery(PINType type, const QString &code)
{
    d->ask("EnablePINQuery", pinTypes[type], QStringList(code));
}

void SIMSecurity::pinQueryState(PINType type)
{
    d->ask("GetPINQueryState", pinTypes[type]);
}

void SIMSecurity::verifyPIN(PINType type, const QString &code)
{
    d->ask("VerifyPIN", pinTypes[type], QStringList(code));
}

void SIMSecurity::verifyPUK(PUKType type, const QString &code, const QString &newPinCode)
{
    d->ask("VerifyPUK", pukTypes[type], QStringList() << code << newPinCode);
}

void SIMSecurity::pinAttemptsLeft(PINType type)
{
    d->ask("PINAttemptsLeft", pinTypes[type]);
}

void SIMSecurity::pukAttemptsLeft(PUKType type)
{
    d->ask("PUKAttemptsLeft", pukTypes[type]);
}

}
}

#include "sim.moc"
