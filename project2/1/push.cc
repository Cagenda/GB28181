#include <iostream>
#include "push.h"

BitBuffer::BitBuffer(unsigned char *buffer, int size) : p_data(buffer), i_size(size), i_mask(0x80), i_data(0)
{
    memset(p_data, 0, i_size);
}

void BitBuffer::bits_write(int count, uint64_t bits)
{
    while (count > 0)
    {
        count--;
        // 从最高位开始压入
        if ((bits >> count) & 0x01)
        {
            // 压入1
            p_data[i_data] |= i_mask;
        }
        else
        {
            // 压入0
            p_data[i_data] &= ~i_mask;
        }
        i_mask >>= 1;
        // 如果mask位0，就代表这八位压完了，
        if (i_mask == 0)
        {
            i_data++;
            i_mask = 0x80;
        }
    }
}
PsHead::PsHead()
{
}
int PsHead::gb28181_make_ps_header(char *pData, unsigned long long s64Scr)
{
    BitBuffer bitsBuffer((unsigned char *)pData, PS_HDR_LEN);
    // 系统时钟惨开，用于同步音视频解码
    unsigned long long lScrExt = (s64Scr) % 100;
    // 开始写入
    // 起始位
    bitsBuffer.bits_write(32, 0x000001BA);
    bitsBuffer.bits_write(2, 1);

    bitsBuffer.bits_write(3, (s64Scr >> 30) & 0x07); // src的高三位
    bitsBuffer.bits_write(1, 1);
    /*
        32-30位 | 29-15位 | 14-0位  | 扩展位
        3bits | 15bits | 15bits | 9bits
    */
    bitsBuffer.bits_write(15, (s64Scr >> 15) & 0x7FFF);
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(15, s64Scr & 0x7fff); // src的中间的15位
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(9, lScrExt & 0x01ff);
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(22, (255) & 0x3fffff); /*该字段通常为固定值 255（GB28181 默认）*/

    bitsBuffer.bits_write(2, 3);
    bitsBuffer.bits_write(5, 0x1f);
    bitsBuffer.bits_write(3, 0); /*reserved(reserved for future use)*/
    return 0;
}
int PsHead::gb28181_make_sys_header(char *pData)
{
    BitBuffer bitsBuffer((unsigned char *)pData, SYS_HDR_LEN);
    bitsBuffer.bits_write(32, 0x000001BB);
    // 为什么是减去6，减去起始的字节 4  还需要减去本身占的两个字节2
    bitsBuffer.bits_write(16, SYS_HDR_LEN - 6); /*header_length 表示次字节后面的长度，后面的相关头也是次意思*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(22, 50000); /*rate_bound*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(6, 1);                                                         // audio bound  同时处理音频流的最大数目
    bitsBuffer.bits_write(1, 0);                                                         // fixed_flag置位1表示固定比特率操作，置位0则为可变比特率操作
    bitsBuffer.bits_write(1, 1);                                                         // cpcs 启用循环播放和 SCR 时钟同步
    bitsBuffer.bits_write(1, 1);                                                         //   音频解码必须跟随系统时钟
    bitsBuffer.bits_write(1, 1);                                                         // 视频解码必须跟随系统时钟
    bitsBuffer.bits_write(1, 1);                                                         /*marker_bit*/
    bitsBuffer.bits_write(5, 1);                                                         /*视频流数量上限字段*/
    bitsBuffer.bits_write(1, 0); /*设为 0 表示不启用 MPEG-1 之外的特性，确保最大兼容性*/ /*若使用 H.265 等新编码，需设为 1*/
    bitsBuffer.bits_write(7, 0x7F);                                                      /*reserver*/
    /*audio stream bound*/
    bitsBuffer.bits_write(8, 0xC0); /*标识 音频流 stream_id*/
    bitsBuffer.bits_write(2, 3);    /*marker_bit */
    // 前导 stream_id 指示音频流，则 P-STD_buffer_bound_scale 必有‘ 0’值
    bitsBuffer.bits_write(1, 0); /*PSTD_buffer_bound_scale*/
    // STD_buffer_bound_scale 有‘0’值，那么 P-STD_buffer_size_bound 以 128 字节为单位度量该缓冲器尺寸限制。
    bitsBuffer.bits_write(13, 512); /*PSTD_buffer_size_bound*/
    /*video stream bound*/
    bitsBuffer.bits_write(8, 0xE0); /*stream_id*/
    // 前导 stream_id 指示视频流，则 P-STD_buffer_bound_scale 必有‘ 1’值
    bitsBuffer.bits_write(2, 3); /*marker_bit */
    bitsBuffer.bits_write(1, 1); /*PSTD_buffer_bound_scale*/
    // /若 P-STD_buffer_bound_scale 有‘ 1’值，那么 P-STD_buffer_size_bound 以 1024 字节为单位度量该缓冲器尺寸限制。
    bitsBuffer.bits_write(13, 2048); /*PSTD_buffer_size_bound*/
    return 0;
}
int PsHead::gb28181_make_psm_header(char *pData)
{
    BitBuffer bitsBuffer((unsigned char *)pData, PSM_HDR_LEN);
    bitsBuffer.bits_write(24, 0x000001);
    bitsBuffer.bits_write(8, 0xBC); // map_stream_id 节目映射流的标准ID
    bitsBuffer.bits_write(16, 18);  /*program stream map length*/
    bitsBuffer.bits_write(1, 1);    // current_next_indicator 置‘ 1’时指示发送的节目流映射为当前有效
    bitsBuffer.bits_write(2, 3);    // reserve
    // current_next_indicator 置为‘ 1’时， program_stream_map_version 应是当前有效的节目流映射的版本。
    // current_next_indicator 设置为‘ 0’时， program_stream_map_version 应是下一个有效的节目流映射的版本。
    bitsBuffer.bits_write(5, 0);    // program_stream_map_version
    bitsBuffer.bits_write(7, 0x7F); /*reserved */
    bitsBuffer.bits_write(1, 1);    /*marker bit */
    // 指示紧随此字段的描述符的总长
    bitsBuffer.bits_write(16, 0); /*programe stream info length节目描述信息（Program Stream Info） 的长度*/
    // stream_id + stream_type + 保留位
    // 2路 × 4字节 = 8字节 → 故 elementary_stream_map_length=8。
    bitsBuffer.bits_write(16, 8); /*elementary stream map length  is  */

    /*audio*/
    bitsBuffer.bits_write(8, 0x90); /*stream_type*/
    bitsBuffer.bits_write(8, 0xC0); /*elementary_stream_id*/
    bitsBuffer.bits_write(16, 0);   /*elementary_stream_info_length is*/
    /*video*/
    bitsBuffer.bits_write(8, 0x1B);                          /*stream_type  h264*/
    bitsBuffer.bits_write(8, 0xE0); /*elementary_stream_id*/ // 代表视频流
    bitsBuffer.bits_write(16, 0);                            /*elementary_stream_info_length */

    // CRC 校验 crc (2e b9 0f 3d)
    bitsBuffer.bits_write(8, 0x45); // CRC 位24~31（最高字节）
    bitsBuffer.bits_write(8, 0xBD); // CRC 位16~23
    bitsBuffer.bits_write(8, 0xDC); // CRC 位8~15
    bitsBuffer.bits_write(8, 0xF4); // CRC 位0~7（最低字节）
    return 0;
}
int PsHead::gb28181_make_pes_header(char *pData, int stream_id, int payload_len, unsigned long long pts, unsigned long long dts)
{
    BitBuffer bitsBuffer((unsigned char *)pData, PES_HDR_LEN);
    bitsBuffer.bits_write(24, 0x000001); /*start code*/
    bitsBuffer.bits_write(8, (stream_id));
    bitsBuffer.bits_write(16, (payload_len) + 13); /*packet_len*/
    bitsBuffer.bits_write(2, 2);                   /*'10' */
    // 表示PES分组有效负载的加密模式，不加密时建议置0，否则置01，10和11保留。
    bitsBuffer.bits_write(2, 0); /*scrambling_control*/
    // 指示PES分组负载的优先级。1高优先级，0低优先级。非参考帧（包括B帧和，E帧，P帧）应置0，其余帧置1。
    bitsBuffer.bits_write(1, 0); /*priority*/
    // 置１表明此PES分组头部之后是data_stream_alignment_descriptor所定义的访问单元数据类型。
    // 若为‘０’，则没有定义是否对准。建议当是输入单元的第一个包时置1，其余置0。
    bitsBuffer.bits_write(1, 0); /*data_alignment_indicator*/
    //	置‘１’，表明相应PES分组的有效负载中的数据是有版权的，建议置0。
    bitsBuffer.bits_write(1, 0); /*copyright*/
    bitsBuffer.bits_write(1, 0); /*original_or_copy,建议置1*/

    bitsBuffer.bits_write(1, 1); /*PTS_flag*/
    bitsBuffer.bits_write(1, 1); /*DTS_flag*/
    // 置‘１’表示ESCR的base和extension字段都在PES分组首部出现；建议置0。
    bitsBuffer.bits_write(1, 0); /*ESCR_flag*/
    // 置‘１’表示PES首部有ES_rate字段；建议置0。
    bitsBuffer.bits_write(1, 0); /*ES_rate_flag*/
    bitsBuffer.bits_write(1, 0); /*DSM_trick_mode_flag*/

    bitsBuffer.bits_write(1, 0); /*additional_copy_info_flag*/

    bitsBuffer.bits_write(1, 0); /*PES_CRC_flag*/

    bitsBuffer.bits_write(1, 0); /*PES_extension_flag*/

    bitsBuffer.bits_write(8, 10); /*header_data_length*/
    /*PTS,DTS*/
    // 0011 表示 PTS
    bitsBuffer.bits_write(4, 3);                    /*'0011'*/
    bitsBuffer.bits_write(3, ((pts) >> 30) & 0x07); /*PTS[32..30]*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(15, ((pts) >> 15) & 0x7FFF); /*PTS[29..15]*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(15, (pts) & 0x7FFF); /*PTS[14..0]*/
    bitsBuffer.bits_write(1, 1);
    // 0001 表示 DTS
    bitsBuffer.bits_write(4, 1);                    /*'0001'*/
    bitsBuffer.bits_write(3, ((dts) >> 30) & 0x07); /*DTS[32..30]*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(15, ((dts) >> 15) & 0x7FFF); /*DTS[29..15]*/
    bitsBuffer.bits_write(1, 1);
    bitsBuffer.bits_write(15, (dts) & 0x7FFF); /*DTS[14..0]*/
    bitsBuffer.bits_write(1, 1);
    return 0;
}
RtpHead::RtpHead(uint64_t s64CurPts, uint32_t u32Ssrc) : p_s64CurPts(s64CurPts), p_u16CSeq(0), p_u32Ssrc(u32Ssrc), IFrame(0), udp_socket(0)
{
    memset(szBuff, 0, RTP_MAX_PACKET_BUFF);
}
int RtpHead::gb28181_make_rtp_header(char *pData, int marker_flag, unsigned short cseq, long long curpts, unsigned int ssrc)
{
    BitBuffer bitsBuffer((unsigned char *)pData, RTP_HDR_LEN);
    bitsBuffer.bits_write(2, RTP_VERSION);   // rtp的版本号
    bitsBuffer.bits_write(1, 0);             // 填充位，一般位0
    bitsBuffer.bits_write(1, 0);             // 扩展位
    bitsBuffer.bits_write(4, 0);             // CSRC 计数
    bitsBuffer.bits_write(1, (marker_flag)); // 表示当前 RTP 数据包是否是该帧的最后一个包 M ，对于视频，标记一帧的结束
    bitsBuffer.bits_write(7, 96);            // PT payloadType 负载类型  这边是h264  所以对应96
    bitsBuffer.bits_write(16, (cseq));       // Sequence Number 序列号
    bitsBuffer.bits_write(32, (curpts));     // 时间戳 表示当前 RTP 包的时间戳。//同步音视频播放时间
    bitsBuffer.bits_write(32, (ssrc));       // 标识 RTP 流
    printf("RTP Header Hex: ");
    for (int i = 0; i < RTP_HDR_LEN; i++)
    {
        printf("%02x ", (unsigned char)pData[i]);
    }
    printf("\n");
    return 0;
}
int RtpHead::gb28181_send_rtp_pack(char *databuff, int nDataLen, int mark_flag, const char *ip, uint16_t __hostshort, int start_size)
{
    // 保存原始 PS 数据
    FILE *fp = fopen("output.ps", "ab");
    if (fp)
    {
        fwrite(databuff, 1, nDataLen, fp);
        fclose(fp);
    }
    int nRes = 0;
    int nPlayLoadLen = 0;       // 每次发送的数据大小,不包括rtp头部，每个数据包的有效载荷，也就是ps流的大小
    int nSendSize = 0;          // 实际发送的字节数
    char szRtpHdr[RTP_HDR_LEN]; // 存放rtp头部信息
    memset(szRtpHdr, 0, RTP_HDR_LEN);
    uint8_t nalu_header = (uint8_t)databuff[start_size];
    printf("nalu_header: 0x%02x\n", (unsigned char)databuff[start_size - 1]);
    int nalu_size = nDataLen - 1; // 去掉NALU头
    char *nalu_data = databuff + 1;

    // 所有的数据小于最大限制，一次发送,所有的数据包括了载荷和rtp的头
    // 单包模式
    if (nDataLen + RTP_HDR_LEN <= RTP_MAX_PACKET_BUFF)
    {
        // uint8_t nalu_type = (databuff[4] & 0x1F); // 提取NALU类型
        // printf("[DEBUG] Send: NALU=%d, Size=%d, TS=%u, Mark=%d, %s\n",
        //        nalu_type, nDataLen, (uint32_t)p_s64CurPts, mark_flag,
        //        (nalu_type == 5) ? "IDR" : "");
        gb28181_make_rtp_header(szRtpHdr, ((mark_flag == 1) ? 1 : 0), ++p_u16CSeq, p_s64CurPts, p_u32Ssrc);
        // 拷贝rtp头部信息到包中
        memcpy(szBuff, szRtpHdr, RTP_HDR_LEN);
        // 拷贝载荷到包中
        memcpy(szBuff + RTP_HDR_LEN, databuff, nDataLen);
        // 发送完整的一帧
        nRes = SendDataBuff(szBuff, nDataLen + RTP_HDR_LEN, ip, __hostshort);
        if (nRes != (RTP_HDR_LEN + nDataLen))
        {
            printf(" udp send error2 !\n");
            return -1;
        }
    }
    // 分片处理，需要使用FU-A，也就是H264的长度不能太长
    else
    {
        uint8_t nalu_type = (databuff[4] & 0x1F); // 提取NALU类型
        // printf("[DEBUG] Send: NALU=%d, Size=%d, TS=%u, Mark=%d, %s\n",
        //        nalu_type, nDataLen, (uint32_t)p_s64CurPts, mark_flag,
        //        (nalu_type == 5) ? "IDR" : "");
        // H264数据最大
        int max_frag_size = RTP_MAX_PACKET_BUFF - RTP_HDR_LEN - 2;
        int offset = 0;
        // FU-A分片  三片  首片  中间  和最后一片
        nPlayLoadLen = RTP_MAX_PACKET_BUFF - RTP_HDR_LEN;
        // 先存入rtp头部信息
        gb28181_make_rtp_header(szBuff, 0, ++p_u16CSeq, p_s64CurPts, p_u32Ssrc);
        // 拷贝rtp载荷的数据
        // memcpy(szBuff + RTP_HDR_LEN, databuff, nPlayLoadLen);
        // memcpy(szBuff, szRtpHdr, RTP_HDR_LEN);
        // 首分片
        uint8_t fu_indicator = (nalu_header & 0xE0) | 28;    //
        uint8_t fu_header = (1 << 7) | (nalu_header & 0x1F); // S=1，type=5
        szBuff[RTP_HDR_LEN] = fu_indicator;
        szBuff[RTP_HDR_LEN + 1] = fu_header;
        // 第一片数据
        int first_frag_size = std::min(nalu_size, max_frag_size);
        memcpy(szBuff + RTP_HDR_LEN + 2, nalu_data, first_frag_size);
        nRes = SendDataBuff(szBuff, RTP_HDR_LEN + 2 + first_frag_size, ip, __hostshort);
        if (nRes != (RTP_HDR_LEN + 2 + first_frag_size))
        {
            printf(" udp send error1 !\n");
            return -1;
        }
        offset += first_frag_size;
        // 中间分片
        while (offset < nalu_size)
        {
            int remain = nalu_size - offset;                             // 剩下的数据
            bool is_last = (remain <= max_frag_size);                    // 如果剩下的数据小于一次发送的数据，那么就是最后一次发送
            fu_header = (is_last ? (1 << 6) : 0) | (nalu_header & 0x1F); // E=1 if last
            gb28181_make_rtp_header(szBuff, is_last ? mark_flag : 0, ++p_u16CSeq, p_s64CurPts, p_u32Ssrc);
            std::cout << "p_s64CurPts:" << p_s64CurPts << std::endl;
            szBuff[RTP_HDR_LEN] = fu_indicator;
            szBuff[RTP_HDR_LEN + 1] = fu_header;
            int frag_size = std::min(remain, max_frag_size);
            memcpy(szBuff + RTP_HDR_LEN + 2, nalu_data + offset, frag_size);
            if (SendDataBuff(szBuff, RTP_HDR_LEN + 2 + frag_size, ip, __hostshort) < 0)
                return -1;
            offset += frag_size;
        }
    }
    return 0;
}
H264Info::H264Info()
{
}
int H264Info::findStartCode(unsigned char *buf, int zeros_in_startcode)
{
    int info = 1; // 假设是起始码
    int i;
    for (i = 0; i < zeros_in_startcode; i++)

        if (buf[i] != 0) // 前n个字节必须是0
            info = 0;
    if (buf[i] != 1) // 最后一个字节必须是1
        info = 0;

    return info; // 返回1 就是起始码
}
int H264Info::getNextNalu(FILE *inpf, unsigned char *buf, int &start_size)
{
    int pos = 0;

    int startCodeFound = 0;

    int info2 = 0;

    int info3 = 0;

    // 循环读取文件，跳过所有的0x00字节
    while (!feof(inpf) && (buf[pos++] = fgetc(inpf)) == 0)
        ; // fgetc:读取成功时返回读取到的字符，读取到文件末尾或读取失败时返回EOF

    while (!startCodeFound)

    {

        if (feof(inpf)) // feof:其功能是检测流上的文件结束符，如果文件结束，则返回非0值，否则返回0

        {

            return pos - 1;
        }

        buf[pos++] = fgetc(inpf); // 继续读取
        // 查找四字节起始码。

        info3 = findStartCode(&buf[pos - 4], 3);

        startCodeFound = (info3 == 1);

        if (info3 != 1)

            info2 = findStartCode(&buf[pos - 3], 2);

        startCodeFound = (info2 == 1 || info3 == 1);
    }

    if (info2)

    {
        start_size = 3;
        fseek(inpf, -3, SEEK_CUR); // fseek:重定位流(数据流/文件)上的文件内部位置指针 返回值：成功，返回0，失败返回非0值，并设置error的值  SEEK_CUR    1

        return pos - 3;
    }

    if (info3)

    {
        start_size = 4;
        fseek(inpf, -4, SEEK_CUR);

        return pos - 4;
    }
    printf("[DEBUG] NALU Start Code: %02x %02x %02x %02x\n", buf[0], buf[1], buf[2], buf[3]);
    uint8_t nalu_type = buf[start_size] & 0x1F;
    printf("[DEBUG] NALU Type: %d\n", nalu_type);
}
int RtpHead::SendSps(char *buff, int size, int start_size, const char *ip, uint16_t __hostshort)
{
    PsHead ps;
    int offset = 0;
    char tmpPacket[RTP_MAX_PACKET_BUFF];

    // 去掉 NALU 起始码
    buff += start_size;
    size -= start_size;

    // 生成 PS 头
    ps.gb28181_make_ps_header(tmpPacket + offset, p_s64CurPts);
    offset += PS_HDR_LEN;

    std::cout << "SPS帧, size = " << size << " bytes" << std::endl;

    // 生成 PES 头
    ps.gb28181_make_pes_header(tmpPacket + offset, 0xE0, size, p_s64CurPts, p_s64CurPts);
    offset += PES_HDR_LEN;

    // 复制 SPS 数据
    memcpy(tmpPacket + offset, buff, size);
    offset += size;

    // 发送 RTP 包
    gb28181_send_rtp_pack(tmpPacket, offset, 0, ip, __hostshort, start_size);

    return 0;
}

int RtpHead::SendPps(char *buff, int size, int start_size, const char *ip, uint16_t __hostshort)
{
    PsHead ps;
    int offset = 0;
    char tmpPacket[RTP_MAX_PACKET_BUFF];

    // 去掉 NALU 起始码
    buff += start_size;
    size -= start_size;

    // 生成 PS 头
    ps.gb28181_make_ps_header(tmpPacket + offset, p_s64CurPts);
    offset += PS_HDR_LEN;

    std::cout << "PPS帧, size = " << size << " bytes" << std::endl;

    // 生成 PES 头
    ps.gb28181_make_pes_header(tmpPacket + offset, 0xE0, size, p_s64CurPts, p_s64CurPts);
    offset += PES_HDR_LEN;

    // 复制 PPS 数据
    memcpy(tmpPacket + offset, buff, size);
    offset += size;

    // 发送 RTP 包
    gb28181_send_rtp_pack(tmpPacket, offset, 0, ip, __hostshort, start_size);

    return 0;
}

int RtpHead::gb28181_streampackageForH264(char *pData, int nFrameLen, int stream_type, int start_size, const char *ip, uint16_t __hostshort)
{
    PsHead ps;
    char szTempPacketHead[256]; // 临时存放头部数据
    int nSizePos = 0;
    int nSize = 0; // 当前分片的有效载荷（H.264数据）长度
    char *pBuff = NULL;
    memset(szTempPacketHead, 0, 256);
    // 1、ps head
    // PS头标志着一个数据包的开始
    uint8_t nalu_type = (pData[start_size] & 0x1F); // 获取NALU类型
    if (nalu_type == 7)
    {
        SendSps(pData, nFrameLen, start_size, ip, __hostshort);
    }
    else if (nalu_type == 8)
    {
        SendPps(pData, nFrameLen, start_size, ip, __hostshort);
    }
    else if (nalu_type == 5)
    {
        // 关键帧会很大
        std::cout << "关键帧" << std::endl;
        ps.gb28181_make_ps_header(szTempPacketHead + nSizePos, p_s64CurPts);
        nSizePos += PS_HDR_LEN; // 将后移动ps头各位置，位系统头腾位置
        ps.gb28181_make_sys_header(szTempPacketHead + nSizePos);
        nSizePos += SYS_HDR_LEN;
        ps.gb28181_make_psm_header(szTempPacketHead + nSizePos);
        nSizePos += PSM_HDR_LEN;
        if (gb28181_send_rtp_pack(szTempPacketHead, nSizePos, 0, ip, __hostshort, start_size) != 0)
            return -1;
        pBuff = pData - PES_HDR_LEN; // 避免使用memcpy  零拷贝
        while (nFrameLen > 0)
        {
            // pes包的长度不超过65535
            if (nFrameLen > PS_PES_PAYLOAD_SIZE) // 如果超过最大限度
            {
                nSize = PS_PES_PAYLOAD_SIZE; // 超过最大负载，按分片大小切割
            }
            else
            {
                nSize = nFrameLen;
            }
            // 添加pes头 ，0XC0音频流 0xE0视频流（默认）
            ps.gb28181_make_pes_header(pBuff, stream_type ? 0xC0 : 0xE0, nSize, p_s64CurPts, p_s64CurPts);
            // 添加rtp头发送数据
            // nSize + PES_HDR_LEN h264数据和pes头数据
            if (gb28181_send_rtp_pack(pBuff, nSize + PES_HDR_LEN, ((nSize == nFrameLen) ? 1 : 0), ip, __hostshort, start_size))
            {
                printf("gb28181_send_pack failed!\n");
                return -1;
            }
            // 分片后每次发送的数据移动指针操作

            nFrameLen -= nSize;
            pBuff += nSize;
        }
    }
    // 普通帧
    else
    {
        std::cout << "普通帧" << std::endl;
        ps.gb28181_make_ps_header(szTempPacketHead + nSizePos, p_s64CurPts);
        nSizePos += PS_HDR_LEN;
        if (gb28181_send_rtp_pack(szTempPacketHead, nSizePos, 0, ip, __hostshort, start_size) != 0)
            return -1;
        pBuff = pData - PES_HDR_LEN; // 避免使用memcpy  零拷贝
        while (nFrameLen > 0)
        {
            // pes包的长度不超过65535
            if (nFrameLen > PS_PES_PAYLOAD_SIZE) // 如果超过最大限度
            {
                nSize = PS_PES_PAYLOAD_SIZE; // 超过最大负载，按分片大小切割
            }
            else
            {
                nSize = nFrameLen;
            }
            // 添加pes头 ，0XC0音频流 0xE0视频流（默认）
            ps.gb28181_make_pes_header(pBuff, stream_type ? 0xC0 : 0xE0, nSize, p_s64CurPts, p_s64CurPts);
            // 添加rtp头发送数据
            // nSize + PES_HDR_LEN h264数据和pes头数据
            if (gb28181_send_rtp_pack(pBuff, nSize + PES_HDR_LEN, ((nSize == nFrameLen) ? 1 : 0), ip, __hostshort, start_size))
            {
                printf("gb28181_send_pack failed!\n");
                return -1;
            }
            // 分片后每次发送的数据移动指针操作

            nFrameLen -= nSize;
            pBuff += nSize;
        }
    }
    return 0;
}
int RtpHead::SendDataBuff(char *buff, int size, const char *ip, uint16_t __hostshort)
{

    /* 设置address */
    struct sockaddr_in addr_serv;
    int len;
    memset(&addr_serv, 0, sizeof(addr_serv));
    addr_serv.sin_family = AF_INET;            // use ipv4
    addr_serv.sin_addr.s_addr = inet_addr(ip); //
    addr_serv.sin_port = htons(__hostshort);   // 主机字节序转换为网络字节序
    len = sizeof(addr_serv);
    int retry = 0;
    int ret = 0;
    while (retry < 3)
    {
        ret = sendto(udp_socket, buff, size, 0, (struct sockaddr *)&addr_serv, len);
        if (ret == size)
            return ret;
        usleep(10000); // 10ms后重试
        retry++;
    } // send函数专用于TCP链接，sendto函数专用与UDP连接
    if (ret > 0)
    {
        printf("[SUCCESS] Sent %d/%d bytes\n", ret, size);
    }
    else
    {
        perror("[ERROR] sendto failed");
    }
    return ret;
}
