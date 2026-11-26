#include "oscilloscopewidget.h"

#include <QApplication>

using namespace Qt::StringLiterals;

int main(int argc, char* argv[])
{
    QApplication app{argc, argv};

    QApplication::setOrganizationName(u"Oscillate"_s);
    QApplication::setApplicationName(u"Oscilloscope"_s);

    // The extracted "View > Visualisations > Oscilloscope" action opens this
    // widget in its own separate window.
    auto* oscilloscope = new OscilloscopeWidget{};
    oscilloscope->showStandaloneWindow(QObject::tr("Oscilloscope"), u"Oscilloscope/WindowState"_s);

    return app.exec();
}
