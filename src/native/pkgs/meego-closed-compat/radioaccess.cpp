#include "cellular.h"
#include <CellularQt/radioaccess.h>

namespace Cellular
{

static const char *const technologies[] = { "GPRS", "EGPRS", "UMTS", "HSPA", 0 };
static const char *const modes[] = { "Dual", "GSM", "UMTS", "Forced", 0 };

class RadioAccessPrivate : public QObject
{
    Q_OBJECT

public:
    RadioAccessPrivate(RadioAccess *q, RadioAccess::Options options);
    void setOptions(RadioAccess::Options newOptions);

    RadioAccess *q;
    BusIface radio, gprs;
    RadioAccess::Options options;
    int mode, technology, channel, requested;
    RadioAccess::Flags state;
    bool available;

    static RadioAccess::Flags flags(bool idle, bool down, bool up)
    {
        return RadioAccess::Flags(QFlag(idle * RadioAccess::Idle | down * RadioAccess::HighSpeedDownlink
                                        | up * RadioAccess::HighSpeedUplink));
    }

public slots:
    void modeChanged(const QString &name)
    {
        mode = indexOf(modes, name);
        emit q->modeChanged(mode);
    }
    void technologyChanged(const QString &name)
    {
        technology = indexOf(technologies, name);
        emit q->technologyChanged(technology);
    }
    void channelChanged(int number)
    {
        channel = number;
        emit q->channelChanged(number);
    }
    void radioIdle(bool idle, bool down, bool up)
    {
        state = flags(idle, down, up);
        emit q->statusChanged(state);
    }
    void dataAvailable()
    {
        available = true;
        emit q->dataAvailabilityChanged(true);
    }
    // Only these two causes stop the data for good.
    void dataSuspended(uint cause, const QString &)
    {
        if (cause == 5 || cause == 8) {
            available = false;
            emit q->dataAvailabilityChanged(false);
        }
    }
    void modeSet(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        if (call->isError()) {
            emit q->modeChangeFailed(call->error().message());
        } else {
            mode = requested;
            emit q->modeChanged(mode);
        }
    }
};

RadioAccessPrivate::RadioAccessPrivate(RadioAccess *q, RadioAccess::Options options)
    : QObject(q), q(q),
      radio("com.nokia.csd.CSNet", "/com/nokia/csd/csnet", "com.nokia.csd.CSNet.RadioAccess", this),
      gprs("com.nokia.csd.GPRS", "/com/nokia/csd/gprs", "com.nokia.csd.GPRS", this), options(0), requested(-1)
{
    qRegisterMetaType<RadioAccess::Mode>("RadioAccess::Mode");
    qRegisterMetaType<RadioAccess::Technology>("RadioAccess::Technology");
    qRegisterMetaType<RadioAccess::State>("RadioAccess::State");
    radio.onSignal("SelectionModeChanged", this, SLOT(modeChanged(QString)));
    radio.onSignal("DataTechnologyChanged", this, SLOT(technologyChanged(QString)));
    radio.onSignal("ChannelChanged", this, SLOT(channelChanged(int)));
    gprs.onSignal("Available", this, SLOT(dataAvailable()));
    gprs.onSignal("Suspended", this, SLOT(dataSuspended(uint,QString)));
    setOptions(options);
    QVariantMap all = radio.properties();
    mode = indexOf(modes, all["SelectionMode"].toString());
    technology = indexOf(technologies, all["DataTechnology"].toString());
    channel = all["Channel"].toInt();
    state = flags(all["RadioIdle"].toBool(), all["AllocatedHSDPA"].toBool(), all["AllocatedHSUPA"].toBool());
    all = gprs.properties();
    available = !all["Attached"].toBool() || all["Available"].toBool();
}

void RadioAccessPrivate::setOptions(RadioAccess::Options newOptions)
{
    bool was = options & RadioAccess::EnableRadioState, now = newOptions & RadioAccess::EnableRadioState;
    options = newOptions;
    if (now && !was)
        radio.onSignal("RadioIdle", this, SLOT(radioIdle(bool,bool,bool)));
    else if (was && !now)
        radio.connection().disconnect(radio.service(), radio.path(), radio.interface(), "RadioIdle",
                                      this, SLOT(radioIdle(bool,bool,bool)));
}

RadioAccess::RadioAccess(QObject *parent) : QObject(parent), d(new RadioAccessPrivate(this, 0))
{
}

RadioAccess::RadioAccess(Options options, QObject *parent) : QObject(parent), d(new RadioAccessPrivate(this, options))
{
}

RadioAccess::~RadioAccess()
{
}

RadioAccess::Mode RadioAccess::mode() const
{
    return Mode(d->mode);
}

RadioAccess::Technology RadioAccess::technology() const
{
    return Technology(d->technology);
}

RadioAccess::Flags RadioAccess::state() const
{
    return d->state;
}

int RadioAccess::channel() const
{
    return d->channel;
}

bool RadioAccess::isValid() const
{
    return d->radio.isValid();
}

RadioAccess::Options RadioAccess::options() const
{
    return d->options;
}

void RadioAccess::setOptions(Options options)
{
    d->setOptions(options);
}

bool RadioAccess::isDataAvailable() const
{
    return d->available;
}

void RadioAccess::setMode(RadioAccess::Mode mode)
{
    if (mode == d->mode) {
        emit modeChanged(mode);
    } else if (mode < DualMode || mode > OnlyThreeG) {
        emit modeChangeFailed("Invalid mode");
    } else {
        d->requested = mode;
        d->radio.ask("SetSelectionMode", QVariantList() << QString(QLatin1String(modes[mode])), d,
                     SLOT(modeSet(QDBusPendingCallWatcher*)));
    }
}

}

#include "radioaccess.moc"
