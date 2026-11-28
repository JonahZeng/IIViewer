#include "dng/ljpeg_decoder.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace dng {

namespace {
struct FrameInfo {
    int precision = 0;
    int width = 0;
    int height = 0;
    int num_components = 0;
    int component_ids[4] = {0, 0, 0, 0};
};

struct ScanInfo {
    int comp_huff_table[4] = {0, 0, 0, 0};
    int predictor = 1;
    int point_transform = 0;
};

void parseSof3(const uint8_t* data, size_t payload_start, size_t payload_end, size_t size, FrameInfo& frame) {
    if (payload_end > size) {
        throw std::runtime_error("SOF3 truncated");
    }
    frame.precision = data[payload_start];
    frame.height = (static_cast<int>(data[payload_start + 1]) << 8) | data[payload_start + 2];
    frame.width = (static_cast<int>(data[payload_start + 3]) << 8) | data[payload_start + 4];
    frame.num_components = data[payload_start + 5];

    if (frame.num_components < 1 || frame.num_components > 4) {
        throw std::runtime_error("Unsupported component count: " + std::to_string(frame.num_components));
    }
    if (frame.precision < 2 || frame.precision > 16) {
        throw std::runtime_error("Unsupported precision: " + std::to_string(frame.precision));
    }

    for (int c = 0; c < frame.num_components; ++c) {
        const size_t off = payload_start + 6 + static_cast<size_t>(c) * 3;
        frame.component_ids[c] = data[off];
    }
}

ScanInfo parseSos(const uint8_t* data, size_t payload_start, size_t payload_end, size_t size, const FrameInfo& frame) {
    if (payload_end > size) {
        throw std::runtime_error("SOS truncated");
    }
    ScanInfo scan;
    const int scan_components = data[payload_start];
    for (int c = 0; c < scan_components; ++c) {
        const size_t off = payload_start + 1 + static_cast<size_t>(c) * 2;
        const int cid = data[off];
        const int td = data[off + 1] >> 4;
        for (int i = 0; i < frame.num_components; ++i) {
            if (frame.component_ids[i] == cid) {
                scan.comp_huff_table[i] = td;
                break;
            }
        }
    }

    const size_t scan_tail = payload_start + 1 + static_cast<size_t>(scan_components) * 2;
    if (scan_tail + 2 < payload_end) {
        scan.predictor = data[scan_tail];
        const int ah_al = data[scan_tail + 2];
        scan.point_transform = ah_al & 0x0F;
    }
    return scan;
}

int predictSample(int predictor, int ra, int rb, int rc) {
    switch (predictor) {
        case 1: return ra;
        case 2: return rb;
        case 3: return rc;
        case 4: return ra + rb - rc;
        case 5: return ra + ((rb - rc) >> 1);
        case 6: return rb + ((ra - rc) >> 1);
        case 7: return (ra + rb) >> 1;
        default: return ra;
    }
}
} // namespace

// ---------------------------------------------------------------------------
// BitReader — 64-bit buffer, MSB-first, JPEG 0xFF00 unstuffing
// ---------------------------------------------------------------------------

LjpegDecoder::BitReader::BitReader(const uint8_t* data, size_t size)
    : data_(data), size_(size) {}

void LjpegDecoder::BitReader::fill() {
    while (bits_in_buf_ <= 56 && pos_ < size_ && !marker_found_) {
        const uint8_t byte = data_[pos_++];
        if (byte == 0xFF) {
            if (pos_ < size_) {
                const uint8_t next = data_[pos_];
                if (next == 0x00) {
                    pos_++;
                    // Stuffed byte — 0xFF is data, fall through
                } else if (next >= 0xD0 && next <= 0xD7) {
                    pos_++;
                    marker_found_ = true;
                    continue;
                } else {
                    marker_found_ = true;
                    continue;
                }
            } else {
                marker_found_ = true;
                continue;
            }
        }
        buf_ = (buf_ << 8) | byte;
        bits_in_buf_ += 8;
    }
}

int LjpegDecoder::BitReader::get_bit() {
    if (bits_in_buf_ == 0) {
        fill();
    }
    if (bits_in_buf_ == 0) {
        return 0;
    }
    return static_cast<int>((buf_ >> --bits_in_buf_) & 1);
}

int LjpegDecoder::BitReader::get_bits(int n) {
    if (n <= 0) {
        return 0;
    }
    while (bits_in_buf_ < n) {
        const int prev = bits_in_buf_;
        fill();
        if (bits_in_buf_ == prev) {
            break;
        }
    }
    if (bits_in_buf_ < n) {
        return 0;
    }
    bits_in_buf_ -= n;
    return static_cast<int>((buf_ >> bits_in_buf_) & ((1ULL << n) - 1));
}

int LjpegDecoder::BitReader::peek_bits(int n) {
    if (n <= 0) {
        return 0;
    }
    while (bits_in_buf_ < n) {
        const int prev = bits_in_buf_;
        fill();
        if (bits_in_buf_ == prev) {
            break;
        }
    }
    if (bits_in_buf_ < n) {
        // Return what we have, left-aligned in the low bits
        const int avail = bits_in_buf_;
        if (avail == 0) {
            return 0;
        }
        return static_cast<int>((buf_ >> 0) & ((1ULL << n) - 1));
    }
    return static_cast<int>((buf_ >> (bits_in_buf_ - n)) & ((1ULL << n) - 1));
}

void LjpegDecoder::BitReader::consume(int n) {
    bits_in_buf_ = std::max(0, bits_in_buf_ - n);
}

// ---------------------------------------------------------------------------
// Huffman lookup table — 16-bit flat table for O(1) decode
// ---------------------------------------------------------------------------

void LjpegDecoder::build_huffman_lookup(const uint8_t* bits,
                                        const uint8_t* huffval, int nvals,
                                        HuffmanLookup& lookup) {
    std::memset(lookup.length, 0, sizeof(lookup.length));

    int code = 0;
    int p = 0;
    for (int k = 1; k <= 16; ++k) {
        for (int j = 0; j < bits[k - 1]; ++j) {
            if (p >= nvals) {
                break;
            }
            const uint8_t sym = huffval[p++];
            const int shift = 16 - k;
            const uint32_t start = static_cast<uint32_t>(code) << shift;
            const uint32_t end = start + (1U << shift);
            for (uint32_t idx = start; idx < end; ++idx) {
                lookup.symbol[idx] = sym;
                lookup.length[idx] = static_cast<uint8_t>(k);
            }
            code++;
        }
        code <<= 1;
    }
    lookup.valid = true;
}

// ---------------------------------------------------------------------------
// Main decode entry point
// ---------------------------------------------------------------------------

LjpegDecoder::Result LjpegDecoder::decode(const uint8_t* data, size_t size) {
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8) {
        throw std::runtime_error("Not a valid JPEG stream (no SOI marker)");
    }

    size_t pos = 2;  // skip SOI
    FrameInfo frame;
    HuffmanLookup huff_tables[4];

    auto parseDht = [&](size_t payload_start, size_t payload_end) {
        if (payload_end > size) {
            throw std::runtime_error("DHT truncated");
        }
        size_t off = payload_start;
        while (off + 17 <= payload_end) {
            const uint8_t tc_th = data[off++];
            const int table_class = tc_th >> 4;
            const int table_id = tc_th & 0x0F;
            if (table_id > 3) {
                throw std::runtime_error("Invalid Huffman table ID");
            }

            uint8_t bits[16];
            std::memcpy(bits, data + off, 16);
            off += 16;

            int nvals = 0;
            for (int i = 0; i < 16; ++i) {
                nvals += bits[i];
            }

            if (off + nvals > payload_end) {
                throw std::runtime_error("DHT values truncated");
            }

            uint8_t huffval[256];
            std::memcpy(huffval, data + off, nvals);
            off += nvals;

            if (table_class == 0) {
                build_huffman_lookup(bits, huffval, nvals, huff_tables[table_id]);
            }
        }
    };

    auto decodeScan = [&](size_t entropy_start, const ScanInfo& scan) -> Result {
        const int pred_shift = frame.precision - 1 - scan.point_transform;
        if (pred_shift < 0) {
            throw std::runtime_error("Invalid LJPEG point transform");
        }

        for (int c = 0; c < frame.num_components; ++c) {
            if (!huff_tables[scan.comp_huff_table[c]].valid) {
                throw std::runtime_error("Huffman table not defined for component " + std::to_string(c));
            }
        }

        Result result;
        result.width = frame.width;
        result.height = frame.height;
        result.components = frame.num_components;
        result.precision = frame.precision;
        result.pixels.resize(static_cast<size_t>(frame.width) * frame.height * frame.num_components);

        const int mask = (1 << frame.precision) - 1;
        const int init_pred = 1 << pred_shift;
        BitReader br(data + entropy_start, size - entropy_start);

        std::vector<std::vector<int>> prev_row(frame.num_components, std::vector<int>(frame.width, 0));
        std::vector<std::vector<int>> curr_row(frame.num_components, std::vector<int>(frame.width, 0));

        uint16_t* out = result.pixels.data();
        const int fw = frame.width;
        const int nc = frame.num_components;

        for (int row = 0; row < frame.height; ++row) {
            for (int col = 0; col < fw; ++col) {
                for (int c = 0; c < nc; ++c) {
                    int Px = 0;
                    if (row == 0 && col == 0) {
                        Px = init_pred;
                    } else if (row == 0) {
                        Px = curr_row[c][col - 1];
                    } else if (col == 0) {
                        Px = prev_row[c][col];
                    } else {
                        Px = predictSample(scan.predictor, curr_row[c][col - 1], prev_row[c][col], prev_row[c][col - 1]);
                    }

                    const HuffmanLookup& hl = huff_tables[scan.comp_huff_table[c]];
                    const int peek = br.peek_bits(16);
                    const int ssss = hl.symbol[peek];
                    const int clen = hl.length[peek];
                    if (clen == 0) {
                        throw std::runtime_error("Invalid Huffman code in LJPEG stream");
                    }
                    br.consume(clen);

                    int diff = 0;
                    if (ssss == 16) {
                        diff = 32768;
                    } else if (ssss > 0) {
                        int value = br.get_bits(ssss);
                        if (value < (1 << (ssss - 1))) {
                            value -= (1 << ssss) - 1;
                        }
                        diff = value;
                    }

                    int value = (Px + diff) & mask;
                    if (scan.point_transform > 0) {
                        value <<= scan.point_transform;
                    }

                    curr_row[c][col] = value;
                    out[(static_cast<size_t>(row) * fw + col) * nc + c] = static_cast<uint16_t>(value);
                }
            }
            std::swap(prev_row, curr_row);
        }

        return result;
    };

    // Parse markers until we reach SOS
    while (pos + 1 < size) {
        if (data[pos] != 0xFF) {
            pos++;
            continue;
        }

        const uint8_t marker = data[pos + 1];
        if (marker == 0xFF) {
            pos++;
            continue;
        }
        if (marker == 0xD9) {
            break;
        }
        if (marker >= 0xD0 && marker <= 0xD7) {
            pos += 2;
            continue;
        }
        if (pos + 3 >= size) {
            break;
        }

        const uint16_t marker_len = static_cast<uint16_t>((static_cast<uint16_t>(data[pos + 2]) << 8) | data[pos + 3]);
        const size_t payload_start = pos + 4;
        const size_t payload_end = pos + 2 + marker_len;

        if (marker == 0xC3) {
            parseSof3(data, payload_start, payload_end, size, frame);
        } else if (marker == 0xC4) {
            parseDht(payload_start, payload_end);
        } else if (marker == 0xDA) {
            const ScanInfo scan = parseSos(data, payload_start, payload_end, size, frame);
            return decodeScan(payload_end, scan);
        }

        pos = payload_end;
    }

    throw std::runtime_error("SOS marker not found in LJPEG stream");
}

} // namespace dng
