// libmngfclient: sound and vibration feedback over ngfd's D-Bus interface
#include <QtDBus>
#include <mngfclient.h>

class NGFClient : public QObject
{
    Q_OBJECT

public:
    NGFClient(MNGFClient *q) : QObject(q), next(1), bus(QDBusConnection::systemBus())
    {
        connect(this, SIGNAL(error(quint32)), q, SIGNAL(eventPlayError(quint32)));
        connect(this, SIGNAL(stopped(quint32)), q, SIGNAL(eventPlayStopped(quint32)));
        connect(this, SIGNAL(done(quint32)), q, SIGNAL(eventPlayFinished(quint32)));
        bus.connect(service(), path(), service(), "Status", this, SLOT(status(uint,uint)));
    }

    // Sent without waiting: the callers delete the client right after playEvent.
    quint32 play(const QString &event, const QVariantMap &properties)
    {
        QDBusPendingCallWatcher *call = new QDBusPendingCallWatcher(send("Play", QVariantList() << event << properties), this);
        call->setProperty("id", next);
        connect(call, SIGNAL(finished(QDBusPendingCallWatcher*)), this, SLOT(played(QDBusPendingCallWatcher*)));
        return next++;
    }
    void stop(quint32 id)
    {
        if (servers.contains(id)) {
            send("Stop", QVariantList() << servers.take(id));
            emit stopped(id);
        }
    }
    void pause(quint32 id, bool on)
    {
        if (servers.contains(id))
            send("Pause", QVariantList() << servers[id] << on);
    }

signals:
    void error(quint32 id);
    void stopped(quint32 id);
    void done(quint32 id);

private slots:
    void played(QDBusPendingCallWatcher *call)
    {
        call->deleteLater();
        QDBusPendingReply<uint> reply = *call;
        quint32 id = call->property("id").toUInt();
        if (reply.isError())
            emit error(id);
        else
            servers[id] = reply.value();
    }
    // States of ngfd: 0 failed, 1 completed, 2 playing, 3 paused
    void status(uint server, uint state)
    {
        quint32 id = servers.key(server);
        if (!id || state > 1)
            return;
        servers.remove(id);
        if (state)
            emit done(id);
        else
            emit error(id);
    }

private:
    static QString service() { return "com.nokia.NonGraphicFeedback1"; }
    static QString path() { return "/com/nokia/NonGraphicFeedback1"; }
    QDBusPendingCall send(const char *method, const QVariantList &args)
    {
        QDBusMessage message = QDBusMessage::createMethodCall(service(), path(), service(), QLatin1String(method));
        message.setArguments(args);
        return bus.asyncCall(message);
    }

    quint32 next;
    QMap<quint32, uint> servers;    // our number -> number of ngfd
    QDBusConnection bus;
};

MNGFClient::MNGFClient(QObject *parent) : QObject(parent), d(new NGFClient(this))
{
}

MNGFClient::~MNGFClient()
{
}

quint32 MNGFClient::playEvent(const QString &event)
{
    return playEvent(event, QVariantMap());
}

quint32 MNGFClient::playEvent(const QString &event, const QMap<QString, QVariant> &properties)
{
    return static_cast<NGFClient *>(d)->play(event, properties);
}

void MNGFClient::stopEvent(quint32 id)
{
    static_cast<NGFClient *>(d)->stop(id);
}

void MNGFClient::pauseEvent(quint32 id)
{
    static_cast<NGFClient *>(d)->pause(id, true);
}

void MNGFClient::resumeEvent(quint32 id)
{
    static_cast<NGFClient *>(d)->pause(id, false);
}

#include "mngfclient.moc"
