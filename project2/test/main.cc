#include <iostream>
#include "eXosip2/eXosip.h"
#include <netinet/in.h>
#include <thread>
#include <vector>
#include <sstream>
#include <map>
#include "test.h"
using namespace std;
#define UACPORT "15060"
// 需要定期发送register请求。单独开一个线程
// 心跳线程
#include "decode.h"

struct MediaStream
{
    string mediaType; // 媒体类型(video/audio)
    string port;      // 端口号
    string protocol;  // 传输协议
    string trans;
    vector<string> payloadTypes; // 负载类型列表
    map<string, string> rtpmaps; // 编解码映射表
    vector<string> core;
};
struct connectionInfo
{
    string ip;
    string networkType;
    string addressType;
};
struct SessionInfo
{
    string username;
    string sessionID;
    string sessionVersion;
    string networkType;
    string addressType;
    string connectionAddress;
};

struct SDPInfo
{
    string version;
    SessionInfo origin;
    string sessionName;
    connectionInfo connectionAddress;
    string timing;
    MediaStream mediaStreams;
    string ssrc;
};
frameQueue<H264Frame> h264data(500);

// 解析sdp
int parseSDP(const string &sdp, SDPInfo &info)
{
    istringstream iss(sdp); // 根据空格来划分
    string line;
    MediaStream currentMedia;
    bool inMediaBlock = false;
    while (getline(iss, line))
    {
        if (line.empty())
            continue;
        size_t pos = line.find('='); // 找“=”
        if (pos == string::npos)
            continue;
        string key = line.substr(0, pos);    // 将字符串起始位置到=之前的值都给key
        string value = line.substr(pos + 1); // 将=后面的值给value，到子字符串结束
        if (key == "v")
        {
            info.version = value;
        }
        else if (key == "o")
        {
            string tmp = value;
            istringstream is(tmp); // 根据空格来划分
            // is >> o >> session.username >> session.sessionID >> session.sessionVersion >> session.networkType >> session.addressType >> session.connectionAddress;
            if (!(is >> info.origin.username >> info.origin.sessionID >> info.origin.sessionVersion >> info.origin.networkType >> info.origin.addressType >> info.origin.connectionAddress))
            {
                cout << "orin解析错误" << endl;
                return -3;
            }
        }
        else if (key == "s")
        {
            info.sessionName = value;
        }
        else if (key == "c")
        {
            string tmp = value;
            cout << "tmp:" << tmp << endl;
            // 提取IP:
            istringstream is(tmp); // 根据空格来划分
            if (!(is >> info.connectionAddress.networkType >> info.connectionAddress.addressType >> info.connectionAddress.ip))
            {
                cout << "connectionAddress解析错误" << endl;
                return -1;
            }
        }
        else if (key == "t")
        {
            info.timing = value;
        }
        else if (key == "m")
        {
            istringstream mStream(value);
            if (!(mStream >> info.mediaStreams.mediaType >> info.mediaStreams.port >> info.mediaStreams.protocol))
            {
                cout << "解析m失败" << endl;
                return -2;
            }
            string payload;
            // 读取剩下的
            while (mStream >> payload)
            {
                info.mediaStreams.payloadTypes.push_back(payload);
            }
        }
        else if (key == "a")
        {
            if (value.find("rtpmap:") == 0)
            {
                // 格式: rtpmap:<payload> <codec>/<clockrate>
                size_t colonPos = value.find(':');
                size_t spacePos = value.find(' ');
                size_t slashPos = value.find('/');

                if (spacePos != string::npos && slashPos != string::npos)
                {
                    string payloadType = value.substr(colonPos + 1, spacePos - colonPos - 1);
                    string codec = value.substr(spacePos + 1, slashPos - spacePos - 1);
                    string clockRate = value.substr(slashPos + 1);
                    info.mediaStreams.rtpmaps[payloadType] = value.substr(spacePos + 1);
                }
            }
            else if (value == "recvonly" || value == "sendonly")
            {
                info.mediaStreams.trans = value; // 将方向信息添加到协议中
            }
        }
        else if (key == "y")
        {
            info.ssrc = value;
        }
    }

    return 0;
}

void printNaluHex(char *data, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        printf("%02X ", data[i]); // 两位十六进制，不足补零
        if ((i + 1) % 16 == 0)
            printf("\n"); // 每16字节换行
    }
    printf("\n");
}

int findStartCode1(char *buf, int len)
{
    if (len == 3)
        return (buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x01);
    else if (len == 4)
        return (buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x00 && buf[3] == 0x01);
    return 0;
}
int extractNaluFromBuffer(const char *data, int data_size, int *pos,
                          char *nalu_buf, int max_nalu_size)
{
    if (*pos >= data_size)
        return 0;

    int start = *pos;
    int end = data_size;
    int found_start = 0;

    // 查找起始码（第一个 NALU 的起始）
    for (; *pos + 3 < data_size; (*pos)++)
    {
        if ((data[*pos] == 0x00 && data[*pos + 1] == 0x00 &&
             data[*pos + 2] == 0x01) ||
            (data[*pos] == 0x00 && data[*pos + 1] == 0x00 &&
             data[*pos + 2] == 0x00 && data[*pos + 3] == 0x01))
        {
            found_start = 1;
            break;
        }
    }

    if (!found_start)
        return 0;

    // 标记起始码开始位置
    int nalu_start = *pos;

    // 跳过起始码（3或4字节）
    *pos += (data[*pos + 2] == 0x01) ? 3 : 4;

    // 找到下一个起始码
    int nalu_end = *pos;
    while (nalu_end + 3 < data_size)
    {
        if ((data[nalu_end] == 0x00 && data[nalu_end + 1] == 0x00 &&
             data[nalu_end + 2] == 0x01) ||
            (data[nalu_end] == 0x00 && data[nalu_end + 1] == 0x00 &&
             data[nalu_end + 2] == 0x00 && data[nalu_end + 3] == 0x01))
        {
            break;
        }
        nalu_end++;
    }

    int nalu_len = nalu_end - nalu_start;
    if (nalu_len > max_nalu_size)
        return -1;

    memcpy(nalu_buf, data + nalu_start, nalu_len);
    *pos = nalu_end;

    return nalu_len;
}

void work(SDPInfo &sdp_info)
{
    bool is_first = true;
    bool is_copyPsHead = true;
    int udp_socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_socket < 0)
    {
        perror("socket creation failed");
        return;
    }
    struct sockaddr_in addr_local;
    memset(&addr_local, 0, sizeof(addr_local));
    addr_local.sin_family = AF_INET;
    addr_local.sin_port = htons(5001);              // 固定源端口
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
    int ul = 1;

    int ret = ioctl(udp_socket, FIONBIO, &ul); // 设置为非阻塞模式

    if (ret == -1)
    {

        printf("设置非阻塞失败!");
    }

    Data_Info_s packer;
    packer.u32Ssrc = std::stoul(sdp_info.ssrc);
    packer.s64CurPts = 0;

    H264Frame data;
    data.data = (char *)malloc(1024 * 1024);
    int count = 0;

    char *buf = (char *)malloc(1024 * 1024);
    while (h264data.wait_and_pop(data))
    {

        if (is_first)
        {
            printf("first frame\n");

            auto nalus = splitNalus(data.data, data.size);
            printf("first frame size:%d\n", nalus.size());
            int ret = gb28181_streampackageForH264_first(nalus, &packer, 0, sdp_info.connectionAddress.ip.c_str(), static_cast<uint16_t>(std::stoul(sdp_info.mediaStreams.port)), udp_socket);
            if (ret < 0)
            {
                printf("first send fail:%d\n", ret);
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
}

void send_register(eXosip_t *ctx, GB28Info info)
{
    osip_message_t *reg = NULL;
    char *contact = NULL;
    int registration_id;

    // 构建 From、To 和 Contact 头
    string to = "sip:" + info.serveName + "@" + info.serveIp + ":" + info.servePort;
    string from = "sip:" + info.deviceName + "@" + info.deviceIp + ":" + info.devicePort;
    printf("from:%s\n", from.c_str());
    // 创建 REGISTER 请求
    // 想服务器注册
    // from：客户端地址，proxy服务器地址，contact和from相同
    registration_id = eXosip_register_build_initial_register(ctx, from.c_str(), to.c_str(), contact, 60, &reg);
    if (registration_id < 0)
    {
        std::cerr << "[SIP] 构建 REGISTER 请求失败！\n";
        return;
    }
    printf("registration_id:%d\n", registration_id);

    // 发送 REGISTER 请求
    if (eXosip_register_send_register(ctx, registration_id, reg) != 0)
    {
        std::cerr << "[SIP] 发送 REGISTER 请求失败！\n";
        return;
    }

    std::cout << "[SIP] REGISTER 请求已发送。\n";
}
void encode()
{
    cv::VideoCapture cap("/home/teamhd/test4.mp4");
    if (!cap.isOpened())
    {
        printf("Error: Could not open video file.\n");
        return;
    }

    cv::Mat frame, frame_yuv;
    int width = (int)cap.get(cv::CAP_PROP_FRAME_WIDTH);
    int height = (int)cap.get(cv::CAP_PROP_FRAME_HEIGHT);
    while (cap.read(frame))
    {
        if (frame_yuv.empty())
            frame_yuv.create(frame.rows * 3 / 2, frame.cols, CV_8UC1);
        cv::resize(frame, frame, cv::Size(1280, 720));
        cv::cvtColor(frame, frame_yuv, cv::COLOR_BGR2YUV_I420);
        H264Frame h264_frame;
        h264_frame.size = frame_yuv.total() * frame_yuv.elemSize();
        h264_frame.data = new char[h264_frame.size];

        YuvtoH264(width, height, frame_yuv, h264_frame.data, h264_frame.size);
        h264data.push(std::move(h264_frame));
    }
    h264data.shutdown();
    cap.release();
}
#include <iconv.h>
int utf8_to_gb2312(const char *inbuf, char *outbuf, size_t outbufsize)
{
    iconv_t cd = iconv_open("GB2312", "UTF-8");
    if (cd == (iconv_t)-1)
        return -1;

    char *in = (char *)inbuf;
    char *out = outbuf;
    size_t inbytesleft = strlen(inbuf);
    size_t outbytesleft = outbufsize - 1;

    memset(outbuf, 0, outbufsize);
    if (iconv(cd, &in, &inbytesleft, &out, &outbytesleft) == (size_t)-1)
    {
        iconv_close(cd);
        return -1;
    }

    iconv_close(cd);
    return 0;
}
void respond_catalog_by_message(eXosip_t *ctx, int sn, const GB28Info &info)
{

    char xml[2048];
    snprintf(xml, sizeof(xml),
             "<?xml version=\"1.0\"?>\n"
             "<Response>\n"
             "  <CmdType>Catalog</CmdType>\n"
             "  <SN>%d</SN>\n"
             "  <DeviceID>%s</DeviceID>\n"
             "  <SumNum>1</SumNum>\n"
             "  <DeviceList>\n"
             "    <Item>\n"
             "      <DeviceID>%s</DeviceID>\n"
             "      <Name>test2</Name>\n"
             "      <Manufacturer>厂商名称</Manufacturer>\n"
             "      <Model>型号</Model>\n"
             "      <Owner>Owner</Owner>\n"
             "      <Parental>0</Parental>\n"
             "      <ParentID>%s</ParentID>\n"
             "      <SafetyWay>0</SafetyWay>\n"
             "      <RegisterWay>1</RegisterWay>\n"
             "      <Secrecy>0</Secrecy>\n"
             "      <Status>ON</Status>\n"
             "      <IPAddress>%s</IPAddress>\n"
             "      <Port>%d</Port>\n"
             "    </Item>\n"
             "  </DeviceList>\n"
             "</Response>",
             sn,
             info.deviceName.c_str(),
             info.deviceName.c_str(),
             info.deviceName.c_str(),
             info.serveIp.c_str(),
             atoi(info.servePort.c_str()));
    // 构造响应 MESSAGE
    osip_message_t *msg = nullptr;

    std::string to = "sip:" + info.serveName + "@" + info.serveIp + ":" + info.servePort;
    std::string from = "sip:" + info.deviceName + "@" + info.deviceIp + ":" + info.devicePort;

    if (eXosip_message_build_request(ctx, &msg, "MESSAGE", to.c_str(), from.c_str(), NULL) != 0)
    {
        printf("Build MESSAGE failed.\n");
        return;
    }

    osip_message_set_content_type(msg, "Application/MANSCDP+xml; charset=GB2312");
    osip_message_set_body(msg, xml, strlen(xml));

    if (eXosip_message_send_request(ctx, msg) < 0)
    {
        printf("Send Catalog MESSAGE failed.\n");
    }
    else
    {
        printf("Catalog MESSAGE response sent successfully.\n");
    }
}
void respond_deviceinfo_by_message(eXosip_t *ctx, int sn, const GB28Info &info)
{
    char xml[2048];
    snprintf(xml, sizeof(xml),
             "<?xml version=\"1.0\"?>\r\n"
             "<Response>\r\n"
             "  <CmdType>DeviceInfo</CmdType>\r\n"
             "  <SN>%d</SN>\r\n"
             "  <DeviceID>%s</DeviceID>\r\n"
             "  <Result>OK</Result>\r\n"
             "</Response>\r\n",
             sn,
             info.deviceName.c_str());
    // 构造响应 MESSAGE
    osip_message_t *msg = nullptr;
    std::string to = "sip:" + info.serveName + "@" + info.serveIp + ":" + info.servePort;
    std::string from = "sip:" + info.deviceName + "@" + info.deviceIp + ":" + info.devicePort;
    if (eXosip_message_build_request(ctx, &msg, "MESSAGE", to.c_str(), from.c_str(), NULL) != 0)
    {
        printf("Build MESSAGE failed.\n");
        return;
    }
    osip_message_set_content_type(msg, "Application/MANSCDP+xml; charset=GB2312");
    osip_message_set_body(msg, xml, strlen(xml));
    if (eXosip_message_send_request(ctx, msg) < 0)
    {
        printf("Send Catalog MESSAGE failed.\n");
    }
    else
    {
        printf("Catalog MESSAGE response sent successfully.\n");
    }
}
// void respond_deviceinfo_by_message(eXosip_t *ctx, int sn, const GB28Info &info)
// {
//     char xml[2048];
//     snprintf(xml, sizeof(xml),
//              "<?xml version=\"1.0\"?>\r\n"
//              "<Response>\r\n"
//              "  <CmdType>DeviceInfo</CmdType>\r\n"
//              "  <SN>%d</SN>\r\n"
//              "  <DeviceID>%s</DeviceID>\r\n"
//              "  <Result>OK</Result>\r\n"
//              "</Response>\r\n",
//              sn,
//              info.deviceName.c_str());
//     // 构造响应 MESSAGE
//     osip_message_t *msg = nullptr;
//     std::string to = "sip:" + info.serveName + "@" + info.serveIp + ":" + info.servePort;
//     std::string from = "sip:" + info.deviceName + "@" + info.deviceIp + ":" + info.devicePort;
//     if (eXosip_message_build_request(ctx, &msg, "MESSAGE", to.c_str(), from.c_str(), NULL) != 0)
//     {
//         printf("Build MESSAGE failed.\n");
//         return;
//     }
//     osip_message_set_content_type(msg, "Application/MANSCDP+xml; charset=GB2312");
//     osip_message_set_body(msg, xml, strlen(xml));
//     if (eXosip_message_send_request(ctx, msg) < 0)
//     {
//         printf("Send Catalog MESSAGE failed.\n");
//     }
//     else
//     {
//         printf("Catalog MESSAGE response sent successfully.\n");
//     }
// }
void send_channel_list(eXosip_t *ctx, int sn, GB28Info info)
{
    char tmp[2048]; // 增大缓冲区防止溢出
    const char *xml =
        "<?xml version=\"1.0\"?>\n"
        "<Response>\n"
        "  <CmdType>Catalog</CmdType>\n"
        "  <SN>%d</SN>\n"
        "  <DeviceID>%lld</DeviceID>\n"
        "  <SumNum>1</SumNum>\n" // 放在 DeviceList 之前
        "  <DeviceList>\n"
        "    <Item>\n"
        "      <DeviceID>%lld</DeviceID>\n"
        "      <Name>通道1</Name>\n"
        "      <Manufacturer>厂商名称</Manufacturer>\n"
        "      <Model>型号</Model>\n"
        "      <Owner>Owner</Owner>\n"
        "      <Parental>0</Parental>\n"
        "      <ParentID>%lld</ParentID>\n"
        "      <SafetyWay>0</SafetyWay>\n"
        "      <RegisterWay>1</RegisterWay>\n"
        "      <Secrecy>0</Secrecy>\n"
        "      <Status>ON</Status>\n"
        "      <IPAddress>%s</IPAddress>\n"
        "      <Port>%d</Port>\n"
        "    </Item>\n"
        "  </DeviceList>\n"
        "</Response>";
    char formatted_xml[2048];
    snprintf(formatted_xml, sizeof(formatted_xml), xml, sn, atoll(info.deviceName.c_str()), atoll(info.deviceName.c_str()), atoll(info.deviceName.c_str()), info.serveIp.c_str(), atoi(info.serveIp.c_str())); // 使用tid作为SN

    osip_message_t *notify = NULL;
    string to = "sip:" + info.serveName + "@" + info.serveIp + ":" + info.servePort;
    string from = "sip:" + info.deviceName + "@" + info.deviceIp + ":" + info.devicePort;
    const char *eventvalue = "Catalog";
    const char *msgtype = "Application/MANSCDP+xml; charset=GB2312";
    int ret = eXosip_message_build_request(ctx, &notify, "NOTIFY", to.c_str(), from.c_str(), NULL);
    if (ret != 0)
    {
        printf("build notify fail\n");
        return;
    }
    osip_message_set_header(notify, "Event", eventvalue);
    osip_message_set_header(notify, "Subscription-State", "active");
    if (notify != NULL)
    {
        strncpy(tmp, formatted_xml, sizeof(tmp) - 1);
        // char gb2312_xml[2048];
        tmp[sizeof(tmp) - 1] = '\0';
        // utf8_to_gb2312(tmp, gb2312_xml, sizeof(gb2312_xml));
        osip_message_set_body(notify, tmp, strlen(tmp));
        osip_message_set_content_type(notify, msgtype);
    }

    ret = eXosip_message_send_request(ctx, notify);
    if (ret < 0)
    {
        printf("send notify fail\n");
    }
    else
    {
        printf("Catalog NOTIFY sent successfully\n");
    }
}

// 提出序列号（sn），平台根据它判断响应哪次请求
// 正则提取
#include <regex>
string extractSN(const string &xml)
{
    std::regex sn_regex("<SN>(\\d+)</SN>");
    std::smatch match;
    if (std::regex_search(xml, match, sn_regex))
    {
        return match[1].str();
    }
    return "";
}
int handleRegister(eXosip_t *ctx, eXosip_event_t *event, GB28Info gbinfo)
{
    if (event->response != NULL)
    {
        int status_code = event->response->status_code;
        printf("收到响应状态码: %d\n", status_code);
        if (status_code == 401)
        {
            printf("注册失败，收到 401 Unauthorized 错误。\n");
            // 此时可以进行重试或其他处理
            printf("event->rid: %d\n", event->rid);
            osip_www_authenticate_t *www_authenticate_header = nullptr;
            int ret = 0;
            ret = osip_message_get_www_authenticate(event->response, 0, &www_authenticate_header);
            if (ret != 0 || www_authenticate_header == nullptr || www_authenticate_header->realm == NULL)
            {
                printf("获取返回信息失败\n");
                return -1;
            }
            // 2. 添加认证信息

            eXosip_lock(ctx);
            /*
                16161616用户id需要与from头中的id相同
                密码是平台的密码
            */
            ret = eXosip_add_authentication_info(ctx, gbinfo.deviceName.c_str(), gbinfo.deviceName.c_str(), gbinfo.servePassword.c_str(), "MD5", www_authenticate_header->realm);
            eXosip_unlock(ctx);
            if (ret != 0)
            {
                printf("认证失败\n");
            }
            else
            {
                printf("认证成功\n");
            }
            // 重新注册
            std::thread t(register_thread, 30, ctx, event);
            t.detach(); // 线程分离
        }
        else
        {
            printf("注册失败，状态码: %d\n", status_code);
        }
    }
    return 0;
}
int main(int argc, char *argv[])
{

    int ret = 0;
    GB28Info gbinfo;
    gbinfo.devicePort = "15060";
    gbinfo.deviceIp = "192.168.1.198";
    gbinfo.deviceName = "32000000001320104391";
    gbinfo.servePort = "5060";
    gbinfo.serveIp = "103.85.84.253";
    gbinfo.serveName = "34020000002000000001";
    gbinfo.servePassword = "123456";

    eXosip_t *ctx; // eXosip 句柄
    std::thread encode_thread(encode);
    encode_thread.detach();
    // 初始化 eXosip
    ctx = eXosip_malloc();
    if (ctx == NULL)
    {
        fprintf(stderr, "Could not initialize eXosip2.\n");
        return -1;
    }

    if (eXosip_init(ctx) != 0)
    {
        std::cerr << "[SIP] 初始化 eXosip 失败！\n";
        return -1;
    }
    //  设置本地监听地址和端口
    ret = eXosip_listen_addr(ctx, IPPROTO_UDP, NULL, atoi(gbinfo.devicePort.c_str()), AF_INET, 0);
    if (ret != 0)
    {
        fprintf(stderr, "Could not set listening address.\n");
        eXosip_quit(ctx);
        return -1;
    }

    printf("eXosip2 初始化成功。\n");

    // 发送 REGISTER 请求
    send_register(ctx, gbinfo);
    SDPInfo sdp_info;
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
            // send_catalog_subscribe(ctx);
            break;
        case EXOSIP_REGISTRATION_FAILURE:
        {
            handleRegister(ctx, event, gbinfo);
            break; // 确保在处理完事件后跳出 switch 语句
        }
        case EXOSIP_CALL_ANSWERED:
        {
            printf("通话已建立，开始推流...\n");
            break;
        }
        case EXOSIP_MESSAGE_NEW:
        {
            printf("Received SIP message\n");
            if (event->request)
            {
                if (event->type == 23)
                {
                    osip_body_t *body;
                    int ret = osip_message_get_body(event->request, 0, &body);
                    if (ret == 0 && body && body->body)
                    {
                        printf("Message body:\n%s\n", body->body);

                        // 1. 提取SN（如果是订阅消息）
                        std::string sn = extractSN(body->body);
                        if (!sn.empty())
                        {
                            printf("Extracted SN: %s\n", sn.c_str());

                            // 2. 构建并发送200 OK响应（使用message的API，不是call的API）
                            osip_message_t *answer = nullptr;
                            eXosip_message_build_answer(ctx, event->tid, 200, &answer);
                            if (answer)
                            {
                                eXosip_message_send_answer(ctx, event->tid, 200, answer);
                                printf("Sent 200 OK response\n");

                                // 3. 发送频道列表（Catalog）通知
                                try
                                {
                                    int sn_num = std::stoi(sn);
                                    respond_catalog_by_message(ctx, sn_num, gbinfo);
                                }
                                catch (const std::exception &e)
                                {
                                    printf("Failed to convert SN to integer: %s\n", e.what());
                                }
                            }
                        }
                    }
                    else
                    {
                        printf("No message body or parse failed\n");
                    }
                }
            }
            break;
        }
        case EXOSIP_CALL_ACK:
        {
            printf("收到答复，可以通信\n");
            std::thread t(work, std::ref(sdp_info)); // 加上ref表示值传递 不需要拷贝，一般较大的量进行值传递
            t.detach();
            break;
        }
        case EXOSIP_IN_SUBSCRIPTION_NEW:
        {
            printf("有订阅消息\n");

            if (event->request)
            {
                osip_body_t *body;
                int ret = osip_message_get_body(event->request, 0, &body);
                printf("osip_message_get_body 返回值: %d\n", ret); // 查看返回值
                // 需要解析body，这是穿过来的一个信息
                if (ret == 0 && body && body->body)
                {
                    osip_message_t *answer;
                    eXosip_insubscription_build_answer(ctx, event->tid, 200, &answer);
                    eXosip_insubscription_send_answer(ctx, event->tid, 200, answer);
                    printf("send successfully\n");
                    std::string sn = extractSN(body->body);
                    int num = std::stoi(sn);
                    send_channel_list(ctx, num, gbinfo);
                }
                else
                {
                    printf(" 没有消息体内容\n");
                }
            }
            break;
        }
        case EXOSIP_CALL_INVITE:
            printf("收到来电。\n");

            int status_code = event->response->status_code;
            printf("收到来电后的状态码：%d\n", status_code);
            // 获取SDP
            osip_body_t *body = NULL;
            if (event->request)
            {
                osip_message_get_body(event->request, 0, &body);
                if (body && body->body)
                {
                    std::cout << "send body" << std::endl;
                    std::cout << "body:" << body->body << endl;
                    string sdp_content(body->body);
                    cout << "原始SDP内容:\n"
                         << sdp_content << endl;
                    parseSDP(sdp_content, sdp_info);
                    //  3. 构造并发送200 OK响应
                    osip_message_t *answer = NULL;
                    stringstream ss;
                    ss << "v=0\r\n";
                    ss << "o=" << sdp_info.origin.username << " 0 0 IN IP4 " << "192.168.1.198" << "\r\n";
                    ss << "s=Play\r\n";
                    ss << "u=" << gbinfo.deviceName << ":255\r\n"; // 补全u字段
                    ss << "c=IN IP4 " << "192.168.1.198" << "\r\n";
                    ss << "t=0 0\r\n";
                    ss << "m=video " << "50013" << " RTP/AVP 96\r\n";
                    ss << "a=rtpmap:96 PS/90000\r\n";
                    ss << "a=sendonly\r\n";
                    ss << "y=" << sdp_info.ssrc << "\r\n";
                    cout << "\n构造的SDP应答内容:\n"
                         << ss.str() << endl;
                    gbinfo.pushPort = sdp_info.mediaStreams.port;
                    string sdp_output_str = ss.str();

                    size_t size = sdp_output_str.size();

                    osip_message_t *message = event->request;

                    printf("eXosip_call_build_answer\n");
                    int status = eXosip_call_build_answer(ctx, event->tid, 200, &message);

                    if (status != 0)
                    {
                        cout << "eXosip_call_build_answer fail" << endl;
                        break;
                    }

                    osip_message_set_content_type(message, "APPLICATION/SDP");
                    cout << "osip_message_set_content_type" << endl;
                    osip_message_set_body(message, sdp_output_str.c_str(), sdp_output_str.size());
                    cout << "osip_message_set_body" << endl;

                    eXosip_call_send_answer(ctx, event->tid, 200, message);
                    cout << "eXosip_call_send_answer" << endl;
                    break;
                }
            }
            break;
        }
        eXosip_event_free(event);
    }
    // 退出 eXosip
    eXosip_quit(ctx);
    free(ctx);
    return 0;
}