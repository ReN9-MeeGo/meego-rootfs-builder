#ifndef WLANINTERNETACCESSPOINTTYPE_H
#define WLANINTERNETACCESSPOINTTYPE_H

#include <QObject>
#include "internetaccesspointtypeinterface.h"

namespace ConnUi {

class WLANInternetAccessPointTypePrivate;

class WLANInternetAccessPointType : public QObject, public InternetAccessPointTypeInterface
{
    Q_OBJECT
    Q_INTERFACES(ConnUi::InternetAccessPointTypeInterface)

public:
    explicit WLANInternetAccessPointType(QObject *parent = 0);

    virtual QStringList types() const;
    virtual QString securityImageName(const QList<QVariant> &data) const;
    virtual QString bearerImageName(const QList<QVariant> &data, int signalStrength) const;
    virtual ScanResult filterScanResult(const ScanResult &result) const;
    virtual bool initializeInternetAccessPoint(InternetAccessPoint *accessPoint);
    virtual InternetAccessPoint createInternetAccessPoint(const QList<QVariant> &data);
    virtual QList<InternetAccessPoint> defaultConnections() const;
    virtual InternetAccessPointEditorInterface *editor(InternetAccessPoint *accessPoint);
    virtual bool isAutoconnectable(const ScanResult &result) const;

private:
    WLANInternetAccessPointTypePrivate *d_ptr;
};

}

#endif
