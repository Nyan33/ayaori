// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QApplication>
#include <QScreen>

int main(int argc,char** argv){
    QApplication app(argc,argv);
    app.setOrganizationName("Ayaori");
    app.setApplicationName("Ayaori Studio");
    ui::style();
    auto args=app.arguments();
    if(args.value(1)=="--smoke")return ui::smoke(args.value(2));
    ui::Window w;
    if(!args.value(1).isEmpty())w.openFile(args.value(1));
    QSize screen=app.primaryScreen()->availableSize();
    w.resize(QSize(1440,900).boundedTo(screen-QSize(48,72)));
    w.show();
    return app.exec();
}
