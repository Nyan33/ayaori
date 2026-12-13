// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QApplication>
#include <QScreen>

int main(int argc,char** argv){
    QApplication app(argc,argv);
    app.setOrganizationName("Ayaori");
    app.setApplicationName("Ayaori Studio");
    QIcon mark(":/studio/ayaori.png");
    mark.addFile(":/studio/ayaori-16.png",QSize(16,16));
    mark.addFile(":/studio/ayaori-32.png",QSize(32,32));
    app.setWindowIcon(mark);
    ui::style();
    auto args=app.arguments();
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(args.value(1)=="--smoke-slides")return ui::slidesSmoke(args.value(2));
#endif
    if(args.value(1)=="--smoke-vst")return ui::vstSmoke(args.value(2),args.value(3),args.value(4));
    if(args.value(1)=="--smoke-kinu")return ui::kinuSmoke(args.value(2));
    if(args.value(1)=="--smoke-library")return ui::librarySmoke(args.value(2));
    if(args.value(1)=="--smoke-fx")return ui::fxSmoke(args.value(2));
    if(args.value(1)=="--smoke")return ui::smoke(args.value(2));
    ui::Window w;
    if(!args.value(1).isEmpty())w.openFile(args.value(1));
    QSize screen=app.primaryScreen()->availableSize();
    w.resize(QSize(1440,900).boundedTo(screen-QSize(48,72)));
    w.show();
    return app.exec();
}
