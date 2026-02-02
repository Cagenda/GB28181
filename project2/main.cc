#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <opencv2/opencv.hpp>
#include "/home/teamhd/demo/demo-gb/push.h"
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}
// ----------------------------------------------
bool running = true;

// ----------------- 解码线程 -----------------
void decode_thread_func(const std::string &rtsp_url)
{
    printf("start_decode\n");
    avformat_network_init();

    AVFormatContext *format_ctx = avformat_alloc_context();
    AVDictionary *options = NULL;
    av_dict_set(&options, "buffer_size", "4096000", 0);
    av_dict_set(&options, "rtsp_transport", "tcp", 0);
    av_dict_set(&options, "stimeout", "5000000", 0);

    if (avformat_open_input(&format_ctx, rtsp_url.c_str(), NULL, &options) != 0)
    {
        std::cerr << "Failed to open stream." << std::endl;
        return;
    }

    if (avformat_find_stream_info(format_ctx, NULL) < 0)
    {
        std::cerr << "Failed to get stream info." << std::endl;
        return;
    }

    int video_stream_index = -1;
    for (unsigned int i = 0; i < format_ctx->nb_streams; i++)
    {
        if (format_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        {
            video_stream_index = i;
            break;
        }
    }

    if (video_stream_index == -1)
    {
        std::cerr << "No video stream found." << std::endl;
        return;
    }

    AVCodecParameters *codec_par = format_ctx->streams[video_stream_index]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(codec_par->codec_id);
    AVCodecContext *codec_ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(codec_ctx, codec_par);
    if (avcodec_open2(codec_ctx, codec, NULL) < 0)
    {
        std::cerr << "Could not open codec." << std::endl;
        return;
    }

    AVFrame *frame = av_frame_alloc();
    AVFrame *rgb_frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();

    struct SwsContext *sws_ctx = sws_getContext(
        codec_ctx->width, codec_ctx->height, codec_ctx->pix_fmt,
        codec_ctx->width, codec_ctx->height, AV_PIX_FMT_BGR24,
        SWS_FAST_BILINEAR, NULL, NULL, NULL);

    int num_bytes = av_image_get_buffer_size(AV_PIX_FMT_BGR24, codec_ctx->width, codec_ctx->height, 1);
    uint8_t *buffer = (uint8_t *)av_malloc(num_bytes);
    av_image_fill_arrays(rgb_frame->data, rgb_frame->linesize, buffer,
                         AV_PIX_FMT_BGR24, codec_ctx->width, codec_ctx->height, 1);

    std::cout << "解码线程启动..." << std::endl;

    while (av_read_frame(format_ctx, packet) >= 0 && running)
    {
        if (packet->stream_index == video_stream_index)
        {
            if (avcodec_send_packet(codec_ctx, packet) == 0)
            {
                while (avcodec_receive_frame(codec_ctx, frame) == 0)
                {
                    sws_scale(sws_ctx, frame->data, frame->linesize, 0,
                              codec_ctx->height, rgb_frame->data, rgb_frame->linesize);

                    cv::Mat img(codec_ctx->height, codec_ctx->width, CV_8UC3,
                                rgb_frame->data[0], rgb_frame->linesize[0]);
                    if (img.empty() || img.data == nullptr)
                    {
                        std::cerr << "ERROR: Invalid cv::Mat!" << std::endl;
                        continue;
                    }
                    // std::cout << "push to queue" << std::endl;
                    set_Mat(img);                                               // 处理图像
                    std::this_thread::sleep_for(std::chrono::milliseconds(10)); // 控制解码速度
                }
            }
        }
        av_packet_unref(packet);
    }

    std::cout << "解码线程结束，释放资源..." << std::endl;
    av_frame_free(&frame);
    av_frame_free(&rgb_frame);
    av_packet_free(&packet);
    avcodec_free_context(&codec_ctx);
    avformat_close_input(&format_ctx);
    avformat_network_deinit();
    av_free(buffer);
}

// ----------------- 主程序 -----------------
int main()
{
    pushToGB28181();
    std::cout << "init" << std::endl;
    std::string rtsp_url = "rtsp://admin:jhx12345@192.168.1.13:554/Streaming/Channels/101";

    std::thread decode_thread(decode_thread_func, rtsp_url);

    decode_thread.join();

    return 0;
}
