#pragma once

#include "capture.hpp"
#include "http-transport.hpp"
#include "publisher.hpp"

/** Envoi des pistes pendant un stream. */
class Session {
public:
	Session(const std::string &serverUrl, const std::string &key, TrackList trackList, size_t mix);
	/** Peut attendre la fin d'une requête : appeler stop() avant, puis attendre pour détruire. */
	~Session();

	/** État de l'envoi, à montrer au streamer. */
	std::string status() const;

	/** Arrête l'envoi sans attendre. */
	void stop();

private:
	std::string describe(Publisher::State state) const;
	void run();

	HttpTransport transport;
	Publisher publisher;
	std::unique_ptr<Capture> capture;
	std::atomic<bool> stopping{false};
	std::thread network;
};
