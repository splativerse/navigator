#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

// Session files share a home identity regardless of the current browse scope.
// Preserve the original session.json key, including the seed/file distinction.
namespace session_storage {
inline QString digest(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}

inline QString revision(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

inline QString sourceId(const QByteArray& bytes, const QString& seed, const QStringList& parts) {
    const auto source = bytes.isEmpty() ? "seed:" + seed.toUtf8() : "system:" + bytes;
    if (parts.isEmpty()) return digest(source);
    const auto selection = QJsonDocument(QJsonArray::fromStringList(parts)).toJson(QJsonDocument::Compact);
    return digest("parts:" + selection + '\0' + source);
}

inline QString directory(const QString& settings, const QString& profile, const QString& reality) {
    return QDir(settings).filePath("sessions/" + digest(profile.toUtf8()+'\0'+reality.toUtf8()));
}
}
