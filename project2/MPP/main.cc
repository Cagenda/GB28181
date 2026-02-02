#include "decode.h"
#include <fstream>
#include <memory>
void print_nalus_in_packet(MppPacket packet)
{
    size_t pkt_size = mpp_packet_get_length(packet);
    uint8_t *pkt_data = (uint8_t *)mpp_packet_get_data(packet);

    printf("Packet Size: %zu\n", pkt_size);

    size_t pos = 0;
    while (pos < pkt_size)
    {
        // 查找 4 字节起始码
        if (pos + 4 <= pkt_size &&
            pkt_data[pos] == 0x00 &&
            pkt_data[pos + 1] == 0x00 &&
            pkt_data[pos + 2] == 0x00 &&
            pkt_data[pos + 3] == 0x01)
        {
            printf("Found 4-byte start code at pos=%zu\n", pos);
            pos += 4;
        }
        // 查找 3 字节起始码
        else if (pos + 3 <= pkt_size &&
                 pkt_data[pos] == 0x00 &&
                 pkt_data[pos + 1] == 0x00 &&
                 pkt_data[pos + 2] == 0x01)
        {
            printf("Found 3-byte start code at pos=%zu\n", pos);
            pos += 3;
        }
        else
        {
            pos++;
            continue;
        }

        // 提取 NALU 类型（低 5 位）
        if (pos < pkt_size)
        {
            uint8_t nal_type = pkt_data[pos] & 0x1F;
            printf("NALU Type: %u (", nal_type);
            switch (nal_type)
            {
            case 7:
                printf("SPS");
                break;
            case 8:
                printf("PPS");
                break;
            case 5:
                printf("I-Frame");
                break;
            case 1:
                printf("P-Frame");
                break;
            default:
                printf("Other");
            }
            printf(")\n");
        }
    }
}

MPP_RET test_ctx_init(MpiEncTestData **p_ptr, MpiEncTestCmd *cmd)
{

    MPP_RET ret = MPP_OK;
    MpiEncTestData *p = *p_ptr;
    if (!p)
    {
        p = mpp_calloc(MpiEncTestData, 1);
        if (!p)
        {
            printf("malloc failed\n");
            return MPP_ERR_MALLOC;
        }
        *p_ptr = p; // 返回新分配的结构体
    }
    p->frm_buf = NULL;
    p->width = cmd->width;
    p->height = cmd->height;
    // MPP_ALIGN,如果分配123字节，但是因为需要内存对齐，就会自动分配128
    p->hor_stride = MPP_ALIGN(cmd->width, 16); // 内存中为每行分配的字节数
    p->ver_stride = MPP_ALIGN(cmd->height, 16);
    p->fmt = cmd->format;
    p->type = cmd->type;
    p->num_frames = cmd->num_frames;
    if (p->fmt == MPP_FMT_YUV420P)
    {
        p->frame_size = p->hor_stride * p->ver_stride * 3 / 2;
    }
    else
    {
        printf("传入类型错误\n");
    }

    p->packet_size = p->width * p->height;
    return ret;
}

// 设置编码器参数
// 说明：1-输入控制配置；2-码率控制配置；3-协议控制配置；4-SEI模式配置
MPP_RET test_mpp_setup(MpiEncTestData *p)
{
    MPP_RET ret;
    MppApi *mpi;
    MppCtx ctx;
    MppEncCodecCfg *codec_cfg; // 协议控制配置
    MppEncPrepCfg *prep_cfg;   // 输入控制配置
    MppEncRcCfg *rc_cfg;       // 码率控制配置
    mpi = p->mpi;
    ctx = p->ctx;
    codec_cfg = &p->condec_cfg;
    prep_cfg = &p->prep_cfg;
    rc_cfg = &p->rc_cfg;
    p->fps = 30;          // 帧率设置为30
    p->gop = 60;          // 一组gop大小设置为60
    p->bps = 4096 * 1024; // 码率设置为4M，分辨率大概为720P
    // 添加 slice 分割配置

    // 1--输入控制配置

    prep_cfg->change = MPP_ENC_PREP_CFG_CHANGE_INPUT | MPP_ENC_PREP_CFG_CHANGE_ROTATION | MPP_ENC_PREP_CFG_CHANGE_FORMAT;
    prep_cfg->width = p->width;
    prep_cfg->height = p->height;
    prep_cfg->hor_stride = p->hor_stride;
    prep_cfg->ver_stride = p->ver_stride;
    prep_cfg->format = p->fmt;
    prep_cfg->rotation = MPP_ENC_ROT_0;
    ret = mpi->control(ctx, MPP_ENC_SET_PREP_CFG, prep_cfg);
    if (ret)
    {
        printf("mpi control enc set prep cfg failed ret %d\n", ret);
        return ret;
    }

    // 2、码率控制设置
    // 码率控制设置
    rc_cfg->change = MPP_ENC_RC_CFG_CHANGE_ALL; // 标记所有参数需要更新
    rc_cfg->rc_mode = MPP_ENC_RC_MODE_VBR;      // 可变码率模式
    rc_cfg->quality = MPP_ENC_RC_QUALITY_CQP;   // CQP 模式（需在 VBR 下）

    // 帧率配置（必须有效值）
    rc_cfg->fps_in_flex = 0;  // 固定帧率
    rc_cfg->fps_in_num = 30;  // 必须 > 0（如30fps）
    rc_cfg->fps_in_denom = 1; // 分母
    rc_cfg->fps_out_flex = 0; // 输出帧率（同输入）
    rc_cfg->fps_out_num = 30;
    rc_cfg->fps_out_denom = 1;

    // GOP 和跳过帧配置
    rc_cfg->gop = 60;     // 关键帧间隔
    rc_cfg->skip_cnt = 0; // 不跳帧

    // CQP 模式需设置 QP 范围（必须！）
    rc_cfg->qp_min = 20; // 最小QP（0-51）
    rc_cfg->qp_max = 51; // 最大QP

    // VBR 模式下可选的码率参数（CQP模式下这些参数可能被忽略）
    rc_cfg->bps_target = p->bps;  // 目标码率（可选）
    rc_cfg->bps_max = p->bps * 2; // 最大码率（可选）
    rc_cfg->bps_min = p->bps / 2; // 最小码率（可选）

    ret = mpi->control(ctx, MPP_ENC_SET_RC_CFG, rc_cfg);
    if (ret != MPP_OK)
    {
        printf("MPP_ENC_SET_RC_CFG failed! ret=%d\n", ret);
        return ret;
    }

    // 3--协议控制配置
    codec_cfg->coding = p->type; // 设置编码格式

    // codec_cfg->h264.change = MPP_ENC_H264_CFG_CHANGE_PROFILE | MPP_ENC_H264_CFG_CHANGE_ENTROPY | MPP_ENC_H264_CFG_CHANGE_TRANS_8x8;
    //  是否需要B帧
    /*
        66：Baseline Profile（低复杂度，无 B帧/CABAC）。

        77：Main Profile（支持 B帧和 CABAC，广泛使用）。

        100：High Profile（支持 8x8 变换，更高压缩率）
    */
    // 此处不需要B帧，否则后面推到国标平台会出现卡顿的情况
    codec_cfg->h264.profile = 66;

    /*
     * H.264 level_idc parameter
     * 10 / 11 / 12 / 13    - qcif@15fps / cif@7.5fps / cif@15fps / cif@30fps
     * 20 / 21 / 22         - cif@30fps / half-D1@@25fps / D1@12.5fps
     * 30 / 31 / 32         - D1@25fps / 720p@30fps / 720p@60fps
     * 40 / 41 / 42         - 1080p@30fps / 1080p@30fps / 1080p@60fps
     * 50 / 51 / 52         - 4K@30fps
     */
    codec_cfg->h264.level = 41;
    // 配置熵编码模式
    codec_cfg->h264.entropy_coding_mode = 1; //// 1=CABAC, 0=CAVLC
    codec_cfg->h264.cabac_init_idc = 0;      // // CABAC初始化参数
    ret = mpi->control(ctx, MPP_ENC_SET_CODEC_CFG, codec_cfg);
    if (ret)
    {
        printf("mpi control enc set codec cfg failed ret %d\n", ret);
        return ret;
    }

    // 4--SEI模式配置
    p->sei_mode = MPP_ENC_SEI_MODE_DISABLE; // 每帧视频数据都插入一次SEI信息 默认
    ret = mpi->control(ctx, MPP_ENC_SET_SEI_CFG, &p->sei_mode);
    if (ret)
    {
        printf("mpi control enc set sei cfg failed ret %d\n", ret);
        return ret;
    }

    MppEncHeaderMode header_mode = MPP_ENC_HEADER_MODE_DEFAULT; // 只在IDR帧生成头信息
    ret = mpi->control(ctx, MPP_ENC_SET_HEADER_MODE, &header_mode);
    if (ret)
    {
        printf("mpi control enc set header mode failed ret %d\n", ret);
        return ret;
    }
    return ret;
}

// 功能：将YUV420视频帧数据填充到MPP buffer
// 说明：使用16字节对齐，MPP可以实现零拷贝，提高效率
void read_yuv_buffer(RK_U8 *buf, cv::Mat &yuvImg, RK_U32 width, RK_U32 height)
{
    auto now1 = std::chrono::system_clock::now(); // 再获取一个时间点
    RK_U8 *buf_y = buf;
    RK_U8 *buf_u = buf + MPP_ALIGN(width, 16) * MPP_ALIGN(height, 16);       // u分量，其实就是Y分量结束的位置
    RK_U8 *buf_v = buf_u + MPP_ALIGN(width, 16) * MPP_ALIGN(height, 16) / 4; // u和v分量的大小是y分量的四分之一
    RK_U8 *yuvImg_y = yuvImg.data;
    RK_U8 *yuvImg_u = yuvImg_y + width * height;
    RK_U8 *yuvImg_v = yuvImg_u + width * height / 4;
    memcpy(buf_y, yuvImg_y, width * height);
    memcpy(buf_u, yuvImg_u, width * height / 4);
    memcpy(buf_v, yuvImg_v, width * height / 4);

    auto now2 = std::chrono::system_clock::now();     // 再获取一个时间点
    std::chrono::duration<double> diff = now2 - now1; // time_point 之间的差值
    printf("拷贝时间:%.3f\n", diff * 1000);
}

// 进行mpp编码
/*
    @param yuvImg:输出的数据
*/
MPP_RET test_mpp_run_yuv(Mat yuvImg, MppApi *mpi, MppCtx &ctx, unsigned char *&H264_buf, int &length)
{
    MpiEncTestData *p = encoder_params_ptr;
    MPP_RET ret;
    MppFrame frame = NULL;                      // 视频的输入
    MppPacket packet = NULL;                    // 编码后的
    void *buf = mpp_buffer_get_ptr(p->frm_buf); // 获取输入帧的指针
    static int frame_count = 0;
    auto encode_start = std::chrono::high_resolution_clock::now();
    // 填充到buf中
    read_yuv_buffer((RK_U8 *)buf, yuvImg, p->width, p->height);
    // 初始化mppframe
    ret = mpp_frame_init(&frame);
    if (ret)
    {
        printf("mpp_frame_init failed\n");
        return ret;
    }
    // 绑定frame
    mpp_frame_set_width(frame, p->width);
    mpp_frame_set_height(frame, p->height);
    mpp_frame_set_hor_stride(frame, p->hor_stride);
    mpp_frame_set_ver_stride(frame, p->ver_stride);
    mpp_frame_set_fmt(frame, p->fmt);
    mpp_frame_set_buffer(frame, p->frm_buf);
    mpp_frame_set_eos(frame, p->frm_eos);
    // 输入数据给编码器
    ret = mpi->encode_put_frame(ctx, frame);
    if (ret)
    {
        printf("mpp encode put frame failed\n");
        return ret;
    }
    // 获取编码结果
    ret = mpi->encode_get_packet(ctx, &packet);
    if (ret)
    {
        printf("mpp encode get packet failed\n");
        return ret;
    }
    if (packet)
    {
        print_nalus_in_packet(packet);
        frame_count++;
        printf("frame_count:%d\n", frame_count);
        auto encode_end = std::chrono::high_resolution_clock::now();
        auto encode_duration = std::chrono::duration_cast<std::chrono::microseconds>(encode_end - encode_start);
        // 处理编码之后的数据
        void *ptr = mpp_packet_get_pos(packet);
        uint8_t *data = (uint8_t *)ptr;
        size_t len = mpp_packet_get_length(packet);
        printf("size:%lld\n", len);
        // std::vector<NALUUnit> nalu_data = extract_nalus_from_packet(packet, len, data);
        // printf("data of nalu:%d\n", nalu_data.size());
        printf("编码的一个数据:%lld\n", len);
        p->pkt_eos = mpp_packet_get_eos(packet);
        H264_buf = new unsigned char[len];
        memcpy(H264_buf, ptr, len);
        length = len;
        mpp_packet_deinit(&packet);
        p->stream_size += len;
        p->frame_count++;
        if (p->pkt_eos)
        {
            printf("found last packet\n");
            mpp_assert(p->frm_eos);
        }
    }
    return ret;
}

// 初始化编码器并且获得sps和pps
MpiEncTestData *test_mpp_run_yuv_init(MpiEncTestData *p, int width, int height)
{
    printf("init \n");

    MPP_RET ret;
    MpiEncTestCmd cmd;
    cmd.width = width;
    cmd.height = height;
    cmd.type = MPP_VIDEO_CodingAVC;
    cmd.format = MPP_FMT_YUV420P;
    cmd.num_frames = 0;
    ret = test_ctx_init(&p, &cmd);
    if (ret)
    {
        printf("test data init failed ret %d\n", ret);
        return p;
    }
    // 申请缓冲区存储待存储的数据
    ret = mpp_buffer_get(NULL, &p->frm_buf, p->frame_size);
    if (ret)
    {
        printf("failed to get buffer for input frame ret %d\n", ret);
        return p;
    }
    ret = mpp_create(&p->ctx, &p->mpi);
    if (ret)
    {
        printf("mpp_create failed ret %d\n", ret);
        return p;
    }
    printf("ctx = %p, mpi = %p\n", p->ctx, p->mpi);
    ret = mpp_init(p->ctx, MPP_CTX_ENC, p->type);
    if (ret)
    {
        printf("mpp_init failed ret %d\n", ret);
        return p;
    }
    // 设置参数
    ret = test_mpp_setup(p);

    if (ret)
    {
        printf("test mpp setup failed ret %d\n", ret);
        return p;
    }
    mpi = p->mpi;
    ctx = p->ctx;

    return p;
}

// 将YUV420格式图像帧编码为H264数据包
// 首帧需要又SPS 和PPS
void YuvtoH264(int width, int height, Mat yuv_frame, char *(&encode_buf), int &encode_length)
{

    unsigned char *H264_buf = NULL;
    int H264_buf_length = 0;
    // unsigned char *SPSandPPS_buf = NULL;
    // int SPSandPPS_length = 0;
    //

    if (first_frame_flg == true)
    {
        printf("first_packet! \n");
        // 初始化编码器
        encoder_params_ptr = test_mpp_run_yuv_init(encoder_params_ptr, width, height);
        //  编码第一帧（关键帧）,参数不变的情况下，只有一个sps和pps
        test_mpp_run_yuv(yuv_frame, mpi, ctx, H264_buf, H264_buf_length);
        // encode_buf = new char[H264_buf_length];
        memcpy(encode_buf, H264_buf, H264_buf_length);
        encode_length = H264_buf_length;
        printf("\n");
        first_frame_flg = false;
        printf("H264_buf_length : %d! \n", H264_buf_length);
    }
    else
    {
        printf("next packet! \n");
        test_mpp_run_yuv(yuv_frame, mpi, ctx, H264_buf, H264_buf_length);
        memcpy(encode_buf, H264_buf, H264_buf_length);
        encode_length = H264_buf_length;
        printf("frame length: %d! \n", H264_buf_length);
        delete H264_buf;
    }
}

// 模拟实时推流和编码
#include "frameQueue.h"
#include <atomic>
std::atomic<size_t> shared_size(0); // 共享的 size
frameQueue<char *> data(10);
void encode_thread()
{
    cv::VideoCapture cap("/home/teamhd/demo/demo-gb/MPP/test.mp4"); // 获取原视频
    if (!cap.isOpened())
    {
        printf("Error: Could not open video file.\n");
        return;
    }
    cv::Mat frame, frame_yuv;
    int width = (int)cap.get(cv::CAP_PROP_FRAME_WIDTH);
    int height = (int)cap.get(cv::CAP_PROP_FRAME_HEIGHT);
    // 2、编码h264
    while (cap.read(frame))
    {
        cv::resize(frame, frame, cv::Size(1920, 1080));
        // 转为YUV
        cv::cvtColor(frame, frame_yuv, cv::COLOR_BGR2YUV_I420);
        // H264编码
        char *h264_buf = nullptr;
        int buf_len = 0;
        YuvtoH264(width, height, frame_yuv, h264_buf, buf_len);
        shared_size.store(buf_len);
        data.push(std::move(h264_buf));
    }
    data.shutdown();
}
/**
 * @brief 分割H.264数据流为独立的NALU单元
 * @param data 输入H.264数据指针
 * @param size 输入数据大小(字节)
 * @return 包含所有NALU的vector，每个NALU包含起始码
 */
std::vector<std::vector<char>> splitNalus(const char *data, size_t size)
{
    std::vector<std::vector<char>> nalus;
    if (!data || size < 4)
        return nalus; // 基本参数检查

    size_t i = 0;
    while (i + 3 <= size) // 至少需要3字节查找起始码
    {
        // 检测起始码 (00 00 01 或 00 00 00 01)
        if (data[i] == 0x00 && data[i + 1] == 0x00)
        {
            size_t start_code_len = 0;

            // 4字节起始码 (00 00 00 01)
            if (data[i + 2] == 0x00 && i + 3 < size && data[i + 3] == 0x01)
            {
                start_code_len = 4;
            }
            // 3字节起始码 (00 00 01)
            else if (data[i + 2] == 0x01)
            {
                start_code_len = 3;
            }
            else
            {
                ++i;
                continue; // 不是有效起始码
            }

            const size_t nalu_start = i; // 记录起始位置(包含起始码)
            i += start_code_len;         // 跳过起始码

            // 查找下一个起始码
            while (i + 3 <= size)
            {
                // 检查是否遇到新的起始码
                if (data[i] == 0x00 && data[i + 1] == 0x00)
                {
                    if ((i + 3 < size && data[i + 2] == 0x00 && data[i + 3] == 0x01) ||
                        (data[i + 2] == 0x01))
                    {
                        break; // 找到下一个NALU的起始位置
                    }
                }
                ++i;
            }

            // 提取NALU (包含起始码)
            const size_t nalu_end = std::min(i, size);
            nalus.emplace_back(data + nalu_start, data + nalu_end);
        }
        else
        {
            ++i; // 继续搜索起始码
        }
    }

    return nalus;
}

void push_thread()
{
    char *ptr = nullptr;
    bool first = true;
    std::ofstream outfile("test.h264", std::ios::binary);

    if (!outfile.is_open())
    {
        std::cerr << "无法打开输出文件！" << std::endl;
        return;
    }
    while (data.wait_and_pop(ptr))
    {
        std::cout << "推流" << std::endl;
        if (ptr != nullptr)
        {
            if (first)
            {
                std::cout << "first frame" << std::endl;
                auto a = splitNalus(ptr, shared_size.load());
                for (int i = 0; i < a.size(); i++)
                {
                    outfile.write(a[i].data(), a[i].size());
                }
                first = false;
            }
            else
            {

                std::cout << "写入非首帧数据" << std::endl;
                // 直接写入完整帧数据(包含起始码)
                outfile.write(ptr, shared_size.load());
            }
        }
    }
}
int main(int argc, char *argv[])
{
    int size;
    std::thread t1(encode_thread);
    std::thread t2(push_thread);
    t1.join();
    t2.join();
    return 0;
}