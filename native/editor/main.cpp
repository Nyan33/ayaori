// SPDX-License-Identifier: GPL-3.0-only
#include "studio.hpp"
int main(int argc,char** argv) try {
    QApplication app(argc,argv);
    auto args=app.arguments();
    ay::check(args.size()==3,"usage: ay-studio /path/Name.ayplug trusted-binary-sha256");
    ay::Module module(ay::ui::filePath(args[1]),args[2].toStdString());
    ay::ui::Studio window(module);window.show();
    return app.exec();
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
