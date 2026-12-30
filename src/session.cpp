#include "session.hpp"

#include "plugin-support.h"

#include <algorithm>

using namespace std::chrono_literals;

std::string Session::describe(Publisher::State state) const
{
	switch (state) {
	case Publisher::State::Online:
		return "connecté au serveur";
	case Publisher::State::Unreachable:
		return "serveur injoignable, nouvel essai automatique";
	case Publisher::State::Refused:
		return "clé refusée, à remplacer sur le site StreamMix";
	case Publisher::State::TooManyTracks:
		return "pistes refusées. " + publisher.refusal();
	default:
		return "connexion";
	}
}

Session::Session(const std::string &serverUrl, const std::string &key, TrackList trackList, size_t mix)
	: transport(serverUrl, key),
	  publisher([this](const Request &request) { return transport.send(request); }),
	  capture(std::make_unique<Capture>(std::move(trackList), mix, publisher)),
	  network([this] { run(); })
{
}

Session::~Session()
{
	stop();
	network.join();
}

std::string Session::status() const
{
	return describe(publisher.state());
}

void Session::stop()
{
	capture.reset();
	stopping = true;
	transport.cancel();
}

void Session::run()
{
	auto logged = Publisher::State::Connecting;
	while (!stopping) {
		const auto wait = publisher.step(Publisher::Clock::now());
		const auto state = publisher.state();
		if (state != logged && !stopping) {
			obs_log(LOG_INFO, "Pistes : %s", describe(state).c_str());
			logged = state;
		}
		// Par petites attentes, pour s'arrêter vite.
		std::this_thread::sleep_for(std::min<std::chrono::milliseconds>(wait, 50ms));
	}
}
