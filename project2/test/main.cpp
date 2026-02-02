
#include "test.h"
#include "./gb28181.h"
using namespace std;
#define UACPORT "15060"
// 需要定期发送register请求。单独开一个线程
// 心跳线程
#include "decode.h"

#include "gb28181.h"
atomic<bool> is_runing(false);
atomic<bool> work_thread(true);
atomic<bool> work_shut(false);
// 获取当前的时间戳
int64_t get_current_pts()
{
    auto now = std::chrono::system_clock::now();
    auto duration = now.time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(duration).count() * 90 / 1000;
}
std::mutex mtx;
std::condition_variable nofityDecAndPush;
frameQueue<H264Frame> h264data(500);

void work(SDPInfo &sdp_info, int udp_socket, Data_Info_s &packer)
{

    int ul = 1;
    int ret = ioctl(udp_socket, FIONBIO, &ul); // 设置为非阻塞模式
    bool is_first = true;
    if (ret == -1)
    {
        printf("设置非阻塞失败!");
        return;
    }
    std::cout << "sdp_info.ssrc" << sdp_info.ssrc << endl;
    printf("u32Ssrc=%d\n", packer.u32Ssrc);
    H264Frame data;
    std::unique_ptr<char[]> framedata(new char[1024 * 1024]);
    data.data = framedata.get();
    int count = 0;
    std::unique_ptr<char[]> bufdata(new char[1024 * 1024]);
    char *buf = bufdata.get();
    while (1)
    {
        // {
        //     std::unique_lock<std::mutex> lock(mtx);
        //     nofityDecAndPush.wait(lock, []
        //                           { return is_runing.load(); });
        // }
        printf("push ps\n");

        if (!h264data.wait_and_pop(data))
        {
            printf("have no data\n");
            continue;
        }
        printf("time:%lld\n", packer.s64CurPts);
        if (work_shut)
        {
            printf("work_shut:1\n");
            break;
        }
        else
        {
            printf("work_shut:2\n");
        }
        if (is_first)
        {
            printf("first frame1\n");

            auto nalus = splitNalus(data.data, data.size);
            printf("first frame size:%d\n", nalus.size());
            int ret = gb28181_streampackageForH264_first(nalus, &packer, 0, sdp_info.connectionAddress.ip.c_str(), static_cast<uint16_t>(std::stoul(sdp_info.mediaStreams.port)), udp_socket);
            if (ret < 0)
            {
                printf("first send fail:%d\n", ret);
                return;
            }
            packer.s64CurPts += 3000;
            usleep(1000000 / 30);
            is_first = false;
        }
        else
        {
            printf("next frame\n");
            printf("push data size:%d\n", data.size);
            memcpy(buf + PES_HDR_LEN, data.data, data.size);
            gb28181_streampackageForH264(buf + PES_HDR_LEN, data.size, &packer, 0, sdp_info.connectionAddress.ip.c_str(), static_cast<uint16_t>(std::stoul(sdp_info.mediaStreams.port)), udp_socket);
            printf("port:%d\n", atoi(sdp_info.mediaStreams.port.c_str()));
            packer.s64CurPts += 3000;
            usleep(1000000 / 30);
        }
    }
    close(udp_socket);
    printf("exit work\n");
    return;
}
// void set_image(cv::Mat rgbimg,string config){
//     mutex;
//     tmpimg = rgbsgd;
//     bool ready = true;
// }
// void get——iamge(cv::MAt & latimg)
// {
//     mutx
//     ready.load
//     lastimg = tmpimg

// }
// 存五十帧
frameQueue<cv::Mat> matData(50);
int set_Mat(cv::Mat &img)
{
    if (!matData.push(std::move(img)))
    {
        printf("set mat failed\n");
        return -1;
    }
}
void encode()
{
    cv::Mat data;
    cv::Mat frame_yuv;

    while (matData.wait_and_pop(data)) // 从线程安全队列中获取一帧图像
    {
        if (work_shut)
        {
            break;
        }

        if (data.empty())
        {
            continue; // 忽略空帧
        }

        // 调整大小
        // 因为mpp编码器设置的是720p的帧率
        cv::resize(data, data, cv::Size(1280, 720));

        // 创建 YUV 图像空间
        if (frame_yuv.empty() || frame_yuv.cols != data.cols || frame_yuv.rows != data.rows * 3 / 2)
        {
            frame_yuv.create(data.rows * 3 / 2, data.cols, CV_8UC1);
        }

        // 转为 YUV420
        cv::cvtColor(data, frame_yuv, cv::COLOR_BGR2YUV_I420);

        // 编码输出结构
        H264Frame h264_frame;
        h264_frame.size = frame_yuv.total() * frame_yuv.elemSize();
        h264_frame.data = new char[h264_frame.size];

        // 编码函数
        YuvtoH264(data.cols, data.rows, frame_yuv, h264_frame.data, h264_frame.size);

        // 推入编码数据队列
        h264data.push(std::move(h264_frame));
    }

    printf("encode exit\n");
    return;
}

void SipThread(GB28181Connect gbinvite, SDPInfo sdp_info, GB28Info gbinfo)
{

    Data_Info_s packer;
    int udp_socket = -1;
    eXosip_t *ctx; // eXosip 句柄
    int ret = 0;
    // 初始化 eXosip
    ctx = eXosip_malloc();
    if (ctx == NULL)
    {
        fprintf(stderr, "Could not initialize eXosip2.\n");
        return;
    }

    if (eXosip_init(ctx) != 0)
    {
        std::cerr << "[SIP] 初始化 eXosip 失败！\n";
        return;
    }
    //  设置本地监听地址和端口
    ret = eXosip_listen_addr(ctx, IPPROTO_UDP, NULL, atoi(gbinfo.devicePort.c_str()), AF_INET, 0);
    if (ret != 0)
    {
        fprintf(stderr, "Could not set listening address.\n");
        eXosip_quit(ctx);
        return;
    }

    printf("eXosip2 初始化成功。\n");

    // 发送 REGISTER 请求
    gbinvite.send_register(ctx, gbinfo);

    // 事件循环
    while (1)
    {
        eXosip_event_t *event;
        event = eXosip_event_wait(ctx, 0, 40); // 侦听是否有消息到来
        if (event == NULL)
        {
            // printf("等待事件超时。\n");
            continue;
        }
        printf("receive news: %d\n", event->type);

        // 处理事件
        switch (event->type)
        {
        case EXOSIP_REGISTRATION_SUCCESS:
            printf("返回码:%d\n", event->response->status_code);
            printf("register success。\n");
            break;
        case EXOSIP_REGISTRATION_FAILURE:
        {
            gbinvite.handleRegister(ctx, event, gbinfo);
        }

        break; // 确保在处理完事件后跳出 switch 语句

        case EXOSIP_CALL_ANSWERED:
        {
            printf("通话已建立，开始推流...\n");
            break;
        }
        case EXOSIP_MESSAGE_NEW:
        {
            printf("Received SIP message\n");
            gbinvite.handleNews(ctx, event, gbinfo);
            break;
        }
        case EXOSIP_CALL_REINVITE:
        {
            printf("重新发起会话\n");
        }
        case EXOSIP_CALL_ACK:
        {

            printf("收到答复，可以通信\n");
            {
                std::lock_guard<std::mutex> lock(mtx);
                is_runing = true;
                nofityDecAndPush.notify_all();
            }
            udp_socket = socket(AF_INET, SOCK_DGRAM, 0);

            if (udp_socket < 0)
            {
                perror("socket creation failed");
                return;
            }
            struct sockaddr_in addr_local;
            memset(&addr_local, 0, sizeof(addr_local));
            addr_local.sin_family = AF_INET;
            addr_local.sin_port = htons(50099);             // 固定源端口
            addr_local.sin_addr.s_addr = htonl(INADDR_ANY); // 绑定所有本地 IP
            if (udp_socket < 0)
            {
                printf("socket has been close\n");
            }
            if (bind(udp_socket, (struct sockaddr *)&addr_local, sizeof(addr_local)) < 0)
            {
                perror("[ERROR] bind failed");
                close(udp_socket);
                return;
            }
            first_frame_flg = true;
            packer.s64CurPts = 0;
            packer.u32Ssrc = atoi(sdp_info.ssrc.c_str());
            packer.u16CSeq = 0;
            printf("now time:%lld\n", packer.u32Ssrc);
            printf("receive answer\n");
            work_shut = false;

            std::thread t(work, std::ref(sdp_info), udp_socket, std::ref(packer)); // 加上ref表示值传递 不需要拷贝，一般较大的量进行值传递
            t.detach();
            std::thread encode_thread(encode);
            encode_thread.detach();
            break;
        }
        case EXOSIP_IN_SUBSCRIPTION_NEW:
        {
            gbinvite.handleSubcribe(ctx, event, gbinfo);
            break;
        }
        case EXOSIP_CALL_CLOSED:
        {
            printf("close\n");
            work_shut = true;
            if (udp_socket >= 0)
            {
                close(udp_socket);
                udp_socket = -1;
            }
            h264data.clear();

            printf("close size=%d\n", h264data.size());
            // eXosip_call_terminate(ctx, event->cid, event->did);
            {
                std::lock_guard<std::mutex> lock(mtx);

                is_runing = false;

                // nofityDecAndPush.notify_all();
            }

            break;
        }
        case EXOSIP_CALL_INVITE:

            gbinvite.handleInvite(ctx, event, gbinfo, sdp_info);
            break;
        }
        eXosip_event_free(event);
    }
    // 退出 eXosip
    eXosip_quit(ctx);
    free(ctx);
}
int pushToGB28181()
{
    int ret = 0;
    GB28Info gbinfo;
    gbinfo.devicePort = "15060";
    gbinfo.deviceIp = "192.168.1.198";
    gbinfo.deviceName = "32000000001320104313";
    gbinfo.servePort = "5060";
    gbinfo.serveIp = "103.85.84.253";
    gbinfo.serveName = "34020000002000000001";
    gbinfo.servePassword = "123456";
    gbinfo.pushPort = "50000";
    SDPInfo sdp_info;
    GB28181Connect gbinvite(gbinfo);
    std::thread sip_thread(SipThread, gbinvite, sdp_info, gbinfo);
    sip_thread.detach();
}
