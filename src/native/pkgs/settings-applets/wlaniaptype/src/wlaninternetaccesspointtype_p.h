#ifndef WLANINTERNETACCESSPOINTTYPE_P_H
#define WLANINTERNETACCESSPOINTTYPE_P_H

#include <QEventLoop>
#include <QObject>
#include <QPointer>
#include <QVariant>
#include "internetaccesspoint.h"

namespace ConnUi {

class WifiProtectedSetupProcess;
class WifiProtectedSetupSheet;

// Fields of a scan result: service id, service attributes, service type, network type, attributes, id
struct WlanData
{
    explicit WlanData(const QList<QVariant> &data);

    bool valid;
    QString type;
    uint attributes;
    QByteArray ssid;    // may end with a zero byte
};

class WLANInternetAccessPointTypePrivate : public QObject
{
    Q_OBJECT

public:
    explicit WLANInternetAccessPointTypePrivate(QObject *parent);

    InternetAccessPoint createInternetAccessPoint(const QList<QVariant> &data);

private slots:
    void wpsProcessFinished();
    void wpsProcessError(QString message);
    void ssidError(const QString &message);
    void ssidFound(uint capabilities);
    void ssidScanTimeout();

private:
    bool askSecurity(uint capability, const QString &name, QVariantMap &properties);
    QString handleHiddenWlan();
    bool handleWPS(const QList<QVariant> &data, const QVariantMap &properties);

    QEventLoop eventLoop;
    uint capabilities;
    WifiProtectedSetupProcess *wpsProcess;
    QPointer<WifiProtectedSetupSheet> wpsSheet;
    InternetAccessPoint *wpsAccessPoint;
    bool wpsSkipped;
};

}

#endif
