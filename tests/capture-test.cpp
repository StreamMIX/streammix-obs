// Vrai moteur d'OBS, sans fenêtre, avec des sources qui jouent chacune une note.

#include "capture.hpp"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <map>
#include <obs-module.h>
#include <opus.h>
#include <util/platform.h>

using namespace std::chrono_literals;

static constexpr double PI = 3.14159265358979;

/** Source qui joue une note, à la fréquence « hz », en continu ou au début de chaque seconde (« beep »). */
struct Tone {
	obs_source_t *source;
	double hz;
	bool beep;
	std::atomic<bool> stopping{false};
	std::thread thread;

	Tone(obs_data_t *settings, obs_source_t *target)
		: source(target),
		  hz(double(obs_data_get_int(settings, "hz"))),
		  beep(obs_data_get_bool(settings, "beep")),
		  thread([this] { run(); })
	{
	}
	~Tone()
	{
		stopping = true;
		thread.join();
	}
	void run()
	{
		const uint64_t start = os_gettime_ns() / 10'000'000 * 10'000'000;
		std::vector<float> samples(480);
		for (uint64_t n = 0; !stopping; n++) {
			// 100 ms d'avance : un PC chargé ne doit pas créer de trou dans la note.
			const uint64_t timestamp = start + 100'000'000 + n * 10'000'000;
			const double level = beep && timestamp % 1'000'000'000 >= 100'000'000 ? 0 : 0.2;
			for (size_t i = 0; i < 480; i++)
				samples[i] = float(level * std::sin(2 * PI * hz * double(n * 480 + i) / 48000));
			obs_source_audio audio{};
			audio.data[0] = reinterpret_cast<const uint8_t *>(samples.data());
			audio.frames = 480;
			audio.speakers = SPEAKERS_MONO;
			audio.format = AUDIO_FORMAT_FLOAT_PLANAR;
			audio.samples_per_sec = 48000;
			audio.timestamp = timestamp;
			obs_source_output_audio(source, &audio);
			os_sleepto_ns(start + (n + 1) * 10'000'000);
		}
	}
};

static void registerTone()
{
	obs_source_info info{};
	info.id = "tone";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = [](void *) {
		return "Note";
	};
	info.create = [](obs_data_t *settings, obs_source_t *source) -> void * {
		return new Tone(settings, source);
	};
	info.destroy = [](void *data) {
		delete static_cast<Tone *>(data);
	};
	obs_register_source(&info);
}

static OBSSourceAutoRelease createTone(const char *name, int hz, bool beep = false)
{
	const OBSDataAutoRelease settings = obs_data_create();
	obs_data_set_int(settings, "hz", hz);
	obs_data_set_bool(settings, "beep", beep);
	return obs_source_create("tone", name, settings, nullptr);
}

/** Amplitude de cette fréquence dans la deuxième moitié du son (gauche seulement). */
static double amplitude(const std::vector<float> &pcm, double hz)
{
	double re = 0;
	double im = 0;
	const size_t start = pcm.size() / 4;
	const size_t count = pcm.size() / 2 - start;
	for (size_t i = 0; i < count; i++) {
		re += pcm[2 * (start + i)] * std::cos(2 * PI * hz * double(i) / 48000);
		im += pcm[2 * (start + i)] * std::sin(2 * PI * hz * double(i) / 48000);
	}
	return 2 * std::hypot(re, im) / double(count);
}

/** Instant du bip dans la seconde, en millisecondes : le milieu de son énergie, sur un cercle d'une seconde. */
static double beepTime(const std::vector<float> &pcm)
{
	double re = 0;
	double im = 0;
	for (size_t i = 0; i < 48000; i++) {
		const double energy = double(pcm[2 * i]) * double(pcm[2 * i]);
		re += energy * std::cos(2 * PI * double(i) / 48000);
		im += energy * std::sin(2 * PI * double(i) / 48000);
	}
	return std::atan2(im, re) / (2 * PI) * 1000;
}

/** Avertissements du plugin, lus une fois la capture arrêtée. */
static std::vector<std::string> warnings;

/** Faux serveur où un viewer écoute : garde le dernier segment reçu. */
struct Listener {
	std::mutex mutex;
	std::string announced;
	std::vector<uint32_t> sequences;
	std::shared_ptr<const SegmentBody> last;

	Response operator()(const Request &request)
	{
		std::lock_guard lock(mutex);
		if (std::string(request.method) == "PUT") {
			announced.assign(request.body->begin(), request.body->end());
			return {200, "{\"listening\":true}"};
		}
		sequences.push_back(uint32_t(std::stoul(request.path.substr(9))));
		last = request.body;
		return {204, ""};
	}

	std::vector<std::vector<float>> decode()
	{
		std::lock_guard lock(mutex);
		std::vector<std::vector<float>> tracks;
		for (size_t at = 0; last && at < last->size();) {
			const uint8_t *segment = last->data() + at + 4;
			const uint8_t *data = segment + 18 + 100;
			int error = 0;
			std::unique_ptr<OpusDecoder, decltype(&opus_decoder_destroy)> decoder(
				opus_decoder_create(48000, 2, &error), opus_decoder_destroy);
			auto &pcm = tracks.emplace_back(2 * 48000);
			for (size_t p = 0; p < 50; p++) {
				const int size = segment[18 + 2 * p] << 8 | segment[19 + 2 * p];
				opus_decode_float(decoder.get(), data, size, pcm.data() + 2 * 960 * p, 960, 0);
				data += size;
			}
			at = size_t(data - last->data());
		}
		return tracks;
	}
};

TEST_CASE("Chaque piste contient ses sources, et la première reçoit aussi celles non rangées")
{
	const OBSSourceAutoRelease voice = createTone("Micro", 400);
	const OBSSourceAutoRelease guest = createTone("Invité", 700);
	const OBSSourceAutoRelease music = createTone("Musique", 1100);
	const OBSSourceAutoRelease alert = createTone("Alerte", 1700);
	const OBSSourceAutoRelease hidden = createTone("Hors scène", 2300);

	const OBSSourceAutoRelease elsewhere = createTone("Autre scène", 2900);

	const OBSSceneAutoRelease scene = obs_scene_create("Scène");
	for (obs_source_t *source : {voice.Get(), guest.Get(), music.Get(), alert.Get()})
		obs_scene_add(scene, source);
	obs_set_output_source(0, obs_scene_get_source(scene));

	TrackList list;
	list.add("voix", "Voix");
	list.add("musique", "Musique");
	list.assign(obs_source_get_uuid(voice), "voix");
	list.assign(obs_source_get_uuid(guest), "voix");
	list.assign(obs_source_get_uuid(music), "musique");
	list.assign(obs_source_get_uuid(hidden), "musique");
	obs_source_set_volume(music, 0.5f);

	Listener listener;
	Publisher publisher{std::ref(listener)};
	{
		// Une autre piste que la première : elle se choisit dans OBS.
		Capture capture(list, 1, publisher);
		const auto listen = [&](std::chrono::milliseconds duration) {
			const auto end = Publisher::Clock::now() + duration;
			while (Publisher::Clock::now() < end)
				std::this_thread::sleep_for(std::min(publisher.step(Publisher::Clock::now()), 20ms));
			return listener.decode();
		};
		const auto near = [](double value, double expected) {
			return std::abs(value - expected) < 0.015;
		};

		auto tracks = listen(3500ms);
		REQUIRE(tracks.size() == 2);
		const std::vector<std::map<int, double>> expected{
			{{400, 0.2}, {700, 0.2}, {1100, 0}, {1700, 0.2}, {2300, 0}, {2900, 0}},
			{{400, 0}, {700, 0}, {1100, 0.1}, {1700, 0}, {2300, 0}, {2900, 0}},
		};
		for (size_t i = 0; i < 2; i++)
			for (const auto &[hz, level] : expected[i]) {
				INFO("piste " << i << ", " << hz << " Hz : " << amplitude(tracks[i], hz));
				CHECK(near(amplitude(tracks[i], hz), level));
			}

		// Une source muette dans OBS est muette dans sa piste, comme une source retirée de la piste d'OBS.
		obs_source_set_muted(voice, true);
		obs_source_set_audio_mixers(music, 1);
		tracks = listen(3500ms);
		REQUIRE(tracks.size() == 2);
		CHECK(near(amplitude(tracks[0], 400), 0));
		CHECK(near(amplitude(tracks[0], 700), 0.2));
		CHECK(near(amplitude(tracks[1], 1100), 0));
		CHECK(near(amplitude(tracks[0], 1700), 0.2));
	}

	// La source oubliée est signalée une seule fois. Celle qui n'est pas dans le stream ne l'est pas.
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0].find("« Alerte »") != std::string::npos);
	CHECK(warnings[0].find("« Voix »") != std::string::npos);

	// Des secondes qui se suivent, datées de l'heure réelle.
	REQUIRE(listener.sequences.size() >= 4);
	for (size_t i = 1; i < listener.sequences.size(); i++)
		CHECK(listener.sequences[i] == listener.sequences[i - 1] + 1);
	CHECK(std::abs(int64_t(listener.sequences.back()) - int64_t(time(nullptr))) <= 3);
	obs_set_output_source(0, nullptr);
	// Sinon OBS garde la scène, et ses sources, jusqu'à sa fermeture.
	obs_source_remove(obs_scene_get_source(scene));
}

TEST_CASE("Le décalage réglé dans OBS est appliqué à la piste")
{
	const OBSSourceAutoRelease voice = createTone("Micro", 400, true);
	const OBSSourceAutoRelease music = createTone("Musique", 1100, true);
	obs_source_set_sync_offset(music, 300'000'000);
	const OBSSceneAutoRelease scene = obs_scene_create("Scène");
	obs_scene_add(scene, voice);
	obs_scene_add(scene, music);
	obs_set_output_source(0, obs_scene_get_source(scene));

	TrackList list;
	list.add("voix", "Voix");
	list.add("musique", "Musique");
	list.assign(obs_source_get_uuid(voice), "voix");
	list.assign(obs_source_get_uuid(music), "musique");

	Listener listener;
	Publisher publisher{std::ref(listener)};
	{
		Capture capture(list, 0, publisher);
		const auto end = Publisher::Clock::now() + 3500ms;
		while (Publisher::Clock::now() < end)
			std::this_thread::sleep_for(std::min(publisher.step(Publisher::Clock::now()), 20ms));
	}
	const auto tracks = listener.decode();
	REQUIRE(tracks.size() == 2);
	const double delay = std::fmod(beepTime(tracks[1]) - beepTime(tracks[0]) + 1000, 1000);
	INFO("décalage mesuré : " << delay << " ms");
	CHECK(std::abs(delay - 300) < 5);
	obs_set_output_source(0, nullptr);
	obs_source_remove(obs_scene_get_source(scene));
}

int main(int argc, char *argv[])
{
	base_set_log_handler(
		[](int level, const char *format, va_list args, void *) {
			if (level > LOG_WARNING)
				return;
			char message[512];
			vsnprintf(message, sizeof(message), format, args);
			fprintf(stderr, "%s\n", message);
			if (strstr(message, "[streammix]"))
				warnings.push_back(message);
		},
		nullptr);
	if (!obs_startup("fr-FR", nullptr, nullptr)) {
		fprintf(stderr, "obs_startup a échoué\n");
		return 1;
	}
	const char *rate = getenv("STREAMMIX_RATE");
	obs_audio_info audio{rate ? uint32_t(atoi(rate)) : 48000, SPEAKERS_STEREO};
	obs_video_info video{};
	// Chemin complet : OBS ne cherche pas ses modules dans le PATH.
	video.graphics_module = OBS_BIN_DIR "/libobs-d3d11.dll";
	video.fps_num = 30;
	video.fps_den = 1;
	video.base_width = video.output_width = 64;
	video.base_height = video.output_height = 64;
	video.output_format = VIDEO_FORMAT_NV12;
	const bool audioReady = obs_reset_audio(&audio);
	const int videoResult = obs_reset_video(&video);
	if (!audioReady || videoResult != OBS_VIDEO_SUCCESS) {
		fprintf(stderr, "OBS n'a pas démarré : audio %d, vidéo %d\n", audioReady, videoResult);
		return 1;
	}
	registerTone();
	const int result = Catch::Session().run(argc, argv);
	// Comme OBS avant de se fermer : la scène est détruite en différé.
	while (obs_wait_for_destroy_queue())
		;
	obs_shutdown();
	if (const long leaks = bnum_allocs(); leaks != 0) {
		fprintf(stderr, "%ld fuites mémoire\n", leaks);
		return 1;
	}
	return result;
}
