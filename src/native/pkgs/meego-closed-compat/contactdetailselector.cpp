// Not reached while the contact picker does nothing. contactpicker.h leaves out Q_OBJECT,
// but the pages connect to the signal, so the class is declared again here.
#include <MDialog>
#include <QContact>
#include <QContactDetail>
#include <QtDebug>

using namespace QtMobility;

class Q_DECL_EXPORT ContactDetailSelector : public MDialog
{
    Q_OBJECT

public:
    enum SelectionMode { SingleSelection = 0 };
    ContactDetailSelector(const QtMobility::QContact &contact, const QList<QtMobility::QContactDetail> &details, SelectionMode mode);
    virtual ~ContactDetailSelector();

signals:
    void detailsSelected(const QList<QContactDetail> &details);

private:
    void *d_ptr;
};

ContactDetailSelector::ContactDetailSelector(const QtMobility::QContact &, const QList<QtMobility::QContactDetail> &, SelectionMode)
    : MDialog(QString(), M::CancelButton), d_ptr(0)
{
    qWarning("libcontactswidgets: ContactDetailSelector is not available");
}

ContactDetailSelector::~ContactDetailSelector()
{
}

#include "contactdetailselector.moc"
