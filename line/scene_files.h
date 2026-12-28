#pragma once
#include <QCache>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <unistd.h>

// One private directory per session. Jobs have exclusive use of this cache.
// Ray can still be using a previous file after the index forgets its path.
class SceneFiles {
    int made = 0;
    QCache<QByteArray, QString> recipes{64}, assets{256};
    static QByteArray digest(const QByteArray& data) {
        return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    }
public:
    QString write(const QString& folder, const QString& name, const QJsonObject& files, QString& error) {
        const auto key = digest(QJsonDocument(files).toJson(QJsonDocument::Compact)) + name.toUtf8();
        if (auto hit = recipes.object(key)) return *hit;
        const QDir to(QDir(folder).filePath(QString("scene-%1").arg(++made)));
        if (!to.mkpath(".")) {
            error = to.path() + " cannot be made.";
            return {};
        }
        for (auto it = files.begin(); it != files.end(); ++it) {
            if (it.key().contains('/')) {
                error = "looks names a file in another folder: " + it.key();
                return {};
            }
            QFile next(to.filePath(it.key()));
            const auto text = it.value().toString().toUtf8();
            // Immutable meshes and maps often survive a change of epoch.
            // Share their bytes if the filesystem supports hard links.
            const auto id = text.size() >= 16384 ? digest(text) : QByteArray{};
            if (!id.isEmpty())
                if (auto path = assets.object(id))
                    if (::link(QFile::encodeName(*path), QFile::encodeName(next.fileName())) == 0) continue;
            if (!next.open(QIODevice::WriteOnly | QIODevice::NewOnly) || next.write(text) != text.size() || !next.flush()) {
                error = next.fileName() + ": " + next.errorString();
                return {};
            }
            if (!id.isEmpty()) assets.insert(id, new QString(next.fileName()));
        }
        const auto path = to.filePath(name);
        recipes.insert(key, new QString(path));
        return path;
    }
};
