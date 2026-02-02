#include <vector>
#include <cstdint>

// 拆出所有 NALU（包括起始码）
std::vector<std::vector<uint8_t>> splitNalus(const uint8_t *data, size_t size)
{
    std::vector<std::vector<uint8_t>> nalus;

    size_t i = 0;
    while (i + 4 < size)
    {
        size_t start = i;

        // 找起始码
        if (data[i] == 0x00 && data[i + 1] == 0x00)
        {
            if (data[i + 2] == 0x00 && data[i + 3] == 0x01)
            {
                i += 4;
            }
            else if (data[i + 2] == 0x01)
            {
                i += 3;
            }
            else
            {
                ++i;
                continue;
            }

            size_t nalu_start = i;
            // 找下一个起始码
            while (i + 3 < size)
            {
                if (data[i] == 0x00 && data[i + 1] == 0x00 &&
                    ((data[i + 2] == 0x00 && data[i + 3] == 0x01) || data[i + 2] == 0x01))
                {
                    break;
                }
                ++i;
            }

            size_t nalu_end = i;
            std::vector<uint8_t> nalu(data + start, data + nalu_end);
            nalus.push_back(std::move(nalu));
        }
        else
        {
            ++i;
        }
    }

    // 剩下的最后一个 NALU（如果有）
    if (i < size)
    {
        nalus.emplace_back(data + i, data + size);
    }

    return nalus;
}
