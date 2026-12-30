#include "publisher.hpp"

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using State = Publisher::State;

/** Faux serveur, avec une horloge que le test fait avancer. */
struct Server {
	int announceStatus = 200;
	int segmentStatus = 204;
	bool listening = false;
	std::vector<std::string> requests;
	std::string announced;
	std::string refusal;
	std::function<void()> during = [] {
	};
	Publisher::Clock::time_point now{1h};

	Publisher publisher{[this](const Request &request) -> Response {
		requests.push_back(std::string(request.method) + " " + request.path);
		during();
		if (request.path != "/publish")
			return {segmentStatus, ""};
		if (announceStatus == 403)
			return {403, refusal};
		announced.assign(request.body->begin(), request.body->end());
		return {announceStatus, listening ? "{\"listening\":true}" : "{\"listening\":false}"};
	}};

	void run(std::chrono::milliseconds duration)
	{
		const auto end = now + duration;
		while (now < end)
			now += std::min<Publisher::Clock::duration>(std::max(publisher.step(now), 1ms), end - now);
	}
	size_t count(const std::string &request) const { return std::count(requests.begin(), requests.end(), request); }
};

static const std::vector<Track> TRACKS{{"a", "Voix", {}}, {"b", "Jeu", {}}};

TEST_CASE("Sans auditeur, annonce les pistes mais n'envoie aucun son")
{
	Server server;
	server.publisher.setTracks(TRACKS);
	for (uint32_t i = 1; i <= 10; i++) {
		server.publisher.push(i, {1});
		server.run(1s);
	}
	CHECK(server.announced == R"({"tracks":[{"id":"a","name":"Voix"},{"id":"b","name":"Jeu"}]})");
	CHECK(server.requests.size() == server.count("PUT /publish"));
	CHECK(server.requests.size() <= 6);
	CHECK(server.publisher.state() == State::Online);
}

TEST_CASE("Au premier auditeur, envoie les dernières secondes puis la suite")
{
	Server server;
	server.publisher.setTracks(TRACKS);
	for (uint32_t i = 1; i <= 20; i++)
		server.publisher.push(i, {1});
	server.run(1s);
	server.listening = true;
	server.run(3s);
	// Seulement les 15 dernières, dans l'ordre et une seule fois.
	CHECK(server.count("POST /publish/5") == 0);
	for (int i = 6; i <= 20; i++)
		CHECK(server.count("POST /publish/" + std::to_string(i)) == 1);
	server.publisher.push(21, {1});
	server.run(100ms);
	CHECK(server.count("POST /publish/21") == 1);
}

TEST_CASE("Serveur en panne : réessaie de moins en moins souvent, puis rattrape")
{
	Server server;
	server.listening = true;
	server.publisher.setTracks(TRACKS);
	server.run(100ms);
	server.announceStatus = server.segmentStatus = 0;
	server.requests.clear();
	for (uint32_t i = 1; i <= 60; i++) {
		server.publisher.push(i, {1});
		server.run(1s);
	}
	CHECK(server.publisher.state() == State::Unreachable);
	CHECK(server.requests.size() <= 10);

	server.announceStatus = 200;
	server.segmentStatus = 204;
	server.requests.clear();
	server.run(11s);
	CHECK(server.publisher.state() == State::Online);
	CHECK(server.count("POST /publish/45") == 0);
	CHECK(server.count("POST /publish/46") == 1);
	CHECK(server.count("POST /publish/60") == 1);
}

TEST_CASE("Clé refusée : n'insiste pas")
{
	Server server;
	server.announceStatus = 404;
	server.publisher.setTracks(TRACKS);
	server.run(60s);
	CHECK(server.requests.size() == 1);
	CHECK(server.publisher.state() == State::Refused);
}

TEST_CASE("Serveur redémarré : annonce à nouveau les pistes, sans perdre de son")
{
	Server server;
	server.listening = true;
	server.publisher.setTracks(TRACKS);
	server.run(100ms);
	server.requests.clear();
	server.publisher.push(1, {1});
	server.segmentStatus = 409;
	server.during = [&] {
		if (server.requests.back() == "PUT /publish")
			server.segmentStatus = 204;
	};
	server.run(100ms);
	CHECK(server.requests == std::vector<std::string>{"POST /publish/1", "PUT /publish", "POST /publish/1"});
}

TEST_CASE("Un segment refusé n'est pas renvoyé sans fin")
{
	Server server;
	server.listening = true;
	server.segmentStatus = 400;
	server.publisher.setTracks(TRACKS);
	server.publisher.push(1, {1});
	server.run(1s);
	CHECK(server.count("POST /publish/1") == 1);
}

TEST_CASE("Pistes modifiées pendant un envoi : l'ancien son est abandonné")
{
	Server server;
	server.listening = true;
	server.publisher.setTracks(TRACKS);
	server.publisher.push(1, {1});
	server.publisher.push(2, {1});
	server.during = [&] {
		if (server.requests.back() == "POST /publish/1")
			server.publisher.setTracks({{"a", "Voix \"live\"\n", {}}});
	};
	server.run(1s);
	CHECK(server.count("POST /publish/2") == 0);
	CHECK(server.announced == R"({"tracks":[{"id":"a","name":"Voix \"live\"\u000a"}]})");
}

TEST_CASE("Trop de pistes : montre le message du serveur, et reprend si la limite augmente")
{
	Server server;
	server.listening = true;
	server.announceStatus = 403;
	server.refusal = "{\"message\":\"Tu as 4 pistes, 3 au maximum.\"}";
	server.publisher.setTracks(TRACKS);
	for (uint32_t i = 1; i <= 60; i++) {
		server.publisher.push(i, {1});
		server.run(1s);
	}
	CHECK(server.publisher.state() == State::TooManyTracks);
	CHECK(server.publisher.refusal() == "Tu as 4 pistes, 3 au maximum.");
	CHECK(server.requests.size() == server.count("PUT /publish"));
	CHECK(server.requests.size() <= 7);

	server.announceStatus = 200;
	server.run(11s);
	CHECK(server.publisher.state() == State::Online);
	CHECK(server.count("POST /publish/60") == 1);
}

TEST_CASE("Limite de pistes lue sur le serveur, ou inconnue")
{
	const auto limit = [](int status, const char *body) {
		return Publisher::fetchTrackLimit([&](const Request &request) -> Response {
			CHECK(std::string(request.method) == "GET");
			CHECK_FALSE(request.body);
			return {status, body};
		});
	};
	CHECK(limit(200, "{\"maxTracks\":8}") == 8);
	CHECK(limit(200, "{}") == 0);
	CHECK(limit(200, "<html>") == 0);
	CHECK(limit(404, "{\"maxTracks\":8}") == 0);
	CHECK(limit(0, "") == 0);
}
