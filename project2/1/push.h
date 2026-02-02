

#ifndef DEMO_H
#define DEMO_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <syslog.h>
#include <dirent.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <algorithm>
#define PS_HDR_LEN 14
#define SYS_HDR_LEN 18
#define PSM_HDR_LEN 24
#define PES_HDR_LEN 19
#define RTP_HDR_LEN 12
#define RTP_VERSION 2
#define RTP_MAX_PACKET_BUFF 1316
#define PS_PES_PAYLOAD_SIZE 65522

#define H264_SPS 7
#define H264_PPS 8
#define H264_IFRAME 5
class BitBuffer
{
private:
    unsigned char *p_data; // 指向存储数据的字节数组16位
    unsigned char i_mask;  // 当前字节内的位掩码（如 0x80 = 10000000b)  一个字节一个字节的压入
    int i_size;
    int i_data; // 当前操作的字节索引
public:
    BitBuffer(unsigned char *buffer, int size);

    // count：要压入的位数，bits:要压入的字节
    void bits_write(int count, uint64_t bits);
};
class PsHead
{
public:
    PsHead();
    // ps头的封装
    /*** *@remark:	 ps头的封装,里面的具体数据的填写已经占位，可以参考标准

    *@param :	pData  [in] 填充ps头数据的地址

    *			s64Src [in] 时间戳

    *@return:	0 success, others failed

    */
    // PSH主要包含了系统同步时间
    int gb28181_make_ps_header(char *pData, unsigned long long s64Scr);
    // 系统头
    // 告诉解码器如何处理数据流。只有处理关键帧的时候才需要
    int gb28181_make_sys_header(char *pData);
    /*** *@remark:	 psm头的封装,里面的具体数据的填写已经占位，可以参考标准
     *@param :	pData  [in] 填充ps头数据的地址
     *@return:	0 success, others failed
     */
    // 处理不同的流  音频或者视频
    int gb28181_make_psm_header(char *pData);
    /*** *@remark:	 pes头的封装
     *@param :	pData	   [in] 填充ps头数据的地址
     *stream_id             [in] 码流类型
     *paylaod_len           [in] 负载长度
     *pts 	               [in] 时间戳
     *dts 	               [in]
     *@return:	0 success, others failed
     */
    int gb28181_make_pes_header(char *pData, int stream_id, int payload_len, unsigned long long pts, unsigned long long dts);
};
class RtpHead
{
public:
    RtpHead(uint64_t s64CurPts, uint32_t u32Ssrc);
    uint64_t p_s64CurPts; // 时间戳
    int IFrame;           // 初始化为0
    uint16_t p_u16CSeq;
    uint32_t p_u32Ssrc;
    int udp_socket;
    char szBuff[RTP_MAX_PACKET_BUFF];
    /**
     * 打包rtp头.
     *
     * @param pData 指向rtp头的缓冲区
     * @param marker_flag rtp中的marker位
     * @param cseq RTP 序列号
     * @param curpts RTP 时间戳
     * @param ssrc RTP 同步源标识
     * @return Length of the NAL unit (excluding start code), or 0 if EOF reached
     */
    /*
        rtp报文
    0                   1                   2                   3
    0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
    +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
    | V |P|X|  CC   |M|     PT      |       Sequence Number         |
    +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
    |                           Timestamp                           |
    +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
    |           Synchronization Source (SSRC) identifier            |
    +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
    */
    int gb28181_make_rtp_header(char *pData, int marker_flag, unsigned short cseq, long long curpts, unsigned int ssrc);
    /**
     * 打包rtp头.
     *
     * @param pData H.264 码流数据，pes部分
     * @param nFrameLen H.264 码流数据长度
     * @param stream_type  流类型（0：视频，1：音频）
     * @param start_size 判断是起始码是0x000001 还是0x00000001
     * @return
     */
    /*
       视频关键帧的封装 RTP + PS header + PS system header + PS system Map + PES header +h264 data
       视频非关键帧的封装 RTP +PS header + PES header + h264 data
       音频帧的封装: RTP + PES header + G711
        [PS头][系统头][PSM][PES(视频)][PES(音频)][PES(视频)]...
    */
    int gb28181_streampackageForH264(char *pData, int nFrameLen, int stream_type, int start_size, const char *ip, uint16_t __hostshort);
    /**
     * 发送rtp包
     *
     * @param databuff 指向要发送的数据的缓冲区的指针。databuff不包括rtp头部数据，只有载荷部分
     * @param nDataLen 数据的长度 包括数据负载的大小（即不包括 RTP 头部）
     * @param mark_flag  用来指示当前的 RTP 包是否为一个数据流的最后一个包
     * @param pPacker 指向 Data_Info_s 类型结构体的指针
     * @return
     */
    int gb28181_send_rtp_pack(char *databuff, int nDataLen, int mark_flag, const char *ip, uint16_t __hostshort, int start_size);
    int SendDataBuff(char *buff, int size, const char *ip, uint16_t __hostshort);
    int SendSps(char *buff, int size, int start_size, const char *ip, uint16_t __hostshort);
    int SendPps(char *buff, int size, int start_size, const char *ip, uint16_t __hostshort);
};
class H264Info
{
public:
    H264Info();
    int findStartCode(unsigned char *buf, int zeros_in_startcode);
    int getNextNalu(FILE *inpf, unsigned char *buf, int &start_size);
};
#endif // !DEMO_H