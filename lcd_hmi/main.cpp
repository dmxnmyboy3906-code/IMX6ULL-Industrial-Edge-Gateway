#include "mainwindow.h"
#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QFile>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // 嵌入式系统未必自带中文字体；如已自行安装，可从这里加载。
    // 不提供字体文件，避免版权和体积问题。
    const QString fontFile = "/home/project/fonts/chinese.ttf";
    if (QFile::exists(fontFile)) {
        int id = QFontDatabase::addApplicationFont(fontFile);
        if (id >= 0) {
            QStringList families = QFontDatabase::applicationFontFamilies(id);
            if (!families.isEmpty()) app.setFont(QFont(families.first(), 12));
        }
    }

    MainWindow window;
    window.showFullScreen();  // 1024x600 LCD，不需要另开系统窗口
    return app.exec();       // Qt 事件循环负责触摸点击、UDP、定时器与画面刷新
}
