#include "ColorSpaceCvt.h"
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace
{
constexpr int BIT8 = 8;
constexpr int BIT16 = 16;

template <typename T>
inline unsigned char sampleTo8Bit(T val, int shift)
{
    if constexpr (std::is_same_v<T, uint8_t>)
    {
        (void)shift;
        return val;
    }
    else
    {
        return static_cast<unsigned char>(val >> shift);
    }
}

inline unsigned char scaleAs1To8Bit(uint32_t val, int bitDepth)
{
    if (bitDepth > BIT8)
    {
        return static_cast<unsigned char>(val >> (bitDepth - BIT8));
    }
    return static_cast<unsigned char>(val << (BIT8 - bitDepth));
}

void convertPackedYuvToRgbInPlace(unsigned char *rgb888Buf, int width, int height, int pixelStride)
{
    for (int i = 0; i < height; i++)
    {
        unsigned char *row = rgb888Buf + static_cast<size_t>(i) * pixelStride * 3;
        for (int j = 0; j < width; j++)
        {
            unsigned char *pix = row + static_cast<size_t>(j) * 3;
            const short y_val = pix[0];
            const short cb_v = static_cast<short>(static_cast<int>(pix[1]) - 128);
            const short cr_v = static_cast<short>(static_cast<int>(pix[2]) - 128);
            const short r_val = static_cast<short>(static_cast<float>(y_val) + (1.403F * static_cast<float>(cr_v)));
            const short g_val = static_cast<short>(static_cast<float>(y_val) - (0.714F * static_cast<float>(cr_v)) - (0.344F * static_cast<float>(cb_v)));
            const short b_val = static_cast<short>(static_cast<float>(y_val) + (1.773F * static_cast<float>(cb_v)));

            pix[0] = static_cast<unsigned char>(CLIP3(r_val, 0, 255));
            pix[1] = static_cast<unsigned char>(CLIP3(g_val, 0, 255));
            pix[2] = static_cast<unsigned char>(CLIP3(b_val, 0, 255));
        }
    }
}

template <typename T>
void unpackYuv444Interleave(const T *yuvBuf, unsigned char *rgb888Buf, int shift, int width, int height, int pixelStride)
{
    for (int i = 0; i < height; i++)
    {
        const T *srcRow = yuvBuf + static_cast<size_t>(i) * width * 3;
        unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * pixelStride * 3;
        for (int j = 0; j < width; j++)
        {
            const size_t idx = static_cast<size_t>(j) * 3;
            dstRow[idx + 0] = sampleTo8Bit(srcRow[idx + 0], shift);
            dstRow[idx + 1] = sampleTo8Bit(srcRow[idx + 1], shift);
            dstRow[idx + 2] = sampleTo8Bit(srcRow[idx + 2], shift);
        }
    }
}

template <typename T, bool IsUyvy>
void unpackYuv422Packed(const T *yuvBuf, unsigned char *rgb888Buf, int shift, int width, int height, int pixelStride)
{
    constexpr size_t yOff = IsUyvy ? 1 : 0;
    constexpr size_t uOff = IsUyvy ? 0 : 1;
    constexpr size_t vOff = IsUyvy ? 2 : 3;
    for (int i = 0; i < height; i++)
    {
        const T *srcRow = yuvBuf + static_cast<size_t>(i) * width * 2;
        unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * pixelStride * 3;
        for (int j = 0; j < width; j++)
        {
            const size_t pairBase = static_cast<size_t>(j & ~1) * 2;
            unsigned char *dst = dstRow + static_cast<size_t>(j) * 3;
            dst[0] = sampleTo8Bit(srcRow[static_cast<size_t>(j) * 2 + yOff], shift);
            dst[1] = sampleTo8Bit(srcRow[pairBase + uOff], shift);
            dst[2] = sampleTo8Bit(srcRow[pairBase + vOff], shift);
        }
    }
}

template <typename WordT, bool YInHighBits>
void unpackYuv422As1(const WordT *yuvBuf, unsigned char *rgb888Buf, int bitDepth, int width, int height, int pixelStride)
{
    const uint32_t lowMask = (1U << bitDepth) - 1U;
    for (int i = 0; i < height; i++)
    {
        const WordT *srcRow = yuvBuf + static_cast<size_t>(i) * width;
        unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * pixelStride * 3;
        for (int j = 0; j < width; j++)
        {
            const int pairIdx = j & ~1;
            const uint32_t curWord = srcRow[j];
            const uint32_t evenWord = srcRow[pairIdx];
            const uint32_t oddWord = srcRow[pairIdx + 1];

            uint32_t yVal = 0;
            uint32_t uVal = 0;
            uint32_t vVal = 0;
            if constexpr (YInHighBits) // YUYV_AS1: high bits = Y, low bits = U/V
            {
                yVal = (curWord >> bitDepth) & lowMask;
                uVal = evenWord & lowMask;
                vVal = oddWord & lowMask;
            }
            else // UYVY_AS1: low bits = Y, high bits = U/V
            {
                yVal = curWord & lowMask;
                uVal = (evenWord >> bitDepth) & lowMask;
                vVal = (oddWord >> bitDepth) & lowMask;
            }

            unsigned char *dst = dstRow + static_cast<size_t>(j) * 3;
            dst[0] = scaleAs1To8Bit(yVal, bitDepth);
            dst[1] = scaleAs1To8Bit(uVal, bitDepth);
            dst[2] = scaleAs1To8Bit(vVal, bitDepth);
        }
    }
}

template <typename T, bool SwapUV>
void unpackYuv420SemiPlanar(const T *yuvBuf, unsigned char *rgb888Buf, int shift, int width, int height, int pixelStride)
{
    const T *uvPlane = yuvBuf + static_cast<size_t>(width) * height;
    constexpr size_t uOff = SwapUV ? 1 : 0;
    constexpr size_t vOff = SwapUV ? 0 : 1;
    for (int i = 0; i < height; i++)
    {
        const T *yRow = yuvBuf + static_cast<size_t>(i) * width;
        const T *uvRow = uvPlane + static_cast<size_t>(i / 2) * width;
        unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * pixelStride * 3;
        for (int j = 0; j < width; j++)
        {
            const size_t pairBase = static_cast<size_t>(j & ~1);
            unsigned char *dst = dstRow + static_cast<size_t>(j) * 3;
            dst[0] = sampleTo8Bit(yRow[j], shift);
            dst[1] = sampleTo8Bit(uvRow[pairBase + uOff], shift);
            dst[2] = sampleTo8Bit(uvRow[pairBase + vOff], shift);
        }
    }
}

template <typename T>
void unpackPlanarYuv(const T *yBuf, const T *uBuf, const T *vBuf, unsigned char *rgb888Buf,
                     int shift, int y_stride, int u_stride, int v_stride,
                     int width, int height, YuvRatioType yuv_tp, int rgb_line_stride)
{
    if (yuv_tp == YuvRatioType::UV400)
    {
        for (int i = 0; i < height; i++)
        {
            const T *yRow = yBuf + static_cast<size_t>(i) * y_stride;
            unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * rgb_line_stride * 3;
            for (int j = 0; j < width; j++)
            {
                const unsigned char yVal = sampleTo8Bit(yRow[j], shift);
                unsigned char *dst = dstRow + static_cast<size_t>(j) * 3;
                dst[0] = yVal;
                dst[1] = yVal;
                dst[2] = yVal;
            }
        }
        return;
    }

    const int xShift = (yuv_tp == YuvRatioType::UV444) ? 0 : 1;
    const int yShift = (yuv_tp == YuvRatioType::UV420) ? 1 : 0;
    for (int i = 0; i < height; i++)
    {
        const T *yRow = yBuf + static_cast<size_t>(i) * y_stride;
        const T *uRow = uBuf + static_cast<size_t>(i >> yShift) * u_stride;
        const T *vRow = vBuf + static_cast<size_t>(i >> yShift) * v_stride;
        unsigned char *dstRow = rgb888Buf + static_cast<size_t>(i) * rgb_line_stride * 3;
        for (int j = 0; j < width; j++)
        {
            const int cj = j >> xShift;
            unsigned char *dst = dstRow + static_cast<size_t>(j) * 3;
            dst[0] = sampleTo8Bit(yRow[j], shift);
            dst[1] = sampleTo8Bit(uRow[cj], shift);
            dst[2] = sampleTo8Bit(vRow[cj], shift);
        }
    }
}
} // namespace

void convertYUV2RGB888(const unsigned char *yuvBuf, unsigned char *rgb888Buf, int bitDepth, int width, int height, YuvType yuv_tp, int wholepixperline)
{
    const bool is16Bit = (bitDepth > BIT8 && bitDepth <= BIT16);
    if (!is16Bit && bitDepth > BIT8)
    {
        return;
    }

    const size_t sampleBytes = is16Bit ? sizeof(uint16_t) : sizeof(uint8_t);
    const size_t planeBytes = static_cast<size_t>(width) * height * sampleBytes;

    // 平面格式直接委托给三平面重载，避免重复实现
    if (yuv_tp == YuvType::YUV444_PLANAR)
    {
        convertYUV2RGB888(yuvBuf, yuvBuf + planeBytes, yuvBuf + planeBytes * 2, rgb888Buf,
                          bitDepth, width, width, width, width, height, YuvRatioType::UV444, wholepixperline);
        return;
    }
    if (yuv_tp == YuvType::YUV420P_YU12 || yuv_tp == YuvType::YUV420P_YV12)
    {
        const size_t chromaBytes = planeBytes / 4;
        const unsigned char *plane1 = yuvBuf + planeBytes;
        const unsigned char *plane2 = plane1 + chromaBytes;
        const bool isYu12 = (yuv_tp == YuvType::YUV420P_YU12);
        convertYUV2RGB888(yuvBuf, isYu12 ? plane1 : plane2, isYu12 ? plane2 : plane1, rgb888Buf,
                          bitDepth, width, width / 2, width / 2, width, height, YuvRatioType::UV420, wholepixperline);
        return;
    }
    if (yuv_tp == YuvType::YUV400)
    {
        convertYUV2RGB888(yuvBuf, nullptr, nullptr, rgb888Buf,
                          bitDepth, width, 0, 0, width, height, YuvRatioType::UV400, wholepixperline);
        return;
    }

    const int shift = is16Bit ? (bitDepth - BIT8) : 0;
    if (yuv_tp == YuvType::YUV444_INTERLEAVE)
    {
        if (is16Bit)
            unpackYuv444Interleave(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, shift, width, height, wholepixperline);
        else
            unpackYuv444Interleave(yuvBuf, rgb888Buf, 0, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV422_UYVY)
    {
        if (is16Bit)
            unpackYuv422Packed<uint16_t, true>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, shift, width, height, wholepixperline);
        else
            unpackYuv422Packed<uint8_t, true>(yuvBuf, rgb888Buf, 0, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV422_YUYV)
    {
        if (is16Bit)
            unpackYuv422Packed<uint16_t, false>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, shift, width, height, wholepixperline);
        else
            unpackYuv422Packed<uint8_t, false>(yuvBuf, rgb888Buf, 0, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV422_YUYV_AS1)
    {
        if (is16Bit)
            unpackYuv422As1<uint32_t, true>(reinterpret_cast<const uint32_t *>(yuvBuf), rgb888Buf, bitDepth, width, height, wholepixperline);
        else
            unpackYuv422As1<uint16_t, true>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, bitDepth, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV422_UYVY_AS1)
    {
        if (is16Bit)
            unpackYuv422As1<uint32_t, false>(reinterpret_cast<const uint32_t *>(yuvBuf), rgb888Buf, bitDepth, width, height, wholepixperline);
        else
            unpackYuv422As1<uint16_t, false>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, bitDepth, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV420_NV12)
    {
        if (is16Bit)
            unpackYuv420SemiPlanar<uint16_t, false>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, shift, width, height, wholepixperline);
        else
            unpackYuv420SemiPlanar<uint8_t, false>(yuvBuf, rgb888Buf, 0, width, height, wholepixperline);
    }
    else if (yuv_tp == YuvType::YUV420_NV21)
    {
        if (is16Bit)
            unpackYuv420SemiPlanar<uint16_t, true>(reinterpret_cast<const uint16_t *>(yuvBuf), rgb888Buf, shift, width, height, wholepixperline);
        else
            unpackYuv420SemiPlanar<uint8_t, true>(yuvBuf, rgb888Buf, 0, width, height, wholepixperline);
    }

    convertPackedYuvToRgbInPlace(rgb888Buf, width, height, wholepixperline);
}

void convertYUV2RGB888(const unsigned char *yBuf, const unsigned char *uBuf, const unsigned char *vBuf, unsigned char *rgb888Buf,
                      int bitDepth, int y_stride, int u_stride, int v_stride, int width, int height, YuvRatioType yuv_tp, int rgb_line_stride)
{
    if (bitDepth > BIT8 && bitDepth <= BIT16)
    {
        unpackPlanarYuv(reinterpret_cast<const uint16_t *>(yBuf),
                        reinterpret_cast<const uint16_t *>(uBuf),
                        reinterpret_cast<const uint16_t *>(vBuf),
                        rgb888Buf, bitDepth - BIT8, y_stride, u_stride, v_stride,
                        width, height, yuv_tp, rgb_line_stride);
    }
    else if (bitDepth <= BIT8)
    {
        unpackPlanarYuv(yBuf, uBuf, vBuf, rgb888Buf, 0, y_stride, u_stride, v_stride,
                        width, height, yuv_tp, rgb_line_stride);
    }

    if (yuv_tp != YuvRatioType::UV400)
    {
        convertPackedYuvToRgbInPlace(rgb888Buf, width, height, rgb_line_stride);
    }
}
