#include "wlaninternetaccesspointtype.h"
#include "wlaninternetaccesspointtype_p.h"
#include "wlaninternetaccesspointeditorplugin.h"
#include "wlanproperties.h"
#include "wlansecurity.h"
#include "wlanwpaeap.h"
#include <connectivitysettings.h>
#include <QtPlugin>

namespace ConnUi {

WLANInternetAccessPointType::WLANInternetAccessPointType(QObject *parent)
    : QObject(parent),
      d_ptr(new WLANInternetAccessPointTypePrivate(this))
{
}

QStringList WLANInternetAccessPointType::types() const
{
    return QStringList() << "WLAN_INFRA" << "WLAN_ADHOC" << "WLAN_HIDDEN" << "WLAN_NEW";
}

QString WLANInternetAccessPointType::securityImageName(const QList<QVariant> &data) const
{
    WlanData wlan(data);
    if (!wlan.valid)
        return QString();

    switch (WlanSecurity::securityFromNetworkAttrs(wlan.attributes)) {
    case WlanSecurity::Wep:
        return "icon-s-wlan-wep";
    case WlanSecurity::WpaPsk:
    case WlanSecurity::WpaEap:
    case WlanSecurity::WapiPsk:
    case WlanSecurity::WapiCertificate:
        return "icon-s-wlan-wpa";
    default:
        return "";
    }
}

QString WLANInternetAccessPointType::bearerImageName(const QList<QVariant> &data, int signalStrength) const
{
    QString type = data.value(3).toString();
    if (signalStrength < 0 || type == "WLAN_HIDDEN" || type == "WLAN_NEW")
        return "icon-m-common-wlan";

    static const char bars[] = { 1, 2, 2, 3, 3, 4, 4, 4, 5, 5, 5 };
    int count = signalStrength < int(sizeof(bars)) ? bars[signalStrength] : 1;
    return QString("icon-m-common-wlan-strength%1").arg(count);
}

ScanResult WLANInternetAccessPointType::filterScanResult(const ScanResult &result) const
{
    WlanData wlan(result.configuration());
    bool named = !wlan.ssid.isEmpty() && wlan.ssid != QByteArray(1, '\0');
    bool lost = !result.isSaved() && result.isFound() && result.signalStrength() < 1;
    return wlan.valid && named && !lost ? ScanResult(result) : ScanResult();
}

bool WLANInternetAccessPointType::initializeInternetAccessPoint(InternetAccessPoint *accessPoint)
{
    QVariantMap defaults;
    defaults["name"] = QString::fromUtf8(accessPoint->property("wlan_ssid").toByteArray().constData());
    accessPoint->setDefaults(defaults);

    QHash<QString, QString> aliases;
    aliases["username"] = "EAP_MSCHAPV2_username";
    aliases["password"] = "EAP_MSCHAPV2_password";
    aliases["ask_password"] = "EAP_MSCHAPV2_password_prompt";
    accessPoint->setPropertyAliases(aliases);
    return true;
}

InternetAccessPoint WLANInternetAccessPointType::createInternetAccessPoint(const QList<QVariant> &data)
{
    return d_ptr->createInternetAccessPoint(data);
}

static InternetAccessPoint placeholder(const char *type, const QString &name)
{
    InternetAccessPoint accessPoint;
    accessPoint.setData(QList<QVariant>() << "" << 0 << "" << type << 0 << name);
    return accessPoint;
}

QList<InternetAccessPoint> WLANInternetAccessPointType::defaultConnections() const
{
    return QList<InternetAccessPoint>()
        << placeholder("WLAN_HIDDEN", qtTrId("qtn_conn_other"))
        << placeholder("WLAN_NEW", qtTrId("qtn_conn_create_new"));
}

InternetAccessPointEditorInterface *WLANInternetAccessPointType::editor(InternetAccessPoint *accessPoint)
{
    return new WlanInternetAccessPointEditorPlugin(accessPoint);
}

bool WLANInternetAccessPointType::isAutoconnectable(const ScanResult &result) const
{
    if (result.networkType() == "WLAN_ADHOC")
        return false;

    ConnectivitySettings settings(ConnectivitySettings::Connection, QString(result.id().constData()));
    QStringList keys;
    keys << WLANProperties::Security << "PEAP_tunneled_eap_type"
         << "EAP_MSCHAPV2_password_prompt" << "EAP_TLS_PEAP_client_certificate_file";
    QVariantMap properties;
    foreach (const QString &key, keys)
        properties[key] = settings.get(key);
    return WlanWpaEap().isAutoConnectable(properties);
}

}

Q_EXPORT_PLUGIN2(wlaniaptype, ConnUi::WLANInternetAccessPointType)
