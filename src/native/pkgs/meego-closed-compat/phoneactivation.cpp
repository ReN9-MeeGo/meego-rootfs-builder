// libphoneactivation: Nokia's registration service is gone, so nothing is ever sent.
// phoneactivation.h leaves out the signal and the slot that the page connects to, so the classes are declared again here.
#include <QObject>
#include <QString>
#include <QtDebug>

class CherrySmsEngine
{
public:
    enum SignupInfo { SignupInfo3 = 3 };
};

class Q_DECL_EXPORT PhoneActivation : public QObject
{
    Q_OBJECT

public:
    explicit PhoneActivation(QObject *parent = 0);
    bool isSubscribed();
    void setMyNokiaAccepted(bool accepted);
    void subscribe(CherrySmsEngine::SignupInfo info, QString text);
    void unsubscribe();

signals:
    void finished(bool success, QString message);

private:
    void fail(const char *what);
};

class Q_DECL_EXPORT PACustomization : public QObject
{
    Q_OBJECT

public:
    static PACustomization *instance();
    bool isMyNokiaSupported();

public slots:
    void simChanged() {}
};

PhoneActivation::PhoneActivation(QObject *parent) : QObject(parent)
{
}

void PhoneActivation::fail(const char *what)
{
    qWarning("libphoneactivation: %s is not available", what);
    emit finished(false, QString());
}

bool PhoneActivation::isSubscribed()
{
    return false;
}

void PhoneActivation::setMyNokiaAccepted(bool)
{
}

void PhoneActivation::subscribe(CherrySmsEngine::SignupInfo, QString)
{
    fail("subscribe");
}

void PhoneActivation::unsubscribe()
{
    fail("unsubscribe");
}

PACustomization *PACustomization::instance()
{
    static PACustomization *self = new PACustomization;
    return self;
}

// This hides the My Nokia page.
bool PACustomization::isMyNokiaSupported()
{
    return false;
}

#include "phoneactivation.moc"
