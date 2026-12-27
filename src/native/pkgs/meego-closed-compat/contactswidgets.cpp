// libcontactswidgets: there is no contacts application yet, so nothing can be picked.
#include <contactpicker.h>
#include <QtDebug>

void ContactsGui::openContactPicker(QObject *, const char *, bool, ContactsPickerFilter::FilterFlags,
                                    ContactsPickerSort::SortOrder, QList<QtMobility::QContactId>)
{
    qWarning("libcontactswidgets: the contact picker is not available");
}
