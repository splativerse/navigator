#include "session_programs.h"
#include "session_pose.h"
#include "coordinates.h"
#include "provider_job.h"
#include "terrain_offer.h"
#include <numbers>

namespace {
// Suppress pose jitter without having the host duplicate the provider's
// cube partition. Wrap longitude naturally, including at the poles.
bool moved(const Coordinates& a, const Coordinates& b, double radius) {
    constexpr auto half = std::numbers::pi / 360.;
    const auto x = std::sin((b.latitude-a.latitude)*half);
    const auto z = std::sin((b.longitude-a.longitude)*half);
    const auto h = x*x + z*z*std::cos(2*a.latitude*half)*std::cos(2*b.latitude*half);
    return 2*radius*std::sqrt(std::max(0.,h)) > 10000;
}
}

void SessionPrograms::pollSurvey(Line& line, Ray& ray, const SessionPose& session) {
    auto& visit = line.surveyVisit;
    if (stopping || worker || awaitingFrame || !held.isEmpty() || runner.active() ||
        line.upgrading || visit.source.isEmpty() || line.world.visitId != visit.source ||
        !line.startup.isEmpty() || line.preview || line.playback.running() || !line.attached.isEmpty() ||
        !line.clockBlocked().isEmpty() || !ray.shows(line.world.file) || !Ray::knows("scene-view")) return;
    const auto pose = session.current()["pose"].toObject();
    const auto prior = std::exchange(previousPose,pose);
    if (pose["scene"] != line.world.file || !terrain_offer::high(line.world.datum,pose) ||
        !terrain_offer::held(prior,pose)) return;

    const auto at = Coordinates::read(visit.target);
    if (!at || !pose["latitudeDeg"].isDouble() || !pose["longitudeDeg"].isDouble()) return;
    const Coordinates here{pose["latitudeDeg"].toDouble(),pose["longitudeDeg"].toDouble(),true};
    const bool retarget = moved(*at,here,line.world.datum.referenceRadiusM);
    if (!retarget) {
        if (visit.request.isEmpty()) return;
        const auto expected = terrain_offer::ready(visit.request);
        if (expected.isEmpty()) return;
        const auto actual = terrain_offer::read("request.json");
        if (actual["requestId"] != visit.request) return;
        if (terrain_offer::complete(expected,actual)) {
            // A warm visit is already showing this revision. For a cold
            // visit only commit the candidate bound to this exact receipt.
            if (!visit.prepared || visit.prepared->ground == line.world.ground) {
                visit.request.clear();
                visit.prepared.reset();
            } else if (ray.upgrade(visit.prepared->file,line.world.datum,visit.prepared->datum,pose)) {
                line.upgrading = std::exchange(visit.prepared,{});
                visit.request.clear();
            }
            return;
        }
    }

    // A new observer footprint may itself hit a cold cache. Keep the
    // displayed world and its pins until all requested fields are ready.
    const auto target = retarget ? here.text() : visit.target;
    auto job = std::make_shared<ProviderJob>(line,QStringList{"survey-refresh"},QJsonObject{});
    cancelled = false;
    worker.reset(QThread::create([job,target] { job->prepareUpgrade(target); }));
    QObject::connect(worker.get(), &QThread::finished, worker.get(),
        [this,&line,job,target] {
        worker->wait();
        worker.release()->deleteLater();
        auto candidate = job->takeUpgrade();
        auto& visit = line.surveyVisit;
        visit.target = target;
        visit.request.clear();
        visit.prepared.reset();
        if (!cancelled && !stopping && !candidate.file.isEmpty() && !candidate.visitId.isEmpty() &&
            visit.source == line.world.visitId && candidate.visitId == terrain_offer::visit()) {
            visit.request = candidate.visitId;
            visit.prepared = std::move(candidate);
        } else if (!cancelled) {
            line.ray->said("Terrain preparation failed. The active scene is unchanged.");
        }
        runner.resume();
        drain(line);
        finished();
    }, Qt::QueuedConnection);
    worker->start();
}
