// libdevicelock: most of the class is in Nokia's header.
#include <devicelockif.h>

namespace DeviceLock
{

DeviceLockIf::DeviceLockIf(QObject *parent)
    : QDBusAbstractInterface(DEVLOCK_SERVICE, DEVLOCK_PATH, staticInterfaceName(), QDBusConnection::systemBus(), parent)
{
    DeviceLockEnums::registerLockEnumerations();
    qDBusRegisterMetaType<ProvisioningSettingsMap>();
    connect(this, SIGNAL(settingsChanged(QByteArray)), this, SLOT(handleSettingsChanged(QByteArray)));
}

DeviceLockIf::~DeviceLockIf()
{
}

// The settings are a compressed QVariantHash.
void DeviceLockIf::handleSettingsChanged(const QByteArray &settings)
{
    QByteArray data = qUncompress(settings);
    QDataStream stream(data);
    QVariantHash hash;
    stream >> hash;
    if (stream.status() != QDataStream::Ok)
        qWarning("libdevicelock: bad settings");
    else
        emit settingsChanged(hash);
}

}
