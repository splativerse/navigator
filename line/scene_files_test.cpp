#include "scene_files.h"
#include <QTemporaryDir>
#include <sys/stat.h>

int main() {
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    SceneFiles index;
    QString error;
    const auto save = [&](int epoch, char variant) {
        return index.write(root.path(), "body.scene", {{"body.scene", QString::number(epoch)},
            {"tree.obj", QString(65536, QChar::fromLatin1(variant))}}, error);
    };
    const auto first = save(0,'a');
    if (first.isEmpty() || first != save(0,'a')) return 2;
    const auto second = save(1,'a');
    if (second.isEmpty() || second == first) return 3;
    const auto asset = [](const QString& scene) { return QFileInfo(scene).dir().filePath("tree.obj"); };
    struct stat a{}, b{};
    if (::stat(QFile::encodeName(asset(first)), &a) || ::stat(QFile::encodeName(asset(second)), &b)) return 4;
    // Hard links are optional on the host filesystem.
    if (a.st_nlink > 1 && a.st_ino != b.st_ino) return 5;
    for (int i=2; i<70; ++i)
        if (save(i,'b').isEmpty()) return 6;
    // Ray can still refer to an earlier file after the recipe leaves memory.
    QFile old(asset(first));
    if (!old.open(QIODevice::ReadOnly) || old.readAll() != QByteArray(65536,'a')) return 7;
    const auto again = save(0,'a');
    if (again.isEmpty() || again == first) return 8;
    if (!index.write(root.path(), "body.scene", {{"../other","leak"}}, error).isEmpty() || error.isEmpty()) return 9;
}
