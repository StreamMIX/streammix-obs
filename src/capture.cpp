#include "capture.hpp"

#include "plugin-support.h"

#include <algorithm>
#include <chrono>
#include <media-io/audio-resampler.h>
#include <util/platform.h>

using namespace std::chrono_literals;

/** Environ 2,7 secondes. */
static constexpr size_t RING_SIZE = 128;
static constexpr auto REFRESH_EVERY = 500ms;
/** Au-delà, du son manque : il faut recaler l'horloge. */
static constexpr int64_t MAX_GAP_NS = 10'000'000;

bool Capture::isSupported()
{
	return audio_output_get_channels(obs_get_audio()) <= 2;
}

bool Capture::isAudioSource(const obs_source_t *source)
{
	const uint32_t flags = obs_source_get_output_flags(source);
	return (flags & OBS_SOURCE_AUDIO) && !(flags & OBS_SOURCE_COMPOSITE);
}

void Capture::ResamplerDeleter::operator()(audio_resampler *resampler) const
{
	audio_resampler_destroy(resampler);
}

Capture::Capture(TrackList list, size_t mixIndex, Publisher &target)
	: trackList(std::move(list)),
	  mix(mixIndex),
	  publisher(target),
	  rate(audio_output_get_sample_rate(obs_get_audio())),
	  channels(audio_output_get_channels(obs_get_audio())),
	  ring(RING_SIZE)
{
	worker = std::thread([this] {
		try {
			run();
		} catch (const std::exception &error) {
			obs_log(LOG_ERROR, "Envoi des pistes arrêté : %s", error.what());
		}
	});
	const audio_output_info *info = audio_output_get_info(obs_get_audio());
	// Le mix avant écrêtage : c'est la somme exacte des sources.
	const audio_convert_info conversion{info->samples_per_sec, info->format, info->speakers, true};
	audio_output_connect(obs_get_audio(), mix, &conversion, onAudio, this);
}

Capture::~Capture()
{
	audio_output_disconnect(obs_get_audio(), mix, onAudio, this);
	stopping = true;
	worker.join();
}

void Capture::onAudio(void *param, size_t, audio_data *data)
{
	static_cast<Capture *>(param)->capture(*data);
}

/** Appelé par le thread audio d'OBS, juste après le mixage : ni attente, ni allocation. */
void Capture::capture(const audio_data &data)
{
	const auto current = std::atomic_load(&layout);
	const size_t position = written.load(std::memory_order_relaxed);
	if (!current || position - read.load(std::memory_order_acquire) == ring.size())
		return;

	Block &block = ring[position % ring.size()];
	block.timestamp = data.timestamp;
	const size_t trackCount = current->sources.size();
	const uint64_t end = data.timestamp + uint64_t(AUDIO_OUTPUT_FRAMES) * 1'000'000'000 / rate;

	for (size_t side = 0; side < 2; side++) {
		const size_t channel = std::min(side, channels - 1);
		const auto *total = reinterpret_cast<const float *>(data.data[channel]);
		std::copy_n(total, AUDIO_OUTPUT_FRAMES, block.samples[side].begin());
		for (size_t i = 1; i < trackCount; i++)
			block.samples[2 * i + side].fill(0.0f);
	}

	for (size_t i = 1; i < trackCount; i++) {
		for (const OBSWeakSource &weak : current->sources[i]) {
			const OBSSourceAutoRelease source = obs_weak_source_get_source(weak);
			if (!source || !obs_source_active(source) || obs_source_audio_pending(source))
				continue;
			// Son prévu pour plus tard : OBS ne l'a pas encore mélangé.
			if (obs_source_get_audio_timestamp(source) > end + 1'000'000)
				continue;
			obs_source_audio_mix audio;
			obs_source_get_audio_mix(source, &audio);
			for (size_t side = 0; side < 2; side++) {
				const float *samples = audio.output[mix].data[std::min(side, channels - 1)];
				if (!samples)
					continue;
				auto &track = block.samples[2 * i + side];
				auto &rest = block.samples[side];
				for (size_t j = 0; j < AUDIO_OUTPUT_FRAMES; j++) {
					track[j] += samples[j];
					rest[j] -= samples[j];
				}
			}
		}
	}
	written.store(position + 1, std::memory_order_release);
}

void Capture::run()
{
	prepare();
	auto refreshAt = std::chrono::steady_clock::now();
	while (!stopping) {
		const auto now = std::chrono::steady_clock::now();
		if (now >= refreshAt) {
			refresh();
			refreshAt = now + REFRESH_EVERY;
		}
		size_t position = read.load(std::memory_order_relaxed);
		while (position != written.load(std::memory_order_acquire)) {
			process(ring[position % ring.size()]);
			read.store(++position, std::memory_order_release);
		}
		std::this_thread::sleep_for(20ms);
	}
}

void Capture::prepare()
{
	const std::vector<Track> &tracks = trackList.tracks();
	segmenter = std::make_unique<Segmenter>(tracks.size(), [this](uint32_t sequence, SegmentBody body) {
		publisher.push(sequence, std::move(body));
	});
	if (rate != Segmenter::SAMPLE_RATE) {
		const resample_info to{Segmenter::SAMPLE_RATE, AUDIO_FORMAT_FLOAT_PLANAR, SPEAKERS_STEREO};
		const resample_info from{rate, AUDIO_FORMAT_FLOAT_PLANAR, SPEAKERS_STEREO};
		for (size_t i = 0; i < tracks.size(); i++)
			resamplers.emplace_back(audio_resampler_create(&to, &from));
	}
	publisher.setTracks(tracks);
}

/** Suit les sources ajoutées ou supprimées dans OBS, et signale celles qui ne sont pas rangées. */
void Capture::refresh()
{
	const std::vector<Track> &tracks = trackList.tracks();
	auto next = std::make_shared<Layout>();
	next->sources.resize(tracks.size());
	for (size_t i = 1; i < tracks.size(); i++) {
		for (const std::string &id : tracks[i].sources) {
			const OBSSourceAutoRelease source = obs_get_source_by_uuid(id.c_str());
			if (source)
				next->sources[i].push_back(OBSGetWeakRef(source));
		}
	}
	previousLayout = std::atomic_exchange(&layout, std::shared_ptr<const Layout>(std::move(next)));

	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto &self = *static_cast<Capture *>(param);
			const std::string id = obs_source_get_uuid(source);
			if (!isAudioSource(source) || !obs_source_active(source) ||
			    !(obs_source_get_audio_mixers(source) >> self.mix & 1) || self.trackList.isAssigned(id) ||
			    !self.reported.insert(id).second)
				return true;
			obs_log(LOG_WARNING,
				"La source « %s » n'est rangée dans aucune piste : elle est envoyée dans « %s ».",
				obs_source_get_name(source), self.trackList.tracks()[0].name.c_str());
			return true;
		},
		this);
}

void Capture::process(const Block &block)
{
	if (std::abs(static_cast<int64_t>(block.timestamp - expected)) > MAX_GAP_NS) {
		// L'horloge d'OBS part du démarrage du PC : la convertir en heure réelle.
		const auto unixNow = std::chrono::duration_cast<std::chrono::nanoseconds>(
					     std::chrono::system_clock::now().time_since_epoch())
					     .count();
		const int64_t age = static_cast<int64_t>(os_gettime_ns() - block.timestamp);
		segmenter->start(static_cast<uint64_t>(unixNow - age) / 1000 * 48 / 1000);
	}
	expected = block.timestamp + uint64_t(AUDIO_OUTPUT_FRAMES) * 1'000'000'000 / rate;

	std::vector<const float *> samples;
	uint32_t frames = AUDIO_OUTPUT_FRAMES;
	for (size_t i = 0; i < trackList.tracks().size(); i++) {
		const float *left = block.samples[2 * i].data();
		const float *right = block.samples[2 * i + 1].data();
		if (!resamplers.empty()) {
			const uint8_t *input[MAX_AV_PLANES] = {reinterpret_cast<const uint8_t *>(left),
							       reinterpret_cast<const uint8_t *>(right)};
			uint8_t *output[MAX_AV_PLANES] = {};
			uint64_t offset = 0;
			if (!audio_resampler_resample(resamplers[i].get(), output, &frames, &offset, input,
						      AUDIO_OUTPUT_FRAMES))
				return;
			left = reinterpret_cast<const float *>(output[0]);
			right = reinterpret_cast<const float *>(output[1]);
		}
		samples.push_back(left);
		samples.push_back(right);
	}
	segmenter->push(samples, frames);
}
