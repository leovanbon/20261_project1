#include "gui/main_window.hpp"

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Mini Archive Manager"));
    QApplication::setPalette(marc::readableSelection(QApplication::palette()));
    marc::MainWindow window;
    window.show();
    return application.exec();
}
