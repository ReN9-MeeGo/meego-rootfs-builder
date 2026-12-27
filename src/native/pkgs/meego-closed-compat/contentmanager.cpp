// libcontentmanager: an empty sheet with a cancel button; there is no list of the user's music yet.
#include <ContentItemsSheet.h>
#include <MBasicSheetHeader>
#include <QAction>
#include <QtDebug>

ContentItemsSheet::ContentItemsSheet() : d_ptr(0)
{
    qWarning("libcontentmanager: ContentItemsSheet is not available");
    MBasicSheetHeader *header = new MBasicSheetHeader;
    QAction *cancel = new QAction(qtTrId("qtn_comm_cancel"), header);
    connect(cancel, SIGNAL(triggered()), this, SLOT(dismiss()));
    header->setNegativeAction(cancel);
    setHeaderWidget(header);
}

ContentItemsSheet::~ContentItemsSheet()
{
}

void ContentItemsSheet::initialize(QStringList &, bool)
{
}

void ContentItemsSheet::setInvertedLayout(bool)
{
}

void ContentItemsSheet::setContentTypes(const QStringList &)
{
}
