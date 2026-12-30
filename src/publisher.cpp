#include "publisher.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace std::chrono_literals;

static constexpr auto ANNOUNCE_EVERY = 2s;
static constexpr auto IDLE = 50ms;
static constexpr auto MAX_RETRY = 10000ms;

static std::string quote(const std::string &text)
{
	std::string result = "\"";
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			result += '\\';
			result += c;
		} else if (static_cast<unsigned char>(c) < 0x20) {
			char escaped[7];
			snprintf(escaped, sizeof(escaped), "\\u%04x", c);
			result += escaped;
		} else {
			result += c;
		}
	}
	return result + '"';
}

static std::shared_ptr<const std::vector<uint8_t>> toJson(const std::vector<Track> &tracks)
{
	std::string json = "{\"tracks\":[";
	for (size_t i = 0; i < tracks.size(); i++) {
		if (i > 0)
			json += ',';
		json += "{\"id\":" + quote(tracks[i].id) + ",\"name\":" + quote(tracks[i].name) + '}';
	}
	json += "]}";
	return std::make_shared<std::vector<uint8_t>>(json.begin(), json.end());
}

/** Ce qui suit `"name":` dans la réponse du serveur, ou une chaîne vide. */
static std::string after(const std::string &json, const std::string &name)
{
	const std::string prefix = '"' + name + "\":";
	const size_t start = json.find(prefix);
	return start == std::string::npos ? "" : json.substr(start + prefix.size());
}

/** Le serveur n'écrit ni guillemet droit ni barre oblique inverse dans ce message. */
static std::string readMessage(const std::string &json)
{
	const std::string value = after(json, "message");
	const size_t end = value.find('"', 1);
	return value.empty() || value[0] != '"' || end == std::string::npos ? "" : value.substr(1, end - 1);
}

int Publisher::fetchTrackLimit(const Transport &transport)
{
	const Response response = transport({"GET", "/publish", nullptr, nullptr});
	return response.status == 200 ? std::max(0, atoi(after(response.body, "maxTracks").c_str())) : 0;
}

void Publisher::setTracks(std::vector<Track> newTracks)
{
	std::lock_guard lock(mutex);
	tracks = std::move(newTracks);
	generation++;
	queue.clear();
	mustAnnounce = true;
}

void Publisher::push(uint32_t sequence, SegmentBody body)
{
	std::lock_guard lock(mutex);
	queue.push_back({sequence, std::make_shared<const SegmentBody>(std::move(body))});
	if (queue.size() > MAX_BACKLOG)
		queue.pop_front();
}

Publisher::State Publisher::state() const
{
	std::lock_guard lock(mutex);
	return current;
}

std::string Publisher::refusal() const
{
	std::lock_guard lock(mutex);
	return refusalMessage;
}

void Publisher::fail(Clock::time_point now)
{
	current = State::Unreachable;
	retryDelay = std::min(std::max(2 * retryDelay, 1000ms), MAX_RETRY);
	retryAt = now + retryDelay;
	mustAnnounce = true;
}

std::chrono::milliseconds Publisher::step(Clock::time_point now)
{
	std::unique_lock lock(mutex);
	if (current == State::Refused || tracks.empty())
		return 1s;
	if (now < retryAt)
		return std::chrono::ceil<std::chrono::milliseconds>(retryAt - now);

	const bool announce = mustAnnounce || now - announcedAt >= ANNOUNCE_EVERY;
	if (!announce && (!listening || queue.empty()))
		return IDLE;

	Request request;
	uint32_t sequence = 0;
	if (announce) {
		request = {"PUT", "/publish", "application/json", toJson(tracks)};
	} else {
		sequence = queue.front().sequence;
		request = {"POST", "/publish/" + std::to_string(sequence), "application/octet-stream",
			   queue.front().body};
	}
	const unsigned sent = generation;

	// Le son continue d'arriver dans la file pendant la requête.
	lock.unlock();
	const Response response = transport(request);
	lock.lock();

	if (response.status == 404) {
		current = State::Refused;
		queue.clear();
		return 1s;
	}
	// Les pistes ont changé entre-temps : tout recommencer avec les nouvelles.
	if (sent != generation)
		return 0ms;

	const bool accepted = response.status == 200 || response.status == 204;
	if (announce) {
		if (response.status == 403) {
			current = State::TooManyTracks;
			refusalMessage = readMessage(response.body);
			mustAnnounce = true;
			retryAt = now + MAX_RETRY;
			return MAX_RETRY;
		}
		if (!accepted) {
			fail(now);
			return retryDelay;
		}
		current = State::Online;
		retryDelay = 0ms;
		mustAnnounce = false;
		announcedAt = now;
		listening = response.body.find("\"listening\":true") != std::string::npos;
		return 0ms;
	}
	if (response.status == 409) {
		// Le serveur a redémarré : il ne connaît plus les pistes.
		mustAnnounce = true;
		return 0ms;
	}
	// Un segment jugé invalide le resterait : ne pas le renvoyer sans fin.
	if (accepted || response.status == 400) {
		if (!queue.empty() && queue.front().sequence == sequence)
			queue.pop_front();
		return 0ms;
	}
	fail(now);
	return retryDelay;
}
