// Smallest libmeegotouch app that needs the theme daemon, mlocale and X properties.
#include <MApplication>
#include <MApplicationWindow>
#include <MApplicationPage>
#include <MButton>
#include <MLabel>
#include <MSlider>
#include <MLocale>
#include <MCalendar>
#include <QGraphicsLinearLayout>

int main(int argc, char **argv)
{
    MApplication app(argc, argv);
    MApplicationWindow window;
    MApplicationPage page;
    page.setTitle("arm64 hello");
    QGraphicsLinearLayout *l = new QGraphicsLinearLayout(Qt::Vertical);
    page.centralWidget()->setLayout(l);
    MCalendar cal;
    cal.setDate(2012, 3, 21);
    MLocale loc("en_GB");
    l->addItem(new MLabel(loc.formatDateTime(cal, MLocale::DateFull, MLocale::TimeNone)));
    l->addItem(new MButton("Native button"));
    MSlider *s = new MSlider;
    s->setRange(0, 100);
    s->setValue(60);
    l->addItem(s);
    l->addStretch();
    window.show();
    page.appear(&window);
    return app.exec();
}
