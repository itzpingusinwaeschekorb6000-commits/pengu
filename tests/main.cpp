#include <QGuiApplication>

int runPenguTests(int argc, char *argv[]);
int runAccountTests(int argc, char *argv[]);

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    int failed = 0;
    for (auto run : {runPenguTests, runAccountTests})
        failed += run(argc, argv);
    return failed;
}
