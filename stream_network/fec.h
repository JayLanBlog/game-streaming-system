#pragma once

#include <cstdint>
#include <vector>
#include <utility>

namespace gamestream {

/// FEC 统计信息
struct FECStats {
    uint32_t parity_groups      = 0;   ///< 已生成的奇偶校验组数
    uint32_t total_packets      = 0;   ///< 处理的数据包总数
    uint64_t total_parity_bytes = 0;   ///< 生成的奇偶校验数据总字节数
};

/// FEC 编码组（一组数据包及其对应的奇偶校验包）
struct FECGroup {
    uint8_t base_seq = 0;                              ///< 本组起始序列号
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> data_packets;   ///< 数据包列表 (seq, data)
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> parity_packets; ///< 奇偶校验包列表 (seq, data)
};

/// 前向纠错编码器
/// 使用 XOR 方式生成奇偶校验包，每个 parity 包排除不同的 data 包
class FECEncoder {
public:
    /// 配置 FEC 参数
    /// @param data_count   每组数据包数量 (默认 10)
    /// @param parity_count 每组奇偶校验包数量 (默认 2)
    void configure(uint8_t data_count = 10, uint8_t parity_count = 2);

    /// 添加一个数据包到当前编码组
    /// @param seq  包序列号
    /// @param data 包数据指针
    /// @param size 包数据大小
    void add_packet(uint8_t seq, const uint8_t* data, uint32_t size);

    /// 当前组是否已收集足够数据包可以生成奇偶校验
    /// @return true 表示可以生成奇偶校验包
    bool has_parity() const;

    /// 获取当前组的奇偶校验包
    /// @return 奇偶校验包列表的常量引用
    const std::vector<std::pair<uint8_t, std::vector<uint8_t>>>& get_parity_packets() const;

    /// 取出当前编码组并重置内部状态
    /// @return 完整的 FEC 编码组
    FECGroup take_group();

    /// 获取编码器统计信息
    /// @return FEC 统计数据
    FECStats get_stats() const;

private:
    /// 生成奇偶校验包（XOR 方式）
    void generate_parity();

    uint8_t data_count_   = 10;   ///< 每组数据包数量
    uint8_t parity_count_ = 2;    ///< 每组奇偶校验包数量

    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> data_packets_;   ///< 当前组的数据包
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> parity_packets_; ///< 当前组的奇偶校验包

    FECStats stats_;              ///< 统计信息
};

/// 前向纠错解码器
/// 根据缺失的序列号找到对应的奇偶校验包进行 XOR 恢复
class FECDecoder {
public:
    /// 添加一个数据包
    /// @param seq  包序列号
    /// @param data 包数据指针
    /// @param size 包数据大小
    void add_data_packet(uint8_t seq, const uint8_t* data, uint32_t size);

    /// 添加一个奇偶校验包
    /// @param seq  包序列号
    /// @param data 包数据指针
    /// @param size 包数据大小
    void add_parity_packet(uint8_t seq, const uint8_t* data, uint32_t size);

    /// 尝试恢复丢失的数据包
    /// @return 恢复出的数据包列表 (seq, data)
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> recover();

    /// 重置解码器状态
    void reset();

    /// 获取已恢复的包总数
    /// @return 已恢复包数
    uint32_t get_recovered_count() const;

private:
    /// 查找缺失的序列号
    /// @return 缺失的序列号列表
    std::vector<uint8_t> find_missing_seqs() const;

    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> data_packets_;   ///< 已接收的数据包
    std::vector<std::pair<uint8_t, std::vector<uint8_t>>> parity_packets_; ///< 已接收的奇偶校验包

    uint32_t recovered_count_ = 0;  ///< 已恢复的包总数
};

} // namespace gamestream
