#include "segmenter.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <opus.h>

using Bytes = std::vector<uint8_t>;

TEST_CASE("Même format de segment que le serveur")
{
	// Les mêmes octets sont vérifiés dans packages/core/src/segment.test.ts.
	const Bytes expected{'S',  'M',  'X', '1', 0x6b, 0x49, 0xd2, 0x01, 0x00, 0x00, 0x4e, 0x94, 0x91, 0x4f,
			     0xbb, 0x80, 0,   2,   0,    2,    0,    3,    0xfc, 1,    0xfc, 2,    3};
	CHECK(encodeSegment(0x6b49d201, {{0xfc, 1}, {0xfc, 2, 3}}) == expected);
}

struct Collected {
	uint32_t sequence;
	SegmentBody body;
};

static uint32_t read32(const Bytes &bytes, size_t at)
{
	return bytes[at] << 24 | bytes[at + 1] << 16 | bytes[at + 2] << 8 | bytes[at + 3];
}

/** Envoie une note par piste, par blocs de 1024 comme OBS. */
static void pushTone(Segmenter &segmenter, size_t tracks, size_t frames)
{
	std::vector<std::vector<float>> tones(tracks, std::vector<float>(1024));
	std::vector<const float *> samples;
	for (const auto &tone : tones)
		samples.insert(samples.end(), {tone.data(), tone.data()});
	for (size_t done = 0; done < frames; done += 1024) {
		for (size_t i = 0; i < tracks; i++)
			for (size_t j = 0; j < 1024; j++)
				tones[i][j] =
					0.5f * std::sin(6.2831853f * 440 * (i + 1) * ((done + j) % 48000) / 48000);
		segmenter.push(samples, std::min<size_t>(1024, frames - done));
	}
}

TEST_CASE("Découpe en secondes entières et numérotées")
{
	std::vector<Collected> segments;
	Segmenter segmenter(1, [&](uint32_t sequence, SegmentBody body) { segments.push_back({sequence, body}); });
	// Un quart de seconde est ignoré : le premier segment commence à la seconde suivante.
	segmenter.start(100 * 48000 - 12000);
	pushTone(segmenter, 1, 12000 + 48000 * 2 + 5000);
	REQUIRE(segments.size() == 2);
	CHECK(segments[0].sequence == 100);
	CHECK(segments[1].sequence == 101);

	// Après une coupure, la seconde entamée est abandonnée.
	segmenter.start(110 * 48000);
	pushTone(segmenter, 1, 48000);
	REQUIRE(segments.size() == 3);
	CHECK(segments[2].sequence == 110);
}

TEST_CASE("De 1 à 8 pistes, chacune garde son propre son")
{
	for (const size_t tracks : {1, 3, 8}) {
		std::vector<Collected> segments;
		Segmenter segmenter(tracks,
				    [&](uint32_t sequence, SegmentBody body) { segments.push_back({sequence, body}); });
		segmenter.start(48000);
		pushTone(segmenter, tracks, 48000);
		REQUIRE(segments.size() == 1);

		const SegmentBody &body = segments[0].body;
		size_t offset = 0;
		for (size_t i = 0; i < tracks; i++) {
			const size_t start = offset + 4;
			offset = start + read32(body, offset);
			REQUIRE(offset <= body.size());

			int error = 0;
			std::unique_ptr<OpusDecoder, decltype(&opus_decoder_destroy)> decoder(
				opus_decoder_create(48000, 2, &error), opus_decoder_destroy);
			std::vector<float> pcm;
			size_t data = start + 18 + 2 * 50;
			for (size_t p = 0; p < 50; p++) {
				const size_t size = body[start + 18 + 2 * p] << 8 | body[start + 19 + 2 * p];
				std::vector<float> frame(2 * 960);
				REQUIRE(opus_decode_float(decoder.get(), body.data() + data, int(size), frame.data(),
							  960, 0) == 960);
				pcm.insert(pcm.end(), frame.begin(), frame.end());
				data += size;
			}
			CHECK(data == offset);
			// La fréquence entendue est celle de la piste : deux passages par zéro par période.
			int crossings = 0;
			for (size_t j = 2 * 24000 + 2; j < pcm.size(); j += 2)
				crossings += (pcm[j] > 0) != (pcm[j - 2] > 0);
			CHECK(std::abs(crossings - int(440 * (i + 1))) <= 3);
		}
		CHECK(offset == body.size());
	}
}
