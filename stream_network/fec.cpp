#include "fec.h"
#include <cstring>
#include <algorithm>

namespace gamestream {

/// 每组最大包数量（数据包 + 奇偶校验包）
static constexpr uint8_t MAX_GROUP_SIZE = 16;

// ======================== FECEncoder ========================

void FECEncoder::configure(uint8_t data_count, uint8_t parity_count) {
    data_count_   = data_count;
    parity_count_ = parity_count;

    // 确保总数不超过最大组大小
    if (data_count_ + parity_count_ > MAX_GROUP_SIZE) {
        parity_count_ = static_cast<uint8_t>(MAX_GROUP_SIZE - data_count_);
    }
}

void FECEncoder::add_packet(uint8_t seq, const uint8_t* data, uint32_t size) {
    std::vector<uint8_t> packet_data(data, data + size);
    data_packets_.emplace_back(seq, std::move(packet_data));
    stats_.total_packets++;
}

bool FECEncoder::has_parity() const {
    return data_packets_.size() >= static_cast<size_t>(data_count_);
}

const std::vector<std::pair<uint8_t, std::vector<uint8_t>>>& FECEncoder::get_parity_packets() const {
    return parity_packets_;
}

FECGroup FECEncoder::take_group() {
    // 先确保生成了奇偶校验包
    if (!data_packets_.empty() && data_packets_.size() >= static_cast<size_t>(data_count_)) {
        generate_parity();
    }

    FECGroup group;
    group.base_seq       = data_packets_.empty() ? 0 : data_packets_.front().first;
    group.data_packets   = std::move(data_packets_);
    group.parity_packets = std::move(parity_packets_);

    // 重置内部状态
    data_packets_.clear();
    parity_packets_.clear();

    return group;
}

FECStats FECEncoder::get_stats() const {
    return stats_;
}

void FECEncoder::generate_parity() {
    if (data_packets_.size() < static_cast<size_t>(data_count_)) {
        return;
    }

    // 确定数据包的最大长度，用于对齐 XOR 运算
    uint32_t max_len = 0;
    for (const auto& pkt : data_packets_) {
        max_len = std::max(max_len, static_cast<uint32_t>(pkt.second.size()));
    }

    // 生成 parity_count_ 个奇偶校验包
    // 每个 parity 包都是所有 data 包的 XOR（冗余备份）
    for (uint8_t p = 0; p < parity_count_; p++) {
        std::vector<uint8_t> parity_data(max_len, 0);

        for (uint8_t i = 0; i < data_count_; i++) {
            const auto& pkt_data = data_packets_[i].second;
            for (uint32_t j = 0; j < max_len; j++) {
                if (j < pkt_data.size()) {
                    parity_data[j] ^= pkt_data[j];
                }
            }
        }

        // 奇偶校验包的序列号 = 基础序列号 + data_count + p
        uint8_t parity_seq = data_packets_.front().first + data_count_ + p;
        parity_packets_.emplace_back(parity_seq, std::move(parity_data));

        stats_.total_parity_bytes += max_len;
    }

    stats_.parity_groups++;
}

// ======================== FECDecoder ========================

void FECDecoder::add_data_packet(uint8_t seq, const uint8_t* data, uint32_t size) {
    std::vector<uint8_t> packet_data(data, data + size);
    data_packets_.emplace_back(seq, std::move(packet_data));
}

void FECDecoder::add_parity_packet(uint8_t seq, const uint8_t* data, uint32_t size) {
    std::vector<uint8_t> packet_data(data, data + size);
    parity_packets_.emplace_back(seq, std::move(packet_data));
}

std::vector<std::pair<uint8_t, std::vector<uint8_t>>> FECDecoder::recover() {
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> recovered;

    // 查找缺失的序列号
    std::vector<uint8_t> missing = find_missing_seqs();
    if (missing.empty()) {
        return recovered;
    }

    // 收集已接收的数据包序列号，用于快速查找
    std::vector<uint8_t> received_seqs;
    for (const auto& pkt : data_packets_) {
        received_seqs.push_back(pkt.first);
    }

    // 确定数据包的最大长度
    uint32_t max_len = 0;
    for (const auto& pkt : data_packets_) {
        max_len = std::max(max_len, static_cast<uint32_t>(pkt.second.size()));
    }
    for (const auto& pkt : parity_packets_) {
        max_len = std::max(max_len, static_cast<uint32_t>(pkt.second.size()));
    }

    // 尝试使用奇偶校验包恢复每个缺失的包
    for (size_t m = 0; m < missing.size() && m < parity_packets_.size(); m++) {
        uint8_t missing_seq = missing[m];

        // 使用第 m 个奇偶校验包来恢复第 m 个缺失的包
        // parity[m] = XOR of all data except data[m]
        // 因此: missing_data = parity[m] XOR (all received data except those also missing)
        const auto& parity_pkt = parity_packets_[m].second;
        std::vector<uint8_t> restored_data(max_len, 0);

        // 先复制奇偶校验包的数据
        for (uint32_t j = 0; j < max_len; j++) {
            if (j < parity_pkt.size()) {
                restored_data[j] = parity_pkt[j];
            }
        }

        // XOR 上所有已接收的数据包（排除其他缺失的包）
        for (const auto& pkt : data_packets_) {
            // 跳过其他缺失的包
            bool is_other_missing = false;
            for (size_t k = 0; k < missing.size(); k++) {
                if (k != m && missing[k] == pkt.first) {
                    is_other_missing = true;
                    break;
                }
            }
            if (is_other_missing) {
                continue;
            }

            for (uint32_t j = 0; j < max_len; j++) {
                if (j < pkt.second.size()) {
                    restored_data[j] ^= pkt.second[j];
                }
            }
        }

        recovered.emplace_back(missing_seq, std::move(restored_data));
        recovered_count_++;
    }

    return recovered;
}

void FECDecoder::reset() {
    data_packets_.clear();
    parity_packets_.clear();
    // 注意：recovered_count_ 不重置，保持累计值
}

uint32_t FECDecoder::get_recovered_count() const {
    return recovered_count_;
}

std::vector<uint8_t> FECDecoder::find_missing_seqs() const {
    if (data_packets_.empty() && parity_packets_.empty()) {
        return {};
    }

    // 确定本组的序列号范围
    uint8_t min_seq = 255;
    uint8_t max_seq = 0;

    for (const auto& pkt : data_packets_) {
        min_seq = std::min(min_seq, pkt.first);
        max_seq = std::max(max_seq, pkt.first);
    }
    for (const auto& pkt : parity_packets_) {
        min_seq = std::min(min_seq, pkt.first);
        max_seq = std::max(max_seq, pkt.first);
    }

    // 奇偶校验包的序列号范围在数据包之后，因此只检查数据包范围
    // 数据包范围: [min_seq, min_seq + data_count - 1]
    // 但我们不知道 data_count，所以用 parity 包来推断
    // parity 包的起始序列号 = min_seq + data_count
    // 所以 data 包范围 = [min_seq, parity_min_seq - 1]
    uint8_t parity_min = 255;
    for (const auto& pkt : parity_packets_) {
        parity_min = std::min(parity_min, pkt.first);
    }

    uint8_t data_end = (parity_min != 255) ? static_cast<uint8_t>(parity_min - 1) : max_seq;

    // 收集已接收的数据包序列号
    std::vector<bool> received(256, false);
    for (const auto& pkt : data_packets_) {
        received[pkt.first] = true;
    }

    // 查找缺失的序列号
    std::vector<uint8_t> missing;
    for (uint16_t s = min_seq; s <= data_end; s++) {
        if (!received[static_cast<uint8_t>(s)]) {
            missing.push_back(static_cast<uint8_t>(s));
        }
    }

    return missing;
}

} // namespace gamestream
