#pragma once

// Compact, lossless storage for a macro's frame fixes.
//
// A macro made with the default settings holds a fix on every physics step
// (240 a second). As msgpack maps that is about 50 bytes per step, which is
// nearly the whole file. Consecutive fixes are very close to each other though
// (the player moves a nearly constant amount per step), so each value is
// predicted from the ones before it and only the small difference is stored,
// squeezed with an adaptive range coder. Every value comes back bit for bit.
//
// This header only needs the standard library, so it can be tested on its own.

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>

namespace fixcodec {

	struct Player {
		float x = 0.f;
		float y = 0.f;
		float rot = 0.f;
		double yVel = 0.0;
		double xVel = 0.0;
		bool hasVel = false;
	};

	struct Row {
		int32_t frame = 0;
		Player p1;
		Player p2;
		// Whether p2 is stored at all (the second player only matters in dual mode).
		bool hasP2 = false;
	};

	// Where in a file the data lives and which layout it uses.
	constexpr uint8_t kVersion = 1;
	// More rows than this is a damaged file, not a macro (6 hours at 240 steps a second).
	constexpr uint32_t kMaxRows = 5200000;

	namespace detail {

		// ----- Number keys ---------------------------------------------------------
		// Floats and doubles are stored as integers that sort the same way the numbers
		// do, so values that are close are close as integers, across zero as well.

		inline uint32_t keyOf(float f) {
			uint32_t u;
			std::memcpy(&u, &f, 4);
			return (u & 0x80000000u) ? ~u : (u | 0x80000000u);
		}

		inline float floatOf(uint32_t k) {
			uint32_t u = (k & 0x80000000u) ? (k & 0x7fffffffu) : ~k;
			float f;
			std::memcpy(&f, &u, 4);
			return f;
		}

		inline uint64_t keyOf(double d) {
			uint64_t u;
			std::memcpy(&u, &d, 8);
			return (u & 0x8000000000000000ull) ? ~u : (u | 0x8000000000000000ull);
		}

		inline double doubleOf(uint64_t k) {
			uint64_t u = (k & 0x8000000000000000ull) ? (k & 0x7fffffffffffffffull) : ~k;
			double d;
			std::memcpy(&d, &u, 8);
			return d;
		}

		inline uint64_t zigzag(int64_t v) {
			return (static_cast<uint64_t>(v) << 1) ^ static_cast<uint64_t>(v >> 63);
		}

		inline int64_t unzigzag(uint64_t v) {
			return static_cast<int64_t>(v >> 1) ^ -static_cast<int64_t>(v & 1);
		}

		inline int bitLength(uint64_t v) {
			int n = 0;
			while (v) {
				n++;
				v >>= 1;
			}
			return n;
		}

		// ----- Range coder ---------------------------------------------------------
		// Binary, with 11-bit adaptive probabilities. Probabilities are the chance of a 0.

		constexpr int kProbBits = 11;
		constexpr uint16_t kProbInit = 1u << (kProbBits - 1);
		constexpr uint32_t kTop = 1u << 24;

		class Encoder {
		public:
			explicit Encoder(std::vector<uint8_t>& out) : out(out) {}

			void bit(uint16_t& prob, int b) {
				uint32_t bound = (range >> kProbBits) * prob;
				if (!b) {
					range = bound;
					prob += ((1u << kProbBits) - prob) >> 5;
				}
				else {
					low += bound;
					range -= bound;
					prob -= prob >> 5;
				}
				while (range < kTop) {
					range <<= 8;
					shiftLow();
				}
			}

			// A bit that is as likely to be 0 as 1; costs one bit.
			void raw(int b) {
				range >>= 1;
				if (b) low += range;
				while (range < kTop) {
					range <<= 8;
					shiftLow();
				}
			}

			void finish() {
				for (int i = 0; i < 5; i++) shiftLow();
			}

		private:
			void shiftLow() {
				if (static_cast<uint32_t>(low) < 0xFF000000u || (low >> 32) != 0) {
					uint8_t carry = static_cast<uint8_t>(low >> 32);
					uint8_t pending = cache;
					do {
						out.push_back(static_cast<uint8_t>(pending + carry));
						pending = 0xFF;
					} while (--cacheSize != 0);
					cache = static_cast<uint8_t>(low >> 24);
				}
				cacheSize++;
				low = (low & 0x00FFFFFFu) << 8;
			}

			std::vector<uint8_t>& out;
			uint64_t low = 0;
			uint32_t range = 0xFFFFFFFFu;
			uint8_t cache = 0;
			uint64_t cacheSize = 1;
		};

		class Decoder {
		public:
			Decoder(const uint8_t* data, size_t size) : data(data), size(size) {
				for (int i = 0; i < 5; i++)
					code = (code << 8) | next();
			}

			int bit(uint16_t& prob) {
				uint32_t bound = (range >> kProbBits) * prob;
				int b;
				if (code < bound) {
					range = bound;
					prob += ((1u << kProbBits) - prob) >> 5;
					b = 0;
				}
				else {
					code -= bound;
					range -= bound;
					prob -= prob >> 5;
					b = 1;
				}
				normalize();
				return b;
			}

			int raw() {
				range >>= 1;
				int b = 0;
				if (code >= range) {
					code -= range;
					b = 1;
				}
				normalize();
				return b;
			}

			// Reading past the end means the data is damaged (a good stream never does).
			bool overran() const { return pos > size + 8; }

		private:
			uint8_t next() {
				uint8_t b = pos < size ? data[pos] : 0;
				pos++;
				return b;
			}

			void normalize() {
				while (range < kTop) {
					range <<= 8;
					code = (code << 8) | next();
				}
			}

			const uint8_t* data;
			size_t size;
			size_t pos = 0;
			uint32_t code = 0;
			uint32_t range = 0xFFFFFFFFu;
		};

		// ----- Integer model -------------------------------------------------------
		// A number is its bit length (adaptive, conditioned on the previous bit length
		// of the same column), then the bits under the leading one: the first three
		// adaptive, the rest as they come.

		constexpr int kLengthCtx = 24;
		constexpr int kLengthNodes = 128;
		constexpr int kMantissaTop = 3;

		struct IntModel {
			std::vector<uint16_t> length = std::vector<uint16_t>(kLengthCtx * kLengthNodes, kProbInit);
			std::vector<uint16_t> mantissa = std::vector<uint16_t>(65 * 8, kProbInit);
			int previousLength = 0;

			int context() const { return previousLength < kLengthCtx ? previousLength : kLengthCtx - 1; }
		};

		inline void put(Encoder& enc, IntModel& m, uint64_t v) {
			int nb = bitLength(v);
			uint16_t* tree = &m.length[m.context() * kLengthNodes];
			int node = 1;
			for (int i = 6; i >= 0; i--) {
				int b = (nb >> i) & 1;
				enc.bit(tree[node], b);
				node = (node << 1) | b;
				if (node >= kLengthNodes) break;
			}

			if (nb > 1) {
				int below = nb - 1;
				int adaptive = below < kMantissaTop ? below : kMantissaTop;
				uint16_t* mant = &m.mantissa[nb * 8];
				int mnode = 1;
				for (int j = 0; j < adaptive; j++) {
					int b = static_cast<int>((v >> (below - 1 - j)) & 1);
					enc.bit(mant[mnode], b);
					mnode = (mnode << 1) | b;
				}
				for (int j = below - adaptive - 1; j >= 0; j--)
					enc.raw(static_cast<int>((v >> j) & 1));
			}

			m.previousLength = nb;
		}

		inline uint64_t get(Decoder& dec, IntModel& m) {
			uint16_t* tree = &m.length[m.context() * kLengthNodes];
			int node = 1;
			int nb = 0;
			for (int i = 6; i >= 0; i--) {
				int b = dec.bit(tree[node]);
				nb = (nb << 1) | b;
				node = (node << 1) | b;
				if (node >= kLengthNodes && i > 0) break;
			}
			if (nb > 64) nb = 64;

			uint64_t v = 0;
			if (nb == 1) v = 1;
			else if (nb > 1) {
				int below = nb - 1;
				int adaptive = below < kMantissaTop ? below : kMantissaTop;
				uint16_t* mant = &m.mantissa[nb * 8];
				int mnode = 1;
				v = 1;
				for (int j = 0; j < adaptive; j++) {
					int b = dec.bit(mant[mnode]);
					mnode = (mnode << 1) | b;
					v = (v << 1) | static_cast<uint64_t>(b);
				}
				for (int j = below - adaptive - 1; j >= 0; j--)
					v = (v << 1) | static_cast<uint64_t>(dec.raw());
			}

			m.previousLength = nb;
			return v;
		}

		// ----- Columns -------------------------------------------------------------
		// One per stored value. Remembers the last two values and the frames they
		// belong to, and guesses the next one by carrying the last step on.

		struct Column {
			IntModel model;
			uint64_t k1 = 0;
			uint64_t k2 = 0;
			int32_t f1 = 0;
			int32_t f2 = 0;
			int count = 0;

			uint64_t predict(int32_t frame) const {
				if (count == 0) return 0;
				if (count == 1) return k1;

				int64_t step = static_cast<int64_t>(k1 - k2);
				int64_t before = static_cast<int64_t>(f1) - f2;
				int64_t now = static_cast<int64_t>(frame) - f1;

				// Same spacing as last time (the normal case): repeat the step. Otherwise
				// scale it, as long as the numbers stay small enough to multiply.
				if (before > 0 && now > 0 && now != before) {
					bool small = step > -(1ll << 31) && step < (1ll << 31) && now < (1ll << 31);
					if (small) step = step * now / before;
				}
				return k1 + static_cast<uint64_t>(step);
			}

			void push(int32_t frame, uint64_t key) {
				k2 = k1;
				f2 = f1;
				k1 = key;
				f1 = frame;
				count++;
			}
		};

		struct Flags {
			// 3 flags (has p2, p1 has velocity, p2 has velocity) under the last row's flags.
			std::vector<uint16_t> probs = std::vector<uint16_t>(8 * 8, kProbInit);
			int last = 0;
		};

		struct State {
			IntModel frames;
			int32_t lastFrame = 0;
			Flags flags;
			// p1: x y rot yVel xVel, then p2 the same.
			Column col[10];
		};

		inline float asFloat(uint64_t key) { return floatOf(static_cast<uint32_t>(key)); }

		inline void putValue(Encoder& enc, Column& c, int32_t frame, uint64_t key) {
			uint64_t pred = c.predict(frame);
			put(enc, c.model, zigzag(static_cast<int64_t>(key - pred)));
			c.push(frame, key);
		}

		inline uint64_t getValue(Decoder& dec, Column& c, int32_t frame) {
			uint64_t pred = c.predict(frame);
			uint64_t key = pred + static_cast<uint64_t>(unzigzag(get(dec, c.model)));
			c.push(frame, key);
			return key;
		}

		inline void putPlayer(Encoder& enc, State& s, int base, int32_t frame, Player const& p) {
			putValue(enc, s.col[base + 0], frame, keyOf(p.x));
			putValue(enc, s.col[base + 1], frame, keyOf(p.y));
			putValue(enc, s.col[base + 2], frame, keyOf(p.rot));
			if (p.hasVel) {
				putValue(enc, s.col[base + 3], frame, keyOf(p.yVel));
				putValue(enc, s.col[base + 4], frame, keyOf(p.xVel));
			}
		}

		inline void getPlayer(Decoder& dec, State& s, int base, int32_t frame, bool hasVel, Player& p) {
			p.x = asFloat(getValue(dec, s.col[base + 0], frame));
			p.y = asFloat(getValue(dec, s.col[base + 1], frame));
			p.rot = asFloat(getValue(dec, s.col[base + 2], frame));
			p.hasVel = hasVel;
			p.yVel = 0.0;
			p.xVel = 0.0;
			if (hasVel) {
				p.yVel = doubleOf(getValue(dec, s.col[base + 3], frame));
				p.xVel = doubleOf(getValue(dec, s.col[base + 4], frame));
			}
		}

		inline void putVarint(std::vector<uint8_t>& out, uint32_t v) {
			while (v >= 0x80) {
				out.push_back(static_cast<uint8_t>(v | 0x80));
				v >>= 7;
			}
			out.push_back(static_cast<uint8_t>(v));
		}

		inline bool getVarint(const uint8_t* data, size_t size, size_t& pos, uint32_t& v) {
			v = 0;
			for (int shift = 0; shift < 35; shift += 7) {
				if (pos >= size) return false;
				uint8_t b = data[pos++];
				v |= static_cast<uint32_t>(b & 0x7f) << shift;
				if (!(b & 0x80)) return true;
			}
			return false;
		}

		// CRC-32 (the usual zip one), so a damaged file is refused instead of
		// decoding into positions that were never recorded.
		inline uint32_t crc32(const uint8_t* data, size_t size) {
			uint32_t crc = 0xFFFFFFFFu;
			for (size_t i = 0; i < size; i++) {
				crc ^= data[i];
				for (int k = 0; k < 8; k++)
					crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
			}
			return ~crc;
		}

	} // namespace detail

	// Rows must be in the order they should come back.
	inline std::vector<uint8_t> encode(std::vector<Row> const& rows) {
		using namespace detail;

		std::vector<uint8_t> out;
		out.push_back(kVersion);
		putVarint(out, static_cast<uint32_t>(rows.size()));
		size_t crcAt = out.size();
		out.resize(out.size() + 4);
		size_t bodyAt = out.size();

		State s;
		Encoder enc(out);

		for (Row const& row : rows) {
			put(enc, s.frames, zigzag(static_cast<int64_t>(row.frame) - s.lastFrame));
			s.lastFrame = row.frame;

			int flags = (row.hasP2 ? 1 : 0) | (row.p1.hasVel ? 2 : 0) | (row.hasP2 && row.p2.hasVel ? 4 : 0);
			for (int i = 0; i < 3; i++)
				enc.bit(s.flags.probs[s.flags.last * 8 + i], (flags >> i) & 1);
			s.flags.last = flags;

			putPlayer(enc, s, 0, row.frame, row.p1);
			if (row.hasP2)
				putPlayer(enc, s, 5, row.frame, row.p2);
		}

		enc.finish();

		uint32_t crc = crc32(out.data() + bodyAt, out.size() - bodyAt);
		for (int i = 0; i < 4; i++)
			out[crcAt + i] = static_cast<uint8_t>(crc >> (8 * i));

		return out;
	}

	// False when the data isn't something encode() made. `out` is left empty then.
	inline bool decode(const uint8_t* data, size_t size, std::vector<Row>& out) {
		using namespace detail;

		out.clear();
		if (size < 2 || data[0] != kVersion) return false;

		size_t pos = 1;
		uint32_t count = 0;
		if (!getVarint(data, size, pos, count) || count > kMaxRows) return false;

		if (size - pos < 4) return false;
		uint32_t expected = 0;
		for (int i = 0; i < 4; i++)
			expected |= static_cast<uint32_t>(data[pos + i]) << (8 * i);
		pos += 4;
		if (crc32(data + pos, size - pos) != expected) return false;

		// A row costs well over half a bit however predictable it is, so a count
		// the data can't hold is a damaged file; don't let it ask for the memory.
		if (static_cast<uint64_t>(count) > static_cast<uint64_t>(size - pos) * 16) return false;

		State s;
		Decoder dec(data + pos, size - pos);
		out.reserve(count);

		for (uint32_t i = 0; i < count; i++) {
			Row row;

			int64_t frame = static_cast<int64_t>(s.lastFrame) + unzigzag(get(dec, s.frames));
			if (frame < INT32_MIN || frame > INT32_MAX) {
				out.clear();
				return false;
			}
			row.frame = static_cast<int32_t>(frame);
			s.lastFrame = row.frame;

			int flags = 0;
			for (int b = 0; b < 3; b++)
				flags |= dec.bit(s.flags.probs[s.flags.last * 8 + b]) << b;
			s.flags.last = flags;

			row.hasP2 = (flags & 1) != 0;
			getPlayer(dec, s, 0, row.frame, (flags & 2) != 0, row.p1);
			if (row.hasP2)
				getPlayer(dec, s, 5, row.frame, (flags & 4) != 0, row.p2);

			if (dec.overran()) {
				out.clear();
				return false;
			}

			out.push_back(row);
		}

		return true;
	}

} // namespace fixcodec
