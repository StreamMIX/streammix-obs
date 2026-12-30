#pragma once

#include "publisher.hpp"
#include "track-list.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <obs.hpp>
#include <set>
#include <thread>
#include <vector>

struct audio_resampler;

/**
 * Récupère le son de chaque piste dans OBS et le confie au Publisher.
 *
 * OBS a déjà appliqué à chaque source son volume, son muet et son décalage. La première piste est
 * ce qui reste du mix du stream une fois les autres retirées : une source non rangée y arrive donc,
 * et la somme des pistes est toujours égale à ce que Twitch reçoit.
 */
class Capture {
public:
	/** `trackList` a au moins une piste. `mix` : piste d'OBS envoyée à Twitch. */
	Capture(TrackList trackList, size_t mix, Publisher &publisher);
	~Capture();
	Capture(const Capture &) = delete;
	Capture &operator=(const Capture &) = delete;

	/** Le son d'OBS est en stéréo ou en mono. */
	static bool isSupported();
	/** Une source avec son propre son : ni une scène, ni un groupe. */
	static bool isAudioSource(const obs_source_t *source);

private:
	/** Ce que le thread audio doit additionner. Ne change jamais une fois publié. */
	struct Layout {
		/** Sources de chaque piste. Vide pour la première : elle reçoit le reste. */
		std::vector<std::vector<OBSWeakSource>> sources;
	};
	struct Block {
		uint64_t timestamp;
		/** Gauche puis droite de chaque piste. */
		std::array<std::array<float, AUDIO_OUTPUT_FRAMES>, 2 * TrackList::MAX_TRACKS> samples;
	};
	struct ResamplerDeleter {
		void operator()(audio_resampler *resampler) const;
	};

	static void onAudio(void *param, size_t mix, audio_data *data);
	void capture(const audio_data &data);
	void run();
	void prepare();
	void refresh();
	void process(const Block &block);

	const TrackList trackList;
	const size_t mix;
	Publisher &publisher;
	const uint32_t rate;
	const size_t channels;

	/** File entre le thread audio, qui n'attend jamais, et le thread de travail. */
	std::vector<Block> ring;
	std::atomic<size_t> written{0};
	std::atomic<size_t> read{0};
	std::shared_ptr<const Layout> layout;

	// Réservé au thread de travail.
	/** Gardé un moment : le thread audio peut encore s'en servir, et ne doit rien libérer. */
	std::shared_ptr<const Layout> previousLayout;
	/** Sources non rangées déjà signalées. */
	std::set<std::string> reported;
	std::unique_ptr<Segmenter> segmenter;
	std::vector<std::unique_ptr<audio_resampler, ResamplerDeleter>> resamplers;
	/** Horodatage attendu du prochain bloc, 0 s'il faut se caler sur l'heure. */
	uint64_t expected = 0;

	std::atomic<bool> stopping{false};
	std::thread worker;
};
