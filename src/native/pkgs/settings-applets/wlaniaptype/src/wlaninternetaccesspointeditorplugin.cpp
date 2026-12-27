#include "wlaninternetaccesspointeditorplugin.h"
#include "eapeditwidget.h"
#include "internetaccesspoint.h"
#include "otheradvancedsettingswidget.h"
#include "propertyeditormanager.h"
#include "wepkeyseditwidget.h"
#include "wlanconnectionsettingwidget.h"
#include "wlanproperties.h"
#include "wlansecurity.h"
#include "wlanwpaeap.h"
#include <simpleinformationbanner.h>
#include <QRegExp>

namespace ConnUi {

static const int BannerTime = 3000;

static const char *const EditedProperties[] = {
    "name", "wlan_ssid", "type", "wlan_hidden", "wlan_security",
    "wlan_wepkey1", "wlan_wepkey2", "wlan_wepkey3", "wlan_wepkey4", "wlan_wepdefkey",
    "autoconnect", "wapi_key_type", "EAP_wpa_preshared_passphrase", "EAP_wpa_preshared_key",
    "EAP_default_type", "PEAP_tunneled_eap_type",
    "EAP_MSCHAPV2_username", "EAP_MSCHAPV2_password", "EAP_MSCHAPV2_password_prompt",
    "EAP_GTC_identity", "EAP_GTC_passcode", "EAP_TLS_PEAP_client_certificate_file",
    "EAP_use_manual_username", "EAP_manual_username",
    "TLS_server_authenticates_client_policy_in_client",
    "wlan_powersave", "wlan_adhoc_channel", "EAP_wpa2_only_mode",
    "WAPI_EC_CS_selected_ca_subject_common_name", "WAPI_EC_CS_selected_client_subject_common_name"
};

static WlanSecurity::Security securityOf(const QVariantMap &properties)
{
    return WlanSecurity::securityFromString(properties.value(WLANProperties::Security).toString());
}

static int defaultWepKey(const QVariantMap &properties)
{
    int index = properties.value(WLANProperties::WepDefaultKeyIndex).toInt();
    return index ? index : 1;
}

WlanInternetAccessPointEditorPlugin::WlanInternetAccessPointEditorPlugin(InternetAccessPoint *iap)
    : accessPoint(iap),
      manager(0),
      widget(0),
      mandatoryProvided(false)
{
    QVariantMap properties;
    if (accessPoint->type() == "WLAN_NEW") {
        properties["name"] = QString();
        properties["wlan_ssid"] = QByteArray();
        properties["type"] = "WLAN_INFRA";
        properties["autoconnect"] = false;
        properties["wlan_security"] = "NONE";
        properties["wlan_wepdefkey"] = 1;
    } else {
        properties["autoconnect"] = false;
        for (uint i = 0; i < sizeof(EditedProperties) / sizeof(*EditedProperties); ++i) {
            QVariant value = accessPoint->property(QString(EditedProperties[i]));
            if (value.isValid())
                properties[EditedProperties[i]] = value;
        }
    }
    manager = new PropertyEditorManager(properties, this);
    connect(manager, SIGNAL(propertyChanged(QString)), this, SLOT(managerPropertyChanged(QString)));
    managerPropertyChanged("name");
}

QString WlanInternetAccessPointEditorPlugin::editorTitle()
{
    return qtTrId("qtn_conn_edit_wlan");
}

MWidget *WlanInternetAccessPointEditorPlugin::editorWidget(MWidget *parent) const
{
    widget = new WlanConnectionSettingWidget(accessPoint, manager, parent);
    connect(widget, SIGNAL(destroyed()), this, SLOT(widgetDestroyed()));
    connect(widget, SIGNAL(forgetButtonClicked()), this, SIGNAL(forgetActivated()));
    connect(widget, SIGNAL(advancedButtonClicked()), this, SIGNAL(advancedSettingsActivated()));
    return widget;
}

void WlanInternetAccessPointEditorPlugin::widgetDestroyed()
{
    widget = 0;
}

QList<MWidget *> WlanInternetAccessPointEditorPlugin::advancedSettingsEditorWidgets(MWidget *parent) const
{
    WlanSecurity::Security security = widget ? securityOf(widget->properties())
                                             : WlanSecurity::securityFromIap(*accessPoint);
    QList<MWidget *> widgets;
    if (security == WlanSecurity::Wep)
        widgets.append(new WepKeysEditWidget(manager, parent));
    else if (security == WlanSecurity::WpaEap)
        widgets.append(new EapEditWidget(manager, parent));

    OtherAdvancedSettingsWidget *other = new OtherAdvancedSettingsWidget(manager, parent);
    if (other->hasSettings())
        widgets.append(other);
    else
        delete other;

    if (!widgets.isEmpty()) {
        backup = manager->properties();
        connect(widgets.first(), SIGNAL(destroyed(QObject*)), this, SLOT(restorePropertyBackup()));
    }
    return widgets;
}

// saveChanges() clears the backup, so this only undoes changes that were not saved.
void WlanInternetAccessPointEditorPlugin::restorePropertyBackup()
{
    QVariantMap saved = backup;
    foreach (const QString &property, saved.keys())
        manager->setPropertyValueWithNotification(property, saved[property]);
}

void WlanInternetAccessPointEditorPlugin::managerPropertyChanged(const QString &property)
{
    QVariantMap properties = manager->properties();
    QStringList mandatory;
    mandatory << WLANProperties::Name << WLANProperties::Ssid;
    WlanSecurity::Security security = securityOf(properties);
    if (security == WlanSecurity::WpaPsk)
        mandatory << WLANProperties::EapWpaPassphrase;
    else if (security == WlanSecurity::Wep)
        mandatory << QString("wlan_wepkey%1").arg(defaultWepKey(properties));

    if (property != WLANProperties::WepDefaultKeyIndex && property != WLANProperties::Security
        && !mandatory.contains(property))
        return;

    mandatoryProvided = true;
    foreach (const QString &key, mandatory) {
        if (properties.value(key).toString().isEmpty())
            mandatoryProvided = false;
    }
    emit mandatoryValuesProvidedChanged(mandatoryValuesProvided());
}

bool WlanInternetAccessPointEditorPlugin::mandatoryValuesProvided() const
{
    return mandatoryProvided;
}

void WlanInternetAccessPointEditorPlugin::saveChanges()
{
    backup.clear();
    QVariantMap properties = manager->properties();
    if (properties.value(WLANProperties::Type).toString() != accessPoint->type())
        accessPoint->disconnect();

    WlanWpaEap eap;
    eap.cleanProperties(properties);
    if (!eap.isAutoConnectable(properties))
        properties["autoconnect"] = false;
    accessPoint->setProperties(properties);
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validate(bool silent, bool checkWepKeys) const
{
    QVariantMap properties = manager->properties();
    ValidationResult result = validateName(properties, silent);
    if (result == Valid)
        result = validateSsid(properties, silent);
    if (result != Valid)
        return result;

    WlanSecurity::Security security = securityOf(properties);
    if (security == WlanSecurity::Wep && checkWepKeys)
        return validateWepKeys(properties, silent, false);
    if (security == WlanSecurity::WpaPsk)
        return validateWpaPsk(properties, silent);
    return Valid;
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validateAdvancedSettings(bool silent) const
{
    QVariantMap properties = manager->properties();
    return securityOf(properties) == WlanSecurity::Wep ? validateWepKeys(properties, silent, true) : Valid;
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validateName(const QVariantMap &properties, bool silent) const
{
    if (!properties.value(WLANProperties::Name).toString().trimmed().isEmpty())
        return Valid;
    return validationError(qtTrId("qtn_conn_error_ic_empty_name"), silent, WLANProperties::Name);
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validateSsid(const QVariantMap &properties, bool silent) const
{
    if (!properties.value(WLANProperties::Ssid).toString().isEmpty())
        return Valid;
    return validationError(qtTrId("qtn_conn_error_enter_ssid"), silent, WLANProperties::Ssid);
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validateWpaPsk(const QVariantMap &properties, bool silent) const
{
    if (properties.value(WLANProperties::EapWpaPassphrase).toString().length() >= 8
        || properties.value(WLANProperties::EapWpaKey).toString().length() >= 8)
        return Valid;
    return validationError(qtTrId("qtn_conn_error_at_least_8_chars"), silent, WLANProperties::EapWpaPassphrase);
}

// A key is 5 or 13 characters, or 10 or 26 hexadecimal digits. Only the default key must be set.
InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validateWepKeys(const QVariantMap &properties, bool silent,
                                                     bool skipDefaultKey) const
{
    int defaultKey = defaultWepKey(properties);
    QStringList keys;
    keys << WLANProperties::WepKey1 << WLANProperties::WepKey2 << WLANProperties::WepKey3 << WLANProperties::WepKey4;
    for (int i = 0; i < keys.size(); ++i) {
        bool isDefault = i + 1 == defaultKey;
        if (isDefault && skipDefaultKey)
            continue;
        QString key = properties.value(keys[i]).toString();
        int length = key.length();
        if (length == 5 || length == 13 || (length == 0 && !isDefault))
            continue;
        if (length != 10 && length != 26)
            return validationError(qtTrId("qtn_conn_error_invalid_wep_length"), silent, keys[i]);
        if (key.contains(QRegExp("[^0-9a-fA-F]")))
            return validationError(qtTrId("qtn_conn_error_invalid_chars_wep"), silent, keys[i]);
    }
    return Valid;
}

InternetAccessPointEditorInterface::ValidationResult
WlanInternetAccessPointEditorPlugin::validationError(const QString &text, bool silent, const QString &property) const
{
    if (silent)
        return CannotSave;
    SimpleInformationBanner::show(text, BannerTime);
    MWidget *editor = manager->widgetForProperty(property);
    if (editor)
        editor->setFocus(Qt::OtherFocusReason);
    return Invalid;
}

}
