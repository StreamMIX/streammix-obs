#include "segmenter.hpp"

#include <algorithm>
#include <opus.h>
#include <stdexcept>

static constexpr size_t FRAME = 960; // 20 ms
static constexpr size_t PACKETS = Segmenter::SAMPLE_RATE / FRAME;
static constexpr int BITRATE = 128000;
static constexpr int MAX_PACKET = 1276;

static void append(std::vector<uint8_t> &bytes, uint64_t value, int size)
{
	for (int shift = 8 * (size - 1); shift >= 0; shift -= 8)
		bytes.push_back(static_cast<uint8_t>(value >> shift));
}

std::vector<uint8_t> encodeSegment(uint32_t sequence, const std::vector<std::vector<uint8_t>> &packets)
{
	std::vector<uint8_t> bytes{'S', 'M', 'X', '1'};
	append(bytes, sequence, 4);
	append(bytes, uint64_t(sequence) * Segmenter::SAMPLE_RATE, 8);
	append(bytes, packets.size(), 2);
	for (const auto &packet : packets)
		append(bytes, packet.size(), 2);
	for (const auto &packet : packets)
		bytes.insert(bytes.end(), packet.begin(), packet.end());
	return bytes;
}

void Segmenter::EncoderDeleter::operator()(OpusEncoder *encoder) const
{
	opus_encoder_destroy(encoder);
}

Segmenter::Segmenter(size_t trackCount, OnSegment callback) : onSegment(std::move(callback))
{
	for (size_t i = 0; i < trackCount; i++) {
		int error = OPUS_OK;
		Encoder encoder;
		encoder.opus.reset(opus_encoder_create(SAMPLE_RATE, 2, OPUS_APPLICATION_AUDIO, &error));
		if (error != OPUS_OK)
			throw std::runtime_error(opus_strerror(error));
		opus_encoder_ctl(encoder.opus.get(), OPUS_SET_BITRATE(BITRATE));
		encoder.frame.reserve(2 * FRAME);
		encoders.push_back(std::move(encoder));
	}
}

void Segmenter::start(uint64_t newPosition)
{
	const uint64_t aligned = (newPosition + SAMPLE_RATE - 1) / SAMPLE_RATE * SAMPLE_RATE;
	toSkip = static_cast<size_t>(aligned - newPosition);
	position = aligned;
	for (Encoder &encoder : encoders) {
		encoder.frame.clear();
		encoder.packets.clear();
	}
}

void Segmenter::push(const std::vector<const float *> &samples, size_t frames)
{
	size_t offset = std::min(toSkip, frames);
	toSkip -= offset;
	while (offset < frames && !encoders.empty()) {
		const size_t missing = FRAME - encoders[0].frame.size() / 2;
		const size_t count = std::min(missing, frames - offset);
		for (size_t i = 0; i < encoders.size(); i++) {
			const float *left = samples[2 * i] + offset;
			const float *right = samples[2 * i + 1] + offset;
			for (size_t j = 0; j < count; j++) {
				encoders[i].frame.push_back(left[j]);
				encoders[i].frame.push_back(right[j]);
			}
		}
		offset += count;
		if (count == missing)
			encodeFrame();
	}
}

void Segmenter::encodeFrame()
{
	for (Encoder &encoder : encoders) {
		std::vector<uint8_t> packet(MAX_PACKET);
		const int size =
			opus_encode_float(encoder.opus.get(), encoder.frame.data(), FRAME, packet.data(), MAX_PACKET);
		if (size < 0)
			throw std::runtime_error(opus_strerror(size));
		packet.resize(size);
		encoder.packets.push_back(std::move(packet));
		encoder.frame.clear();
	}
	position += FRAME;
	if (encoders[0].packets.size() < PACKETS)
		return;

	const auto sequence = static_cast<uint32_t>(position / SAMPLE_RATE - 1);
	SegmentBody body;
	for (Encoder &encoder : encoders) {
		const auto segment = encodeSegment(sequence, encoder.packets);
		append(body, segment.size(), 4);
		body.insert(body.end(), segment.begin(), segment.end());
		encoder.packets.clear();
	}
	onSegment(sequence, std::move(body));
}
