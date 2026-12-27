#include "wlaninternetaccesspointtype_p.h"
#include "otherconnectionsheet.h"
#include "ssidscanningprocess.h"
#include "wapisheet.h"
#include "wepkeysheet.h"
#include "wifiprotectedsetupprocess.h"
#include "wifiprotectedsetupsheet.h"
#include "wlanproperties.h"
#include "wlansecurity.h"
#include "wlanwpaeap.h"
#include "wpaeapsheet.h"
#include "wpapsksheet.h"
#include "wpsmethodselectionsheet.h"
#include <libicd-network-wlan-dev.h>
#include <mngfclient.h>
#include <QDebug>
#include <QTimer>

namespace ConnUi {

static const int ScanTimeout = 10000;

WlanData::WlanData(const QList<QVariant> &data)
    : valid(false),
      attributes(0)
{
    if (data.size() != 6)
        return;
    type = data[3].toString();
    attributes = data[4].toUInt();
    ssid = data[5].toByteArray();
    valid = type == "WLAN_INFRA" || type == "WLAN_ADHOC" || type == "WLAN_HIDDEN" || type == "WLAN_NEW";
}

// Let the sheet slide out before it is deleted.
static void closeSheet(SimpleSheet *sheet)
{
    if (!sheet)
        return;
    if (sheet->sceneWindowState() == MSceneWindow::Disappeared) {
        sheet->deleteLater();
    } else {
        QObject::connect(sheet, SIGNAL(disappeared()), sheet, SLOT(deleteLater()));
        sheet->disappear();
    }
}

// Shows a sheet until the user closes it; false if it was cancelled or destroyed.
static bool execSheet(const QPointer<SimpleSheet> &sheet)
{
    sheet->exec();
    if (sheet && !sheet->isRejected())
        return true;
    closeSheet(sheet);
    return false;
}

WLANInternetAccessPointTypePrivate::WLANInternetAccessPointTypePrivate(QObject *parent)
    : QObject(parent),
      capabilities(0),
      wpsProcess(0),
      wpsAccessPoint(0),
      wpsSkipped(false)
{
}

InternetAccessPoint WLANInternetAccessPointTypePrivate::createInternetAccessPoint(const QList<QVariant> &networkData)
{
    WlanData wlan(networkData);
    if (!wlan.valid)
        return InternetAccessPoint();

    QList<QVariant> data = networkData;
    QString name = QString::fromUtf8(wlan.ssid.constData());
    QByteArray ssid = wlan.ssid;
    if (ssid.endsWith('\0'))
        ssid.chop(1);

    QVariantMap properties;
    properties[WLANProperties::Ssid] = ssid;
    properties[WLANProperties::Hidden] = false;
    properties[WLANProperties::Security] = WLANProperties::SecurityValueNone;
    properties[WLANProperties::AutoConnect] = false;

    if (wlan.type == "WLAN_HIDDEN") {
        name = handleHiddenWlan();
        if (name.isEmpty())
            return InternetAccessPoint();
        cap2nwattr(capabilities, &wlan.attributes);
        ssid = name.toUtf8();
        properties[WLANProperties::Hidden] = true;
        properties[WLANProperties::Ssid] = ssid;
        wlan.type = "WLAN_INFRA";
        data[3] = wlan.type;
        data[4] = wlan.attributes;
        data[5] = ssid + '\0';
    } else if (wlan.type == "WLAN_NEW") {
        cap2nwattr(capabilities, &wlan.attributes);
        data[4] = wlan.attributes;
    }

    if (wlan.attributes & NWATTR_WPS_MASK) {
        if (!handleWPS(data, properties) && !wpsSkipped)
            return InternetAccessPoint();
        if (wpsAccessPoint)
            return *wpsAccessPoint;
        wlan.attributes &= ~NWATTR_WPS_MASK;
        data[4] = wlan.attributes;
    }

    dbus_uint32_t capability = 0;
    nwattr2cap(wlan.attributes, &capability);
    if (!askSecurity(capability, name, properties))
        return InternetAccessPoint();

    properties[WLANProperties::AutoConnect] = wlan.type != "WLAN_ADHOC" && WlanWpaEap().isAutoConnectable(properties);

    InternetAccessPoint accessPoint(data);
    accessPoint.setProperties(properties);
    return accessPoint;
}

// Asks for the keys the network needs and adds them to the properties.
bool WLANInternetAccessPointTypePrivate::askSecurity(uint capability, const QString &name, QVariantMap &properties)
{
    WlanSecurity::Security security = WlanSecurity::securityFromNetworkCapability(capability);
    switch (security) {
    case WlanSecurity::None:
        properties[WLANProperties::Security] = WLANProperties::SecurityValueNone;
        return true;

    case WlanSecurity::Wep: {
        properties[WLANProperties::Security] = WLANProperties::SecurityValueWep;
        WepKeySheet *sheet = new WepKeySheet(name);
        if (!execSheet(sheet))
            return false;
        properties[WLANProperties::Passphrase] = sheet->wepKey();
        properties[WLANProperties::WepDefaultKeyIndex] = 1;
        closeSheet(sheet);
        return true;
    }

    case WlanSecurity::WpaPsk: {
        properties[WLANProperties::Security] = WLANProperties::SecurityValueWpaPsk;
        WpaPskSheet *sheet = new WpaPskSheet(name);
        if (!execSheet(sheet))
            return false;
        QString key = sheet->wpaPsk();
        if (key.length() == 64)
            properties[WLANProperties::EapWpaKey] = QByteArray::fromHex(key.toAscii());
        else
            properties[WLANProperties::EapWpaPassphrase] = key;
        closeSheet(sheet);
        return true;
    }

    case WlanSecurity::WpaEap: {
        properties[WLANProperties::Security] = WLANProperties::SecurityValueWpaEap;
        WpaEapSheet *sheet = new WpaEapSheet(name);
        if (!execSheet(sheet))
            return false;
        QVariantMap eap = sheet->properties();
        if (eap["EAP_MSCHAPV2_password_prompt"].toBool()) {
            eap["EAP_MSCHAPV2_password"] = "";
            eap["EAP_GTC_passcode"] = "";
        }
        properties.unite(eap);
        closeSheet(sheet);
        return true;
    }

    case WlanSecurity::WapiPsk:
    case WlanSecurity::WapiCertificate: {
        bool certificate = security == WlanSecurity::WapiCertificate;
        properties[WLANProperties::Security] = certificate ? WLANProperties::SecurityValueWapiCert
                                                           : WLANProperties::SecurityValueWapiPsk;
        WapiSheet *sheet = new WapiSheet(name, certificate ? WapiSheet::Certificate : WapiSheet::PreSharedKey);
        if (!execSheet(sheet))
            return false;
        properties.unite(sheet->properties());
        closeSheet(sheet);
        return true;
    }
    }
    qWarning("Unsupported security method: %d", security);
    return false;
}

// Asks for the name of a hidden network until a scan finds it. Empty if cancelled.
QString WLANInternetAccessPointTypePrivate::handleHiddenWlan()
{
    QPointer<OtherConnectionSheet> sheet = new OtherConnectionSheet;
    forever {
        if (!execSheet(sheet.data()))
            return QString();
        QString ssid = sheet->ssid();
        sheet->setProgressIndicatorVisible(true);

        SSIDScanningProcess process(0);
        connect(&process, SIGNAL(found(uint)), this, SLOT(ssidFound(uint)));
        connect(&process, SIGNAL(error(QString)), this, SLOT(ssidError(QString)));
        QTimer timer;
        timer.setSingleShot(true);
        connect(&timer, SIGNAL(timeout()), this, SLOT(ssidScanTimeout()));
        timer.start(ScanTimeout);
        capabilities = 0;
        process.start(ssid);
        eventLoop.exec();

        if (!sheet)
            return QString();
        sheet->setProgressIndicatorVisible(false);
        if (capabilities && !ssid.isEmpty()) {
            closeSheet(sheet);
            return ssid;
        }
        qWarning("capabilities == 0, unable to handle hidden wlan");
    }
}

void WLANInternetAccessPointTypePrivate::ssidFound(uint found)
{
    capabilities = found;
    eventLoop.exit();
}

void WLANInternetAccessPointTypePrivate::ssidError(const QString &message)
{
    qWarning() << "SSID scan error:" << message;
    capabilities = 0;
    eventLoop.exit();
}

void WLANInternetAccessPointTypePrivate::ssidScanTimeout()
{
    capabilities = 0;
    eventLoop.exit();
}

// Wi-Fi Protected Setup. False if it was cancelled or skipped, see wpsSkipped.
bool WLANInternetAccessPointTypePrivate::handleWPS(const QList<QVariant> &data, const QVariantMap &networkProperties)
{
    QVariantMap properties = networkProperties;
    if (wpsProcess) {
        wpsProcess->abort();
        wpsProcess->disconnect();
        wpsProcessFinished();
    }
    wpsAccessPoint = new InternetAccessPoint(data);
    wpsProcess = new WifiProtectedSetupProcess(wpsAccessPoint->id(), 0);
    QString name = QString::fromUtf8(properties[WLANProperties::Ssid].toByteArray().constData());

    QPointer<WpsMethodSelectionSheet> selection = new WpsMethodSelectionSheet(wpsProcess, wpsAccessPoint, name);
    bool accepted = selection->exec();
    wpsSkipped = selection && selection->isSkipped();
    closeSheet(selection);
    if (!accepted || wpsSkipped) {
        wpsProcessFinished();
        return false;
    }

    // EAP type 254 with the vendor id and type of WPS
    QVariantList eapType;
    eapType << 0xfe << 0 << 0x37 << 0x2a << 0 << 0 << 0 << 1;
    properties[WLANProperties::EapDefaultType] = QVariant(eapType);
    properties[WLANProperties::Security] = WLANProperties::SecurityValueWpaEap;

    connect(wpsProcess, SIGNAL(finished()), this, SLOT(wpsProcessFinished()));
    connect(wpsProcess, SIGNAL(error(QString)), this, SLOT(wpsProcessError(QString)));
    wpsSheet = new WifiProtectedSetupSheet(wpsProcess, wpsAccessPoint, name);
    connect(wpsSheet, SIGNAL(rejected()), this, SLOT(wpsProcessFinished()));

    WifiProtectedSetupProcess::Method method = wpsProcess->method();
    if (method == WifiProtectedSetupProcess::PushButtonMethod) {
        accepted = wpsSheet->exec();
        properties[WLANProperties::WpsMethod] = WLANProperties::WpsMethodValuePushButton;
    } else if (method == WifiProtectedSetupProcess::PinMethod) {
        wpsSheet->appearSystemwide(MSceneWindow::KeepWhenDone);
        properties[WLANProperties::WpsMethod] = WLANProperties::WpsMethodValuePin;
    }
    if (wpsAccessPoint)
        wpsAccessPoint->setProperties(properties);
    return accepted;
}

void WLANInternetAccessPointTypePrivate::wpsProcessFinished()
{
    if (wpsAccessPoint) {
        if (!wpsSheet || wpsSheet->isRejected()) {
            wpsAccessPoint->disconnect();
        } else {
            MNGFClient feedback;
            feedback.playEvent("information_snd");
        }
        wpsAccessPoint->deleteLater();
        wpsAccessPoint = 0;
    }
    closeSheet(wpsSheet);
    if (wpsProcess) {
        wpsProcess->deleteLater();
        wpsProcess = 0;
    }
}

void WLANInternetAccessPointTypePrivate::wpsProcessError(QString message)
{
    qWarning() << "Error happened during the wps process: " << message;
    wpsProcessFinished();
}

}
