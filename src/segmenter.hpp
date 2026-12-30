#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

struct OpusEncoder;

/** Un segment par piste, prêt à envoyer : chacun est précédé de sa taille sur 4 octets. */
using SegmentBody = std::vector<uint8_t>;

/** Une seconde d'une piste, au format « SMX1 » décrit dans packages/core/src/segment.ts. */
std::vector<uint8_t> encodeSegment(uint32_t sequence, const std::vector<std::vector<uint8_t>> &packets);

/** Compresse les pistes en Opus et les découpe en secondes, sur une horloge commune. */
class Segmenter {
public:
	static constexpr uint32_t SAMPLE_RATE = 48000;

	using OnSegment = std::function<void(uint32_t sequence, SegmentBody body)>;

	Segmenter(size_t trackCount, OnSegment onSegment);

	/**
	 * (Re)commence à cette position, en échantillons. Le son est ignoré jusqu'à la seconde
	 * suivante : un segment est toujours complet.
	 */
	void start(uint64_t position);

	/** `samples` : gauche puis droite de chaque piste, 48 kHz. */
	void push(const std::vector<const float *> &samples, size_t frames);

private:
	struct EncoderDeleter {
		void operator()(OpusEncoder *encoder) const;
	};
	struct Encoder {
		std::unique_ptr<OpusEncoder, EncoderDeleter> opus;
		/** Trame de 20 ms en cours, gauche et droite entrelacées. */
		std::vector<float> frame;
		std::vector<std::vector<uint8_t>> packets;
	};

	void encodeFrame();

	std::vector<Encoder> encoders;
	OnSegment onSegment;
	uint64_t position = 0;
	size_t toSkip = 0;
};
