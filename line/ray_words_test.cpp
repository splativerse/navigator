// Reads what a real Ray has printed (test_ray_commands.txt), and compares typed lines with the JSON that Ray's own table gives for them.
#include "ray_words.h"
#include <QFile>
#include <QJsonDocument>
#include <cstdio>

int main(int argc, char** argv) {
    QFile file(argv[argc - 1]);
    if (!file.open(QIODevice::ReadOnly)) return printf("%s: %s\n", argv[argc - 1], qPrintable(file.errorString())), 1;
    const RayWords words(QString::fromUtf8(file.readAll()));
    int bad = 0;
    const auto check = [&](bool good, const QString& what) {
        if (!good) printf("%s\n", qPrintable(what)), ++bad;
    };
    check(words.names().size() == 54, QString("%1 words").arg(words.names().size()));
    for (const char* name : {"viewpoint", "exposure", "scene", "cancel-export"}) check(words.knows(name), QString(name) + " is missing");
    for (const auto& name : words.names()) check(words.help(name).size() > name.size() + 10, name + " has no help");
    check(!words.knows("(Open,") && words.help("nothing").isEmpty(), "a key is a command");
    check(words.help("turn") == "turn DEGREES\n  Turn the camera on the spot, in degrees to the left. DEGREES is a number from -360 to 360.", words.help("turn"));
    const std::pair<const char*, const char*> lines[]{
        {"turn 90", R"(["turn",90])"},
        {"walk on", R"(["walk",true])"},
        {"stats", R"(["stats"])"},
        {"stride 1 0 0 on", R"(["stride",1,0,0,true])"},
        {"exposure -1", R"(["exposure",-1])"},
        {"exposure -1 off", R"(["exposure",-1,false])"},
        {"exposure camera -1", R"(["exposure","camera",-1])"},
        {"goto 1@43.69,-10.04,500", R"(["goto","1@43.69,-10.04,500"])"},
        {"scene 5", R"(["scene","5"])"},
        {"scene \"two words\"", R"(["scene","two words"])"},
        {"set radius 1.2", R"(["set","radius",1.2])"},
        {"emit 3", R"(["emit","3"])"},
        {"drop ball", R"(["drop","ball"])"},
        {"level-pixels 0 1.5 1 2 .5", R"(["level-pixels",0,1.5,1,2,0.5])"},
        {"export-ply sweep.ply 24 64", R"(["export-ply","sweep.ply",24,64])"},
        {"turn left", R"(["turn","left"])"},
    };
    for (const auto& [typed, json] : lines) {
        const auto [args, wrong] = words.parse(typed);
        const auto is = QJsonDocument(args).toJson(QJsonDocument::Compact);
        check(is == json && wrong.isEmpty(), QString("%1 becomes %2").arg(typed, QString::fromUtf8(is)));
    }
    check(!words.parse("scene \"open").second.isEmpty(), "an open quote is taken");
    // Without a table a line still has a form.
    check(RayWords().empty() && RayWords("ray: Unknown option 'commands'.\n").empty(), "a mistake is taken for a table");
    check(RayWords().parse("turn 90").first == QJsonArray{"turn", 90}, "a line has no form without a table");
    if (!bad) printf("Ray's words are read as Ray prints them.\n");
    return bad ? 1 : 0;
}
