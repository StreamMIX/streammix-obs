#pragma once

#include "segmenter.hpp"
#include "track-list.hpp"

#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct Request {
	const char *method;
	std::string path;
	const char *contentType;
	/** Vide pour une simple lecture. */
	std::shared_ptr<const std::vector<uint8_t>> body;
};

struct Response {
	/** Code HTTP, ou 0 si le serveur n'a pas répondu. */
	int status = 0;
	std::string body;
};

/**
 * Annonce les pistes au serveur, et n'envoie le son que si un viewer écoute.
 * Les dernières secondes sont gardées : elles servent au premier viewer, et après une coupure.
 */
class Publisher {
public:
	using Clock = std::chrono::steady_clock;
	using Transport = std::function<Response(const Request &)>;

	/**
	 * `Refused` : la clé est fausse ou révoquée, il ne sert à rien de réessayer.
	 * `TooManyTracks` : réessaie, car le streamer peut obtenir plus de pistes entre-temps.
	 */
	enum class State { Connecting, Online, Unreachable, Refused, TooManyTracks };

	static constexpr size_t MAX_BACKLOG = 15;

	explicit Publisher(Transport transport) : transport(std::move(transport)) {}

	void setTracks(std::vector<Track> tracks);
	/** N'attend jamais le réseau. */
	void push(uint32_t sequence, SegmentBody body);

	/**
	 * Fait au plus une requête, et renvoie le délai avant le prochain appel. Peut attendre le
	 * réseau : à appeler depuis un thread dédié.
	 */
	std::chrono::milliseconds step(Clock::time_point now);

	State state() const;
	/** Explication du serveur, si l'état est `TooManyTracks`. */
	std::string refusal() const;

	/** Nombre de pistes permis par le serveur, ou 0 s'il est inconnu. Attend le réseau. */
	static int fetchTrackLimit(const Transport &transport);

private:
	struct Queued {
		uint32_t sequence;
		std::shared_ptr<const SegmentBody> body;
	};

	void fail(Clock::time_point now);

	const Transport transport;
	mutable std::mutex mutex;
	std::vector<Track> tracks;
	/** Change avec les pistes : la réponse à une requête précédente ne compte plus. */
	unsigned generation = 0;
	std::deque<Queued> queue;
	State current = State::Connecting;
	std::string refusalMessage;
	bool listening = false;
	bool mustAnnounce = true;
	Clock::time_point announcedAt;
	Clock::time_point retryAt;
	std::chrono::milliseconds retryDelay{0};
};
