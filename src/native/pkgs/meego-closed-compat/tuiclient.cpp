// libtuiclient: client of the transfer UI (see TransferUI/TransferUI.xml)
#include <QtDBus>

// Signals are public here (as in Qt 5), so that the private classes can emit them.
#undef Q_SIGNALS
#define Q_SIGNALS public
#include <TransferUI/client.h>
#include <TransferUI/transfer.h>

#define TUI "com.meego.transferui"
#define TUI_PATH "/com/meego/transferui"

namespace TransferUI
{

class ClientPrivate : public QObject
{
    Q_OBJECT

public:
    ClientPrivate(Client *q)
        : QObject(q), q(q), bus(QDBusConnection::sessionBus()), ready(false), visible(false), timeDelta(250), valueDelta(0.1) {}

    void init();
    bool isConnected() const { return ready && bus.isConnected(); }
    QDBusPendingCall send(const char *method, const QVariantList &args = QVariantList())
    {
        QDBusMessage message = QDBusMessage::createMethodCall(TUI, TUI_PATH, TUI, QLatin1String(method));
        message.setArguments(args);
        return bus.asyncCall(message);
    }

    Client *q;
    QDBusConnection bus;
    bool ready, visible;
    int timeDelta;
    double valueDelta;
    QMap<QString, QPointer<Transfer> > transfers;

public slots:
    void start(const QString &id);
    void pause(const QString &id);
    void cancel(const QString &id);
    void repair(const QString &id);
    void launched();
    void existsFinished(QDBusPendingCallWatcher *call);
    void opened();
    void closed() { visible = false; }
};

class TransferPrivate
{
public:
    TransferPrivate(ClientPrivate *client) : client(client), committing(false), pending(true), progress(0), sent(0)
    {
        time.start();
    }

    bool send(const char *method, const QVariantList &args = QVariantList());
    bool set(const char *method, const QVariant &value, const char *commitName = 0);
    bool sendState(const char *method, const QVariantList &args = QVariantList());
    void sendProgress();

    QPointer<ClientPrivate> client;
    QString id, lastError;
    QVariantMap commit;
    bool committing, pending;
    double progress, sent;
    QTime time;
    // What the transfer UI knows, to tell it again when it was started anew
    QMap<QByteArray, QVariantList> values;
    QPair<QByteArray, QVariantList> state;
};

class TransientTransfer : public Transfer
{
public:
    TransientTransfer(Client *client, const QString &id, const QString &name, int type) : Transfer(client)
    {
        d_ptr->id = id;
        d_ptr->values["setName"] = QVariantList() << name;
        d_ptr->values["setTransferType"] = QVariantList() << type;
    }
};

void ClientPrivate::init()
{
    if (ready)
        return;
    ready = true;
    static const char *const names[][2] = {
        { "start", SLOT(start(QString)) }, { "pause", SLOT(pause(QString)) }, { "cancel", SLOT(cancel(QString)) },
        { "errorRepairRequested", SLOT(repair(QString)) }, { "launched", SLOT(launched()) },
        { "tuiOpened", SLOT(opened()) }, { "tuiClosed", SLOT(closed()) }
    };
    for (uint i = 0; i < sizeof(names) / sizeof(*names); ++i)
        bus.connect(TUI, TUI_PATH, TUI, QLatin1String(names[i][0]), this, names[i][1]);
    bus.connect(TUI, TUI_PATH, TUI, "summaryReport", q, SIGNAL(summaryReport(int,int,int,int)));
}

// In these four the receiver of the first signal may delete the transfer.
void ClientPrivate::start(const QString &id)
{
    QPointer<Transfer> transfer = transfers.value(id);
    if (transfer)
        transfer->startSlot();
    if (transfer)
        emit q->startTransfer(transfer);
}

void ClientPrivate::pause(const QString &id)
{
    QPointer<Transfer> transfer = transfers.value(id);
    if (transfer)
        transfer->pauseSlot();
    if (transfer)
        emit q->pauseTransfer(transfer);
}

void ClientPrivate::cancel(const QString &id)
{
    QPointer<Transfer> transfer = transfers.value(id);
    if (transfer)
        transfer->cancelSlot();
    if (transfer)
        emit q->cancelTransfer(transfer);
}

void ClientPrivate::repair(const QString &id)
{
    QPointer<Transfer> transfer = transfers.value(id);
    if (transfer)
        transfer->errorRepairSlot();
    if (transfer)
        emit q->repairErrorTransfer(transfer);
}

void ClientPrivate::launched()
{
    foreach (const QString &id, transfers.keys()) {
        QDBusPendingCallWatcher *call = new QDBusPendingCallWatcher(send("transferExists", QVariantList() << id), this);
        call->setObjectName(id);
        connect(call, SIGNAL(finished(QDBusPendingCallWatcher*)), this, SLOT(existsFinished(QDBusPendingCallWatcher*)));
    }
}

void ClientPrivate::existsFinished(QDBusPendingCallWatcher *call)
{
    call->deleteLater();
    QDBusPendingReply<bool> reply = *call;
    Transfer *transfer = transfers.value(call->objectName());
    if (transfer && !reply.isError() && !reply.value()) {
        send("registerTransientTransfer", QVariantList() << call->objectName());
        transfer->tuiLaunched();
    }
}

void ClientPrivate::opened()
{
    visible = true;
    foreach (Transfer *transfer, transfers)
        if (transfer)
            transfer->sendLastProgress();
}

Client::Client(QObject *parent) : QObject(parent), d_ptr(new ClientPrivate(this))
{
}

Client::~Client()
{
}

bool Client::init()
{
    d_ptr->init();
    return d_ptr->isConnected();
}

bool Client::askForSummaryUpdate()
{
    if (!d_ptr->isConnected()) {
        qWarning("libtuiclient: Client not initialized");
        return false;
    }
    d_ptr->send("sendSummary");
    return true;
}

Transfer *Client::registerTransfer(const QString &name, TransferType type, const QString &clientId)
{
    d_ptr->init();
    QDBusPendingReply<QString> reply
        = d_ptr->send("registerTransientTransfer", QVariantList() << name << int(type) << clientId);
    reply.waitForFinished();
    if (reply.isError()) {
        qWarning() << "libtuiclient: Transfer UI returned error." << reply.error().message();
        return 0;
    }
    Transfer *transfer = new TransientTransfer(this, reply.value(), name, type);
    d_ptr->transfers[reply.value()] = transfer;
    return transfer;
}

bool Client::showUI()
{
    if (!d_ptr->isConnected()) {
        qWarning("libtuiclient: Client not initialized");
        return false;
    }
    d_ptr->send("showUI");
    return true;
}

// The transfer itself stays with the caller.
void Client::removeTransfer(const QString &tid)
{
    d_ptr->transfers.remove(tid);
}

void Client::setProgressValueDelta(double delta)
{
    d_ptr->valueDelta = delta;
}

void Client::setProgressTimeDelta(int delta)
{
    d_ptr->timeDelta = delta;
}

double Client::progressValueDelta() const
{
    return d_ptr->valueDelta;
}

int Client::progressTimeDelta() const
{
    return d_ptr->timeDelta;
}

bool Client::isTUIVisible() const
{
    return d_ptr->visible;
}

bool TransferPrivate::send(const char *method, const QVariantList &args)
{
    if (!client || !client->isConnected()) {
        lastError = "Interface not available";
        qWarning("libtuiclient: Interface not available");
        return false;
    }
    QVariantList all = args;
    all.prepend(id);
    client->send(method, all);
    return true;
}

// Between waitForCommit() and commit() the values are collected and sent in one call.
bool TransferPrivate::set(const char *method, const QVariant &value, const char *commitName)
{
    QVariantList args;
    if (value.type() == QVariant::StringList)
        foreach (const QString &s, value.toStringList())
            args << s;
    else
        args << value;
    values[method] = args;
    if (committing) {
        commit[QLatin1String(commitName ? commitName : method)] = value;
        return true;
    }
    return send(method, args);
}

bool TransferPrivate::sendState(const char *method, const QVariantList &args)
{
    pending = !qstrcmp(method, "pending");
    state = qMakePair(QByteArray(method), args);
    return send(method, args);
}

// Small steps are left out, the bar of the UI does not need them.
void TransferPrivate::sendProgress()
{
    if (!client || !client->visible || progress == sent)
        return;
    if (progress < 1 && progress >= sent && time.elapsed() <= client->timeDelta && progress - sent <= client->valueDelta)
        return;
    send("setProgress", QVariantList() << progress);
    sent = progress;
    time.restart();
}

Transfer::Transfer(Client *parent) : QObject(parent), d_ptr(new TransferPrivate(parent->findChild<ClientPrivate *>()))
{
}

Transfer::~Transfer()
{
    delete d_ptr;
}

QString Transfer::transferId() const
{
    return d_ptr->id;
}

QString Transfer::lastError() const
{
    return d_ptr->lastError;
}

bool Transfer::setTargetName(const QString &name)
{
    return d_ptr->set("setTargetName", name);
}

bool Transfer::setFilesCount(int count)
{
    return d_ptr->set("setFilesCount", count);
}

bool Transfer::setSize(quint64 bytes)
{
    return d_ptr->set("setSize", bytes);
}

bool Transfer::setProgress(float done)
{
    d_ptr->progress = done;
    d_ptr->sendProgress();
    return true;
}

bool Transfer::setCurrentFileIndex(int index)
{
    return d_ptr->set("setCurrentFileIndex", index);
}

bool Transfer::setMessage(const QString &message)
{
    if (!d_ptr->pending) {
        d_ptr->lastError = "Message can only be set for Inactive Transfers";
        return false;
    }
    return d_ptr->set("setMessage", message);
}

bool Transfer::setEstimate(int seconds)
{
    return d_ptr->set("setEstimate", seconds);
}

bool Transfer::updateStatus(float done, int seconds)
{
    return setProgress(done) && setEstimate(seconds);
}

bool Transfer::setCanPause(bool canPause)
{
    return d_ptr->set("setCanPause", canPause);
}

bool Transfer::setName(const QString &name)
{
    return d_ptr->set("setName", name);
}

bool Transfer::setTransferType(Client::TransferType type)
{
    return d_ptr->set("setTransferType", int(type));
}

bool Transfer::setThumbnailForFile(const QString &fileName, const QString &mimeType)
{
    d_ptr->values.remove("setIcon");
    return d_ptr->set("setThumbnailForFile", QStringList() << fileName << mimeType);
}

bool Transfer::setIcon(const QString &iconId)
{
    d_ptr->values.remove("setThumbnailForFile");
    return d_ptr->set("setIcon", iconId);
}

bool Transfer::setCancelButtonText(const QString &text)
{
    return d_ptr->set("setCancelButtonText", text);
}

bool Transfer::setSendNow(bool canSendNow)
{
    return d_ptr->set("setSendNow", canSendNow);
}

bool Transfer::setTransferTypeString(const QString &title)
{
    return d_ptr->set("setTransferTypeString", title);
}

bool Transfer::setImageFromFilePath(const QString &filePath)
{
    if (!QFileInfo(filePath).exists()) {
        d_ptr->lastError = "Invalid input file name";
        return false;
    }
    return d_ptr->set("setImageFromFilePath", filePath, "setImageFromFile");
}

void Transfer::waitForCommit()
{
    d_ptr->committing = true;
    d_ptr->commit.clear();
}

bool Transfer::commit()
{
    d_ptr->committing = false;
    if (d_ptr->commit.isEmpty())
        return false;
    bool ok = d_ptr->send("setValues", QVariantList() << d_ptr->commit);
    d_ptr->commit.clear();
    return ok;
}

bool Transfer::setPending(const QString &reason)
{
    return d_ptr->sendState("pending", QVariantList() << reason);
}

bool Transfer::setActive(float done)
{
    d_ptr->progress = d_ptr->sent = done;
    return d_ptr->sendState("started", QVariantList() << double(done));
}

bool Transfer::markCancelled()
{
    return d_ptr->sendState("cancelled");
}

bool Transfer::markPaused()
{
    return d_ptr->sendState("paused");
}

bool Transfer::markResumed()
{
    return d_ptr->sendState("resumed");
}

bool Transfer::markDone(const QString &message)
{
    QVariantList args;
    if (!message.isEmpty())
        args << message;
    return d_ptr->sendState("done", args);
}

bool Transfer::markCompleted(bool showInHistory, const QString &replaceId, const QString &resultUri)
{
    return d_ptr->sendState("markCompleted", QVariantList() << showInHistory << replaceId << resultUri);
}

bool Transfer::markFailure(const QString &headerMessage, const QString &description)
{
    return d_ptr->sendState("setNonRepairableError", QVariantList() << headerMessage << description);
}

bool Transfer::markRepairableFailure(const QString &headerMessage, const QString &description, const QString &actionName)
{
    return d_ptr->sendState("setRepairableError", QVariantList() << headerMessage << description << actionName);
}

bool Transfer::markCancelFailed(const QString &message)
{
    return d_ptr->send("cancelFailed", QVariantList() << message);
}

void Transfer::tuiLaunched()
{
    QMap<QByteArray, QVariantList>::const_iterator it = d_ptr->values.constBegin();
    for (; it != d_ptr->values.constEnd(); ++it)
        d_ptr->send(it.key(), it.value());
    if (!d_ptr->state.first.isEmpty())
        d_ptr->send(d_ptr->state.first, d_ptr->state.second);
    d_ptr->send("setProgress", QVariantList() << d_ptr->progress);
}

void Transfer::cancelSlot()
{
    emit cancel();
}

void Transfer::startSlot()
{
    emit start();
}

void Transfer::pauseSlot()
{
    emit pause();
}

void Transfer::errorRepairSlot()
{
    emit repairError();
}

void Transfer::sendLastProgress()
{
    if (!d_ptr->pending)
        d_ptr->send("setProgress", QVariantList() << d_ptr->progress);
}

}

#include "tuiclient.moc"
