#pragma once
#include "screen.h"
#include "session_tools.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <cstdio>

// Observe existing session work. Never load a provider to populate the report.
struct StartupReport {
    Screen& screen;
    bool enabled, verbose, interactive;
    bool shown = false;

    void say(QString text) const {
        if (!enabled) return;
        static const QRegularExpression controls("[\\p{Cc}\\p{Cf}]");
        text.replace(controls, " ");
        if (interactive) screen.say(text);
        else fprintf(stderr, "%s\n", qPrintable(text));
    }

    void system(const SessionTools& tools, bool configured) const {
        if (!enabled) return;
        say("System loaded");
        if (!configured) {
            if (verbose) say("Tools · no registry configured");
        } else if (!tools.discoveryError().isEmpty()) {
            say("Tool registration failed · " + tools.discoveryError());
        } else {
            const auto names = tools.names();
            auto message = QString("Tools · %1 registered").arg(names.size());
            if (!names.isEmpty()) message += " · " + names.mid(0, verbose ? -1 : 4).join(", ");
            if (!verbose && names.size() > 4) message += " …";
            say(message);
        }
    }

    void schema(const QString& source, const QJsonObject& data, const QString& error = {}) const {
        if (!enabled) return;
        if (!error.isEmpty() || !data["extensions"].isArray() || !data["providers"].isArray()) {
            say(source + " · " + (error.isEmpty() ? "registration counts unavailable" : error.left(240)));
            return;
        }
        const auto extensions = data["extensions"].toArray();
        const auto providers = data["providers"].toArray();
        say(QString("%1 · %2 r%3 · registered extensions %4, observation providers %5")
            .arg(source, data["module"].toString(), data["version"].toVariant().toString())
            .arg(extensions.size()).arg(providers.size()));
        if (verbose) {
            for (const auto item : extensions)
                say("  extension · " + item.toObject()["name"].toString());
            for (const auto item : providers) {
                const auto provider = item.toObject();
                const auto revision = provider["revision"].toVariant().toString();
                say("  provider · " + provider["name"].toString() +
                    (revision.isEmpty() ? QString() : " · " + revision));
            }
        }
    }
};
