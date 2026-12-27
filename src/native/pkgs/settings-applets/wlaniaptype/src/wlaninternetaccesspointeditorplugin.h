#ifndef WLANINTERNETACCESSPOINTEDITORPLUGIN_H
#define WLANINTERNETACCESSPOINTEDITORPLUGIN_H

#include <QVariant>
#include "internetaccesspointeditorinterface.h"

namespace ConnUi {

class InternetAccessPoint;
class PropertyEditorManager;
class WlanConnectionSettingWidget;

class WlanInternetAccessPointEditorPlugin : public InternetAccessPointEditorInterface
{
    Q_OBJECT

public:
    explicit WlanInternetAccessPointEditorPlugin(InternetAccessPoint *accessPoint);

    virtual QString editorTitle();
    virtual MWidget *editorWidget(MWidget *parent) const;
    virtual QList<MWidget *> advancedSettingsEditorWidgets(MWidget *parent) const;
    virtual ValidationResult validate(bool silent, bool checkWepKeys) const;
    virtual ValidationResult validateAdvancedSettings(bool silent) const;
    virtual bool mandatoryValuesProvided() const;

public slots:
    virtual void saveChanges();

private slots:
    void managerPropertyChanged(const QString &property);
    void widgetDestroyed();
    void restorePropertyBackup();

private:
    ValidationResult validateName(const QVariantMap &properties, bool silent) const;
    ValidationResult validateSsid(const QVariantMap &properties, bool silent) const;
    ValidationResult validateWpaPsk(const QVariantMap &properties, bool silent) const;
    ValidationResult validateWepKeys(const QVariantMap &properties, bool silent, bool skipDefaultKey) const;
    ValidationResult validationError(const QString &text, bool silent, const QString &property) const;

    InternetAccessPoint *accessPoint;
    PropertyEditorManager *manager;
    mutable WlanConnectionSettingWidget *widget;
    mutable QVariantMap backup;    // values from before the advanced settings were opened
    bool mandatoryProvided;
};

}

#endif
